// PS4NX: the Switch lobby runs on the Workers free plan, where every relay frame is one request against a daily account
// quota. These tests hold the lobby to a daily frame budget: past it the relay is refused and announced as
// unsupported, while rooms, friends and the rest of the lobby stay reachable.
import assert from 'node:assert/strict';
import { test } from 'node:test';

import { Lobby } from '../src/lobby.js';
import { RELAY, encodeRelayFrame, roomToken, utcDay } from '../src/relay.js';
import { ROOM, makeLobby } from './harness.js';

let nextIp = 1;
const address = () => `198.19.${nextIp >> 8}.${nextIp++ & 0xff}`;

function pair(env) {
  const a = env.connect(address()); assert.equal(a.hello({ relay: true, online_protocol: 1 }).code, 'ok');
  const b = env.connect(address()); assert.equal(b.hello({ relay: true, online_protocol: 1 }).code, 'ok');
  const created = a.call('room.create', ROOM);
  a.me = created.me; b.me = b.call('room.join', { room: created.room.id }).me;
  return { a, b, token: roomToken(created.room.key) };
}

const payload = new Uint8Array(32);
const frames = (env) => Number(env.host.sql.get('SELECT frames FROM relay_budget WHERE day = ?',
  utcDay(env.host.now()))?.frames || 0);

test('the relay stops at the daily frame budget and the lobby stays usable', () => {
  const env = makeLobby({ relayDailyFrames: 50, log: () => {} });
  const { a, b, token } = pair(env);
  for (let i = 0; i < 80; i += 1) a.relay(encodeRelayFrame(token, b.me, i, payload));
  assert.equal(b.binary.length, 50, 'exactly the budget is forwarded');
  // The socket is not punished: it asked for something the deployment cannot afford, which is not the sender's doing.
  assert.ok(!a.closedWith);
  assert.equal(a.call('room.search', { world: 1 }).code, 'ok', 'the lobby still answers');
});

test('a spent budget is announced to the next client as no relay support', () => {
  const env = makeLobby({ relayDailyFrames: 4, log: () => {} });
  const { a, b, token } = pair(env);
  assert.equal(env.connect(address()).hello({ relay: true, online_protocol: 1 }).capabilities.relay_supported, true);
  for (let i = 0; i < 4; i += 1) a.relay(encodeRelayFrame(token, b.me, i, payload));
  const late = env.connect(address()).hello({ relay: true, online_protocol: 1 });
  assert.equal(late.code, 'ok', 'signing in still works');
  assert.equal(late.capabilities.relay_supported, false);
});

test('the day total survives hibernation, so a restart does not refill the budget', () => {
  const env = makeLobby({ relayDailyFrames: 200, log: () => {} });
  const { a, b, token } = pair(env);
  for (let i = 0; i < RELAY.dailyFlushEvery + 10; i += 1) a.relay(encodeRelayFrame(token, b.me, i, payload));
  assert.ok(frames(env) >= RELAY.dailyFlushEvery, 'the running total is written as the frames pass');
  // A woken object reads the day's total back instead of starting again at zero.
  const woken = new Lobby(env.host, { relayDailyFrames: 200 });
  assert.equal(woken.relays.today().stored, frames(env));
});

test('no daily limit leaves the relay exactly as it was', () => {
  const env = makeLobby({ relayDailyFrames: 0, log: () => {} });
  const { a, b, token } = pair(env);
  // Under the per-connection burst, so only the daily budget is in question here.
  const many = 500;
  for (let i = 0; i < many; i += 1) a.relay(encodeRelayFrame(token, b.me, i, payload));
  assert.equal(b.binary.length, many);
  assert.equal(frames(env), 0, 'nothing is written when the budget is off');
});
