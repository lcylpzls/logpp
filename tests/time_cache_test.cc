#include <gtest/gtest.h>

#include <chrono>
#include <cstring>
#include <string_view>
#include <thread>
#include <vector>

#include "logpp/time_cache.hh"

TEST(TimeCache, FormatHasFixedShape) {
  char out[logpp::kTimestampLength + 1];
  logpp::FormatTimestamp(std::chrono::system_clock::now(), out);
  EXPECT_EQ(std::strlen(out), logpp::kTimestampLength);
  // "YYYY-MM-DD HH:MM:SS.mmm" 的分隔符位置必须固定。
  EXPECT_EQ(out[4], '-');
  EXPECT_EQ(out[7], '-');
  EXPECT_EQ(out[10], ' ');
  EXPECT_EQ(out[13], ':');
  EXPECT_EQ(out[16], ':');
  EXPECT_EQ(out[19], '.');
}

TEST(TimeCache, CachedValueIsUsable) {
  logpp::TimestampText text = logpp::CachedTimestamp();
  EXPECT_EQ(text.size(), logpp::kTimestampLength);
  EXPECT_EQ(std::strlen(text.c_str()), logpp::kTimestampLength);
  EXPECT_EQ(text.c_str()[4], '-');
}

TEST(TimeCache, ConcurrentReadersAreSafe) {
  std::vector<std::thread> workers;
  for (int i = 0; i < 4; ++i) {
    workers.emplace_back([] {
      for (int j = 0; j < 200; ++j) {
        const logpp::TimestampText text = logpp::CachedTimestamp();
        EXPECT_EQ(text.size(), logpp::kTimestampLength);
      }
    });
  }
  for (std::thread& worker : workers) worker.join();
}

TEST(TimeCache, ValueAdvancesOverTime) {
  const logpp::TimestampText first = logpp::CachedTimestamp();
  std::this_thread::sleep_for(std::chrono::milliseconds(40));
  const logpp::TimestampText second = logpp::CachedTimestamp();
  // 40 ms 足以跨过至少三个刷新周期，缓存应当已经前进。
  EXPECT_STRNE(first.c_str(), second.c_str());
}
