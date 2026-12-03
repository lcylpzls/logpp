// 按秒限流：同一秒内最多放行 N 条，超出丢弃。
//
// 用途是故障风暴时保护磁盘 IO：日志量突然放大十倍时先丢日志，不要拖垮服务。

#ifndef LOGPP_INCLUDE_LOGPP_SAMPLER_HH_
#define LOGPP_INCLUDE_LOGPP_SAMPLER_HH_

#include <atomic>
#include <chrono>

namespace logpp {

class Sampler {
 public:
  explicit Sampler(int max_per_second = 0) : max_(max_per_second) {}

  /// 是否放行本条。max <= 0 时不做限制。
  [[nodiscard]] bool Allow() noexcept {
    const int max = max_.load(std::memory_order_relaxed);
    if (max <= 0) return true;

    const auto now = std::chrono::steady_clock::now();
    const auto now_s =
        std::chrono::duration_cast<std::chrono::seconds>(
            now.time_since_epoch())
            .count();
    std::int64_t window = window_.load(std::memory_order_relaxed);
    if (now_s != window) {
      // 换窗口：抢到窗口切换权的线程负责清零计数。
      if (window_.compare_exchange_strong(window, now_s,
                                          std::memory_order_relaxed)) {
        count_.store(0, std::memory_order_relaxed);
      }
    }
    return count_.fetch_add(1, std::memory_order_relaxed) < max;
  }

  void SetMax(int max_per_second) noexcept {
    max_.store(max_per_second, std::memory_order_relaxed);
  }

 private:
  std::atomic<int> max_{0};
  std::atomic<std::int64_t> window_{-1};
  std::atomic<int> count_{0};
};

}  // namespace logpp

#endif  // LOGPP_INCLUDE_LOGPP_SAMPLER_HH_
