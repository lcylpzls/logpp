// 内置 gzip 压缩：不引入 zlib，保持运行时零依赖。
//
// 实现范围：
//   * DEFLATE：LZ77（32 KB 窗口、贪心匹配）+ 固定 Huffman 编码
//   * gzip 容器：10 字节头 + deflate 数据 + CRC32 + ISIZE
// 不做：动态 Huffman、多线程压缩、解压（解压只给测试用）。
//
// 为什么不用 zlib：需求方要求内置（见 docs/03-功能对齐表 Q1）。
// 代价是压缩率略低于 zlib 的动态 Huffman，但日志归档场景够用。

#ifndef LOGPP_INCLUDE_LOGPP_GZIP_HH_
#define LOGPP_INCLUDE_LOGPP_GZIP_HH_

#include <cstdint>
#include <string_view>
#include <vector>

namespace logpp {

/// 把 src 压成 gzip 格式追加到 out。
/// @return 成功与否；out 在失败时内容未定义。
bool GzipCompress(std::string_view src, std::vector<char>& out);

/// CRC32（IEEE 802.3，gzip 用的那个）。测试与压缩都要用。
[[nodiscard]] std::uint32_t Crc32(std::string_view data) noexcept;

}  // namespace logpp

#endif  // LOGPP_INCLUDE_LOGPP_GZIP_HH_
