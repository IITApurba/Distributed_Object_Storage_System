#pragma once

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <utility>

namespace dos {

// Background queue of "bring this replica of this key up to date" jobs. It is
// bounded and de-duplicated; anything dropped is caught later by anti-entropy.
class RepairQueue {
public:
    using RepairFn = std::function<void(const std::string& key, const std::string& target)>;

    explicit RepairQueue(RepairFn repair, size_t capacity = 4096);
    ~RepairQueue();

    bool Enqueue(const std::string& key, const std::string& target);
    // Blocks until the queue is empty and no repair is running.
    void WaitIdle();
    void Stop();

private:
    using Job = std::pair<std::string, std::string>;

    void Work();

    const RepairFn repair_;
    const size_t capacity_;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<Job> jobs_;
    std::set<Job> queued_;
    bool busy_ = false;
    bool stopping_ = false;
    std::thread worker_;
};

}  // namespace dos
