#include "logpp/json_encoder.hh"

#include <array>
#include <cstdio>

#include "logpp/time_cache.hh"

namespace logpp {

namespace {

// 需要转义的字符表：0 表示原样输出，否则是转义后的字符（'u' 表示走 \u00XX）。
// 对照 RFC 8259：" 和 \ 必须转义，0x00-0x1F 必须转义。
struct EscapeTable {
  std::array<char, 256> kind{};
  constexpr EscapeTable() {
    for (int i = 0; i < 0x20; ++i) kind[static_cast<std::size_t>(i)] = 'u';
    kind[static_cast<std::size_t>('"')] = '"';
    kind[static_cast<std::size_t>('\\')] = '\\';
    kind[static_cast<std::size_t>('\b')] = 'b';
    kind[static_cast<std::size_t>('\f')] = 'f';
    kind[static_cast<std::size_t>('\n')] = 'n';
    kind[static_cast<std::size_t>('\r')] = 'r';
    kind[static_cast<std::size_t>('\t')] = 't';
    // 上面四个已在 0x20 以下被标成 'u'，这里覆盖成短转义。
  }
};

constexpr EscapeTable kEscape{};

constexpr const char kHex[] = "0123456789abcdef";

std::string_view LevelJsonName(Level level) { return LevelNameLower(level); }

void AppendJsonFieldValue(Buffer& out, const FieldValue& value) {
  std::visit(
      [&out](auto&& v) {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, std::string_view>) {
          AppendJsonString(out, v);
        } else if constexpr (std::is_same_v<T, bool>) {
          out.Append(v ? std::string_view("true") : std::string_view("false"));
        } else if constexpr (std::is_same_v<T, double>) {
          out.Append(v);
        } else if constexpr (std::is_same_v<T, std::uint64_t>) {
          out.Append(v);
        } else {
          out.Append(static_cast<std::int64_t>(v));
        }
      },
      value);
}

}  // namespace

namespace {

/// 只做转义，不加两端引号（供 caller 这类「片段 + 数字」的场景复用）。
void EscapeInto(Buffer& out, std::string_view text) {
  std::size_t run_start = 0;
  for (std::size_t i = 0; i < text.size(); ++i) {
    const auto byte = static_cast<unsigned char>(text[i]);
    const char kind = kEscape.kind[byte];
    if (kind == 0) continue;
    // 先整段拷贝无需转义的连续区间，减少 Append 次数。
    if (i > run_start) out.Append(text.substr(run_start, i - run_start));
    out.Append('\\');
    if (kind == 'u') {
      out.Append('u');
      out.Append('0');
      out.Append('0');
      out.Append(kHex[(byte >> 4) & 0xF]);
      out.Append(kHex[byte & 0xF]);
    } else {
      out.Append(kind);
    }
    run_start = i + 1;
  }
  if (run_start < text.size()) out.Append(text.substr(run_start));
}

}  // namespace

void AppendJsonString(Buffer& out, std::string_view text) {
  out.Append('"');
  EscapeInto(out, text);
  out.Append('"');
}

void JsonEncoder::Encode(Buffer& out, const Entry& entry) const {
  const TimestampText timestamp = CachedTimestamp();

  out.Append(std::string_view("{\"time\":\""));
  out.Append(std::string_view(timestamp.c_str(), timestamp.size()));
  out.Append(std::string_view("\",\"level\":\""));
  out.Append(LevelJsonName(entry.level));
  out.Append('"');

  if (!entry.category.empty()) {
    out.Append(std::string_view(",\"category\":"));
    AppendJsonString(out, entry.category);
  }

  if (!entry.caller_file.empty()) {
    // 直接拼 "file:line"，避免为了转义再开一块缓冲。
    out.Append(std::string_view(",\"caller\":\""));
    EscapeInto(out, entry.caller_file);
    out.Append(':');
    out.Append(entry.caller_line);
    out.Append('"');
  }

  out.Append(std::string_view(",\"message\":"));
  AppendJsonString(out, entry.message);

  for (const Field& field : entry.fields) {
    out.Append(',');
    AppendJsonString(out, field.key);
    out.Append(':');
    AppendJsonFieldValue(out, field.value);
  }

  out.Append(std::string_view("}\n"));
}

}  // namespace logpp
