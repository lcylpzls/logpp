// 日志级别与过滤规则。
//
// 6 级：Off 表示「全部关闭」，不是一条可输出的日志级别。
// 级别名固定 5 字符宽，文本编码器靠它做纵对齐。

#ifndef LOGPP_INCLUDE_LOGPP_LEVEL_HH_
#define LOGPP_INCLUDE_LOGPP_LEVEL_HH_

#include <cstdint>
#include <string_view>

namespace logpp {

/// 日志级别，数值越大越严重。`kOff` 只用于「关闭」配置，不作为输出级别。
enum class Level : std::uint8_t {
  kOff = 0,
  kDebug,
  kInfo,
  kWarn,
  kError,
  kFatal,
  kCount,  ///< 哨兵
};

/// 稳定短名，固定 5 字符宽（不足补空格），用于文本对齐。
constexpr std::string_view LevelName(Level level) noexcept {
  switch (level) {
    case Level::kDebug: return "DEBUG";
    case Level::kInfo: return "INFO ";
    case Level::kWarn: return "WARN ";
    case Level::kError: return "ERROR";
    case Level::kFatal: return "FATAL";
    case Level::kOff: return "OFF  ";
    case Level::kCount: return "";
  }
  return "";
}

/// 小写名，用于 JSON 编码器。
constexpr std::string_view LevelNameLower(Level level) noexcept {
  switch (level) {
    case Level::kDebug: return "debug";
    case Level::kInfo: return "info";
    case Level::kWarn: return "warn";
    case Level::kError: return "error";
    case Level::kFatal: return "fatal";
    case Level::kOff: return "off";
    case Level::kCount: return "";
  }
  return "";
}

/// 过滤规则：`min` 为 kOff 时全部不通过。
constexpr bool IsEnabled(Level min, Level target) noexcept {
  return min != Level::kOff && target >= min;
}

}  // namespace logpp

#endif  // LOGPP_INCLUDE_LOGPP_LEVEL_HH_
