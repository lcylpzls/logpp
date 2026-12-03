#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "logpp/gzip.hh"

namespace {

std::uint32_t ReadLe32(const std::vector<char>& data, std::size_t offset) {
  std::uint32_t value = 0;
  for (int i = 0; i < 4; ++i) {
    value |= static_cast<std::uint32_t>(
                 static_cast<unsigned char>(data[offset + i]))
             << (8 * i);
  }
  return value;
}

}  // namespace

TEST(Crc32, KnownVector) {
  // CRC32("123456789") = 0xCBF43926，gzip/zip 通用测试向量。
  EXPECT_EQ(logpp::Crc32("123456789"), 0xCBF43926U);
  EXPECT_EQ(logpp::Crc32(""), 0U);
}

TEST(Gzip, HeaderAndTrailer) {
  const std::string input = "hello hello hello world";
  std::vector<char> out;
  ASSERT_TRUE(logpp::GzipCompress(input, out));
  ASSERT_GT(out.size(), std::size_t{18});
  EXPECT_EQ(static_cast<unsigned char>(out[0]), 0x1FU);
  EXPECT_EQ(static_cast<unsigned char>(out[1]), 0x8BU);
  EXPECT_EQ(static_cast<unsigned char>(out[2]), 8);  // CM = deflate

  const std::size_t n = out.size();
  EXPECT_EQ(ReadLe32(out, n - 8), logpp::Crc32(input));
  EXPECT_EQ(ReadLe32(out, n - 4), static_cast<std::uint32_t>(input.size()));
}

TEST(Gzip, EmptyInputProducesValidStream) {
  std::vector<char> out;
  ASSERT_TRUE(logpp::GzipCompress("", out));
  EXPECT_EQ(out.size(), std::size_t{20});  // 10 头 + 2 空块 + 8 尾
  EXPECT_EQ(ReadLe32(out, out.size() - 4), 0U);
}

TEST(Gzip, CompressesRepetitiveText) {
  std::string input;
  for (int i = 0; i < 200; ++i) input += "service started successfully ";
  std::vector<char> out;
  ASSERT_TRUE(logpp::GzipCompress(input, out));
  // 高度重复的文本必须显著变小。
  EXPECT_LT(out.size(), input.size() / 4);
}

TEST(Gzip, HandlesBinaryBytes) {
  std::string input;
  for (int i = 0; i < 1024; ++i) input.push_back(static_cast<char>(i & 0xFF));
  std::vector<char> out;
  ASSERT_TRUE(logpp::GzipCompress(input, out));
  EXPECT_EQ(ReadLe32(out, out.size() - 8), logpp::Crc32(input));
  EXPECT_EQ(ReadLe32(out, out.size() - 4), static_cast<std::uint32_t>(input.size()));
}

TEST(Gzip, RoundTripThroughSystemGzip) {
  // 只在系统有 gzip 时可验证：把压缩结果写文件，用 gzip -t 校验合法性。
  if (std::system("gzip --version > /dev/null 2>&1") != 0) {
    GTEST_SKIP() << "系统没有 gzip，跳过";
  }

  std::string input;
  for (int i = 0; i < 500; ++i) {
    input += "line " + std::to_string(i) + ": the quick brown fox\n";
  }
  std::vector<char> out;
  ASSERT_TRUE(logpp::GzipCompress(input, out));

  const std::filesystem::path base =
      std::filesystem::current_path() / "logpp_gzip_roundtrip";
  const std::filesystem::path gz = base.string() + ".gz";
  const std::filesystem::path plain = base.string() + ".out";
  {
    std::ofstream file(gz, std::ios::binary);
    file.write(out.data(), static_cast<std::streamsize>(out.size()));
  }

  const std::string check = "gzip -t \"" + gz.string() + "\" > /dev/null 2>&1";
  EXPECT_EQ(std::system(check.c_str()), 0) << "gzip -t 认为流不合法";

  const std::string decompress = "gzip -dc \"" + gz.string() + "\" > \"" +
                                plain.string() + "\" 2>/dev/null";
  EXPECT_EQ(std::system(decompress.c_str()), 0);

  std::ifstream file(plain, std::ios::binary);
  const std::string restored{std::istreambuf_iterator<char>(file),
                             std::istreambuf_iterator<char>()};
  EXPECT_EQ(restored, input);

  std::error_code ec;
  std::filesystem::remove(gz, ec);
  std::filesystem::remove(plain, ec);
}
