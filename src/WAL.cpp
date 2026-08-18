#include "WAL.h"
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <stdexcept>
#include <iostream>
#include <string>

#ifdef _WIN32
#include <io.h>
#define fsync _commit
#else
#include <unistd.h>
#endif

WAL::WAL(const std::string& path) : path_(path), fd_(-1) {
    // Open for append, create if not exists
    // Fixed permissions 0600 on POSIX
#ifdef _WIN32
    fd_ = _open(path.c_str(), _O_WRONLY | _O_CREAT | _O_APPEND | _O_BINARY, _S_IREAD | _S_IWRITE);
#else
    fd_ = open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND, S_IRUSR | S_IWUSR);
#endif
    if (fd_ < 0) {
        throw std::runtime_error("Failed to open WAL file: " + path);
    }
}

WAL::~WAL() {
    if (fd_ >= 0) {
        fsync(fd_);
#ifdef _WIN32
        _close(fd_);
#else
        close(fd_);
#endif
    }
}

bool WAL::append_raw(const std::string& data) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (fd_ < 0) return false;

    const char* buf = data.data();
    size_t remaining = data.size();
    while (remaining > 0) {
#ifdef _WIN32
        int written = _write(fd_, buf, static_cast<unsigned int>(remaining));
#else
        ssize_t written = write(fd_, buf, remaining);
#endif
        if (written < 0) {
            return false;
        }
        buf += written;
        remaining -= written;
    }
    
    return fsync(fd_) == 0;
}

bool WAL::append_set(const std::string& key, const std::string& value) {
    // Safe Framing: SET <keylen>\r\n<key>\r\n<vallen>\r\n<value>\r\n
    std::string record = "SET " + std::to_string(key.size()) + "\r\n" + key + "\r\n" + 
                         std::to_string(value.size()) + "\r\n" + value + "\r\n";
    return append_raw(record);
}

bool WAL::append_del(const std::string& key) {
    // Safe Framing: DEL <keylen>\r\n<key>\r\n
    std::string record = "DEL " + std::to_string(key.size()) + "\r\n" + key + "\r\n";
    return append_raw(record);
}

std::vector<WALRecord> WAL::recover() {
    std::vector<WALRecord> records;
    
#ifdef _WIN32
    int rfd = _open(path_.c_str(), _O_RDONLY | _O_BINARY);
#else
    int rfd = open(path_.c_str(), O_RDONLY);
#endif
    
    if (rfd < 0) {
        return records; // Might not exist yet, this is fine
    }

    std::string buffer;
    char chunk[4096];
    while (true) {
#ifdef _WIN32
        int bytes = _read(rfd, chunk, sizeof(chunk));
#else
        ssize_t bytes = read(rfd, chunk, sizeof(chunk));
#endif
        if (bytes <= 0) break;
        buffer.append(chunk, bytes);
    }
#ifdef _WIN32
    _close(rfd);
#else
    close(rfd);
#endif

    // Parse the framed data
    size_t pos = 0;
    while (pos < buffer.size()) {
        size_t next_space = buffer.find(' ', pos);
        if (next_space == std::string::npos) break; // Incomplete
        
        std::string cmd = buffer.substr(pos, next_space - pos);
        pos = next_space + 1;

        if (cmd == "SET") {
            size_t crlf = buffer.find("\r\n", pos);
            if (crlf == std::string::npos) break;
            
            size_t key_len = 0;
            try { key_len = std::stoull(buffer.substr(pos, crlf - pos)); }
            catch (...) { break; }
            pos = crlf + 2;

            if (pos + key_len > buffer.size()) break;
            std::string key = buffer.substr(pos, key_len);
            pos += key_len;
            
            if (pos + 2 > buffer.size() || buffer.substr(pos, 2) != "\r\n") break;
            pos += 2;

            crlf = buffer.find("\r\n", pos);
            if (crlf == std::string::npos) break;

            size_t val_len = 0;
            try { val_len = std::stoull(buffer.substr(pos, crlf - pos)); }
            catch (...) { break; }
            pos = crlf + 2;

            if (pos + val_len > buffer.size()) break;
            std::string val = buffer.substr(pos, val_len);
            pos += val_len;

            if (pos + 2 > buffer.size() || buffer.substr(pos, 2) != "\r\n") break;
            pos += 2;
            
            records.push_back({OpType::SET, key, val});
        } else if (cmd == "DEL") {
            size_t crlf = buffer.find("\r\n", pos);
            if (crlf == std::string::npos) break;
            
            size_t key_len = 0;
            try { key_len = std::stoull(buffer.substr(pos, crlf - pos)); }
            catch (...) { break; }
            pos = crlf + 2;

            if (pos + key_len > buffer.size()) break;
            std::string key = buffer.substr(pos, key_len);
            pos += key_len;

            if (pos + 2 > buffer.size() || buffer.substr(pos, 2) != "\r\n") break;
            pos += 2;

            records.push_back({OpType::DEL, key, ""});
        } else {
            std::cerr << "WAL corruption detected: unrecognized command, stopping recovery.\n";
            break;
        }
    }
    
    return records;
}
