'use strict';

const assert = require('node:assert/strict');
const { test } = require('node:test');
const { create } = require('../resources/remote/connection.js');

function fixture(options = {}) {
  let now = 1000, id = 0;
  const events = [], reads = [], timers = new Map();
  const client = create((signal) => new Promise((resolve, reject) => reads.push({ signal, resolve, reject })),
    (event) => events.push(event), {
      now: () => now, random: () => 0.5,
      setTimer: (fn, delay) => { timers.set(++id, { fn, at: now + delay }); return id; },
      clearTimer: (token) => timers.delete(token), ...options,
    });
  const advance = (by) => {
    const end = now + by;
    for (;;) {
      const next = [...timers].sort((a, b) => a[1].at - b[1].at)[0];
      if (!next || next[1].at > end) break;
      timers.delete(next[0]);
      now = next[1].at;
      next[1].fn();
    }
    now = end;
  };
  const state = () => events.at(-1).phase;
  const resolve = async (index, seq, epoch = 'station-a') => {
    reads[index].resolve({ epoch, seq, now: { id: 123 } });
    await Promise.resolve();
  };
  return { client, events, reads, timers, advance, state, resolve };
}

test('one request, then timeout and bounded backoff before accepting fresh state', async () => {
  const f = fixture({ timeoutMs: 100, minRetryMs: 200, maxRetryMs: 300, retryLimit: 2 });
  f.client.resume();
  f.client.resume();
  assert.equal(f.reads.length, 1);
  assert.equal(f.state(), 'connecting');
  f.advance(100);
  assert.equal(f.reads[0].signal.aborted, true);
  assert.equal(f.state(), 'reconnecting');
  assert.equal(f.client.fresh(), false);
  f.advance(199);
  assert.equal(f.reads.length, 1);
  f.advance(1);
  f.advance(100);
  f.advance(299);
  assert.equal(f.reads.length, 2);
  f.advance(1);
  f.advance(100);
  assert.equal(f.state(), 'disconnected');
  f.advance(30000);
  assert.equal(f.reads.length, 3);
  f.client.resume();
  await f.resolve(3, 1);
  assert.equal(f.client.fresh(), true);
});

test('suspension and network changes abandon an outstanding response and require full resync', async () => {
  const f = fixture();
  f.client.resume();
  await f.resolve(0, 5);
  assert.equal(f.client.fresh(), true);
  f.advance(1000);
  f.client.suspend();
  assert.equal(f.reads[1].signal.aborted, true);
  assert.equal(f.timers.size, 0);
  assert.equal(f.client.fresh(), false);
  f.client.resume();
  await f.resolve(1, 6);
  assert.equal(f.client.fresh(), false);
  await f.resolve(2, 1, 'station-restarted');
  assert.equal(f.client.fresh(), true);
  assert.equal(f.events.at(-1).snapshot.seq, 1);
});

test('lower or equal revision within one server epoch stops controls', async () => {
  const f = fixture();
  f.client.resume();
  await f.resolve(0, 7);
  f.advance(1000);
  await f.resolve(1, 7);
  assert.equal(f.state(), 'reconnecting');
  assert.equal(f.client.fresh(), false);
  f.advance(1000);
  await f.resolve(2, 6);
  assert.equal(f.client.fresh(), false);
});

test('blocked or revoked devices do not enter automatic retries', async () => {
  const f = fixture();
  f.client.resume();
  f.reads[0].reject(Object.assign(new Error('device'), { terminal: true }));
  await Promise.resolve();
  assert.equal(f.state(), 'disconnected');
  f.advance(30000);
  f.client.suspend();
  f.client.resume();
  assert.equal(f.reads.length, 1);
});

test('playback readings interpolate only fresh playing decks and clamp to the cue interval', () => {
  const { reading } = require('../resources/remote/connection.js');
  const deck = { durMs: 5000, posMs: 1200, playing: true, transitionMs: 4000 };
  assert.deepEqual(reading(deck, 300, true), { elapsed: 1500, remaining: 3500, fraction: .3, transition: 2500 });
  assert.equal(reading(deck, 10000, true).remaining, 0);
  assert.equal(reading({ ...deck, playing: false }, 2000, true).elapsed, 1200);
  assert.equal(reading({ ...deck, posMs: 3100 }, 0, true).elapsed, 3100);
  assert.equal(reading(deck, 200, false), null);
});
