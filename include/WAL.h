#pragma once
#include <string>
#include <mutex>
#include <vector>
#include <optional>

enum class OpType {
    SET,
    DEL
};

struct WALRecord {
    OpType type;
    std::string key;
    std::string value; // empty if DEL
};

class WAL {
public:
    explicit WAL(const std::string& path);
    ~WAL();

    // Disable copy/move
    WAL(const WAL&) = delete;
    WAL& operator=(const WAL&) = delete;

    bool append_set(const std::string& key, const std::string& value);
    bool append_del(const std::string& key);

    // Recovers operations from the log
    std::vector<WALRecord> recover();

private:
    bool append_raw(const std::string& data);

    std::string path_;
    std::mutex mutex_;
    int fd_;
};
