// 自定义写入通道：把编码后的行交给任意回调（网络、消息队列、内存缓冲）。

#ifndef LOGPP_INCLUDE_LOGPP_WRITER_APPENDER_HH_
#define LOGPP_INCLUDE_LOGPP_WRITER_APPENDER_HH_

#include <functional>
#include <utility>

#include "logpp/appender.hh"

namespace logpp {

class WriterAppender final : public Appender {
 public:
  using Sink = std::function<void(std::string_view)>;

  explicit WriterAppender(Sink sink) : sink_(std::move(sink)) {}

  bool Write(Level, std::string_view line) override {
    if (!sink_) return false;
    sink_(line);
    return true;
  }

 private:
  Sink sink_;
};

}  // namespace logpp

#endif  // LOGPP_INCLUDE_LOGPP_WRITER_APPENDER_HH_
