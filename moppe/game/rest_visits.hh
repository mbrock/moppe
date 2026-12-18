#pragma once

#include <moppe/gfx/math.hh>

#include <cstdint>
#include <span>

namespace moppe::game {
  class GameSession;
  struct CompanionSnapshot;
  struct RigaSites;

  // Instant travel has no rising animation. Leave the local pose,
  // approach and accelerated clock behind, keeping equipment and heat.
  void leave_visit (GameSession&);

  namespace riga {
    // The existing companion messages carry both straps and their
    // positions, enough to identify a guest bed in the receiving world.
    void recognise_bed (CompanionSnapshot&, const RigaSites&, plan_extent_t);
    void yield_seat (GameSession&,
                     const RigaSites&,
                     plan_extent_t,
                     std::span<const CompanionSnapshot>,
                     std::uint64_t player);
  }
}
