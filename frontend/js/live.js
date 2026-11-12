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
    maxNameLength: 64, maxSeconds: 1000, maxPitLoss: 1000000, minOvertakeGap: 0.001, maxPaceMs: 2000
  };

  const state = {
    status: 'checking',    // 'checking' | 'live' | 'offline': is the backend reachable
    source: 'bundle',      // 'bundle' | 'live': which race is on screen
    streaming: false,      // a race is being generated right now
    lapsReceived: 0, totalLaps: 0,
    pace: 500,             // the last pace used, remembered for the setup form
    limits: FALLBACK_LIMITS
  };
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
               ['maxStops', plain(config.maxStops)], ['pace', plain(config.pace)]);
    return pairs.map(function (p) { return encodeURIComponent(p[0]) + '=' + encodeURIComponent(p[1]); }).join('&');
  }

  let current = null;   // the stream in progress: { abort }

  /** Stop the race that is streaming, if any. The server notices the closed connection and stops too. */
  function cancel() {
    if (current) { current.abort(); current = null; }
  }

  /**
   * Run a race on the backend and receive it lap by lap (GET /api/stream, newline-delimited JSON).
   * Resolves once the race has started, with the partial bundle (`partial: true`, no laps yet). Each
   * lap is then appended to bundle.race.runs.*.laps and announced through BB.live.onChange
   * (state.lapsReceived). The rest arrives through the handlers:
   *   onComplete(bundle) the flag: the full bundle, identical to what /api/race returns
   *   onError(message)   the stream failed or ended early
   * Rejects with an Error carrying the server's own explanation if the race never started.
   * Starting a new stream cancels the previous one.
   */
  function stream(config, handlers) {
    cancel();
    const controller = new AbortController();
    const mine = { abort: function () { controller.abort(); } };
    current = mine;

    return new Promise(function (resolve, reject) {
      let started = false, finished = false, bundle = null;
      const startTimer = setTimeout(function () { controller.abort(); }, 30000);

      const fail = function (message) {
        if (finished) { return; }
        finished = true;
        clearTimeout(startTimer);
        if (current === mine) { current = null; }
        set({ streaming: false });
        if (started) { handlers.onError(message); } else { reject(new Error(message)); }
      };

      const onMessage = function (m) {
        if (m.type === 'start') {
          if (!m.meta || m.meta.version !== 1) { throw new Error('The backend sent a race this page cannot read (version ' + (m.meta ? m.meta.version : '?') + ').'); }
          const run = function (r) { return { overtake: r.overtake, drivers: r.drivers, laps: [] }; };
          bundle = { meta: m.meta, track: m.track, compounds: m.compounds, strategy: { optimal: m.optimal },
                     race: { runs: { overtakeOff: run(m.runs.overtakeOff), overtakeOn: run(m.runs.overtakeOn) } }, partial: true };
          started = true;
          clearTimeout(startTimer);
          set({ status: 'live', source: 'live', streaming: true, lapsReceived: 0, totalLaps: m.meta.laps, ms: null });
          resolve(bundle);
        } else if (m.type === 'lap') {
          bundle.race.runs.overtakeOff.laps.push(m.runs.overtakeOff);
          bundle.race.runs.overtakeOn.laps.push(m.runs.overtakeOn);
          set({ lapsReceived: m.lap });   // listeners (BB.live.onChange) see the new lap
        } else if (m.type === 'complete') {
          finished = true;
          if (current === mine) { current = null; }
          set({ streaming: false });
          handlers.onComplete(m.bundle);
        } else if (m.type === 'error') {
          throw new Error(m.message || 'The race failed on the backend.');
        }
      };

      (async function pump() {
        let response;
        try {
          response = await fetch(baseUrl() + '/api/stream?' + toQuery(config), { signal: controller.signal, cache: 'no-store' });
        } catch (e) {
          if (current === mine) { set({ status: 'offline' }); }
          fail('The backend did not answer. Is it running? Start it with: mingw32-make serve');
          return;
        }
        if (!response.ok) {
          let message = 'The backend refused the race (HTTP ' + response.status + ').';
          try { message = (await response.json()).error || message; } catch (e) { /* keep the generic message */ }
          fail(message);
          return;
        }
        const reader = response.body.getReader(), decoder = new TextDecoder();
        let buffer = '';
        try {
          for (;;) {
            const chunk = await reader.read();
            if (chunk.done) { break; }
            buffer += decoder.decode(chunk.value, { stream: true });
            let at;
            while ((at = buffer.indexOf('\n')) >= 0) {
              const line = buffer.slice(0, at);
              buffer = buffer.slice(at + 1);
              if (line !== '') { onMessage(JSON.parse(line)); }
              if (finished) { return; }
            }
          }
          fail('The backend stopped before the race finished.');
        } catch (e) {
          if (controller.signal.aborted && current !== mine) { return; }   // replaced by a newer race: not an error
          if (controller.signal.aborted) { set({ status: 'offline' }); }
          // A TypeError from the reader means the connection dropped (the backend stopped, or the network failed).
          fail(e instanceof TypeError ? 'The connection to the backend was lost.' : (e && e.message ? e.message : 'The race stream failed.'));
        }
      })();
    });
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
      // While a race is streaming the bundle has no stop-count table yet; the form keeps the default.
      maxStops: b.strategy.stopCounts ? Math.max(0, b.strategy.stopCounts.length - 1) : 3,
      pace: state.pace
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
    if (!isWhole(config.pace) || config.pace < 0 || config.pace > L.maxPaceMs) { out.push('Pace must be a whole number of milliseconds from 0 to ' + L.maxPaceMs + '.'); }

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
    stream: stream,
    cancel: cancel,
    toQuery: toQuery,
    validate: validate,
    configFromBundle: configFromBundle,
    rememberPace: function (pace) { state.pace = pace; },
    /** Called on every change of the connection or stream state. Returns the function that stops it. */
    onChange: function (fn) {
      listeners.push(fn);
      return function () { const i = listeners.indexOf(fn); if (i >= 0) { listeners.splice(i, 1); } };
    }
  };
})(window.BB = window.BB || {});
