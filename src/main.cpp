#include "Config.h"
#include "WAL.h"
#include "StorageEngine.h"
#include "ThreadPool.h"
#include "TCPServer.h"
#include <iostream>
#include <csignal>
#include <memory>
#include <atomic>

std::unique_ptr<TCPServer> g_server;

void signal_handler(int signum) {
    std::cout << "\nReceived signal " << signum << ", shutting down...\n";
    if (g_server) {
        g_server->stop();
    }
}

int main() {
    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);

    try {
        Config config = Config::load();
        
        auto pool = std::make_shared<ThreadPool>();
        auto wal = std::make_shared<WAL>(config.wal_path);
        auto storage = std::make_shared<StorageEngine>(config, wal);

        std::cout << "Starting WAL recovery...\n";
        storage->recover();

        g_server = std::make_unique<TCPServer>(config, storage, pool);
        g_server->start(); // Blocks until stopped

        std::cout << "Graceful shutdown complete.\n";

    } catch (const std::exception& e) {
        std::cerr << "Fatal error: " << e.what() << "\n";
        return 1;
    }

    return 0;
}
