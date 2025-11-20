#pragma once

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace dos {

// Fixed-size pool with a FIFO queue. Used for local disk I/O so that the local
// replica is written in parallel with the remote ones.
class ThreadPool {
public:
    explicit ThreadPool(size_t threads);
    ~ThreadPool();

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    // Returns false if the pool is shutting down and the task was dropped.
    bool Submit(std::function<void()> task);

    // Runs everything already queued, then joins the workers.
    void Shutdown();

private:
    void Work();

    std::mutex mutex_;
    std::condition_variable available_;
    std::deque<std::function<void()>> tasks_;
    std::vector<std::thread> workers_;
    bool stopping_ = false;
};

}  // namespace dos
