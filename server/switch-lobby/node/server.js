#!/usr/bin/env node
// PS4NX: the Switch-only lobby as a long-running server, for a virtual machine instead of Cloudflare Workers.
//
// The lobby itself (src/lobby.js) is written against a small host interface, so the same code runs here; what this file
// supplies is the Workers runtime's share of the work — the HTTP and WebSocket front door, the admin routes, the real
// client address, and the ping answered without troubling the lobby.
//
//   node server/switch-lobby/node/server.js --db /var/lib/dqp-lobby/lobby.db --admin-token <token>
//
// Clients reach it at ws://<host>:<port>/ , or wss:// through a TLS proxy in front (see node/README.md). Unlike the
// Workers deployment there is no per-request billing, so the relay runs without a daily budget unless one is asked for.
import { createServer } from 'node:http';
import { parseArgs } from 'node:util';

import { handleAdmin, isAdminPath } from '../src/admin.js';
import { INCIDENT } from '../src/incidents.js';
import { Lobby, PROTOCOL } from '../src/lobby.js';
import { LocalConn, LocalHost, sqliteStore } from '../local/host.js';
import { upgrade } from '../local/ws.js';

const SERVICE = 'dqp-nx-lobby';

// node:http gives a request as a stream; the admin routes are written against the Fetch API, as they are in the Worker.
async function asRequest(req, origin) {
  const chunks = [];
  if (req.method !== 'GET' && req.method !== 'HEAD') for await (const chunk of req) chunks.push(chunk);
  return new Request(new URL(req.url, origin), {
    method: req.method,
    headers: req.headers,
    body: chunks.length ? Buffer.concat(chunks) : undefined,
  });
}

async function sendResponse(res, response) {
  res.statusCode = response.status;
  for (const [name, value] of response.headers) res.setHeader(name, value);
  res.end(Buffer.from(await response.arrayBuffer()));
}

// Behind a proxy the socket address is the proxy's; the client's own is in the header the proxy sets.
function clientAddress(req, trustProxy) {
  if (trustProxy) {
    const forwarded = req.headers['cf-connecting-ip'] ?? req.headers['x-forwarded-for'];
    const first = String(forwarded ?? '').split(',')[0].trim();
    if (first) return first;
  }
  return req.socket.remoteAddress?.replace(/^::ffff:/, '') ?? '';
}

export async function startLobby({ host: address = '0.0.0.0', port = 8790, db = ':memory:', adminToken = '',
  trustProxy = false, relayDailyFrames = 0, log = () => {} } = {}) {
  const host = new LocalHost(sqliteStore(db), { log });
  const lobby = new Lobby(host, { switchOnly: true, relayDailyFrames });
  host.onAlarm = () => lobby.alarm();
  const ghosts = lobby.clearRooms();
  const stats = lobby.stats();
  log(`lobby: ${stats.accounts} accounts, ${stats.friendships} friendships, ${stats.requests} pending requests` +
    (ghosts ? `; ${ghosts} rooms of the previous run removed` : ''));

  // The admin routes reach the lobby directly here, where the Worker had to go through the Durable Object.
  const metrics = {
    summary: async () => lobby.metricsSummary(),
    history: async (days) => lobby.metricsHistory(days),
    incidents: async () => lobby.incidentList(),
    incident: async (ticket) => lobby.incidentForAdmin(ticket),
    setIncidentStatus: async (ticket, change) => lobby.setIncidentStatus(ticket, change),
    deleteIncident: async (ticket) => (lobby.deleteIncident(ticket) ? { deleted: ticket } : null),
    online: async () => lobby.onlineList(),
    bans: async () => lobby.banList(),
    addBan: async (target, reason) => lobby.addBan(target, reason),
    removeBan: async (key) => lobby.removeBan(key),
  };

  const server = createServer((req, res) => {
    const origin = `http://${req.headers.host ?? 'lobby'}`;
    const url = new URL(req.url, origin);
    if (isAdminPath(url.pathname)) {
      asRequest(req, origin)
        .then((request) => handleAdmin(request, { DCP_DASHBOARD_TOKEN: adminToken }, metrics, log))
        .then((response) => sendResponse(res, response))
        .catch((err) => { log(`admin: ${err?.stack ?? err}`); res.statusCode = 500; res.end('{"error":"internal"}'); });
      return;
    }
    res.setHeader('Content-Type', 'application/json');
    res.setHeader('X-Content-Type-Options', 'nosniff');
    if (url.pathname !== '/') { res.statusCode = 404; return res.end('{"error":"not_found"}'); }
    res.end(JSON.stringify({ service: SERVICE, proto: PROTOCOL, switch_only: true, sockets: host.conns.size }));
  });

  server.on('upgrade', (req, socket) => {
    const ip = clientAddress(req, trustProxy);
    const country = trustProxy ? String(req.headers['cf-ipcountry'] ?? '') : '';
    const first = lobby.admit(ip, country || null);
    if (!first) {
      socket.end('HTTP/1.1 429 Too Many Requests\r\nConnection: close\r\n\r\n');
      return;
    }
    let conn = null;
    const transport = upgrade(req, socket, {
      maxMessage: INCIDENT.frameChars,
      // The Worker has the runtime answer this without waking the object; here it is just as cheap to answer at once.
      onText(text) {
        if (text === 'ping') { conn.notePing(); return transport.send('pong'); }
        lobby.message(conn, text);
      },
      onBinary(bytes) { lobby.relay(conn, new Uint8Array(bytes)); },
      onClose() {
        if (!conn) return;
        lobby.closed(conn);
        host.conns.delete(conn);
      },
    });
    if (!transport) {
      socket.end('HTTP/1.1 400 Bad Request\r\nConnection: close\r\n\r\n');
      return;
    }
    conn = new LocalConn(host, transport);
    conn.setAttachment(first);
    host.conns.add(conn);
  });

  return new Promise((resolve) => {
    server.listen(port, address, () => resolve({
      port: server.address().port,
      lobby,
      host,
      close: () => new Promise((done) => {
        for (const conn of host.conns) conn.close(1001, 'server stopping');
        server.close(() => { host.sql.close(); done(); });
        server.closeAllConnections?.();
      }),
    }));
  });
}

if (process.argv[1] && import.meta.url === `file://${process.argv[1]}`) {
  const { values } = parseArgs({ options: {
    host: { type: 'string', default: '0.0.0.0' },
    port: { type: 'string', default: '8790' },
    db: { type: 'string', default: ':memory:' },
    'admin-token': { type: 'string', default: '' },
    'trust-proxy': { type: 'boolean', default: false },
    'relay-daily-frames': { type: 'string', default: '0' },
  } });
  const adminToken = values['admin-token'] || process.env.DQP_ADMIN_TOKEN || '';
  const stamp = () => new Date().toISOString().slice(11, 23);
  const log = (text) => console.log(`${stamp()} ${text}`);
  if (!adminToken) log('warning: no admin token, so /admin refuses every request');
  const started = await startLobby({ host: values.host, port: Number(values.port), db: values.db, adminToken,
    trustProxy: values['trust-proxy'], relayDailyFrames: Number(values['relay-daily-frames']), log });
  log(`${SERVICE} on ws://${values.host}:${started.port}/ (database ${values.db})`);
  for (const signal of ['SIGINT', 'SIGTERM']) {
    process.on(signal, () => {
      log(`${signal}: closing`);
      started.close().then(() => process.exit(0));
    });
  }
}
