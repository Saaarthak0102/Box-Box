#ifndef BOXBOX_CLI_EXPORT_COMMAND_HPP
#define BOXBOX_CLI_EXPORT_COMMAND_HPP

#include <cstddef>
#include <functional>
#include <iosfwd>
#include <string>
#include <vector>

#include "boxbox/PitStrategy.hpp"
#include "boxbox/RaceSimulator.hpp"

namespace boxbox {

/// Exit statuses, matching the rest of the CLI.
inline constexpr int kExportOk = 0;
inline constexpr int kExportUsageError = 1;   ///< bad arguments, or the files could not be written
inline constexpr int kExportInfeasible = 2;   ///< no feasible strategy for this race
inline constexpr int kExportCheckFailed = 3;  ///< a self-check on the exported data failed

/// The `export` command group. main.cpp builds the PitStrategy from the shared
/// race options and passes everything after the word `export` here:
///
///     export [--out DIR] [--max-stops N] [--alternatives K]
///            [--sweep FROM:TO:STEP] [--min-gap S] [--pass-margin S]
///
/// It writes DIR/bundle.json and DIR/bundle.js (the same data; the .js form is
/// `window.BOXBOX = {...};` so a page opened from file:// can load it with a
/// plain <script> tag). The web frontend renders this bundle and computes
/// nothing of its own.
///
/// This file only runs the existing core and serialises what comes back. The one
/// exception is the DP fill trace and the brute-force reference, which replay the
/// optimizer's recurrence over PitStrategy's public stintCost() so the frontend
/// can animate it; both are checked against PitStrategy::optimize() before
/// anything is written, so they cannot drift from the real optimizer.
int runExportCommand(const std::vector<std::string>& args, const PitStrategy& strategy,
                     std::ostream& out, std::ostream& err);

void printExportHelp(std::ostream& out);

/// What the bundle contains beyond the race itself.
struct ExportSettings {
    OvertakeRule overtake;       ///< used for the "overtake on" run; `enabled` is forced on
    int maxStops = 3;            ///< stop counts 0..maxStops in the stop-count comparison
    std::size_t alternatives = 5;  ///< how many cheapest distinct plans to list
    double sweepFrom = 0.0;      ///< pit-loss sweep range, seconds
    double sweepTo = 40.0;
    double sweepStep = 2.0;
};

/// Write the whole bundle as one JSON document. Deterministic: the same inputs
/// give byte-identical output (no clock, no timings, no randomness).
///
/// Returns false, with the reason in `failure`, when a self-check fails: the DP
/// trace disagrees with PitStrategy::optimize(), the FR-8 loop closure fails, or
/// an event log fails state-machine validation. The stream then holds a partial
/// document that must not be used.
///
/// COST: dominated by the sweep, O(P*N*C*M) for P sweep points, plus two race
/// replays and the stop-count and alternatives queries (see StrategyAnalytics).
/// \throws std::invalid_argument for a bad setting or an infeasible/empty race.
bool writeBundleJson(std::ostream& out, const PitStrategy& strategy, const ExportSettings& settings,
                     std::string& failure);

/// Where a streamed race goes. The server wraps a socket in one; tests wrap a vector of strings.
class LineSink {
public:
    virtual ~LineSink() = default;
    /// Take one complete line (it ends with '\n'). Returns false when the receiver has gone, which
    /// ends the stream.
    virtual bool write(const std::string& line) = 0;
};

/// Pauses for this many milliseconds. Injected so the core never reads a clock and tests never wait.
using Sleeper = std::function<void(int)>;

/// The longest pause between laps a request may ask for.
inline constexpr int kMaxPaceMs = 2000;

/// Run the race lap by lap and send each lap as it is simulated, as newline-delimited JSON:
///
///   {"type":"start", "meta", "track", "compounds", "optimal", "runs":{"overtakeOff|On":{overtake, drivers}}}
///   {"type":"lap", "lap":n, "runs":{"overtakeOff":<lap row object>, "overtakeOn":<lap row object>}}   x N
///   {"type":"complete", "bundle":<exactly what writeBundleJson writes>}
///   {"type":"error", "message":...}                       only if a late self-check fails
///
/// The two replays (overtaking off and on) advance in lockstep, one advanceLap() each per round, and
/// each lap row is written by the same function the bundle uses, so a streamed row is the same bytes as
/// the bundle's row. After every lap but the last, `sleep(paceMs)` is called when paceMs > 0.
///
/// Everything that can throw on a bad setting runs before the first line is sent. Returns false, with
/// the reason in `failure`, when the sink goes away (the race stops at once) or the final bundle fails
/// a self-check (an "error" line is sent first).
///
/// COST: the same simulation work as the bundle's two replays, done lap by lap (O(D log D) per lap
/// per replay with overtaking on), plus one writeBundleJson at the end.
/// \throws std::invalid_argument as writeBundleJson does, or if paceMs is outside 0..kMaxPaceMs.
bool streamBundle(const PitStrategy& strategy, const ExportSettings& settings, int paceMs, LineSink& sink,
                  const Sleeper& sleep, std::string& failure);

}  // namespace boxbox

#endif  // BOXBOX_CLI_EXPORT_COMMAND_HPP
