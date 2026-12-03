#include <gtest/gtest.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "logpp/file_appender.hh"

namespace {

// 每个用例一个独立目录，避免互相干扰；结束时删除。
class FileTest : public ::testing::Test {
 protected:
  void SetUp() override {
    static int counter = 0;
    dir_ = std::filesystem::current_path() /
           ("logpp_file_test_" + std::to_string(++counter));
    std::filesystem::remove_all(dir_);
  }

  void TearDown() override {
    // 先删文件再删目录：Windows 上对含打开句柄的目录 remove_all 行为不稳定。
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(dir_, ec)) {
      std::filesystem::remove(entry.path(), ec);
    }
    std::filesystem::remove(dir_, ec);
  }

  logpp::FileOptions Options(std::uint64_t max_size = 1024 * 1024) {
    logpp::FileOptions options;
    options.dir = dir_;
    options.name = "app.log";
    options.max_size_bytes = max_size;
    // 默认用同步模式：多数用例要「写完立刻可读」的确定性。
    // 异步行为的用例会自己改成 kAsync。
    options.mode = logpp::WriteMode::kSync;
    return options;
  }

  static std::string ReadFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string{std::istreambuf_iterator<char>(in),
                       std::istreambuf_iterator<char>()};
  }

  std::filesystem::path dir_;
};

}  // namespace

TEST_F(FileTest, MinimalOpenOnly) {
  auto appender = logpp::FileAppender::Open(Options());
  ASSERT_TRUE(appender.has_value()) << "打开失败";
}

TEST_F(FileTest, OpenAndClose) {
  auto appender = logpp::FileAppender::Open(Options());
  ASSERT_TRUE(appender.has_value());
  appender.value()->Close();
}
TEST_F(FileTest, WritesLinesToFile) {
  auto appender = logpp::FileAppender::Open(Options());
  ASSERT_TRUE(appender.has_value()) << appender.error().Message();
  EXPECT_TRUE(appender.value()->Write(logpp::Level::kInfo, std::string_view("line1\n")));
  EXPECT_TRUE(appender.value()->Write(logpp::Level::kInfo, std::string_view("line2\n")));
  const auto path = appender.value()->current_path();
  appender.value()->Close();
  EXPECT_EQ(ReadFile(path), std::string("line1\nline2\n"));
}

TEST_F(FileTest, CreatesDirectoryAndSymlinkOrPointer) {
  std::fprintf(stderr, "[dbg] a\n");
  auto appender = logpp::FileAppender::Open(Options());
  std::fprintf(stderr, "[dbg] b has_value=%d\n", appender.has_value());
  ASSERT_TRUE(appender.has_value());
  std::fprintf(stderr, "[dbg] c\n");
  EXPECT_TRUE(std::filesystem::exists(dir_));
  std::fprintf(stderr, "[dbg] d\n");

  const auto link = dir_ / "app.log";
  const auto pointer = dir_ / "app.log.current";
  std::fprintf(stderr, "[dbg] e link=%s\n", link.string().c_str());
  // 有权限时是软链接，没权限时降级为指针文件，两者都算成功。
  std::error_code ec;
  const bool is_link = std::filesystem::is_symlink(link, ec);
  std::fprintf(stderr, "[dbg] f is_link=%d\n", is_link ? 1 : 0);
  const bool exists_ptr = std::filesystem::exists(pointer, ec);
  std::fprintf(stderr, "[dbg] g exists_ptr=%d\n", exists_ptr ? 1 : 0);
  EXPECT_TRUE(is_link || exists_ptr);
  std::fprintf(stderr, "[dbg] h\n");
}

TEST_F(FileTest, RotatesBySize) {
  // 每行 40 字节、上限 64 字节：第二条就必须轮转。
  auto appender = logpp::FileAppender::Open(Options(64));
  ASSERT_TRUE(appender.has_value());
  const std::string line(39, 'x');
  for (int i = 0; i < 3; ++i) {
    EXPECT_TRUE(appender.value()->Write(logpp::Level::kInfo, line + "\n"));
  }
  EXPECT_GE(appender.value()->rotations(), 1u);

  int files = 0;
  for (const auto& entry : std::filesystem::directory_iterator(dir_)) {
    if (entry.path().extension() == ".log") ++files;
  }
  EXPECT_GE(files, 2) << "轮转后应当存在多个物理文件";
}

TEST_F(FileTest, ReaderCanReadWhileWriterOpen) {
  // G4：写入方还开着句柄时，另一个读者必须能读到内容。
  auto appender = logpp::FileAppender::Open(Options());
  ASSERT_TRUE(appender.has_value());
  ASSERT_TRUE(appender.value()->Write(logpp::Level::kInfo, std::string_view("hello\n")));
  appender.value()->Flush();

  {
    std::ifstream reader(appender.value()->current_path(), std::ios::binary);
    ASSERT_TRUE(reader.is_open()) << "写入期间读不到文件，说明没有共享打开";
    std::string content{std::istreambuf_iterator<char>(reader),
                        std::istreambuf_iterator<char>()};
    EXPECT_EQ(content, std::string("hello\n"));
  }

  // 读者关闭后写入方继续工作。
  EXPECT_TRUE(appender.value()->Write(logpp::Level::kInfo, std::string_view("world\n")));
  appender.value()->Flush();
  EXPECT_EQ(ReadFile(appender.value()->current_path()), std::string("hello\nworld\n"));
}

TEST_F(FileTest, AsyncWritesAndFlushes) {
  auto options = Options();
  options.mode = logpp::WriteMode::kAsync;
  auto appender = logpp::FileAppender::Open(options);
  ASSERT_TRUE(appender.has_value());
  for (int i = 0; i < 100; ++i) {
    EXPECT_TRUE(appender.value()->Write(
        logpp::Level::kInfo,
        std::string("line") + std::to_string(i) + "\n"));
  }
  appender.value()->Flush();
  const std::string content = ReadFile(appender.value()->current_path());
  // Flush 之后队列应当已经排空。
  EXPECT_NE(content.find("line0\n"), std::string::npos);
  EXPECT_NE(content.find("line99\n"), std::string::npos);
}

TEST_F(FileTest, AsyncCloseDrainsPending) {
  auto options = Options();
  options.mode = logpp::WriteMode::kAsync;
  options.flush_interval_ms = 100000;  // 故意把定时刷盘推迟，只靠 Close 排空
  auto appender = logpp::FileAppender::Open(options);
  ASSERT_TRUE(appender.has_value());
  const auto path = appender.value()->current_path();
  EXPECT_TRUE(appender.value()->Write(logpp::Level::kInfo,
                                      std::string_view("pending\n")));
  appender.value()->Close();
  EXPECT_EQ(ReadFile(path), std::string("pending\n"));
}

TEST_F(FileTest, AsyncBackpressureKeepsAllLines) {
  auto options = Options();
  options.mode = logpp::WriteMode::kAsync;
  options.queue_slots = 4;  // 极小队列：必须靠阻塞把数据推完
  options.batch_bytes = 64;
  auto appender = logpp::FileAppender::Open(options);
  ASSERT_TRUE(appender.has_value());
  for (int i = 0; i < 200; ++i) {
    EXPECT_TRUE(appender.value()->Write(
        logpp::Level::kInfo,
        std::string("x") + std::to_string(i) + "\n"));
  }
  appender.value()->Close();
  const std::string content = ReadFile(appender.value()->current_path());
  EXPECT_NE(content.find("x0\n"), std::string::npos);
  EXPECT_NE(content.find("x199\n"), std::string::npos);
}
namespace {

// 造一个「旧归档」文件：名字符合物理命名规则，mtime 设成 days_ago 天前。
void MakeOldArchive(const std::filesystem::path& dir, const std::string& stamp,
                    int days_ago, std::string_view content) {
  const auto path = dir / ("app-" + stamp + ".log");
  {
    std::ofstream out(path, std::ios::binary);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
  }
  std::error_code ec;
  const auto now = std::filesystem::file_time_type::clock::now();
  std::filesystem::last_write_time(
      path, now - std::chrono::hours(24 * days_ago), ec);
}

}  // namespace

TEST_F(FileTest, MaintainCompressesOldArchives) {
  auto options = Options();
  options.compress_after_days = 1;
  auto appender = logpp::FileAppender::Open(options);
  ASSERT_TRUE(appender.has_value());

  MakeOldArchive(dir_, "2020-01-01T00-00-00.000", 5, "old content");
  const auto original = dir_ / "app-2020-01-01T00-00-00.000.log";
  const auto compressed = dir_ / "app-2020-01-01T00-00-00.000.log.gz";
  ASSERT_TRUE(std::filesystem::exists(original));

  appender.value()->Maintain();
  EXPECT_FALSE(std::filesystem::exists(original));
  EXPECT_TRUE(std::filesystem::exists(compressed));
}

TEST_F(FileTest, MaintainDeletesByAge) {
  auto options = Options();
  options.max_age_days = 2;
  options.compress_after_days = 0;
  auto appender = logpp::FileAppender::Open(options);
  ASSERT_TRUE(appender.has_value());

  MakeOldArchive(dir_, "2020-01-01T00-00-00.000", 10, "too old");
  MakeOldArchive(dir_, "2020-01-02T00-00-00.000", 0, "fresh");
  appender.value()->Maintain();

  EXPECT_FALSE(std::filesystem::exists(dir_ / "app-2020-01-01T00-00-00.000.log"));
  EXPECT_TRUE(std::filesystem::exists(dir_ / "app-2020-01-02T00-00-00.000.log"));
}

TEST_F(FileTest, MaintainKeepsNewestBackups) {
  auto options = Options();
  options.max_backups = 2;
  options.max_age_days = 0;
  options.compress_after_days = 0;
  auto appender = logpp::FileAppender::Open(options);
  ASSERT_TRUE(appender.has_value());

  for (int i = 1; i <= 5; ++i) {
    MakeOldArchive(dir_, "2020-01-0" + std::to_string(i) + "T00-00-00.000", 0,
                   "x");
  }
  appender.value()->Maintain();

  int remaining = 0;
  for (const auto& entry : std::filesystem::directory_iterator(dir_)) {
    // 只数测试造出来的归档，别把「当前写入文件」算进去。
    if (entry.path().filename().string().rfind("app-2020-", 0) == 0) {
      ++remaining;
    }
  }
  EXPECT_EQ(remaining, 2);
  // 保留的应当是名字最大的两个（时间最新）。
  EXPECT_TRUE(std::filesystem::exists(dir_ / "app-2020-01-05T00-00-00.000.log"));
  EXPECT_TRUE(std::filesystem::exists(dir_ / "app-2020-01-04T00-00-00.000.log"));
}
TEST_F(FileTest, CloseIsIdempotent) {
  auto appender = logpp::FileAppender::Open(Options());
  ASSERT_TRUE(appender.has_value());
  appender.value()->Close();
  appender.value()->Close();
  EXPECT_FALSE(appender.value()->Write(logpp::Level::kInfo, std::string_view("x\n")));
}
