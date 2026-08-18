#include "StorageEngine.h"
#include <iostream>

StorageEngine::StorageEngine(const Config& config, std::shared_ptr<WAL> wal) 
    : config_(config), wal_(std::move(wal)), current_memory_usage_(0) {
}

void StorageEngine::recover() {
    if (!wal_) return;
    
    auto records = wal_->recover();
    for (const auto& rec : records) {
        if (rec.type == OpType::SET) {
            applySet(rec.key, rec.value);
        } else if (rec.type == OpType::DEL) {
            applyRemove(rec.key);
        }
    }
    std::cout << "Recovered " << records.size() << " records from WAL. Memory usage: " << current_memory_usage_ << " bytes.\n";
}

std::optional<std::string> StorageEngine::get(const std::string& key) {
    std::shared_lock<std::shared_mutex> lock(store_mutex_);
    auto it = store_.find(key);
    if (it != store_.end()) {
        {
            std::lock_guard<std::mutex> lru_lock(lru_mutex_);
            lru_list_.splice(lru_list_.begin(), lru_list_, it->second.lru_it);
        }
        return it->second.value;
    }
    return std::nullopt;
}

Result StorageEngine::set(const std::string& key, const std::string& value) {
    std::unique_lock<std::shared_mutex> lock(store_mutex_);
    
    Result res = applySet(key, value);
    if (res.status != Status::Ok) {
        return res;
    }

    if (wal_) {
        if (!wal_->append_set(key, value)) {
            return {Status::WALError, "Failed to flush operation to WAL"};
        }
    }

    return {Status::Ok, "OK"};
}

Result StorageEngine::applySet(const std::string& key, const std::string& value) {
    if (key.size() > config_.max_key_size) {
        return {Status::KeyTooLarge, "Key exceeds maximum allowed size"};
    }
    if (value.size() > config_.max_value_size) {
        return {Status::ValueTooLarge, "Value exceeds maximum allowed size"};
    }

    auto it = store_.find(key);
    if (it != store_.end()) {
        size_t old_size = it->second.value.size();
        size_t new_size = value.size();
        
        if (key.size() + value.size() > config_.max_dataset_size) {
            return {Status::ValueTooLarge, "Value exceeds entire dataset limit"};
        }

        it->second.value = value;
        
        if (new_size > old_size) {
            current_memory_usage_ += (new_size - old_size);
        } else {
            current_memory_usage_ -= (old_size - new_size);
        }

        {
            std::lock_guard<std::mutex> lru_lock(lru_mutex_);
            lru_list_.splice(lru_list_.begin(), lru_list_, it->second.lru_it);
        }
    } else {
        size_t item_size = key.size() + value.size();
        if (item_size > config_.max_dataset_size) {
            return {Status::ValueTooLarge, "Value exceeds entire dataset limit"};
        }

        while (current_memory_usage_ + item_size > config_.max_dataset_size) {
            std::string oldest_key;
            {
                std::lock_guard<std::mutex> lru_lock(lru_mutex_);
                if (lru_list_.empty()) {
                    return {Status::OutOfSpace, "Cannot free enough space for this value"};
                }
                oldest_key = lru_list_.back();
                lru_list_.pop_back();
            }

            auto evict_it = store_.find(oldest_key);
            if (evict_it != store_.end()) {
                size_t freed = evict_it->first.size() + evict_it->second.value.size();
                current_memory_usage_ -= freed;
                store_.erase(evict_it);
            }
        }

        {
            std::lock_guard<std::mutex> lru_lock(lru_mutex_);
            lru_list_.push_front(key);
            store_[key] = {value, lru_list_.begin()};
        }
        current_memory_usage_ += item_size;
    }

    return {Status::Ok, "OK"};
}

Result StorageEngine::remove(const std::string& key) {
    std::unique_lock<std::shared_mutex> lock(store_mutex_);
    
    if (wal_) {
        if (!wal_->append_del(key)) {
            return {Status::WALError, "Failed to flush operation to WAL"};
        }
    }

    return applyRemove(key);
}

Result StorageEngine::applyRemove(const std::string& key) {
    auto it = store_.find(key);
    if (it == store_.end()) {
        return {Status::NotFound, "Key not found"};
    }

    current_memory_usage_ -= (it->first.size() + it->second.value.size());
    
    {
        std::lock_guard<std::mutex> lru_lock(lru_mutex_);
        lru_list_.erase(it->second.lru_it);
    }
    
    store_.erase(it);

    return {Status::Ok, "OK"};
}
