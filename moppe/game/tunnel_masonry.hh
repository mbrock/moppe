#pragma once

#include <moppe/render/draw.hh>

#include <cstdint>
#include <span>
#include <utility>

namespace moppe::game {
  struct TunnelStation {
    displacement_t centre {};
    direction_t forward;
    direction_t left;
    meters_t along {};
  };

  // Shared cross section for rock, portal masonry and the clearance lamp.
  // The train needs a higher spring line for the catenary.
  struct TunnelProfile {
    static constexpr int segments = 36;
    static constexpr meters_t lip = .8f * u::m;
    meters_t half_width;
    meters_t spring;
    meters_t rise;
    meters_t footing {};

    std::pair<meters_t, meters_t> point (int i) const;
    static proportion_t portal_light (meters_t depth);
    void build_lining (render::DrawList& dl,
                       std::span<const TunnelStation> stations,
                       const render::Texture* shuttering,
                       const render::Texture* rock,
                       std::uint32_t seed) const;

    static void build_track_bed (render::DrawList& dl,
                                 std::span<const TunnelStation> stations,
                                 const render::Texture* ballast,
                                 const render::Texture* shuttering);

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
