#include "logpp/buffer.hh"

#include <cstdio>

namespace logpp {

void Buffer::AppendSlow(std::string_view text) {
  if (overflow_.empty()) {
    // 首次溢出：整块搬到堆上，并预留一些余量避免反复扩容。
    overflow_.reserve((size_ + text.size()) * 2);
    overflow_.assign(inline_, size_);
    size_ = 0;
  }
  overflow_.append(text.data(), text.size());
}

void Buffer::Append(double value) {
  // 浮点用 snprintf：std::to_chars 的浮点重载在部分标准库上还不完整。
  char tmp[40];
  const int n = std::snprintf(tmp, sizeof(tmp), "%g", value);
  if (n > 0) Append(std::string_view(tmp, static_cast<std::size_t>(n)));
}

}  // namespace logpp
