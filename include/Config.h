#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

struct Config {
  std::string bind_addr;
  uint16_t port;
  std::string password;
  size_t max_key_size;
  size_t max_value_size;
  size_t max_dataset_size;
  size_t max_connections;
  uint32_t connection_timeout_ms;
  std::string wal_path;

  static Config load();
};
