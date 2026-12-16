// PS4NX: node/server.js is the lobby on a plain virtual machine instead of Cloudflare Workers. The lobby's own rules are
// covered by the rest of the suite; what is tested here is the front door this file adds — the service answer, the
// ping the Worker had its runtime answer, the Switch-only gate over a real socket, and the admin routes.
import assert from 'node:assert/strict';
import { after, before, test } from 'node:test';

import { startLobby } from '../node/server.js';

const TOKEN = '0123456789abcdef0123456789abcdef';
let server; let origin; let ws;

before(async () => {
  server = await startLobby({ host: '127.0.0.1', port: 0, db: ':memory:', adminToken: TOKEN });
  origin = `127.0.0.1:${server.port}`;
  ws = `ws://${origin}/`;
});
after(() => server.close());

// One socket that answers in order, the way the real client talks to the lobby.
function connect() {
  return new Promise((ok) => {
    const socket = new WebSocket(ws);
    const waiting = [];
    socket.onmessage = (e) => waiting.shift()?.(e.data);
    socket.onopen = () => ok({
      socket,
      send: (text) => new Promise((done) => { waiting.push(done); socket.send(text); }),
      call: (body) => new Promise((done) => { waiting.push((t) => done(JSON.parse(t))); socket.send(JSON.stringify(body)); }),
    });
  });
}
const hello = (client, fields) => client.call({ op: 'hello', seq: 1, proto: 1, game: 'CUSA10209-1.00',
  account: '1000', secret: 'ab'.repeat(32), name: 'Luka', platform: 'NSW', relay: true, online_protocol: 1, ...fields });

test('the service answer names the Switch-only lobby', async () => {
  const body = await (await fetch(`http://${origin}/`)).json();
  assert.equal(body.service, 'dqp-nx-lobby');
  assert.equal(body.switch_only, true);
  assert.equal(typeof body.proto, 'number');
});

test('a keepalive is answered without reaching the lobby', async () => {
  const client = await connect();
  assert.equal(await client.send('ping'), 'pong');
  client.socket.close();
});

test('a Switch client signs in and a PC client is refused over a real socket', async () => {
  const nsw = await connect();
  const ok = await hello(nsw, {});
  assert.equal(ok.code, 'ok');
  assert.equal(ok.capabilities.relay_supported, true, 'a machine has no daily relay budget');
  assert.equal((await nsw.call({ op: 'room.search', seq: 2, world: 1 })).code, 'ok');
  nsw.socket.close();

  const pc = await connect();
  const refused = await hello(pc, { game: 'CUSA10454-1.00', account: '2000', secret: 'cd'.repeat(32),
    name: 'PC', platform: 'Windows' });
  assert.equal(refused.code, 'switch_only');
  pc.socket.close();
});

test('the Korean admin page is served and its API wants the token', async () => {
  const page = await fetch(`http://${origin}/admin`);
  assert.equal(page.status, 200);
  assert.match(page.headers.get('content-type'), /text\/html/);

  assert.equal((await fetch(`http://${origin}/admin/api/online`)).status, 401);
  const online = await fetch(`http://${origin}/admin/api/online`, { headers: { Authorization: `Bearer ${TOKEN}` } });
  assert.equal(online.status, 200);
  assert.deepEqual((await online.json()).players, []);

  const bans = await fetch(`http://${origin}/admin/api/bans`, { headers: { Authorization: `Bearer ${TOKEN}` } });
  assert.deepEqual((await bans.json()).bans, []);
});

test('anything else is not found', async () => {
  assert.equal((await fetch(`http://${origin}/whatever`)).status, 404);
});
