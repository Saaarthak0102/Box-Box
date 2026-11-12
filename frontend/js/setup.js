/* The Race setup drawer: the inputs a race is computed from. It collects numbers and hands them to
   BB.live; it computes nothing about the race itself. */
(function (BB) {
  'use strict';

  const esc = BB.esc;
  let root = null;        // the drawer element, created on first open
  let working = null;     // the config being edited
  let opener = null;      // the element to give focus back to
  let busy = false;
  let handlers = null;    // set by app.js: onStart(partialBundle), onComplete(bundle), onError(message)

  const num = function (text) { return String(text).trim() === '' ? NaN : Number(text); };

  function field(label, attrs, value, hint) {
    return '<label class="fld"><span class="fld-l">' + esc(label) + '</span>' +
      '<input ' + attrs + ' value="' + esc(String(value)) + '" autocomplete="off" spellcheck="false">' +
      (hint ? '<span class="fld-h">' + esc(hint) + '</span>' : '') + '</label>';
  }

  /** Read the form back into a config (numbers that fail to parse become NaN and are reported). */
  function readForm() {
    const q = function (sel) { return root.querySelector(sel); };
    const config = {
      track: q('[data-f="track"]').value.trim(),
      laps: num(q('[data-f="laps"]').value),
      pitLoss: num(q('[data-f="pitLoss"]').value),
      sectors: [], compounds: [],
      overtake: { minGap: num(q('[data-f="minGap"]').value), passMargin: num(q('[data-f="passMargin"]').value) },
      maxStops: num(q('[data-f="maxStops"]').value),
      pace: num(q('[data-f="pace"]').value)
    };
    root.querySelectorAll('[data-sector]').forEach(function (row) {
      config.sectors.push({ name: row.querySelector('[data-k="name"]').value.trim(), seconds: num(row.querySelector('[data-k="seconds"]').value) });
    });
    root.querySelectorAll('[data-comp]').forEach(function (row) {
      const get = function (k) { return row.querySelector('[data-k="' + k + '"]').value; };
      config.compounds.push({
        name: get('name').trim(), basePace: num(get('basePace')), degradationPerLap: num(get('deg')),
        maxStintLaps: num(get('stint')), cliffLap: num(get('cliffLap')), cliffDegradationPerLap: num(get('cliffDeg'))
      });
    });
    return config;
  }

  function render() {
    const L = BB.live.state.limits, c = working;
    const sectors = c.sectors.map(function (s, i) {
      return '<div class="row" data-sector="' + i + '">' +
        field('Name', 'data-k="name" maxlength="16" aria-label="Sector ' + (i + 1) + ' name"', s.name) +
        field('Seconds', 'data-k="seconds" inputmode="decimal" aria-label="Sector ' + (i + 1) + ' seconds"', s.seconds) +
        '<button class="mini" type="button" data-remove-sector="' + i + '" aria-label="Remove sector ' + (i + 1) + '"' +
          (c.sectors.length <= 1 ? ' disabled' : '') + '>Remove</button></div>';
    }).join('');
    const compounds = c.compounds.map(function (k, i) {
      const n = 'Compound ' + (i + 1) + ' ';
      return '<div class="row comp" data-comp="' + i + '">' +
        field('Name', 'data-k="name" maxlength="16" aria-label="' + n + 'name"', k.name) +
        field('Base pace', 'data-k="basePace" inputmode="decimal" aria-label="' + n + 'base pace"', k.basePace, 's vs track') +
        field('Wear / lap', 'data-k="deg" inputmode="decimal" aria-label="' + n + 'wear per lap"', k.degradationPerLap, 's per lap') +
        field('Max stint', 'data-k="stint" inputmode="numeric" aria-label="' + n + 'max stint"', k.maxStintLaps, 'laps') +
        field('Cliff lap', 'data-k="cliffLap" inputmode="numeric" aria-label="' + n + 'cliff lap"', k.cliffLap, '-1 = none') +
        field('Cliff wear', 'data-k="cliffDeg" inputmode="decimal" aria-label="' + n + 'cliff wear"', k.cliffDegradationPerLap, 's per lap') +
        '<button class="mini" type="button" data-remove-comp="' + i + '" aria-label="Remove compound ' + (i + 1) + '"' +
          (c.compounds.length <= 1 ? ' disabled' : '') + '>Remove</button></div>';
    }).join('');

    root.querySelector('.dr-body').innerHTML =
      '<section><h3>Race</h3><div class="grid3">' +
        field('Track name', 'data-f="track" maxlength="' + L.maxNameLength + '"', c.track) +
        field('Laps', 'data-f="laps" inputmode="numeric"', c.laps, L.minLaps + ' to ' + L.maxLaps) +
        field('Pit loss', 'data-f="pitLoss" inputmode="decimal"', c.pitLoss, 'seconds per stop') +
      '</div></section>' +
      '<section><h3>Track sectors</h3>' + sectors +
        '<button class="mini add" type="button" data-add-sector' + (c.sectors.length >= L.maxSectors ? ' disabled' : '') + '>Add sector</button></section>' +
      '<section><h3>Tire compounds</h3>' + compounds +
        '<button class="mini add" type="button" data-add-comp' + (c.compounds.length >= L.maxCompounds ? ' disabled' : '') + '>Add compound</button></section>' +
      '<section><h3>Strategy and overtaking</h3><div class="grid3">' +
        field('Max stops', 'data-f="maxStops" inputmode="numeric"', c.maxStops, '0 to ' + L.maxStops) +
        field('Overtake gap', 'data-f="minGap" inputmode="decimal"', c.overtake.minGap, 's, within this a car can pass') +
        field('Pass margin', 'data-f="passMargin" inputmode="decimal"', c.overtake.passMargin, 's faster needed') +
      '</div></section>' +
      '<section><h3>Live race</h3><div class="grid3">' +
        field('Pace', 'data-f="pace" inputmode="numeric"', c.pace, '0 to ' + L.maxPaceMs + ' ms between laps; 0 is as fast as it computes') +
      '</div></section>';
    refreshStatus();
  }

  function refreshStatus() {
    if (!root) { return; }
    const st = BB.live.state, start = root.querySelector('[data-act="start"]');
    const offline = st.status !== 'live';
    root.querySelector('.dr-conn').innerHTML = offline
      ? '<b class="bad">Backend not reachable.</b> Start it in a terminal from the project folder with <code>mingw32-make serve</code>, then press Retry.'
      : '<b class="good">Backend connected.</b> Start runs the optimizer, both race replays and every analysis in C++.';
    root.querySelector('[data-act="retry"]').hidden = !offline;
    start.disabled = offline || busy;
    start.textContent = busy ? 'Running…' : 'Start race';
    root.querySelectorAll('input').forEach(function (el) { el.disabled = busy; });
    const defaults = root.querySelector('[data-act="defaults"]');
    defaults.disabled = offline || busy;
    defaults.title = offline ? 'The defaults come from the backend, which is not reachable' : 'Reset every field to the backend defaults';
  }

  function showErrors(list) {
    const box = root.querySelector('.dr-err');
    if (list.length === 0) { box.hidden = true; box.innerHTML = ''; return; }
    box.hidden = false;
    box.innerHTML = '<b>Fix this before starting:</b><ul>' + list.map(function (m) { return '<li>' + esc(m) + '</li>'; }).join('') + '</ul>';
  }

  async function doStart() {
    working = readForm();
    const problems = BB.live.validate(working);
    showErrors(problems);
    if (problems.length > 0) { return; }
    busy = true; refreshStatus();
    let partial;
    try {
      BB.live.rememberPace(working.pace);
      // Resolves when the race has started; the laps then arrive on their own.
      partial = await BB.live.stream(working, { onComplete: handlers.onComplete, onError: handlers.onError });
    } catch (e) {
      busy = false; refreshStatus();
      showErrors([e.message]);
      return;
    }
    busy = false;
    close();
    handlers.onStart(partial);   // outside the try: a failure here is a bug, not a refused race
  }

  async function doDefaults() {
    showErrors([]);
    try {
      working = await BB.live.defaults();
      render();
    } catch (e) {
      showErrors(['Defaults come from the backend, which is not reachable. ' + e.message]);
    }
  }

  function build() {
    root = document.createElement('div');
    root.className = 'drawer-wrap';
    root.hidden = true;
    root.innerHTML =
      '<div class="drawer-back" data-act="close"></div>' +
      '<aside class="drawer" role="dialog" aria-modal="true" aria-labelledby="dr-title">' +
        '<header class="dr-head"><h2 id="dr-title">Race setup</h2>' +
          '<button class="mini" type="button" data-act="close" aria-label="Close race setup">Close</button></header>' +
        '<p class="dr-conn" role="status"></p>' +
        '<div class="dr-err" role="alert" hidden></div>' +
        '<div class="dr-body"></div>' +
        '<footer class="dr-foot">' +
          '<button class="act primary" type="button" data-act="start">Start race</button>' +
          '<button class="act" type="button" data-act="defaults">Use defaults</button>' +
          '<button class="act" type="button" data-act="retry" hidden>Retry connection</button>' +
        '</footer>' +
      '</aside>';
    document.body.appendChild(root);

    root.addEventListener('click', function (ev) {
      const t = ev.target.closest('button, .drawer-back');
      if (!t || busy && t.getAttribute('data-act') !== 'close') { return; }
      const act = t.getAttribute('data-act');
      if (act === 'close') { if (!busy) { close(); } return; }
      if (act === 'start') { doStart(); return; }
      if (act === 'defaults') { doDefaults(); return; }
      if (act === 'retry') { BB.live.probe().then(function () { refreshStatus(); }); return; }
      working = readForm();
      if (t.hasAttribute('data-add-sector')) { working.sectors.push({ name: 'S' + (working.sectors.length + 1), seconds: 30 }); }
      else if (t.hasAttribute('data-add-comp')) { working.compounds.push({ name: 'C' + (working.compounds.length + 1), basePace: 0, degradationPerLap: 0.05, maxStintLaps: 30, cliffLap: -1, cliffDegradationPerLap: 0 }); }
      else if (t.hasAttribute('data-remove-sector')) { working.sectors.splice(Number(t.getAttribute('data-remove-sector')), 1); }
      else if (t.hasAttribute('data-remove-comp')) { working.compounds.splice(Number(t.getAttribute('data-remove-comp')), 1); }
      else { return; }
      showErrors([]);
      render();
    });

    root.addEventListener('keydown', function (ev) {
      if (ev.key === 'Escape' && !busy) { ev.stopPropagation(); close(); return; }
      if (ev.key === 'Enter' && ev.target.tagName === 'INPUT') { ev.preventDefault(); if (!root.querySelector('[data-act="start"]').disabled) { doStart(); } return; }
      if (ev.key !== 'Tab') { return; }
      // keep Tab inside the drawer
      const items = Array.from(root.querySelectorAll('.drawer input, .drawer button')).filter(function (el) { return !el.disabled && !el.hidden; });
      if (items.length === 0) { return; }
      const first = items[0], last = items[items.length - 1];
      if (ev.shiftKey && document.activeElement === first) { ev.preventDefault(); last.focus(); }
      else if (!ev.shiftKey && document.activeElement === last) { ev.preventDefault(); first.focus(); }
    });

    BB.live.onChange(refreshStatus);
  }

  function open(initial, from) {
    if (!root) { build(); }
    opener = from || document.activeElement;
    working = initial;
    showErrors([]);
    root.hidden = false;
    document.body.classList.add('drawer-open');
    render();
    BB.live.probe();   // the status line updates itself through BB.live.onChange
    const firstField = root.querySelector('[data-f="laps"]');
    if (firstField) { firstField.focus(); }
  }

  function close() {
    if (!root || root.hidden) { return; }
    root.hidden = true;
    document.body.classList.remove('drawer-open');
    if (opener && opener.focus) { opener.focus(); }
  }

  BB.setup = {
    open: open,
    close: close,
    isOpen: function () { return !!root && !root.hidden; },
    setHandlers: function (h) { handlers = h; }
  };
})(window.BB = window.BB || {});
