#ifndef MOPPE_GAME_SAUNA_SITE_HH
#define MOPPE_GAME_SAUNA_SITE_HH

#include <moppe/gfx/math.hh>
#include <moppe/terrain/domain.hh>

#include <array>
#include <optional>
#include <vector>

namespace moppe::mov {
  struct SolidBox;
}

namespace moppe::terrain {
  class SiteEarthworks;
}

namespace moppe::game {
  struct PlaceGround;
  struct PlacesPlan;

  struct PorchChair {
    displacement_t cushion;
    direction_t facing;
    direction_t across () const;
  };
  const std::array<PorchChair, 2>& sauna_chairs ();

  // As for a farmhouse, +Z looks out of the front door. The porch and
  // optional timber landing continue the level floor towards the water.
  struct SaunaSite {
    position_t at {};
    direction_t forward {};
    meters_t landing {};
    bool waterside = false;

    position_t world (displacement_t local) const;
    displacement_t local (position_t p, plan_extent_t period) const;
    // A height sample for the cabin and its low porch. Over deep water
    // use a solid slab. The edge of a sampled floor would turn into a
    // steep bank under the walker's feet and shove them off the pier.
    void append_landing (std::vector<mov::SolidBox>& boxes) const;
    std::optional<terrain::SurfaceElevation> floor (plan_position_t p,
                                                    plan_extent_t period) const;
  };

  // An unwrapped walk from camp to the porch, in travel order. Keep
  // the polyline out of the small site value shared by camera and pose.
  struct SaunaTrail {
    std::vector<plan_position_t> points;
    meters_t distance {};
    plan_position_t post {};

    void place_post (const PlaceGround& ground, plan_direction_t sight);
  };

  // After planning the other buildings and railway, before indexing.
  // Reserve its ground and clear the footprint only on success.
  [[nodiscard]] std::optional<SaunaSite>
  plan_sauna (const PlaceGround& ground,
              PlacesPlan& places,
              terrain::SiteEarthworks& works,
              position_t spawn,
              SaunaTrail& trail);
}

#endif
