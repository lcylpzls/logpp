#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "logpp/builder.hh"
#include "logpp/logger.hh"

namespace {

// 用 Writer 通道捕获输出，便于断言。
struct Capture {
  std::string text;
  logpp::Logger logger;
};

Capture MakeCapturing() {
  Capture capture;
  std::string* sink = &capture.text;
  auto built = logpp::Builder{}
                   .Writer([sink](std::string_view line) { sink->append(line); },
                           logpp::Level::kDebug)
                   .Build();
  EXPECT_TRUE(built.has_value());
  if (built.has_value()) capture.logger = *built;
  return capture;
}

}  // namespace

TEST(Logger, DisabledLevelProducesNothing) {
  std::string text;
  auto built = logpp::Builder{}
                   .Writer([&text](std::string_view line) { text.append(line); },
                           logpp::Level::kInfo)
                   .Build();
  ASSERT_TRUE(built.has_value());
  built->Write(logpp::Level::kDebug, "hidden");
  EXPECT_EQ(text, std::string(""));
  built->Write(logpp::Level::kInfo, "visible");
  EXPECT_NE(text.find("visible"), std::string::npos);
}

TEST(Logger, WritesFieldsAndCategory) {
  std::string text;
  auto built = logpp::Builder{}
                   .WithCategory("db")
                   .Writer([&text](std::string_view line) { text.append(line); },
                           logpp::Level::kInfo)
                   .Build();
  ASSERT_TRUE(built.has_value());
  built->Write(logpp::Level::kInfo, "query",
               logpp::FieldGroup{logpp::Field{"ms", std::int64_t{12}}});
  EXPECT_NE(text.find("[db]"), std::string::npos);
  EXPECT_NE(text.find("query"), std::string::npos);
  EXPECT_NE(text.find("ms=12"), std::string::npos);
}

TEST(Logger, WithFieldPropagates) {
  std::string text;
  auto built = logpp::Builder{}
                   .Writer([&text](std::string_view line) { text.append(line); },
                           logpp::Level::kInfo)
                   .Build();
  ASSERT_TRUE(built.has_value());
  const logpp::Logger child =
      built->WithField(logpp::Field{"user", std::string_view("alice")});
  child.Write(logpp::Level::kInfo, "op");
  EXPECT_NE(text.find("user=alice"), std::string::npos);
}

TEST(Logger, RedactionReplacesValue) {
  std::string text;
  auto built = logpp::Builder{}
                   .WithRedact({"password", "token"})
                   .Writer([&text](std::string_view line) { text.append(line); },
                           logpp::Level::kInfo)
                   .Build();
  ASSERT_TRUE(built.has_value());
  built->Write(logpp::Level::kInfo, "login",
               logpp::FieldGroup{logpp::Field{"password", std::string_view("hunter2")},
                                 logpp::Field{"user", std::string_view("bob")}});
  EXPECT_EQ(text.find("hunter2"), std::string::npos);
  EXPECT_NE(text.find("password=***"), std::string::npos);
  EXPECT_NE(text.find("user=bob"), std::string::npos);
}

TEST(Logger, SamplingDropsBeyondLimit) {
  std::string text;
  auto built = logpp::Builder{}
                   .WithSampling(2)
                   .Writer([&text](std::string_view line) { text.append(line); },
                           logpp::Level::kInfo)
                   .Build();
  ASSERT_TRUE(built.has_value());
  for (int i = 0; i < 50; ++i) built->Write(logpp::Level::kInfo, "x");
  const auto metrics = built->SnapshotMetrics();
  EXPECT_LE(metrics.writes, 2u);
  EXPECT_GE(metrics.dropped, 40u);
  EXPECT_EQ(built->SnapshotMetrics().write_bytes, text.size());
}

TEST(Logger, CallerIsRecordedWhenEnabled) {
  std::string text;
  auto built = logpp::Builder{}
                   .WithCaller()
                   .Writer([&text](std::string_view line) { text.append(line); },
                           logpp::Level::kInfo)
                   .Build();
  ASSERT_TRUE(built.has_value());
  built->Write(logpp::Level::kInfo, "here");
  EXPECT_NE(text.find("logger_test.cc"), std::string::npos);
}

TEST(Logger, SetLevelChangesFiltering) {
  std::string text;
  auto built = logpp::Builder{}
                   .Writer([&text](std::string_view line) { text.append(line); },
                           logpp::Level::kError)
                   .Build();
  ASSERT_TRUE(built.has_value());
  built->Write(logpp::Level::kInfo, "hidden");
  EXPECT_TRUE(text.empty());
  built->SetLevel(logpp::Level::kDebug);
  built->Write(logpp::Level::kInfo, "visible");
  EXPECT_NE(text.find("visible"), std::string::npos);
}

TEST(Logger, CopyKeepsStateAndSharesCore) {
  std::string text;
  auto built = logpp::Builder{}
                   .WithCategory("db")
                   .Writer([&text](std::string_view line) { text.append(line); },
                           logpp::Level::kInfo)
                   .Build();
  ASSERT_TRUE(built.has_value());
  const logpp::Logger original =
      built->WithField(logpp::Field{"user", std::string_view("alice")});
  const logpp::Logger copy = original;  // 值语义拷贝（-fanalyzer 曾报可疑）

  copy.Write(logpp::Level::kInfo, "copied");
  EXPECT_NE(text.find("[db]"), std::string::npos);
  EXPECT_NE(text.find("user=alice"), std::string::npos);
  EXPECT_NE(text.find("copied"), std::string::npos);

  // 派生与拷贝共享同一个 Core：指标计数应累加。
  const auto metrics = copy.SnapshotMetrics();
  EXPECT_EQ(metrics.writes, 1u);
  EXPECT_EQ(original.SnapshotMetrics().writes, metrics.writes);
}

TEST(Builder, RequiresAtLeastOneChannel) {
  auto built = logpp::Builder{}.Build();
  EXPECT_FALSE(built.has_value());
}
