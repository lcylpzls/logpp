#include <gtest/gtest.h>

#include <cstdio>
#include <string>

#include "logpp/appender.hh"
#include "logpp/console_appender.hh"
#include "logpp/writer_appender.hh"

namespace {

// Windows 上 std::tmpfile 会尝试在盘根创建文件而失败，改用显式临时路径。
std::FILE* OpenTempFile(std::string& path) {
  static int counter = 0;
  path = "logpp_test_";
  path += std::to_string(++counter);
  path += ".tmp";
  return std::fopen(path.c_str(), "w+b");
}

void CloseAndRemove(std::FILE* file, const std::string& path) {
  if (file != nullptr) std::fclose(file);
  if (!path.empty()) std::remove(path.c_str());
}

std::string ReadAll(std::FILE* file) {
  std::fflush(file);
  std::rewind(file);
  std::string out;
  char chunk[256];
  std::size_t n = 0;
  while ((n = std::fread(chunk, 1, sizeof(chunk), file)) > 0) {
    out.append(chunk, n);
  }
  return out;
}

}  // namespace

TEST(NullAppender, CountsWhatWouldBeWritten) {
  logpp::NullAppender appender;
  EXPECT_TRUE(appender.Write(logpp::Level::kInfo, std::string_view("abc")));
  EXPECT_TRUE(appender.Write(logpp::Level::kError, std::string_view("de")));
  EXPECT_EQ(appender.written_lines(), std::size_t{2});
  EXPECT_EQ(appender.written_bytes(), std::size_t{5});
}

TEST(ConsoleAppender, InfoGoesToOut) {
  std::string out_path;
  std::string err_path;
  std::FILE* out = OpenTempFile(out_path);
  std::FILE* err = OpenTempFile(err_path);
  ASSERT_NE(out, nullptr);
  ASSERT_NE(err, nullptr);

  logpp::ConsoleAppender appender(out, err);
  EXPECT_TRUE(appender.Write(logpp::Level::kInfo, std::string_view("info\n")));
  appender.Flush();

  EXPECT_EQ(ReadAll(out), std::string("info\n"));
  EXPECT_EQ(ReadAll(err), std::string(""));
  CloseAndRemove(out, out_path);
  CloseAndRemove(err, err_path);
}

TEST(ConsoleAppender, ErrorGoesToErr) {
  std::string out_path;
  std::string err_path;
  std::FILE* out = OpenTempFile(out_path);
  std::FILE* err = OpenTempFile(err_path);
  ASSERT_NE(out, nullptr);
  ASSERT_NE(err, nullptr);

  logpp::ConsoleAppender appender(out, err);
  EXPECT_TRUE(appender.Write(logpp::Level::kError, std::string_view("boom\n")));
  EXPECT_TRUE(appender.Write(logpp::Level::kFatal, std::string_view("dead\n")));
  appender.Flush();

  EXPECT_EQ(ReadAll(out), std::string(""));
  EXPECT_EQ(ReadAll(err), std::string("boom\ndead\n"));
  CloseAndRemove(out, out_path);
  CloseAndRemove(err, err_path);
}

TEST(WriterAppender, ForwardsToSink) {
  std::string captured;
  logpp::WriterAppender appender(
      [&captured](std::string_view line) { captured.append(line); });
  EXPECT_TRUE(appender.Write(logpp::Level::kInfo, std::string_view("a\n")));
  EXPECT_TRUE(appender.Write(logpp::Level::kInfo, std::string_view("b\n")));
  EXPECT_EQ(captured, std::string("a\nb\n"));
}

TEST(WriterAppender, EmptySinkFails) {
  logpp::WriterAppender appender(nullptr);
  EXPECT_FALSE(appender.Write(logpp::Level::kInfo, std::string_view("x\n")));
}
