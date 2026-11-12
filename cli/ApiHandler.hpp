#ifndef BOXBOX_CLI_API_HANDLER_HPP
#define BOXBOX_CLI_API_HANDLER_HPP

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "ExportCommand.hpp"

namespace boxbox {

/// The largest request head (request line and headers) the server will read.
inline constexpr std::size_t kMaxRequestHead = 8192;

/// A parsed HTTP request line and headers. The server only ever answers GET and OPTIONS, so
/// no body is read.
struct HttpRequest {
    std::string method;
    std::string target;  ///< as sent: path and query
    std::string path;    ///< target up to '?', not decoded
    std::string query;   ///< target after '?', not decoded
    std::vector<std::pair<std::string, std::string>> headers;  ///< names lower-cased

    /// The first header called `lowerName` (already lower-case), or "".
    std::string header(const std::string& lowerName) const;
};

struct HttpResponse {
    int status = 200;
    std::string contentType = "application/json; charset=utf-8";
    std::string body;
    std::vector<std::pair<std::string, std::string>> headers;  ///< extra headers

    /// Status line, headers and body, ready to send. Always `Connection: close`.
    std::string serialize() const;
};

struct RequestParse {
    bool ok = false;
    HttpRequest request;
    int status = 400;    ///< the status to answer with when !ok
    std::string error;
};

/// Parse the head of a request: everything before the blank line. Strict: CRLF line endings,
/// an upper-case method, a target that starts with '/', HTTP/1.0 or HTTP/1.1, at most
/// kMaxRequestHead bytes, 2048 bytes of target and 64 headers.
RequestParse parseRequestHead(const std::string& head);

/// Answers requests. Holds no sockets, so everything it does can be tested in-process:
///   GET /api/health     {ok, engine, bundleVersion}
///   GET /api/defaults   the default race and the limits a request must stay inside
///   GET /api/race?...   runs the whole backend for that race and returns the bundle JSON
///                       (the same bytes `boxbox export` writes); X-Compute-Ms is a header only
///   GET /api/stream?... the same race, generated lap by lap and sent as it goes (handleStream)
///   GET /...            a file from the static root (the frontend), whitelisted types only
/// Errors are JSON `{"error": "..."}`: 400 for a bad request, 404, 405, 422 when the race's own
/// self-checks fail, 500 for anything unexpected.
class ApiHandler {
public:
    explicit ApiHandler(std::string staticRoot);

    HttpResponse handle(const HttpRequest& request) const;

    /// What handleStream did with a request.
    enum class StreamOutcome {
        NotStream,  ///< not a GET /api/stream request: answer it with handle()
        Rejected,   ///< bad request or failed before any byte of the stream: send `early`
        Streamed    ///< the response (head and lines) went through the sink; send nothing more
    };

    /// GET /api/stream?...  the same race query as /api/race (plus pace=MS between laps), answered
    /// as newline-delimited JSON, one line per lap as it is simulated (see streamBundle). The HTTP
    /// head goes out just before the first line, so a request that fails first gets an ordinary
    /// JSON error in `early` instead. `note` says how a streamed response ended. Holds no sockets:
    /// the sink and the sleeper are the caller's.
    StreamOutcome handleStream(const HttpRequest& request, LineSink& sink, const Sleeper& sleep,
                               HttpResponse& early, std::string& note) const;

private:
    HttpResponse route(const HttpRequest& request) const;
    HttpResponse serveRace(const std::string& query) const;
    HttpResponse serveStatic(const std::string& path) const;

    std::string staticRoot_;
};

}  // namespace boxbox

#endif  // BOXBOX_CLI_API_HANDLER_HPP
