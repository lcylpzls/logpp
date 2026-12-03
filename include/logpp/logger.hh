// 日志句柄：值语义，内部共享 Core。
//
// 热路径顺序：级别过滤（一次原子读）→ 采样 → 归并字段 → 逐通道编码写入。
// 派生（WithField / WithCategory）共享同一个 Core，只多带自己的默认字段。

#ifndef LOGPP_INCLUDE_LOGPP_LOGGER_HH_
#define LOGPP_INCLUDE_LOGPP_LOGGER_HH_

#include <atomic>
#include <memory>
#include <source_location>
#include <string>
#include <string_view>
#include <vector>

#include "logpp/appender.hh"
#include "logpp/encoder.hh"
#include "logpp/field.hh"
#include "logpp/level.hh"
#include "logpp/metrics.hh"
#include "logpp/sampler.hh"

namespace logpp {

namespace detail {

/// 一个输出通道：编码器 + 通道 + 该通道的最低级别。
struct Channel {
  std::shared_ptr<Encoder> encoder;
  std::unique_ptr<Appender> appender;
  Level min_level = Level::kInfo;
};

/// 所有 Logger 共享的引擎状态。
struct Core {
  std::vector<Channel> channels;
  std::atomic<int> min_level{static_cast<int>(Level::kOff)};
  Sampler sampler;
  std::vector<std::string> redacted_keys;
  bool include_caller = false;
  std::atomic<std::uint64_t> writes{0};
  std::atomic<std::uint64_t> write_bytes{0};
  std::atomic<std::uint64_t> dropped{0};
};

}  // namespace detail

class Builder;

class Logger {
 public:
  Logger() = default;

  [[nodiscard]] bool valid() const noexcept { return core_ != nullptr; }
  explicit operator bool() const noexcept { return valid(); }

  /// 全局最低级别（各通道最小值）是否允许该级别。
  [[nodiscard]] bool Enabled(Level level) const noexcept;

  /// 写一条日志。`loc` 默认参数在调用点求值，因此天然拿到调用者位置。
  void Write(Level level, std::string_view message,
             const FieldGroup& fields = {},
             const std::source_location& loc =
                 std::source_location::current()) const;

  void Flush() const;
  void Close() const;

  /// 派生：附带一个固定字段（共享 Core）。
  [[nodiscard]] Logger WithField(const Field& field) const;
  /// 派生：附带业务分类。
  [[nodiscard]] Logger WithCategory(std::string_view category) const;

  /// 运行期调整全部通道的最低级别。
  void SetLevel(Level level) const;
  void SetSampling(int max_per_second) const;

  [[nodiscard]] Metrics SnapshotMetrics() const noexcept;

 private:
  friend class Builder;

  std::shared_ptr<detail::Core> core_;
  FieldGroup extra_fields_;
  std::string category_;
};

}  // namespace logpp

#endif  // LOGPP_INCLUDE_LOGPP_LOGGER_HH_
