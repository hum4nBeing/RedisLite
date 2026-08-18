#pragma once
#include "Config.h"
#include "WAL.h"
#include <unordered_map>
#include <shared_mutex>
#include <mutex>
#include <string>
#include <optional>
#include <memory>
#include <list>

enum class Status {
    Ok,
    NotFound,
    ValueTooLarge,
    KeyTooLarge,
    OutOfSpace,
    WALError
};

struct Result {
    Status status;
    std::string message;
};

// Represents a cached item with its value and position in the LRU list.
struct CacheItem {
    std::string value;
    std::list<std::string>::iterator lru_it;
};

class StorageEngine {
public:
    explicit StorageEngine(const Config& config, std::shared_ptr<WAL> wal);
    ~StorageEngine() = default;

    // Disallow copy/move
    StorageEngine(const StorageEngine&) = delete;
    StorageEngine& operator=(const StorageEngine&) = delete;

    std::optional<std::string> get(const std::string& key);
    Result set(const std::string& key, const std::string& value);
    Result remove(const std::string& key);

    void recover();

private:
    Result applySet(const std::string& key, const std::string& value);
    Result applyRemove(const std::string& key);

    Config config_;
    std::shared_ptr<WAL> wal_;

    // Lock Hierarchy Rule (mandatory):
    // store_mutex_  ->  lru_mutex_
    // store_mutex_ is always acquired before lru_mutex_. 
    // Never acquire store_mutex_ while holding lru_mutex_.

    std::shared_mutex store_mutex_;
    std::unordered_map<std::string, CacheItem> store_;
    size_t current_memory_usage_;

    std::mutex lru_mutex_;
    std::list<std::string> lru_list_; // front = MRU, back = LRU
};
