#include "logpp/builder.hh"

#include <algorithm>
#include <utility>

#include "logpp/console_appender.hh"
#include "logpp/sampler.hh"
#include "logpp/writer_appender.hh"

namespace logpp {

namespace {

constexpr errpp::Code kBuildFailed{"LOGPP_BUILD", "构建 Logger 失败"};

// 全局最低级别 = 所有通道里最宽松的那个；全部通道关闭时保持 kOff。
Level LowestLevel(const std::vector<Level>& levels) {
  Level lowest = Level::kCount;
  for (const Level level : levels) {
    if (level == Level::kOff) continue;
    if (lowest == Level::kCount || level < lowest) lowest = level;
  }
  return lowest == Level::kCount ? Level::kOff : lowest;
}

}  // namespace

Builder::Builder() = default;

Builder& Builder::WithCaller() {
  caller_ = true;
  return *this;
}

Builder& Builder::WithCategory(std::string_view category) {
  category_.assign(category);
  return *this;
}

Builder& Builder::WithSampling(int max_per_second) {
  sampling_ = max_per_second;
  return *this;
}

Builder& Builder::WithRedact(std::initializer_list<std::string_view> keys) {
  for (std::string_view key : keys) {
    if (!key.empty()) redacted_.emplace_back(key);
  }
  return *this;
}

Builder& Builder::WithJsonEncoder() {
  json_ = true;
  return *this;
}

Builder& Builder::Console(Level min_level, bool color) {
  appenders_.push_back(std::make_unique<ConsoleAppender>());
  encoders_.push_back(std::make_shared<TextEncoder>(color));
  levels_.push_back(min_level);
  return *this;
}

Builder& Builder::File(FileOptions options, Level min_level) {
  auto appender = FileAppender::Open(options);
  if (!appender.has_value()) {
    // 失败留空占位，Build() 统一报错。
    appenders_.push_back(nullptr);
  } else {
    appenders_.push_back(std::move(appender.value()));
  }
  encoders_.push_back(json_ ? std::shared_ptr<Encoder>(std::make_shared<JsonEncoder>())
                            : std::shared_ptr<Encoder>(std::make_shared<TextEncoder>()));
  levels_.push_back(min_level);
  return *this;
}

Builder& Builder::Writer(std::function<void(std::string_view)> sink,
                          Level min_level) {
  appenders_.push_back(std::make_unique<WriterAppender>(std::move(sink)));
  encoders_.push_back(json_ ? std::shared_ptr<Encoder>(std::make_shared<JsonEncoder>())
                            : std::shared_ptr<Encoder>(std::make_shared<TextEncoder>()));
  levels_.push_back(min_level);
  return *this;
}

errpp::Expected<Logger, errpp::Error> Builder::Build() {
  if (appenders_.empty()) {
    return errpp::unexpected(errpp::Error(
        kBuildFailed, errpp::Kind::kInvalidArgument, "至少启用一个输出通道"));
  }
  for (const auto& appender : appenders_) {
    if (appender == nullptr) {
      return errpp::unexpected(errpp::Error(
          kBuildFailed, errpp::Kind::kUnavailable, "文件通道初始化失败"));
    }
  }

  auto core = std::make_shared<detail::Core>();
  for (std::size_t i = 0; i < appenders_.size(); ++i) {
    detail::Channel channel;
    channel.encoder = encoders_[i];
    channel.appender = std::move(appenders_[i]);
    channel.min_level = levels_[i];
    core->channels.push_back(std::move(channel));
  }
  core->min_level.store(static_cast<int>(LowestLevel(levels_)),
                        std::memory_order_relaxed);
  core->sampler.SetMax(sampling_);
  core->redacted_keys = redacted_;
  core->include_caller = caller_;

  Logger logger;
  logger.core_ = std::move(core);
  logger.category_ = category_;
  return logger;
}

}  // namespace logpp
