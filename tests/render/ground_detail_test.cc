#include <moppe/render/ground_detail.hh>
#include <moppe/render/scene_lod.hh>
#include <moppe/render/shrub_window.hh>
#include <moppe/render/texture_mips.hh>
#include <moppe/renderer/world/fine_uploads.hh>
#include <moppe/renderer/world/material_cache.hh>
#include <moppe/renderer/world/sward_window.hh>

#include <tests/test.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <vector>

namespace {
  using namespace moppe;
  using nhal::world::MaterialCache;
  using render::GroundAtlas;
  using render::GroundDetail;

  constexpr int detail_size = GroundDetail::size;

  int lane (const GroundDetail& detail, int x, int y, int channel) {
    const int wx = (x + detail_size) % detail_size;
    const int wy = (y + detail_size) % detail_size;
    return detail.pixels[(std::size_t (wy) * detail_size + wx) * 4 + channel];
  }
}

MOPPE_TEST (scene_detail_eases_resolution_steps_but_follows_the_lens) {
  render::SceneLod lod;
  const auto step = seconds (1.f / 60.f);
  const auto lens = 2.f * scale_factor[one];
  lod.update (900.f * u::px, lens, step, false);
  const auto initial = lod.focal ();
  MOPPE_CHECK (initial == 900.f * u::px);
  lod.update (900.f * u::px, 2.f * lens, step, false);
  MOPPE_CHECK (lod.focal () == initial * 2.f);
  MOPPE_CHECK (lod.height () == 900.f * u::px);
  lod.update (750.f * u::px, lens, step, false);
  MOPPE_CHECK (lod.focal () < initial && lod.focal () > 875.f * u::px);
  MOPPE_CHECK (lod.silhouette_height (900.f * u::px) == lod.height ());
  for (int i = 0; i < 40; ++i) {
    const auto previous = lod.focal ();
    lod.update (750.f * u::px, lens, step, false);
    MOPPE_CHECK (lod.focal () <= previous && lod.focal () >= 750.f * u::px);
  }
  MOPPE_CHECK_NEAR (pixels_value (lod.focal ()), 750.f, 1.f);
  lod.update (360.f * u::px, lens, step, true);
  MOPPE_CHECK (lod.focal () == 360.f * u::px);
  MOPPE_CHECK (lod.silhouette_height (900.f * u::px) == 630.f * u::px);
  MOPPE_CHECK (lod.silhouette_focal (900.f * u::px) == 630.f * u::px);
  lod.update (360.f * u::px, 2.f * lens, step, false);
  MOPPE_CHECK (lod.silhouette_focal (900.f * u::px) == 1260.f * u::px);
}

MOPPE_TEST (shrub_window_keeps_entering_strips_disjoint_across_wraps) {
  using Window = render::ShrubWindow;
  constexpr int side = Window::side;
  constexpr auto density = 1.f * scale_factor[one];
  Window window;
  // The GPU uses the same slot for any two cells one torus apart.
  // Leave their unwrapped identities in the slots as a witness.
  using Cell = std::array<int, 2>;
  std::vector<Cell> sites (side * side);
  const auto lookup = [&] (int x, int z) -> Cell& {
    return sites[(x & (side - 1)) + (z & (side - 1)) * side];
  };
  auto move =
    [&] (int cx, int cz, scale_factor_t cover = 1.f * scale_factor[one]) {
      const auto eye =
        position (Vec3 (meters_value ((cx + .5f) * Window::pitch),
                        0.f,
                        meters_value ((cz + .5f) * Window::pitch)));
      int writes = 0;
      for (const auto& s : window.move (eye, cover)) {
        writes += s.cells ();
        for (int z = s.z; z < s.z + s.height; ++z)
          for (int x = s.x; x < s.x + s.width; ++x)
            lookup (x, z) = { x, z };
      }
      const auto origin = [] (int cell) {
        return (cell & -Window::step) - side / 2;
      };
      const int x0 = origin (cx), z0 = origin (cz);
      for (int z = z0; z < z0 + side; ++z)
        for (int x = x0; x < x0 + side; ++x) {
          const Cell expected { x, z };
          MOPPE_CHECK (lookup (x, z) == expected);
        }
      return writes;
    };
  MOPPE_CHECK (move (0, 0) == side * side);
  MOPPE_CHECK (move (7, 0) == 0);
  MOPPE_CHECK (move (8, -1) == 16 * side - 64);
  MOPPE_CHECK (move (-1, 16) == 40 * side - 16 * 24);
  MOPPE_CHECK (move (-1, 24) == 8 * side);
  MOPPE_CHECK (move (123064, -4350) == side * side);
  MOPPE_CHECK (move (123064, -4350) == 0);
  window.invalidate ();
  MOPPE_CHECK (move (123064, -4350) == side * side);
  MOPPE_CHECK (move (123064, -4350, density * .5f) == side * side);
}

MOPPE_TEST (meadow_patches_follow_the_ground_grid_and_cover_the_view) {
  using namespace nhal::world;
  for (const auto size : { 10000.f * u::m, 40000.f * u::m, 80000.f * u::m }) {
    for (const int side : { 256, 1024, 4096 }) {
      const auto step = size / side;
      const auto patch = sward_patch_size (step);
      const auto count = (size / patch).numerical_value_in (one);
      MOPPE_CHECK (std::floor (count) == count);
      MOPPE_CHECK ((sward_window_side - 1) * patch >= 2.f * sward_reach);
      for (int i = 0; i <= 4; ++i) {
        // The near strip and the plant grid share subdivision corners.
        const auto corner = i * .25f * patch;
        const auto finest = .25f * std::min (step, patch);
        const auto index = (corner / finest).numerical_value_in (one);
        MOPPE_CHECK (std::round (index) * finest == corner);
      }
    }
  }
  MOPPE_CHECK (sward_patch_size (80000.f * u::m / 4096.f) == 19.53125f * u::m);
}

MOPPE_TEST (the_meadow_and_its_blades_share_the_road_cut) {
  using namespace nhal::world;
  const auto step = 10000.f * u::m / 4096.f;
  const auto small = sward_grading (step);
  MOPPE_CHECK (small.start == step * render::terrain_bands.front ().start);
  MOPPE_CHECK (small.end == step * render::terrain_bands.front ().end);
  const auto large = sward_grading (8.f * step);
  MOPPE_CHECK (large.end == 400.f * u::m);
  MOPPE_CHECK (large.start < large.end);
  MOPPE_CHECK (large.start > 110.f * u::m); // full near ribbon
}

MOPPE_TEST (the_fast_field_shader_never_samples_unpainted_ground) {
  MaterialCache cache;
  for (const int span : { 250, 1000, 10000, 80000 }) {
    const auto extent = float (span) * u::m;
    cache.set_period (plan_extent (extent, extent));
    cache.update (plan_position (extent / 2, extent / 2));
    // Include both contributors in the transition between rings.
    for (int r = 1; r <= 110; ++r) {
      const auto radius = .5f * r * u::m;
      if (!cache.roads_painted (radius))
        continue;
      for (std::size_t i = 0; i < MaterialCache::rings; ++i) {
        const auto density = cache.lookup (i)[2];
        MOPPE_CHECK (1.f / density <= .35f);
        if (meters_value (radius) * density < 167.f)
          break;
      }
    }
  }
  MOPPE_CHECK (cache.roads_painted (22.f * u::m));
  MOPPE_CHECK (!cache.roads_painted (55.f * u::m));
}

MOPPE_TEST (material_cache_fills_atlas_with_one_slot_per_ring) {
  MaterialCache cache;
  cache.set_period (plan_extent (80000.f * u::m, 80000.f * u::m));
  const auto eye = plan_position (28156.765625f * u::m, 67265.625f * u::m);
  const auto [strips, cold] = cache.update (eye);
  MOPPE_CHECK (cold && strips.size () == (MaterialCache::rings + 1) * 3);
  std::array<bool, MaterialCache::atlas_slots> filled {};
  for (std::size_t n = 0; n < strips.size (); n += 3) {
    const auto& rect = strips[n];
    const auto& tile = strips[n + 1];
    MOPPE_CHECK (rect[0] == tile[0] && rect[1] == tile[1]);
    MOPPE_CHECK (rect[2] - rect[0] == tile[2] + 2);
    MOPPE_CHECK (rect[3] - rect[1] == tile[2] + 2);
    MOPPE_CHECK (rect[2] <= MaterialCache::atlas_width);
    MOPPE_CHECK (rect[3] <= MaterialCache::atlas_height);
    if (n != 0) {
      const auto lookup = cache.lookup (n / 3 - 1);
      MOPPE_CHECK (lookup[3] == (tile[0] + 2 * tile[1]) / 512);
      MOPPE_CHECK_NEAR (lookup[2] * tile[3], 1.f, .0001f);
    }
    for (int z = int (rect[1]); z < rect[3]; z += 512)
      for (int x = int (rect[0]); x < rect[2]; x += 512) {
        auto& slot = filled.at (2 * (z / 512) + x / 512);
        MOPPE_CHECK (!slot);
        slot = true;
      }
  }
  MOPPE_CHECK (std::ranges::all_of (filled, [] (bool b) { return b; }));
  MOPPE_CHECK (cache.update (eye).strips.empty ());
  // A new bake shader repaints the world and all rings exactly once,
  // even when the camera never moves.
  const auto repaint = cache.update (eye, 7);
  MOPPE_CHECK (repaint.cold_fill);
  MOPPE_CHECK (repaint.strips.size () == (MaterialCache::rings + 1) * 3);
  MOPPE_CHECK (cache.update (eye, 7).strips.empty ());
}

MOPPE_TEST (material_cache_blends_continuously_across_map_sizes) {
  MaterialCache cache;
  // The old 240 m ring blended straight into 1.57 km on an 80 km map.
  // Limit each step to a doubling through the first 300 m of view.
  for (const auto side :
       { 2500.f, 3000.f, 5000.f, 10000.f, 20000.f, 80000.f, 160000.f }) {
    cache.set_period (plan_extent (side * u::m, side * u::m));
    MOPPE_CHECK_NEAR (cache.lookup (0)[2] * 20.f, 510.f, 0.001f);
    for (std::size_t i = 1; i < MaterialCache::rings; ++i) {
      const auto fine = cache.lookup (i - 1)[2];
      const auto coarse = cache.lookup (i)[2];
      // READ-GROUND-CACHE only reads two rings at a time.
      MOPPE_CHECK (244.f * coarse <= 167.f * fine);
      if (i < 6)
        MOPPE_CHECK (fine <= 2.f * coarse + .0001f);
    }
  }
}

MOPPE_TEST (material_cache_texel_phase_survives_scrolls_and_wraps) {
  MaterialCache cache;
  cache.set_period (plan_extent (80000.f * u::m, 80000.f * u::m));
  // Positive and negative world copies, both directions, crossing
  // the 20 m wrap on one axis while also scrolling on the other.
  const auto start = plan_position (75999.75f * u::m, -28003.875f * u::m);
  std::array<std::array<pixels_t, 2>, MaterialCache::rings> initial {};
  std::array<std::array<pixels_t, 2>, MaterialCache::atlas_slots> origins {};
  int scrolls = 0;
  for (int frame = 0; frame <= 512; ++frame) {
    const auto step = float (std::min (frame, 512 - frame)) * .0625f * u::m;
    const auto eye = plan_position (x_of (start) + step, z_of (start) - step);
    const auto [strips, cold] = cache.update (eye);
    MOPPE_CHECK (cold == (frame == 0));
    if (!cold && !strips.empty ())
      ++scrolls;
    for (std::size_t n = 0; n < strips.size (); n += 3) {
      const auto& tile = strips[n + 1];
      const auto& window = strips[n + 2];
      if (!cold)
        MOPPE_CHECK (tile[2] == 510.f);
      auto& origin = origins.at (int (tile[0] + tile[1] * 2) / 512);
      origin = { window[0] * u::px, window[1] * u::px };
    }
    for (std::size_t i = 0; i < initial.size (); ++i) {
      const auto level = cache.lookup (i);
      if (frame == 0)
        initial[i] = { level[0] * u::px, level[1] * u::px };
      for (int axis : { 0, 1 }) {
        const auto centre = axis == 0 ? x_of (eye) : z_of (eye);
        const auto local = (axis == 0 ? x_of (start) : z_of (start)) - centre;
        const auto density = level[2] * u::px / u::m;
        const auto phase = level[axis] * u::px + local * density;
        const auto error = pixels_value (phase - initial[i][axis]);
        MOPPE_CHECK_NEAR (std::remainder (error, 510.f), 0.f, .0002f);
        // All four cubic taps must fit on both sides of the eye.
        const auto from_edge = centre * density - origins[int (level[3])][axis];
        MOPPE_CHECK (from_edge >= 246.f * u::px && from_edge <= 264.f * u::px);
      }
    }
  }
  MOPPE_CHECK (scrolls > 50 && scrolls < 512);
}

MOPPE_TEST (material_cache_dirty_refill_mirrors_both_wrap_edges) {
  MaterialCache cache;
  cache.set_period (plan_extent (80000.f * u::m, 80000.f * u::m));
  const auto eye = plan_position (0.f * u::m, 0.f * u::m);
  cache.update (eye);
  cache.dirty_tile (0, 0, 1, 1.f * u::m, 1.f * u::m);
  const auto [strips, cold] = cache.update (eye);
  MOPPE_CHECK (!cold && !strips.empty ());
  std::array<int, MaterialCache::atlas_slots> corners {};
  for (std::size_t n = 0; n < strips.size (); n += 3) {
    const auto& rect = strips[n];
    const auto& tile = strips[n + 1];
    MOPPE_CHECK (tile[2] == 510.f);
    MOPPE_CHECK (rect[2] - rect[0] < 64.f && rect[3] - rect[1] < 64.f);
    const int slot = int (tile[0] + tile[1] * 2) / 512;
    for (int i = 0; i < 4; ++i) {
      const auto x = tile[0] + (i & 1 ? 511.f : 0.f);
      const auto z = tile[1] + (i & 2 ? 511.f : 0.f);
      if (x >= rect[0] && x < rect[2] && z >= rect[1] && z < rect[3])
        corners.at (slot) |= 1 << i;
    }
  }
  for (std::size_t i = 0; i < MaterialCache::rings; ++i)
    MOPPE_CHECK (corners.at (int (cache.lookup (i)[3])) == 15);
  MOPPE_CHECK (cache.update (eye).strips.empty ());
}

MOPPE_TEST (material_cache_follows_the_fine_window_across_the_world_seam) {
  // Ride east across the same boundary on both sides of the world
  // seam, then return. The incoming strip and the departing edge
  // change despite an identical occupancy mask (even an empty one).
  const auto step = 80000.f * u::m / 4096;
  render::TerrainParams grid {};
  grid.width = grid.height = 4096;
  grid.scale = Vec3 (meters_value (step), 1.f, meters_value (step));
  using Window = render::Renderer::FineTerrainWindow;
  for (const int at : { 25, 0, 3, 63 })
    for (const bool reverse : { false, true }) {
      MaterialCache cache;
      cache.set_period (plan_extent (80000.f * u::m, 80000.f * u::m));
      const auto x = at * 64 * step;
      const auto eye = plan_position (x, 26790.f * u::m);
      cache.update (eye);
      Window a { .origin_tx = (at + 64 - 4) % 64,
                 .origin_tz = 18,
                 .window_side = 8 };
      if (reverse)
        a.valid_mask.fill (0xffff);
      Window b = a;
      b.origin_tx = (at + 64 - 3) % 64;
      if (reverse)
        std::swap (a, b);
      nhal::world::dirty_fine_window (cache, grid, a, b);
      const auto [strips, cold] = cache.update (eye);
      MOPPE_CHECK (!cold);
      int pixels = 0;
      const auto pitch = cache.lookup (MaterialCache::rings - 1)[2];
      auto hit = [&] (meters_t dx) {
        const auto texel = int (std::floor (meters_value (x + dx) * pitch));
        const int col = 1 + (texel % 510 + 510) % 510;
        for (std::size_t n = 0; n < strips.size (); n += 3) {
          const auto& rect = strips[n];
          const auto px = strips[n + 1][0] + col;
          if (px >= rect[0] && px < rect[2])
            return true;
        }
        return false;
      };
      for (std::size_t n = 0; n < strips.size (); n += 3) {
        const auto& rect = strips[n];
        const auto& slot = strips[n + 1];
        MOPPE_CHECK (int (slot[0] + 2 * slot[1]) / 512 == 11);
        pixels += int ((rect[2] - rect[0]) * (rect[3] - rect[1]));
      }
      MOPPE_CHECK (hit (-4200.f * u::m) && hit (-3300.f * u::m));
      MOPPE_CHECK (hit (4550.f * u::m) && !hit (0.f * u::m));
      MOPPE_CHECK (pixels < 84000);
      nhal::world::dirty_fine_window (cache, grid, b, b);
      MOPPE_CHECK (cache.update (eye).strips.empty ());
    }
}

MOPPE_TEST (material_cache_fine_upload_and_mask_change_share_a_refill) {
  render::TerrainParams grid {};
  grid.width = grid.height = 4096;
  grid.scale = Vec3 (1.f, 1.f, 1.f);
  using Window = render::Renderer::FineTerrainWindow;
  MaterialCache cache;
  cache.set_period (plan_extent (4096.f * u::m, 4096.f * u::m));
  const auto eye = plan_position (100.f * u::m, 65.f * u::m);
  cache.update (eye);
  Window a { .origin_tx = 62, .origin_tz = 62, .window_side = 8 };
  Window b = a;
  b.valid_mask[0] = 1 << 9; // Slot (1,1) beside the seam.
  nhal::world::dirty_fine_window (cache, grid, a, b);
  cache.dirty_tile (1, 1, 64, 1.f * u::m, 1.f * u::m);
  const auto [strips, cold] = cache.update (eye);
  MOPPE_CHECK (!cold && !strips.empty ());
  const std::vector first (strips.begin (), strips.end ());
  nhal::world::dirty_fine_window (cache, grid, b, a);
  MOPPE_CHECK (std::ranges::equal (cache.update (eye).strips, first));
}

MOPPE_TEST (ground_detail_is_the_same_sheet_every_time) {
  const GroundDetail a = render::make_ground_detail ();
  const GroundDetail b = render::make_ground_detail ();
  MOPPE_CHECK (a.pixels.size () == std::size_t (detail_size) * detail_size * 4);
  MOPPE_CHECK (a.pixels == b.pixels);
}

MOPPE_TEST (ground_detail_tiles_without_a_seam) {
  const GroundDetail detail = render::make_ground_detail ();
  // The grain and its slopes step no further across the sheet's edge
  // than they do anywhere inside it.
  for (int channel = 0; channel < 3; ++channel) {
    int inside = 0, across = 0;
    for (int i = 0; i < detail_size; ++i) {
      for (int x = 1; x < detail_size; ++x)
        inside = std::max (inside,
                           std::abs (lane (detail, x, i, channel) -
                                     lane (detail, x - 1, i, channel)));
      across = std::max (across,
                         std::abs (lane (detail, 0, i, channel) -
                                   lane (detail, -1, i, channel)));
      across = std::max (across,
                         std::abs (lane (detail, i, 0, channel) -
                                   lane (detail, i, -1, channel)));
    }
    MOPPE_CHECK (across <= inside);
  }
}

MOPPE_TEST (ground_detail_slopes_are_the_grain_s_own) {
  const GroundDetail detail = render::make_ground_detail ();
  // Each lane is centred, and the slope lanes fill a quarter of their
  // range at one root-mean-square.
  double grain = 0.0, squares = 0.0;
  for (int y = 0; y < detail_size; ++y)
    for (int x = 0; x < detail_size; ++x) {
      grain += lane (detail, x, y, 0);
      for (int channel = 1; channel < 3; ++channel) {
        const double slope = (lane (detail, x, y, channel) - 127.5) / 127.5;
        squares += slope * slope;
      }
    }
  const double count = double (detail_size) * detail_size;
  MOPPE_CHECK_NEAR (grain / count, 127.5, 2.0);
  MOPPE_CHECK_NEAR (
    std::sqrt (squares / (2.0 * count)),
    1.0 / GroundDetail::slope_range.numerical_value_in (mp_units::one),
    0.01);

  // The stored slope along u rises and falls with the grain's own
  // difference along u: the two are one relief.
  double agreement = 0.0, slope_power = 0.0, difference_power = 0.0;
  for (int y = 0; y < detail_size; ++y)
    for (int x = 0; x < detail_size; ++x) {
      const double slope = lane (detail, x, y, 1) - 127.5;
      const double difference =
        lane (detail, x + 2, y, 0) - lane (detail, x - 2, y, 0);
      agreement += slope * difference;
      slope_power += slope * slope;
      difference_power += difference * difference;
    }
  MOPPE_CHECK (agreement / std::sqrt (slope_power * difference_power) > 0.5);
}

MOPPE_TEST (ground_detail_stones_are_flat_faces_between_dark_seams) {
  // A stone's flat top is the inner part of its cell; its shoulders and
  // the seams share the rest.
  const GroundDetail detail = render::make_ground_detail ();
  const int floor_byte =
    int (GroundDetail::stone_floor.numerical_value_in (mp_units::one) * 255.0f);
  std::size_t faces = 0, seams = 0;
  for (int y = 0; y < detail_size; ++y)
    for (int x = 0; x < detail_size; ++x) {
      const int stone = lane (detail, x, y, 3);
      faces += stone >= floor_byte - 1;
      seams += stone < 16;
    }
  const double count = double (detail_size) * detail_size;
  MOPPE_CHECK (double (faces) / count > 0.2);
  MOPPE_CHECK (double (seams) / count > 0.03);
  MOPPE_CHECK (double (seams) / count < 0.3);
}

MOPPE_TEST (ground_atlas_wraps_each_material_at_every_sampled_mip) {
  const auto atlas = render::make_ground_atlas ();
  constexpr auto width = GroundAtlas::width;
  constexpr auto height = GroundAtlas::height;
  static_assert (width == 2304 && height == 1152);
  MOPPE_CHECK (atlas.pixels.size () == width * height * 4);
  const auto mips =
    render::build_rgba_mips (width, height, atlas.pixels, false);
  for (int level = 0; level < GroundAtlas::levels; ++level) {
    const auto& pixels = level == 0 ? atlas.pixels : mips[level - 1];
    const int stride = GroundAtlas::stride >> level;
    const int period = detail_size >> level;
    // At level six the two half-texel gutters meet exactly at
    // texel centres. One more level would leak adjacent materials.
    MOPPE_CHECK (stride > period);
    const auto pixel = [&] (int x, int y) {
      return pixels.data () + 4 * (y * (width >> level) + x);
    };
    for (int tile = 0; tile < 8; ++tile) {
      const int x = (tile % 4) * stride;
      const int y = (tile / 4) * stride;
      if (tile == 1) {
        // sward-grain fades each turf channel to its mean. A biased
        // reduction would brighten the grass as the camera rises.
        int leaves = 0, relief = 0;
        for (int i = 0; i < period; ++i)
          for (int j = 0; j < period; ++j) {
            const auto* tuft = pixel (x + i, y + j);
            leaves += tuft[3];
            relief += tuft[0];
          }
        const int full = 255 * period * period;
        MOPPE_CHECK_NEAR (double (leaves) / full, 0.191, 0.012);
        MOPPE_CHECK_NEAR (double (relief) / full, 0.388, 0.012);
      }
      for (int i = 0; i < stride; ++i)
        for (int j = 0; j < stride - period; ++j) {
          const auto* col = pixel (x + j, y + i);
          const auto* row = pixel (x + i, y + j);
          MOPPE_CHECK (
            std::equal (col, col + 4, pixel (x + j + period, y + i)));
          MOPPE_CHECK (
            std::equal (row, row + 4, pixel (x + i, y + j + period)));
        }
    }
  }
}

MOPPE_TEST (ground_atlas_relief_matches_the_height_and_litter_is_sparse) {
  const auto atlas = render::make_ground_atlas ();
  const auto pixel = [&] (int tile, int x, int y) {
    const int u = x + GroundAtlas::border + (tile % 2) * GroundAtlas::stride;
    const int v = y + GroundAtlas::border + (tile / 2) * GroundAtlas::stride;
    return atlas.pixels.data () + 4 * (v * GroundAtlas::width + u);
  };
  std::array<int, 4> coverage {};
  int low_mat = 0, lichen = 0;
  unsigned earth = 0;
  std::array<int, 2> relief {};
  for (int y = 0; y < detail_size; ++y)
    for (int x = 0; x < detail_size; ++x) {
      for (int tile : { 1, 2 }) {
        const auto* p = pixel (tile, x, y);
        const int du = *pixel (tile, x + 1, y) - *pixel (tile, x - 1, y);
        const int dv = *pixel (tile, x, y + 1) - *pixel (tile, x, y - 1);
        MOPPE_CHECK (p[1] == std::clamp (128 + du, 0, 255));
        MOPPE_CHECK (p[2] == std::clamp (128 + dv, 0, 255));
        relief[tile - 1] += std::abs (du) + std::abs (dv);
      }
      earth += pixel (1, x, y)[0];
      low_mat += pixel (1, x, y)[3] > 48;
      lichen += pixel (2, x, y)[3] > 48;
      for (int c = 0; c < 4; ++c)
        coverage[c] += pixel (3, x, y)[c] > 48;
    }
  constexpr int pixels = detail_size * detail_size;
  for (int mask : coverage) {
    MOPPE_CHECK (mask > pixels / 1000);
    MOPPE_CHECK (mask < pixels / 3);
  }
  // The dry mass and the relief must describe the same bed, even
  // where several stems cross. Count the packed columns from scratch.
  const auto& mat = atlas.mat;
  const auto volume = float (earth) * mat.pitch * mat.pitch * mat.step;
  MOPPE_CHECK_NEAR (
    scalar_value (volume / (mat.leaves + mat.earth)), 1.f, .000001f);
  MOPPE_CHECK (mat.leaves > mat.earth * .06f);
  MOPPE_CHECK (mat.leaves < mat.earth * .55f);
  MOPPE_CHECK (mat.dry_mass () > .35f * u::kg);
  MOPPE_CHECK (mat.dry_mass () < 1.8f * u::kg);
  // A continuous mat broken by bare patches versus isolated colonies.
  MOPPE_CHECK (low_mat > pixels / 4 && low_mat < 2 * pixels / 3);
  MOPPE_CHECK (lichen > pixels / 100 && lichen < pixels / 6);
  MOPPE_CHECK (relief[0] > relief[1]);
  MOPPE_CHECK (relief[1] > 5 * pixels);
}

MOPPE_TEST (ground_gravel_conserves_volume_and_encodes_physical_slopes) {
  const auto atlas = render::make_ground_atlas ();
  const auto check = [&] (const render::GroundDeposit& bed, int row) {
    const auto pixel = [&] (int x, int y) {
      const int u = x + GroundAtlas::border + 2 * GroundAtlas::stride;
      const int v = y + GroundAtlas::border + row * GroundAtlas::stride;
      return atlas.pixels.data () + 4 * (v * GroundAtlas::width + u);
    };
    const meters_t pitch = bed.period / float (detail_size);
    const meters_t quantum = bed.height_range / 127.f;
    const auto slope_byte = [&] (int delta) {
      const auto rise = float (delta) * quantum;
      const auto slope = scalar_value (rise / (2.f * pitch));
      // Check the physical derivative without allowing saturation.
      return 128 + std::lround (63.f * slope);
    };
    int up = 0, down = 0, faces = 0, dark = 0, pale = 0;
    int clear = 0, shaded = 0;
    for (int y = 0; y < detail_size; ++y)
      for (int x = 0; x < detail_size; ++x) {
        const auto* p = pixel (x, y);
        const int du = *pixel (x + 1, y) - *pixel (x - 1, y);
        const int dv = *pixel (x, y + 1) - *pixel (x, y - 1);
        MOPPE_CHECK (p[1] == slope_byte (du));
        MOPPE_CHECK (p[2] == slope_byte (dv));
        if (p[0] > 128) {
          ++faces;
          up += p[0] - 128;
          dark += p[3] < 105;
          pale += p[3] > 160;
        } else {
          down += 128 - p[0];
          clear += p[3] == 128;
          shaded += p[3] < 128;
        }
      }

    constexpr int pixels = detail_size * detail_size;
    MOPPE_CHECK (up == down);
    MOPPE_CHECK (bed.exposed == float (up) * (pitch * pitch * quantum));
    MOPPE_CHECK (bed.buried > .9f * bed.exposed);
    MOPPE_CHECK (bed.buried < 1.2f * bed.exposed);
    MOPPE_CHECK (bed.grains > 9000 && 2 * bed.grains <= unsigned (faces));
    MOPPE_CHECK (faces > pixels / 3 && faces <= pixels / 2);
    MOPPE_CHECK (dark > faces / 20 && pale > faces / 20);
    MOPPE_CHECK (clear > pixels / 6 && shaded > pixels / 6);
  };
  MOPPE_CHECK (atlas.chips.period == 1.f * u::m);
  MOPPE_CHECK (atlas.chips.height_range == .024f * u::m);
  MOPPE_CHECK (atlas.fines.period == .25f * u::m);
  MOPPE_CHECK (atlas.fines.height_range == .006f * u::m);
  check (atlas.chips, 0);
  check (atlas.fines, 1);
  MOPPE_CHECK_NEAR (
    atlas.chips.mass ().numerical_value_in (u::kg), 3.87f, .05f);
  MOPPE_CHECK_NEAR (
    atlas.fines.mass ().numerical_value_in (u::kg), .050f, .001f);
}

MOPPE_TEST (wearing_course_keeps_mass_and_seats_the_stripe_on_the_stone) {
  const auto atlas = render::make_ground_atlas ();
  const auto& road = atlas.wearing;
  const auto& bed = road.stone;
  const auto read = [&] (int row, int x, int y) {
    const int u = x + GroundAtlas::border + 3 * GroundAtlas::stride;
    const int v = y + GroundAtlas::border + row * GroundAtlas::stride;
    return atlas.pixels.data () + 4 * (v * GroundAtlas::width + u);
  };
  constexpr auto pitch = render::WearingCourse::period / detail_size;
  constexpr auto film = render::WearingCourse::film_range / 255.f;
  const auto stone = bed.height_range / 127.f;
  unsigned up = 0, down = 0, applied = 0, bare = 0, covered = 0;
  unsigned peaks = 0, valleys = 0, high_paint = 0, low_paint = 0;
  int tallest = 0;
  for (int y = 0; y < detail_size; ++y)
    for (int x = 0; x < detail_size; ++x) {
      for (int row : { 0, 1 }) {
        const auto* p = read (row, x, y);
        const auto slope_byte = [&] (int dx, int dy) {
          const int dh =
            *read (row, x + dx, y + dy) - *read (row, x - dx, y - dy);
          const auto height = float (dh) * (row ? film : stone);
          return 128 + std::lround (63.f * scalar_value (height / (2 * pitch)));
        };
        MOPPE_CHECK (p[1] == slope_byte (1, 0));
        MOPPE_CHECK (p[2] == slope_byte (0, 1));
      }
      const int rise = *read (0, x, y) - 128;
      const auto* paint = read (1, x, y);
      up += std::max (0, rise);
      down += std::max (0, -rise);
      tallest = std::max (rise, tallest);
      applied += paint[0];
      bare += paint[0] == 0;
      covered += paint[3] == 255;
      MOPPE_CHECK ((paint[0] == 0) == (paint[3] == 0));
      if (rise > 3) {
        ++peaks;
        high_paint += paint[0];
      } else if (rise < 0) {
        ++valleys;
        low_paint += paint[0];
      }
    }
  constexpr int pixels = detail_size * detail_size;
  MOPPE_CHECK (bed.period == .5f * u::m && bed.grains > 10000);
  MOPPE_CHECK (up == down && up > pixels);
  MOPPE_CHECK (float (tallest) * stone < .0024f * u::m);
  MOPPE_CHECK (float (tallest) * stone > .0015f * u::m);
  MOPPE_CHECK (bed.exposed == float (up) * (pitch * pitch * stone));
  MOPPE_CHECK (bed.buried > road.rolled_in);
  MOPPE_CHECK (road.rolled_in > .75f * bed.exposed);
  MOPPE_CHECK_NEAR (bed.mass ().numerical_value_in (u::kg), .492f, .01f);
  MOPPE_CHECK_NEAR (road.mass ().numerical_value_in (u::kg), 8.65f, .02f);
  MOPPE_CHECK (bare > pixels / 20 && covered > 3 * pixels / 4);
  MOPPE_CHECK (peaks > pixels / 10 && valleys > pixels / 3);
  MOPPE_CHECK (double (high_paint) / peaks < .8 * low_paint / valleys);
  const auto remaining = float (applied) * (pitch * pitch * film);
  MOPPE_CHECK_NEAR (
    scalar_value (remaining / (road.deposited - road.abraded)), 1.f, .000001f);
  MOPPE_CHECK (road.paint_left () > .16f * u::kg);
  MOPPE_CHECK (road.paint_left () < .3f * u::kg);
}
