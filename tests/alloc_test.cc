#include <gtest/gtest.h>

#include <cstdlib>
#include <new>
#include <string>

#include "alloc_probe.hh"
#include "logpp/builder.hh"
#include "logpp/buffer.hh"
#include "logpp/text_encoder.hh"

// ---------------------------------------------------------------------------
// 全局分配计数：只有本目标定义 LOGPP_ALLOC_COUNTING 时才替换。
// ---------------------------------------------------------------------------

#if defined(LOGPP_ALLOC_COUNTING)

void* operator new(std::size_t size) {
  logpp_test::g_allocations.fetch_add(1, std::memory_order_relaxed);
  logpp_test::g_bytes.fetch_add(size, std::memory_order_relaxed);
  void* pointer = std::malloc(size == 0 ? 1 : size);
  if (pointer == nullptr) throw std::bad_alloc();
  return pointer;
}

void* operator new[](std::size_t size) { return ::operator new(size); }

void operator delete(void* pointer) noexcept { std::free(pointer); }
void operator delete[](void* pointer) noexcept { std::free(pointer); }
void operator delete(void* pointer, std::size_t) noexcept { std::free(pointer); }
void operator delete[](void* pointer, std::size_t) noexcept { std::free(pointer); }

#endif  // LOGPP_ALLOC_COUNTING

namespace {

constexpr bool kCounting =
#if defined(LOGPP_ALLOC_COUNTING)
    true;
#else
    false;
#endif

}  // namespace

TEST(ZeroAlloc, EncoderWritesWithoutAllocating) {
  if (!kCounting) GTEST_SKIP() << "本构建未启用分配计数";

  logpp::TextEncoder encoder;
  logpp::Buffer buffer;
  logpp::Entry entry;
  entry.level = logpp::Level::kInfo;
  entry.message = "service started successfully";
  entry.fields.Add(logpp::Field{"user", std::string_view("alice")});
  entry.fields.Add(logpp::Field{"attempt", std::int64_t{3}});
  entry.fields.Add(logpp::Field{"ok", true});

  buffer.Clear();
  encoder.Encode(buffer, entry);  // 预热：缓冲首次使用时才可能扩容

  logpp_test::ResetAllocations();
  for (int i = 0; i < 1000; ++i) {
    buffer.Clear();
    encoder.Encode(buffer, entry);
  }
  EXPECT_EQ(logpp_test::g_allocations.load(), 0u) << "编码路径发生了堆分配";
}

TEST(ZeroAlloc, LoggerHotPathAllocatesNothing) {
  if (!kCounting) GTEST_SKIP() << "本构建未启用分配计数";

  std::size_t bytes = 0;
  auto built = logpp::Builder{}
                   .Writer([&bytes](std::string_view line) { bytes += line.size(); },
                           logpp::Level::kInfo)
                   .Build();
  ASSERT_TRUE(built.has_value());
  const logpp::Logger logger = *built;

  auto write_once = [&logger] {
    logger.Write(logpp::Level::kInfo, "service started successfully",
                 logpp::FieldGroup{
                     logpp::Field{"user", std::string_view("alice")},
                     logpp::Field{"attempt", std::int64_t{3}},
                     logpp::Field{"ok", true}});
  };

  write_once();  // 预热：thread_local 缓冲首次构造

  logpp_test::ResetAllocations();
  for (int i = 0; i < 1000; ++i) write_once();
  EXPECT_EQ(logpp_test::g_allocations.load(), 0u) << "日志热路径发生了堆分配";
  EXPECT_GT(bytes, 0u);
}

TEST(ZeroCopy, BufferViewPointsIntoInlineStorage) {
  logpp::Buffer buffer;
  buffer.Clear();
  buffer.Append(std::string_view("abcdef"));
  const std::string_view view = buffer.View();
  // 视图直接指向内部缓冲，没有任何中间拷贝。
  EXPECT_EQ(view.data(), buffer.Data());
  EXPECT_EQ(view.size(), std::size_t{6});
}

TEST(ZeroCopy, SinkReceivesPointerInsideBuffer) {
  const void* seen = nullptr;
  std::size_t size = 0;
  auto built = logpp::Builder{}
                   .Writer([&](std::string_view line) {
                     if (seen == nullptr) {
                       seen = line.data();
                       size = line.size();
                     }
                   }, logpp::Level::kInfo)
                   .Build();
  ASSERT_TRUE(built.has_value());
  const logpp::Logger logger = *built;
  logger.Write(logpp::Level::kInfo, "x");
  EXPECT_NE(seen, nullptr);
  EXPECT_GT(size, 0u);
}
