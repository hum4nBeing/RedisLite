cmake_minimum_required(VERSION 3.15)
project(RedisLite CXX)

# Require C++17
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED True)
set(CMAKE_CXX_EXTENSIONS OFF)

# Treat warnings as errors to catch bugs early
add_compile_options(-Wall -Wextra -Werror)

# Threading support
find_package(Threads REQUIRED)

# Include directories
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include)

file(GLOB SOURCES "src/*.cpp")
add_executable(redislite ${SOURCES})

if(WIN32)
    target_link_libraries(redislite Threads::Threads ws2_32)
else()
    target_link_libraries(redislite Threads::Threads)
endif()
