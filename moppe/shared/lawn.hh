#pragma once

#include <moppe/shared/riga_sites.hh>

#include <cstdint>

#include <nxt/function-ref.hpp>

namespace moppe::render {
  class DrawList;
}

namespace moppe::game::lawn {
  enum class Mix { clover, meadow };
  using Ground = nxt::function_ref<meters_t (plan_position_t)>;
  using Clear = nxt::function_ref<bool (plan_position_t)>;

  // Perennial cover and the flowering stems can be shown separately.
  // Positions are relative to the plot centre, in world axes.
  void verge (render::DrawList& leaves,
              render::DrawList& flowers,
              const KalnaSite&,
              Ground,
              Clear);

  // Finite sites may distinguish mown grass, a rough verge and harvested
  // fields. The values are also used by the garden's one-byte ground map.
  enum class Cover : std::uint8_t { bare, lawn, rough, stubble };
  using GroundCover = nxt::function_ref<Cover (plan_position_t)>;

  // Ground cover in world coordinates. Tile
  // identities are independent so the caller can keep a camera-sized
  // working set and replace only those affected by construction.
  inline constexpr meters_t tile_size = 12.f * u::m;
  void tufts (render::DrawList& leaves,
              render::DrawList& flowers,
              int tile_x,
              int tile_z,
              Ground,
              GroundCover);

  // A sown area lives in survey metres. The heading turns clockwise
  // from east on the plan. No seed or mesh data needs to be saved.
  struct Sowing {
    Mix mix;
    plan_position_t centre;
    meters_t width, depth, height;
    degrees_t heading;
  };

  void sow (render::DrawList& leaves,
            render::DrawList& flowers,
            const Sowing&,
            Ground);
}
