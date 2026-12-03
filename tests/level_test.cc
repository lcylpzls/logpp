#include <gtest/gtest.h>

#include "logpp/level.hh"

TEST(Level, NamesAreFiveCharsWide) {
  for (int i = 0; i < static_cast<int>(logpp::Level::kCount); ++i) {
    const auto level = static_cast<logpp::Level>(i);
    EXPECT_EQ(logpp::LevelName(level).size(), std::size_t{5}) << i;
  }
}

TEST(Level, OffDisablesEverything) {
  EXPECT_FALSE(logpp::IsEnabled(logpp::Level::kOff, logpp::Level::kFatal));
  EXPECT_FALSE(logpp::IsEnabled(logpp::Level::kOff, logpp::Level::kDebug));
}

TEST(Level, MinLevelGatesLowerLevels) {
  using logpp::Level;
  EXPECT_FALSE(logpp::IsEnabled(Level::kInfo, Level::kDebug));
  EXPECT_TRUE(logpp::IsEnabled(Level::kInfo, Level::kInfo));
  EXPECT_TRUE(logpp::IsEnabled(Level::kInfo, Level::kError));
  EXPECT_TRUE(logpp::IsEnabled(Level::kDebug, Level::kDebug));
}

TEST(Level, LowerNamesAreStable) {
  EXPECT_EQ(logpp::LevelNameLower(logpp::Level::kInfo), std::string_view("info"));
  EXPECT_EQ(logpp::LevelNameLower(logpp::Level::kError),
            std::string_view("error"));
}
