// Feed known dBFS levels through the same gate the player uses.
// Run with node --test tools/reel-pace-test.mjs or bun test.
import assert from 'node:assert/strict';
import test from 'node:test';
import { VoicePace } from './reel-mic.js';

function signal(pace, db, seconds, ...settings) {
  const count = Math.round(seconds * 48000 / 2048);
  return Array.from({length: count}, () =>
    pace.update(db, 2048 / 48000, ...settings));
}

test('quiet room and one sharp click keep normal speed', () => {
  const pace = new VoicePace();
  for (const [db, seconds] of [[-52, 2], [-3, .08], [-47, 2]])
    assert(signal(pace, db, seconds).every(x => x === 1));
});

test('a short comment eases down and recovers without stopping', () => {
  const pace = new VoicePace();
  const down = signal(pace, -25, 1);
  assert(down.at(-1) < .8);
  assert(down.every((x, i) => i === 0 || down[i - 1] >= x));
  const up = signal(pace, -62, 1.4);
  assert(up.every(x => x > 0));
  assert.equal(up.at(-1), 1);
});

test('join syllables, hold through a breath, resume gradually', () => {
  const pace = new VoicePace();
  for (let i = 0; i < 6; i++) {
    signal(pace, -26, .32);
    signal(pace, -60, .15);
  }
  assert(pace.held);
  assert(signal(pace, -57, .75).every(x => x === 0));
  assert(signal(pace, -28, 1).every(x => x === 0));
  assert(signal(pace, -57, 1.1).every(x => x === 0));
  const up = signal(pace, -57, 1);
  assert(up.some(x => x > 0 && x < .55));
  assert.equal(up.at(-1), 1);
});

test('manual play overrides this comment, then listens again', () => {
  const pace = new VoicePace();
  pace.reset(true);
  assert(signal(pace, -24, 5).every(x => x === 1));
  signal(pace, -50, 1.5);
  assert.equal(signal(pace, -28, 2.4).at(-1), 0);
});

test('threshold, hold and resume timings follow the controls', () => {
  const pace = new VoicePace();
  const play = (db, seconds) => signal(pace, db, seconds, -29, 1.3, 2);
  assert(play(-36, 4).every(x => x === 1));
  assert.equal(play(-18, 1.45).at(-1), 0);
  assert.equal(play(-60, 1.95).at(-1), 0);
  assert.equal(play(-60, 1).at(-1), 1);
});
