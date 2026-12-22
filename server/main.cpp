#include "net/online_server.hpp"
#include "net/udp_socket.hpp"

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

namespace {

std::atomic<bool> g_running{true};

void handle_signal(int /*sig*/) {
    g_running.store(false, std::memory_order_relaxed);
}

void print_usage(const char* prog) {
    std::printf(
        "Usage: %s [--port <1-65535>] [--bind <host|ip>] [--motd <text>] [--max-rooms <1-128>] [--data-dir <path>]\n"
        "  --port       UDP listen port (default: %u)\n"
        "  --bind       Bind address or hostname (default: 0.0.0.0; use 127.0.0.1 for local,\n"
        "               or fly-global-services on Fly.io)\n"
        "  --motd       Welcome message shown in server browser\n"
        "  --max-rooms  Maximum simultaneous lobbies (default: 32)\n"
        "  --data-dir   Persistent directory for accounts.tsv and matches.tsv (default: server_data;\n"
        "               pass empty string \"\" for ephemeral in-memory mode)\n",
        prog,
        static_cast<unsigned>(edgecase::net::kDefaultServerPort));
}

}  // namespace

int main(int argc, char** argv) {
    edgecase::net::OnlineServerConfig cfg{};
    cfg.data_dir = "server_data";
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        }
        if (std::strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            const int p = std::atoi(argv[++i]);
            if (p < 1 || p > 65535) {
                std::fprintf(stderr, "[edgecase_server] Invalid port: %d\n", p);
                return 1;
            }
            cfg.port = static_cast<uint16_t>(p);
        } else if (std::strcmp(argv[i], "--bind") == 0 && i + 1 < argc) {
            cfg.bind_host = argv[++i];
        } else if (std::strcmp(argv[i], "--motd") == 0 && i + 1 < argc) {
            cfg.motd = argv[++i];
        } else if (std::strcmp(argv[i], "--max-rooms") == 0 && i + 1 < argc) {
            const int mr = std::atoi(argv[++i]);
            if (mr < 1 || mr > 128) {
                std::fprintf(stderr, "[edgecase_server] Invalid max-rooms: %d\n", mr);
                return 1;
            }
            cfg.max_rooms = static_cast<uint32_t>(mr);
        } else if (std::strcmp(argv[i], "--data-dir") == 0 && i + 1 < argc) {
            cfg.data_dir = argv[++i];
        } else {
            std::fprintf(stderr, "[edgecase_server] Unknown argument: %s\n", argv[i]);
            print_usage(argv[0]);
            return 1;
        }
    }

    std::signal(SIGINT, handle_signal);
    std::signal(SIGTERM, handle_signal);

    edgecase::net::OnlineServer server{};
    if (!server.start(cfg)) {
        std::fprintf(
            stderr,
            "[edgecase_server] Failed to start server (port=%u, bind='%s', data_dir='%s')\n",
            static_cast<unsigned>(cfg.port),
            cfg.bind_host.empty() ? "0.0.0.0" : cfg.bind_host.c_str(),
            cfg.data_dir.empty() ? "<in-memory>" : cfg.data_dir.c_str());
        return 1;
    }

    std::printf(
        "[edgecase_server] Listening on %s:%u (max_rooms=%u, data_dir='%s') — Ctrl+C to stop\n",
        cfg.bind_host.empty() ? "0.0.0.0" : cfg.bind_host.c_str(),
        static_cast<unsigned>(server.bound_port()),
        static_cast<unsigned>(cfg.max_rooms),
        cfg.data_dir.empty() ? "<in-memory>" : cfg.data_dir.c_str());
    std::fflush(stdout);

    while (g_running.load(std::memory_order_relaxed)) {
        server.poll_once(edgecase::net::steady_now_ms());
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    std::printf("[edgecase_server] Shutting down cleanly.\n");
    server.stop();
    return 0;
}
