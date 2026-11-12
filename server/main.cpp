// Box Box: the backend server for the web frontend (`make serve`).
//
// A thin shell: it parses two options, starts the loopback server and hands every request to the
// ApiHandler. All the work (the optimizer, the race, every analytic) is done by the core through
// the same code `boxbox export` uses.

#include <cstdlib>
#include <exception>
#include <iostream>
#include <string>

#include "Server.hpp"

namespace {

void printUsage(std::ostream& out) {
    out <<
        "Box Box server: runs the race backend for the web frontend.\n"
        "\n"
        "Usage: boxbox_serve [--port N] [--root DIR]\n"
        "\n"
        "  --port N     Port to listen on, on 127.0.0.1 only. Default 8080. 0 picks a free one.\n"
        "  --root DIR   Folder the frontend is served from. Default frontend.\n"
        "  -h, --help   This message.\n"
        "\n"
        "Endpoints:\n"
        "  GET /api/health      is the backend up\n"
        "  GET /api/defaults    the default race and the limits a request must stay inside\n"
        "  GET /api/race?...    run a race and return everything the pages show\n"
        "  GET /api/stream?...  the same race, sent lap by lap as it is simulated (pace=MS between laps)\n"
        "  GET /                the frontend\n"
        "\n"
        "Each connection has its own thread: up to 16 at once and 4 streamed races; more get 503.\n"
        "Exit status: 0 stopped, 1 bad usage or the port is taken.\n";
}

}  // namespace

int main(int argc, char** argv) {
    boxbox::ServerOptions options;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            printUsage(std::cout);
            return 0;
        }
        if ((arg == "--port" || arg == "--root") && i + 1 < argc) {
            const std::string value = argv[++i];
            if (arg == "--root") {
                options.root = value;
            } else {
                std::size_t consumed = 0;
                long port = -1;
                try {
                    port = std::stol(value, &consumed, 10);
                } catch (const std::exception&) {
                    consumed = 0;
                }
                if (consumed != value.size() || port < 0 || port > 65535) {
                    std::cerr << "boxbox_serve: --port: expected a number from 0 to 65535, got \"" << value << "\"\n";
                    return 1;
                }
                options.port = static_cast<int>(port);
            }
        } else {
            std::cerr << "boxbox_serve: unrecognised or incomplete option \"" << arg << "\"; try --help\n";
            return 1;
        }
    }

    boxbox::Server server(options);
    std::string error;
    if (!server.start(error)) {
        std::cerr << "boxbox_serve: " << error << '\n';
        return 1;
    }

    std::cout << "Box Box backend running.\n"
              << "  Open  http://127.0.0.1:" << server.port() << "/\n"
              << "  Serving the frontend from \"" << options.root << "\" (run this from the project folder)\n"
              << "  Press Ctrl+C to stop.\n"
              << std::endl;
    server.serveForever();
    return 0;
}
