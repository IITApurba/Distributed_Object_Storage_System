#include "dos/replication/repair_queue.h"

namespace dos {

RepairQueue::RepairQueue(RepairFn repair, size_t capacity)
    : repair_(std::move(repair)), capacity_(capacity), worker_([this] { Work(); }) {}

RepairQueue::~RepairQueue() { Stop(); }

bool RepairQueue::Enqueue(const std::string& key, const std::string& target) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_ || jobs_.size() >= capacity_) return false;
        const Job job{key, target};
        if (!queued_.insert(job).second) return false;
        jobs_.push_back(job);
    }
    changed_.notify_all();
    return true;
}

void RepairQueue::WaitIdle() {
    std::unique_lock<std::mutex> lock(mutex_);
    changed_.wait(lock, [this] { return stopping_ || (jobs_.empty() && !busy_); });
}

void RepairQueue::Stop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    changed_.notify_all();
    if (worker_.joinable()) worker_.join();
}

void RepairQueue::Work() {
    std::unique_lock<std::mutex> lock(mutex_);
    for (;;) {
        changed_.wait(lock, [this] { return stopping_ || !jobs_.empty(); });
        if (stopping_) return;
        const Job job = jobs_.front();
        jobs_.pop_front();
        queued_.erase(job);
        busy_ = true;
        lock.unlock();
        repair_(job.first, job.second);
        lock.lock();
        busy_ = false;
        changed_.notify_all();
    }
}

}  // namespace dos
