// 编码缓冲：固定容量的栈上缓冲，溢出时才回退到堆。
//
// 日志编码是「先拼完整行、再一次性写出」，所以需要一块连续缓冲。
// 绝大多数行不超过 8 KB，固定内联缓冲覆盖稳态路径；超长消息才走堆。
//
// 为什么把热路径写在头文件里：Append 每行要调用十几次，跨翻译单元的
// 函数调用开销比 memcpy 本身还大。冷路径（溢出扩容、浮点格式化）留在 .cc。

#ifndef LOGPP_INCLUDE_LOGPP_BUFFER_HH_
#define LOGPP_INCLUDE_LOGPP_BUFFER_HH_

#include <charconv>
#include <cstddef>

// MSVC 的内联器对这种带分支的函数比较保守，实测不强制内联时
// 每次 Append 都是一次真实调用；GCC/Clang 会自动内联。
#if defined(_MSC_VER)
#define LOGPP_BUFFER_INLINE __forceinline
#else
#define LOGPP_BUFFER_INLINE inline __attribute__((always_inline))
#endif
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

namespace logpp {

class Buffer {
 public:
  static constexpr std::size_t kInlineCapacity = 8192;
  static constexpr std::size_t kSmallCopy = 8;

  Buffer() = default;
  Buffer(const Buffer&) = delete;
  Buffer& operator=(const Buffer&) = delete;

  [[nodiscard]] char* Data() noexcept {
    return overflow_.empty() ? inline_ : overflow_.data();
  }
  [[nodiscard]] const char* Data() const noexcept {
    return overflow_.empty() ? inline_ : overflow_.data();
  }
  [[nodiscard]] std::size_t Size() const noexcept {
    return overflow_.empty() ? size_ : overflow_.size();
  }
  [[nodiscard]] std::string_view View() const noexcept {
    return std::string_view(Data(), Size());
  }

  void Clear() noexcept {
    size_ = 0;
    overflow_.clear();
  }

  LOGPP_BUFFER_INLINE void Append(std::string_view text) {
    const std::size_t n = text.size();
    if (n <= kSmallCopy && size_ + kSmallCopy <= kInlineCapacity &&
        overflow_.empty()) {
      // 短串（<=8）：直接按长度分支，几条 mov 搞定。
      char* dst = inline_ + size_;
      const char* src = text.data();
      // 定长拷贝：每条分支都是常量长度，编译成几条 mov，不调用变长 memcpy。
      //
      // GCC 在强制内联之后会把「n 可能是 8」的死分支也保留下来，进而对
      // 5 字节字面量报 -Warray-bounds / -Wstringop-overread。这是误报：
      // 分支由 n 决定，n == 8 时源串必然有 8 字节。此处定点屏蔽这两个告警，
      // 范围仅限本函数，其它告警照常。
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Warray-bounds"
#pragma GCC diagnostic ignored "-Wstringop-overread"
#endif
      switch (n) {
        case 8: std::memcpy(dst, src, 8); break;
        case 7: std::memcpy(dst, src, 7); break;
        case 6: std::memcpy(dst, src, 6); break;
        case 5: std::memcpy(dst, src, 5); break;
        case 4: std::memcpy(dst, src, 4); break;
        case 3: std::memcpy(dst, src, 3); break;
        case 2: std::memcpy(dst, src, 2); break;
        case 1: dst[0] = src[0]; break;
        case 0: break;
      }
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif
      size_ += n;
      return;
    }

    if (n <= kInlineCapacity && size_ + n <= kInlineCapacity &&
        overflow_.empty()) {
      std::memcpy(inline_ + size_, text.data(), n);
      size_ += n;
      return;
    }
    AppendSlow(text);
  }

  LOGPP_BUFFER_INLINE void Append(char c) {
    if (size_ < kInlineCapacity && overflow_.empty()) {
      inline_[size_++] = c;
      return;
    }
    AppendSlow(std::string_view(&c, 1));
  }

  void Append(std::int64_t value) {
    char tmp[24];
    const auto result = std::to_chars(tmp, tmp + sizeof(tmp), value);
    Append(std::string_view(tmp, static_cast<std::size_t>(result.ptr - tmp)));
  }

  void Append(std::uint64_t value) {
    char tmp[24];
    const auto result = std::to_chars(tmp, tmp + sizeof(tmp), value);
    Append(std::string_view(tmp, static_cast<std::size_t>(result.ptr - tmp)));
  }

  /// 浮点格式化较慢且不常用，放在 .cc 里，避免拖累内联热点。
  void Append(double value);

 private:
  void AppendSlow(std::string_view text);

  char inline_[kInlineCapacity]{};
  std::size_t size_ = 0;
  std::string overflow_;
};

}  // namespace logpp

#endif  // LOGPP_INCLUDE_LOGPP_BUFFER_HH_
