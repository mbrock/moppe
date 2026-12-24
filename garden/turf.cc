#include "turf.hh"

#include <moppe/gfx/signal.hh>
#include <moppe/shared/lawn.hh>

#include <algorithm>
#include <cmath>

namespace moppe::garden {
  namespace {
    using Grass = game::lawn::Cover;
    using game::lawn::GroundCover;
    using game::lawn::tile_size;
    using u::m;

    // A loose colony every two metres. Sample one extra row on each
    // side so a colony can cross a mesh seam without changing its shape.
    void understory (render::DrawList& leaves,
                     const Survey& site,
                     int x,
                     int z,
                     GroundCover cover,
                     bool snow) {
      constexpr int cells = 6;
      constexpr auto step = tile_size / cells;
      const auto start = plan_position (x * tile_size, z * tile_size);
      leaves.lit (true);
      leaves.fogged (true);
      leaves.state ().cull = false;
      leaves.begin (render::Prim::Triangles);
      for (int j = -1; j <= cells; ++j)
        for (int i = -1; i <= cells; ++i) {
          const auto group = lattice_hash (x * cells + i, z * cells + j, 8123u);
          const auto centre =
            plan_position ((x * cells + i + hash_lane (group, 0)) * step,
                           (z * cells + j + hash_lane (group, 1)) * step);
          const auto tone = hash_lane (group, 2);
          for (unsigned k = 0; k < 5; ++k) {
            const auto seed = lattice_hash (group, k, 7529u);
            const auto spread = (.12f + .18f * k) * m;
            const auto p =
              centre + plan_displacement ((hash_lane (seed, 0) - .5f) * spread,
                                          (hash_lane (seed, 1) - .5f) * spread);
            const auto d = p - start;
            if (x_of (d) < meters_t {} || x_of (d) >= tile_size ||
                z_of (d) < meters_t {} || z_of (d) >= tile_size)
              continue;
            const auto cut = cover (p);
            const bool lawn = cut == Grass::lawn;
            const bool field = cut == Grass::stubble;
            if (cut == Grass::bare || (lawn && (snow || k >= 2)) ||
                (field && k >= 3))
              continue;

            // Low, spreading dock and upright sedges share a shaded
            // crown. Only bleached culms stand above the snow or harvest.
            const bool dry = snow || field || tone > .78f;
            const bool broad = !dry && (lawn || tone < .43f);
            const auto size = (lawn    ? .105f
                               : field ? .19f
                               : broad ? .22f
                                       : .42f) *
                              m * (.56f + .62f * hash_lane (seed, 2));
            const auto root = at_height (p, site.level (p) - .012f * m);
            const auto pigment =
              mix_display (dry ? DisplayColor (.49f, .35f, .21f)
                               : DisplayColor (.16f, .35f, .18f),
                           dry ? DisplayColor (.86f, .75f, .51f)
                               : DisplayColor (.57f, .66f, .24f),
                           tone * blend_weight[one]);
            const auto base = scale_display (pigment, .43f * scale_factor[one]);
            const auto tip = scale_display (pigment, 1.17f * scale_factor[one]);
            const auto yaw = hash_lane (seed, 3) * PI2 * u::rad;
            for (unsigned n = 0; n < (dry ? 3u : 5u); ++n) {
              const auto angle = yaw + n * 2.39996f * u::rad;
              const auto c = libm::cos (angle), s = libm::sin (angle);
              const auto rise = size * (1.f - .14f * n);
              const auto reach = size * (broad ? .86f : .12f + .075f * n);
              const auto width = (dry ? .009f : broad ? .034f : .018f) * m;
              const auto edge =
                as_move (displacement (-s * width, {}, c * width));
              const auto bend =
                root + as_move (displacement (
                         c * reach * .4f, rise * .64f, s * reach * .4f));
              const auto end =
                root + as_move (displacement (
                         c * reach, broad ? .37f * rise : rise, s * reach));
              if (cover (plan (end)) != cut)
                continue;
              leaves.normal (normalized (Vec3 (c, 1.6f, s)));
              leaves.color (base);
              leaves.vertex (root);
              leaves.color (pigment);
              leaves.vertex (bend - edge);
              leaves.vertex (bend + edge);
              leaves.vertex (bend + edge);
              leaves.vertex (bend - edge);
              leaves.color (tip);
              leaves.vertex (end);
            }
          }
        }
      leaves.end ();
    }
  }

  void Turf::prepare (render::Renderer& renderer,
                      const Survey& s,
                      const Plan* visible,
                      plan_position_t focus,
                      bool snow) {
    using namespace game::lawn;
    using u::m;
    auto cell = [] (meters_t x) {
      return int (std::floor (scalar_value (x / tile_size)));
    };
    const Tile centre { cell (x_of (focus)), cell (z_of (focus)) };
    if (m_snow != snow) {
      m_patches.clear ();
      m_centre.reset ();
      m_snow = snow;
    }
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
          // A leaf tip may be in the adjoining tile.
          constexpr auto reach = tile_size * .708f + .25f * m;
          if (foot.distance_squared (mid) <= reach * reach)
            mask.push_back (foot);
        };
        for (std::size_t i = 1; i < s.path.size (); ++i) {
          const auto a = s.path[i - 1], b = s.path[i];
          if (a != b)
            exclude ({ { a + (b - a) * .5f, direction_of (b - a) },
                       length (b - a),
                       .9f * m });
        }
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
        auto cover = [&] (plan_position_t p) {
          auto cut = grid.limit (p) == p ? s.grass (p) : Grass::bare;
          if (cut != Grass::bare && std::ranges::any_of (mask, [p] (auto& f) {
                return f.contains (p);
              }))
            return Grass::bare;
          return cut;
        };
        if (!snow)
          tufts (
            leaves, flowers, x, z, [&] (auto p) { return s.level (p); }, cover);
        understory (leaves, s, x, z, cover, snow);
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
