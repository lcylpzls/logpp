// 结构化字段：内联 8 槽的零分配容器。
//
// 设计取舍：
//   * 用 std::variant 而不是手写 union：类型安全，std::visit 编译期展开，
//     每个 Field 约 40 字节，8 个字段 320 字节——在 Entry 里可以接受。
//   * 键和字符串值都是 string_view，调用方保证生命周期覆盖本次调用；
//     日志是同步消费的，不需要深拷贝。
//   * 超过 8 个字段才退化为堆分配（vector），这是罕见的调试场景。

#ifndef LOGPP_INCLUDE_LOGPP_FIELD_HH_
#define LOGPP_INCLUDE_LOGPP_FIELD_HH_

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <variant>
#include <vector>

namespace logpp {

/// 字段值的允许类型集合。
using FieldValue =
    std::variant<std::string_view, std::int64_t, std::uint64_t, double,
                 bool>;

/// 一个结构化字段。
struct Field {
  std::string_view key;
  FieldValue value;

  // 内联数组需要默认构造；默认值是一个空键的空字符串字段。
  Field() = default;
  Field(std::string_view k, std::string_view v) : key(k), value(v) {}
  Field(std::string_view k, const char* v) : key(k), value(std::string_view(v)) {}
  Field(std::string_view k, std::int64_t v) : key(k), value(v) {}
  Field(std::string_view k, std::uint64_t v) : key(k), value(v) {}
  Field(std::string_view k, int v) : key(k), value(static_cast<std::int64_t>(v)) {}
  Field(std::string_view k, unsigned int v)
      : key(k), value(static_cast<std::uint64_t>(v)) {}
  Field(std::string_view k, double v) : key(k), value(v) {}
  Field(std::string_view k, bool v) : key(k), value(v) {}

  [[nodiscard]] bool IsString() const {
    return std::holds_alternative<std::string_view>(value);
  }
};

/// 一组字段：前 8 个内联存放，超出部分才分配。
class FieldGroup {
 public:
  static constexpr std::size_t kInlineCapacity = 8;

  FieldGroup() = default;
  FieldGroup(std::initializer_list<Field> fields);

  /// 追加一个字段；超过内联容量时按需分配。
  void Add(const Field& field);

  [[nodiscard]] std::size_t Size() const noexcept {
    return inline_size_ + overflow_.size();
  }
  [[nodiscard]] bool Empty() const noexcept { return Size() == 0; }

  /// 取第 i 个字段，调用方保证 i < Size()。
  [[nodiscard]] const Field& At(std::size_t index) const noexcept;

  /// 内联区的直接访问：编码器的快路径用它避开逐元素分支与越界检查。
  /// 调用方必须先确认 `HasOverflow()` 为 false。
  [[nodiscard]] bool HasOverflow() const noexcept {
    return !overflow_.empty();
  }
  [[nodiscard]] const Field* InlineData() const noexcept {
    return inline_.data();
  }

  /// 遍历支持。
  class Iter;
  [[nodiscard]] Iter begin() const noexcept;
  [[nodiscard]] Iter end() const noexcept;

 private:
  std::array<Field, kInlineCapacity> inline_{};
  std::size_t inline_size_ = 0;
  std::vector<Field> overflow_;
};

/// 字段组迭代器：对调用方表现为连续序列。
class FieldGroup::Iter {
 public:
  Iter(const FieldGroup* group, std::size_t index) noexcept
      : group_(group), index_(index) {}

  [[nodiscard]] const Field& operator*() const noexcept {
    return group_->At(index_);
  }
  Iter& operator++() noexcept {
    ++index_;
    return *this;
  }
  [[nodiscard]] bool operator!=(const Iter& other) const noexcept {
    return index_ != other.index_;
  }

 private:
  const FieldGroup* group_ = nullptr;
  std::size_t index_ = 0;
};

inline FieldGroup::Iter FieldGroup::begin() const noexcept {
  return Iter(this, 0);
}

inline FieldGroup::Iter FieldGroup::end() const noexcept {
  return Iter(this, Size());
}

}  // namespace logpp

#endif  // LOGPP_INCLUDE_LOGPP_FIELD_HH_
