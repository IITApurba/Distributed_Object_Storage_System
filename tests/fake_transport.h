#pragma once

#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>

#include "dos/replication/transport.h"
#include "dos/storage/engine.h"
#include "test_util.h"

namespace dos::testing {

// In-process replicas backed by real engines, with switches to fail or corrupt
// them. Calls complete synchronously.
class FakeTransport : public ReplicaTransport {
public:
    explicit FakeTransport(std::initializer_list<const char*> nodes) {
        for (const char* node : nodes) {
            auto replica = std::make_unique<Replica>();
            replica->engine = std::move(StorageEngine::Open({replica->dir.path()}).value());
            replicas_[node] = std::move(replica);
        }
    }

    StorageEngine& engine(const std::string& node) { return *replicas_.at(node)->engine; }
    void SetDown(const std::string& node, bool down) {
        std::lock_guard<std::mutex> lock(mutex_);
        down ? (void)down_.insert(node) : (void)down_.erase(node);
    }
    void Corrupt(const std::string& node) {
        std::lock_guard<std::mutex> lock(mutex_);
        corrupt_.insert(node);
    }

    void StoreAsync(const std::string& target, ObjectRecord record, StoreCallback done) override {
        if (IsDown(target)) return done(Status::Unavailable("down"));
        {
            std::lock_guard<std::mutex> lock(mutex_);
            corrupt_.erase(target);  // a fresh write replaces the damaged copy
        }
        done(engine(target).Put(record));
    }
    void HeadAsync(const std::string& target, const std::string& key, HeadCallback done) override {
        if (IsDown(target)) return done(Status::Unavailable("down"));
        done(engine(target).Head(key));
    }
    Result<ObjectRecord> Fetch(const std::string& target, const std::string& key) override {
        if (IsDown(target)) return Status::Unavailable("down");
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (corrupt_.count(target)) return Status::Corruption("damaged");
        }
        return engine(target).Get(key);
    }
    Result<std::vector<uint64_t>> Digest(const std::string&, uint32_t) override {
        return Status::Unavailable("not faked");
    }
    Result<KeyVersions> ListBucket(const std::string&, uint32_t, uint32_t) override {
        return Status::Unavailable("not faked");
    }
    Status Ping(const std::string& target) override {
        return IsDown(target) ? Status::Unavailable("down") : Status::Ok();
    }

private:
    struct Replica {
        TempDir dir;
        std::unique_ptr<StorageEngine> engine;
    };

    bool IsDown(const std::string& node) {
        std::lock_guard<std::mutex> lock(mutex_);
        return down_.count(node) > 0;
    }

    std::map<std::string, std::unique_ptr<Replica>> replicas_;
    std::mutex mutex_;
    std::set<std::string> down_;
    std::set<std::string> corrupt_;
};

}  // namespace dos::testing
