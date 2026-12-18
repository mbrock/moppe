#pragma once

#include <moppe/game/riga_sites.hh>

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
