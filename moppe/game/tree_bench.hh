#pragma once

#include <moppe/gfx/math.hh>
#include <moppe/mov/trunk_field.hh>

#include <optional>
#include <span>

namespace moppe::game {
  struct PlaceGround;

  // Two peaks in the survey. Only the game knows which trees actually
  // stand between the glade and the water.
  struct Glade {
    plan_position_t center {};
    meters_t radius {};
    plan_position_t cove {};
  };

  // Ten-degree radial boards. Joint zero faces the nearest point of
  // the path. The path, neighbours and ground trim back both ends.
  struct TreeBench {
    position_t root {};
    meters_t bark {};
    direction_t opening {};
    int first = 0, last = 0; // joints bounding the remaining arc
    int outlook = 0;         // joint nearest the view with room to sit

    static constexpr int turn = 36;
    static constexpr int elbow = 5; // room on either side for a pack
    static constexpr meters_t height = .484f * u::m;
    meters_t inner () const {
      return bark + .30f * u::m;
    }
    meters_t outer () const {
      return bark + .80f * u::m;
    }
    direction_t radial (radians_t offset) const;
    direction_t at (int joint) const;
    position_t seat (int joint) const;
  };

  std::optional<TreeBench>
  fit_tree_bench (const Glade& glade,
                  std::span<const plan_position_t> trail,
                  std::span<const mov::Trunk> stand,
                  const PlaceGround& ground);
}
