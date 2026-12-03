#include "logpp/console_appender.hh"

namespace logpp {

bool ConsoleAppender::Write(Level level, std::string_view line) {
  std::FILE* target = (level >= Level::kError) ? err_ : out_;
  const std::size_t written =
      std::fwrite(line.data(), 1, line.size(), target);
  return written == line.size();
}

void ConsoleAppender::Flush() {
  std::fflush(out_);
  std::fflush(err_);
}

}  // namespace logpp
