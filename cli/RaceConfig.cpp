#include "RaceConfig.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <exception>
#include <ostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "boxbox/JsonWriter.hpp"
#include "boxbox/RaceSimulator.hpp"
#include "boxbox/TireCompound.hpp"
#include "boxbox/Track.hpp"

namespace boxbox {

namespace {

[[noreturn]] void fail(const std::string& key, const std::string& why) {
    throw std::invalid_argument(key + ": " + why);
}

double parseNumber(const std::string& text, const std::string& key) {
    std::size_t consumed = 0;
    double value = 0.0;
    bool ok = true;
    try {
        value = std::stod(text, &consumed);
    } catch (const std::exception&) {
        ok = false;
    }
    if (!ok || consumed != text.size() || !std::isfinite(value)) {
        fail(key, "expected a finite number, got \"" + text + "\"");
    }
    return value;
}

int parseWhole(const std::string& text, const std::string& key) {
    std::size_t consumed = 0;
    long value = 0;
    bool ok = true;
    try {
        value = std::stol(text, &consumed, 10);
    } catch (const std::exception&) {
        ok = false;
    }
    if (!ok || consumed != text.size() || value < -1000000L || value > 1000000L) {
        fail(key, "expected a whole number, got \"" + text + "\"");
    }
    return static_cast<int>(value);
}

/// A number as a person would write it: 22, not 22.000000.
std::string numberText(double value) {
    std::ostringstream text;
    text << value;
    return text.str();
}

void requireRange(double value, double low, double high, const std::string& key) {
    if (value < low || value > high) {
        fail(key, "must be between " + numberText(low) + " and " + numberText(high));
    }
}

void requireWhole(int value, int low, int high, const std::string& key) {
    if (value < low || value > high) {
        fail(key, "must be between " + std::to_string(low) + " and " + std::to_string(high));
    }
}

std::vector<std::string> splitOn(const std::string& text, char separator) {
    std::vector<std::string> parts;
    std::string current;
    for (const char ch : text) {
        if (ch == separator) {
            parts.push_back(current);
            current.clear();
        } else {
            current.push_back(ch);
        }
    }
    parts.push_back(current);
    return parts;
}

void requireName(const std::string& name, const std::string& key, std::size_t maxLength) {
    if (name.empty()) {
        fail(key, "the name must not be empty");
    }
    if (name.size() > maxLength) {
        fail(key, "the name is longer than " + std::to_string(maxLength) + " characters");
    }
}

SectorConfig parseSector(const std::string& spec, std::size_t index) {
    const std::vector<std::string> parts = splitOn(spec, ':');
    SectorConfig sector;
    if (parts.size() == 1U) {
        sector.name = "S" + std::to_string(index + 1U);
        sector.seconds = parseNumber(parts[0], "sector");
    } else if (parts.size() == 2U) {
        sector.name = parts[0].empty() ? "S" + std::to_string(index + 1U) : parts[0];
        sector.seconds = parseNumber(parts[1], "sector");
    } else {
        fail("sector", "expected SECONDS or NAME:SECONDS, got \"" + spec + "\"");
    }
    requireName(sector.name, "sector", 16U);
    requireRange(sector.seconds, 0.0, kMaxConfigSeconds, "sector");
    return sector;
}

CompoundConfig parseCompound(const std::string& spec) {
    const std::vector<std::string> parts = splitOn(spec, ':');
    if (parts.size() != 4U && parts.size() != 6U) {
        fail("compound", "expected NAME:BASEPACE:DEG:MAXSTINT or NAME:BASEPACE:DEG:MAXSTINT:CLIFFLAP:CLIFFDEG, got \"" + spec + "\"");
    }
    CompoundConfig c;
    c.name = parts[0];
    requireName(c.name, "compound", 16U);
    c.basePace = parseNumber(parts[1], "compound base pace");
    c.degradationPerLap = parseNumber(parts[2], "compound degradation");
    c.maxStintLaps = parseWhole(parts[3], "compound max stint");
    requireRange(c.basePace, -100.0, 100.0, "compound base pace");
    requireRange(c.degradationPerLap, 0.0, 10.0, "compound degradation");
    requireWhole(c.maxStintLaps, 1, kMaxConfigStint, "compound max stint");
    if (parts.size() == 6U) {
        c.cliffLap = parseWhole(parts[4], "compound cliff lap");
        c.cliffDegradationPerLap = parseNumber(parts[5], "compound cliff degradation");
        requireWhole(c.cliffLap, -1, kMaxConfigStint, "compound cliff lap");
        requireRange(c.cliffDegradationPerLap, 0.0, 10.0, "compound cliff degradation");
    }
    return c;
}

int hexValue(char ch) {
    if (ch >= '0' && ch <= '9') { return ch - '0'; }
    if (ch >= 'a' && ch <= 'f') { return ch - 'a' + 10; }
    if (ch >= 'A' && ch <= 'F') { return ch - 'A' + 10; }
    return -1;
}

}  // namespace

RaceConfig defaultRaceConfig() {
    RaceConfig config;
    config.sectors = {{"S1", 28.4}, {"S2", 31.2}, {"S3", 30.4}};
    for (const TireCompound& compound : defaultCompounds()) {
        CompoundConfig c;
        c.name = compound.name();
        c.basePace = compound.basePace();
        c.degradationPerLap = compound.degradationPerLap();
        c.maxStintLaps = compound.maxStintLaps();
        c.cliffLap = compound.cliffLap();
        c.cliffDegradationPerLap = compound.cliffDegradationPerLap();
        config.compounds.push_back(c);
    }
    const OvertakeRule rule;
    config.minGap = rule.minGap;
    config.passMargin = rule.passMargin;
    return config;
}

std::string percentDecode(const std::string& text) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char ch = text[i];
        if (ch == '+') {
            out.push_back(' ');
        } else if (ch == '%') {
            if (i + 2U >= text.size()) {
                throw std::invalid_argument("an incomplete % escape");
            }
            const int hi = hexValue(text[i + 1U]), lo = hexValue(text[i + 2U]);
            if (hi < 0 || lo < 0) {
                throw std::invalid_argument("a % escape that is not two hex digits");
            }
            out.push_back(static_cast<char>(hi * 16 + lo));
            i += 2U;
        } else {
            out.push_back(ch);
        }
    }
    for (const char ch : out) {
        const unsigned char u = static_cast<unsigned char>(ch);
        if (u < 0x20U || u == 0x7FU) {
            throw std::invalid_argument("a control character");
        }
    }
    return out;
}

std::vector<std::pair<std::string, std::string>> splitQuery(const std::string& query) {
    std::vector<std::pair<std::string, std::string>> pairs;
    for (const std::string& segment : splitOn(query, '&')) {
        if (segment.empty()) {
            continue;
        }
        const std::size_t eq = segment.find('=');
        if (eq == std::string::npos) {
            pairs.emplace_back(percentDecode(segment), std::string());
        } else {
            pairs.emplace_back(percentDecode(segment.substr(0, eq)), percentDecode(segment.substr(eq + 1U)));
        }
    }
    return pairs;
}

RaceConfig parseRaceQuery(const std::string& query) {
    RaceConfig config = defaultRaceConfig();
    bool sectorsGiven = false, compoundsGiven = false;
    std::set<std::string> seen;

    std::vector<std::pair<std::string, std::string>> pairs;
    try {
        pairs = splitQuery(query);
    } catch (const std::invalid_argument& error) {
        fail("query", error.what());
    }

    for (const auto& pair : pairs) {
        const std::string& key = pair.first;
        const std::string& value = pair.second;
        const bool repeatable = (key == "sector" || key == "compound");
        if (!repeatable && !seen.insert(key).second) {
            fail(key, "given more than once");
        }

        if (key == "track") {
            requireName(value, key, kMaxConfigNameLength);
            config.trackName = value;
        } else if (key == "laps") {
            config.laps = parseWhole(value, key);
            requireWhole(config.laps, kMinLaps, kMaxLaps, key);
        } else if (key == "pitLoss") {
            config.pitLoss = parseNumber(value, key);
            requireRange(config.pitLoss, 0.0, kMaxConfigPitLoss, key);
        } else if (key == "sector") {
            if (!sectorsGiven) { config.sectors.clear(); sectorsGiven = true; }
            config.sectors.push_back(parseSector(value, config.sectors.size()));
            if (config.sectors.size() > kMaxConfigSectors) {
                fail(key, "at most " + std::to_string(kMaxConfigSectors) + " sectors");
            }
        } else if (key == "compound") {
            if (!compoundsGiven) { config.compounds.clear(); compoundsGiven = true; }
            config.compounds.push_back(parseCompound(value));
            if (config.compounds.size() > kMaxConfigCompounds) {
                fail(key, "at most " + std::to_string(kMaxConfigCompounds) + " compounds");
            }
        } else if (key == "minGap") {
            config.minGap = parseNumber(value, key);
            requireRange(config.minGap, kMinOvertakeGap, kMaxConfigSeconds, key);
        } else if (key == "passMargin") {
            config.passMargin = parseNumber(value, key);
            requireRange(config.passMargin, 0.0, kMaxConfigSeconds, key);
        } else if (key == "maxStops") {
            config.maxStops = parseWhole(value, key);
            requireWhole(config.maxStops, 0, kMaxConfigStops, key);
        } else if (key == "alternatives") {
            const int count = parseWhole(value, key);
            requireWhole(count, 1, static_cast<int>(kMaxConfigAlternatives), key);
            config.alternatives = static_cast<std::size_t>(count);
        } else if (key == "pace") {
            config.paceMs = parseWhole(value, key);
            requireWhole(config.paceMs, 0, kMaxPaceMs, key);
        } else if (key == "sweep") {
            const std::vector<std::string> parts = splitOn(value, ':');
            if (parts.size() != 3U) {
                fail(key, "expected FROM:TO:STEP, got \"" + value + "\"");
            }
            config.sweepFrom = parseNumber(parts[0], key);
            config.sweepTo = parseNumber(parts[1], key);
            config.sweepStep = parseNumber(parts[2], key);
            requireRange(config.sweepFrom, 0.0, kMaxConfigSeconds, key);
            requireRange(config.sweepTo, config.sweepFrom, kMaxConfigSeconds, key);
            if (!(config.sweepStep > 0.0)) {
                fail(key, "the step must be positive");
            }
            if ((config.sweepTo - config.sweepFrom) / config.sweepStep + 1.0 > static_cast<double>(kMaxConfigSweepPoints)) {
                fail(key, "at most " + std::to_string(kMaxConfigSweepPoints) + " sweep points");
            }
        } else {
            fail(key, "unknown option");
        }
    }
    return config;
}

void requirePositiveFreshLap(const Track& track, const std::vector<TireCompound>& compounds) {
    for (const TireCompound& compound : compounds) {
        const double freshLap = track.baseLapTime() + compound.lapDelta(0);
        if (!(freshLap > 0.0)) {
            std::ostringstream shown;
            shown.setf(std::ios::fixed);
            shown.precision(3);
            shown << freshLap;
            throw std::invalid_argument("compound " + compound.name() + ": a fresh-tire lap would take " + shown.str() +
                                        " s; the track's base lap time plus the compound's base pace must be positive");
        }
    }
}

PitStrategy makeStrategy(const RaceConfig& config) {
    Track track(config.trackName, config.laps, config.pitLoss);
    for (const SectorConfig& sector : config.sectors) {
        track.addSector(sector.name, sector.seconds);
    }

    std::vector<TireCompound> compounds;
    for (const CompoundConfig& c : config.compounds) {
        compounds.emplace_back(c.name, c.basePace, c.degradationPerLap, c.maxStintLaps, c.cliffLap, c.cliffDegradationPerLap);
    }

    requirePositiveFreshLap(track, compounds);
    return PitStrategy(track, compounds);
}

ExportSettings makeExportSettings(const RaceConfig& config) {
    ExportSettings settings;
    settings.overtake.minGap = config.minGap;
    settings.overtake.passMargin = config.passMargin;
    settings.maxStops = config.maxStops;
    settings.alternatives = config.alternatives;
    settings.sweepFrom = config.sweepFrom;
    settings.sweepTo = config.sweepTo;
    settings.sweepStep = config.sweepStep;
    return settings;
}

void writeRaceConfigJson(std::ostream& out, const RaceConfig& config) {
    JsonWriter json(out);
    json.beginObject();
    json.key("track").string(config.trackName);
    json.key("laps").integer(config.laps);
    json.key("pitLoss").number(config.pitLoss);
    json.key("sectors").beginArray();
    for (const SectorConfig& s : config.sectors) {
        json.beginObject().key("name").string(s.name).key("seconds").number(s.seconds).endObject();
    }
    json.endArray();
    json.key("compounds").beginArray();
    for (const CompoundConfig& c : config.compounds) {
        json.beginObject()
            .key("name").string(c.name)
            .key("basePace").number(c.basePace)
            .key("degradationPerLap").number(c.degradationPerLap)
            .key("maxStintLaps").integer(c.maxStintLaps)
            .key("cliffLap").integer(c.cliffLap)
            .key("cliffDegradationPerLap").number(c.cliffDegradationPerLap)
            .endObject();
    }
    json.endArray();
    json.key("overtake").beginObject().key("minGap").number(config.minGap).key("passMargin").number(config.passMargin).endObject();
    json.key("maxStops").integer(config.maxStops);
    json.key("alternatives").integer(static_cast<long long>(config.alternatives));
    json.key("pace").integer(config.paceMs);
    json.key("sweep").beginObject().key("from").number(config.sweepFrom).key("to").number(config.sweepTo)
        .key("step").number(config.sweepStep).endObject();
    json.key("limits").beginObject()
        .key("minLaps").integer(kMinLaps).key("maxLaps").integer(kMaxLaps)
        .key("maxCompounds").integer(static_cast<long long>(kMaxConfigCompounds))
        .key("maxSectors").integer(static_cast<long long>(kMaxConfigSectors))
        .key("maxStops").integer(kMaxConfigStops)
        .key("maxStint").integer(kMaxConfigStint)
        .key("maxNameLength").integer(static_cast<long long>(kMaxConfigNameLength))
        .key("maxSeconds").number(kMaxConfigSeconds)
        .key("maxPitLoss").number(kMaxConfigPitLoss)
        .key("minOvertakeGap").number(kMinOvertakeGap)
        .key("maxPaceMs").integer(kMaxPaceMs)
        .endObject();
    json.endObject();
}

}  // namespace boxbox
