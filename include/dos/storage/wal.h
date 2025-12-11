#pragma once

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>

#include "dos/common/status.h"

namespace dos {

// Append-only write-ahead log. Each entry is framed as
//   [payload length: u32][crc32c of payload: u32][payload]
// Concurrent appends are group committed: one caller writes and syncs everything
// queued so far while the others wait for it, so they share a single fsync.
class WriteAheadLog {
public:
    static Result<std::unique_ptr<WriteAheadLog>> Open(const std::string& path, bool sync);
    ~WriteAheadLog();

    WriteAheadLog(const WriteAheadLog&) = delete;
    WriteAheadLog& operator=(const WriteAheadLog&) = delete;

    // Returns once the entry is durable (or written, when sync is off).
    Status Append(std::string_view payload);

    // Calls `apply` for every intact entry in order. A torn or corrupt tail is
    // cut off. Must be called before the first Append.
    Status Replay(const std::function<Status(std::string_view)>& apply);

    // Discards the log. The caller must ensure no Append is running and that the
    // logged changes are already persisted elsewhere.
    Status Reset();

    size_t SizeBytes() const;

private:
    WriteAheadLog(int fd, bool sync) : fd_(fd), sync_(sync) {}
    Status WriteAndSync(const std::string& buffer);

    const int fd_;
    const bool sync_;

    mutable std::mutex mutex_;
    std::condition_variable committed_;
    std::string pending_;
    uint64_t next_sequence_ = 0;
    uint64_t durable_sequence_ = 0;
    bool flushing_ = false;
    size_t size_ = 0;
    Status failure_;  // sticky: after a failed write the log accepts nothing more
};

}  // namespace dos
