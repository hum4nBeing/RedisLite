#pragma once

#include <vector>
#include <thread>
#include <queue>
#include <mutex>
#include <condition_variable>
#include <functional>
#include <atomic>
#include <iostream>

class ThreadPool {
public:
    explicit ThreadPool(size_t num_threads = std::thread::hardware_concurrency()) 
        : shutdown_(false) {
        if (num_threads == 0) {
            num_threads = 4; // Fallback for environments where hardware_concurrency returns 0
        }
        for (size_t i = 0; i < num_threads; ++i) {
            workers_.emplace_back([this] { worker_loop(); });
        }
    }

    ~ThreadPool() {
        shutdown();
    }

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    void enqueue(std::function<void()> task) {
        {
            std::unique_lock<std::mutex> lock(queue_mutex_);
            if (shutdown_.load()) {
                return; // Do not accept new tasks if shutting down
            }
            tasks_.push(std::move(task));
        }
        condition_.notify_one();
    }

    void shutdown() {
        bool expected = false;
        if (!shutdown_.compare_exchange_strong(expected, true)) {
            return; // Already shut down
        }
        
        condition_.notify_all(); // Wake up all threads
        
        for (std::thread& worker : workers_) {
            if (worker.joinable()) {
                worker.join();
            }
        }
    }

private:
    void worker_loop() {
        while (true) {
            std::function<void()> task;
            {
                std::unique_lock<std::mutex> lock(queue_mutex_);
                condition_.wait(lock, [this] { 
                    return shutdown_.load() || !tasks_.empty(); 
                });

                if (shutdown_.load() && tasks_.empty()) {
                    return; // Exit thread
                }

                if (!tasks_.empty()) {
                    task = std::move(tasks_.front());
                    tasks_.pop();
                }
            }

            if (task) {
                try {
                    task();
                } catch (const std::exception& e) {
                    std::cerr << "Exception in thread pool task: " << e.what() << "\n";
                } catch (...) {
                    std::cerr << "Unknown exception in thread pool task\n";
                }
            }
        }
    }

    std::vector<std::thread> workers_;
    std::queue<std::function<void()>> tasks_;
    
    std::mutex queue_mutex_;
    std::condition_variable condition_;
    std::atomic<bool> shutdown_;
};
