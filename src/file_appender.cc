#include "logpp/file_appender.hh"

#include <algorithm>
#include <vector>

#include "logpp/gzip.hh"

#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <cstring>
#include <ctime>
#include <utility>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace logpp {

namespace {

constexpr errpp::Code kFileOpenFailed{"LOGPP_FILE_OPEN", "打开日志文件失败"};
constexpr errpp::Code kFileWriteFailed{"LOGPP_FILE_WRITE", "写日志文件失败"};

std::string FormatStamp(std::chrono::system_clock::time_point tp) {
  using namespace std::chrono;
  const auto ms =
      duration_cast<milliseconds>(tp.time_since_epoch()).count() % 1000;
  const std::time_t seconds = system_clock::to_time_t(tp);
  std::tm local{};
#if defined(_WIN32)
  localtime_s(&local, &seconds);
#else
  localtime_r(&seconds, &local);
#endif
  std::array<char, 32> buffer{};
  std::snprintf(buffer.data(), buffer.size(),
                "%04d-%02d-%02dT%02d-%02d-%02d.%03d", local.tm_year + 1900,
                local.tm_mon + 1, local.tm_mday, local.tm_hour, local.tm_min,
                local.tm_sec, static_cast<int>(ms));
  return std::string(buffer.data());
}

std::chrono::system_clock::time_point NextMidnight(
    std::chrono::system_clock::time_point now) {
  const std::time_t seconds = std::chrono::system_clock::to_time_t(now);
  std::tm local{};
#if defined(_WIN32)
  localtime_s(&local, &seconds);
#else
  localtime_r(&seconds, &local);
#endif
  local.tm_hour = 0;
  local.tm_min = 0;
  local.tm_sec = 0;
  local.tm_mday += 1;
  const std::time_t tomorrow = std::mktime(&local);
  return std::chrono::system_clock::from_time_t(tomorrow);
}

#if defined(_WIN32)

std::wstring Widen(const std::filesystem::path& path) {
  return path.wstring();
}

HANDLE AsHandle(void* raw) { return static_cast<HANDLE>(raw); }

// 共享标志是 G4 的关键：不给 FILE_SHARE_READ，读进程会被挡住。
HANDLE OpenShared(const std::filesystem::path& path) {
  return ::CreateFileW(Widen(path).c_str(), FILE_APPEND_DATA,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
}

#else

int AsFd(void* raw) { return static_cast<int>(reinterpret_cast<std::intptr_t>(raw)); }

int OpenShared(const std::filesystem::path& path) {
  // O_APPEND 保证多进程追加不覆盖；不加 flock，避免挡住读者。
  return ::open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
}

#endif

}  // namespace

FileAppender::FileAppender(FileOptions options) : options_(std::move(options)) {}

FileAppender::~FileAppender() { Close(); }

bool FileAppender::Start() {
  if (options_.mode == WriteMode::kSync) return true;
  if (options_.queue_slots == 0) options_.queue_slots = 1;
  slots_.resize(options_.queue_slots);
  // 预留一行的大小，避免稳态下反复扩容。
  for (std::vector<char>& slot : slots_) slot.reserve(256);
  free_slots_.reserve(options_.queue_slots);
  for (std::size_t i = 0; i < options_.queue_slots; ++i) {
    free_slots_.push_back(options_.queue_slots - 1 - i);
  }
  worker_ = std::jthread([this](std::stop_token stop) { WorkerLoop(stop); });
  return true;
}

errpp::Expected<std::unique_ptr<FileAppender>, errpp::Error>
FileAppender::Open(FileOptions options) {
  std::error_code ec;
  std::filesystem::create_directories(options.dir, ec);
  if (ec) {
    return errpp::unexpected(errpp::Error(
        kFileOpenFailed, errpp::Kind::kUnavailable, ec.message()));
  }
  auto appender = std::make_unique<FileAppender>(std::move(options));
  if (!appender->OpenNew()) {
    return errpp::unexpected(errpp::Error(
        kFileOpenFailed, errpp::Kind::kUnavailable, "无法创建日志文件"));
  }
  if (!appender->Start()) {
    return errpp::unexpected(errpp::Error(
        kFileOpenFailed, errpp::Kind::kUnavailable, "无法启动写入线程"));
  }
  return appender;
}

std::string FileAppender::PhysicalName(
    std::chrono::system_clock::time_point now) const {
  const std::filesystem::path name(options_.name);
  const std::string stem = name.stem().string();
  const std::string ext = name.extension().string();
  return stem + "-" + FormatStamp(now) + ext;
}

bool FileAppender::OpenNew() {
  const auto now = std::chrono::system_clock::now();
  current_path_ = options_.dir / PhysicalName(now);

  // 同一毫秒内连续轮转会算出同一个名字：加序号避免互相覆盖。
  if (std::filesystem::exists(current_path_)) {
    const std::filesystem::path base(options_.name);
    const std::string stem = base.stem().string();
    const std::string ext = base.extension().string();
    std::error_code seq_ec;
    do {
      ++file_seq_;
      current_path_ = options_.dir /
                     (stem + "-" + FormatStamp(now) + "-" +
                      std::to_string(file_seq_) + ext);
    } while (std::filesystem::exists(current_path_, seq_ec) && !seq_ec);
  }
  CloseHandle();
  const auto raw = OpenShared(current_path_);
#if defined(_WIN32)
  if (raw == nullptr) return false;
  handle_ = raw;
#else
  if (raw < 0) return false;
  handle_ = reinterpret_cast<void*>(static_cast<std::intptr_t>(raw));
#endif

  std::error_code ec;
  current_size_ =
      static_cast<std::uint64_t>(std::filesystem::file_size(current_path_, ec));
  if (ec) current_size_ = 0;
  rotate_at_ = NextMidnight(now);
  UpdateSymlink();
  return true;
}

void FileAppender::CloseHandle() {
  if (handle_ == nullptr) return;
#if defined(_WIN32)
  ::CloseHandle(AsHandle(handle_));
#else
  ::close(AsFd(handle_));
#endif
  handle_ = nullptr;
}

bool FileAppender::NeedRotate(std::size_t next_size) const {
  const bool size_over =
      current_size_ + next_size > options_.max_size_bytes;
  const bool day_over = std::chrono::system_clock::now() > rotate_at_;
  switch (options_.rotation) {
    case RotationMode::kSizeOnly: return size_over;
    case RotationMode::kDayOnly: return day_over;
    case RotationMode::kSizeAndDay: return size_over || day_over;
  }
  return size_over || day_over;
}

bool FileAppender::Write(Level, std::string_view line) {
  if (options_.mode == WriteMode::kSync) return WriteDirect(line);

  // 异步：一次加锁完成「取槽位 + 拷贝 + 入队」，减少原子操作次数。
  // 队列满时阻塞在 space_cv_ 上，形成背压而不是丢日志。
  bool idle = false;
  {
    std::unique_lock<std::mutex> lock(mutex_);
    space_cv_.wait(lock,
                   [this] { return !free_slots_.empty() || stopping_; });
    if (stopping_) return false;
    const std::size_t index = free_slots_.back();
    free_slots_.pop_back();
    std::vector<char>& slot = slots_[index];
    slot.assign(line.begin(), line.end());
    pending_.push_back(index);
    idle = worker_idle_;
  }
  // 只有后台线程在睡的时候才需要唤醒它；否则它下次循环自会看到新数据。
  if (idle) data_cv_.notify_one();
  return true;
}

bool FileAppender::WriteDirect(std::string_view line) {
  if (handle_ == nullptr) return false;
  if (NeedRotate(line.size())) {
    if (!OpenNew()) return false;
    ++rotations_;
    // 维护是低频操作（压缩/清理归档），放在轮转之后做，
    // 不进入每条日志的热路径。
    Maintain();
  }

#if defined(_WIN32)
  DWORD written = 0;
  if (!::WriteFile(AsHandle(handle_), line.data(),
                   static_cast<DWORD>(line.size()), &written, nullptr)) {
    return false;
  }
  if (written != line.size()) return false;
#else
  std::size_t offset = 0;
  while (offset < line.size()) {
    const ssize_t n = ::write(AsFd(handle_), line.data() + offset,
                              line.size() - offset);
    if (n <= 0) return false;
    offset += static_cast<std::size_t>(n);
  }
#endif
  current_size_ += line.size();
  return true;
}

void FileAppender::WriteBatch(std::string& batch) {
  if (!batch.empty()) {
    WriteDirect(batch);
    batch.clear();
  }
}

void FileAppender::WorkerLoop(std::stop_token stop) {
  std::string batch;
  batch.reserve(options_.batch_bytes);
  while (true) {
    std::vector<std::size_t> taken;
    bool do_flush = false;
    bool stopping = false;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      worker_idle_ = true;
      data_cv_.wait_for(
          lock, std::chrono::milliseconds(options_.flush_interval_ms),
          [this] { return !pending_.empty() || stopping_ || flush_requested_; });
      worker_idle_ = false;
      taken.swap(pending_);
      stopping = stopping_;
      // Flush() 要求「把 batch 里残留的也写出去并落盘」。
      do_flush = flush_requested_ && pending_.empty();
      writing_ = !taken.empty();
    }

    for (const std::size_t index : taken) {
      batch.append(slots_[index].data(), slots_[index].size());
      if (batch.size() >= options_.batch_bytes) WriteBatch(batch);
    }
    if (do_flush || stopping) {
      WriteBatch(batch);
      SyncHandle();
    }

    {
      std::lock_guard<std::mutex> lock(mutex_);
      writing_ = false;
      for (const std::size_t index : taken) free_slots_.push_back(index);
      if (do_flush) flush_requested_ = false;
    }
    space_cv_.notify_all();

    if (stopping && pending_.empty()) break;
    if (stop.stop_requested() && taken.empty() && !do_flush) break;
  }
}

void FileAppender::SyncHandle() {
  if (handle_ == nullptr) return;
#if defined(_WIN32)
  ::FlushFileBuffers(AsHandle(handle_));
#else
  ::fsync(AsFd(handle_));
#endif
}

void FileAppender::Flush() {
  if (options_.mode == WriteMode::kAsync && worker_.joinable()) {
    {
      std::unique_lock<std::mutex> lock(mutex_);
      // 请求后台线程「把 batch 写完 + fsync」，然后等它确认。
      flush_requested_ = true;
      data_cv_.notify_all();
      space_cv_.wait(lock, [this] {
        return !flush_requested_ && pending_.empty() && !writing_;
      });
    }
  }
  if (handle_ == nullptr) return;
#if defined(_WIN32)
  ::FlushFileBuffers(AsHandle(handle_));
#else
  ::fsync(AsFd(handle_));
#endif
}

void FileAppender::Close() {
  if (handle_ == nullptr && !worker_.joinable()) return;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    stopping_ = true;
  }
  data_cv_.notify_all();
  space_cv_.notify_all();
  if (worker_.joinable()) {
    worker_.request_stop();
    worker_.join();
  }
  Flush();
  CloseHandle();
}

namespace {

/// 文件是否属于本通道的归档（<stem>-...<ext> 或 .gz）。
bool IsArchiveOf(const std::filesystem::path& file,
                 const std::string& stem, const std::string& ext) {
  const std::string name = file.filename().string();
  if (name == stem + ext) return false;  // 软链接/指针名
  if (name.rfind(stem + "-", 0) != 0) return false;
  return file.extension() == ext || file.extension() == ext + ".gz";
}

bool IsGzip(const std::filesystem::path& file) {
  return file.extension() == ".gz";
}

}  // namespace

std::size_t FileAppender::Maintain() {
  const std::filesystem::path base(options_.name);
  const std::string stem = base.stem().string();
  const std::string ext = base.extension().string();

  std::vector<std::filesystem::path> archives;
  std::error_code ec;
  for (const auto& entry : std::filesystem::directory_iterator(options_.dir, ec)) {
    if (!entry.is_regular_file(ec)) continue;
    if (entry.path() == current_path_) continue;
    if (!IsArchiveOf(entry.path(), stem, ext)) continue;
    archives.push_back(entry.path());
  }
  // 文件名里带时间戳，按名字排序即按时间排序。
  std::sort(archives.begin(), archives.end());

  std::size_t touched = 0;
  const auto now = std::filesystem::file_time_type::clock::now();

  // 1) 压缩：超过 compress_after_days 天且还没压过的归档。
  if (options_.compress_after_days > 0) {
    const auto threshold =
        now - std::chrono::hours(24 * options_.compress_after_days);
    for (const auto& file : archives) {
      if (IsGzip(file)) continue;
      std::error_code time_ec;
      const auto mtime = std::filesystem::last_write_time(file, time_ec);
      if (time_ec || mtime > threshold) continue;

      std::string content;
      std::ifstream in(file, std::ios::binary);
      if (!in) continue;
      content.assign(std::istreambuf_iterator<char>(in),
                     std::istreambuf_iterator<char>());
      in.close();

      std::vector<char> compressed;
      if (!GzipCompress(content, compressed)) continue;

      std::filesystem::path target = file;
      target += ".gz";
      std::ofstream out(target, std::ios::binary);
      if (!out) continue;
      out.write(compressed.data(),
                static_cast<std::streamsize>(compressed.size()));
      out.close();
      if (!out) continue;

      std::error_code remove_ec;
      std::filesystem::remove(file, remove_ec);
      ++touched;
    }
  }

  // 2) 重新收集（压缩后列表变了）。
  archives.clear();
  for (const auto& entry : std::filesystem::directory_iterator(options_.dir, ec)) {
    if (!entry.is_regular_file(ec)) continue;
    if (entry.path() == current_path_) continue;
    if (!IsArchiveOf(entry.path(), stem, ext)) continue;
    archives.push_back(entry.path());
  }
  std::sort(archives.begin(), archives.end());

  // 3) 按天数清理。
  if (options_.max_age_days > 0) {
    const auto threshold = now - std::chrono::hours(24 * options_.max_age_days);
    for (const auto& file : archives) {
      std::error_code time_ec;
      const auto mtime = std::filesystem::last_write_time(file, time_ec);
      if (time_ec || mtime > threshold) continue;
      std::error_code remove_ec;
      if (std::filesystem::remove(file, remove_ec)) ++touched;
    }
    archives.clear();
    for (const auto& entry :
         std::filesystem::directory_iterator(options_.dir, ec)) {
      if (!entry.is_regular_file(ec)) continue;
      if (entry.path() == current_path_) continue;
      if (!IsArchiveOf(entry.path(), stem, ext)) continue;
      archives.push_back(entry.path());
    }
    std::sort(archives.begin(), archives.end());
  }

  // 4) 按数量清理：保留最新的 max_backups 个。
  if (options_.max_backups > 0 &&
      archives.size() > static_cast<std::size_t>(options_.max_backups)) {
    const std::size_t drop = archives.size() -
                             static_cast<std::size_t>(options_.max_backups);
    for (std::size_t i = 0; i < drop; ++i) {
      std::error_code remove_ec;
      if (std::filesystem::remove(archives[i], remove_ec)) ++touched;
    }
  }
  return touched;
}

void FileAppender::UpdateSymlink() const {
  const std::filesystem::path link = options_.dir / options_.name;
  std::error_code ec;
  std::filesystem::remove(link, ec);

  // 直接用平台 API 建符号链接：MinGW 的 std::filesystem::create_symlink
  // 在无权限时会走进 libstdc++ 的错误路径（实测直接崩溃）。
  bool linked = false;
#if defined(_WIN32)
  linked = ::CreateSymbolicLinkW(link.wstring().c_str(),
                                 current_path_.filename().wstring().c_str(),
                                 0) != 0;
#else
  linked = ::symlink(current_path_.filename().c_str(), link.c_str()) == 0;
#endif
  if (linked) return;

  // Windows 无权限时降级：写一个文本指针文件，运维照样能定位当前文件。
  std::filesystem::path pointer = link;
  pointer += ".current";
  std::FILE* file = std::fopen(pointer.string().c_str(), "wb");
  if (file == nullptr) return;
  const std::string name = current_path_.filename().string();
  std::fwrite(name.data(), 1, name.size(), file);
  std::fclose(file);
}

}  // namespace logpp
