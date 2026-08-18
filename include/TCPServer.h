#pragma once
#include "Config.h"
#include "ThreadPool.h"
#include "StorageEngine.h"
#include <memory>
#include <atomic>
#include <string>

#ifdef _WIN32
#include <winsock2.h>
typedef SOCKET socket_t;
#else
typedef int socket_t;
#define INVALID_SOCKET -1
#endif

class TCPServer {
public:
    TCPServer(const Config& config, std::shared_ptr<StorageEngine> storage, std::shared_ptr<ThreadPool> pool);
    ~TCPServer();

    // Disable copy/move
    TCPServer(const TCPServer&) = delete;
    TCPServer& operator=(const TCPServer&) = delete;

    void start();
    void stop();

private:
    void handle_client(socket_t client_fd);
    bool read_until_crlf(socket_t client_fd, std::string& out);
    bool read_exact(socket_t client_fd, char* buf, size_t len);

    Config config_;
    std::shared_ptr<StorageEngine> storage_;
    std::shared_ptr<ThreadPool> pool_;
    
    socket_t server_fd_;
    std::atomic<bool> running_;
    std::atomic<size_t> active_connections_;
};
