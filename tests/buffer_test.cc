#include <gtest/gtest.h>

#include <string>

#include "logpp/buffer.hh"

TEST(Buffer, AppendsWithinInlineCapacity) {
  logpp::Buffer buffer;
  buffer.Append(std::string_view("hello"));
  buffer.Append(' ');
  buffer.Append(std::string_view("world"));
  EXPECT_EQ(buffer.View(), std::string_view("hello world"));
  EXPECT_EQ(buffer.Size(), std::size_t{11});
}

// 回归：短串快路径按位拆解拷贝，曾漏掉 n == 8 导致 8 字节串被吞掉。
TEST(Buffer, CopiesEveryLengthUpToEight) {
  for (int n = 0; n <= 8; ++n) {
    const std::string input(static_cast<std::size_t>(n), 'x');
    logpp::Buffer buffer;
    buffer.Clear();
    buffer.Append(std::string_view(input));
    EXPECT_EQ(buffer.View(), std::string_view(input))
        << "长度 " << n << " 拷贝错误";
  }
}

TEST(Buffer, ClearResets) {
  logpp::Buffer buffer;
  buffer.Append(std::string_view("abc"));
  buffer.Clear();
  EXPECT_EQ(buffer.Size(), std::size_t{0});
  buffer.Append('x');
  EXPECT_EQ(buffer.View(), std::string_view("x"));
}

TEST(Buffer, AppendsIntegers) {
  logpp::Buffer buffer;
  buffer.Append(std::int64_t{-42});
  buffer.Append(' ');
  buffer.Append(std::uint64_t{18446744073709551615ULL});
  EXPECT_EQ(buffer.View(),
            std::string_view("-42 18446744073709551615"));
}

TEST(Buffer, SpillsToHeapBeyondCapacity) {
  logpp::Buffer buffer;
  const std::string big(logpp::Buffer::kInlineCapacity + 100, 'x');
  buffer.Append(std::string_view(big));
  EXPECT_EQ(buffer.Size(), big.size());
  EXPECT_EQ(buffer.View(), std::string_view(big));
  // 溢出后继续追加必须保持内容连续。
  buffer.Append(std::string_view("tail"));
  EXPECT_EQ(buffer.Size(), big.size() + 4);
  EXPECT_EQ(buffer.View().substr(big.size()), std::string_view("tail"));
}

TEST(Buffer, ExactCapacityBoundary) {
  logpp::Buffer buffer;
  const std::string exact(logpp::Buffer::kInlineCapacity, 'y');
  buffer.Append(std::string_view(exact));
  EXPECT_EQ(buffer.Size(), logpp::Buffer::kInlineCapacity);
  EXPECT_FALSE(buffer.View().empty());
}
