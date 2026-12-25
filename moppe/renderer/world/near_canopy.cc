#include <moppe/render/leaf_growth.hh>
#include <moppe/renderer/world/near_canopy.hh>

#include <moppe/environment.hh>

#include <algorithm>
#include <cmath>
#include <string_view>

namespace moppe::nhal::world {
  namespace {
    // Where the foliage starts, how thick it is, and whether the crown
    // narrows to a tip or swells in the middle.
    struct Habit {
      proportion_t base;
      per_metre_t density;
      bool tapered;
    };

    Habit habit (render::ForestSpecies species) {
      using enum render::ForestSpecies;
      const auto make = [] (float base, float density, bool tapered) {
        return Habit { base * proportion[one], density / u::m, tapered };
      };
      switch (species) {
      case Conifer:
        return make (0.12f, 0.28f, true);
      case Pine:
        return make (0.55f, 0.18f, false);
      case Snag:
        return make (0.30f, 0.01f, true);
      case Oak:
        return make (0.25f, 0.20f, false);
      case Broadleaf:
      case FellBirch:
      case Apple:
        break;
      }
      return make (0.32f, 0.15f, false);
    }

    // The offset within half a period either way.
    meters_t nearest (meters_t offset, meters_t period) {
      const float laps = (offset / period).numerical_value_in (one);
      return offset - std::round (laps) * period;
    }
  }

  bool NearCanopy::wanted () {
    static const bool on = [] {
      const char* v = moppe::environment ("MOPPE_NEAR_CANOPY");
      if (v)
        return std::string_view (v) == "1";
#ifdef __EMSCRIPTEN__
      return false;
#else
      return true;
#endif
    }();
    return on;
  }

  void NearCanopy::clear () {
    m_tiles.clear ();
    m_dirty = true;
  }

  void NearCanopy::plant (std::uint64_t tile,
                          std::span<const render::ForestInstance> trees) {
    auto& crowns = m_tiles[tile];
    crowns.clear ();
    crowns.reserve (trees.size ());
    for (const auto& tree : trees) {
      Habit h = habit (tree.species);
      if (render::sheds_leaves (tree.species))
        h.density *= render::leaf_growth ().numerical_value_in (one);
      // A leaning stem carries its crown off to one side of the root.
      const meters_t rise =
        0.5f * tree.height * (1.f + h.base.numerical_value_in (one));
      const auto aside = [&] (int lane) -> meters_t {
        return rise * tree.lean[lane].numerical_value_in (one);
      };
      crowns.push_back ({ plan_position (x_of (tree.root) + aside (0),
                                         z_of (tree.root) + aside (1)),
                          tree.crown_radius,
                          tree.height * h.base.numerical_value_in (one),
                          tree.height,
                          h.density,
                          tree.id ? tree.id : tree.seed,
                          h.tapered });
    }
    m_dirty = true;
  }

  void NearCanopy::uproot (std::uint64_t tile) {
    if (m_tiles.erase (tile))
      m_dirty = true;
  }

  void NearCanopy::fell (std::uint32_t tree) {
    for (auto& [key, crowns] : m_tiles)
      if (std::erase_if (crowns, [&] (const Crown& c) { return c.id == tree; }))
        m_dirty = true;
  }

  bool NearCanopy::follow (const position_t& eye, plan_extent_t period) {
    if (x_of (period) <= meters_t {} || z_of (period) <= meters_t {})
      return false;
    constexpr meters_t step = 8.0f * cell;
    const auto start = [&] (meters_t at) {
      const float steps = ((at - 0.5f * span) / step).numerical_value_in (one);
      return std::round (steps) * step;
    };
    const plan_position_t corner =
      plan_position (start (x_of (eye)), start (z_of (eye)));
    if (m_placed && !m_dirty && x_of (corner) == x_of (m_corner) &&
        z_of (corner) == z_of (m_corner))
      return false;
    m_corner = corner;
    m_placed = true;
    m_dirty = false;
    m_cells.assign (std::size_t (side) * side, {});
    for (const auto& [key, crowns] : m_tiles)
      for (const Crown& crown : crowns)
        draw (crown, period);
    return true;
  }

  void NearCanopy::draw (const Crown& crown, plan_extent_t period) {
    const meters_t half = 0.5f * span;
    const meters_t x =
      half +
      nearest (x_of (crown.root) - x_of (m_corner) - half, x_of (period));
    const meters_t z =
      half +
      nearest (z_of (crown.root) - z_of (m_corner) - half, z_of (period));
    const meters_t r = crown.radius;
    if (x < -r || z < -r || x > span + r || z > span + r ||
        crown.top <= crown.base || r <= meters_t {})
      return;
    const auto index = [] (meters_t at) {
      return int (std::floor ((at / cell).numerical_value_in (one)));
    };
    const int x0 = std::max (index (x - r), 0);
    const int x1 = std::min (index (x + r), side - 1);
    const int z0 = std::max (index (z - r), 0);
    const int z1 = std::min (index (z + r), side - 1);

    constexpr int slices = 2; // to a storey
    constexpr meters_t slice = storey / float (slices);
    for (int s = 0; s < storeys * slices; ++s) {
      // The top storey also stands in for anything taller.
      const meters_t low = float (s) * slice;
      const bool last = s == storeys * slices - 1;
      const meters_t high =
        last ? std::max (low + slice, crown.top) : low + slice;
      const meters_t from = std::max (low, crown.base);
      const meters_t to = std::min (high, crown.top);
      if (to <= from)
        continue;
      const float t =
        (((from + to) * 0.5f - crown.base) / (crown.top - crown.base))
          .numerical_value_in (one);
      const float swell =
        crown.tapered ? 1.0f - 0.92f * t
                      : std::sqrt (std::max (
                          0.0f, 1.0f - (2.0f * t - 1.0f) * (2.0f * t - 1.0f)));
      const meters_t reach = r * swell;
      const float share = ((to - from) / storey).numerical_value_in (one);
      const float byte =
        255.0f * share * (crown.density / densest).numerical_value_in (one);
      for (int cz = z0; cz <= z1; ++cz)
        for (int cx = x0; cx <= x1; ++cx) {
          const meters_t dx = (float (cx) + 0.5f) * cell - x;
          const meters_t dz = (float (cz) + 0.5f) * cell - z;
          const meters_t away = mp_units::sqrt (dx * dx + dz * dz);
          // How much of the cell the slice covers, from its edge distance.
          const float cover =
            std::clamp (((reach - away) / cell).numerical_value_in (one) + 0.5f,
                        0.0f,
                        1.0f);
          auto& lane = m_cells[std::size_t (cz) * side + cx][s / slices];
          lane = std::uint8_t (
            std::min (255.0f, float (lane) + byte * cover + 0.5f));
        }
    }
  }
}
