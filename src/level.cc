#include "logpp/level.hh"

namespace logpp {

// 编译期自检：级别数量与名称表必须同步。
static_assert(static_cast<int>(Level::kCount) == 6, "Level 数量与文档不一致");
static_assert(LevelName(Level::kInfo).size() == 5, "级别名必须是 5 字符宽");
static_assert(LevelName(Level::kError) == std::string_view("ERROR"));

}  // namespace logpp
