#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "dos/storage/engine.h"
#include "test_util.h"

namespace dos {
namespace {

std::unique_ptr<StorageEngine> Open(const std::string& dir) {
    auto engine = StorageEngine::Open({dir});
    EXPECT_TRUE(engine.ok()) << engine.status().ToString();
    return std::move(engine.value());
}

TEST(Engine, StoresAndReopens) {
    testing::TempDir dir;
    {
        auto engine = Open(dir.path());
        ASSERT_TRUE(engine->Put(MakeRecord("k", "value", 1)).ok());
    }
    auto engine = Open(dir.path());
    const auto record = engine->Get("k");
    ASSERT_TRUE(record.ok());
    EXPECT_EQ(record.value().bytes(), "value");
}

TEST(Engine, IgnoresOlderVersions) {
    testing::TempDir dir;
    auto engine = Open(dir.path());
    ASSERT_TRUE(engine->Put(MakeRecord("k", "new", 20)).ok());
    ASSERT_TRUE(engine->Put(MakeRecord("k", "old", 10)).ok());
    EXPECT_EQ(engine->Get("k").value().bytes(), "new");
}

TEST(Engine, RejectsDataThatDoesNotMatchItsChecksum) {
    testing::TempDir dir;
    auto engine = Open(dir.path());
    ObjectRecord record = MakeRecord("k", "value", 1);
    record.meta.crc32c ^= 1;
    EXPECT_EQ(engine->Put(record).code(), Code::kCorruption);
    EXPECT_EQ(engine->Head("k").status().code(), Code::kNotFound);
}

TEST(Engine, ConcurrentWritersConvergeOnTheHighestVersion) {
    testing::TempDir dir;
    auto engine = Open(dir.path());
    std::vector<std::thread> writers;
    for (int t = 0; t < 8; ++t) {
        writers.emplace_back([&, t] {
            for (int i = 0; i < 20; ++i) {
                const uint64_t version = static_cast<uint64_t>(i * 8 + t + 1);
                EXPECT_TRUE(
                    engine->Put(MakeRecord("k", std::to_string(version), version)).ok());
                EXPECT_TRUE(engine->Get("k").ok());
            }
        });
    }
    for (auto& writer : writers) writer.join();
    EXPECT_EQ(engine->Get("k").value().bytes(), "160");
}

TEST(Engine, PurgesOnlyOldTombstones) {
    testing::TempDir dir;
    auto engine = Open(dir.path());
    ASSERT_TRUE(engine->Put(MakeTombstone("old", 1ULL << 16)).ok());
    ASSERT_TRUE(engine->Put(MakeTombstone("recent", 1000ULL << 16)).ok());
    ASSERT_TRUE(engine->Put(MakeRecord("live", "x", 1ULL << 16)).ok());
    EXPECT_EQ(engine->PurgeTombstones(500), 1u);
    EXPECT_EQ(engine->Scan("", 10).size(), 2u);
}

TEST(Engine, KeepsTheNewestHintPerTargetAndKey) {
    testing::TempDir dir;
    auto engine = Open(dir.path());
    ASSERT_TRUE(engine->PutHint("b", MakeRecord("k", "v1", 1)).ok());
    ASSERT_TRUE(engine->PutHint("b", MakeRecord("k", "v2", 2)).ok());
    auto hints = engine->HintsFor("b", 10);
    ASSERT_EQ(hints.size(), 1u);
    EXPECT_EQ(hints[0].record.bytes(), "v2");

    ASSERT_TRUE(engine->RemoveHint("b", "k", 1).ok());  // stale delivery
    EXPECT_EQ(engine->HintCount(), 1u);
    ASSERT_TRUE(engine->RemoveHint("b", "k", 2).ok());
    EXPECT_EQ(engine->HintCount(), 0u);
}

}  // namespace
}  // namespace dos
