// 文本编码器：人类可读的单行格式。
//
// 格式与 logx 的 TextEncoder 逐字符一致：
//   YYYY-MM-DD HH:MM:SS.mmm LEVEL  [category] caller:line  message  {k=v, ...}
//
// 分隔规则：时间后一个空格；级别名 5 字符宽后两个空格；分类非空才输出
// `[cat] `；调用者非空才输出 `file:line  `；字段非空才输出 `  {..}`。
//
// 为什么实现放在头文件里：编码是每行必经的热路径，跨翻译单元的调用
// 开销实测比编码本身还大（见 benchmarks/）。冷逻辑没有。

#ifndef LOGPP_INCLUDE_LOGPP_TEXT_ENCODER_HH_
#define LOGPP_INCLUDE_LOGPP_TEXT_ENCODER_HH_

#include <string_view>
#include <type_traits>
#include <variant>

#include "logpp/encoder.hh"
#include "logpp/time_cache.hh"

// 强制内联：MSVC 默认不会为这种大函数做内联决策，实测差异可达 8 ns/行。
#if defined(_MSC_VER)
#define LOGPP_FORCEINLINE __forceinline
#else
#define LOGPP_FORCEINLINE inline __attribute__((always_inline))
#endif

namespace logpp {

namespace detail {

inline std::string_view LevelColor(Level level) {
  switch (level) {
    case Level::kDebug: return "\x1b[36m";
    case Level::kInfo: return "\x1b[32m";
    case Level::kWarn: return "\x1b[33m";
    case Level::kError: return "\x1b[31m";
    case Level::kFatal: return "\x1b[35m";
    default: return {};
  }
}

LOGPP_FORCEINLINE void AppendFieldValue(Buffer& out, const FieldValue& value) {
  switch (value.index()) {
    case 0: out.Append(std::get<0>(value)); return;
    case 1: out.Append(std::get<1>(value)); return;
    case 2: out.Append(std::get<2>(value)); return;
    case 3: out.Append(std::get<3>(value)); return;
    default:
      out.Append(std::get<4>(value) ? std::string_view("true")
                                    : std::string_view("false"));
      return;
  }
}

}  // namespace detail

class TextEncoder final : public Encoder {
 public:
  explicit TextEncoder(bool color = false) : color_(color) {}

  // 非虚入口：供「已知具体类型」的调用点使用，避开虚调用。
  LOGPP_FORCEINLINE void EncodeStatic(Buffer& out, const Entry& entry) const {
    const TimestampText timestamp = CachedTimestamp();
    out.Append(std::string_view(timestamp.c_str(), timestamp.size()));
    out.Append(' ');

    if (color_) out.Append(detail::LevelColor(entry.level));
    out.Append(LevelName(entry.level));
    if (color_) out.Append(std::string_view("\x1b[0m"));
    out.Append(std::string_view("  "));

    if (!entry.category.empty()) {
      out.Append('[');
      out.Append(entry.category);
      out.Append(std::string_view("] "));
    }

    if (!entry.caller_file.empty()) {
      out.Append(entry.caller_file);
      out.Append(':');
      out.Append(entry.caller_line);
      out.Append(std::string_view("  "));
    }

    out.Append(entry.message);

    if (entry.fields.HasOverflow()) {
      EncodeFieldsSlow(out, entry.fields);
    } else {
      const std::size_t count = entry.fields.Size();
      if (count != 0) {
        out.Append(std::string_view("  {"));
        const Field* fields = entry.fields.InlineData();
        for (std::size_t i = 0; i < count; ++i) {
          if (i != 0) out.Append(std::string_view(", "));
          out.Append(fields[i].key);
          out.Append('=');
          detail::AppendFieldValue(out, fields[i].value);
        }
        out.Append('}');
      }
    }

    out.Append('\n');
  }

  void Encode(Buffer& out, const Entry& entry) const override {
    EncodeStatic(out, entry);
  }

 private:
  // 字段超过内联容量（罕见）时走通用路径。
  static void EncodeFieldsSlow(Buffer& out, const FieldGroup& fields) {
    const std::size_t count = fields.Size();
    if (count == 0) return;
    out.Append(std::string_view("  {"));
    for (std::size_t i = 0; i < count; ++i) {
      const Field& field = fields.At(i);
      if (i != 0) out.Append(std::string_view(", "));
      out.Append(field.key);
      out.Append('=');
      detail::AppendFieldValue(out, field.value);
    }
    out.Append('}');
  }

  bool color_ = false;
};

}  // namespace logpp

#endif  // LOGPP_INCLUDE_LOGPP_TEXT_ENCODER_HH_
