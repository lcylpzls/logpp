#include <gtest/gtest.h>

#include <string>

#include "logpp/field.hh"

TEST(Field, HoldsCommonTypes) {
  logpp::Field s{"k", std::string_view("v")};
  logpp::Field i{"k", std::int64_t{42}};
  logpp::Field d{"k", 1.5};
  logpp::Field b{"k", true};
  EXPECT_TRUE(s.IsString());
  EXPECT_FALSE(i.IsString());
  EXPECT_TRUE(std::holds_alternative<std::int64_t>(i.value));
  EXPECT_TRUE(std::holds_alternative<double>(d.value));
  EXPECT_TRUE(std::holds_alternative<bool>(b.value));
}

TEST(FieldGroup, InlineCapacityHoldsEight) {
  logpp::FieldGroup group;
  for (int i = 0; i < 8; ++i) {
    group.Add(logpp::Field{"k", std::int64_t{i}});
  }
  EXPECT_EQ(group.Size(), std::size_t{8});
  EXPECT_EQ(std::get<std::int64_t>(group.At(7).value), 7);
}

TEST(FieldGroup, OverflowKeepsOrder) {
  logpp::FieldGroup group;
  for (int i = 0; i < 12; ++i) {
    group.Add(logpp::Field{"k", std::int64_t{i}});
  }
  ASSERT_EQ(group.Size(), std::size_t{12});
  for (int i = 0; i < 12; ++i) {
    EXPECT_EQ(std::get<std::int64_t>(group.At(static_cast<std::size_t>(i)).value),
              i);
  }
}

TEST(FieldGroup, IteratesAcrossInlineAndOverflow) {
  logpp::FieldGroup group;
  for (int i = 0; i < 10; ++i) {
    group.Add(logpp::Field{"k", std::int64_t{i}});
  }
  std::int64_t expected = 0;
  for (const logpp::Field& field : group) {
    EXPECT_EQ(std::get<std::int64_t>(field.value), expected);
    ++expected;
  }
  EXPECT_EQ(expected, 10);
}

TEST(FieldGroup, InitializerList) {
  logpp::FieldGroup group{logpp::Field{"a", std::int64_t{1}},
                          logpp::Field{"b", std::string_view("x")}};
  EXPECT_EQ(group.Size(), std::size_t{2});
  EXPECT_EQ(group.At(0).key, std::string_view("a"));
}
