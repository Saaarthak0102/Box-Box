#ifndef BOXBOX_CLI_RACE_CONFIG_HPP
#define BOXBOX_CLI_RACE_CONFIG_HPP

#include <string>
#include <utility>
#include <vector>

#include "ExportCommand.hpp"
#include "boxbox/PitStrategy.hpp"
#include "boxbox/TireCompound.hpp"
#include "boxbox/Track.hpp"

namespace boxbox {

/// Bounds on what a request may ask for. The server runs one race at a time, so these keep a
/// single request from tying it up: every figure here is a cost driver of the export.
inline constexpr int kMinLaps = 1;
inline constexpr int kMaxLaps = 300;
inline constexpr std::size_t kMaxConfigCompounds = 6;
inline constexpr std::size_t kMaxConfigSectors = 8;
inline constexpr int kMaxConfigStops = 4;
inline constexpr std::size_t kMaxConfigAlternatives = 20;
inline constexpr std::size_t kMaxConfigSweepPoints = 60;
inline constexpr int kMaxConfigStint = 200;
inline constexpr std::size_t kMaxConfigNameLength = 64;
inline constexpr double kMaxConfigSeconds = 1000.0;
inline constexpr double kMaxConfigPitLoss = 1.0e6;

struct SectorConfig {
    std::string name;
    double seconds = 0.0;
};

struct CompoundConfig {
    std::string name;
    double basePace = 0.0;
    double degradationPerLap = 0.0;
    int maxStintLaps = 1;
    int cliffLap = -1;  ///< negative disables the cliff
    double cliffDegradationPerLap = 0.0;
};

/// Everything a race request can set. The defaults are the CLI's defaults, so an empty request
/// gives the same race as `boxbox export` with no options.
struct RaceConfig {
    std::string trackName = "Generic Circuit";
    int laps = 50;
    double pitLoss = 22.0;
    std::vector<SectorConfig> sectors;
    std::vector<CompoundConfig> compounds;
    double minGap = 0.5;       ///< the overtake rule used for the "overtake on" run
    double passMargin = 1.0;
    int maxStops = 3;
    std::size_t alternatives = 5;
    double sweepFrom = 0.0;
    double sweepTo = 40.0;
    double sweepStep = 2.0;
    int paceMs = 500;          ///< live stream only: pause between laps, 0 to kMaxPaceMs; /api/race ignores it
};

/// The default race: 50 laps, 22 s pit loss, the CLI's three sectors and SOFT/MEDIUM/HARD.
RaceConfig defaultRaceConfig();

/// Decode %XX escapes and '+' (as a space), as in a URL query. A control character in the result,
/// or an incomplete or non-hex escape, is an error.
/// \throws std::invalid_argument
std::string percentDecode(const std::string& text);

/// Split `a=b&c=d` into decoded (key, value) pairs, in order. Empty segments are skipped; a
/// segment with no '=' has an empty value. \throws std::invalid_argument for a bad escape.
std::vector<std::pair<std::string, std::string>> splitQuery(const std::string& query);

/// Build a race from a URL query string. Keys: track, laps, pitLoss, sector (repeatable, SECONDS
/// or NAME:SECONDS), compound (repeatable, NAME:BASEPACE:DEG:MAXSTINT[:CLIFFLAP:CLIFFDEG]),
/// minGap, passMargin, maxStops, alternatives, sweep (FROM:TO:STEP), pace (ms between streamed
/// laps, 0 to kMaxPaceMs). The first sector or compound
/// given replaces the defaults, as on the command line. Unknown keys, repeated scalar keys and
/// anything outside the limits above are errors.
/// \throws std::invalid_argument with a message that names the key.
RaceConfig parseRaceQuery(const std::string& query);

/// A lap that takes zero or negative time is not a race. lapDelta never falls below basePace, so
/// the fresh-tire lap is the quickest a compound can run. Used by both the CLI and makeStrategy.
/// \throws std::invalid_argument naming the compound.
void requirePositiveFreshLap(const Track& track, const std::vector<TireCompound>& compounds);

/// The PitStrategy for a config, with the same check as the CLI (requirePositiveFreshLap).
/// \throws std::invalid_argument
PitStrategy makeStrategy(const RaceConfig& config);

/// The export settings a config asks for.
ExportSettings makeExportSettings(const RaceConfig& config);

/// The config and the limits as JSON, for the frontend's setup form.
void writeRaceConfigJson(std::ostream& out, const RaceConfig& config);

}  // namespace boxbox

#endif  // BOXBOX_CLI_RACE_CONFIG_HPP
