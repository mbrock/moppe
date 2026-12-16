#ifndef MOPPE_GAME_FIGURE_DETAIL_HH
#define MOPPE_GAME_FIGURE_DETAIL_HH

#include <moppe/game/figure.hh>
#include <moppe/render/surface_detail.hh>

namespace moppe::game::figure {
  struct Detail {
    magnitude_t u {}, v {}; // unwrapped coordinates, in material repeats
    blend_weight_t flush {};
    blend_weight_t root {}; // skin showing through at fine hair roots
    std::uint8_t transmission = 0;
    std::uint8_t oil = 0;
  };

  Detail detail_at (const Vertex& vertex, render::SurfaceDetail kind);

  // How much water stands on this patch after absorption and runoff.
  // The normal comes from the current pose, before texture relief.
  blend_weight_t surface_water (const AvatarSkeleton& k,
                                render::SurfaceDetail kind,
                                const direction_t& normal);
}

#endif
