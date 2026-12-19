#pragma once

#include <moppe/gfx/math.hh>
#include <moppe/spatial/footprint.hh>
#include <moppe/terrain/domain.hh>

namespace moppe::game {
  // A level local frame. +Z points forward and +X across. Use an
  // empty period for a finite site, the map period for a game place.
  struct SiteFrame {
    position_t at {};
    direction_t forward = unit_direction (Vec3 (0, 0, 1));

    static SiteFrame at_height (spatial::PlanFrame, meters_t);
    spatial::PlanFrame ground () const;
    direction_t across () const;
    position_t world (displacement_t local) const;
    displacement_t local (position_t p, plan_extent_t period) const;
  };

  using RigaFrame = SiteFrame;
}
