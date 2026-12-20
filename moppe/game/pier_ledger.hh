#pragma once

#include <moppe/gfx/math.hh>

#include <cstdint>
#include <filesystem>

namespace moppe::game {
  struct Jetty;
  struct ShoreRepair;

  // One finished job belongs to a particular cut of the receiving
  // pier. Its supplier can change. Clearing the world cache leaves
  // the record alone, as does leaving with a board still in hand.
  struct PierLedger {
    std::uint32_t seed;
    int resolution;
    plan_extent_t period;
    const Jetty& pier;

    bool recall (const std::filesystem::path&, ShoreRepair&) const;
    bool record (const std::filesystem::path&, const ShoreRepair&) const;
  };
}
