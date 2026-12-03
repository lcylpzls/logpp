#include "logpp/field.hh"

namespace logpp {

FieldGroup::FieldGroup(std::initializer_list<Field> fields) {
  for (const Field& field : fields) Add(field);
}

void FieldGroup::Add(const Field& field) {
  if (overflow_.empty() && inline_size_ < kInlineCapacity) {
    inline_[inline_size_++] = field;
    return;
  }
  // 一旦进入溢出区，后续字段也放这里，保持「内联在前、溢出在后」的顺序。
  if (overflow_.empty()) overflow_.reserve(8);
  overflow_.push_back(field);
}

const Field& FieldGroup::At(std::size_t index) const noexcept {
  if (index < inline_size_) return inline_[index];
  return overflow_[index - inline_size_];
}

}  // namespace logpp
