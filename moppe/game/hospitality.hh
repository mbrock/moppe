#pragma once

#include <moppe/game/footfall.hh>
#include <moppe/shared/game_clock.hh>
#include <moppe/shared/site_frame.hh>

#include <cstddef>
#include <optional>
#include <vector>

namespace moppe::game::market {
  struct Portion {
    std::size_t delivery {};
    play_time_t collected {};
  };

  struct Welcome {
    std::size_t delivery {};
    play_time_t given {}, collected {};
    // The moment and place at which someone turned back on the trail.
    // Leaving the parcel at the shelter doesn't turn anyone back.
    std::optional<SiteFrame> meeting;
    unsigned visits {};
    std::optional<play_time_t> shared;
    // At a cupboard the two people need not be there together.
    std::optional<SiteFrame> put_down;
    // A fireside invitation to cook the first delivery while the keeper
    // is still home. Deciding later leaves the original walk intact.
    std::optional<play_time_t> started;
  };

  // A field of public schedules, changed locally by a pair of hands.
  // Keep the latest visit to each shelter, never a list of frames.
  struct Hospitality {
    std::optional<Portion> carrying;
    std::vector<Welcome> book;
    unsigned meals {};
    Footfall footsteps;
    // Ease back to the middle of the trail if we lose sight of
    // someone we have been following.
    proportion_t in_company {};

    const Welcome* last (std::size_t delivery) const;
    void give (play_time_t now,
               std::optional<SiteFrame> meeting,
               std::optional<SiteFrame> put_down = {});
  };
}
