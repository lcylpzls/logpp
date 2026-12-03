// 运行指标：原子计数，热路径上用 relaxed 读写。

#ifndef LOGPP_INCLUDE_LOGPP_METRICS_HH_
#define LOGPP_INCLUDE_LOGPP_METRICS_HH_

#include <cstdint>

namespace logpp {

struct Metrics {
  std::uint64_t writes = 0;        ///< 成功写出的行数
  std::uint64_t write_bytes = 0;   ///< 写出的字节数
  std::uint64_t rotations = 0;     ///< 文件轮转次数
  std::uint64_t dropped = 0;       ///< 被采样器丢弃的行数
};

}  // namespace logpp

#endif  // LOGPP_INCLUDE_LOGPP_METRICS_HH_
