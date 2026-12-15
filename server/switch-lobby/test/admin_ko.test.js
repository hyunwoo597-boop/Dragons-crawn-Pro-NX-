// PS4NX: the Korean admin page served at /admin, and the English dashboard kept at /admin/full.
import assert from 'node:assert/strict';
import { test } from 'node:test';

import { handleAdmin, isAdminPath } from '../src/admin.js';
import { ADMIN_KO_HTML, ADMIN_KO_JS } from '../src/admin_ko_page.js';
import { makeLobby } from './harness.js';

const TOKEN = 'test-dashboard-token-0123456789abcdef';
const ENV = { DCP_DASHBOARD_TOKEN: TOKEN };
const metrics = {
  summary: async () => ({ live: {}, today: {} }),
  history: async () => ({}),
  incidents: async () => [],
  bans: async () => ({ bans: [] }),
  online: async () => ({ now: 0, players: [] }),
  addBan: async () => null,
  removeBan: async () => null,
};
const get = (path) => handleAdmin(new Request(`https://lobby.example${path}`), ENV, metrics);

test('/admin is the Korean page and /admin/full keeps the English dashboard', async () => {
  const ko = await get('/admin');
  assert.equal(ko.status, 200);
  const page = await ko.text();
  assert.ok(page.includes('lang="ko"') && page.includes('차단 목록'), 'the Korean page is served');
  assert.ok(!page.includes('Dashboard token'), 'no English login on it');

  const full = await get('/admin/full');
  assert.equal(full.status, 200);
  assert.ok((await full.text()).includes('Dashboard token'), 'the English dashboard is still reachable');

  for (const path of ['/admin/ko.css', '/admin/ko.js', '/admin/app.css', '/admin/app.js']) {
    assert.equal((await get(path)).status, 200, path);
  }
  assert.ok(isAdminPath('/admin/full') && isAdminPath('/admin/ko.js'));
});

test('the Korean page reads only its own endpoints and runs under the strict policy', () => {
  assert.deepEqual([...new Set([...ADMIN_KO_JS.matchAll(/api\('([^']+)/g)].map((m) => m[1]))].sort(),
    ['/admin/api/bans', '/admin/api/online', '/admin/api/summary']);
  assert.equal([...ADMIN_KO_JS.matchAll(/fetch\(/g)].length, 1);
  assert.ok(!/innerHTML|eval\(|new Function/.test(ADMIN_KO_JS));
  assert.ok(!/\son[a-z]+\s*=\s*"/i.test(ADMIN_KO_HTML), 'no inline handlers');
  assert.ok(ADMIN_KO_HTML.includes('/admin/ko.js') && ADMIN_KO_HTML.includes('/admin/ko.css'));
});

test('the online list names who is signed in, their address and whether they are already blocked', () => {
  const env = makeLobby();
  const a = env.connect('203.0.113.7', 'KR');
  assert.equal(a.hello({ name: 'NX_One', platform: 'NSW', version: '16.6' }).code, 'ok');
  const b = env.connect('198.51.100.9', 'US');
  assert.equal(b.hello({ name: 'NX_Two', platform: 'NSW', version: '16.6' }).code, 'ok');

  let players = env.lobby.onlineList().players;
  assert.deepEqual(players.map((p) => p.name).sort(), ['NX_One', 'NX_Two']);
  const one = players.find((p) => p.name === 'NX_One');
  assert.equal(one.ip, '203.0.113.7');
  assert.equal(one.country, 'KR');
  assert.equal(one.version, '16.6');
  assert.equal(one.banned, false);

  env.lobby.addBan('NX_Two', 'reported');
  players = env.lobby.onlineList().players;
  assert.equal(players.find((p) => p.name === 'NX_One').banned, false);
  // Their socket was closed with the ban; until it drops the row says so instead of hiding them.
  const two = players.find((p) => p.name === 'NX_Two');
  assert.ok(!two || two.banned === true);
  assert.equal(b.closedWith?.code, 4003);
});
