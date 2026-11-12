// Box Box: checks for the race-config parser and the in-process API handler.
//
// Nothing here opens a socket. Requests go through parseRequestHead and ApiHandler::handle, so the
// whole request path except the network is exercised. The central check is that /api/race returns
// exactly the bytes `boxbox export` writes for the same race.

#include "ApiTests.hpp"

#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "ApiHandler.hpp"
#include "ExportCommand.hpp"
#include "RaceConfig.hpp"
#include "boxbox/Common.hpp"
#include "boxbox/PitStrategy.hpp"
#include "boxbox/TireCompound.hpp"
#include "boxbox/Track.hpp"

namespace {

using boxbox::ApiHandler;
using boxbox::HttpRequest;
using boxbox::HttpResponse;
using boxbox::RaceConfig;

ApiTestTally g_tally;
std::string g_section;

void beginSection(const std::string& name) {
    g_section = name;
    std::cout << "\n== " << name << '\n';
}

void reportCheck(bool ok, const char* expression, const char* file, int line, const std::string& detail) {
    ++g_tally.checks;
    if (ok) {
        return;
    }
    ++g_tally.failures;
    std::cout << "   FAIL  " << file << ':' << line << "  in " << g_section << '\n';
    std::cout << "         " << expression << '\n';
    if (!detail.empty()) {
        std::cout << "         " << detail << '\n';
    }
}

#define ACHECK(expr) reportCheck((expr), #expr, __FILE__, __LINE__, std::string())
#define ACHECK_MSG(expr, msg) reportCheck((expr), #expr, __FILE__, __LINE__, (msg))
#define ACHECK_NEAR(actual, expected, tol)                                                    \
    reportCheck(std::fabs((actual) - (expected)) <= (tol), #actual " ~= " #expected, __FILE__, \
                __LINE__, "actual " + std::to_string(actual) + "  expected " + std::to_string(expected))

/// True when parsing `query` throws std::invalid_argument whose message contains `needle`.
bool throwsWith(const std::string& query, const std::string& needle) {
    try {
        boxbox::parseRaceQuery(query);
    } catch (const std::invalid_argument& error) {
        return std::string(error.what()).find(needle) != std::string::npos;
    }
    return false;
}

HttpRequest request(const std::string& target, const std::string& method = "GET",
                    const std::string& extraHeaders = std::string()) {
    const boxbox::RequestParse parsed =
        boxbox::parseRequestHead(method + " " + target + " HTTP/1.1\r\nHost: 127.0.0.1\r\n" + extraHeaders);
    return parsed.request;
}

std::string headerOf(const HttpResponse& response, const std::string& name) {
    for (const auto& h : response.headers) {
        if (h.first == name) { return h.second; }
    }
    return std::string();
}

std::string readFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

/// What `boxbox export` writes for a race built the way main.cpp builds one.
std::string cliExportFor(int laps, double pitLoss) {
    boxbox::Track track("Generic Circuit", laps, pitLoss);
    track.addSector("S1", 28.4);
    track.addSector("S2", 31.2);
    track.addSector("S3", 30.4);
    const boxbox::PitStrategy strategy(track, boxbox::defaultCompounds());

    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "boxbox_api_test_export";
    std::ostringstream out, err;
    const int status = boxbox::runExportCommand({"--out", dir.string()}, strategy, out, err);
    const std::string json = (status == boxbox::kExportOk) ? readFile(dir / "bundle.json") : std::string();
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    return json.empty() ? json : json.substr(0, json.size() - 1U);  // the file ends with a newline
}

// ---------------------------------------------------------------------------

void testPercentDecode() {
    beginSection("percentDecode and splitQuery");

    ACHECK(boxbox::percentDecode("") == "");
    ACHECK(boxbox::percentDecode("abc") == "abc");
    ACHECK(boxbox::percentDecode("%41%42%43") == "ABC");
    ACHECK(boxbox::percentDecode("a+b") == "a b");
    ACHECK(boxbox::percentDecode("a%2Bb") == "a+b");
    ACHECK(boxbox::percentDecode("%e2%82%ac").size() == 3U);       // a euro sign: three UTF-8 bytes, accepted
    ACHECK(boxbox::percentDecode("100%25") == "100%");

    for (const char* bad : {"%", "%4", "%zz", "%4g", "%00", "%0a", "%7f", "a%"}) {
        bool threw = false;
        try { boxbox::percentDecode(bad); } catch (const std::invalid_argument&) { threw = true; }
        ACHECK_MSG(threw, std::string("should be rejected: ") + bad);
    }

    const auto pairs = boxbox::splitQuery("a=1&&b&c=%20&d=x%3Dy");
    ACHECK(pairs.size() == 4U);
    if (pairs.size() == 4U) {
        ACHECK(pairs[0].first == "a" && pairs[0].second == "1");
        ACHECK(pairs[1].first == "b" && pairs[1].second.empty());
        ACHECK(pairs[2].first == "c" && pairs[2].second == " ");
        ACHECK(pairs[3].first == "d" && pairs[3].second == "x=y");
    }
    ACHECK(boxbox::splitQuery("").empty());
    ACHECK(boxbox::splitQuery("&&&").empty());
}

void testRaceQuery() {
    beginSection("parseRaceQuery: defaults, every key, and every limit");

    // No options: the CLI's defaults.
    {
        const RaceConfig config = boxbox::parseRaceQuery("");
        const RaceConfig defaults = boxbox::defaultRaceConfig();
        ACHECK(config.laps == 50 && defaults.laps == 50);
        ACHECK_NEAR(config.pitLoss, 22.0, boxbox::kTimeEpsilon);
        ACHECK(config.sectors.size() == 3U && config.compounds.size() == 3U);
        ACHECK(config.trackName == "Generic Circuit");
        ACHECK(config.compounds[0].name == "SOFT" && config.compounds[2].name == "HARD");
        ACHECK_NEAR(config.sectors[0].seconds + config.sectors[1].seconds + config.sectors[2].seconds, 90.0, 1.0e-9);
        ACHECK(config.maxStops == 3 && config.alternatives == 5U);
        ACHECK_NEAR(config.minGap, 0.5, boxbox::kTimeEpsilon);
        ACHECK_NEAR(config.passMargin, 1.0, boxbox::kTimeEpsilon);
    }

    // Every key at once. The first sector and compound replace the defaults, as on the command line.
    {
        const RaceConfig c = boxbox::parseRaceQuery(
            "laps=30&pitLoss=18.5&track=Monza%20GP&sector=20&sector=Mid:25&compound=A:0:1:3&compound=B:2:0:4:2:0.1"
            "&minGap=0.8&passMargin=2&maxStops=2&alternatives=7&sweep=0:10:5");
        ACHECK(c.laps == 30);
        ACHECK_NEAR(c.pitLoss, 18.5, boxbox::kTimeEpsilon);
        ACHECK(c.trackName == "Monza GP");
        ACHECK(c.sectors.size() == 2U && c.sectors[0].name == "S1" && c.sectors[1].name == "Mid");
        ACHECK_NEAR(c.sectors[1].seconds, 25.0, boxbox::kTimeEpsilon);
        ACHECK(c.compounds.size() == 2U && c.compounds[0].name == "A" && c.compounds[0].cliffLap == -1);
        ACHECK(c.compounds[1].maxStintLaps == 4 && c.compounds[1].cliffLap == 2);
        ACHECK_NEAR(c.compounds[1].cliffDegradationPerLap, 0.1, boxbox::kTimeEpsilon);
        ACHECK_NEAR(c.minGap, 0.8, boxbox::kTimeEpsilon);
        ACHECK_NEAR(c.passMargin, 2.0, boxbox::kTimeEpsilon);
        ACHECK(c.maxStops == 2 && c.alternatives == 7U);
        ACHECK_NEAR(c.sweepTo, 10.0, boxbox::kTimeEpsilon);
        ACHECK_NEAR(c.sweepStep, 5.0, boxbox::kTimeEpsilon);
    }
    ACHECK(boxbox::parseRaceQuery("track=Silver+stone").trackName == "Silver stone");

    // The edges that are allowed.
    ACHECK(boxbox::parseRaceQuery("laps=1").laps == 1);
    ACHECK(boxbox::parseRaceQuery("laps=300").laps == 300);
    ACHECK(boxbox::parseRaceQuery("pitLoss=0").pitLoss < 1.0e-9);
    ACHECK(boxbox::parseRaceQuery("maxStops=0").maxStops == 0);
    ACHECK(boxbox::parseRaceQuery("maxStops=4").maxStops == 4);
    ACHECK(boxbox::parseRaceQuery("sweep=0:59:1").sweepTo > 58.0);     // exactly 60 points
    ACHECK(boxbox::parseRaceQuery("sector=1&sector=1&sector=1&sector=1&sector=1&sector=1&sector=1&sector=1").sectors.size() == 8U);

    // Everything outside the limits, and every malformed value, names its key.
    ACHECK(throwsWith("laps=0", "laps"));
    ACHECK(throwsWith("laps=301", "laps"));
    ACHECK(throwsWith("laps=-5", "laps"));
    ACHECK(throwsWith("laps=1.5", "laps"));
    ACHECK(throwsWith("laps=abc", "laps"));
    ACHECK(throwsWith("laps=", "laps"));
    ACHECK(throwsWith("laps=99999999999", "laps"));
    ACHECK(throwsWith("pitLoss=-1", "pitLoss"));
    ACHECK(throwsWith("pitLoss=nan", "pitLoss"));
    ACHECK(throwsWith("pitLoss=inf", "pitLoss"));
    ACHECK(throwsWith("pitLoss=2000000", "pitLoss"));
    ACHECK_MSG(throwsWith("pitLoss=-3", "between 0 and 1e+06"), "range errors print numbers plainly, not 0.000000");
    ACHECK(throwsWith("laps=0", "between 1 and 300"));
    ACHECK(throwsWith("track=", "track"));
    ACHECK(throwsWith("track=" + std::string(65, 'x'), "track"));
    ACHECK(throwsWith("track=a%0Ab", "query"));
    ACHECK(throwsWith("sector=a:b:c", "sector"));
    ACHECK(throwsWith("sector=-1", "sector"));
    ACHECK(throwsWith("sector=5000", "sector"));
    ACHECK(throwsWith("sector=" + std::string(17, 'n') + ":5", "sector"));
    ACHECK(throwsWith("sector=1&sector=1&sector=1&sector=1&sector=1&sector=1&sector=1&sector=1&sector=1", "at most 8"));
    ACHECK(throwsWith("compound=A:0:1", "compound"));
    ACHECK(throwsWith("compound=A:0:1:3:5", "compound"));
    ACHECK(throwsWith("compound=:0:1:3", "compound"));
    ACHECK(throwsWith("compound=A:x:1:3", "compound"));
    ACHECK(throwsWith("compound=A:0:-1:3", "compound degradation"));
    ACHECK(throwsWith("compound=A:0:1:0", "compound max stint"));
    ACHECK(throwsWith("compound=A:0:1:201", "compound max stint"));
    ACHECK(throwsWith("compound=A:500:1:3", "compound base pace"));
    ACHECK(throwsWith("compound=A:0:1:3:5:-1", "compound cliff degradation"));
    ACHECK(throwsWith("compound=A:0:1:3&compound=B:0:1:3&compound=C:0:1:3&compound=D:0:1:3&compound=E:0:1:3&compound=F:0:1:3&compound=G:0:1:3", "at most 6"));
    ACHECK(throwsWith("minGap=0", "minGap"));
    ACHECK(throwsWith("minGap=0.0001", "minGap"));
    ACHECK(throwsWith("passMargin=-1", "passMargin"));
    ACHECK(throwsWith("maxStops=5", "maxStops"));
    ACHECK(throwsWith("maxStops=-1", "maxStops"));
    ACHECK(throwsWith("alternatives=0", "alternatives"));
    ACHECK(throwsWith("alternatives=21", "alternatives"));
    ACHECK(throwsWith("sweep=0:10", "sweep"));
    ACHECK(throwsWith("sweep=0:10:0", "sweep"));
    ACHECK(throwsWith("sweep=10:0:1", "sweep"));
    ACHECK(throwsWith("sweep=0:100:1", "at most 60"));
    ACHECK(throwsWith("sweep=0:2000:5", "sweep"));

    // Strict: unknown keys and repeated scalar keys are refused rather than ignored.
    ACHECK(throwsWith("lapz=50", "unknown option"));
    ACHECK(throwsWith("laps=50&laps=60", "more than once"));
    ACHECK(throwsWith("pitLoss=1&pitLoss=2", "more than once"));
}

void testMakeStrategy() {
    beginSection("makeStrategy: the same race the CLI builds");

    const boxbox::PitStrategy strategy = boxbox::makeStrategy(boxbox::defaultRaceConfig());
    ACHECK(strategy.track().totalLaps() == 50);
    ACHECK_NEAR(strategy.track().baseLapTime(), 90.0, 1.0e-9);
    ACHECK(strategy.compounds().size() == 3U);
    ACHECK_NEAR(strategy.optimize().totalTime, 4549.28, 1.0e-6);       // the default race, as the export shows it

    // A compound whose fresh lap would take no time is refused, like main.cpp.
    RaceConfig bad = boxbox::defaultRaceConfig();
    bad.compounds[0].basePace = -95.0;
    bool threw = false;
    try { boxbox::makeStrategy(bad); } catch (const std::invalid_argument& error) {
        threw = std::string(error.what()).find("fresh-tire lap") != std::string::npos;
    }
    ACHECK_MSG(threw, "a non-positive fresh lap must be refused");

    // The overtake rule and the sweep carry through to the export settings.
    const boxbox::RaceConfig c = boxbox::parseRaceQuery("minGap=0.9&maxStops=1&alternatives=3&sweep=0:20:5");
    const boxbox::ExportSettings s = boxbox::makeExportSettings(c);
    ACHECK_NEAR(s.overtake.minGap, 0.9, boxbox::kTimeEpsilon);
    ACHECK(s.maxStops == 1 && s.alternatives == 3U);
    ACHECK_NEAR(s.sweepTo, 20.0, boxbox::kTimeEpsilon);
}

void testRequestParsing() {
    beginSection("parseRequestHead: strict and bounded");

    {
        const boxbox::RequestParse p = boxbox::parseRequestHead("GET /api/race?laps=10&x=%20 HTTP/1.1\r\nHost: localhost\r\nOrigin: null\r\nX-Thing:   padded  ");
        ACHECK(p.ok);
        ACHECK(p.request.method == "GET" && p.request.path == "/api/race" && p.request.query == "laps=10&x=%20");
        ACHECK(p.request.header("host") == "localhost" && p.request.header("origin") == "null");
        ACHECK_MSG(p.request.header("x-thing") == "padded", "values are trimmed, names lower-cased");
    }
    ACHECK(boxbox::parseRequestHead("GET / HTTP/1.0\r\n").ok);
    ACHECK(boxbox::parseRequestHead("GET /\r\n").status == 400);
    ACHECK(boxbox::parseRequestHead("").status == 400);
    ACHECK(boxbox::parseRequestHead("get / HTTP/1.1\r\n").status == 400);
    ACHECK(boxbox::parseRequestHead("GET x HTTP/1.1\r\n").status == 400);
    ACHECK(boxbox::parseRequestHead("GET /a b HTTP/1.1\r\n").status == 400);
    ACHECK(boxbox::parseRequestHead("GET /a#frag HTTP/1.1\r\n").status == 400);
    ACHECK(boxbox::parseRequestHead("GET / HTTP/2\r\n").status == 505);
    ACHECK(boxbox::parseRequestHead("GET / FTP/1.1\r\n").status == 400);
    ACHECK(boxbox::parseRequestHead("GET / HTTP/1.1\r\nNoColonHere\r\n").status == 400);
    ACHECK(boxbox::parseRequestHead("GET / HTTP/1.1\r\n: empty-name\r\n").status == 400);
    ACHECK(boxbox::parseRequestHead("GET / HTTP/1.1\r\nBad Name: x\r\n").status == 400);
    ACHECK(boxbox::parseRequestHead("GET / HTTP/1.1\nHost: x\n").status == 400);       // bare LF
    ACHECK(boxbox::parseRequestHead("GET /" + std::string(3000, 'a') + " HTTP/1.1\r\n").status == 414);
    ACHECK(boxbox::parseRequestHead("GET / HTTP/1.1\r\nX: " + std::string(boxbox::kMaxRequestHead, 'a') + "\r\n").status == 431);
    {
        std::string many = "GET / HTTP/1.1\r\n";
        for (int i = 0; i < 70; ++i) { many += "H" + std::to_string(i) + ": v\r\n"; }
        ACHECK(boxbox::parseRequestHead(many).status == 431);
    }

    HttpResponse r;
    r.body = "hello";
    r.headers.emplace_back("X-A", "1");
    const std::string wire = r.serialize();
    ACHECK(wire.compare(0, 17, "HTTP/1.1 200 OK\r\n") == 0);
    ACHECK(wire.find("Content-Length: 5\r\n") != std::string::npos);
    ACHECK(wire.find("Connection: close\r\n") != std::string::npos);
    ACHECK(wire.find("X-A: 1\r\n") != std::string::npos);
    ACHECK(wire.size() >= 9U && wire.substr(wire.size() - 9U) == "\r\n\r\nhello");
}

void testHandlerBasics() {
    beginSection("ApiHandler: health, defaults, methods, errors, CORS");

    const ApiHandler handler("frontend");

    const HttpResponse health = handler.handle(request("/api/health"));
    ACHECK(health.status == 200);
    ACHECK(health.body.find("\"ok\":true") != std::string::npos && health.body.find("\"engine\":\"boxbox\"") != std::string::npos);

    const HttpResponse defaults = handler.handle(request("/api/defaults"));
    ACHECK(defaults.status == 200);
    ACHECK(defaults.body.find("\"laps\":50") != std::string::npos && defaults.body.find("\"name\":\"SOFT\"") != std::string::npos);
    ACHECK(defaults.body.find("\"limits\":{") != std::string::npos && defaults.body.find("\"maxLaps\":300") != std::string::npos);

    ACHECK(handler.handle(request("/api/nope")).status == 404);
    ACHECK(handler.handle(request("/api/health", "POST")).status == 405);
    ACHECK(headerOf(handler.handle(request("/api/health", "DELETE")), "Allow") == "GET, OPTIONS");
    ACHECK(handler.handle(request("/api/health", "OPTIONS")).status == 204);

    // Bad races are 400 with a JSON error naming the problem, and nothing is computed.
    for (const char* target : {"/api/race?laps=0", "/api/race?laps=301", "/api/race?lapz=5", "/api/race?compound=A:0:1",
                               "/api/race?pitLoss=-3", "/api/race?compound=A:-99:0:5&sector=1"}) {
        const HttpResponse r = handler.handle(request(target));
        ACHECK_MSG(r.status == 400, target);
        ACHECK_MSG(r.body.compare(0, 10, "{\"error\":\"") == 0, target);
    }

    // CORS: only a page opened from a file or served from this machine may read answers.
    const auto allowOrigin = [&](const std::string& origin) {
        return headerOf(handler.handle(request("/api/health", "GET", "Origin: " + origin + "\r\n")), "Access-Control-Allow-Origin");
    };
    ACHECK(allowOrigin("null") == "null");
    ACHECK(allowOrigin("http://localhost:5173") == "http://localhost:5173");
    ACHECK(allowOrigin("http://127.0.0.1:8080") == "http://127.0.0.1:8080");
    ACHECK(allowOrigin("http://localhost") == "http://localhost");
    ACHECK(allowOrigin("http://evil.example").empty());
    ACHECK(allowOrigin("http://localhost.evil.example").empty());
    ACHECK(allowOrigin("http://127.0.0.1:").empty());
    ACHECK(allowOrigin("http://127.0.0.1:80x").empty());
    ACHECK(allowOrigin("https://localhost:8080").empty());
    ACHECK(headerOf(handler.handle(request("/api/health")), "Access-Control-Allow-Origin").empty());
}

void testRaceEndpoint() {
    beginSection("/api/race: the backend runs, and returns exactly what `boxbox export` writes");

    const ApiHandler handler("frontend");

    // The default race.
    const HttpResponse first = handler.handle(request("/api/race"));
    ACHECK(first.status == 200);
    ACHECK(first.contentType.compare(0, 16, "application/json") == 0);
    ACHECK_MSG(first.body == cliExportFor(50, 22.0), "the API body must equal the CLI export, byte for byte");
    ACHECK(first.body.find("\"laps\":50") != std::string::npos && first.body.find("\"battle\":{") != std::string::npos);

    // Compute time is a header, never in the body, so the body stays deterministic.
    const std::string ms = headerOf(first, "X-Compute-Ms");
    ACHECK(!ms.empty() && ms.find_first_not_of("0123456789") == std::string::npos);
    ACHECK(first.body.find("Compute") == std::string::npos && first.body.find("computeMs") == std::string::npos);

    // Different inputs, different race: the same bytes as the CLI for those inputs.
    const HttpResponse other = handler.handle(request("/api/race?laps=30&pitLoss=18"));
    ACHECK(other.status == 200);
    ACHECK_MSG(other.body == cliExportFor(30, 18.0), "laps=30 pitLoss=18 must equal the CLI export");
    ACHECK(other.body != first.body);
    ACHECK(other.body.find("\"laps\":30") != std::string::npos);

    // Deterministic: the same request twice gives the same bytes.
    ACHECK(handler.handle(request("/api/race?laps=12")).body == handler.handle(request("/api/race?laps=12")).body);

    // Percent-encoding reaches the race: a track name with a space and an escaped colon-free name.
    ACHECK(handler.handle(request("/api/race?laps=5&track=Monza%20GP")).body.find("\"name\":\"Monza GP\"") != std::string::npos);

    // A custom compound set reaches the optimizer: with one compound the plan can only use it.
    const HttpResponse custom = handler.handle(request("/api/race?laps=10&pitLoss=15&compound=ONLY:0:0.05:6"));
    ACHECK(custom.status == 200);
    ACHECK(custom.body.find("\"name\":\"ONLY\"") != std::string::npos && custom.body.find("\"name\":\"SOFT\"") == std::string::npos);
}

void testStaticFiles() {
    beginSection("ApiHandler: static files stay inside the root");

    if (!std::filesystem::exists("frontend/index.html")) {
        std::cout << "   (skipped: run from the repository root to check the frontend files)\n";
        return;
    }
    const ApiHandler handler("frontend");

    const HttpResponse index = handler.handle(request("/"));
    ACHECK(index.status == 200 && index.contentType.compare(0, 9, "text/html") == 0 && index.body.find("<title>Box Box</title>") != std::string::npos);
    ACHECK(handler.handle(request("/index.html")).body == index.body);
    ACHECK(handler.handle(request("/js/app.js")).contentType.compare(0, 15, "text/javascript") == 0);
    ACHECK(handler.handle(request("/css/theme.css")).contentType.compare(0, 8, "text/css") == 0);
    ACHECK(handler.handle(request("/index.html?v=3")).status == 200);

    // Nothing outside the root, nothing that is not a whitelisted type, nothing encoded.
    for (const char* target : {"/../Makefile", "/js/../../Makefile", "/..", "/%2e%2e/Makefile", "/%2E%2E%2FMakefile",
                               "/js\\app.js", "/C:/Windows/win.ini", "//etc/passwd", "/js//app.js"}) {
        const HttpResponse r = handler.handle(request(target));
        ACHECK_MSG(r.status == 400 || r.status == 404, std::string("must be refused: ") + target);
        ACHECK_MSG(r.body.find("Box Box") == std::string::npos && r.body.find("CXX") == std::string::npos, target);
    }
    ACHECK(handler.handle(request("/FRONTEND.md")).status == 404);          // a real file, but not a served type
    ACHECK(handler.handle(request("/missing.html")).status == 404);
    ACHECK(handler.handle(request("/js")).status == 404);                   // a directory, no extension
    ACHECK(ApiHandler("no_such_root").handle(request("/index.html")).status == 404);
}

}  // namespace

ApiTestTally runApiTests() {
    g_tally = ApiTestTally();

    testPercentDecode();
    testRaceQuery();
    testMakeStrategy();
    testRequestParsing();
    testHandlerBasics();
    testRaceEndpoint();
    testStaticFiles();

    return g_tally;
}
