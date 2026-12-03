#include <gtest/gtest.h>

#include <string>

#include "jsonpp.hh"
#include "logpp/entry.hh"
#include "logpp/json_encoder.hh"

namespace {

std::string Encode(const logpp::Entry& entry) {
  logpp::JsonEncoder encoder;
  logpp::Buffer buffer;
  encoder.Encode(buffer, entry);
  return std::string(buffer.View());
}

// 用 json++ 当裁判：输出必须是合法 JSON，且字段可逐项核对。
jsonpp::Document ParseOrDie(const std::string& text) {
  auto doc = jsonpp::Parse(text);
  EXPECT_TRUE(doc.has_value()) << text;
  return doc.has_value() ? std::move(*doc) : jsonpp::Document{};
}

}  // namespace

TEST(JsonEncoder, BasicShape) {
  logpp::Entry entry;
  entry.level = logpp::Level::kInfo;
  entry.message = "hello";
  const std::string line = Encode(entry);

  auto doc = ParseOrDie(line);
  ASSERT_TRUE(doc.valid());
  EXPECT_EQ(doc.Root()["level"].AsString(), std::string_view("info"));
  EXPECT_EQ(doc.Root()["message"].AsString(), std::string_view("hello"));
  EXPECT_EQ(doc.Root()["time"].AsString().size(), std::size_t{23});
}

TEST(JsonEncoder, FieldsAreFlattened) {
  logpp::Entry entry;
  entry.level = logpp::Level::kError;
  entry.message = "boom";
  entry.fields.Add(logpp::Field{"code", std::int64_t{500}});
  entry.fields.Add(logpp::Field{"ok", false});
  entry.fields.Add(logpp::Field{"ratio", 0.5});

  auto doc = ParseOrDie(Encode(entry));
  EXPECT_EQ(doc.Root()["code"].AsInt(), 500);
  EXPECT_EQ(doc.Root()["ok"].AsBool(), false);
  EXPECT_DOUBLE_EQ(doc.Root()["ratio"].AsDouble(), 0.5);
}

TEST(JsonEncoder, EscapesControlAndQuotes) {
  logpp::Entry entry;
  entry.message = "line1\nline2\t\"quoted\" back\\slash";
  auto doc = ParseOrDie(Encode(entry));
  EXPECT_EQ(doc.Root()["message"].AsString(),
            std::string_view("line1\nline2\t\"quoted\" back\\slash"));
}

TEST(JsonEncoder, EscapeTableCoversControlChars) {
  std::string control;
  for (int i = 0; i < 0x20; ++i) control.push_back(static_cast<char>(i));
  logpp::Entry entry;
  entry.message = control;
  auto doc = ParseOrDie(Encode(entry));
  EXPECT_EQ(doc.Root()["message"].AsString().size(), control.size());
  EXPECT_EQ(doc.Root()["message"].AsString(), std::string_view(control));
}

TEST(JsonEncoder, CategoryAndCallerAreOptional) {
  logpp::Entry entry;
  entry.message = "m";
  auto without = ParseOrDie(Encode(entry));
  EXPECT_FALSE(without.Root()["category"].IsValid());
  EXPECT_FALSE(without.Root()["caller"].IsValid());

  entry.category = "db";
  entry.caller_file = "a/b.cc";
  entry.caller_line = 7;
  auto with = ParseOrDie(Encode(entry));
  EXPECT_EQ(with.Root()["category"].AsString(), std::string_view("db"));
  EXPECT_EQ(with.Root()["caller"].AsString(), std::string_view("a/b.cc:7"));
}

TEST(JsonEncoder, Utf8PassesThrough) {
  logpp::Entry entry;
  entry.message = "中文 😀";
  auto doc = ParseOrDie(Encode(entry));
  EXPECT_EQ(doc.Root()["message"].AsString(), std::string_view("中文 😀"));
}
