#include "ApiHandler.hpp"

#include <algorithm>
#include <chrono>
#include <exception>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "ExportCommand.hpp"
#include "RaceConfig.hpp"
#include "boxbox/JsonWriter.hpp"

namespace boxbox {

namespace {

namespace fs = std::filesystem;

constexpr std::size_t kMaxTarget = 2048;
constexpr std::size_t kMaxHeaders = 64;
constexpr std::uintmax_t kMaxStaticFile = 32U * 1024U * 1024U;
constexpr int kBundleVersionServed = 1;  ///< what /api/health reports; the bundle's own meta.version is authoritative

const char* reasonPhrase(int status) {
    switch (status) {
        case 200: return "OK";
        case 204: return "No Content";
        case 400: return "Bad Request";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 408: return "Request Timeout";
        case 414: return "URI Too Long";
        case 422: return "Unprocessable Entity";
        case 431: return "Request Header Fields Too Large";
        case 500: return "Internal Server Error";
        case 503: return "Service Unavailable";
        case 505: return "HTTP Version Not Supported";
        default: return "Status";
    }
}

HttpResponse errorResponse(int status, const std::string& message) {
    HttpResponse response;
    response.status = status;
    std::ostringstream body;
    JsonWriter json(body);
    json.beginObject().key("error").string(message).endObject();
    response.body = body.str();
    return response;
}

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>((c >= 'A' && c <= 'Z') ? c + 32 : c); });
    return text;
}

std::string trim(const std::string& text) {
    std::size_t a = 0, b = text.size();
    while (a < b && (text[a] == ' ' || text[a] == '\t')) { ++a; }
    while (b > a && (text[b - 1U] == ' ' || text[b - 1U] == '\t')) { --b; }
    return text.substr(a, b - a);
}

bool isTokenChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
}

/// Only a page opened from a file (Origin: null) or served from this machine may read answers.
bool allowedOrigin(const std::string& origin) {
    if (origin == "null") { return true; }
    for (const char* prefix : {"http://127.0.0.1", "http://localhost"}) {
        const std::string p(prefix);
        if (origin == p) { return true; }
        if (origin.size() > p.size() && origin.compare(0, p.size(), p) == 0 && origin[p.size()] == ':') {
            return origin.find_first_not_of("0123456789", p.size() + 1U) == std::string::npos && origin.size() > p.size() + 1U;
        }
    }
    return false;
}

const char* contentTypeFor(const std::string& extension) {
    if (extension == ".html") { return "text/html; charset=utf-8"; }
    if (extension == ".js") { return "text/javascript; charset=utf-8"; }
    if (extension == ".css") { return "text/css; charset=utf-8"; }
    if (extension == ".json") { return "application/json; charset=utf-8"; }
    if (extension == ".svg") { return "image/svg+xml"; }
    if (extension == ".png") { return "image/png"; }
    if (extension == ".ico") { return "image/x-icon"; }
    if (extension == ".txt") { return "text/plain; charset=utf-8"; }
    return nullptr;
}

}  // namespace

// ---------------------------------------------------------------------------
// HttpRequest / HttpResponse
// ---------------------------------------------------------------------------

std::string HttpRequest::header(const std::string& lowerName) const {
    for (const auto& h : headers) {
        if (h.first == lowerName) { return h.second; }
    }
    return std::string();
}

std::string HttpResponse::serialize() const {
    std::string out = "HTTP/1.1 " + std::to_string(status) + " " + reasonPhrase(status) + "\r\n";
    out += "Content-Type: " + contentType + "\r\n";
    out += "Content-Length: " + std::to_string(body.size()) + "\r\n";
    out += "Connection: close\r\n";
    out += "Cache-Control: no-store\r\n";
    out += "X-Content-Type-Options: nosniff\r\n";
    for (const auto& h : headers) {
        out += h.first + ": " + h.second + "\r\n";
    }
    out += "\r\n";
    out += body;
    return out;
}

RequestParse parseRequestHead(const std::string& head) {
    RequestParse result;
    const auto reject = [&](int status, const std::string& why) {
        result.ok = false;
        result.status = status;
        result.error = why;
        return result;
    };

    if (head.size() > kMaxRequestHead) {
        return reject(431, "the request head is larger than " + std::to_string(kMaxRequestHead) + " bytes");
    }

    std::vector<std::string> lines;
    std::size_t start = 0;
    for (;;) {
        const std::size_t end = head.find("\r\n", start);
        if (end == std::string::npos) {
            lines.push_back(head.substr(start));
            break;
        }
        lines.push_back(head.substr(start, end - start));
        start = end + 2U;
    }
    while (!lines.empty() && lines.back().empty()) { lines.pop_back(); }
    if (lines.empty()) { return reject(400, "an empty request"); }
    for (const std::string& line : lines) {
        if (line.find('\r') != std::string::npos || line.find('\n') != std::string::npos) {
            return reject(400, "a line ending that is not CRLF");
        }
    }

    // Request line: METHOD SP TARGET SP VERSION
    const std::string& first = lines[0];
    const std::size_t s1 = first.find(' ');
    const std::size_t s2 = (s1 == std::string::npos) ? std::string::npos : first.find(' ', s1 + 1U);
    if (s1 == std::string::npos || s2 == std::string::npos || first.find(' ', s2 + 1U) != std::string::npos) {
        return reject(400, "a malformed request line");
    }
    HttpRequest request;
    request.method = first.substr(0, s1);
    request.target = first.substr(s1 + 1U, s2 - s1 - 1U);
    const std::string version = first.substr(s2 + 1U);

    if (request.method.empty() || request.method.size() > 16U ||
        !std::all_of(request.method.begin(), request.method.end(), [](char c) { return c >= 'A' && c <= 'Z'; })) {
        return reject(400, "a malformed method");
    }
    if (request.target.size() > kMaxTarget) { return reject(414, "the target is longer than 2048 bytes"); }
    if (request.target.empty() || request.target[0] != '/') { return reject(400, "the target must start with /"); }
    for (const char c : request.target) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u <= 0x20U || u == 0x7FU || c == '#') { return reject(400, "an illegal character in the target"); }
    }
    if (version != "HTTP/1.1" && version != "HTTP/1.0") {
        return reject(version.compare(0, 5, "HTTP/") == 0 ? 505 : 400, "unsupported HTTP version");
    }

    const std::size_t q = request.target.find('?');
    request.path = request.target.substr(0, q);
    request.query = (q == std::string::npos) ? std::string() : request.target.substr(q + 1U);

    if (lines.size() - 1U > kMaxHeaders) { return reject(431, "too many headers"); }
    for (std::size_t i = 1; i < lines.size(); ++i) {
        const std::size_t colon = lines[i].find(':');
        if (colon == std::string::npos || colon == 0U) { return reject(400, "a malformed header"); }
        const std::string name = lines[i].substr(0, colon);
        if (!std::all_of(name.begin(), name.end(), isTokenChar)) { return reject(400, "a malformed header name"); }
        request.headers.emplace_back(lower(name), trim(lines[i].substr(colon + 1U)));
    }

    result.ok = true;
    result.request = request;
    return result;
}

// ---------------------------------------------------------------------------
// ApiHandler
// ---------------------------------------------------------------------------

ApiHandler::ApiHandler(std::string staticRoot) : staticRoot_(std::move(staticRoot)) {}

HttpResponse ApiHandler::handle(const HttpRequest& request) const {
    HttpResponse response;
    try {
        response = route(request);
    } catch (const std::invalid_argument& error) {
        response = errorResponse(400, error.what());
    } catch (const std::exception&) {
        response = errorResponse(500, "the backend failed while handling the request");
    }

    // Read access for a page opened from a file or served from this machine, and nobody else.
    const std::string origin = request.header("origin");
    if (!origin.empty() && allowedOrigin(origin)) {
        response.headers.emplace_back("Access-Control-Allow-Origin", origin);
        response.headers.emplace_back("Access-Control-Expose-Headers", "X-Compute-Ms");
        response.headers.emplace_back("Vary", "Origin");
    }
    return response;
}

namespace {

/// Sends the HTTP head just before the first line, so nothing is committed to a 200 until the
/// race has really started.
class HeadedSink : public LineSink {
public:
    HeadedSink(LineSink& inner, std::string head) : inner_(inner), head_(std::move(head)) {}
    bool write(const std::string& line) override {
        if (!sent_) {
            sent_ = true;
            if (!inner_.write(head_)) { return false; }
        }
        return inner_.write(line);
    }
    bool started() const { return sent_; }

private:
    LineSink& inner_;
    std::string head_;
    bool sent_ = false;
};

}  // namespace

ApiHandler::StreamOutcome ApiHandler::handleStream(const HttpRequest& request, LineSink& sink, const Sleeper& sleep,
                                                   HttpResponse& early, std::string& note) const {
    if (request.method != "GET" || request.path != "/api/stream") {
        return StreamOutcome::NotStream;
    }

    std::string head = "HTTP/1.1 200 OK\r\n"
                       "Content-Type: application/x-ndjson; charset=utf-8\r\n"
                       "Connection: close\r\n"
                       "Cache-Control: no-store\r\n"
                       "X-Content-Type-Options: nosniff\r\n";
    const std::string origin = request.header("origin");
    if (!origin.empty() && allowedOrigin(origin)) {
        head += "Access-Control-Allow-Origin: " + origin + "\r\nVary: Origin\r\n";
    }
    head += "\r\n";

    HeadedSink headed(sink, head);
    try {
        const RaceConfig config = parseRaceQuery(request.query);
        const PitStrategy strategy = makeStrategy(config);
        const ExportSettings settings = makeExportSettings(config);

        std::string failure;
        const bool completed = streamBundle(strategy, settings, config.paceMs, headed, sleep, failure);
        note = completed ? "complete" : failure;
        return StreamOutcome::Streamed;
    } catch (const std::exception& error) {
        if (headed.started()) {  // too late for an HTTP error: the 200 and some lines are already out
            note = error.what();
            return StreamOutcome::Streamed;
        }
        const bool badRequest = dynamic_cast<const std::invalid_argument*>(&error) != nullptr;
        early = badRequest ? errorResponse(400, error.what())
                           : errorResponse(500, "the backend failed while handling the request");
    }
    if (!origin.empty() && allowedOrigin(origin)) {
        early.headers.emplace_back("Access-Control-Allow-Origin", origin);
        early.headers.emplace_back("Vary", "Origin");
    }
    return StreamOutcome::Rejected;
}

HttpResponse ApiHandler::route(const HttpRequest& request) const {
    if (request.method == "OPTIONS") {
        HttpResponse response;
        response.status = 204;
        response.headers.emplace_back("Allow", "GET, OPTIONS");
        response.headers.emplace_back("Access-Control-Allow-Methods", "GET, OPTIONS");
        response.headers.emplace_back("Access-Control-Max-Age", "600");
        return response;
    }
    if (request.method != "GET") {
        HttpResponse response = errorResponse(405, "only GET and OPTIONS are supported");
        response.headers.emplace_back("Allow", "GET, OPTIONS");
        return response;
    }

    if (request.path == "/api/health") {
        HttpResponse response;
        std::ostringstream body;
        JsonWriter json(body);
        json.beginObject().key("ok").boolean(true).key("engine").string("boxbox")
            .key("bundleVersion").integer(kBundleVersionServed).endObject();
        response.body = body.str();
        return response;
    }
    if (request.path == "/api/defaults") {
        HttpResponse response;
        std::ostringstream body;
        writeRaceConfigJson(body, defaultRaceConfig());
        response.body = body.str();
        return response;
    }
    if (request.path == "/api/race") {
        return serveRace(request.query);
    }
    if (request.path.compare(0, 5, "/api/") == 0) {
        return errorResponse(404, "no such endpoint");
    }
    return serveStatic(request.path);
}

HttpResponse ApiHandler::serveRace(const std::string& query) const {
    const auto begin = std::chrono::steady_clock::now();

    const RaceConfig config = parseRaceQuery(query);          // std::invalid_argument -> 400
    const PitStrategy strategy = makeStrategy(config);        // likewise
    const ExportSettings settings = makeExportSettings(config);

    std::ostringstream document;
    std::string failure;
    if (!writeBundleJson(document, strategy, settings, failure)) {
        return errorResponse(422, "the race failed its own self-check: " + failure);
    }

    HttpResponse response;
    response.body = document.str();
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begin);
    response.headers.emplace_back("X-Compute-Ms", std::to_string(elapsed.count()));
    return response;
}

HttpResponse ApiHandler::serveStatic(const std::string& rawPath) const {
    const std::string path = (rawPath == "/") ? "/index.html" : rawPath;

    // Reject anything that could leave the root before touching the file system.
    if (path.empty() || path[0] != '/' || path.find('%') != std::string::npos || path.find('\\') != std::string::npos ||
        path.find(':') != std::string::npos || path.find("//") != std::string::npos) {
        return errorResponse(400, "that path is not allowed");
    }
    std::size_t at = 0;
    while (at <= path.size()) {
        const std::size_t next = path.find('/', at);
        const std::string segment = path.substr(at, next == std::string::npos ? std::string::npos : next - at);
        if (segment == "..") { return errorResponse(400, "that path is not allowed"); }
        if (next == std::string::npos) { break; }
        at = next + 1U;
    }

    const std::string extension = lower(fs::path(path).extension().string());
    const char* type = contentTypeFor(extension);
    if (type == nullptr) { return errorResponse(404, "not found"); }

    std::error_code ec;
    const fs::path root = fs::weakly_canonical(fs::path(staticRoot_), ec);
    if (ec || !fs::is_directory(root, ec)) { return errorResponse(404, "the static root was not found"); }
    const fs::path full = fs::weakly_canonical(root / path.substr(1), ec);
    if (ec) { return errorResponse(404, "not found"); }
    const auto mismatch = std::mismatch(root.begin(), root.end(), full.begin(), full.end());
    if (mismatch.first != root.end()) { return errorResponse(400, "that path is not allowed"); }
    if (!fs::is_regular_file(full, ec) || fs::file_size(full, ec) > kMaxStaticFile) { return errorResponse(404, "not found"); }

    std::ifstream file(full, std::ios::binary);
    if (!file) { return errorResponse(404, "not found"); }
    std::ostringstream content;
    content << file.rdbuf();

    HttpResponse response;
    response.contentType = type;
    response.body = content.str();
    return response;
}

}  // namespace boxbox
