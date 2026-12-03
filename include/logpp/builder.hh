// 链式构造器：把通道、编码器、采样、脱敏、指标组装成 Logger。

#ifndef LOGPP_INCLUDE_LOGPP_BUILDER_HH_
#define LOGPP_INCLUDE_LOGPP_BUILDER_HH_

#include <functional>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "errpp/error.hh"
#include "errpp/expected_type.hh"
#include "logpp/file_appender.hh"
#include "logpp/json_encoder.hh"
#include "logpp/logger.hh"
#include "logpp/text_encoder.hh"

namespace logpp {

class Builder {
 public:
  Builder();

  /// 输出调用者位置（文件:行）。默认关闭。
  Builder& WithCaller();
  /// 全局默认分类。
  Builder& WithCategory(std::string_view category);
  /// 采样上限（每秒）。<=0 表示不限制。
  Builder& WithSampling(int max_per_second);
  /// 需要脱敏的字段 key；命中后值替换为 ***。
  Builder& WithRedact(std::initializer_list<std::string_view> keys);
  /// 文件/自定义通道使用的编码器；默认文本。
  Builder& WithJsonEncoder();

  /// 控制台通道。
  Builder& Console(Level min_level, bool color = false);
  /// 文件通道。
  Builder& File(FileOptions options, Level min_level);
  /// 自定义写入通道。
  Builder& Writer(std::function<void(std::string_view)> sink,
                  Level min_level);

  [[nodiscard]] errpp::Expected<Logger, errpp::Error> Build();

 private:
  std::vector<std::unique_ptr<Appender>> appenders_;
  std::vector<std::shared_ptr<Encoder>> encoders_;
  std::vector<Level> levels_;

  bool caller_ = false;
  bool json_ = false;
  std::string category_;
  int sampling_ = 0;
  std::vector<std::string> redacted_;
};

}  // namespace logpp

#endif  // LOGPP_INCLUDE_LOGPP_BUILDER_HH_
