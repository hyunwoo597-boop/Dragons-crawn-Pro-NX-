// PS4NX: the admin ban list — players reported for cheating are shut out by account or by online name.
import assert from 'node:assert/strict';
import { test } from 'node:test';

import { makeLobby } from './harness.js';

test('a banned account cannot sign in again, and is cut off at once', () => {
  const env = makeLobby();
  const client = env.connect('203.0.113.7');
  const hello = client.hello({ name: 'Cheater' });
  assert.equal(hello.code, 'ok');

  const added = env.lobby.addBan(hello.account, 'reported for cheating');
  assert.equal(added.kind, 'account');
  assert.equal(client.closedWith?.code, 4003);

  const again = env.connect('203.0.113.7');
  const refused = again.hello({ account: hello.account, name: 'Cheater' });
  assert.equal(refused.code, 'banned');
  assert.equal(refused.reason, 'reported for cheating');
});

test('a banned name keeps that name out whatever account it comes from', () => {
  const env = makeLobby();
  assert.equal(env.lobby.addBan('NX_Cheater', 'reported').kind, 'name');
  assert.equal(env.connect('203.0.113.8').hello({ name: 'NX_Cheater' }).code, 'banned');
  assert.equal(env.connect('203.0.113.8').hello({ name: 'nx_cheater' }).code, 'banned', 'case does not matter');
  assert.equal(env.connect('203.0.113.9').hello({ name: 'NX_Someone' }).code, 'ok');
});

test('the list shows the bans and lifting one lets the player back in', () => {
  const env = makeLobby();
  env.lobby.addBan('NX_One', 'first');
  env.lobby.addBan('NX_Two', 'second');
  const list = env.lobby.banList().bans;
  assert.equal(list.length, 2);
  assert.deepEqual(list.map((b) => b.label).sort(), ['NX_One', 'NX_Two']);

  assert.equal(env.connect('203.0.113.7').hello({ name: 'NX_One' }).code, 'banned');
  assert.equal(env.lobby.removeBan('n:nx_one').label, 'NX_One');
  assert.equal(env.connect('203.0.113.7').hello({ name: 'NX_One' }).code, 'ok');
  assert.equal(env.lobby.removeBan('n:nx_one'), null, 'lifting it twice changes nothing');
  assert.equal(env.lobby.banList().bans.length, 1);
});

test('banning the same target again only updates the reason', () => {
  const env = makeLobby();
  env.lobby.addBan('NX_One', 'first');
  env.lobby.addBan('NX_One', 'second');
  const list = env.lobby.banList().bans;
  assert.equal(list.length, 1);
  assert.equal(list[0].reason, 'second');
});

test('an empty target is refused', () => {
  const env = makeLobby();
  assert.equal(env.lobby.addBan('   ', 'why'), null);
  assert.equal(env.lobby.banList().bans.length, 0);
});
