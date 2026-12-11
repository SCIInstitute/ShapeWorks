#include "MemoryMonitor.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// psapi.h must come after windows.h
#include <psapi.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#include <sys/sysctl.h>
#else
#include <fstream>
#include <sstream>
#endif

#include <Logging.h>

#include <algorithm>
#include <chrono>
#include <map>

namespace shapeworks {

std::atomic<int> MemoryMonitor::memory_limit_percent_{MemoryMonitor::DEFAULT_MEMORY_LIMIT_PERCENT};
std::atomic<bool> MemoryMonitor::allocation_failed_{false};

namespace {
constexpr uint64_t MB = 1024ull * 1024ull;

// how often the monitor thread checks memory
constexpr auto POLL_INTERVAL = std::chrono::milliseconds(500);

// for when ShapeWorks reaches its own limit
const char* LIMIT_HINT =
    "To use less memory, try a coarser resample spacing (larger voxels) or cropping images to the anatomy.";

// set by the application, e.g. where the limit can be changed
std::mutex limit_hint_mutex;
std::string limit_hint_extra;

// for when the system as a whole is short of memory
const char* SYSTEM_HINT =
    "To use less memory, try a coarser resample spacing (larger voxels), cropping images to the anatomy, or "
    "closing other applications.";

std::string limit_hint() {
  std::scoped_lock lock(limit_hint_mutex);
  return limit_hint_extra.empty() ? LIMIT_HINT : std::string(LIMIT_HINT) + " " + limit_hint_extra;
}

//! Functions that give memory back (e.g. caches), by id
struct MemoryReleasers {
  std::mutex mutex;
  std::map<int, std::function<void(uint64_t)>> releasers;
  int next_id = 0;
};

MemoryReleasers& memory_releasers() {
  static MemoryReleasers releasers;
  return releasers;
}

#if !defined(_WIN32) && !defined(__APPLE__)
//! Read the named fields (in kB) from a /proc file such as /proc/meminfo, returning bytes
std::map<std::string, uint64_t> read_proc_kb(const std::string& path) {
  std::map<std::string, uint64_t> values;
  std::ifstream file(path);
  std::string line;
  while (std::getline(file, line)) {
    auto colon = line.find(':');
    if (colon == std::string::npos) {
      continue;
    }
    std::istringstream rest(line.substr(colon + 1));
    uint64_t kb = 0;
    if (rest >> kb) {
      values[line.substr(0, colon)] = kb * 1024;
    }
  }
  return values;
}
#endif
}  // namespace

//---------------------------------------------------------------------------
MemoryMonitor::MemoryMonitor(std::string activity, std::function<void()> on_out_of_memory)
    : activity_(std::move(activity)), on_out_of_memory_(std::move(on_out_of_memory)) {
  initial_swap_used_ = get_system_memory().swap_used;
  thread_ = std::thread(&MemoryMonitor::run, this);
}

//---------------------------------------------------------------------------
MemoryMonitor::~MemoryMonitor() {
  {
    std::scoped_lock lock(mutex_);
    stop_ = true;
  }
  cv_.notify_all();
  thread_.join();
}

//---------------------------------------------------------------------------
void MemoryMonitor::run() {
  std::unique_lock lock(mutex_);
  while (!stop_) {
    lock.unlock();
    check();
    lock.lock();
    cv_.wait_for(lock, POLL_INTERVAL, [this] { return stop_; });
  }
}

//---------------------------------------------------------------------------
void MemoryMonitor::check() {
  auto system = get_system_memory();
  if (system.total_physical == 0) {
    return;  // could not read memory figures
  }

  // about to run out: stop before allocations start failing (Windows) or the OOM killer acts (Linux)
  uint64_t critical = (std::max<uint64_t>)(system.total_physical / 50, 256 * MB);
  if (system.allocatable < critical && !ran_out_of_memory_) {
    ran_out_of_memory_ = true;
    SW_ERROR("The system is out of memory ({} left) while {}. Stopping.", format_bytes(system.allocatable),
             activity_);
    if (on_out_of_memory_) {
      on_out_of_memory_();
    }
    return;
  }

  uint64_t limit = get_memory_limit();
  uint64_t warn_level = limit / 10 * 9;
  if (limit > 0 && get_process_memory() > warn_level) {
    // let caches give memory back before warning: they are what's cheapest to lose
    release_memory_to(warn_level);
  }

  if (!warned_limit_) {
    uint64_t used = get_process_memory();
    if (limit > 0 && used > warn_level) {
      warned_limit_ = true;
      SW_WARN("ShapeWorks is running low on memory while {}: using {} of its {} limit. {}", activity_,
              format_bytes(used), format_bytes(limit), limit_hint());
    }
  }

  uint64_t low = (std::max<uint64_t>)(system.total_physical / 20, 512 * MB);
  bool is_low = system.available_physical < low;
  if (is_low && !warned_low_) {
    warned_low_ = true;
    SW_WARN("The system is running low on memory while {}: {} of {} available. {}", activity_,
            format_bytes(system.available_physical), format_bytes(system.total_physical), SYSTEM_HINT);
  }

  // swapping is slow but works, so it only warrants a warning
  if (!warned_swap_ && system.available_physical < system.total_physical / 10 &&
      system.swap_used > initial_swap_used_ + 512 * MB) {
    warned_swap_ = true;
    SW_WARN("The system is swapping memory to disk while {} ({} swapped), so ShapeWorks will run much slower. {}",
            activity_, format_bytes(system.swap_used), SYSTEM_HINT);
  }
}

//---------------------------------------------------------------------------
bool MemoryMonitor::is_over_limit() {
  uint64_t limit = get_memory_limit();
  return limit > 0 && get_process_memory() > limit;
}

//---------------------------------------------------------------------------
uint64_t MemoryMonitor::get_total_physical_memory() { return get_system_memory().total_physical; }

//---------------------------------------------------------------------------
SystemMemory MemoryMonitor::get_system_memory() {
  SystemMemory memory;
#ifdef _WIN32
  MEMORYSTATUSEX status;
  status.dwLength = sizeof(status);
  if (!GlobalMemoryStatusEx(&status)) {
    return memory;
  }
  memory.total_physical = status.ullTotalPhys;
  memory.available_physical = status.ullAvailPhys;
  // the "page file" figures are the commit limit and remaining commit charge: allocations fail when it runs out
  memory.allocatable = status.ullAvailPageFile;
  uint64_t committed = status.ullTotalPageFile - status.ullAvailPageFile;
  uint64_t physical_used = status.ullTotalPhys - status.ullAvailPhys;
  memory.swap_used = committed > physical_used ? committed - physical_used : 0;
#elif defined(__APPLE__)
  uint64_t total = 0;
  size_t length = sizeof(total);
  if (sysctlbyname("hw.memsize", &total, &length, nullptr, 0) != 0) {
    return memory;
  }
  memory.total_physical = total;

  vm_statistics64_data_t vm;
  mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
  vm_size_t page_size = 0;
  host_page_size(mach_host_self(), &page_size);
  if (host_statistics64(mach_host_self(), HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&vm), &count) ==
      KERN_SUCCESS) {
    // used the way Activity Monitor counts it: app memory + wired + compressed
    uint64_t app = vm.internal_page_count > vm.purgeable_count ? vm.internal_page_count - vm.purgeable_count : 0;
    uint64_t used = (app + vm.wire_count + vm.compressor_page_count) * page_size;
    memory.available_physical = used < total ? total - used : 0;
  }

  xsw_usage swap{};
  length = sizeof(swap);
  if (sysctlbyname("vm.swapusage", &swap, &length, nullptr, 0) == 0) {
    memory.swap_used = swap.xsu_used;
  }
#else
  auto info = read_proc_kb("/proc/meminfo");
  memory.total_physical = info["MemTotal"];
  memory.available_physical = info.count("MemAvailable") ? info["MemAvailable"] : info["MemFree"];
  uint64_t swap_total = info["SwapTotal"];
  uint64_t swap_free = info["SwapFree"];
  memory.swap_used = swap_total > swap_free ? swap_total - swap_free : 0;
  memory.allocatable = memory.available_physical + swap_free;
#endif
  return memory;
}

//---------------------------------------------------------------------------
uint64_t MemoryMonitor::get_process_memory() {
#ifdef _WIN32
  PROCESS_MEMORY_COUNTERS_EX counters;
  if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
                           sizeof(counters))) {
    return counters.PrivateUsage;
  }
  return 0;
#elif defined(__APPLE__)
  task_vm_info_data_t info;
  mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
  if (task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS) {
    return info.phys_footprint;
  }
  return 0;
#else
  auto status = read_proc_kb("/proc/self/status");
  return status["VmRSS"] + status["VmSwap"];
#endif
}

//---------------------------------------------------------------------------
void MemoryMonitor::set_memory_limit_percent(int percent) { memory_limit_percent_ = std::clamp(percent, 1, 100); }

//---------------------------------------------------------------------------
uint64_t MemoryMonitor::get_memory_limit() { return get_total_physical_memory() / 100 * memory_limit_percent_; }

//---------------------------------------------------------------------------
void MemoryMonitor::set_limit_hint(const std::string& hint) {
  std::scoped_lock lock(limit_hint_mutex);
  limit_hint_extra = hint;
}

//---------------------------------------------------------------------------
int MemoryMonitor::add_memory_releaser(std::function<void(uint64_t)> releaser) {
  auto& releasers = memory_releasers();
  std::scoped_lock lock(releasers.mutex);
  int id = releasers.next_id++;
  releasers.releasers[id] = std::move(releaser);
  return id;
}

//---------------------------------------------------------------------------
void MemoryMonitor::remove_memory_releaser(int id) {
  auto& releasers = memory_releasers();
  std::scoped_lock lock(releasers.mutex);
  releasers.releasers.erase(id);
}

//---------------------------------------------------------------------------
void MemoryMonitor::release_memory_to(uint64_t target) {
  auto& releasers = memory_releasers();
  std::scoped_lock lock(releasers.mutex);
  for (auto& [id, releaser] : releasers.releasers) {
    uint64_t used = get_process_memory();
    if (used <= target) {
      return;
    }
    releaser(used - target);
  }
}

//---------------------------------------------------------------------------
bool MemoryMonitor::is_allocation_failure_message(const std::string& text) {
  return text.find("Unable to allocate") != std::string::npos ||
         text.find("std::bad_alloc") != std::string::npos || text.find("bad allocation") != std::string::npos;
}

//---------------------------------------------------------------------------
std::string MemoryMonitor::out_of_memory_message(const std::string& activity) {
  return fmt::format("ShapeWorks ran out of memory while {}. {}", activity, SYSTEM_HINT);
}

//---------------------------------------------------------------------------
std::string MemoryMonitor::format_bytes(uint64_t bytes) {
  return fmt::format("{:.1f} GB", static_cast<double>(bytes) / (1024.0 * MB));
}

}  // namespace shapeworks
