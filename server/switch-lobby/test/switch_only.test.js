// PS4NX: the Switch-only deployment refuses every other platform at hello.
import assert from 'node:assert/strict';
import { test } from 'node:test';

import { makeLobby } from './harness.js';

test('switch-only lobby greets NSW and refuses the rest', () => {
  const env = makeLobby({ switchOnly: true });
  assert.equal(env.connect('203.0.113.7').hello({ platform: 'NSW' }).code, 'ok');
  for (const platform of ['Windows', 'Linux', 'Android', 'Steam Deck', 'nsw', '']) {
    const refused = env.connect('203.0.113.8').hello({ platform });
    assert.equal(refused.code, 'switch_only', `platform ${JSON.stringify(platform)} must be refused`);
  }
});

test('an ordinary lobby still takes every platform', () => {
  const env = makeLobby();
  for (const platform of ['NSW', 'Windows', 'Android', '']) {
    assert.equal(env.connect('203.0.113.9').hello({ platform }).code, 'ok');
  }
});
