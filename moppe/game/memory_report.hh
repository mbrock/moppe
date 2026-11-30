#ifndef MOPPE_GAME_MEMORY_REPORT_HH
#define MOPPE_GAME_MEMORY_REPORT_HH

#include <moppe/environment.hh>

#include <cstdint>
#include <iostream>

#ifdef __APPLE__
#  include <mach/mach.h>
#elif defined(__linux__)
#  include <fstream>
#  include <string>
#endif

namespace moppe::game {
  struct ProcessMemory {
    std::uint64_t current = 0;
    std::uint64_t peak = 0;
    std::uint64_t internal = 0;
    std::uint64_t reusable = 0;
    std::uint64_t external = 0;
  };

  inline ProcessMemory read_process_memory () noexcept {
    ProcessMemory reading {};
#ifdef __APPLE__
    task_vm_info_data_t info {};
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    if (task_info (mach_task_self (),
                   TASK_VM_INFO,
                   reinterpret_cast<task_info_t> (&info),
                   &count) == KERN_SUCCESS) {
      reading.current = static_cast<std::uint64_t> (info.phys_footprint);
      reading.peak =
        static_cast<std::uint64_t> (info.ledger_phys_footprint_peak);
      reading.internal = static_cast<std::uint64_t> (info.internal);
      reading.reusable = static_cast<std::uint64_t> (info.reusable);
      reading.external = static_cast<std::uint64_t> (info.external);
    }
#elif defined(__linux__)
    std::ifstream status ("/proc/self/status");
    std::string key;
    std::uint64_t kb = 0;
    while (status >> key) {
      if (key == "VmRSS:" && (status >> kb))
        reading.current = kb * 1024ULL;
      else if (key == "VmHWM:" && (status >> kb))
        reading.peak = kb * 1024ULL;
      status.ignore (256, '\n');
    }
#endif
    return reading;
  }

  inline void log_memory_phase (const char* label) {
    if (!environment ("MOPPE_MEMORY_REPORT"))
      return;
    const ProcessMemory reading = read_process_memory ();
    constexpr std::uint64_t mib = 1024ULL * 1024ULL;
    std::cerr << "moppe: mem [" << label << "]: " << (reading.current / mib)
              << " MiB (peak " << (reading.peak / mib) << " MiB, int "
              << (reading.internal / mib) << ", reuse "
              << (reading.reusable / mib) << ", ext "
              << (reading.external / mib) << ")\n";
  }
}

#endif
