// JSON 编码器：单行、字段平铺到顶层。
//
// 输出形状与 logx 的 JSONEncoder 一致：
//   {"time":"...","level":"info","category":"db","caller":"a.cc:1",
//    "message":"...","k":v}
//
// 正确性策略：运行时只做「扫描 + 追加」，不建 DOM；转义规则由测试用 json++
// 回读校验（见 tests/json_encoder_test.cc），任何转义错误都会被测试抓住。

#ifndef LOGPP_INCLUDE_LOGPP_JSON_ENCODER_HH_
#define LOGPP_INCLUDE_LOGPP_JSON_ENCODER_HH_

#include "logpp/encoder.hh"

namespace logpp {

class JsonEncoder final : public Encoder {
 public:
  void Encode(Buffer& out, const Entry& entry) const override;
};

/// 把字符串按 JSON 规则转义后追加（含两端引号）。
/// 独立导出便于测试直接覆盖转义表。
void AppendJsonString(Buffer& out, std::string_view text);

}  // namespace logpp

#endif  // LOGPP_INCLUDE_LOGPP_JSON_ENCODER_HH_
