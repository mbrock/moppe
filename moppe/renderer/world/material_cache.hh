#pragma once

#include <moppe/gfx/math.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace moppe::nhal::world {
  // CPU residency for the global material sheet and its eight scrolling
  // rings. Only the output rows use the bake shader's packed layout.
  class MaterialCache {
    static std::int64_t floor_div64 (std::int64_t a, std::int64_t b) {
      const std::int64_t q = a / b;
      const std::int64_t r = a % b;
      return r < 0 ? q - 1 : q;
    }
    static constexpr std::int64_t cache_ring_side = 510;
    static constexpr std::int64_t cache_scroll_step = 8;
    // In 512-pixel squares, two across. Slots 4..7 are the world tile.
    static constexpr std::array<int, 8> slots { 0, 1, 2, 3, 8, 9, 10, 11 };
    struct Level {
      std::int64_t ix = 0, iz = 0;
      meters_t span {};
      bool valid = false;
    };
    struct Rect {
      meters_t x0, z0, x1, z1;
    };
    plan_extent_t m_period {};
    plan_position_t m_camera {};
    std::array<Level, slots.size ()> m_levels {};
    std::vector<Rect> m_dirty;
    bool m_global_valid = false;
    std::uint64_t m_bake_revision = 0;
    using StripRow = std::array<float, 4>;
    std::vector<StripRow> m_strips;

    static meters_t span_for (std::size_t level, meters_t period_min) {
      constexpr std::array<meters_t, slots.size ()> spans {
        20.f * u::m,  40.f * u::m,  80.f * u::m,   160.f * u::m,
        320.f * u::m, 640.f * u::m, 1500.f * u::m, 3600.f * u::m
      };
      meters_t span = spans[level];
      if (period_min <= 0.f * u::m)
        return span;
      if (period_min >= 20000.f * u::m && level >= rings - 2) {
        // Double the pitch at each step through the riding distance.
        // Stretch only the two outer rings for views across a large map.
        const scale_factor_t macro =
          std::sqrt ((period_min / (10000.f * u::m)).numerical_value_in (one)) *
          scale_factor[one];
        const auto growth = level == rings - 2 ? .20f : 1.f;
        span *= 1.f + growth * (macro.numerical_value_in (one) - 1.f);
      }
      // On small maps, capping each ring at the same span would skip
      // the blend into the world tile. When one ring ends at texel 244
      // the next must still be inside the start of its blend at 167.
      meters_t limit = period_min * .48f;
      for (std::size_t next = level + 1; next < rings; ++next)
        limit /= 1.5f;
      return std::max (1e-3f * u::m, std::min (span, limit));
    }

    void push_strip (pixels_t x0,
                     pixels_t y0,
                     pixels_t x1,
                     pixels_t y1,
                     pixels_t slot_x,
                     pixels_t slot_y,
                     pixels_t active,
                     meters_t footprint,
                     pixels_t origin_x,
                     pixels_t origin_z,
                     meters_t span,
                     bool roads) {
      m_strips.push_back ({ pixels_value (x0),
                            pixels_value (y0),
                            pixels_value (x1),
                            pixels_value (y1) });
      m_strips.push_back ({ pixels_value (slot_x),
                            pixels_value (slot_y),
                            pixels_value (active),
                            meters_value (footprint) });
      m_strips.push_back ({ pixels_value (origin_x),
                            pixels_value (origin_z),
                            meters_value (span),
                            roads ? 1.f : 0.f });
    }

  public:
    static constexpr std::size_t rings = slots.size ();
    static constexpr std::size_t atlas_slots = rings + 4;
    static constexpr std::uint32_t atlas_width = 1024;
    static constexpr std::uint32_t atlas_height = 512 * (atlas_slots / 2);

    void set_period (plan_extent_t period) {
      m_period = period;
      const meters_t shorter = std::min (x_of (period), z_of (period));
      for (std::size_t i = 0; i < m_levels.size (); ++i)
        m_levels[i].span = span_for (i, shorter);
      invalidate ();
    }

    void invalidate_rings () {
      for (auto& level : m_levels)
        level.valid = false;
      m_dirty.clear ();
    }
    void invalidate () {
      m_global_valid = false;
      invalidate_rings ();
    }
    void
    dirty_tile (int tx, int tz, int cells, meters_t cell_x, meters_t cell_z) {
      // Include the window's .42-tile fade, the .35-tile neighbour
      // taper and the fine normal stencil. A slot can be marked both at
      // eviction and at upload. Fold adjacent tiles into strips and
      // never charge the same tile twice.
      const Rect r { (tx - .5f) * cells * cell_x,
                     (tz - .5f) * cells * cell_z,
                     (tx + 1.5f) * cells * cell_x,
                     (tz + 1.5f) * cells * cell_z };
      for (Rect& d : m_dirty) {
        if (r.x0 >= d.x0 && r.x1 <= d.x1 && r.z0 >= d.z0 && r.z1 <= d.z1)
          return;
        if (r.x0 == d.x0 && r.x1 == d.x1 && r.z1 >= d.z0 && r.z0 <= d.z1) {
          d.z0 = std::min (r.z0, d.z0);
          d.z1 = std::max (r.z1, d.z1);
          return;
        }
        if (r.z0 == d.z0 && r.z1 == d.z1 && r.x1 >= d.x0 && r.x0 <= d.x1) {
          d.x0 = std::min (r.x0, d.x0);
          d.x1 = std::max (r.x1, d.x1);
          return;
        }
      }
      m_dirty.push_back (r);
    }
    // As in read-ground-cache, the fourth ring first blends into
    // the fifth at 167 texels. Leave a texel for numerical error.
    // defer-road-colour paints every finer level up to 35 cm per texel.
    bool roads_painted (meters_t radius) const {
      const auto step = m_levels[3].span / float (cache_ring_side);
      return step <= .35f * u::m && radius < 166.f * step;
    }

    StripRow lookup (std::size_t i) const {
      // Keep fractional texels at the far end of an 80 km world.
      // The shader adds a small camera-relative offset to this phase.
      const meters_t texel = m_levels[i].span / float (cache_ring_side);
      const auto phase = [texel] (meters_t centre) {
        const auto x = double (meters_value (centre)) / meters_value (texel);
        return float (x - std::floor (x / cache_ring_side) * cache_ring_side);
      };
      return { phase (x_of (m_camera)),
               phase (z_of (m_camera)),
               1.f / meters_value (texel),
               float (slots[i]) };
    }
    struct Update {
      std::span<const StripRow> strips;
      bool cold_fill;
    };
    Update update (plan_position_t camera, std::uint64_t bake_revision = 0) {
      const meters_t period_x = x_of (m_period), period_z = z_of (m_period);
      if (!isfinite (x_of (camera)) || !isfinite (z_of (camera)))
        return {};
      if (bake_revision != m_bake_revision) {
        invalidate ();
        m_bake_revision = bake_revision;
      }
      m_camera = camera;
      m_strips.clear ();
      const bool cold_fill = !m_global_valid;
      if (cold_fill) {
        constexpr pixels_t side = 1022.f * u::px;
        const meters_t footprint =
          std::max (period_x, period_z) / pixels_value (side);
        push_strip (0.f * u::px,
                    1024.f * u::px,
                    1024.f * u::px,
                    2048.f * u::px,
                    0.f * u::px,
                    1024.f * u::px,
                    side,
                    footprint,
                    {},
                    {},
                    {},
                    false);
        m_global_valid = true;
      }
      struct Span1D {
        int a, b;
      };
      auto wrap_axis = [] (std::int64_t a0, std::int64_t a1) {
        std::array<Span1D, 4> out {};
        int count = 0;
        const std::int64_t len = a1 - a0;
        if (len >= cache_ring_side) {
          out[count++] = { 0, int (cache_ring_side) + 2 };
          return std::pair (out, count);
        }
        auto mod = [] (std::int64_t v) -> int {
          const std::int64_t r = v % cache_ring_side;
          return int (r < 0 ? r + cache_ring_side : r);
        };
        const int start = mod (a0);
        const int end = start + int (len);
        bool touches_zero = false, touches_last = false;
        if (end <= int (cache_ring_side)) {
          out[count++] = { start + 1, end + 1 };
          touches_zero = (start == 0);
          touches_last = (end == int (cache_ring_side));
        } else {
          out[count++] = { start + 1, int (cache_ring_side) + 1 };
          out[count++] = { 1, end - int (cache_ring_side) + 1 };
          touches_zero = true;
          touches_last = true;
        }
        // Mirror ring texel 509 to slot pixel 0 and ring texel 0 to pixel 511.
        if (touches_last)
          out[count++] = { 0, 1 };
        if (touches_zero)
          out[count++] = { int (cache_ring_side) + 1,
                           int (cache_ring_side) + 2 };
        return std::pair (out, count);
      };
      for (std::size_t i = 0; i < m_levels.size (); ++i) {
        auto& lvl = m_levels[i];
        const meters_t span = lvl.span;
        const meters_t texel = span / float (cache_ring_side);
        // Keep the division in double even though the shader samples floats.
        const auto desired = [texel] (meters_t at) {
          return std::int64_t (
            std::floor (double (meters_value (at)) / meters_value (texel) -
                        .5 * cache_ring_side));
        };
        const auto desired_ix = desired (x_of (camera));
        const auto desired_iz = desired (z_of (camera));
        std::int64_t next_ix = lvl.ix;
        std::int64_t next_iz = lvl.iz;
        if (!lvl.valid || std::abs (desired_ix - lvl.ix) >= cache_scroll_step)
          next_ix =
            floor_div64 (desired_ix, cache_scroll_step) * cache_scroll_step;
        if (!lvl.valid || std::abs (desired_iz - lvl.iz) >= cache_scroll_step)
          next_iz =
            floor_div64 (desired_iz, cache_scroll_step) * cache_scroll_step;
        const bool moved = !lvl.valid || next_ix != lvl.ix || next_iz != lvl.iz;
        if (!moved && m_dirty.empty ())
          continue;

        // Bake from integer texel addresses. A given texel must sample
        // exactly the same world location after a scroll or dirty refill.
        const pixels_t origin_x = float (next_ix) * u::px;
        const pixels_t origin_z = float (next_iz) * u::px;
        const pixels_t slot_x = float (slots[i] % 2 * 512) * u::px;
        const pixels_t slot_y = float (slots[i] / 2 * 512) * u::px;
        auto emit_rect = [&] (std::int64_t rx0,
                              std::int64_t rz0,
                              std::int64_t rx1,
                              std::int64_t rz1) {
          if (rx1 <= rx0 || rz1 <= rz0)
            return;
          const auto [xs, xn] = wrap_axis (rx0, rx1);
          const auto [ys, yn] = wrap_axis (rz0, rz1);
          for (int yi = 0; yi < yn; ++yi)
            for (int xi = 0; xi < xn; ++xi)
              push_strip (slot_x + float (xs[xi].a) * u::px,
                          slot_y + float (ys[yi].a) * u::px,
                          slot_x + float (xs[xi].b) * u::px,
                          slot_y + float (ys[yi].b) * u::px,
                          slot_x,
                          slot_y,
                          float (cache_ring_side) * u::px,
                          texel,
                          origin_x,
                          origin_z,
                          span,
                          true);
        };

        const std::int64_t dx = next_ix - lvl.ix;
        const std::int64_t dz = next_iz - lvl.iz;
        const bool whole = !lvl.valid || std::abs (dx) >= cache_ring_side ||
                           std::abs (dz) >= cache_ring_side;
        if (moved && whole) {
          push_strip (slot_x,
                      slot_y,
                      slot_x + 512.0f * u::px,
                      slot_y + 512.0f * u::px,
                      slot_x,
                      slot_y,
                      float (cache_ring_side) * u::px,
                      texel,
                      origin_x,
                      origin_z,
                      span,
                      true);
        } else if (moved) {
          if (dx > 0)
            emit_rect (lvl.ix + cache_ring_side,
                       next_iz,
                       next_ix + cache_ring_side,
                       next_iz + cache_ring_side);
          else if (dx < 0)
            emit_rect (next_ix, next_iz, lvl.ix, next_iz + cache_ring_side);

          const std::int64_t rem_x0 = dx < 0 ? lvl.ix : next_ix;
          const std::int64_t rem_x1 =
            dx > 0 ? lvl.ix + cache_ring_side : next_ix + cache_ring_side;
          if (dz > 0)
            emit_rect (rem_x0,
                       lvl.iz + cache_ring_side,
                       rem_x1,
                       next_iz + cache_ring_side);
          else if (dz < 0)
            emit_rect (rem_x0, next_iz, rem_x1, lvl.iz);
        }

        // Ground whose fine heights changed since the ring was painted: the
        // part of each such rectangle the ring holds, in any period's copy.
        if (!whole) {
          using WideLength = quantity<u::m, double>;
          for (const Rect& r : m_dirty)
            for (int wz = -1; wz <= 1; ++wz)
              for (int wx = -1; wx <= 1; ++wx) {
                const WideLength x = wx * WideLength (period_x);
                const WideLength z = wz * WideLength (period_z);
                const auto first = [texel] (WideLength at) {
                  return std::int64_t (
                    std::floor ((at / texel).numerical_value_in (one)));
                };
                const auto last = [texel] (WideLength at) {
                  return std::int64_t (
                           std::ceil ((at / texel).numerical_value_in (one))) +
                         1;
                };
                emit_rect (
                  std::max (next_ix, first (r.x0 + x)),
                  std::max (next_iz, first (r.z0 + z)),
                  std::min (next_ix + cache_ring_side, last (r.x1 + x)),
                  std::min (next_iz + cache_ring_side, last (r.z1 + z)));
              }
        }
        lvl = { next_ix, next_iz, span, true };
      }
      m_dirty.clear ();
      return { m_strips, cold_fill };
    }
  };
}
