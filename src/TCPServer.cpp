#include "TCPServer.h"
#include <iostream>
#include <vector>
#include <stdexcept>
#include <sstream>

#ifdef _WIN32
#include <ws2tcpip.h>
#define close_socket closesocket
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <sys/time.h>
#define close_socket close
#endif

TCPServer::TCPServer(const Config& config, std::shared_ptr<StorageEngine> storage, std::shared_ptr<ThreadPool> pool)
    : config_(config), storage_(std::move(storage)), pool_(std::move(pool)), server_fd_(INVALID_SOCKET), running_(false), active_connections_(0) {
#ifdef _WIN32
    WSADATA wsaData;
    WSAStartup(MAKEWORD(2, 2), &wsaData);
#endif
}

TCPServer::~TCPServer() {
    stop();
#ifdef _WIN32
    WSACleanup();
#endif
}

void TCPServer::stop() {
    running_ = false;
    if (server_fd_ != INVALID_SOCKET) {
        close_socket(server_fd_);
        server_fd_ = INVALID_SOCKET;
    }
}

void TCPServer::start() {
    server_fd_ = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd_ == INVALID_SOCKET) {
        throw std::runtime_error("Failed to create socket");
    }

    int opt = 1;
    setsockopt(server_fd_, SOL_SOCKET, SO_REUSEADDR, (const char*)&opt, sizeof(opt));

    sockaddr_in server_addr{};
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(config_.port);
    inet_pton(AF_INET, config_.bind_addr.c_str(), &server_addr.sin_addr);

    if (bind(server_fd_, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
        throw std::runtime_error("Failed to bind to " + config_.bind_addr + ":" + std::to_string(config_.port));
    }

    if (listen(server_fd_, SOMAXCONN) < 0) {
        throw std::runtime_error("Failed to listen");
    }

    running_ = true;
    std::cout << "Server listening on " << config_.bind_addr << ":" << config_.port << "\n";

    while (running_) {
        sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);
        socket_t client_fd = accept(server_fd_, (struct sockaddr*)&client_addr, &client_len);
        
        if (client_fd == INVALID_SOCKET) {
            if (running_) {
                // If not running, accept will fail because we closed the socket, which is expected
                std::cerr << "Accept failed\n";
            }
            continue;
        }

        if (active_connections_ >= config_.max_connections) {
            const char* err = "-ERR Connection limit exceeded\r\n";
            send(client_fd, err, static_cast<int>(strlen(err)), 0);
            close_socket(client_fd);
            continue;
        }

        active_connections_++;
        pool_->enqueue([this, client_fd]() {
            handle_client(client_fd);
            active_connections_--;
        });
    }
}

bool TCPServer::read_until_crlf(socket_t client_fd, std::string& out) {
    out.clear();
    char c;
    while (true) {
        int n = recv(client_fd, &c, 1, 0);
        if (n <= 0) return false; // closed or timed out
        out += c;
        if (out.size() >= 2 && out.substr(out.size() - 2) == "\r\n") {
            out.resize(out.size() - 2); // remove CRLF
            return true;
        }
        if (out.size() > 4096) return false; // Sanity limit for framing commands
    }
}

bool TCPServer::read_exact(socket_t client_fd, char* buf, size_t len) {
    size_t read_so_far = 0;
    while (read_so_far < len) {
        int n = recv(client_fd, buf + read_so_far, static_cast<int>(len - read_so_far), 0);
        if (n <= 0) return false;
        read_so_far += n;
    }
    return true;
}

void TCPServer::handle_client(socket_t client_fd) {
#ifdef _WIN32
    DWORD timeout = config_.connection_timeout_ms;
    setsockopt(client_fd, SOL_SOCKET, SO_RCVTIMEO, (const char*)&timeout, sizeof(timeout));
#else
    struct timeval tv;
    tv.tv_sec = config_.connection_timeout_ms / 1000;
    tv.tv_usec = (config_.connection_timeout_ms % 1000) * 1000;
    setsockopt(client_fd, SOL_SOCKET, SO_RCVTIMEO, (const void*)&tv, sizeof(tv));
#endif

    bool authenticated = config_.password.empty();

    auto send_reply = [&](const std::string& msg) {
        send(client_fd, msg.c_str(), static_cast<int>(msg.size()), 0);
    };

    while (running_) {
        std::string cmd_line;
        if (!read_until_crlf(client_fd, cmd_line)) break; // Disconnected or timeout

        size_t space_idx = cmd_line.find(' ');
        if (space_idx == std::string::npos) {
            send_reply("-ERR Invalid framing\r\n");
            break;
        }
        
        std::string cmd = cmd_line.substr(0, space_idx);
        size_t param_len = 0;
        try {
            param_len = std::stoull(cmd_line.substr(space_idx + 1));
        } catch (...) {
            send_reply("-ERR Invalid length\r\n");
            break;
        }

        // Apply strict sanity caps based on command type *before* allocating memory
        if (cmd == "AUTH") {
            if (param_len > 1024) {
                send_reply("-ERR Password too long\r\n");
                break;
            }
        } else if (cmd == "GET" || cmd == "SET" || cmd == "DEL") {
            if (param_len > config_.max_key_size) {
                send_reply("-ERR Key exceeds maximum allowed size\r\n");
                // Need to drain stream to keep connection alive, or just break to prevent DoS. We break.
                break;
            }
        } else {
            if (param_len > 1024) {
                send_reply("-ERR Unknown command\r\n");
                break;
            }
        }

        std::string param(param_len, '\0');
        if (param_len > 0 && !read_exact(client_fd, &param[0], param_len)) break;

        std::string dummy_crlf;
        if (!read_until_crlf(client_fd, dummy_crlf) || !dummy_crlf.empty()) {
            send_reply("-ERR Framing error missing CRLF\r\n");
            break;
        }

        if (cmd == "AUTH") {
            if (param == config_.password) {
                authenticated = true;
                send_reply("+OK\r\n");
            } else {
                send_reply("-ERR Authentication failed\r\n");
            }
        } else if (cmd == "GET") {
            if (!authenticated) {
                send_reply("-ERR NOAUTH Authentication required.\r\n");
                continue;
            }
            auto val = storage_->get(param);
            if (val) {
                send_reply("+" + std::to_string(val->size()) + "\r\n" + *val + "\r\n");
            } else {
                send_reply("$-1\r\n"); // Not found
            }
        } else if (cmd == "DEL") {
            if (!authenticated) {
                send_reply("-ERR NOAUTH Authentication required.\r\n");
                continue;
            }
            Result r = storage_->remove(param);
            if (r.status == Status::Ok) {
                send_reply("+OK\r\n");
            } else {
                send_reply("-ERR " + r.message + "\r\n");
            }
        } else if (cmd == "SET") {
            std::string vlen_str;
            if (!read_until_crlf(client_fd, vlen_str)) break;

            size_t val_len = 0;
            try {
                val_len = std::stoull(vlen_str);
            } catch (...) {
                send_reply("-ERR Invalid value length\r\n");
                break;
            }

            if (val_len > config_.max_value_size) {
                send_reply("-ERR Value too large\r\n");
                // Need to drain stream to keep connection alive, or just break. We break to be safe against DoS.
                break;
            }

            std::string val(val_len, '\0');
            if (val_len > 0 && !read_exact(client_fd, &val[0], val_len)) break;
            
            if (!read_until_crlf(client_fd, dummy_crlf) || !dummy_crlf.empty()) {
                send_reply("-ERR Framing error missing CRLF\r\n");
                break;
            }

            if (!authenticated) {
                send_reply("-ERR NOAUTH Authentication required.\r\n");
                continue;
            }

            Result r = storage_->set(param, val);
            if (r.status == Status::Ok) {
                send_reply("+OK\r\n");
            } else {
                send_reply("-ERR " + r.message + "\r\n");
            }
        } else {
            send_reply("-ERR Unknown command\r\n");
            break; // Desync
        }
    }

    close_socket(client_fd);
}
