// 输出通道接口。
//
// 契约：Write 收到一条已编码的完整行（含换行），实现负责把它送到目的地。
// 实现不得抛异常；失败通过返回值上报，由上层决定是否回调错误处理器。
// Flush 把缓冲数据落盘；Close 幂等。

#ifndef LOGPP_INCLUDE_LOGPP_APPENDER_HH_
#define LOGPP_INCLUDE_LOGPP_APPENDER_HH_

#include <string_view>

#include "logpp/level.hh"

namespace logpp {

class Appender {
 public:
  virtual ~Appender() = default;

  /// @return 实际写出的字节数；失败返回 false。
  virtual bool Write(Level level, std::string_view line) = 0;
  virtual void Flush() {}
  virtual void Close() {}
};

/// 丢弃所有输出：用于基准与「只测编码」的场景。
class NullAppender final : public Appender {
 public:
  bool Write(Level, std::string_view line) override {
    written_bytes_ += line.size();
    ++written_lines_;
    return true;
  }

  [[nodiscard]] std::size_t written_lines() const noexcept {
    return written_lines_;
  }
  [[nodiscard]] std::size_t written_bytes() const noexcept {
    return written_bytes_;
  }

 private:
  std::size_t written_lines_ = 0;
  std::size_t written_bytes_ = 0;
};

}  // namespace logpp

#endif  // LOGPP_INCLUDE_LOGPP_APPENDER_HH_
