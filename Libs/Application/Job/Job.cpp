#include <Job/Job.h>
#include <MemoryMonitor.h>
#include <Profiling.h>

#include <new>
#include <stdexcept>

namespace shapeworks {

//---------------------------------------------------------------------------
Job::Job() {}

//---------------------------------------------------------------------------
Job::~Job() {}

//---------------------------------------------------------------------------
QString Job::get_completion_message() {
  QString duration = QString::number(timer_.elapsed() / 1000.0, 'f', 1);
  return name() + " complete.  Duration: " + duration + " seconds";
}

//---------------------------------------------------------------------------
QString Job::get_abort_message() {
  QString duration = QString::number(timer_.elapsed() / 1000.0, 'f', 1);
  return name() + " aborted.  Duration: " + duration + " seconds";
}

//---------------------------------------------------------------------------
QString Job::get_failure_message() {
  QString duration = QString::number(timer_.elapsed() / 1000.0, 'f', 1);
  return name() + " failed.  Duration: " + duration + " seconds";
}

//---------------------------------------------------------------------------
void Job::execute() {
  TIME_SCOPE(name());
  std::string activity = "running " + name().toStdString();
  // stop cleanly, rather than crash, if the system is about to run out of memory
  MemoryMonitor memory_monitor(activity, [this] { abort(); });
  try {
    run();
  } catch (const std::bad_alloc&) {
    throw std::runtime_error(MemoryMonitor::out_of_memory_message(activity));
  }
  if (memory_monitor.ran_out_of_memory()) {
    throw std::runtime_error(memory_monitor.out_of_memory_message());
  }
}

//---------------------------------------------------------------------------
void Job::start_timer() { this->timer_.start(); }

//---------------------------------------------------------------------------
qint64 Job::timer_elapsed() { return this->timer_.elapsed(); }
}  // namespace shapeworks
