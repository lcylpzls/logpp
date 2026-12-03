#include <gtest/gtest.h>

#include <string>

#include "logpp/entry.hh"
#include "logpp/text_encoder.hh"

namespace {

std::string Encode(const logpp::Entry& entry) {
  logpp::TextEncoder encoder;
  logpp::Buffer buffer;
  encoder.Encode(buffer, entry);
  return std::string(buffer.View());
}

// 时间戳是可变的，校验时把它替换成固定占位符。
std::string StripTime(const std::string& line) {
  // 前 23 字节是时间戳。
  return line.size() > 23 ? line.substr(24) : line;
}

}  // namespace

TEST(TextEncoder, SimpleLine) {
  logpp::Entry entry;
  entry.level = logpp::Level::kInfo;
  entry.message = "service started";
  const std::string line = Encode(entry);
  EXPECT_EQ(StripTime(line), std::string("INFO   service started\n"));
}

TEST(TextEncoder, WithCategoryAndCaller) {
  logpp::Entry entry;
  entry.level = logpp::Level::kWarn;
  entry.message = "slow query";
  entry.category = "db";
  entry.caller_file = "db/conn.cc";
  entry.caller_line = 42;
  EXPECT_EQ(StripTime(Encode(entry)),
            std::string("WARN   [db] db/conn.cc:42  slow query\n"));
}

TEST(TextEncoder, FieldsAreRendered) {
  logpp::Entry entry;
  entry.level = logpp::Level::kError;
  entry.message = "failed";
  entry.fields.Add(logpp::Field{"user", std::string_view("alice")});
  entry.fields.Add(logpp::Field{"attempt", std::int64_t{3}});
  entry.fields.Add(logpp::Field{"ok", false});
  EXPECT_EQ(StripTime(Encode(entry)),
            std::string("ERROR  failed  {user=alice, attempt=3, ok=false}\n"));
}

TEST(TextEncoder, LevelNamesAreAligned) {
  logpp::Entry entry;
  entry.message = "m";
  for (auto level : {logpp::Level::kDebug, logpp::Level::kInfo,
                     logpp::Level::kWarn, logpp::Level::kError,
                     logpp::Level::kFatal}) {
    entry.level = level;
    const std::string line = Encode(entry);
    // 时间 23 + 空格 1，级别名固定 5 字符。
    EXPECT_EQ(line[24 + 5], ' ');
    EXPECT_EQ(line[24 + 6], ' ');
  }
}

TEST(TextEncoder, ColorWrapsLevel) {
  logpp::TextEncoder encoder(true);
  logpp::Entry entry;
  entry.level = logpp::Level::kInfo;
  entry.message = "m";
  logpp::Buffer buffer;
  encoder.Encode(buffer, entry);
  const std::string line(buffer.View());
  EXPECT_TRUE(line.find("\x1b[32m") != std::string::npos);
  EXPECT_TRUE(line.find("\x1b[0m") != std::string::npos);
}
