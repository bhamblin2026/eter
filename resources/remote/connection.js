'use strict';

((root) => {
  const defaults = { activeMs: 1000, idleMs: 3000, minRetryMs: 1000, maxRetryMs: 30000,
    retryLimit: 8, timeoutMs: 4000, maxAgeMs: 5000, random: Math.random, now: Date.now,
    setTimer: (fn, delay) => setTimeout(fn, delay), clearTimer: (timer) => clearTimeout(timer) };

  function create(read, changed, options = {}) {
    const cfg = { ...defaults, ...options };
    let phase = 'disconnected', timer, deadline, request, enabled = false, attempt = 0;
    let snapshot, receivedAt = 0, last, terminal = false;

    function fresh() {
      const age = cfg.now() - receivedAt;
      return phase === 'connected' && age >= 0 && age < cfg.maxAgeMs;
    }

    function status(value, error) {
      phase = value;
      changed({ phase, snapshot, receivedAt, error });
    }

    function schedule(delay) { timer = cfg.setTimer(poll, delay); }

    function failure(error) {
      if (attempt >= cfg.retryLimit) {
        enabled = false;
        status('disconnected', error);
        return;
      }
      if (error && error.terminal) {
        terminal = true;
        status('disconnected', error);
        return;
      }
      const limit = Math.min(cfg.maxRetryMs, cfg.minRetryMs * 2 ** Math.min(attempt++, 20));
      status('reconnecting', error);
      schedule(Math.min(cfg.maxRetryMs, Math.round(limit * (0.75 + 0.5 * cfg.random()))));
    }

    async function poll() {
      timer = undefined;
      if (!enabled || terminal || request) return;
      if (!fresh() && phase === 'connected') status('reconnecting');
      const current = new AbortController();
      request = current;
      const timeout = deadline = cfg.setTimer(() => {
        if (request !== current) return;
        request = undefined;
        current.abort();
        failure(new Error('Request timed out'));
      }, cfg.timeoutMs);
      try {
        const state = await read(current.signal);
        if (request !== current) return;
        if (!state || typeof state.epoch !== 'string' || !state.epoch || !Number.isSafeInteger(state.seq)
            || state.seq <= 0 || (last && state.epoch === last.epoch && state.seq <= last.seq)) {
          throw new Error('Invalid or outdated station state');
        }
        last = snapshot = state;
        receivedAt = cfg.now();
        attempt = 0;
        status('connected');
        schedule(state.now ? cfg.activeMs : cfg.idleMs);
      } catch (error) {
        if (request === current) failure(error);
      } finally {
        cfg.clearTimer(timeout);
        if (request === current) request = undefined;
      }
    }

    function suspend() {
      enabled = false;
      cfg.clearTimer(timer);
      cfg.clearTimer(deadline);
      timer = deadline = undefined;
      const previous = request;
      request = undefined;
      if (previous) previous.abort();
      status('disconnected');
    }

    function resume() {
      if (terminal || enabled) return;
      enabled = true;
      attempt = 0;
      status(last ? 'reconnecting' : 'connecting');
      poll();
    }

    return { fresh, resume, suspend };
  }

  function reading(deck, elapsedMs, fresh) {
    if (!fresh || !deck || !Number.isFinite(deck.posMs) || !Number.isFinite(deck.durMs) || deck.durMs <= 0) return null;
    const elapsed = Math.min(deck.durMs, Math.max(0, deck.posMs) + (deck.playing === true ? Math.max(0, elapsedMs) : 0));
    return { elapsed, remaining: deck.durMs - elapsed, fraction: elapsed / deck.durMs,
      transition: deck.playing === true && Number.isFinite(deck.transitionMs) ?
        Math.max(0, deck.transitionMs - elapsed) : null };
  }

  if (typeof module === 'object' && module.exports) module.exports = { create, reading };
  else root.EterRemoteConnection = { create, reading };
})(globalThis);
