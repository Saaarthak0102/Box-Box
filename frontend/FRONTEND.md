# Box Box — Frontend Specification

Offline, dependency-free dashboard over the C++17 engine. **The frontend renders; the C++ engine computes.**

## 1. Principles

1. **No algorithm logic in JS.** No sorting for rankings, no DP, no heap, no overtaking, no lap-time maths. JS may
   only: format numbers, map data to pixels, filter/select among already-exported rows, and animate stored steps.
2. **Works offline; live when the backend runs.** Opens via `file://` with the bundled race. No CDN, no web fonts, no
   external URLs. The only network calls are to the local C++ backend (`make serve`, `127.0.0.1`) and only when the user
   presses Start. System font stack.
3. **No 3D, no libraries.** Hand-rolled SVG / `<canvas>` charts. Vanilla JS (ES2017), no bundler, no npm.
4. **No dead controls.** Every button/slider/toggle changes something visible. Things that cannot be done offline
   (e.g. arbitrary recompute) appear as a read-only chip showing the CLI command to regenerate.
5. **Traceable.** Every panel has an `ALGO` badge naming the C++ source that produced its data
   (e.g. `PitStrategy.cpp · DP`); hovering it explains how. The Algorithms page lists every structure with its source
   files, and a C++ test checks that each file it cites exists. (The badge is informational, not a link.)
6. **One consistent layout** (section 3) across all eight pages.

## 2. Design system

### Colour tokens (`css/theme.css`)

| Token | Hex | Used for |
|---|---|---|
| `--bg` | `#0b0b10` | page background |
| `--panel` | `#12121a` | panel background |
| `--panel-2` | `#181824` | inputs, hover rows |
| `--border` | `#23232f` | panel/table borders |
| `--text` | `#e8e8ee` | primary text |
| `--muted` | `#8a8a9a` | secondary text, axes |
| `--red` | `#ff2d3d` | primary accent, active nav, SOFT |
| `--blue` | `#3b82f6` | info, pit entries, links |
| `--purple` | `#a855f7` | algorithms / DP / optimum |
| `--green` | `#22c55e` | gains, "optimal", positive delta |
| `--yellow` | `#facc15` | MEDIUM, warnings, cliff markers |
| `--pink` | `#ec4899` | overtakes, events |

Fixed semantic mapping (never changes between pages): SOFT = red, MEDIUM = yellow, HARD = light grey/white,
optimum = purple, time gained = green, time lost = red, pit events = blue, overtakes = pink.
Driver colours: fixed 10-colour palette indexed by `driverIndex`, always paired with the car number (not colour alone).

### Typography and shape
- UI: `system-ui, "Segoe UI", Roboto, sans-serif`. Numbers/labels: `ui-monospace, Consolas, monospace` with
  `font-variant-numeric: tabular-nums`.
- Panel header: uppercase, letter-spaced, subtle diagonal hatch background (screenshot inspiration), 1px border,
  8px radius. Soft neon glow (`box-shadow` 0 0 12px accent @ 25%) only on the active/selected element.

### Components (`css/components.css`)
Panel · StatTile (label, big value, delta chip) · Tabs · Segmented control · Slider (with value readout) ·
Badge/Chip · Table (sticky header, sortable only where the *column order itself is exported*) · Legend ·
Tooltip · Empty state · AlgoBadge.

## 3. Shell layout (same on every page)

```
┌──────────────────────────────────────────────────────────────────────────┐
│ ▣ BOX BOX   [Track · 50 laps]        ● OFFLINE · C++17 ENGINE · export id │  top bar 56px
├────────┬─────────────────────────────────────────────────────────────────┤
│ ▤ Cmd  │  Page title                                    [page controls]  │
│ ▶ Sim  │ ┌─────────────── 12-column panel grid ─────────────────────────┐ │
│ ⚙ Lab  │ │ [Panel][Panel][Panel]                                        │ │
│ ◉ Tire │ │ [   Panel   ][  Panel  ]                                     │ │
│ ☰ Drv  │ └──────────────────────────────────────────────────────────────┘ │
│ ⛽ Pit │                                                                  │
│ ⚔ Bat  │                                                                  │
│ ƒ Algo │                                                                  │
├────────┴─────────────────────────────────────────────────────────────────┤
│ ⏮ ⏯ ⏭  1x 2x 4x   Lap ──●────────── 23/50   (global race clock)         │  footer 48px
└──────────────────────────────────────────────────────────────────────────┘
```

- Left rail 64px (icons) expanding to 200px on hover/focus; active item red with glow.
- The **footer race clock** is shared state: lap index, play/pause, speed. Pages that show race state (Command
  Center, Race Sim, Pit & Events) follow it; other pages hide the footer clock.
- Breakpoints: ≥1280 full grid; 900–1279 rail collapsed, grid 8 cols; <900 single column.
- Routing: hash (`#/command`, `#/sim`, `#/lab`, `#/tires`, `#/drivers`, `#/pit`, `#/battle`, `#/algo`).
  Keyboard: `1`–`8` switch pages, `Space` play/pause, `←/→` step lap.

## 4. Pages

Each page lists: purpose, panels (with grid span), interactions, data source, algorithm badge.

### 4.1 Command Center (`#/command`)
Race overview — the landing page.
- **Stat tiles (row, 5×):** Laps · Pit loss · Fastest lap (driver, lap) · Average lap · Total stops.
- **Standings (span 5):** position, number, name, compound dot, tire age, gap to leader, laps done. Follows the
  footer clock. Row click → Drivers page with that driver preselected.
- **Compound distribution (span 3):** donut of laps run per compound.
- **Pit-stop distribution (span 4):** bar chart of stops per lap bucket.
- **Strategy overview (span 6):** optimal plan stint bar (coloured by compound) + total time + stop count.
- **Lap-time trend (span 6):** per-lap race average line; hover shows cumulative time.
- **Interactions:** clock-follow, row click, hover tooltips on charts.
- **Source / ALGO:** `Leaderboard.cpp` (binary min-heap), `RaceLapAnalytics` (`LapTimeIndex` Fenwick/prefix sums),
  `DriverAnalytics.cpp`.

### 4.2 Race Simulator (`#/sim`) — centerpiece (2D)
- **Track map (span 8):** SVG closed path generated from the exported track outline points (sectors coloured
  S1/S2/S3 in blue/purple/green), start/finish line, pit lane drawn as an inset side path. Cars = dots with number
  label, ring coloured by compound. Position along the track = exported `progress` (0–1) for the current lap,
  interpolated *visually* between lap snapshots (pure easing; no physics). A car in PIT state is drawn on the pit lane.
- **Leaderboard (span 4):** live standings, flashing arrow on position change (from exported events).
- **Event feed (span 4):** reverse-chronological: PIT ENTRY/EXIT (blue), OVERTAKE (pink), TRAFFIC HOLD (yellow),
  FINISH (green).
- **Controls:** play/pause, step ±1 lap, 1x/2x/4x, lap scrubber (footer), follow-driver select (camera pans the
  SVG viewBox), **Overtake rule: OFF | ON** segmented control — swaps between two *exported* runs and shows the
  final-time difference.
- **Source / ALGO:** `RaceSimulator.cpp`, `RaceEvent`/`EventPriorityQueue`, `RaceState` (pit-stop state machine).

### 4.3 Strategy Lab (`#/lab`) — the DP showcase
- **Scenario picker (span 12):** pit-loss selector (snaps to exported values), race-length selector (exported
  scenarios). A read-only chip shows: `boxbox export --laps N --pit-loss X` to add scenarios.
- **Optimal plan (span 6):** stint timeline bars (compound-coloured, lap labels, pit markers), total time, green/purple
  "OPTIMAL" badge, green/greenTime vs pitTime split.
- **Stop-count comparison (span 6):** 0/1/2/3-stop best totals as bars; Δ vs optimum; infeasible shown greyed.
- **DP visualiser (span 12):** table `dp[0..N]` with step controls (◀ ▶ ⏵ auto-play, speed). Each step highlights the
  cell being filled and the predecessor/compound chosen (from exported fill trace). Final step animates the
  **backtrack path** across cells and into the stint bar above. Shows the prefix-sum stint cost lookup for the
  highlighted transition.
- **Optimality gap (span 6):** DP total vs brute-force total on a small verification case (exported), gap = 0 with
  green check; plus DP-vs-brute-force runtime bars.
- **Pit-loss sensitivity (span 6):** line chart of optimal total time vs pit loss, second axis/step line of optimal
  stop count; hover shows plan at that pit loss; vertical marker at the selected scenario.
- **Source / ALGO:** `PitStrategy.cpp` (DP + backtrack + prefix sums), `StrategyAnalytics.cpp`
  (alternatives, sensitivity sweep, stops).

### 4.4 Tire Intelligence (`#/tires`)
- **Degradation curves (span 8):** lapDelta vs tire age for each compound; cliff lap marked with yellow ▲;
  legend toggles show/hide a compound.
- **Compound comparison table (span 4):** base pace, degradation/lap, max stint, cliff lap, fastest age, best
  average stint time.
- **Lap-time progression (span 6):** selected compound's lap time vs age.
- **Binary search demo (span 6):** slider "max allowed degradation" → exported bisection steps (lo/mid/hi per
  iteration) animated, result = first age exceeding the threshold.
- **Range query (span 6):** drag a range over the age axis → exported prefix-sum answers (sum, average, min).
  The export contains a full matrix for every (from, to) pair up to the max stint length, so every drag position
  shows a real C++ answer.
- **Sliding window (span 6):** window-size selector (exported sizes 3/5/10) → moving average line and
  monotonic-deque min/max band.
- **Source / ALGO:** `TireAnalytics.cpp`, `MonotonicDeque.hpp`, prefix sums, binary search.

### 4.5 Driver Analytics (`#/drivers`)
- **Driver picker (span 12):** up to 3 drivers (chips, colour-coded).
- **Lap-time comparison (span 8):** multi-line chart over laps; pit laps marked; hover = lap detail.
- **Summary cards (span 4):** per selected driver: best lap, worst lap, mean, consistency score, traffic loss.
- **Sector comparison (span 6):** grouped bars S1/S2/S3 per driver (+ delta to best).
- **Pace ranking (span 6):** exported ranking table (order from C++ — JS does not sort).
- **Top-K laps (span 6):** exported heap results; K selector over exported K ∈ {3,5,10}.
- **Range query visualiser (span 6):** drag lap range → exported Fenwick/segment-tree answers (sum, min, min lap)
  for every range (matrix for the race length), with the touched tree nodes highlighted (exported node ids).
- **Source / ALGO:** `DriverAnalytics.cpp`, `SegmentTree.hpp`, `FenwickTree.hpp`, heaps, hash maps.

### 4.6 Pit & Events (`#/pit`)
- **Pit timeline (span 12):** Gantt: one row per driver, stints coloured by compound, pit stops as blue ticks,
  clock marker following the footer lap.
- **Pit-window histogram (span 4):** stops per lap bucket; bucket size selector (exported 1/3/5).
- **Pit loss summary (span 4):** per driver stops, total pit time, avg loss.
- **Undercut/overcut (span 4):** exported comparison for chosen first-stop lap pair; result as Δ time with colour.
- **Event log (span 8):** table (timestamp, lap, driver, type, sequence id), filter chips by event type.
- **Priority-queue animation (span 4):** "drain in order" steps showing events popped by timestamp from the
  exported heap trace.
- **Source / ALGO:** `PitAnalytics.cpp`, `EventLog`, `EventPriorityQueue`, `StopLapIndex`.

### 4.7 Strategy Battle (`#/battle`)
- **Plan catalogue (span 7):** table of exported evaluated plans (0–3 stops, compound sequences, stint lengths on a
  5-lap grid): stops, compounds, stints, total time, Δ vs optimum. Row click = add to compare (max 4). Column
  header filters (stops, compound) filter rows only; **row order is the exported ranking**.
- **Comparison (span 5):** selected plans stacked as stint bars on a shared time axis + optimum plan on top.
- **Metrics (span 6):** time lost vs optimum, pit tradeoff (pit time vs tyre time), compound utilisation,
  stint efficiency — all exported per plan.
- **Ranking chart (span 6):** horizontal bars total time, optimum purple, others by Δ.
- **Pit-loss robustness (span 12):** for selected plans, total time at each exported pit loss (lines), showing
  where ranking flips.
- **Source / ALGO:** `PitStrategy::evaluatePlan`, `StrategyAnalytics::compare/alternatives`.

### 4.8 Algorithms (`#/algo`)
- **Card grid:** DP + backtracking · Binary min-heap leaderboard · Prefix sums · Segment tree · Fenwick tree ·
  Monotonic deque · Event priority queue · Binary search · Overtake rule (deterministic gap threshold).
- Each card: one-line purpose, **where used** (links to pages), complexity (copied from the C++ complexity
  audit — real per-lap costs, no inflated claims), source file path, and a mini animated demo from an exported trace.
- **Benchmarks (span 12):** exported timings of implementation vs reference (e.g. DP vs brute force, heap vs
  re-sort) as bar chart; shows n and ms. Disclaimer chip: "timings from export machine".
- **Source / ALGO:** `docs/COMPLEXITY_AUDIT`, `benchmarks/bench_strategy.cpp`, all data structure headers.

## 5. Data contract

Produced by `boxbox export --out frontend/data/ [existing race options]` → `bundle.js`
(`window.BOXBOX = {...}`) and `bundle.json` (same content). Deterministic, byte-identical for identical inputs.

```
meta        { version, engine:"boxbox", laps, pitLoss, tolerance, command }
track       { name, sectors:[{name, baseTime}], outline:[[x,y]...], pitLane:[[x,y]...] }
compounds   [{ name, code, basePace, degPerLap, maxStint, cliffLap, cliffDeg }]
strategy    { optimal:{ stints:[{compound,startLap,laps,time}], pitLaps, greenTime, pitTime, totalTime },
              dpTrace:[{ i, best, from, compound, cost }], backtrack:[...],
              stops:[{ stops, feasible, totalTime }], alternatives:[...],
              sweep:[{ pitLoss, stops, totalTime, plan }],
              verification:{ dp, bruteForce, gap, dpMs, bruteMs } }
race        { runs:{ overtakeOff:{...}, overtakeOn:{...} } }   // each run:
              { drivers:[{index, number, name, plan}],
                laps:[ { lap, standings:[{driver, position, gap, compound, age, progress, state}] } ],
                events:[{type, t, lap, driver, seq}], finalTimes:[...] }
analytics   { drivers:[{ index, lapTimes[], sectorTimes[][], best, worst, mean, consistency, traffic,
                         rangeMatrix:{sum,min,minIdx}, topLaps:{3:[],5:[],10:[]} }],
              ranking:[...], pit:{...}, undercut:[...], histogram:{1:[],3:[],5:[]} }
tires       { curves:[{compound, delta:[...]}], thresholds:[{compound,max,steps:[{lo,mid,hi}],age}],
              windows:{3:[],5:[],10:[]}, rangeMatrix:[...] }
battle      { plans:[{id, compounds, stints, stops, totalTime, deltaVsOptimal, pitTime, efficiency,
                       byPitLoss:[...]}] }
algorithms  [{ id, name, file, complexity, usedIn:[...], trace:[...] }]
bench       [{ name, n, impl, ref, implMs, refMs }]
```

Invariant tested in C++: `strategy.optimal.totalTime` equals the `StrategyResult::totalTime` (FR-8 closure) within
`kClosureTolerance`; stint laps sum to `laps`.

## 6. File structure

```
frontend/
  FRONTEND.md
  index.html
  css/ theme.css  layout.css  components.css
  js/
    format.js           number/time formatting only
    store.js            clock (lap, playing, speed), selection state; plain pub/sub
    model.js            read-only lookups into the bundle, colour mapping
    charts.js           line, bar, donut, stint-bar (SVG/HTML)
    ui.js               Panel / StatTile / segmented-control markup
    app.js              shell, hash router, keyboard shortcuts, shared race clock
    pages/ command.js racesim.js strategy.js tires.js drivers.js pit.js battle.js algorithms.js
  data/ bundle.js bundle.json   (generated)
```
Each page module exports `render(root, data, store)` and `destroy()`.

## 7. Build and run

```
make            # core + CLI, unchanged, dependency-free
make test       # unchanged + new export tests
make export     # runs boxbox export → frontend/data/bundle.{js,json}
# then double-click frontend/index.html (works offline via file://)
make serve      # backend: open http://127.0.0.1:8080/ (PORT=9000 to change)
```

### Live mode (`js/live.js`, `js/setup.js`)
- `BB.live`: `probe()` (`GET /api/health`, 1.5 s), `defaults()` (`GET /api/defaults`, also the server's limits),
  `stream(config, handlers)` (`GET /api/stream?...`), `cancel()`, `validate()` (mirrors the server limits; the server
  stays the authority and its `{error}` text is shown as is). Base URL: same origin when served,
  `http://127.0.0.1:8080` from `file://`, `?server=URL` overrides.
- Stream protocol: newline-delimited JSON. `start` (meta, track, compounds, optimal plan, per-run drivers) -> one `lap`
  per simulated lap (`runs.overtakeOff` and `runs.overtakeOn` rows, the same bytes the bundle holds) -> `complete`
  (`bundle`: exactly what `/api/race` returns) or `error`. The client builds a partial `window.BOXBOX`
  (`partial: true`, `race.runs.*.laps` growing); `BB.live.onChange` announces each lap.
- Race setup drawer (top bar): race, sectors, compounds, strategy, overtake and pace fields. Start race begins the
  stream, opens Race Sim and plays from the grid. Esc closes; shortcuts are off while open. A new Start cancels the
  race in progress.
- Live Race Sim: each lap that arrives is added to every car in place. The clock cannot pass the live edge
  (`BB.model.liveEdge`, the smallest "time after the last received lap" over the cars) and waits there for the next
  lap; the speed control becomes a "Live" label (the pace is the server's). Other pages show a notice until the flag
  (`complete`), then the full bundle replaces the partial one and the page keeps its race time and play state. If the
  stream breaks, a banner says how far the race got.
- Status chip: `Backend ready · showing bundled race`, `Streaming · lap N / M`, `Live · M laps streamed`, or
  `Offline`. Offline disables Start and Use defaults and shows the command `mingw32-make serve`, plus Retry.
- API errors arrive as JSON `{error}` (400, 404, 405, 408, 414, 422, 431, 500, 503, 505).

## 8. Limits (stated honestly)
- Without the backend, Strategy Lab and Battle explore the **bundled** race; a new race needs `make serve` (or
  `boxbox export` with options). With it, the race is simulated lap by lap while you watch. Not live: the event log
  (overtakes, holds) is produced when the race ends, so the live feed lists pit stops only; the seven analysis pages wait
  for the flag; the analysis runs once after the last lap; per-driver plans are not editable; the viewer is behind the live
  edge when the server pace is faster than playback (about 3 s per lap at 1x).
- The server runs one thread per connection (16 connections, 4 streamed races; 503 beyond) and a stream stops when
  the client leaves. It binds `127.0.0.1` only and is not meant to be exposed.
- Track outline is a stylised export shape, not surveyed circuit geometry.
- Car motion between laps is visual easing only; positions/progress are from the engine.
- Out of scope (PRD §2.2): weather, safety cars, telemetry ingestion, networking, persistence, stochastic modelling.

## 9. Build order
A. This spec → B. C++ `JsonWriter` + `export` + tests → C. Shell, design system, Command Center →
D. Race Simulator → E. Strategy Lab → F. Tires → G. Drivers → H. Pit & Events → I. Battle → J. Algorithms →
K. Polish (consistency, empty states, keyboard, no-dead-controls audit).

## 9a. Implementation notes

**Phase C (shell, design system, Command Center) is built.**
- Scripts are classic `<script>` tags, not ES modules: browsers block module loading from `file://`.
- Pages not built yet appear in the rail as disabled items marked SOON (no dead links); they become links
  when their page registers itself in `BB.pages`.
- The `ALGO` badge is informational (hover for the explanation). It does not yet link to the Algorithms page.
- Each exported run carries an `overview` object (fastest lap, mean lap, stops, laps per compound, pit buckets,
  per-lap field mean/quickest, per-car summaries), computed in C++ from `selectLaps`, `DriverAnalytics` and
  `PitAnalytics::buildStopIndex`. Lap rows carry `fitted`/`fittedAge`, the tire on the car after the lap.
- Clicking a standings row focuses that car in the lap-time trend. Navigating to the Drivers page comes with that page.
- Panel bodies scroll horizontally if their content is wider than the panel, so a wide table cannot widen the page.

**Phase D (Race Sim) is built.**
- The footer clock has two modes. Lap pages step by lap; the Race Sim declares `clock: 'time'` and runs on
  continuous race seconds (30 race-seconds per real second at 1x). Previous/next jump to lap boundaries.
- Each lap row now carries `cross` (when the car crossed the line to end the lap) and `time` (the race clock after
  the lap, which includes the pit loss if it stopped), and each run carries `duration`. A car is on track from the
  previous lap's `time` to this lap's `cross`, in the pit lane from `cross` to `time`, and parked at the line once
  finished. `track.outline` is a generated drawing (`cli/TrackOutline.cpp`), not a real circuit.
- Between crossings a car moves at uniform speed. The engine models lap times, not speed within a lap, and the
  sector boundaries sit at each sector's share of the base lap time so the two agree.
- The engine logs a pit stop (entry, compound change, exit) at one timestamp, the end of the stop, so the event
  feed shows a stop when the car rejoins; the map shows it in the pit lane for the whole stop.
- Cars are drawn side by side across the track so identical plans (the optimal car and the all-soft reference share
  one) stay visible. The Follow selector and a leaderboard click both set the focused car, which zooms the camera.

**Phase E (Strategy Lab) is built.**
- `strategy.scenarios` holds one full scenario per pit loss on the sweep (and the race's own pit loss if it is off the
  grid), sorted: the optimal plan, the DP trace with its backtrack, the best plan per stop count, and a brute-force
  check. The slider snaps to these; every value is a separate optimizer run in C++, nothing is interpolated.
- The DP visualiser steps through `dp[0..N]` (one step per cell) and then the backtrack (one step per stint). For each
  cell it shows the best candidate per compound and the three exported numbers that add up to the cell's cost
  (`dp[from]`, `stintCost[c][l]` from the prefix-sum table, and the pit loss).
- The race-length selector from section 4.3 is not built. The bundle holds one race length, and a length scenario needs
  its own full set of traces. Re-run `boxbox --laps N export` to look at another length.
- The brute-force check is exported without timings (they would break byte-identical output), so the page shows the
  agreement but not a runtime comparison. Timings belong on the Algorithms page with the benchmarks.

**Phase F (Tires) is built.**
- `tires` holds each compound's `DegradationProfile` (lap time, wear, cumulative loss, stint cost, cliff), the full
  range-query matrix from `TireRangeAnalyzer` (sum, mean, minimum, degradation for every age range; omitted for
  stints over 80 ages), a threshold answer plus bisection steps for 57 limits, and `compareCompounds` for each pair.
  Each run's `overview.windows` holds `trailingWindows` (monotonic deques plus prefix sums) for every car at 3, 5 and 10 laps.
- The bisection steps are replayed in the exporter (the core returns only the answer) and checked against
  `firstAgeDegradationExceeds` for every compound and limit before export.
- The sliding window runs over a car's race lap times, not a single stint's wear curve. Over a race the lap times rise
  and fall with tire age and pit stops, so the quickest/slowest band has something to show; on a stint's own curve
  the minimum would always be the first lap.
- Not built from section 4.4: the optimal stint-length analysis and the sensitivity to degradation parameters.
  `compoundSweep` already exists in the core, so this is an export addition when wanted.

**Phase G (Drivers) is built.**
- Each run carries `analytics`: `rankings` (`rankDrivers` for four metrics), `topLaps` (`selectLaps`, the bounded heap,
  for K = 3, 5, 10, for the field and for each car), `sectors` (modelled; per-car stats, field bests, and
  `compareSectors` for every ordered pair of cars) and `ranges` (for every car and every pair of laps: the segment
  tree's total time and quickest lap, and the Fenwick tree's traffic loss, which is `null` with overtaking off).
- `structures` lists the tree nodes a lap-range query touches, as `[id, firstLap, lastLap]`. The trees do not expose
  their nodes, so the exporter replays the documented walks (iterative segment tree, Fenwick `i -= lowbit(i)`) and, before
  writing, adds up the replayed nodes and compares with the real trees' answers for every range of every car.
- Races longer than 100 laps export no range matrices or node lists (they hold one answer per pair of laps per car);
  the page says so.
- The sector comparison is a table, not grouped bars: sector times are a modelled split of each lap in proportion to the
  track's sector times, so the gaps add no information beyond the lap gap, and the page labels them "Modelled, not measured".
- Clicking a ranking row adds or removes that car, like the picker. Not built from section 4.5: "traffic after pit exits"
  and "performance over race distance" as separate views (traffic lost is on the summary cards and in the range query).

**Phase H (Pit & Events) is built.**
- Each run carries `pit` from `PitAnalytics`: per-car stops, stop laps, stint lengths, pit time and traffic lost in
  the 3 laps after each stop (stints are checked to tile the race); field pit time and stint statistics;
  stops per lap bucket for 1, 3 and 5 laps (from the prefix-sum `StopLapIndex`); the stops in time order; and a greedy
  `minimumStopLaps` plan for each stop-window width of 0 to 10 laps.
- The greedy panel is a what-if, not a rule of the engine: "if every stop could move W laps either way, what is the
  fewest set of laps that puts a pit call inside every window". The tests check each plan against brute force.
- `strategy.undercut` holds `compareFirstStopLaps` for every pair of first-stop laps (earlier < later < N), as
  matrices of both totals and the delta; an infeasible plan (a first stint longer than the compound allows) is `null`.
  Races of 3 to 100 laps only.
- The queue panel does not replay the heap: each event already carries its insertion order (`seq`) and the log is in
  release order, so the page shows real events leaving out of order. `queue.inversions` counts the pairs the heap put
  right, using the core's own `countOrderSwaps` (a Fenwick tree).
- The engine logs a stop's three events (entry, compound change, exit) at one timestamp, so they appear together.
- Not built from section 4.6: "traffic after pit exits" as its own chart (it is in the stops-by-car panel and the
  timeline tooltips) and a separate stint-history view (the timeline is that view).

**Phase J (Algorithms) is built. Phase I (Battle) was skipped and is still unbuilt; it shows as SOON in the rail.**
- `algorithms.catalog` (from `cli/AlgorithmCatalog.cpp`) has 12 entries: purpose, the source files, the cost of each
  operation, a note, and the pages that use it. Costs are quoted from the headers and `docs/COMPLEXITY_AUDIT.md`, not
  derived. A test checks that every file a card cites exists (when run from the repository root).
- `algorithms.growth` holds **operation counts, never timings** (timings would break byte-identical exports):
  the brute-force reference's recursive calls (counted by the reference itself) against the DP's candidate evaluations for
  1 to 12 laps, and the average segment-tree nodes, Fenwick nodes and scan length per range query for races of 10 to 100
  laps. The tests recompute both against independent code. These show the shape of the growth; they do not prove a bound.
- Each card has a demo driven by exported results: DP cells, the leaderboard heap popping, the prefix table, the node
  lists for a segment-tree and a Fenwick query, a sliding window, the queue's disorder, the bisection steps, top-K laps,
  the greedy pit calls, the overtaking rule's effect, and a hash lookup. The category filter and the overtake toggle apply.
- The node-strip drawing moved from the Drivers page into `charts.js`, shared by both pages.
- The page controls and segmented controls now scroll inside their own box on narrow screens, which fixed a
  horizontal overflow at 400 px.

**Phase I (Battle) is built; every page in the rail now exists.**
- `battle.plans` is the catalogue, ranked by total time with the optimum first: the core's standard candidates
  (`standardCandidates`: the optimum, single-compound plans, the best plan per stop count, the best single-compound-only
  plans), then the best 40 grid plans per stop count (stints in multiples of 5 laps, the last stint takes the remainder,
  1 to 4 stints, every compound assignment). Each is costed by `evaluateAgainst`, so it uses the optimizer's own code path.
- Each plan carries `deltaByPitLoss`: its total minus the best total at that pit loss, each from a separately built
  `PitStrategy`. The page subtracts nothing itself. The optimum plan is the best one at this race's pit loss only, so it
  is not flat at zero in the robustness chart.
- `headToHead` is a two-car race against the optimum with the overtaking rule on (`cleanAirVsTraffic`): the plan's clean time
  (which equals its own total, FR-8), its time with traffic, the loss and the finishing place in each.
- Not built from section 4.7: "stint efficiency" (the core has no such measure and none was invented) and a free-form
  plan builder. The catalogue is the enumeration, filterable by stop count and compound; a plan outside it (for example
  stints that are not multiples of 5 laps) is evaluated by `boxbox strategy evaluate --plan ...`.
- The enumeration stops after 2,000,000 plans (only reachable with a very large compound set) and the catalogue is
  exported for races of 2 to 100 laps.

**Phase K (polish) is done. All eight pages are built.** What was verified, and how:
- **Edge-case races.** Every page was loaded against bundles for 1, 2, 4 (the PRD hand case), 10 (single compound), 20
  (no stops), 30 (free stops), 100 and 120 laps, checking for script errors, `undefined`/`NaN`/`Infinity`/`null` text and empty
  panels. One crash was found and fixed: the Algorithms demos started at laps 11–20, which do not exist in a short race.
- **Every control operated.** Each button, slider, select and clickable row on every page was operated on the default race
  and on seven edge-case races (about 800 operations): no exceptions. The controls that report "no change" are already in the
  state they set (the default segment, a step button at its end, a slider at one value). The last selected car on the Drivers
  page cannot be removed, so that chip is disabled with an explanation rather than ignoring the click.
- **Accessibility and consistency.** On every page: all buttons have names, all fields have labels, no duplicate ids, every
  chart has `role="img"` and an `aria-label`, every panel has a source badge with an explanation, one `h1`, and every
  clickable row is keyboard-focusable. Keys: `1`-`8` switch pages; Space, the arrows, Home and End drive the race clock.
  Transitions are switched off under `prefers-reduced-motion`.
- **Narrow screens.** Every page fits a 400 px viewport with no horizontal scroll (wide tables scroll inside their panel).
- **Offline.** No page references an external URL (the one `http://` in the source is the SVG namespace identifier).
- **Size.** The bundle is about 790 KB for the default 50-lap race. The per-pair range matrices and node lists grow with the
  square of the race length, so a 100-lap race is about 1.7 MB; above 100 laps they are omitted and the pages say so.

## 10. Open items needing the project owner
- Update CLAUDE.md rule 2 / GUI section and PRD Phase 6 / §9 Q3 (ImGui → web frontend), and CLAUDE.md rule 4 ("no
  networking") for the `make serve` exception, now with one thread per connection. Not edited by Claude; suggested wording was given in the L4 report.
- Decide whether `frontend/data/` (generated by `make export`) stays committed or is gitignored.
- Not built from this spec, by decision or because the core has no such figure: a race-length selector in the Strategy Lab,
  the optimal-stint-length and degradation-sensitivity views in Tires, a separate traffic-after-pit-exit chart, a free-form
  plan builder and a "stint efficiency" measure in Battle. Each is noted in its phase above. None needs a change to an
  existing public class.
- The frontend has no automated test in `make test` (that harness is C++ only). The browser checks above were run by hand
  with headless Edge; the data they render is covered by the C++ export tests.
