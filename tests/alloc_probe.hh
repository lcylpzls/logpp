// 分配计数器：替换全局 operator new，统计日志热路径是否发生堆分配。
//
// 只在专门的测试目标里启用（alloc_test），其它目标不定义 LOGPP_ALLOC_COUNTING。
// 消毒器下不启用：ASan/TSan 会替换同一组符号，重复定义会打架。

#ifndef LOGPP_TESTS_ALLOC_PROBE_HH_
#define LOGPP_TESTS_ALLOC_PROBE_HH_

#include <atomic>
#include <cstddef>

namespace logpp_test {

inline std::atomic<std::uint64_t> g_allocations{0};
inline std::atomic<std::uint64_t> g_bytes{0};

inline void ResetAllocations() {
  g_allocations.store(0, std::memory_order_relaxed);
  g_bytes.store(0, std::memory_order_relaxed);
}

}  // namespace logpp_test

#endif  // LOGPP_TESTS_ALLOC_PROBE_HH_
