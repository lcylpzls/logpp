// 文件通道：独占写、允许并发读。
//
// 打开方式（G4 的核心）：
//   Windows  CreateFileW + FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE
//   POSIX    open(O_WRONLY|O_CREAT|O_APPEND|O_CLOEXEC)，不加任何锁
// 这样 `tail -f`、采集器、运维工具能在写入期间同时读同一个文件。
//
// 两种写入模式：
//   kSync   调用方线程直接写盘，返回即落盘（可靠，慢）
//   kAsync  行拷进槽位队列，后台线程批量写；队列满时阻塞形成背压
// 默认 kAsync，与 logx 一致。
//
// 轮转：写入前预判「当前大小 + 本行 > 上限」或「跨过自然天」，
// 满足则关闭句柄、按时间戳新建物理文件、更新软链接。单条日志绝不跨文件。
// 轮转只在写入方（同步模式是调用方，异步模式是后台线程）里发生，不需要额外加锁。

#ifndef LOGPP_INCLUDE_LOGPP_FILE_APPENDER_HH_
#define LOGPP_INCLUDE_LOGPP_FILE_APPENDER_HH_

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "errpp/error.hh"
#include "errpp/expected_type.hh"
#include "logpp/appender.hh"

namespace logpp {

enum class RotationMode { kSizeAndDay, kSizeOnly, kDayOnly };

enum class WriteMode { kSync, kAsync };

struct FileOptions {
  std::filesystem::path dir;
  std::string name = "app.log";
  std::uint64_t max_size_bytes = 100ull * 1024 * 1024;
  int max_age_days = 180;
  int max_backups = 100;
  int compress_after_days = 0;  // 0 = 不压缩
  RotationMode rotation = RotationMode::kSizeAndDay;
  WriteMode mode = WriteMode::kAsync;
  std::size_t queue_slots = 8192;      // 异步队列槽位数
  int flush_interval_ms = 1000;        // 异步定时刷盘周期
  std::size_t batch_bytes = 64 * 1024;  // 攒够这么多就写一次
};

class FileAppender final : public Appender {
 public:
  /// 打开（必要时创建）日志文件。失败返回带码的错误。
  ///
  /// 返回堆上的对象而不是值：FileAppender 带虚函数与平台句柄，
  /// 按值塞进 expected 在 GCC MinGW -O3 下会触发编译器 bug（析构时跳空指针）。
  [[nodiscard]] static errpp::Expected<std::unique_ptr<FileAppender>,
                                        errpp::Error>
  Open(FileOptions options);

  FileAppender(const FileAppender&) = delete;
  FileAppender& operator=(const FileAppender&) = delete;
  ~FileAppender() override;

  bool Write(Level level, std::string_view line) override;
  void Flush() override;
  void Close() override;

  [[nodiscard]] const std::filesystem::path& current_path() const noexcept {
    return current_path_;
  }
  [[nodiscard]] std::uint64_t rotations() const noexcept { return rotations_; }

  /// 执行归档维护：按 compress_after_days 压缩、按 max_age_days /
  /// max_backups 清理。轮转后自动调用；测试也可以直接调用。
  /// @return 本次压缩 + 删除的文件数。
  std::size_t Maintain();
  [[nodiscard]] std::uint64_t dropped() const noexcept { return dropped_; }

  // make_unique 需要访问构造器；对外的唯一入口仍然是 Open()。
  explicit FileAppender(FileOptions options);

 private:
  /// 启动后台写入线程（同步模式直接返回 true）。
  [[nodiscard]] bool Start();
  [[nodiscard]] bool OpenNew();
  void CloseHandle();
  [[nodiscard]] bool NeedRotate(std::size_t next_size) const;
  void UpdateSymlink() const;
  [[nodiscard]] std::string PhysicalName(
      std::chrono::system_clock::time_point now) const;

  /// 同步写一行（含轮转判断）。只在写入方线程调用。
  bool WriteDirect(std::string_view line);
  /// 后台线程主循环。
  void WorkerLoop(std::stop_token stop);
  /// 把有待写内容全部落盘并 fsync。调用方不能持有 mutex_。
  void WriteBatch(std::string& batch);
  /// 只做 fsync/FlushFileBuffers，不参与队列协议。
  void SyncHandle();

  FileOptions options_;
  std::filesystem::path current_path_;
  std::chrono::system_clock::time_point rotate_at_;
  std::uint64_t current_size_ = 0;
  std::uint64_t rotations_ = 0;
  std::uint64_t dropped_ = 0;

  // 平台句柄：Windows 是 HANDLE，POSIX 是 int。用 void* 承载避免头文件带平台头。
  void* handle_ = nullptr;

  // 异步队列
  std::jthread worker_;
  std::mutex mutex_;
  std::condition_variable data_cv_;
  std::condition_variable space_cv_;
  std::vector<std::size_t> free_slots_;
  std::vector<std::size_t> pending_;
  std::vector<std::vector<char>> slots_;
  std::size_t file_seq_ = 0;
  bool stopping_ = false;
  bool writing_ = false;
  bool flush_requested_ = false;
  bool worker_idle_ = false;
};

}  // namespace logpp

#endif  // LOGPP_INCLUDE_LOGPP_FILE_APPENDER_HH_
