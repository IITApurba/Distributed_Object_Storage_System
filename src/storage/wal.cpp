#include "dos/storage/wal.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>

#include "dos/common/codec.h"
#include "dos/common/crc32c.h"
#include "dos/common/logging.h"

namespace dos {
namespace {

constexpr size_t kHeaderBytes = 8;

Status Errno(const std::string& what) {
    return Status::IOError(what + ": " + std::strerror(errno));
}

int SyncData(int fd) {
#if defined(__linux__)
    return fdatasync(fd);
#else
    return fsync(fd);
#endif
}

}  // namespace

Result<std::unique_ptr<WriteAheadLog>> WriteAheadLog::Open(const std::string& path, bool sync) {
    const int fd = ::open(path.c_str(), O_CREAT | O_RDWR | O_APPEND | O_CLOEXEC, 0644);
    if (fd < 0) return Errno("open " + path);
    std::unique_ptr<WriteAheadLog> log(new WriteAheadLog(fd, sync));
    struct stat info {};
    if (fstat(fd, &info) != 0) return Errno("stat " + path);
    log->size_ = static_cast<size_t>(info.st_size);
    return log;
}

WriteAheadLog::~WriteAheadLog() { ::close(fd_); }

Status WriteAheadLog::Append(std::string_view payload) {
    std::unique_lock<std::mutex> lock(mutex_);
    if (!failure_.ok()) return failure_;

    PutU32(&pending_, static_cast<uint32_t>(payload.size()));
    PutU32(&pending_, Crc32c(payload));
    pending_.append(payload);
    const uint64_t mine = ++next_sequence_;

    while (durable_sequence_ < mine && failure_.ok()) {
        if (flushing_) {
            committed_.wait(lock);
            continue;
        }
        // Become the leader for everything queued so far.
        flushing_ = true;
        std::string batch;
        batch.swap(pending_);
        const uint64_t batch_end = next_sequence_;
        lock.unlock();
        Status status = WriteAndSync(batch);
        lock.lock();
        flushing_ = false;
        if (status.ok()) {
            durable_sequence_ = batch_end;
            size_ += batch.size();
        } else {
            failure_ = status;
        }
        committed_.notify_all();
    }
    return durable_sequence_ >= mine ? Status::Ok() : failure_;
}

Status WriteAheadLog::WriteAndSync(const std::string& buffer) {
    size_t written = 0;
    while (written < buffer.size()) {
        const ssize_t n = ::write(fd_, buffer.data() + written, buffer.size() - written);
        if (n < 0) {
            if (errno == EINTR) continue;
            return Errno("write wal");
        }
        written += static_cast<size_t>(n);
    }
    if (sync_ && SyncData(fd_) != 0) return Errno("sync wal");
    return Status::Ok();
}

Status WriteAheadLog::Replay(const std::function<Status(std::string_view)>& apply) {
    std::lock_guard<std::mutex> lock(mutex_);
    size_t offset = 0;
    std::string header(kHeaderBytes, '\0');
    std::string payload;

    auto read_exact = [this](char* out, size_t n, size_t at) {
        size_t done = 0;
        while (done < n) {
            const ssize_t got = ::pread(fd_, out + done, n - done, static_cast<off_t>(at + done));
            if (got < 0 && errno == EINTR) continue;
            if (got <= 0) return false;
            done += static_cast<size_t>(got);
        }
        return true;
    };

    while (offset + kHeaderBytes <= size_) {
        if (!read_exact(header.data(), kHeaderBytes, offset)) return Errno("read wal");
        Decoder decoder(header);
        uint32_t length = 0;
        uint32_t checksum = 0;
        decoder.GetU32(&length);
        decoder.GetU32(&checksum);
        if (length > size_ - offset - kHeaderBytes) break;  // torn write
        payload.resize(length);
        if (!read_exact(payload.data(), length, offset + kHeaderBytes)) return Errno("read wal");
        if (Crc32c(payload) != checksum) break;
        if (Status status = apply(payload); !status.ok()) return status;
        offset += kHeaderBytes + length;
    }

    if (offset < size_) {
        DOS_LOG(kWarn) << "discarding " << (size_ - offset) << " bytes of damaged wal tail";
        if (ftruncate(fd_, static_cast<off_t>(offset)) != 0) return Errno("truncate wal");
        size_ = offset;
    }
    return Status::Ok();
}

Status WriteAheadLog::Reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (ftruncate(fd_, 0) != 0) return Errno("truncate wal");
    if (sync_ && SyncData(fd_) != 0) return Errno("sync wal");
    size_ = 0;
    return Status::Ok();
}

size_t WriteAheadLog::SizeBytes() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return size_;
}

}  // namespace dos
