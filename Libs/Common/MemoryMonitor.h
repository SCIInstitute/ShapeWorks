#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace shapeworks {

//! System-wide memory figures, in bytes
struct SystemMemory {
  uint64_t total_physical = 0;
  uint64_t available_physical = 0;
  uint64_t swap_used = 0;
  //! How much more can be allocated before allocations fail or the OOM killer acts (Windows: remaining commit
  //! charge, Linux: MemAvailable + SwapFree). macOS grows swap on demand, so it reports UINT64_MAX.
  uint64_t allocatable = UINT64_MAX;
};

/**
 * \class MemoryMonitor
 * \ingroup Group-Common
 *
 * Queries system and process memory, and watches memory while a long-running activity (grooming, optimizing,
 * analysis) is in progress.
 *
 * ShapeWorks cannot cap what ITK and VTK allocate, and VTK does not check every allocation (a failed one is
 * logged and then written through), so running out of memory usually crashes rather than throwing.  An instance
 * of this class runs a background thread for its lifetime that warns once when memory runs low or the system
 * starts swapping, and calls an out-of-memory callback when the system is about to run out, so the activity can
 * stop cleanly first.
 */
class MemoryMonitor {
 public:
  //! Start watching memory while 'activity' (e.g. "grooming") runs.  'on_out_of_memory' is called once, from
  //! the monitor thread, when the system is about to run out of memory.
  explicit MemoryMonitor(std::string activity, std::function<void()> on_out_of_memory = nullptr);
  ~MemoryMonitor();

  MemoryMonitor(const MemoryMonitor&) = delete;
  MemoryMonitor& operator=(const MemoryMonitor&) = delete;

  //! Return true if the out-of-memory callback has fired
  bool ran_out_of_memory() const { return ran_out_of_memory_; }

  //! The message to report when this activity ran out of memory
  std::string out_of_memory_message() const { return MemoryMonitor::out_of_memory_message(activity_); }

  //! Return true if this process is using more than the memory limit
  static bool is_over_limit();

  //! Total physical memory, in bytes
  static uint64_t get_total_physical_memory();

  //! Current system memory figures
  static SystemMemory get_system_memory();

  //! Memory this process is using, including any of it that is compressed or swapped out, in bytes
  static uint64_t get_process_memory();

  //! Set the memory limit as a percentage of physical memory
  static void set_memory_limit_percent(int percent);
  static int get_memory_limit_percent() { return memory_limit_percent_; }

  //! The memory limit in bytes
  static uint64_t get_memory_limit();

  static constexpr int DEFAULT_MEMORY_LIMIT_PERCENT = 75;

  //! Extra text for the memory limit warning, e.g. where the limit can be changed.  Empty by default, as the
  //! command line and Python have no way to change it.
  static void set_limit_hint(const std::string& hint);

  //! Register a function that frees up to the given number of bytes (e.g. by evicting cached meshes) when
  //! ShapeWorks is near its memory limit.  Returns an id for remove_memory_releaser.
  static int add_memory_releaser(std::function<void(uint64_t)> releaser);
  static void remove_memory_releaser(int id);

  //! Ask the registered releasers to free memory until this process uses no more than 'target' bytes
  static void release_memory_to(uint64_t target);

  //! Record that an allocation failed (e.g. VTK reported "Unable to allocate"), and return whether one has
  static void note_allocation_failure() { allocation_failed_ = true; }
  static bool allocation_failed() { return allocation_failed_; }

  //! Return true if the text of an error message reports a failed allocation
  static bool is_allocation_failure_message(const std::string& text);

  //! The message to report when 'activity' ran out of memory
  static std::string out_of_memory_message(const std::string& activity);

  //! Format a byte count as GB, e.g. "13.2 GB"
  static std::string format_bytes(uint64_t bytes);

 private:
  void run();
  void check();

  std::string activity_;
  std::function<void()> on_out_of_memory_;

  std::atomic<bool> ran_out_of_memory_{false};
  bool warned_limit_ = false;
  bool warned_low_ = false;
  bool warned_swap_ = false;
  uint64_t initial_swap_used_ = 0;

  std::mutex mutex_;
  std::condition_variable cv_;
  bool stop_ = false;
  std::thread thread_;

  static std::atomic<int> memory_limit_percent_;
  static std::atomic<bool> allocation_failed_;
};

}  // namespace shapeworks
