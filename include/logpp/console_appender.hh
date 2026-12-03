// 控制台通道：Error 及以上走 stderr，其余走 stdout。
//
// 目标文件可注入（测试用 tmpfile），默认 stdout / stderr。
// 颜色只在通道启用时生效；落盘通道一律关闭颜色。

#ifndef LOGPP_INCLUDE_LOGPP_CONSOLE_APPENDER_HH_
#define LOGPP_INCLUDE_LOGPP_CONSOLE_APPENDER_HH_

#include <cstdio>

#include "logpp/appender.hh"

namespace logpp {

class ConsoleAppender final : public Appender {
 public:
  /// @param out 普通级别输出目标（默认 stdout）
  /// @param err Error 及以上输出目标（默认 stderr）
  explicit ConsoleAppender(std::FILE* out = nullptr, std::FILE* err = nullptr)
      : out_(out != nullptr ? out : stdout),
        err_(err != nullptr ? err : stderr) {}

  bool Write(Level level, std::string_view line) override;
  void Flush() override;

 private:
  std::FILE* out_;
  std::FILE* err_;
};

}  // namespace logpp

#endif  // LOGPP_INCLUDE_LOGPP_CONSOLE_APPENDER_HH_
