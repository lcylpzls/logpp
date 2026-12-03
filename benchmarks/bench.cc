// log++ 微基准：M1 阶段的编码原语。
//
// 目的不是给最终结论，而是和 logx 的 TextEncoder 路径做同机对比：
// 两者都在测「把时间 + 级别 + 消息（+ 字段）拼进缓冲」这件事。
//
// 计时用 steady_clock，每个用例预热后跑固定时长，取中位数。
// 编译器优化用 asm 屏障挡住，避免整段被优化掉。

#include <algorithm>
#include <filesystem>
#include <chrono>
#include <cstdio>
#include <string_view>
#include <vector>

#if defined(_MSC_VER)
#include <intrin.h>
#endif

#include "logpp/appender.hh"
#include "logpp/builder.hh"
#include "logpp/file_appender.hh"
#include "logpp/buffer.hh"
#include "logpp/entry.hh"
#include "logpp/field.hh"
#include "logpp/json_encoder.hh"
#include "logpp/level.hh"
#include "logpp/text_encoder.hh"
#include "logpp/time_cache.hh"

namespace {

volatile std::size_t g_sink = 0;

inline void DoNotOptimize(const void* p) {
#if defined(_MSC_VER)
  // MSVC x64 不支持 __asm 块，用 volatile 写 + 内存屏障代替。
  volatile const void* sink = p;
  (void)sink;
  _ReadWriteBarrier();
#else
  asm volatile("" : : "r"(p) : "memory");
#endif
}

template <class Fn>
double MeasureNsPerOp(Fn&& fn, int rounds = 5) {
  std::vector<double> samples;
  samples.reserve(rounds);
  for (int r = 0; r < rounds; ++r) {
    constexpr int kIterations = 200000;
    // 预热
    for (int i = 0; i < 1000; ++i) fn();
    const auto begin = std::chrono::steady_clock::now();
    for (int i = 0; i < kIterations; ++i) fn();
    const auto end = std::chrono::steady_clock::now();
    const double ns =
        std::chrono::duration<double, std::nano>(end - begin).count();
    samples.push_back(ns / kIterations);
  }
  std::sort(samples.begin(), samples.end());
  return samples[samples.size() / 2];
}

void Report(const char* name, double ns_per_op) {
  std::printf("%-26s %10.2f ns/op\n", name, ns_per_op);
}

constexpr std::string_view kMessage = "service started successfully";

}  // namespace

int main() {
  std::printf("=== log++ M1 微基准 ===\n");

  // 1. 级别过滤：禁用路径的全部成本。
  // 用 volatile 挡住常量折叠，模拟真实的「运行期级别」。
  {
    volatile int min_raw = static_cast<int>(logpp::Level::kInfo);
    volatile int target_raw = static_cast<int>(logpp::Level::kDebug);
    const double ns = MeasureNsPerOp([&] {
      const auto min = static_cast<logpp::Level>(min_raw);
      const auto target = static_cast<logpp::Level>(target_raw);
      if (logpp::IsEnabled(min, target)) g_sink = 1;
    });
    Report("level_check_disabled", ns);
  }

  // 2. 时间戳缓存：一次 24 字节拷贝
  {
    const double ns = MeasureNsPerOp([] {
      const logpp::TimestampText text = logpp::CachedTimestamp();
      DoNotOptimize(text.data);
    });
    Report("timestamp_snapshot", ns);
  }

  // 3. 编码简单行：时间 + 级别 + 消息 + 换行（对应 logx 的 TextEncoder_Simple）
  {
    logpp::Buffer buffer;
    const double ns = MeasureNsPerOp([&] {
      buffer.Clear();
      const logpp::TimestampText ts = logpp::CachedTimestamp();
      buffer.Append(std::string_view(ts.c_str(), ts.size()));
      buffer.Append(' ');
      buffer.Append(logpp::LevelName(logpp::Level::kInfo));
      buffer.Append(std::string_view("  "));
      buffer.Append(kMessage);
      buffer.Append('\n');
      g_sink = buffer.Size();
    });
    Report("encode_simple", ns);
  }

  // 4. 编码带 3 个字段的行（对应 logx 的 TextEncoder_WithFields）
  {
    logpp::Buffer buffer;
    const double ns = MeasureNsPerOp([&] {
      buffer.Clear();
      const logpp::TimestampText ts = logpp::CachedTimestamp();
      buffer.Append(std::string_view(ts.c_str(), ts.size()));
      buffer.Append(' ');
      buffer.Append(logpp::LevelName(logpp::Level::kInfo));
      buffer.Append(std::string_view("  "));
      buffer.Append(kMessage);
      buffer.Append(std::string_view("  {"));
      buffer.Append(std::string_view("user="));
      buffer.Append(std::string_view("alice"));
      buffer.Append(std::string_view(", attempt="));
      buffer.Append(std::int64_t{3});
      buffer.Append(std::string_view(", ok="));
      buffer.Append(std::string_view("true"));
      buffer.Append(std::string_view("}\n"));
      g_sink = buffer.Size();
    });
    Report("encode_3_fields", ns);
  }

  // 5. 字段容器：构造 8 个内联字段
  {
    const double ns = MeasureNsPerOp([] {
      logpp::FieldGroup group;
      group.Add(logpp::Field{"user", std::string_view("alice")});
      group.Add(logpp::Field{"attempt", std::int64_t{3}});
      group.Add(logpp::Field{"ok", true});
      group.Add(logpp::Field{"ratio", 0.75});
      group.Add(logpp::Field{"id", std::uint64_t{42}});
      group.Add(logpp::Field{"path", std::string_view("/api/v1")});
      group.Add(logpp::Field{"code", std::int64_t{200}});
      group.Add(logpp::Field{"ms", std::int64_t{12}});
      g_sink = group.Size();
    });
    Report("field_group_8", ns);
  }

  // 5b. 纯缓冲追加：隔离 memcpy 生成质量的差异
  {
    logpp::Buffer buffer;
    constexpr std::string_view k8 = "abcdefgh";
    const double ns = MeasureNsPerOp([&] {
      buffer.Clear();
      for (int i = 0; i < 12; ++i) buffer.Append(k8);
      g_sink = buffer.Size();
    });
    Report("buffer_append_12x8", ns);
  }

  {
    logpp::Buffer buffer;
    constexpr std::string_view k31 = "service started successfully";
    const double ns = MeasureNsPerOp([&] {
      buffer.Clear();
      for (int i = 0; i < 12; ++i) buffer.Append(k31);
      g_sink = buffer.Size();
    });
    Report("buffer_append_12x31", ns);
  }

  // 6. 文本编码器：与 logx 的 BenchmarkTextEncoder_* 对齐
  {
    logpp::TextEncoder encoder;
    logpp::Entry entry;
    entry.level = logpp::Level::kInfo;
    entry.message = kMessage;
    logpp::Buffer buffer;
    const double ns = MeasureNsPerOp([&] {
      buffer.Clear();
      encoder.EncodeStatic(buffer, entry);
      g_sink = buffer.Size();
    });
    Report("text_encoder_simple", ns);
  }

  {
    logpp::TextEncoder encoder;
    logpp::Entry entry;
    entry.level = logpp::Level::kInfo;
    entry.message = kMessage;
    entry.fields.Add(logpp::Field{"user", std::string_view("alice")});
    entry.fields.Add(logpp::Field{"attempt", std::int64_t{3}});
    entry.fields.Add(logpp::Field{"ok", true});
    logpp::Buffer buffer;
    const double ns = MeasureNsPerOp([&] {
      buffer.Clear();
      encoder.Encode(buffer, entry);
      g_sink = buffer.Size();
    });
    Report("text_encoder_3_fields", ns);
  }

  // 7. JSON 编码器：带 3 个字段
  {
    logpp::JsonEncoder encoder;
    logpp::Entry entry;
    entry.level = logpp::Level::kInfo;
    entry.message = kMessage;
    entry.fields.Add(logpp::Field{"user", std::string_view("alice")});
    entry.fields.Add(logpp::Field{"attempt", std::int64_t{3}});
    entry.fields.Add(logpp::Field{"ok", true});
    logpp::Buffer buffer;
    const double ns = MeasureNsPerOp([&] {
      buffer.Clear();
      encoder.Encode(buffer, entry);
      g_sink = buffer.Size();
    });
    Report("json_encoder_3_fields", ns);
  }

  // 8. 端到端：编码 + 丢弃通道（对应 logx 的端到端 io.Discard 基准）
  {
    logpp::TextEncoder encoder;
    logpp::NullAppender appender;
    logpp::Entry entry;
    entry.level = logpp::Level::kInfo;
    entry.message = kMessage;
    entry.fields.Add(logpp::Field{"user", std::string_view("alice")});
    entry.fields.Add(logpp::Field{"attempt", std::int64_t{3}});
    entry.fields.Add(logpp::Field{"ok", true});
    logpp::Buffer buffer;
    const double ns = MeasureNsPerOp([&] {
      buffer.Clear();
      encoder.Encode(buffer, entry);
      appender.Write(entry.level, buffer.View());
    });
    Report("end_to_end_discard", ns);
  }

  // 9. 文件通道（异步）：编码 + 入队，对应 logx 的文件异步基准
  {
    logpp::FileOptions options;
    options.dir = std::filesystem::current_path() / "logpp_bench_tmp";
    options.name = "bench.log";
    options.mode = logpp::WriteMode::kAsync;
    options.max_size_bytes = 512ull * 1024 * 1024;
    auto appender = logpp::FileAppender::Open(options);
    if (!appender.has_value()) {
      std::printf("  [file] open failed: %.*s / %.*s\n",
                  static_cast<int>(appender.error().GetCode().Name().size()),
                  appender.error().GetCode().Name().data(),
                  static_cast<int>(appender.error().Message().size()),
                  appender.error().Message().data());
      Report("file_async_3_fields", -1);
    } else {
      logpp::TextEncoder encoder;
      logpp::Entry entry;
      entry.level = logpp::Level::kInfo;
      entry.message = kMessage;
      entry.fields.Add(logpp::Field{"user", std::string_view("alice")});
      entry.fields.Add(logpp::Field{"attempt", std::int64_t{3}});
      entry.fields.Add(logpp::Field{"ok", true});
      logpp::Buffer buffer;
      const double ns = MeasureNsPerOp([&] {
        buffer.Clear();
        encoder.Encode(buffer, entry);
        appender.value()->Write(entry.level, buffer.View());
      });
      Report("file_async_3_fields", ns);
      appender.value()->Close();
      std::error_code ec;
      std::filesystem::remove_all(options.dir, ec);
    }
  }

  // 10. 完整 Logger 路径：级别过滤 + 编码 + 丢弃通道
  {
    auto built = logpp::Builder{}
                     .Writer([](std::string_view) {}, logpp::Level::kInfo)
                     .Build();
    if (!built.has_value()) {
      Report("logger_discard_3_fields", -1);
    } else {
      const logpp::Logger logger = *built;
      const double ns = MeasureNsPerOp([&] {
        logger.Write(logpp::Level::kInfo, kMessage,
                     logpp::FieldGroup{
                         logpp::Field{"user", std::string_view("alice")},
                         logpp::Field{"attempt", std::int64_t{3}},
                         logpp::Field{"ok", true}});
      });
      Report("logger_discard_3_fields", ns);
      logger.Close();
    }
  }

  std::printf("\n（g_sink=%zu，用于阻止优化）\n", g_sink);
  return 0;
}
