#include <moppe/render/grass_lod.hh>
#include <moppe/render/ground_detail.hh>
#include <moppe/render/texture_mips.hh>

#include <tests/test.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>

namespace {
  using namespace moppe;
  using render::GroundAtlas;
  using render::GroundDetail;

  constexpr int detail_size = GroundDetail::size;

  int lane (const GroundDetail& detail, int x, int y, int channel) {
    const int wx = (x + detail_size) % detail_size;
    const int wy = (y + detail_size) % detail_size;
    return detail.pixels[(std::size_t (wy) * detail_size + wx) * 4 + channel];
  }
}

MOPPE_TEST (grass_density_eases_resolution_steps_but_follows_the_lens) {
  render::GrassLod grass;
  const auto step = seconds (1.f / 60.f);
  const auto lens = 2.f * scale_factor[one];
  const auto initial = grass.focal (900.f * u::px, lens, step, false);
  MOPPE_CHECK (initial == 900.f * u::px);
  MOPPE_CHECK (grass.focal (900.f * u::px, 2.f * lens, step, false) ==
               initial * 2.f);
  auto focal = grass.focal (750.f * u::px, lens, step, false);
  MOPPE_CHECK (focal < initial && focal > 875.f * u::px);
  for (int i = 0; i < 40; ++i) {
    const auto next = grass.focal (750.f * u::px, lens, step, false);
    MOPPE_CHECK (next <= focal && next >= 750.f * u::px);
    focal = next;
  }
  MOPPE_CHECK_NEAR (pixels_value (focal), 750.f, 1.f);
  MOPPE_CHECK (grass.focal (900.f * u::px, lens, step, true) == initial);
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
  constexpr auto size = GroundAtlas::size;
  MOPPE_CHECK (atlas.pixels.size () == size * size * 4);
  const auto mips = render::build_rgba_mips (size, size, atlas.pixels, false);
  for (int level = 0; level < GroundAtlas::levels; ++level) {
    const auto& pixels = level == 0 ? atlas.pixels : mips[level - 1];
    const int stride = GroundAtlas::stride >> level;
    const int period = detail_size >> level;
    // At level six the two half-texel gutters meet exactly at
    // texel centres. One more level would leak adjacent materials.
    MOPPE_CHECK (stride > period);
    const auto pixel = [&] (int x, int y) {
      return pixels.data () + 4 * (y * (size >> level) + x);
    };
    for (int tile = 0; tile < 4; ++tile) {
      const int x = (tile % 2) * stride;
      const int y = (tile / 2) * stride;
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
    return atlas.pixels.data () + 4 * (v * GroundAtlas::size + u);
  };
  std::array<int, 4> coverage {};
  int low_mat = 0, lichen = 0;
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
  // A continuous mat broken by bare patches versus isolated colonies.
  MOPPE_CHECK (low_mat > pixels / 4 && low_mat < 2 * pixels / 3);
  MOPPE_CHECK (lichen > pixels / 100 && lichen < pixels / 6);
  MOPPE_CHECK (relief[0] > relief[1]);
  MOPPE_CHECK (relief[1] > 5 * pixels);
}
