#pragma once

#include <moppe/render/draw.hh>

#include <cstdint>
#include <utility>

namespace moppe::game {
  // Shared cross section for rock, portal masonry and the clearance lamp.
  // The train needs a higher spring line for the catenary.
  struct TunnelProfile {
    static constexpr int segments = 20;
    meters_t half_width;
    meters_t spring;
    meters_t rise;
    meters_t footing {};

    std::pair<meters_t, meters_t> point (int i) const;

    // Returns the position of the lamp lens in the same local frame.
    displacement_t build_portal (render::DrawList& shell,
                                 displacement_t front,
                                 direction_t outward,
                                 const render::Texture* shuttering,
                                 const render::Texture* rock,
                                 std::uint32_t seed,
                                 scale_factor_t bend = {},
                                 bool hazard_boards = false) const;
  };
}
