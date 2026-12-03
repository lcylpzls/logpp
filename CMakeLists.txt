cmake_minimum_required(VERSION 3.28)
project(logpp VERSION 0.1.0 LANGUAGES CXX)

# 语言基线：C++20 与 C++23 都支持。
set(LOGPP_CXX_STANDARD 23 CACHE STRING "C++ 标准版本（20 或 23）")
set(CMAKE_CXX_STANDARD ${LOGPP_CXX_STANDARD})
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

if(MSVC)
  add_compile_options(/utf-8)
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

find_package(errpp REQUIRED)

add_library(logpp STATIC
  src/level.cc
  src/field.cc
  src/buffer.cc
  src/time_cache.cc
  src/text_encoder.cc
  src/json_encoder.cc
  src/console_appender.cc
  src/file_appender.cc
  src/gzip.cc
  src/logger.cc
  src/builder.cc)
add_library(logpp::logpp ALIAS logpp)

target_include_directories(logpp PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(logpp PUBLIC errpp::errpp)

if(MSVC)
  target_compile_options(logpp PRIVATE /W4)
  target_compile_options(logpp INTERFACE /utf-8)
else()
  target_compile_options(logpp PRIVATE -Wall -Wextra)
endif()

option(LOGPP_BUILD_BENCH "构建基准" ON)
if(LOGPP_BUILD_BENCH)
  add_executable(logpp_bench benchmarks/bench.cc)
  target_link_libraries(logpp_bench PRIVATE logpp)
endif()

option(LOGPP_BUILD_TESTS "构建测试" ON)
if(LOGPP_BUILD_TESTS)
  enable_testing()

  include(FetchContent)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
  set(_logpp_gtest_local
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/googletest/googletest-1.15.2.tar.gz)
  if(EXISTS ${_logpp_gtest_local})
    FetchContent_Declare(googletest
      URL ${_logpp_gtest_local}
      URL_HASH
        SHA256=7B42B4D6ED48810C5362C265A17FAEBE90DC2373C885E5216439D37927F02926)
  else()
    message(STATUS "logpp: 未找到 vendored googletest，改为联网下载")
    FetchContent_Declare(googletest
      URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz)
  endif()
  FetchContent_MakeAvailable(googletest)

  find_package(Threads REQUIRED)

  set(LOGPP_TESTS level_test field_test buffer_test time_cache_test
    text_encoder_test json_encoder_test appender_test file_appender_test
    gzip_test logger_test alloc_test)
  foreach(_t ${LOGPP_TESTS})
    add_executable(${_t} tests/${_t}.cc)
    target_link_libraries(${_t} PRIVATE logpp GTest::gtest_main)
    add_test(NAME ${_t} COMMAND ${_t})
  endforeach()
  foreach(_t ${LOGPP_TESTS})
    target_link_libraries(${_t} PRIVATE Threads::Threads)
  endforeach()

  # JSON 编码器的测试用 json++ 当裁判（只测不跑，不进运行时依赖）。
  find_package(jsonpp REQUIRED)
  target_link_libraries(json_encoder_test PRIVATE jsonpp::jsonpp)

  # 分配计数只在 alloc_test 里启用：它替换全局 operator new，
  # 与消毒器的符号替换冲突，所以带 -fsanitize 的构建自动关闭。
  string(FIND "${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_DEBUG}" "-fsanitize" _logpp_sanitizer_pos)
  if(_logpp_sanitizer_pos EQUAL -1)
    target_compile_definitions(alloc_test PRIVATE LOGPP_ALLOC_COUNTING)
  else()
    message(STATUS "logpp: 消毒器构建，关闭分配计数测试")
  endif()
endif()

# 安装与包配置
install(TARGETS logpp
  EXPORT logppTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT logppTargets
  FILE logppTargets.cmake
  NAMESPACE logpp::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/logpp)
configure_package_config_file(
  ${CMAKE_CURRENT_SOURCE_DIR}/cmake/logppConfig.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/logppConfig.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/logpp)
write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/logppConfigVersion.cmake
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion)
install(FILES
  ${CMAKE_CURRENT_BINARY_DIR}/logppConfig.cmake
  ${CMAKE_CURRENT_BINARY_DIR}/logppConfigVersion.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/logpp)
