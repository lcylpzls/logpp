# log++

[![CI](https://github.com/lcylpzls/logpp/actions/workflows/ci.yml/badge.svg)](https://github.com/lcylpzls/logpp/actions/workflows/ci.yml)

跨平台（Linux / Windows）的 C++20 / C++23 结构化日志库。以 [logx](https://github.com/lcylpzls/logx) 的能力基线为底稿，按 C++ 的语言设施重新实现。

> **状态：v0.1 已实现。** 编码器、输出通道、文件管理、异步写入、Builder/Logger、采样/脱敏/指标均已完成。
> 过程材料（logx 调研、对齐表、测试方案）在 `docs/`，不纳入版本库；
> 已生效的契约以本文与代码注释为准。

## 快速开始

```cpp
#include "logpp/builder.hh"

auto logger = logpp::Builder{}
                  .WithCaller()
                  .WithCategory("api")
                  .WithRedact({"password"})
                  .Console(logpp::Level::kInfo)
                  .File(logpp::FileOptions{.dir = "logs", .name = "app.log"},
                        logpp::Level::kInfo)
                  .Build();
if (!logger) { /* logger.error() 是 errpp::Error */ }

logger->Write(logpp::Level::kInfo, "服务启动",
              logpp::FieldGroup{logpp::Field{"port", std::int64_t{8080}}});
```

输出：

```
2026-12-03 18:06:30.254 INFO   [api] app.cc:42  服务启动  {port=8080}
```

---

## 定位

本项目采用「场景驱动」路线：logx 提供能力底稿与设计参照，最终接口以 C++ 使用者的需求为准——
允许裁剪 logx 中依赖 Go 运行时特性的部分，也允许增补 C++ 独有能力。

三条设计主线：

1. **接口与实现解耦**：编码器（Encoder）与输出通道（Appender）可插拔，通道级别独立控制。
2. **默认静默**：所有通道与级别默认关闭，必须显式开启，避免隐式开销。
3. **调用路径不做堆分配**：以线程局部固定缓冲与栈上字段槽为目标，具体指标待 D2 定稿。

库内部约定「绝不抛异常、绝不终止进程」；`Fatal` 一类的强制退出语义需要显式调用。

## 语言基线

**C++20 与 C++23 都支持**，同一份源码，按语言特性自动选择实现：

| 能力 | C++23 | C++20 |
| --- | --- | --- |
| 错误返回 | `std::expected`（经 `errpp::Expected` 别名） | err++ 库内的等价实现 |
| 数值格式化 | `std::to_chars` | 同左（C++17 已有） |
| 调用者位置 | `std::source_location` | 同左（C++20 已有） |
| 线程 | `std::jthread` | 同左（C++20 已有） |

检测用标准特性宏（`__cpp_lib_expected` 等），不用编译器版本号判断。
**C++20 下不启用 C++23 专属写法，C++23 下不退回 C++20 的降级路径**——两套实现各自干净，不互相污染。

日志格式化不走 `std::format`：热路径需要把时间、级别、字段直接拼进预分配缓冲，
`std::format` 的返回值会多一次分配。数值转字符串用 `std::to_chars`，不分配。

## 目标与验收

| 编号 | 目标 | 验收方式 |
| --- | --- | --- |
| G1 | 功能覆盖 logx 的全部能力（语言绑定的除外） | 对齐表逐项确认，无静默丢弃 |
| G2 | 极致性能：启用路径零堆分配，禁用路径接近零开销 | 基准给出 ns/op 与 alloc/op（见「性能」） |
| G3 | Windows + Linux 双平台；**C++20 与 C++23 双基线** | CI 在两种标准下各跑一遍 |
| G4 | 日志文件**独占写、允许并发读** | 跨进程读写测试 |
| G5 | 无异常、不终止进程（显式 `Fatal` 除外） | 测试与代码审查 |

## 文件共享契约（G4）

日志文件必须能被其它进程同时读取——`tail -f`、采集器、运维工具都依赖这一点。

| 平台 | 打开方式 |
| --- | --- |
| Windows | `CreateFileW`，共享模式 `FILE_SHARE_READ \| FILE_SHARE_WRITE \| FILE_SHARE_DELETE` |
| Linux | `open(..., O_WRONLY \| O_APPEND \| O_CREAT)`，不加任何锁 |

保证与不保证：

- **保证**：其它进程可同时读当前文件；轮转时读端仍持有旧文件的句柄。
- **不保证**：多进程同写同一文件的整行原子性（允许但会交错）。
- 独占写不靠强制锁实现，而是「只有一个实例应当写」的约定。

## 性能

同机对比（Windows，i7-12700KF；Go 1.27 的 logx 与本库用同一份日志内容：时间 + 级别 + 消息 + 3 字段）：

| 场景 | Go logx | log++（MinGW GCC 16） | 相对 | log++（MSVC 19.44） | 相对 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 完整 Logger 路径（丢弃通道） | 107.3 ns | **97.3 ns** | 110% | **79.9 ns** | 134% |
| 文本编码（3 字段） | 31.1 ns | **27.5 ns** | 113% | **27.6 ns** | 113% |
| 文本编码（单条消息） | 18.6 ns | **13.8 ns** | 135% | **15.2 ns** | 122% |
| JSON 编码（3 字段） | 105.9 ns | **59.7 ns** | 177% | **99.4 ns** | 107% |
| 文件异步写入（3 字段） | 260.0 ns | **251.5 ns** | 103% | **138.2 ns** | 188% |
| 级别未启用 | 50.6 ns | **0.2 ns** | 25000% | **0.3 ns** | 16000% |

说明：

- 「相对」= Go 耗时 / log++ 耗时，大于 100% 表示更快。
- 本库「级别未启用」只是一次 relaxed 原子读 + 比较，没有 Go 的接口调度与采样器开销。
- 两条关键结论来自一次真实的可移植性修复：MSVC 不肯内联 `Buffer::Append`（带分支的大函数），
  导致每行十几次真实调用；加 `__forceinline` 后文本编码从 41.4 ns 降到 27.6 ns。
- 数字来自 `benchmarks/bench.cc` 与本机 `go test -bench`，**不作为对外承诺**。

## 质量门禁

CI（`.github/workflows/ci.yml`）每个提交都跑：

| 关卡 | 内容 | 结果 |
| --- | --- | --- |
| 构建矩阵 | linux-gcc / linux-clang / windows-msvc × C++20 / C++23 | 6/6 通过 |
| 消毒器 | ASan + UBSan + LeakSanitizer（Clang）、TSan（GCC） | 全部通过，无报告 |
| 安装消费 | 双平台安装三库后用 `find_package(logpp)` 构建并运行示例 | 通过 |

本地额外跑的静态分析（Linux，GCC 14.2 / Clang 19.1）：

| 工具 | 结果 |
| --- | --- |
| cppcheck（warning/performance/portability） | 无告警 |
| `clang++ --analyze` | 无告警 |
| `g++ -fanalyzer` | 6 条 `use of uninitialized value '<unknown>'`，集中在 `Logger` 拷贝处；`<unknown>` 与成员均有初始化（`inline_{}` / `inline_size_ = 0` / `shared_ptr` / `string`）不符，判为 GCC 分析器误报，已补拷贝用例覆盖 |

并发与内存契约（有对应测试或工具证据）：

| 项 | 结论 | 证据 |
| --- | --- | --- |
| 热路径无锁 | `Logger::Write` 全路径不加锁，只有异步文件通道的队列用 mutex + 条件变量 | `include/logpp/` 里只有 `file_appender.hh`、`sampler.hh`、`logger.hh` 出现同步原语；TSan 无报告 |
| 热路径零分配 | 级别判断、编码、字段归并、写出全程不分配 | `alloc_test`：替换全局 `operator new` 计数，1000 次写入 = 0 次分配 |
| 零拷贝 | 编码结果直接写在 `Buffer` 的内联区，通道拿到的是指向该区的 `string_view` | `ZeroCopy.BufferViewPointsIntoInlineStorage` 断言视图指针等于缓冲起始地址 |
| 背压而非丢弃 | 异步队列满时写入方阻塞等待空槽 | `AsyncBackpressureKeepsAllLines`：4 槽队列写 200 行，全部落盘 |
| 关闭语义 | `Close()` 排空队列 + fsync + 关句柄，可重入 | `AsyncCloseDrainsPending`、`CloseIsIdempotent` |

## 与 logx 的关系

logx 的每项能力都要经过一次归类，不允许静默继承，也不允许静默丢弃。四栏归类如下：

| 归类 | 含义 | 示例 |
| --- | --- | --- |
| 对齐 | 语义保持一致，实现语言不同 | 七级级别；控制台/文件/自定义 writer 三类通道；文本与 JSON 双编码器；按大小与按天切割、软链、gzip、清理；同步与异步双写入模式 |
| 改造 | 目标一致，形态按 C++ 重写 | Builder 链式配置；`any` 字段改为类型擦除字段槽；`Lazy` 闭包改为惰性求值参数；调用者追踪改用 `std::source_location`；goroutine 异步改为专用后台线程 |
| 放弃 | 平台或语言无对应物 | Go 的 `error` 接口；Go 特有 panic 语义；Hook（C++ 无对应惯例）；`context.Context` |
| 增补 | C++ 独有，Go 版做不到 | 错误类型复用 err++；字段容器用 `std::variant` 类型安全存储 |

## 功能清单

| 层 | 实现 |
| --- | --- |
| 编码器 | `TextEncoder`（可选颜色）、`JsonEncoder`（单行、字段平铺） |
| 通道 | `ConsoleAppender`（Error 及以上走 stderr）、`FileAppender`、`WriterAppender`、`NullAppender` |
| 文件管理 | 按大小/按天轮转、软链接（无权限时降级为 `.current` 指针文件）、gzip 归档、按天数与数量清理 |
| 写入模式 | 同步 / 异步（槽位队列 + 批量落盘 + 队列满阻塞的背压） |
| 日志器 | `Builder` 链式配置、`Logger` 值语义句柄、`WithField` / `WithCategory` 派生 |
| 横切 | 按秒采样、字段脱敏、调用者位置、`writes`/`write_bytes`/`dropped` 指标 |
| 依赖 | 运行时仅依赖同族 err++（错误类型）；测试另外用 json++ 校验 JSON 输出 |

## 构建

本库依赖 [err++](https://github.com/lcylpzls/errpp)，需要先安装到前缀：

```sh
cmake -S errpp -B errpp/build -DCMAKE_BUILD_TYPE=Release -DERRPP_BUILD_TESTS=OFF \
      -DCMAKE_INSTALL_PREFIX=/path/to/prefix
cmake --build errpp/build && cmake --install errpp/build

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_PREFIX_PATH=/path/to/prefix
cmake --build build
ctest --test-dir build --output-on-failure
```

测试还需要 json++（仅测试用），同样装进同一前缀即可。
只想要库时加 `-DLOGPP_BUILD_TESTS=OFF -DLOGPP_BUILD_BENCH=OFF`。

下游使用：

```cmake
find_package(logpp REQUIRED)
target_link_libraries(app PRIVATE logpp::logpp)
```

`logppConfig.cmake` 会自动 `find_dependency(errpp)`，所以调用方只需要提供前缀。

## 非目标（明确不做）

- 不做日志采集与传输协议（不内置 syslog / OTLP 客户端），只提供 writer 扩展点。
- 不做分布式追踪上下文注入。
- 不做远程配置中心与配置热加载服务。
- 不兼容 log4cxx、spdlog 等既有 C++ 日志库的 API。
- 不支持 C++17 及更早标准。C++20 与 C++23 都是支持目标，见「语言基线」。
- v0.x 阶段不承诺 ABI 稳定。

## 平台与工具链

| 目标 | 编译器 | 状态 |
| --- | --- | --- |
| Windows x86_64 | MSVC 19.4x（VS2022 17.14） | 目标平台，最低版本待 D4 定稿 |
| Windows x86_64 | MinGW-w64 GCC / Clang | 目标平台，最低版本待 D4 定稿 |
| Linux x86_64 | GCC / Clang | 目标平台，最低版本待 D4 定稿 |

本机已具备的验证环境：MSVC 17.14.37906.3、GCC 16.2.0（MinGW-w64 UCRT）、Clang 23.1.5、CMake 4.4.4、Ninja 1.13.2。
「可用」仅指工具存在，不代表本库已在对应编译器上验证通过。

## 目录结构

```
log++/
├── AGENTS.md            # 项目规则（进版本库）
├── CHANGELOG.md         # 代码变更记录（进版本库）
├── README.md
├── .gitignore
├── docs/               # 设计文档与调研，不进版本库
├── include/logpp/      # 公共头文件
├── src/                # 实现
├── tests/              # 单元测试与集成测试
├── benchmarks/         # 基准测试
└── examples/           # 示例
```

## 推进方式：点 → 线 → 面

| 层级 | 含义 | 完成判据 |
| --- | --- | --- |
| 点 | 一个函数或方法 | 契约清晰（前置、后置、失败方式），有测试，无新增告警 |
| 线 | 一个 `.h` 与对应 `.cc` 组成的文件对 | 该文件对内的点全部完成；头文件可独立编译；有对应测试文件 |
| 面 | 整个库 | 所有线完成；目标编译器全部通过；基准与稳定性达标 |

推进顺序自底向上：基础设施（缓冲、时间、字段）→ 编码器 → 输出通道 → 引擎 → 构建器 → 扩展点。
每完成一条线即验证，不跨线攒改动。

## 文档

设计文档、调研记录与草稿放在 `docs/`，**该目录不纳入版本库**。
已生效的契约必须同时写进代码注释或本文，不能只存在于 `docs/`。

## 许可

待定。建议与家族保持一致，采用 MIT。

## 已定事项

| 编号 | 事项 | 结论 |
| --- | --- | --- |
| D1 | 与 logx 的关系 | **能力底稿 + 场景驱动**：逐项归类为对齐/改造/放弃/增补，不静默继承 |
| D2 | 性能契约 | **启用路径零堆分配是硬指标**；禁用路径 < 5 ns/op 为目标值 |
| D3 | 交付形态 | **静态库** `logpp` + 公开头 `include/logpp/*.hh`，带 `install()` 与 `find_package(logpp)` |
| D4 | 编译器基线 | MSVC 19.4x、GCC 14+、Clang 19+；**C++20 与 C++23 双基线**：有 `std::expected` 就用它，没有用自带的等价实现 |
| D5 | 错误模型 | 无异常；构造失败返回 `errpp::Expected<Logger, errpp::Error>`，运行期 IO 错误走回调；**依赖 err++**（它已支持 C++20/23 双基线） |
| D6 | 公共 API | `LOGPP_*` 宏做级别裁剪 + `Logger` 值语义句柄；头文件后缀 `.hh` |
| D7 | 功能取舍 | 见 `docs/03-功能对齐表.md`；放弃 `Panic`、`WithContext`、标准库劫持 |
| D8 | 并发模型 | 每线程独立编码缓冲；异步文件写入用后台线程 + 有界队列，满时阻塞（背压） |
| D9 | 可观测性 | 原子计数 `Writes/WriteBytes/Rotations/Compressions/Cleanups` + 可选外部 sink；**不做 Hook** |
| D10 | 测试与基准 | GoogleTest（与 err++、json++ 同版本）+ 自研计时基准；TSan/ASan 进 CI |
| D11 | 文档与发布 | README 承载生效契约；`docs/` 为过程材料不进版本库；0.x 不承诺 ABI |

## 待确认

| 编号 | 问题 | 倾向 |
| --- | --- | --- |
| Q1 | gzip 是否需要零依赖自实现 | **已定**：内置 LZ77 + 固定 Huffman，不引入 zlib |
| Q2 | Windows 旧版 conhost 的颜色兼容 | **已定**：控制台通道可开颜色，落盘通道一律无色 |
| Q3 | 是否提供 `std::ostream` 适配器 | **不做**（需求方确认） |

## 参考文献

调研与设计的过程材料（不进版本库）：

| 文件 | 内容 |
| --- | --- |
| `docs/01-调研-logx.md` | logx 能力清单、默认值、性能数据、局限 |
| `docs/02-设计-log++-总览.md` | 分层结构、API 草案、文件共享与性能设计 |
| `docs/03-功能对齐表.md` | 逐项对齐/改造/放弃/增补 |
| `docs/04-测试与CI方案.md` | 测试分层、跨进程用例、CI 结构 |
