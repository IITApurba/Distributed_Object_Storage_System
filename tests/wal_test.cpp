#include <gtest/gtest.h>

#include <fstream>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "dos/storage/wal.h"
#include "test_util.h"

namespace dos {
namespace {

std::vector<std::string> ReplayAll(const std::string& path) {
    auto wal = WriteAheadLog::Open(path, true);
    std::vector<std::string> entries;
    EXPECT_TRUE(wal.value()
                    ->Replay([&](std::string_view entry) {
                        entries.emplace_back(entry);
                        return Status::Ok();
                    })
                    .ok());
    return entries;
}

TEST(Wal, ReplaysEntriesInOrder) {
    testing::TempDir dir;
    const std::string path = dir.path() + "/wal";
    {
        auto wal = WriteAheadLog::Open(path, true);
        ASSERT_TRUE(wal.ok());
        ASSERT_TRUE(wal.value()->Append("one").ok());
        ASSERT_TRUE(wal.value()->Append("two").ok());
    }
    EXPECT_EQ(ReplayAll(path), (std::vector<std::string>{"one", "two"}));
}

TEST(Wal, DropsTornTailAndKeepsAppending) {
    testing::TempDir dir;
    const std::string path = dir.path() + "/wal";
    {
        auto wal = WriteAheadLog::Open(path, true);
        ASSERT_TRUE(wal.value()->Append("whole").ok());
    }
    std::ofstream(path, std::ios::app | std::ios::binary) << "\x40\x00\x00\x00partial";
    EXPECT_EQ(ReplayAll(path), std::vector<std::string>{"whole"});
    {
        auto wal = WriteAheadLog::Open(path, true);
        ASSERT_TRUE(wal.value()->Append("after").ok());
    }
    EXPECT_EQ(ReplayAll(path), (std::vector<std::string>{"whole", "after"}));
}

TEST(Wal, GroupCommitKeepsEveryConcurrentAppend) {
    testing::TempDir dir;
    const std::string path = dir.path() + "/wal";
    {
        auto wal = WriteAheadLog::Open(path, true);
        std::vector<std::thread> writers;
        for (int t = 0; t < 8; ++t) {
            writers.emplace_back([&, t] {
                for (int i = 0; i < 25; ++i) {
                    EXPECT_TRUE(wal.value()->Append(std::to_string(t * 100 + i)).ok());
                }
            });
        }
        for (auto& writer : writers) writer.join();
    }
    const auto entries = ReplayAll(path);
    EXPECT_EQ(std::set<std::string>(entries.begin(), entries.end()).size(), 200u);
}

}  // namespace
}  // namespace dos
