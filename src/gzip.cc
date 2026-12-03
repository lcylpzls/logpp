#include "logpp/gzip.hh"

#include <algorithm>
#include <array>
#include <cstring>

namespace logpp {

namespace {

// ---------------------------------------------------------------------------
// CRC32
// ---------------------------------------------------------------------------

struct CrcTable {
  std::array<std::uint32_t, 256> values{};
  constexpr CrcTable() {
    for (std::uint32_t i = 0; i < 256; ++i) {
      std::uint32_t c = i;
      for (int k = 0; k < 8; ++k) {
        c = (c & 1U) != 0U ? 0xEDB88320U ^ (c >> 1) : (c >> 1);
      }
      values[i] = c;
    }
  }
};

constexpr CrcTable kCrcTable{};

// ---------------------------------------------------------------------------
// 位写入器：DEFLATE 是 LSB-first
// ---------------------------------------------------------------------------

class BitWriter {
 public:
  explicit BitWriter(std::vector<char>& out) : out_(out) {}

  void Put(std::uint32_t value, int bits) {
    buffer_ |= value << count_;
    count_ += bits;
    while (count_ >= 8) {
      out_.push_back(static_cast<char>(buffer_ & 0xFFU));
      buffer_ >>= 8;
      count_ -= 8;
    }
  }

  /// 写 Huffman 码：DEFLATE 里码字是「高位在前」的位串，但整体仍是 LSB-first
  /// 字节序，所以要按位反转后写入。
  void PutCode(std::uint32_t code, int bits) {
    std::uint32_t reversed = 0;
    for (int i = 0; i < bits; ++i) {
      reversed = (reversed << 1) | ((code >> i) & 1U);
    }
    Put(reversed, bits);
  }

  void Flush() {
    if (count_ > 0) {
      out_.push_back(static_cast<char>(buffer_ & 0xFFU));
      buffer_ = 0;
      count_ = 0;
    }
  }

 private:
  std::vector<char>& out_;
  std::uint32_t buffer_ = 0;
  int count_ = 0;
};

// 固定 Huffman 表的码字与位长（RFC 1951 §3.2.6）。
struct Code {
  std::uint32_t bits;
  int length;
};

constexpr Code LiteralCode(int symbol) {
  if (symbol <= 143) return {0x30U + static_cast<std::uint32_t>(symbol), 8};
  if (symbol <= 255) return {0x190U + static_cast<std::uint32_t>(symbol - 144), 9};
  if (symbol <= 279) return {static_cast<std::uint32_t>(symbol - 256), 7};
  return {0xC0U + static_cast<std::uint32_t>(symbol - 280), 8};
}

// 长度码表：base 与额外位数（RFC 1951 §3.2.5）。
struct LenEntry {
  int code;
  int base;
  int extra;
};

constexpr LenEntry kLengths[] = {
    {257, 3, 0},   {258, 4, 0},   {259, 5, 0},   {260, 6, 0},
    {261, 7, 0},   {262, 8, 0},   {263, 9, 0},   {264, 10, 0},
    {265, 11, 1},  {266, 13, 1},  {267, 15, 1},  {268, 17, 1},
    {269, 19, 2},  {270, 23, 2},  {271, 27, 2},  {272, 31, 2},
    {273, 35, 3},  {274, 43, 3},  {275, 51, 3},  {276, 59, 3},
    {277, 67, 4},  {278, 83, 4},  {279, 99, 4},  {280, 115, 4},
    {281, 131, 5}, {282, 163, 5}, {283, 195, 5}, {284, 227, 5},
    {285, 258, 0},
};

constexpr int kDistBase[] = {
    1,   2,   3,   4,   5,   7,    9,    13,   17,   25,
    33,  49,  65,  97,  129, 193,  257,  385,  513,  769,
    1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577,
};

constexpr int kDistExtra[] = {
    0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
    6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13,
};

void WriteLength(BitWriter& writer, int length) {
  for (const LenEntry& entry : kLengths) {
    if (length <= entry.base + ((1 << entry.extra) - 1)) {
      const Code code = LiteralCode(entry.code);
      writer.PutCode(code.bits, code.length);
      if (entry.extra > 0) {
        writer.Put(static_cast<std::uint32_t>(length - entry.base), entry.extra);
      }
      return;
    }
  }
}

void WriteDistance(BitWriter& writer, int distance) {
  for (int i = 29; i >= 0; --i) {
    if (distance >= kDistBase[i]) {
      // 距离码固定 5 位，同样是反序写入。
      writer.PutCode(static_cast<std::uint32_t>(i), 5);
      if (kDistExtra[i] > 0) {
        writer.Put(static_cast<std::uint32_t>(distance - kDistBase[i]),
                   kDistExtra[i]);
      }
      return;
    }
  }
}

constexpr int kWindowSize = 32768;
constexpr int kMinMatch = 3;
constexpr int kMaxMatch = 258;
constexpr int kHashBits = 15;
constexpr int kHashSize = 1 << kHashBits;
constexpr int kMaxChain = 32;

std::uint32_t Hash3(const char* p) {
  const auto a = static_cast<std::uint32_t>(static_cast<unsigned char>(p[0]));
  const auto b = static_cast<std::uint32_t>(static_cast<unsigned char>(p[1]));
  const auto c = static_cast<std::uint32_t>(static_cast<unsigned char>(p[2]));
  return ((a << 16) ^ (b << 8) ^ c) * 2654435761U >> (32 - kHashBits);
}

}  // namespace

std::uint32_t Crc32(std::string_view data) noexcept {
  std::uint32_t crc = 0xFFFFFFFFU;
  for (const char ch : data) {
    crc = kCrcTable.values[(crc ^ static_cast<unsigned char>(ch)) & 0xFFU] ^
          (crc >> 8);
  }
  return crc ^ 0xFFFFFFFFU;
}

bool GzipCompress(std::string_view src, std::vector<char>& out) {
  out.clear();
  out.reserve(src.size() / 2 + 64);

  // gzip 头：magic、CM=8、FLG=0、MTIME=0、XFL=0、OS=255（未知）
  const unsigned char header[10] = {0x1F, 0x8B, 8, 0, 0, 0, 0, 0, 0, 0xFF};
  for (const unsigned char byte : header) out.push_back(static_cast<char>(byte));

  BitWriter writer(out);
  // 单个 block：BFINAL=1、BTYPE=01（固定 Huffman）
  writer.Put(1, 1);
  writer.Put(1, 2);

  std::vector<int> head(static_cast<std::size_t>(kHashSize), -1);
  std::vector<int> prev(src.size(), -1);

  std::size_t pos = 0;
  const std::size_t size = src.size();
  while (pos < size) {
    int best_len = 0;
    int best_dist = 0;
    if (pos + kMinMatch <= size) {
      const std::uint32_t hash = Hash3(src.data() + pos);
      int candidate = head[hash];
      int chain = 0;
      while (candidate >= 0 && chain < kMaxChain &&
             static_cast<std::size_t>(candidate) < pos) {
        const int dist = static_cast<int>(pos) - candidate;
        if (dist > kWindowSize) break;
        int length = 0;
        const int limit =
            static_cast<int>(std::min<std::size_t>(size - pos, kMaxMatch));
        while (length < limit &&
               src[static_cast<std::size_t>(candidate) + length] ==
                   src[pos + length]) {
          ++length;
        }
        if (length > best_len) {
          best_len = length;
          best_dist = dist;
          if (length == kMaxMatch) break;
        }
        candidate = prev[static_cast<std::size_t>(candidate)];
        ++chain;
      }
      prev[pos] = head[hash];
      head[hash] = static_cast<int>(pos);
    }

    if (best_len >= kMinMatch) {
      WriteLength(writer, best_len);
      WriteDistance(writer, best_dist);
      // 匹配区间内的位置也要进哈希表，否则后续匹配质量下降。
      for (int i = 1; i < best_len; ++i) {
        const std::size_t at = pos + static_cast<std::size_t>(i);
        if (at + kMinMatch <= size) {
          const std::uint32_t hash = Hash3(src.data() + at);
          prev[at] = head[hash];
          head[hash] = static_cast<int>(at);
        }
      }
      pos += static_cast<std::size_t>(best_len);
    } else {
      const Code code = LiteralCode(static_cast<int>(
          static_cast<unsigned char>(src[pos])));
      writer.PutCode(code.bits, code.length);
      ++pos;
    }
  }

  // 结束符 256
  const Code end = LiteralCode(256);
  writer.PutCode(end.bits, end.length);
  writer.Flush();

  // CRC32 与 ISIZE（小端）
  const std::uint32_t crc = Crc32(src);
  const std::uint32_t isize = static_cast<std::uint32_t>(src.size());
  for (int i = 0; i < 4; ++i) {
    out.push_back(static_cast<char>((crc >> (8 * i)) & 0xFFU));
  }
  for (int i = 0; i < 4; ++i) {
    out.push_back(static_cast<char>((isize >> (8 * i)) & 0xFFU));
  }
  return true;
}

}  // namespace logpp
