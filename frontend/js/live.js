/* The connection to the C++ backend (`boxbox_serve`). It asks for a race and gets back the same
   JSON bundle the pages already read; nothing here computes anything about a race. */
(function (BB) {
  'use strict';

  /** Where the backend is when this page was opened from a file. */
  const FILE_BASE = 'http://127.0.0.1:8080';

  /** The server's limits, mirrored so mistakes are caught before a request is sent. The server
      sends the real ones (GET /api/defaults) and stays the authority. */
  const FALLBACK_LIMITS = {
    minLaps: 1, maxLaps: 300, maxCompounds: 6, maxSectors: 8, maxStops: 4, maxStint: 200,
    maxNameLength: 64, maxSeconds: 1000, maxPitLoss: 1000000, minOvertakeGap: 0.001
  };

  const state = { status: 'checking', source: 'bundle', ms: null, limits: FALLBACK_LIMITS };
  const listeners = [];
  function set(patch) {
    Object.keys(patch).forEach(function (k) { state[k] = patch[k]; });
    listeners.slice().forEach(function (fn) { fn(state); });
  }

  /** Same origin when the backend served this page; the default address when opened from a file;
      `?server=http://127.0.0.1:9000` overrides both. */
  function baseUrl() {
    const param = new URLSearchParams(location.search).get('server');
    if (param) { return param.replace(/\/+$/, ''); }
    return location.protocol === 'file:' ? FILE_BASE : '';
  }

  async function request(path, timeoutMs) {
    const controller = new AbortController();
    const timer = setTimeout(function () { controller.abort(); }, timeoutMs);
    try {
      return await fetch(baseUrl() + path, { signal: controller.signal, cache: 'no-store' });
    } finally {
      clearTimeout(timer);
    }
  }

  /** Is the backend up? Updates the status; never throws. */
  async function probe() {
    try {
      const response = await request('/api/health', 1500);
      const body = response.ok ? await response.json() : null;
      if (!body || body.ok !== true) { throw new Error('unhealthy'); }
      set({ status: 'live' });
      return true;
    } catch (e) {
      set({ status: 'offline' });
      return false;
    }
  }

  /** The default race and the real limits. Throws if the backend cannot be reached. */
  async function defaults() {
    const response = await request('/api/defaults', 5000);
    if (!response.ok) { throw new Error('The backend could not give its defaults (HTTP ' + response.status + ').'); }
    const config = await response.json();
    if (config.limits) { set({ limits: config.limits }); }
    return config;
  }

  const plain = function (n) { return String(n); };

  /** The query string for a race config (numbers, so each field is exactly what was validated). */
  function toQuery(config) {
    const pairs = [
      ['track', config.track], ['laps', plain(config.laps)], ['pitLoss', plain(config.pitLoss)]
    ];
    config.sectors.forEach(function (s) { pairs.push(['sector', s.name + ':' + plain(s.seconds)]); });
    config.compounds.forEach(function (c) {
      pairs.push(['compound', [c.name, plain(c.basePace), plain(c.degradationPerLap), plain(c.maxStintLaps),
                               plain(c.cliffLap), plain(c.cliffDegradationPerLap)].join(':')]);
    });
    pairs.push(['minGap', plain(config.overtake.minGap)], ['passMargin', plain(config.overtake.passMargin)],
               ['maxStops', plain(config.maxStops)]);
    return pairs.map(function (p) { return encodeURIComponent(p[0]) + '=' + encodeURIComponent(p[1]); }).join('&');
  }

  /**
   * Run a race on the backend. Resolves { bundle, ms }; rejects with an Error whose message is the
   * server's own explanation (or says the backend is not reachable).
   */
  async function start(config) {
    let response;
    try {
      response = await request('/api/race?' + toQuery(config), 180000);
    } catch (e) {
      set({ status: 'offline' });
      throw new Error('The backend did not answer. Is it running? Start it with: mingw32-make serve');
    }
    const text = await response.text();
    if (!response.ok) {
      let message = 'The backend refused the race (HTTP ' + response.status + ').';
      try { message = JSON.parse(text).error || message; } catch (e) { /* keep the generic message */ }
      throw new Error(message);
    }
    let bundle;
    try { bundle = JSON.parse(text); } catch (e) { throw new Error('The backend sent something that is not JSON.'); }
    if (!bundle || !bundle.meta || bundle.meta.version !== 1) {
      throw new Error('The backend sent a bundle this page cannot read (version ' + (bundle && bundle.meta ? bundle.meta.version : '?') + ').');
    }
    const ms = Number(response.headers.get('X-Compute-Ms'));
    set({ status: 'live', source: 'live', ms: Number.isFinite(ms) ? ms : null });
    return { bundle: bundle, ms: state.ms };
  }

  /** The race config that produced a bundle, so the setup form can show what is on screen. */
  function configFromBundle(b) {
    const on = b.race && b.race.runs && b.race.runs.overtakeOn ? b.race.runs.overtakeOn.overtake : { minGap: 0.5, passMargin: 1 };
    return {
      track: b.track.name, laps: b.meta.laps, pitLoss: b.meta.pitLoss,
      sectors: b.track.sectors.map(function (s) { return { name: s.name, seconds: s.baseTime }; }),
      compounds: b.compounds.map(function (c) {
        return { name: c.name, basePace: c.basePace, degradationPerLap: c.degradationPerLap, maxStintLaps: c.maxStintLaps,
                 cliffLap: c.cliffLap, cliffDegradationPerLap: c.cliffDegradationPerLap };
      }),
      overtake: { minGap: on.minGap, passMargin: on.passMargin },
      maxStops: Math.max(0, (b.strategy.stopCounts ? b.strategy.stopCounts.length : 4) - 1)
    };
  }

  const isWhole = function (n) { return Number.isInteger(n); };
  const badName = function (s) { return typeof s !== 'string' || s.length === 0 || /[:\u0000-\u001f]/.test(s); };

  /** Problems with a config, as sentences naming the field. Empty means it can be sent. */
  function validate(config, limits) {
    const L = limits || state.limits, out = [];
    const num = function (v) { return typeof v === 'number' && Number.isFinite(v); };
    const range = function (v, lo, hi, label) { if (!num(v) || v < lo || v > hi) { out.push(label + ' must be a number from ' + lo + ' to ' + hi + '.'); return false; } return true; };

    if (!config.track || config.track.length > L.maxNameLength) { out.push('Track name must be 1 to ' + L.maxNameLength + ' characters.'); }
    if (!isWhole(config.laps) || config.laps < L.minLaps || config.laps > L.maxLaps) { out.push('Laps must be a whole number from ' + L.minLaps + ' to ' + L.maxLaps + '.'); }
    range(config.pitLoss, 0, L.maxPitLoss, 'Pit loss');

    if (config.sectors.length < 1 || config.sectors.length > L.maxSectors) { out.push('Use 1 to ' + L.maxSectors + ' sectors.'); }
    config.sectors.forEach(function (s, i) {
      if (badName(s.name) || s.name.length > 16) { out.push('Sector ' + (i + 1) + ': the name must be 1 to 16 characters, with no colon.'); }
      range(s.seconds, 0, L.maxSeconds, 'Sector ' + (i + 1) + ' time');
    });

    if (config.compounds.length < 1 || config.compounds.length > L.maxCompounds) { out.push('Use 1 to ' + L.maxCompounds + ' tire compounds.'); }
    config.compounds.forEach(function (c, i) {
      const w = 'Compound ' + (i + 1) + ' ';
      if (badName(c.name) || c.name.length > 16) { out.push(w + 'name must be 1 to 16 characters, with no colon.'); }
      range(c.basePace, -100, 100, w + 'base pace');
      range(c.degradationPerLap, 0, 10, w + 'wear per lap');
      if (!isWhole(c.maxStintLaps) || c.maxStintLaps < 1 || c.maxStintLaps > L.maxStint) { out.push(w + 'max stint must be a whole number from 1 to ' + L.maxStint + '.'); }
      if (!isWhole(c.cliffLap) || c.cliffLap < -1 || c.cliffLap > L.maxStint) { out.push(w + 'cliff lap must be a whole number from -1 (no cliff) to ' + L.maxStint + '.'); }
      range(c.cliffDegradationPerLap, 0, 10, w + 'cliff wear');
    });

    if (!(num(config.overtake.minGap) && config.overtake.minGap >= L.minOvertakeGap && config.overtake.minGap <= L.maxSeconds)) { out.push('Overtake gap must be a number from ' + L.minOvertakeGap + ' to ' + L.maxSeconds + '.'); }
    range(config.overtake.passMargin, 0, L.maxSeconds, 'Pass margin');
    if (!isWhole(config.maxStops) || config.maxStops < 0 || config.maxStops > L.maxStops) { out.push('Max stops must be a whole number from 0 to ' + L.maxStops + '.'); }

    // A lap that takes no time is not a race (the server checks this too).
    if (out.length === 0) {
      const base = config.sectors.reduce(function (sum, s) { return sum + s.seconds; }, 0);
      config.compounds.forEach(function (c) {
        if (!(base + c.basePace > 0)) { out.push('Compound ' + c.name + ': its base pace would make a fresh lap take no time. The sectors add up to ' + base + ' s.'); }
      });
    }
    return out;
  }

  BB.live = {
    state: state,
    baseUrl: baseUrl,
    probe: probe,
    defaults: defaults,
    start: start,
    toQuery: toQuery,
    validate: validate,
    configFromBundle: configFromBundle,
    markBundle: function () { set({ source: 'bundle', ms: null }); },
    onChange: function (fn) { listeners.push(fn); }
  };
})(window.BB = window.BB || {});
