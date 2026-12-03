#include "logpp/logger.hh"

#include <atomic>

#include "logpp/buffer.hh"

namespace logpp {

namespace {

// 每线程一块编码缓冲：稳态不再分配，也不需要在栈上放 8 KB。
Buffer& ThreadBuffer() {
  static thread_local Buffer buffer;
  return buffer;
}

/// 把绝对路径裁成「目录/文件」两级，和 logx 的 TrimmedPath 一致。
std::string_view TrimPath(std::string_view file) {
  const std::size_t last = file.find_last_of("/\\");
  if (last == std::string_view::npos) return file;
  const std::size_t prev = file.find_last_of("/\\", last - 1);
  return prev == std::string_view::npos ? file : file.substr(prev + 1);
}

bool IsRedacted(const detail::Core& core, std::string_view key) {
  for (const std::string& candidate : core.redacted_keys) {
    if (candidate == key) return true;
  }
  return false;
}

}  // namespace

bool Logger::Enabled(Level level) const noexcept {
  if (core_ == nullptr) return false;
  const auto min = static_cast<Level>(
      core_->min_level.load(std::memory_order_relaxed));
  return IsEnabled(min, level);
}

void Logger::Write(Level level, std::string_view message,
                   const FieldGroup& fields,
                   const std::source_location& loc) const {
  if (!Enabled(level)) return;

  detail::Core& core = *core_;
  if (!core.sampler.Allow()) {
    core.dropped.fetch_add(1, std::memory_order_relaxed);
    return;
  }

  // 归并「派生 logger 自带的字段」与「本次调用传入的字段」。
  FieldGroup merged;
  for (const Field& field : extra_fields_) merged.Add(field);
  for (const Field& field : fields) merged.Add(field);

  if (!core.redacted_keys.empty()) {
    FieldGroup redacted;
    for (const Field& field : merged) {
      if (IsRedacted(core, field.key)) {
        redacted.Add(Field{field.key, std::string_view("***")});
      } else {
        redacted.Add(field);
      }
    }
    merged = redacted;
  }

  Entry entry;
  entry.level = level;
  entry.message = message;
  entry.fields = merged;
  entry.category = category_;
  if (core.include_caller) {
    entry.caller_file = TrimPath(loc.file_name());
    entry.caller_line = loc.line();
  }

  Buffer& buffer = ThreadBuffer();
  for (detail::Channel& channel : core.channels) {
    if (!IsEnabled(channel.min_level, level)) continue;
    buffer.Clear();
    channel.encoder->Encode(buffer, entry);
    if (channel.appender->Write(level, buffer.View())) {
      core.writes.fetch_add(1, std::memory_order_relaxed);
      core.write_bytes.fetch_add(buffer.Size(), std::memory_order_relaxed);
    }
  }
}

void Logger::Flush() const {
  if (core_ == nullptr) return;
  for (detail::Channel& channel : core_->channels) channel.appender->Flush();
}

void Logger::Close() const {
  if (core_ == nullptr) return;
  for (detail::Channel& channel : core_->channels) channel.appender->Close();
}

Logger Logger::WithField(const Field& field) const {
  Logger copy = *this;
  copy.extra_fields_.Add(field);
  return copy;
}

Logger Logger::WithCategory(std::string_view category) const {
  Logger copy = *this;
  copy.category_.assign(category);
  return copy;
}

void Logger::SetLevel(Level level) const {
  if (core_ == nullptr) return;
  for (detail::Channel& channel : core_->channels) channel.min_level = level;
  core_->min_level.store(static_cast<int>(level), std::memory_order_relaxed);
}

void Logger::SetSampling(int max_per_second) const {
  if (core_ == nullptr) return;
  core_->sampler.SetMax(max_per_second);
}

Metrics Logger::SnapshotMetrics() const noexcept {
  Metrics metrics;
  if (core_ == nullptr) return metrics;
  metrics.writes = core_->writes.load(std::memory_order_relaxed);
  metrics.write_bytes = core_->write_bytes.load(std::memory_order_relaxed);
  metrics.dropped = core_->dropped.load(std::memory_order_relaxed);
  return metrics;
}

}  // namespace logpp
