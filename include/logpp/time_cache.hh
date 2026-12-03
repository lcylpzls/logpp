// 时间缓存：把「格式化当前时间」从每行一次降到每 10 ms 一次。
//
// 动机：一行日志的时间戳格式化（localtime + snprintf）比整行编码还贵。
// 缓存后编码路径只剩一次 24 字节的拷贝。
//
// 正确性：缓存字符串由刷新线程独占写、读者整体拷贝，锁只在 24 字节范围内
// 持有，不会跨越任何 IO。后续若要进一步去掉锁，可以换成「不可变快照 + 原子指针」
// 的 RCU 方案，接口不必变。
//
// 代价：同一条日志的时间戳最多比真实时间旧 10 ms，日志场景可接受。

#ifndef LOGPP_INCLUDE_LOGPP_TIME_CACHE_HH_
#define LOGPP_INCLUDE_LOGPP_TIME_CACHE_HH_

#include <chrono>
#include <cstddef>
#include <cstring>

namespace logpp {

/// `YYYY-MM-DD HH:MM:SS.mmm` 的有效长度。
inline constexpr std::size_t kTimestampLength = 23;

/// 时间戳文本：定长、可平凡拷贝，24 字节里最后一个字节留给 '\0'。
struct TimestampText {
  char data[kTimestampLength + 1]{};

  [[nodiscard]] const char* c_str() const noexcept { return data; }
  [[nodiscard]] std::size_t size() const noexcept { return kTimestampLength; }
};

/// 取当前缓存的时间戳（整体拷贝）。首次调用会启动后台刷新线程。
[[nodiscard]] TimestampText CachedTimestamp();

/// 把时间点格式化进 `out`（至少 kTimestampLength + 1 字节）。
void FormatTimestamp(std::chrono::system_clock::time_point tp, char* out);

}  // namespace logpp

#endif  // LOGPP_INCLUDE_LOGPP_TIME_CACHE_HH_
