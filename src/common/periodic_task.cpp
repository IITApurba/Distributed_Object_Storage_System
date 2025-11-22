#include "dos/common/periodic_task.h"

#include <utility>

namespace dos {

void PeriodicTask::Start(std::chrono::milliseconds interval, std::function<void()> body) {
    Stop();
    stopping_ = false;
    thread_ = std::thread([this, interval, body = std::move(body)] {
        std::unique_lock<std::mutex> lock(mutex_);
        while (!wake_.wait_for(lock, interval, [this] { return stopping_; })) {
            lock.unlock();
            body();
            lock.lock();
        }
    });
}

void PeriodicTask::Stop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_all();
    if (thread_.joinable()) thread_.join();
}

}  // namespace dos
