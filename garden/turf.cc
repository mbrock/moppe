#include "turf.hh"

#include <moppe/shared/lawn.hh>

#include <algorithm>
#include <cmath>

namespace moppe::garden {
  void Turf::prepare (render::Renderer& renderer,
                      const Survey& s,
                      const Plan* visible,
                      plan_position_t focus) {
    using namespace game::lawn;
    using u::m;
    auto cell = [] (meters_t x) {
      return int (std::floor (scalar_value (x / tile_size)));
    };
    const Tile centre { cell (x_of (focus)), cell (z_of (focus)) };
    if (m_centre == centre && m_proposed == bool (visible))
      return;
    const auto [cx, cz] = centre;
    constexpr int radius = 1;
    std::erase_if (m_patches, [&] (const auto& entry) {
      const auto [x, z] = entry.first;
      return std::abs (x - cx) > radius || std::abs (z - cz) > radius;
    });

    const auto& grid = s.ground.back ();
    std::vector<spatial::Footprint> mask;
    for (int z = cz - radius; z <= cz + radius; ++z)
      for (int x = cx - radius; x <= cx + radius; ++x) {
        auto [it, fresh] = m_patches.try_emplace ({ x, z });
        auto& patch = it->second;
        if (!fresh && m_centre && m_proposed == bool (visible))
          continue;
        mask.clear ();
        // Filter just once per tile. The radius reaches all four corners.
        const auto mid =
          plan_position ((x + .5f) * tile_size, (z + .5f) * tile_size);
        auto exclude = [&] (spatial::Footprint foot) {
          foot = foot.expanded (.065f * m);
          if (foot.distance_squared (mid) <= tile_size * tile_size / 2)
            mask.push_back (foot);
        };
        for (const auto& f : s.fittings)
          exclude (f.footprint ());
        for (const auto& deck : s.platforms)
          exclude (deck.area);
        for (const auto& t : s.trees)
          exclude ({ spatial::PlanFrame::rotated (plan (t.foot), {}),
                     2 * t.trunk_radius,
                     2 * t.trunk_radius });
        for (const auto& p : s.hardscape)
          exclude (p.footprint ());
        if (visible)
          for (const auto& p : visible->items)
            exclude (p.footprint ());
        if (!fresh && patch.excluded == mask)
          continue;
        render::DrawList leaves, flowers;
        tufts (
          leaves,
          flowers,
          x,
          z,
          [&] (auto p) { return s.level (p); },
          [&] (auto p) {
            using Grass = game::lawn::Cover;
            auto cut = grid.limit (p) == p ? s.grass (p) : Grass::bare;
            if (cut != Grass::bare && std::ranges::any_of (mask, [p] (auto& f) {
                  return f.contains (p);
                }))
              return Grass::bare;
            return cut;
          });
        patch.excluded = mask;
        patch.leaves =
          leaves.empty () ? nullptr : renderer.create_mesh (leaves);
        patch.flowers =
          flowers.empty () ? nullptr : renderer.create_mesh (flowers);
      }
    m_centre = centre;
    m_proposed = bool (visible);
  }
}
