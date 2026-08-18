#include "Config.h"
#include <cstdlib>
#include <iostream>

namespace {
    std::string get_env_or(const char* key, const std::string& default_val) {
        if (const char* val = std::getenv(key)) {
            return std::string(val);
        }
        return default_val;
    }

    size_t get_env_size_or(const char* key, size_t default_val) {
        if (const char* val = std::getenv(key)) {
            try {
                return std::stoull(val);
            } catch (...) {
                std::cerr << "Warning: Invalid numeric value for env var " << key << ", using default.\n";
            }
        }
        return default_val;
    }
}

Config Config::load() {
    Config cfg;
    cfg.bind_addr = get_env_or("BIND_ADDR", "127.0.0.1");
    cfg.port = static_cast<uint16_t>(get_env_size_or("PORT", 6379));
    cfg.password = get_env_or("REDISLITE_PASSWORD", "");
    cfg.max_key_size = get_env_size_or("MAX_KEY_SIZE", 512); // Default 512 B
    cfg.max_value_size = get_env_size_or("MAX_VALUE_SIZE", 1024 * 1024); // Default 1 MB
    cfg.max_dataset_size = get_env_size_or("MAX_DATASET_SIZE", 256 * 1024 * 1024); // Default 256 MB
    cfg.max_connections = get_env_size_or("MAX_CONNECTIONS", 100);
    cfg.connection_timeout_ms = static_cast<uint32_t>(get_env_size_or("CONNECTION_TIMEOUT_MS", 5000));
    cfg.wal_path = get_env_or("WAL_PATH", "wal.log");
    
    if (cfg.password.empty()) {
        std::cerr << "Warning: REDISLITE_PASSWORD is not set or empty. An empty password will be required for AUTH.\n";
    }
    
    std::cout << "DEBUG: MAX_DATASET_SIZE loaded as " << cfg.max_dataset_size << " bytes.\n";

    return cfg;
}
