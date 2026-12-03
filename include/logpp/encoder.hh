// 编码器接口。
//
// 契约：把 Entry 追加到 Buffer 末尾（含换行），不改动 Entry，不做 IO。
// 实现必须无异常、无堆分配（超出 Buffer 内联容量时的扩容由 Buffer 负责）。

#ifndef LOGPP_INCLUDE_LOGPP_ENCODER_HH_
#define LOGPP_INCLUDE_LOGPP_ENCODER_HH_

#include "logpp/buffer.hh"
#include "logpp/entry.hh"

namespace logpp {

class Encoder {
 public:
  virtual ~Encoder() = default;
  virtual void Encode(Buffer& out, const Entry& entry) const = 0;
};

}  // namespace logpp

#endif  // LOGPP_INCLUDE_LOGPP_ENCODER_HH_
