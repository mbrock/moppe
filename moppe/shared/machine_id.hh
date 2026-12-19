#pragma once

#include <cstdint>
#include <iterator>

namespace moppe::game {
  enum class Machine : std::uint8_t {
#define MOPPE_MACHINE(name, ...) name,
#include <moppe/shared/machines.inc>
#undef MOPPE_MACHINE
  };

  inline constexpr const char* machine_labels[] = {
#define MOPPE_MACHINE(name, body, label, ...) label,
#include <moppe/shared/machines.inc>
#undef MOPPE_MACHINE
  };
  inline constexpr int machine_count = std::size (machine_labels);
}
