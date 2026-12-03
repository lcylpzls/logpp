// 一条日志的上下文。
//
// Entry 只做数据承载，不持有所有权：消息、分类、字段键值都是 string_view，
// 调用方保证它们在本次调用期间有效（同步编码 + 同步/异步拷贝到缓冲）。

#ifndef LOGPP_INCLUDE_LOGPP_ENTRY_HH_
#define LOGPP_INCLUDE_LOGPP_ENTRY_HH_

#include <cstdint>
#include <string_view>

#include "logpp/field.hh"
#include "logpp/level.hh"

namespace logpp {

struct Entry {
  Level level = Level::kInfo;
  std::string_view message;
  FieldGroup fields;
  std::string_view category;
  /// 调用者文件名（已裁剪为「目录/文件」两级），为空表示不输出。
  std::string_view caller_file;
  std::int64_t caller_line = 0;
};

}  // namespace logpp

#endif  // LOGPP_INCLUDE_LOGPP_ENTRY_HH_
