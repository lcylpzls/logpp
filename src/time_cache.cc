// 时间缓存实现：快照 + 序列号（seqlock）。
//
// 为什么不用 mutex：每行一次加锁约 20 ns，而整行编码目标是几十 ns。
// 为什么不用 thread_local：Windows 上 TLS 访问要过一层间接，实测比原子读更贵。
//
// 最终方案：24 字节的快照拆成 3 个 8 字节原子字，写者用序列号发布，
// 读者先取序列号、读三个字、再校验序列号。所有访问都是原子的，
// 不依赖非原子的并发读写，因此 TSan 不会误报。

#include "logpp/time_cache.hh"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <thread>

namespace logpp {

namespace {

constexpr auto kRefreshInterval = std::chrono::milliseconds(10);
constexpr std::size_t kWords = 3;  // 24 字节 = 3 个 8 字节字

struct Snapshot {
  std::atomic<std::uint64_t> sequence{0};
  std::atomic<std::uint64_t> words[kWords]{};
};

Snapshot& Global() {
  static Snapshot snapshot;
  return snapshot;
}

void Publish(const char* text) {
  Snapshot& snapshot = Global();
  // 输入缓冲是 kTimestampLength + 1 字节，正好 24 字节，整块按 3 个字打包。
  std::uint64_t packed[kWords];
  std::memcpy(packed, text, sizeof(packed));

  snapshot.sequence.fetch_add(1, std::memory_order_release);
  for (std::size_t i = 0; i < kWords; ++i) {
    snapshot.words[i].store(packed[i], std::memory_order_relaxed);
  }
  snapshot.sequence.fetch_add(1, std::memory_order_release);
}

class Refresher {
 public:
  Refresher() {
    char text[kTimestampLength + 1];
    FormatTimestamp(std::chrono::system_clock::now(), text);
    Publish(text);
    worker_ = std::jthread([this](std::stop_token stop) { Run(stop); });
  }
  Refresher(const Refresher&) = delete;
  Refresher& operator=(const Refresher&) = delete;

 private:
  void Run(std::stop_token stop) {
    while (!stop.stop_requested()) {
      char text[kTimestampLength + 1];
      FormatTimestamp(std::chrono::system_clock::now(), text);
      Publish(text);
      std::this_thread::sleep_for(kRefreshInterval);
    }
  }
  std::jthread worker_;
};

void EnsureRefresher() {
  static Refresher refresher;
  (void)refresher;
}

}  // namespace

void FormatTimestamp(std::chrono::system_clock::time_point tp, char* out) {
  using namespace std::chrono;
  const auto ms =
      duration_cast<milliseconds>(tp.time_since_epoch()).count() % 1000;
  const std::time_t seconds = system_clock::to_time_t(tp);
  std::tm local{};
#if defined(_WIN32)
  localtime_s(&local, &seconds);
#else
  localtime_r(&seconds, &local);
#endif
  // 手工拼定宽数字：格式固定 23 字节，snprintf 的 %d 在 -fanalyzer 下
  // 会被判定为可能写越界（理论上 tm_year 可以是任意 int），这里直接排除这种可能。
  const auto put2 = [out](std::size_t offset, int value) {
    const int clamped = value < 0 ? 0 : (value > 99 ? 99 : value);
    out[offset] = static_cast<char>('0' + clamped / 10);
    out[offset + 1] = static_cast<char>('0' + clamped % 10);
  };
  const int year = local.tm_year + 1900;
  const int clamped_year = year < 0 ? 0 : (year > 9999 ? 9999 : year);
  out[0] = static_cast<char>('0' + clamped_year / 1000);
  out[1] = static_cast<char>('0' + clamped_year / 100 % 10);
  out[2] = static_cast<char>('0' + clamped_year / 10 % 10);
  out[3] = static_cast<char>('0' + clamped_year % 10);
  out[4] = '-';
  put2(5, local.tm_mon + 1);
  out[7] = '-';
  put2(8, local.tm_mday);
  out[10] = ' ';
  put2(11, local.tm_hour);
  out[13] = ':';
  put2(14, local.tm_min);
  out[16] = ':';
  put2(17, local.tm_sec);
  out[19] = '.';
  const int millis = static_cast<int>(ms);
  out[20] = static_cast<char>('0' + millis / 100 % 10);
  out[21] = static_cast<char>('0' + millis / 10 % 10);
  out[22] = static_cast<char>('0' + millis % 10);
  out[23] = '\0';
}

TimestampText CachedTimestamp() {
  EnsureRefresher();

  Snapshot& snapshot = Global();
  std::uint64_t packed[kWords];
  for (;;) {
    const std::uint64_t before =
        snapshot.sequence.load(std::memory_order_acquire);
    if ((before & 1U) != 0) continue;  // 正在写，重试
    for (std::size_t i = 0; i < kWords; ++i) {
      packed[i] = snapshot.words[i].load(std::memory_order_relaxed);
    }
    const std::uint64_t after =
        snapshot.sequence.load(std::memory_order_acquire);
    if (before == after) break;
  }

  TimestampText text;
  std::memcpy(text.data, packed, kTimestampLength);
  text.data[kTimestampLength] = '\0';
  return text;
}

}  // namespace logpp
