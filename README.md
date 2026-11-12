# Box Box

**An F1 pit-stop and race-strategy scheduler in C++17, using nothing but the standard library.**

*"Box, box"* is the radio call that brings a car into the pits. Box Box answers the
question behind that call: **how many stops, on which laps, on which tires?** It finds
the fastest plan by dynamic programming, then replays the race lap by lap to prove the
plan holds up.

This is a Data Structures & Algorithms project. The algorithms are the point; the F1
setting makes them concrete. The full specification is [`PRD.md`](PRD.md).

## What it does

- **Finds the optimal strategy by dynamic programming.** Choosing stints is a
  shortest-path problem over lap counts. A prefix-sum table answers the cost of any
  stint in O(1), so the whole search is O(N·C·M).
- **Simulates the race lap by lap.** Each car's lap time comes from its own compound
  and tire age. At each stop it takes the next compound on fresh tires.
- **Proves the two agree (loop closure).** A car driven by the optimizer's plan must
  finish in the optimizer's predicted time, to within 1 µs. The CLI checks this on every
  simulated run; the test suite checks it on 60 seeded races, plus 30 more with
  overtaking switched on.
- **Keeps live standings in a hand-written binary min-heap**, with complexity comments
  that state what the code really costs.
- **Optionally models overtaking** with a deterministic "pass or hold" rule: a car that
  catches the one ahead is held behind it unless it is clearly quicker.
- **Has a strategy lab.** Cost a plan of your own and see how far it is from the optimum;
  list the K cheapest distinct plans; sweep pit loss or any compound parameter and watch
  the optimal plan change; find the best plan for each exact stop count; run the same
  field with and without overtaking. Every number comes from the optimizer's own cost
  arithmetic ([`docs/STRATEGY_MODULE.md`](docs/STRATEGY_MODULE.md)).
- **Analyses tires, drivers and pit stops.** Segment- and Fenwick-tree range queries over
  tire wear and simulated laps, driver statistics and rankings, fastest-K laps, sliding
  windows, and a deterministic race-event log with per-driver pit and stint reports
  ([`docs/TIRE_MODULE.md`](docs/TIRE_MODULE.md), [`docs/DRIVER_ANALYTICS.md`](docs/DRIVER_ANALYTICS.md),
  [`docs/EVENT_ENGINE.md`](docs/EVENT_ENGINE.md)).
- **Has no dependencies, compiles with no warnings, and is deterministic:** identical
  input gives byte-identical output.

## Build

You need a C++17 compiler and GNU Make — nothing else. Development uses GCC 13.2 from
MSYS2 (UCRT64) on Windows, where make is called `mingw32-make`:

```
mingw32-make                                  # core library + CLI  ->  bin/boxbox.exe
mingw32-make test                             # build and run the test harness
mingw32-make bench                            # build and run the algorithm benchmarks
mingw32-make export                           # write the web frontend's data bundle (frontend/data)
mingw32-make serve                            # backend for the frontend: open http://127.0.0.1:8080/
mingw32-make run ARGS="--laps 50 --rivals"    # build, then run the CLI
mingw32-make clean                            # remove build/ and bin/
mingw32-make help                             # list targets; `info` shows the toolchain
```

The same Makefile runs from PowerShell and from bash (it detects which shell it has),
and is written for Linux `make` as well. The default target builds only the core and
the CLI; `make test` builds only the core and the test harness; `make bench` builds the
benchmarks, the only binary that reads the clock. Last validated on Windows with
`mingw32-make` and GCC 15.2.0 (MinGW-W64, UCRT): zero warnings, `test` and `bench` pass.

## Using the CLI

| Option | What it sets | Default |
| --- | --- | --- |
| `--laps N` | Race distance in laps | 50 |
| `--pit-loss SECONDS` | Time lost per pit stop | 22.0 |
| `--track NAME` | Circuit name | Generic Circuit |
| `--sector SPEC` | A sector, as `SECONDS` or `NAME:SECONDS`. Repeatable; replaces the default sectors | 28.4 / 31.2 / 30.4 |
| `--compound SPEC` | A tire compound, as `NAME:BASEPACE:DEG:MAXSTINT` or `NAME:BASEPACE:DEG:MAXSTINT:CLIFFLAP:CLIFFDEG`. Repeatable; replaces the default set | SOFT / MEDIUM / HARD |
| `--show-table` | Print the stint-cost table, so small cases can be checked by hand | off |
| `--simulate` | Replay the race and run the loop-closure check | off |
| `--rivals` | Add one reference car per compound, each running that compound only | off |
| `--lap-log N` | Print the standings every N laps | 0 (off) |
| `--overtake` | Switch on the overtaking rule | off |
| `--min-gap SECONDS` | Closest a car may follow across the line | 0.5 |
| `--pass-margin SECONDS` | Lap-time advantage needed to pass | 1.0 |
| `--events` | Print the chronological race event log | off |
| `--pit-report` | Per-driver stops, stint lengths and statistics, stint distribution, stops in order, stint coverage check, fewest pit calls, traffic after each stop | off |
| `--pit-window FROM:TO` | With the pit report: stops, cars and pit loss in laps FROM to TO (also checked against a prefix-sum count). Implies `--pit-report` | off |
| `--sector-stats` | Each car's fastest and average sector and best combined lap, the field's best sectors and their distribution. Sector times are a **modelled** split of each lap, not measured | off |
| `--sector-compare A:B` | Sector-by-sector comparison of cars A and B (same caveat) | off |
| `--race-laps FROM:TO` | Per-car fastest lap, window total, traffic lost, and position swaps over a lap range | off |
| `--driver-stats` | Per-car time split (green / pit / traffic), lap statistics, stints, positions, rankings | off |
| `--top-laps K` | The K fastest and K slowest laps, and the fastest lap on each compound | off |
| `--top-laps-car N` | With `--top-laps`: only car N's laps | all cars |
| `--top-laps-range F:T` | With `--top-laps`: only laps F to T | all laps |
| `--lap-window W` | Each car's quickest and slowest run of W laps, and its widest spread | off |
| `tires COMMAND ...` | Tire profiles, range and threshold queries (`boxbox tires help`) | |
| `strategy COMMAND ...` | The strategy lab (`boxbox strategy help`) | |

`--rivals`, `--lap-log`, the overtaking flags and every analytics flag above imply
`--simulate`; `--min-gap` and `--pass-margin` also imply `--overtake`. `tires` and
`strategy` take the rest of the command line, so put the race options first. `boxbox
--help` prints the full text.

Exit status: `0` success · `1` bad usage · `2` no feasible strategy (or a `strategy`
plan you entered that cannot be run) · `3` loop-closure or event-log check failed.

### The strategy lab

```
bin/boxbox --laps 50 strategy evaluate --plan SOFT:15,HARD:35
bin/boxbox --laps 50 strategy compare --plan SOFT:20,HARD:30
bin/boxbox --laps 50 strategy alternatives --count 5
bin/boxbox --laps 50 strategy sensitivity --pit-loss 0:30:10
bin/boxbox --laps 50 strategy sensitivity --compound SOFT --param degradation --range 0.05:0.25:0.1
bin/boxbox --laps 50 strategy stops --max 3
bin/boxbox --laps 50 strategy traffic
bin/boxbox --laps 50 strategy undercut --earlier-lap 15 --later-lap 19
```

A plan is `NAME:LAPS` or `NAME:FROM-TO` stints, comma separated, covering the race exactly.
`evaluate` prints each stint, the green / pit / total time and the distance from the
optimum; an invalid plan prints the reason and exits 2. `alternatives` is exact up to its
cap of 50 plans. Every sweep row re-runs the optimizer. The plan's other CLI group names
map to flags that already existed: `optimize` is the default run, `simulate` is
`--simulate`, `drivers stats|top-k|windows` are `--driver-stats`, `--top-laps`,
`--lap-window`, `pit report` is `--pit-report`, `events log` is `--events`, and
`benchmark` is `make bench` (kept out of the CLI so the CLI never reads the clock).

### The default race

`bin/boxbox` plans a 50-lap race with a 22 s pit loss on the default compounds:

```
Optimal strategy
    #  compound      laps       lap range     stint time
    1  SOFT            17          1 - 17       1532.040
    2  SOFT            17         18 - 34       1532.040
    3  SOFT            16         35 - 50       1441.200

  Stops        2   end of lap 17, 34
  Green time   4505.280 s
  Pit time     44.000 s
  Total time   4549.280 s   = 1:15:49.280
  DP optimum   4549.280 s   delta 0.00e+00 s
  Laps planned 50 / 50   OK
```

### Checking the optimizer by hand

A 4-lap race is small enough to solve on paper:

```
bin/boxbox --laps 4 --pit-loss 5 --sector 10 --compound A:0:1:3 --compound B:2:0:4 --show-table --simulate
```

Compound A costs nothing extra on fresh tires but loses 1 s per lap of age and lasts at
most 3 laps. Compound B is 2 s slower but never degrades. The table gives each stint's
cost:

```
Stint cost table   green-flag seconds, pit loss excluded
   laps             A             B
      1        10.000        12.000
      2        21.000        24.000
      3        33.000        36.000
      4             -        48.000
```

Working the DP forward: dp[1] = 10, dp[2] = 21 and dp[3] = 33, each a single stint on A.
For four laps, the candidates include A×2 then A×2 (21 + 21 + 5 = **47**), B×4 (48),
A×3 then A×1 (33 + 10 + 5 = 48) and A×1 then A×3 (48), so dp[4] = 47. The program agrees,
and the simulated car matches it exactly:

```
Optimal strategy
    #  compound      laps       lap range     stint time
    1  A                2           1 - 2         21.000
    2  A                2           3 - 4         21.000

  Stops        1   end of lap 2
  ...
Loop closure check   FR-8
  Optimizer total time                    47.000000000 s
  Driver 1 simulated total time           47.000000000 s
  Absolute difference                         0.00e+00 s
  Tolerance kClosureTolerance                 1.00e-06 s
  RESULT                                          PASS
```

### Racing rivals, with and without overtaking

`bin/boxbox --laps 50 --rivals` adds one car per compound. On their own, the cars never
interact, and the optimal plan wins. (ALL-SOFT happens to run the same three-stint plan,
so it ties exactly and the lower car number takes P1.)

```
   pos   #  driver          compound    age  stops       race time          gap
     1   1  OPTIMAL         SOFT         16      2        4549.280            -
     2   2  ALL-SOFT        SOFT         16      2        4549.280        0.000
     3   3  ALL-MEDIUM      MEDIUM       25      1        4555.000        5.720
     4   4  ALL-HARD        HARD         25      1        4570.500       21.220
```

Add `--overtake` and traffic changes the result. The optimal car rejoins from its last
stop 7.2 s behind ALL-MEDIUM and closes in, but its advantage shrinks as its tires age.
It drops below the 1.0 s pass margin on lap 38, three laps before the car catches up.
From lap 41 it is held 0.5 s behind to the flag, and loses 6.62 s:

```
   pos   #  driver          compound    age  stops       race time          gap   traffic
     1   3  ALL-MEDIUM      MEDIUM       25      1        4555.400            -     0.400
     2   1  OPTIMAL         SOFT         16      2        4555.900        0.500     6.620
     3   2  ALL-SOFT        SOFT         16      2        4556.400        1.000     7.120
     4   4  ALL-HARD        HARD         25      1        4570.850       15.450     0.350
```

That is expected: the optimizer plans for a car in clean air. The loop-closure check
still passes, because it always replays the optimal plan on its own.

## How it works

### The lap-time model

Every lap time in the project comes from one formula (PRD §3.2):

```
lapTime(compound, age) = track.baseLapTime()
                       + compound.basePace
                       + compound.degradationPerLap * age
                       + cliffPenalty(compound, age)

cliffPenalty = compound.cliffDegradationPerLap * (age - compound.cliffLap)   once age > cliffLap
             = 0                                                             before that
```

- `baseLapTime()` is the sum of the track's sector times.
- `basePace` is a signed offset: negative for soft tires, positive for hard ones. That
  makes a compound set reusable on any circuit.
- Tire age starts at 0 on a fresh set. A stop "at the end of lap k" means lap k + 1
  starts the next stint.
- The cliff models the sharp fall-off of worn tires. A negative `cliffLap` turns it off.

### The optimizer (`PitStrategy`)

```
dp[0] = 0
dp[l] = min over compounds c and stint lengths k <= min(l, maxStintLaps(c)) of
        dp[l - k] + stintCost(c, k) + (l - k > 0 ? pitLoss : 0)
```

`stintCost(c, k)` is `k × baseLapTime` plus the sum of the compound's per-lap deltas
over ages 0 … k−1, read in O(1) from a prefix-sum table built once per compound. Walking
the recorded choices back from `dp[N]` rebuilds the plan. Candidates are tried in
compound order, then by stint length, and a new candidate wins only if it is better by
more than 1e-9 s — so ties always resolve the same way.

### The simulator (`RaceSimulator`, `Driver`)

The simulator advances every car one lap at a time using the same lap-time model. The
optimizer totals a race through prefix sums and the simulator adds it up lap by lap, so
when the two agree (FR-8), it shows the cost model the optimizer minimises is the one
the race actually obeys.

### Standings (`Leaderboard`)

A binary min-heap written by hand, ordered by laps completed, then race time, then car
number. Producing the full classification is O(D log D) per call — no cheaper than
sorting, and the code says so. The heap earns its place on the top-k query
(O(D + k log D)) and on the running order the overtaking rule rebuilds every lap.

### Overtaking (optional)

Each lap, walking the running order from the leader down, a car that would cross the
line within `minGap` of the car directly ahead is held exactly `minGap` behind it —
unless its own lap time is at least `passMargin` quicker, in which case it passes.

- **The pit lane is not raced:** pit loss is added after the crossing is settled.
- **Lapped traffic is not modelled:** cars on different laps never interact.
- **A lone car is never held up**, so the loop-closure check still holds with the rule on.

Every car's time lost to traffic is recorded and shown in the `traffic` column. The
exact rule is in PRD §3.6.

## Complexity

N = laps, C = compounds, M = longest stint allowed, D = drivers, S = stints in a plan.

| Operation | Cost |
| --- | --- |
| Build the prefix-sum table | O(C·M) |
| `stintCost` | O(1) |
| `optimize` | O(N·C·M) time, O(N) space |
| Backtrack | O(N) |
| `evaluatePlan` | O(S) |
| `advanceLap`, overtaking off | O(D) |
| `advanceLap`, overtaking on | O(D log D) |
| `standings` | O(D log D) |
| `topK(k)` | O(D + k log D) |
| `kBestPlans(K)` | O(N·C·M·K log(C·M·K)) time, O(N·K + C·M·K) memory |
| `bestForStopCount(S)` | O(S·N·C·M) |
| Pit-loss / compound sweep, P points | O(P·N·C·M) |
| Event queue: push / pop | O(log E) |
| Pit analytics: summaries, stint statistics, histogram, chronology | O(n) expected over the log (sorting stops: O(s log s)) |
| Stops in any lap range (`StopLapIndex`) | O(N) to build, O(1) per query |
| Greedy fewest pit calls | O(W log W) |
| Sector statistics | O(R·S) for R lap records, S sectors |
| Segment / Fenwick tree query and update | O(log n) |
| Fastest K of L laps | O(L log K) |
| Sliding-window min / max over L laps | O(L) |

Every claim in the code was checked against what it does:
[`docs/COMPLEXITY_AUDIT.md`](docs/COMPLEXITY_AUDIT.md).

## Tests

`mingw32-make test` builds the test files in `tests/` against the core and the CLI command
handlers (everything in `cli/` except `main.cpp`, which only parses arguments) and runs them
as one harness:

```
== Event streams are identical run to run

---------------------
262435 checks, 0 failed
OK
```

The harness is written by hand (a test framework would be a dependency). A failing
check is recorded and the run carries on, so one run reports every problem; any failure
exits non-zero. It covers, among other things:

- the DP against a hand-worked case, and against brute-force enumeration on 40 seeded
  configurations;
- stints tiling the race exactly, zero pit loss (one stint per lap on the quickest
  tire), and a huge pit loss (the fewest legal stops);
- compound switching, tire-age reset, and loop closure on 60 seeded races;
- edge cases: 0 laps, 1 lap, no stops, a stop on lap 0 or after the final lap, a
  single-sector track;
- the heap against a brute-force sort, and determinism across repeated runs;
- overtaking: six hand-computed races, plus 30 seeded fields checking that traffic only
  ever costs time, and that each car's extra time matches the traffic loss it records;
- the tire module, driver analytics and event engine, each in its own file and each
  against a brute-force reference (`test_tire_module.cpp`, `test_driver_analytics.cpp`,
  `test_events.cpp`);
- the strategy lab (`test_strategy_analysis.cpp`): every plan of 60 seeded small races
  enumerated and costed lap by lap, then compared with `evaluateCustom`, the sweeps,
  `kBestPlans`, `bestForStopCount` and the undercut comparison;
- the pit analytics (stint statistics, prefix-sum stop index, coverage, the greedy
  pit-call problem against brute force) and the position / attempt events;
- the modelled sector split and sector analytics against direct calculation;
- the CLI handlers (`test_cli.cpp`): exit codes, error paths that print nothing to
  stdout, byte-identical repeat runs, and a 1,500-case fuzz of random argument lists;
- the structures at scale: a 60,000-slot Fenwick tree, 100,000-value deques,
  100,000-event and 50,000-entry heaps, with interleaved push / pop against a plain
  reference (`test_edges.cpp` holds the rejections and degenerate inputs a coverage
  review found untested).

Beyond the harness: a clean build under a much stricter warning set (`-Wpedantic -Wshadow
-Wconversion -Wsign-conversion -Wold-style-cast` and more) has no warnings in `src/` or `cli/`;
the suite also passes with bounds-checked containers and signed-overflow traps
(`-D_GLIBCXX_DEBUG -ftrapv`) and at `-O3`; `cppcheck` reports nothing above style; and line
coverage of the library and CLI handlers is above 99% (the rest are defensive guards, listed in
[`docs/COMPLEXITY_AUDIT.md`](docs/COMPLEXITY_AUDIT.md)).

The tests are themselves checked by fault injection: deliberately broken copies of the
code must make them fail, and they do. PRD §8.1 lists the mutants and their failure
counts.

## Project layout

```
include/boxbox/       public headers. Core: Common, LapTime, Track, TireCompound,
                      PitStrategy, Driver, Leaderboard, RaceSimulator. JsonWriter (a
                      standard-library-only JSON writer, used by the CLI's export).
                      Strategy lab: StrategyAnalytics. Tires: TireAnalytics, SegmentTree,
                      FenwickTree, RaceLapAnalytics. Drivers: LapRecord, DriverAnalytics,
                      MonotonicDeque. Events: RaceEvent, EventPriorityQueue, EventLog,
                      RaceState, PitAnalytics
src/                  core library: standard library only, no knowledge of any frontend
cli/                  command-line frontend: main.cpp plus StrategyCommands, TireCommands,
                      DriverReport, PitReport, RaceLapReport. Parsing and printing, no algorithms.
                      Also the `export` command (ExportCommand, TrackOutline, AlgorithmCatalog),
                      which serialises core results for the web frontend. RaceConfig (query
                      parsing, limits) and ApiHandler (HTTP routing, no sockets) serve `make serve`
server/                `make serve` only: the loopback socket server (Winsock or POSIX)
frontend/             offline web dashboard (HTML, CSS, vanilla JS): renders the exported bundle,
                      computes nothing. FRONTEND.md is its specification
tests/                hand-written assert harness: test_main.cpp plus one file per module
                      (tires, drivers, events, strategy, CLI handlers, edge cases)
benchmarks/           `make bench` only: range queries, optimizer, event queue, top-K, deque
docs/                 module notes: STRATEGY_MODULE, TIRE_MODULE, DRIVER_ANALYTICS,
                      EVENT_ENGINE, COMPLEXITY_AUDIT, and PLAN_COMPLIANCE (every plan item
                      against the code)
Makefile              the only build entry point
PRD.md                the specification
```

## Design rules

- **No dependencies.** The core, CLI and tests use only the C++17 standard library.
- **Deterministic.** Nothing reads the clock, the environment or an unseeded random
  generator. The tests vary their inputs with a fixed-seed generator. The one exception
  is the benchmark binary, which times runs with `steady_clock` and nothing else (PRD §5).
- **No `==` on floating point.** Comparisons go through named tolerances in
  `Common.hpp`: `kTimeEpsilon` (1e-9 s) and `kClosureTolerance` (1e-6 s). The loop-closure
  tolerance is never loosened to make a check pass.
- **Honest complexity comments.** Every cost annotation states what the code does.
- **Thin frontends.** The CLI only parses and prints; the web frontend only renders what
  the CLI's `export` command computed. Neither contains an algorithm.

## Web frontend

An offline dashboard with eight pages: Command Center, Race Sim, Strategy Lab, Tires,
Drivers, Pit & Events, Battle and Algorithms. Build the data once, then open the page:

```
mingw32-make export          # writes frontend/data/bundle.js and bundle.json
# then open frontend/index.html in a browser (double-click; no server, no network)
```

`boxbox export` runs the core and writes everything the pages show as one deterministic
JSON document: the optimizer's plans and DP trace, the per-lap race replays with and
without overtaking, tire profiles, driver and pit analytics, a plan catalogue, and the
algorithm catalog with operation counts. The pages select, step through and draw those
results; the JavaScript does no lap-time, strategy or ranking arithmetic. Every panel
carries a badge naming the C++ source that produced its data.

### Live mode: press Start, the C++ engine runs

```
mingw32-make serve           # builds bin/boxbox_serve and listens on 127.0.0.1:8080
# open http://127.0.0.1:8080/ , press Race setup, change the race, press Start race
```

The Race setup drawer takes the track, laps, pit loss, sectors, tire compounds, stop limit,
overtake rule and a live pace (ms between laps). Start sends them to `GET /api/stream`. The
server simulates the race lap by lap (overtaking off and on in lockstep) and sends each lap
as newline-delimited JSON the moment it is simulated, pausing `pace` ms between laps. Race
Sim shows the race as it arrives and never runs ahead of the latest lap received. The other
pages analyse the finished race, so they show a short notice until the flag drops; then the
server sends the full analysis, byte-identical to `GET /api/race` and to `boxbox export` for
the same settings, and the page swaps to it without losing its place. Without a server the
page still opens from a file with the bundled race, shows an Offline chip and disables Start.

Server facts: bound to `127.0.0.1` only; GET and OPTIONS only; request head capped at
8 KB and 5 s; static files only from `frontend/` with an extension whitelist; one thread per
connection, at most 16 connections and 4 streamed races (503 beyond); a stream stops when the
client leaves; limits keep a request bounded (1 to 300 laps, at most 6 compounds, 8 sectors,
4 stops, pace 0 to 2000 ms). `PORT=9000` or `--port` changes the port. Only `make serve`
links sockets and threads. Limits: the event log (overtakes, holds) is produced when the race
ends, so during the live phase the feed lists pit stops only; the analysis pages wait for the
flag; per-driver plans are not editable.

Things to know:

- Without the server the data is precomputed. A different race (`--laps`, `--pit-loss`,
  `--compound`, `--sector`) then needs a new `mingw32-make export ARGS="..."`; the pages show
  the command.
- The export is byte-identical for identical inputs, and its self-checks (the DP trace
  against `optimize()`, the replayed tree nodes against the real trees, the bisection
  replay, the FR-8 closure, event-log validation) run before anything is written.
- The core, the CLI's other commands and `make test` do not depend on the frontend. The
  one language exception to "C++ only" is `frontend/` itself (HTML, CSS, JavaScript).
- The track outline is a generated drawing, and sector times are a modelled split of each
  lap, not measurements; the pages say so where they are shown.
- Full specification, per-phase notes and the list of what was not built:
  `frontend/FRONTEND.md`.

## Status

| Phase | Content | State |
| --- | --- | --- |
| 0–3 | Scaffold, optimizer, simulation fidelity, loop closure | Done |
| 4 | Min-heap leaderboard, overtaking rule, zero warnings | Done |
| 5 | Test harness (3311 checks at the time; 331,271 now across all modules) | Done |
| 5a | Backend expansion: tire intelligence, driver analytics, event engine, strategy lab, benchmarks | Done — see the module notes in `docs/` |
| 6 | Frontend: offline web dashboard over a JSON export (replaces the planned Dear ImGui GUI) | Done — see `frontend/FRONTEND.md` |
| 7 | Live backend: `make serve` plus the Race setup drawer | Done — see `frontend/FRONTEND.md` |
| 8 | Live streaming: the race is simulated and sent lap by lap (`/api/stream`), threaded server | Done — see `frontend/FRONTEND.md` |

Deliberately out of scope: weather, safety cars, telemetry, networking (except the loopback
`make serve` target), save files,
randomness, and fuel, ERS or DRS modelling (PRD §2.2).
