#pragma once

#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

namespace dos {

// Runs a function on its own thread at a fixed interval until stopped.
class PeriodicTask {
public:
    PeriodicTask() = default;
    ~PeriodicTask() { Stop(); }

    PeriodicTask(const PeriodicTask&) = delete;
    PeriodicTask& operator=(const PeriodicTask&) = delete;

    void Start(std::chrono::milliseconds interval, std::function<void()> body);
    void Stop();

private:
    std::mutex mutex_;
    std::condition_variable wake_;
    std::thread thread_;
    bool stopping_ = false;
};

}  // namespace dos
