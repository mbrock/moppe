#include <moppe/render/ground_detail.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <stdexcept>

namespace moppe::render {
  namespace {
    std::uint32_t
    detail_hash (std::uint32_t x, std::uint32_t y, std::uint32_t lane) {
      std::uint32_t h = x * 0x9e3779b9u ^ y * 0x85ebca6bu ^ lane * 0xc2b2ae35u;
      h ^= h >> 16;
      h *= 0x7feb352du;
      h ^= h >> 15;
      h *= 0x846ca68bu;
      h ^= h >> 16;
      return h;
    }

    proportion_t detail_unit (std::uint32_t h) {
      return float (h & 0xffffffu) / 16777216.0f * proportion[one];
    }

    int detail_wrap (int i, int period) {
      return ((i % period) + period) % period;
    }

    // A smooth step between two distances in cells.
    blend_weight_t detail_smoothstep (float low, float high, float x) {
      const float t = std::clamp ((x - low) / (high - low), 0.0f, 1.0f);
      return t * t * (3.0f - 2.0f * t) * blend_weight[one];
    }

    // Sixteen directions round the circle, written out so that no
    // platform's trigonometry has a say in the sheet.
    constexpr float detail_c = 0.9238795f, detail_s = 0.3826834f,
                    detail_d = 0.7071068f;
    constexpr std::array<std::array<float, 2>, 16> detail_directions { {
      { 1.0f, 0.0f },
      { detail_c, detail_s },
      { detail_d, detail_d },
      { detail_s, detail_c },
      { 0.0f, 1.0f },
      { -detail_s, detail_c },
      { -detail_d, detail_d },
      { -detail_c, detail_s },
      { -1.0f, 0.0f },
      { -detail_c, -detail_s },
      { -detail_d, -detail_d },
      { -detail_s, -detail_c },
      { 0.0f, -1.0f },
      { detail_s, -detail_c },
      { detail_d, -detail_d },
      { detail_c, -detail_s },
    } };

    struct DetailRelief {
      noise_signal_t value;
      grade_t du, dv;
    };

    // Gradient noise that repeats every `period` cells, and its slope a
    // cell, under a quintic fade so the slope has no creases, at a place
    // given as shares of the tile. Inside, the lattice's arithmetic is
    // the noise's own, in cells.
    DetailRelief detail_noise (proportion_t along_u,
                               proportion_t along_v,
                               int period,
                               std::uint32_t lane) {
      const float cells = float (period);
      const float x = along_u.numerical_value_in (one) * cells;
      const float y = along_v.numerical_value_in (one) * cells;
      const float fx = std::floor (x), fy = std::floor (y);
      const int ix = int (fx), iy = int (fy);
      const float tx = x - fx, ty = y - fy;
      const auto corner = [&] (int dx, int dy) {
        const std::uint32_t h =
          detail_hash (std::uint32_t (detail_wrap (ix + dx, period)),
                       std::uint32_t (detail_wrap (iy + dy, period)),
                       lane);
        return detail_directions[h & 15u];
      };
      const auto g00 = corner (0, 0), g10 = corner (1, 0);
      const auto g01 = corner (0, 1), g11 = corner (1, 1);
      const float a = g00[0] * tx + g00[1] * ty;
      const float b = g10[0] * (tx - 1.0f) + g10[1] * ty;
      const float c = g01[0] * tx + g01[1] * (ty - 1.0f);
      const float d = g11[0] * (tx - 1.0f) + g11[1] * (ty - 1.0f);
      const auto fade = [] (float t) {
        return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
      };
      const auto fade_slope = [] (float t) {
        return 30.0f * t * t * (t * (t - 2.0f) + 1.0f);
      };
      const float ux = fade (tx), uy = fade (ty);
      const float k = a - b - c + d;
      DetailRelief relief;
      relief.value =
        (a + ux * (b - a) + uy * (c - a) + ux * uy * k) * noise_signal[one];
      relief.du = (g00[0] + ux * (g10[0] - g00[0]) + uy * (g01[0] - g00[0]) +
                   ux * uy * (g00[0] - g10[0] - g01[0] + g11[0]) +
                   fade_slope (tx) * (b - a + uy * k)) *
                  grade[one];
      relief.dv = (g00[1] + ux * (g10[1] - g00[1]) + uy * (g01[1] - g00[1]) +
                   ux * uy * (g00[1] - g10[1] - g01[1] + g11[1]) +
                   fade_slope (ty) * (c - a + ux * k)) *
                  grade[one];
      return relief;
    }

    // The stone mosaic at a point in cells: the nearest stone's tone,
    // falling away over the stone's shoulder to nothing at the seam it
    // shares with its neighbours. The place is given as shares of the
    // tile; the mosaic's geometry inside is in cells.
    proportion_t detail_stone (proportion_t along_u, proportion_t along_v) {
      constexpr int cells = GroundDetail::cells;
      const float x = along_u.numerical_value_in (one) * float (cells);
      const float y = along_v.numerical_value_in (one) * float (cells);
      const int cx = int (std::floor (x)), cy = int (std::floor (y));
      // A stone's centre in cells, and the tone of its face.
      struct Site {
        std::array<float, 2> at;
        proportion_t tone;
      };
      const auto jitter = [] (std::uint32_t h) {
        return 0.9f * (detail_unit (h).numerical_value_in (one) - 0.5f);
      };
      const auto site = [&] (int dx, int dy) {
        const std::uint32_t wx = std::uint32_t (detail_wrap (cx + dx, cells));
        const std::uint32_t wy = std::uint32_t (detail_wrap (cy + dy, cells));
        return Site {
          { float (cx + dx) + 0.5f + jitter (detail_hash (wx, wy, 101u)),
            float (cy + dy) + 0.5f + jitter (detail_hash (wx, wy, 103u)) },
          detail_unit (detail_hash (wx, wy, 107u)),
        };
      };
      Site nearest {};
      float least = 1.0e9f;
      for (int dy = -2; dy <= 2; ++dy)
        for (int dx = -2; dx <= 2; ++dx) {
          const Site s = site (dx, dy);
          const float distance =
            (s.at[0] - x) * (s.at[0] - x) + (s.at[1] - y) * (s.at[1] - y);
          if (distance < least) {
            least = distance;
            nearest = s;
          }
        }
      // The seam is the nearest of the bisectors with every other site.
      float seam = 1.0e9f;
      for (int dy = -2; dy <= 2; ++dy)
        for (int dx = -2; dx <= 2; ++dx) {
          const Site s = site (dx, dy);
          const float ax = s.at[0] - nearest.at[0];
          const float ay = s.at[1] - nearest.at[1];
          const float span = std::sqrt (ax * ax + ay * ay);
          if (span < 1.0e-4f)
            continue;
          const float mx = 0.5f * (s.at[0] + nearest.at[0]) - x;
          const float my = 0.5f * (s.at[1] + nearest.at[1]) - y;
          seam = std::min (seam, (mx * ax + my * ay) / span);
        }
      const proportion_t darkest = GroundDetail::stone_floor;
      const proportion_t tone =
        darkest + (1.0f - darkest.numerical_value_in (one)) * nearest.tone;
      const blend_weight_t shoulder = detail_smoothstep (0.015f, 0.22f, seam);
      return tone * shoulder.numerical_value_in (one);
    }

    std::uint8_t detail_byte (float unit) {
      return std::uint8_t (
        std::lround (std::clamp (unit, 0.0f, 1.0f) * 255.0f));
    }
  }

  GroundDetail make_ground_detail () {
    constexpr int size = GroundDetail::size;
    constexpr std::array<int, 4> periods { 8, 16, 32, 64 };
    constexpr std::array<scale_factor_t, 4> weights {
      1.0f * scale_factor[one],
      0.75f * scale_factor[one],
      0.55f * scale_factor[one],
      0.4f * scale_factor[one],
    };
    const std::size_t count = std::size_t (size) * size;
    std::vector<noise_signal_t> grain (count);
    std::vector<grade_t> slope_u (count), slope_v (count);
    // A texel's centre as shares of the tile.
    const auto across = [] (int texel) {
      return (float (texel) + 0.5f) / float (size) * proportion[one];
    };

    // The sums run in double; a texel's lanes join them as stored.
    double sum = 0.0, squares = 0.0, steepness = 0.0;
    for (int y = 0; y < size; ++y)
      for (int x = 0; x < size; ++x) {
        const std::size_t at = std::size_t (y) * size + x;
        const proportion_t u = across (x), v = across (y);
        for (std::size_t octave = 0; octave < periods.size (); ++octave) {
          const DetailRelief relief =
            detail_noise (u, v, periods[octave], std::uint32_t (octave));
          grain[at] += weights[octave].numerical_value_in (one) * relief.value;
          slope_u[at] += relief.du;
          slope_v[at] += relief.dv;
        }
        const double g = grain[at].numerical_value_in (one);
        const double su = slope_u[at].numerical_value_in (one);
        const double sv = slope_v[at].numerical_value_in (one);
        sum += g;
        squares += g * g;
        steepness += su * su + sv * sv;
      }
    const double mean = sum / double (count);
    const noise_signal_t middle = float (mean) * noise_signal[one];
    const noise_signal_t deviation =
      float (std::sqrt (
        std::max (squares / double (count) - mean * mean, 1.0e-12))) *
      noise_signal[one];
    const grade_t rms =
      float (std::sqrt (std::max (steepness / double (2 * count), 1.0e-12))) *
      grade[one];

    GroundDetail detail;
    detail.pixels.resize (count * 4);
    for (int y = 0; y < size; ++y)
      for (int x = 0; x < size; ++x) {
        const std::size_t at = std::size_t (y) * size + x;
        std::uint8_t* pixel = detail.pixels.data () + at * 4;
        // Two and a half deviations either side of the mean fill the lane.
        pixel[0] = detail_byte (
          0.5f +
          ((grain[at] - middle) / (5.0f * deviation)).numerical_value_in (one));
        const grade_t unit =
          GroundDetail::slope_range.numerical_value_in (one) * rms;
        pixel[1] = detail_byte (
          0.5f + (0.5f * slope_u[at] / unit).numerical_value_in (one));
        pixel[2] = detail_byte (
          0.5f + (0.5f * slope_v[at] / unit).numerical_value_in (one));
        pixel[3] = detail_byte (
          detail_stone (across (x), across (y)).numerical_value_in (one));
      }
    return detail;
  }

  namespace {
    constexpr int ground_side = GroundDetail::size;
    constexpr int ground_pixels = ground_side * ground_side;
    // Stamps take two nine-bit coordinates from each hash.
    static_assert (ground_side == 512);
    constexpr unsigned ground_mask = ground_side - 1;

    // Integer texel coordinates wrap before a feature touches the tile.
    // Neighbours, centroids and all stamps therefore cross the repeat.
    std::size_t ground_texel (int x, int y) {
      return std::size_t (detail_wrap (y, ground_side)) * ground_side +
             detail_wrap (x, ground_side);
    }

    using GroundTile = std::vector<std::uint8_t>;

    // Put the continuous slope of the very same height field into GB.
    // The pair is biased so averaging four texels also averages the
    // normal's tilt. A holds the surface-specific pigment.
    void bake_slopes (GroundTile& tile,
                      scale_factor_t per_step = 1.f * scale_factor[one]) {
      std::array<std::uint8_t, 511> tilt;
      for (int d = -255; d <= 255; ++d) {
        const auto delta = std::lround (d * per_step.numerical_value_in (one));
        tilt[255 + d] = std::uint8_t (std::clamp (128L + delta, 0L, 255L));
      }
      const auto read = [&] (int x, int y) {
        return int (tile[4 * ground_texel (x, y)]);
      };
      for (int y = 0; y < ground_side; ++y)
        for (int x = 0; x < ground_side; ++x) {
          const auto offset = 4 * ground_texel (x, y);
          const auto du = read (x + 1, y) - read (x - 1, y);
          const auto dv = read (x, y + 1) - read (x, y - 1);
          tile[offset + 1] = tilt[255 + du];
          tile[offset + 2] = tilt[255 + dv];
        }
    }

    // Work in the detail lattice's texels. The same gradient sheet makes
    // two very different reliefs. Stretched, slightly folded octaves of
    // parallel mineral bands for the rock, and short grains, packed clods
    // and deep pores in the earth. The two rotate separately on the land.
    void ground_tiles (const GroundTile& noise,
                       GroundTile& earth,
                       GroundTile& slab) {
      const auto signal = [&] (int x, int y) {
        return (int (noise[4 * ground_texel (x, y)]) - 128) / 255.0f;
      };
      for (int y = 0; y < ground_side; ++y)
        for (int x = 0; x < ground_side; ++x) {
          const auto at = ground_texel (x, y);
          const auto silt = signal (3 * y, 3 * x);
          const auto crumbs = signal (7 * x - y, 7 * y + x);
          const auto dust =
            detail_unit (detail_hash (x, y, 331)).numerical_value_in (one) -
            0.5f;
          const auto pore = std::abs (signal (x + 5 * y, y - 5 * x));
          const auto clod = std::min (0.50f, 0.87f * pore + 0.28f * silt);
          earth[4 * at] = detail_byte (0.29f + 0.71f * clod + 0.28f * crumbs +
                                       0.22f * dust + 0.2f * signal (x, y));

          const auto warp = int (16.0f * signal (x, y));
          const auto band = signal (x, 5 * y + warp);
          const auto flake = signal (3 * x, 14 * y + warp * 2);
          const auto scratch = signal (x, 26 * y + warp * 3);
          slab[4 * at] = detail_byte (0.51f + 0.34f * band + 0.24f * flake +
                                      0.17f * scratch + 0.22f * dust +
                                      0.27f * signal (x - y, x + y));
        }
    }

    // A rosette of curled, tapered leaves. Keep the highest at each
    // point of the mat, so sample count along a leaf cannot change its
    // weight. The pigment stops where the leaf runs out of thickness.
    void root_mat (GroundTile& earth, RootMat& mat) {
      std::vector<std::uint8_t> depth (ground_pixels);
      for (int root = 0; root < 780; ++root) {
        const auto seed = detail_hash (root, 91, 13);
        const int ox = int (seed & ground_mask);
        const int oy = int ((seed >> 9) & ground_mask);
        const auto size = 0.65f + float (seed >> 18) / 24576.0f;
        const auto& lean = detail_directions[detail_hash (root, 93, 2) & 15u];
        for (int stem = 0; stem < 15; ++stem) {
          const auto h = detail_hash (root, stem, 368);
          const auto& d = detail_directions[h & 15u];
          const auto reach = size * (5.0f + float ((h >> 4) & 255u) / 24.0f);
          const auto bend = reach * (float ((h >> 12) & 255u) / 360.0f - 0.36f);
          const auto value = 0.48f + float (h >> 20) / 8192.0f;
          const auto thick = (.0016f + .0028f * value) * u::m;
          const auto units = meters_value (thick) / meters_value (mat.step);
          const int steps = int (reach * 1.6f);
          for (int i = 0; i <= steps; ++i) {
            const auto t = float (i) / steps;
            const auto along = reach * t;
            const auto arc = bend * t * t;
            const auto x = ox + d[0] * along - d[1] * arc + lean[0] * t * 3.0f;
            const auto y = oy + d[1] * along + d[0] * arc + lean[1] * t * 3.0f;
            const auto radius = (0.32f + 2.3f * t * (1.0f - t)) * size;
            const int cx = int (std::lround (x));
            const int cy = int (std::lround (y));
            for (int v = cy - 1; v <= cy + 1; ++v)
              for (int u = cx - 1; u <= cx + 1; ++u) {
                const auto dx = x - u;
                const auto dy = y - v;
                const auto dist = std::sqrt (dx * dx + dy * dy);
                const auto cover =
                  std::clamp (0.5f + radius - dist, 0.0f, 1.0f);
                const auto at = ground_texel (u, v);
                const auto height = std::uint8_t (std::lround (
                  cover * units * (0.51f + 1.96f * t * (1.f - t))));
                if (height > depth[at]) {
                  depth[at] = height;
                  earth[4 * at + 3] =
                    detail_byte (cover * value * (0.36f + 0.64f * t));
                }
              }
          }
        }
      }
      // The material survey already includes the mat. Divide that
      // measured volume between litter and mineral soil. Set aside
      // space for the stems, then lower the rest of the bed evenly
      // (less where the mineral crust is thin). Carry fractions so
      // the mean height survives exactly, down to the last quantum.
      const auto reserve = [] (unsigned h) { return std::min (h, 64u); };
      unsigned total = 0, leaves = 0, excess = 0, weight = 0;
      for (int i = 0; i < ground_pixels; ++i) {
        auto& h = earth[4 * i];
        total += h;
        leaves += depth[i];
        const auto room = std::min (int (h), 255 - depth[i]);
        excess += h - room;
        h = std::uint8_t (room);
        weight += reserve (h);
      }
      const unsigned lower = leaves - excess;
      if (!weight || lower > weight)
        throw std::logic_error ("ground mat exceeds its soil budget");
      std::uint64_t carry = weight / 2;
      for (int i = 0; i < ground_pixels; ++i) {
        auto& h = earth[4 * i];
        carry += lower * reserve (h);
        h = std::uint8_t (h + depth[i] - carry / weight);
        carry %= weight;
      }
      const auto unit = mat.pitch * mat.pitch * mat.step;
      mat.earth = float (total - leaves) * unit;
      mat.leaves = float (leaves) * unit;
    }

    // Lichen colonies spread out from a few centres. Lobes overlap round
    // a darker, older core. A second octave of fraying follows the stone.
    void lichen_rosettes (const GroundTile& noise, GroundTile& slab) {
      for (int colony = 0; colony < 27; ++colony) {
        const auto seed = detail_hash (colony, 71, 0);
        const int cx = int (seed & ground_mask);
        const int cy = int ((seed >> 9) & ground_mask);
        const int radius = 4 + int ((seed >> 18) % 17);
        for (int lobe = 0; lobe < 20; ++lobe) {
          const auto h = detail_hash (colony, lobe, 73);
          const auto& d = detail_directions[h & 15u];
          const auto reach = radius * float ((h >> 4) & 255u) / 256.0f;
          const int ox = cx + int (d[0] * reach);
          const int oy = cy + int (d[1] * reach);
          const int r = 2 + int ((h >> 12) % (radius / 2));
          for (int y = -r - 2; y <= r + 2; ++y)
            for (int x = -r - 2; x <= r + 2; ++x) {
              const auto at = ground_texel (ox + x, oy + y);
              const auto fray =
                noise[4 * ground_texel (12 * (ox + x), 12 * (oy + y))] / 84.0f;
              const auto inside =
                r - std::sqrt (float (x * x + y * y)) + fray - 1.0f;
              const auto age = std::min (1.0f, reach / radius);
              const auto pore =
                float (
                  noise[4 * ground_texel (5 * (ox + x), 5 * (oy + y)) + 3]) /
                255.0f;
              auto& value = slab[4 * at + 3];
              value =
                std::max (value,
                          detail_byte ((0.34f + 0.42f * age + 0.28f * pore) *
                                       std::clamp (inside, 0.0f, 1.0f)));
            }
        }
      }
      for (int i = 0; i < ground_pixels; ++i)
        slab[4 * i] =
          std::uint8_t (std::min (255, slab[4 * i] + slab[4 * i + 3] / 5));
    }

    enum class Scatter { Leaf, Straw, Chip };

    // Coverage and contact shade travel together down the mip chain.
    // Pale folded birch leaves, bent stalks and angular shale fragments
    // have independent silhouettes and can take different local colours.
    void scatter_layer (GroundTile& debris, Scatter kind, int count) {
      const auto channel = static_cast<unsigned> (kind);
      for (int i = 0; i < count; ++i) {
        const auto h = detail_hash (i, channel, 241);
        const auto variation = detail_hash (i, channel, 367);
        const auto& d = detail_directions[h & 15u];
        const int cx = int ((h >> 4) & ground_mask);
        const int cy = int ((h >> 13) & ground_mask);
        const auto f = detail_unit (variation).numerical_value_in (one);
        const auto tone = 0.45f + 0.55f * float (h >> 22) / 1024.0f;
        // Most fragments are grit. A few have enough of a flat
        // face left for the sunlight to pick out a bevel.
        const auto radius =
          kind == Scatter::Chip ? 0.85f + 8.7f * f * f * f : 3.2f + 7.3f * f;
        const auto width = kind == Scatter::Straw
                             ? 0.25f + 0.34f * tone
                             : radius * (0.27f + 0.4f * tone);
        const int reach = int (radius) + 3;
        for (int y = -reach; y <= reach; ++y)
          for (int x = -reach; x <= reach; ++x) {
            const auto u = (x * d[0] + y * d[1]) / radius;
            const auto v = (y * d[0] - x * d[1]);
            auto light = tone;
            auto edge = (1.0f - std::abs (u)) * radius;
            if (kind == Scatter::Leaf) {
              // An off-centre midrib, pointed tip and a broader heel.
              const auto rib = std::abs (v + u * u * 0.85f);
              const auto taper =
                std::min (0.91f - 0.91f * u, 1.38f * (1.0f - u * u));
              const auto serration = ((x + 2 * y) & 3) * 0.17f;
              edge = std::min (edge, width * taper - rib - serration);
              light *= rib < 0.48f ? 1.3f : (v < 0.0f ? 0.78f : 1.0f);
            } else if (kind == Scatter::Straw) {
              const auto arch = u * u * (1.8f * tone - 0.48f);
              edge = std::min (edge, width - std::abs (v - arch));
            } else {
              // A clipped corner, a bevel, then a different plane.
              const auto flank = std::abs (v / width + 0.27f * u);
              edge = std::min (
                edge,
                width * std::min (1.0f - flank, 1.48f - flank - std::abs (u)));
              light *= 0.78f + 0.18f * u + (edge < 0.82f ? 0.29f : 0.0f);
              if (v > width * (0.25f - 0.72f * u))
                light *= 0.73f;
            }
            if (edge < -1.7f)
              continue;
            const auto at = ground_texel (cx + x, cy + y);
            auto* p = &debris[4 * at];
            const auto cover = std::clamp (edge + 0.5f, 0.0f, 1.0f);
            p[channel] = std::max (p[channel], detail_byte (cover * light));
            const auto toe = kind == Scatter::Straw ? 0.55f + 0.58f * edge
                                                    : 0.86f + 0.55f * edge;
            p[3] = std::max (p[3], detail_byte ((1.0f - cover) * toe));
          }
      }
    }

    // A solid has an upper fracture and a buried heel. Rasterise both
    // in the same height quanta as the texture. A candidate either fits
    // in full, across the seam too, or stays out of the volume account.
    struct GrainColumn {
      std::uint32_t at;
      std::uint8_t rise, tone, shade;
    };

    struct GrainMeasure {
      unsigned area = 0, exposed = 0, buried = 0;
    };

    // Clip a slanted flake by two pairs of oblique joint planes, then
    // split its crown into two inclined faces. U and V are local
    // coordinates in multiples of the grain's two radii.
    GrainMeasure grain_shape (std::vector<GrainColumn>& columns,
                              const GroundTile& tile,
                              int cx,
                              int cy,
                              meters_t radius,
                              meters_t texel,
                              meters_t quantum,
                              unsigned seed) {
      columns.clear ();
      const auto pick = [seed] (unsigned lane) {
        return detail_unit (detail_hash (seed, lane, 817))
          .numerical_value_in (one);
      };
      const auto& d = detail_directions[seed & 15u];
      const auto swivel = .39f * (pick (1) - .5f);
      const auto du = d[0] - swivel * d[1], dv = d[1] + swivel * d[0];
      const meters_t ox = (pick (2) - .5f) * texel;
      const meters_t oy = (pick (3) - .5f) * texel;
      const meters_t half = radius * (.48f + .44f * pick (4));
      const auto cut = .58f + .32f * pick (5);
      const auto heel = .57f + .24f * pick (6);
      const magnitude_t split = .58f * (pick (7) - .5f) * one;
      const meters_t tilt = .44f * (pick (8) - .5f) * half;
      const meters_t crown = (.38f + .54f * pick (9)) * half;
      const meters_t root = (.46f + .29f * pick (10)) * half;
      const auto tone = 91.f + 83.f * pick (11);
      const int reach =
        int (std::ceil (1.36f * scalar_value (radius / texel) + 1.5f));
      GrainMeasure measure;
      for (int y = -reach; y <= reach; ++y)
        for (int x = -reach; x <= reach; ++x) {
          const meters_t dx = x * texel - ox, dy = y * texel - oy;
          const magnitude_t u = (dx * du + dy * dv) / radius;
          const magnitude_t v = (dy * du - dx * dv) / half;
          const magnitude_t side = std::max (abs (u), abs (v));
          const magnitude_t front = abs (cut * u + .69f * v + .31f * split);
          const magnitude_t back = abs (heel * v - .76f * u - .27f * split);
          const meters_t rim =
            half * (1.f - scalar_value (std::max ({ side, front, back })));
          if (rim <= -.75f * texel)
            continue;
          const auto at = std::uint32_t (4 * ground_texel (cx + x, cy + y));
          const magnitude_t cleft = v - .42f * u - split;
          const meters_t face = crown + tilt * scalar_value (u) -
                                .24f * half * scalar_value (abs (cleft));
          const meters_t height = std::min (rim, std::max (.08f * half, face));
          const int rise = int (scalar_value (height / quantum) + .5f);
          if (rise < 1) {
            const auto toe =
              std::clamp (7.f + 9.f * scalar_value (rim / texel), 0.f, 7.f);
            columns.push_back ({ at, 0, 0, std::uint8_t (toe) });
            continue;
          }
          if (tile[at])
            return {};
          const meters_t depth = std::min (rim, root);
          const auto mineral = tone + (cleft > magnitude_t {} ? 11.f : -4.f);
          const auto light =
            113.f + (mineral - 113.f) * std::min (1.f, .2f * rise);
          columns.push_back (
            { at, std::uint8_t (rise), std::uint8_t (light), 0 });
          ++measure.area;
          measure.exposed += rise;
          measure.buried += unsigned (scalar_value (depth / quantum) + .5f);
        }
      return measure;
    }

    GroundTile deposit_gravel (const GroundTile& noise,
                               GroundDeposit& bed,
                               unsigned salt,
                               cubic_meters_t* rolled_in = nullptr) {
      const meters_t pitch = bed.period / float (ground_side);
      const meters_t quantum = bed.height_range / 127.f;
      const cubic_meters_t unit = pitch * pitch * quantum;
      GroundTile tile (4 * ground_pixels);
      std::vector<GrainColumn> columns;
      columns.reserve (768);
      GrainMeasure total;
      unsigned settled = 0;

      // Random positions, largest first. The smaller fractions settle
      // into the gaps. A finite number of throws bounds startup work
      // even in a full pocket. The finer bed has fewer coarse grains.
      const auto scatter = [&] (int n, int lane, meters_t low, meters_t high) {
        for (int i = 0; i < n; ++i) {
          const auto h = detail_hash (i, salt, lane);
          const int x = int (h & ground_mask);
          const int y = int ((h >> 9) & ground_mask);
          const auto at = 4 * ground_texel (x, y);
          if (tile[at] || (!rolled_in && (h >> 24) > 48u + noise[at]))
            continue;
          const auto size = float ((h >> 18) & 63u) / 63.f;
          const auto g = grain_shape (columns,
                                      tile,
                                      x,
                                      y,
                                      low + (high - low) * size,
                                      pitch,
                                      quantum,
                                      detail_hash (salt, lane, i));
          // Keep half the matrix open. At most fifteen height quanta
          // of solid per unit area can be worked into this layer.
          if (g.area < 2 || total.area + g.area > ground_pixels / 2 ||
              total.exposed + total.buried + g.exposed + g.buried >
                15u * ground_pixels)
            continue;
          for (const auto& c : columns) {
            if (c.rise) {
              // A roller beds the upper faces into the mastic.
              // Limit their exposure to about 2 mm. Keep the two
              // fracture planes, including their different shades.
              unsigned rise = c.rise;
              if (rolled_in) {
                rise = std::min (17u + (noise[c.at] >> 5), 1u + 2u * rise / 5u);
                settled += c.rise - rise;
              }
              tile[c.at] = std::uint8_t (rise);
              tile[c.at + 3] = c.tone;
            } else {
              auto& shade = tile[c.at + 1];
              shade = std::max (shade, c.shade);
            }
          }
          total.area += g.area;
          total.exposed += g.exposed;
          total.buried += g.buried;
          ++bed.grains;
        }
      };
      if (rolled_in) {
        scatter (320, 1, 4.7f * pitch, 8.2f * pitch);
        scatter (2100, 2, 2.7f * pitch, 4.7f * pitch);
        scatter (8500, 3, 1.8f * pitch, 3.2f * pitch);
        scatter (51000, 4, .94f * pitch, 1.8f * pitch);
        total.exposed -= settled;
        total.buried += settled;
        *rolled_in = float (settled) * unit;
      } else {
        const bool fine = bed.period < .5f * u::m;
        scatter (fine ? 42 : 115, 1, 7.f * pitch, 11.5f * pitch);
        scatter (fine ? 520 : 910, 2, 4.f * pitch, 7.f * pitch);
        scatter (fine ? 5700 : 4900, 3, 2.f * pitch, 4.f * pitch);
        scatter (fine ? 39000 : 28000, 4, 1.05f * pitch, 2.f * pitch);
      }
      bed.exposed = float (total.exposed) * unit;
      bed.buried = float (total.buried) * unit;

      // Fine earth has washed out, especially around the feet. Spread
      // the missing volume over the matrix, carrying the remainder so
      // the signed relief sums to exactly zero even after quantisation.
      // Weights 8..22 and the fill limits above cap the cut at 83.
      unsigned weight = 0;
      for (int i = 0; i < 4 * ground_pixels; i += 4)
        if (!tile[i]) {
          tile[i + 3] = std::uint8_t (128 - 2 * tile[i + 1]);
          tile[i + 1] += 8 + noise[i] / 32;
          weight += tile[i + 1];
        }
      unsigned carry = weight / 2;
      for (int i = 0; i < 4 * ground_pixels; i += 4) {
        if (tile[i]) {
          tile[i] += 128;
        } else {
          carry += total.exposed * tile[i + 1];
          tile[i] = std::uint8_t (128 - carry / weight);
          carry %= weight;
        }
      }
      bake_slopes (tile,
                   63.f * scalar_value (quantum / (2.f * pitch)) *
                     scale_factor[one]);
      return tile;
    }

    // The paint is a second solid, registered to the stone underneath.
    // It pools in depressions. A wheel first rubs it off the projecting
    // faces. Where adhesion fails, flakes come away in whole islands.
    // Count application and abrasion before filtering the remainder.
    GroundTile line_paint (const GroundTile& course,
                           const GroundTile& noise,
                           WearingCourse& road) {
      constexpr auto pitch = WearingCourse::period / float (ground_side);
      constexpr auto quantum = WearingCourse::film_range / 255.f;
      constexpr cubic_meters_t unit = pitch * pitch * quantum;
      unsigned laid = 0, worn = 0;
      GroundTile paint (4 * ground_pixels);
      for (int i = 0; i < 4 * ground_pixels; i += 4) {
        const int crown = int (course[i]) - 128;
        const int speck = int (detail_hash (i, 8317, 63) >> 27);
        const int pool = std::clamp (-2 * crown, -25, 30);
        const int load = 109 + pool + noise[i] / 11;
        const int scuff = 9 + 3 * std::max (0, crown) + speck;
        const int peel = std::max (0, int (noise[i + 3]) - 172);
        const int loss = std::min (load, scuff + 2 * peel);
        const int left = load - loss;
        laid += unsigned (load);
        worn += unsigned (loss);
        paint[i] = std::uint8_t (left);
        paint[i + 3] = std::uint8_t (std::min (255, left * 12));
      }
      road.deposited = float (laid) * unit;
      road.abraded = float (worn) * unit;
      bake_slopes (paint,
                   63.f * scalar_value (quantum / (2.f * pitch)) *
                     scale_factor[one]);
      return paint;
    }

    void
    atlas_tile (GroundAtlas& atlas, const GroundTile& tile, int col, int row) {
      constexpr int side = GroundAtlas::stride;
      constexpr int pad = GroundAtlas::border;
      for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x) {
          const auto source = ground_texel (x - pad, y - pad);
          const auto dest =
            (y + row * side) * GroundAtlas::width + x + col * side;
          std::copy_n (
            tile.data () + 4 * source, 4, atlas.pixels.data () + 4 * dest);
        }
    }
  }

  GroundAtlas make_ground_atlas () {
    const auto detail = make_ground_detail ();
    GroundAtlas atlas;
    atlas.pixels.resize (4 * GroundAtlas::width * GroundAtlas::height);
    atlas_tile (atlas, detail.pixels, 0, 0);
    GroundTile earth (4 * ground_pixels), slab (4 * ground_pixels);
    ground_tiles (detail.pixels, earth, slab);
    root_mat (earth, atlas.mat);
    lichen_rosettes (detail.pixels, slab);
    bake_slopes (earth);
    bake_slopes (slab);
    atlas_tile (atlas, earth, 1, 0);
    atlas_tile (atlas, slab, 0, 1);
    GroundTile debris (4 * ground_pixels);
    scatter_layer (debris, Scatter::Leaf, 55);
    scatter_layer (debris, Scatter::Straw, 2080);
    scatter_layer (debris, Scatter::Chip, 875);
    atlas_tile (atlas, debris, 1, 1);
    atlas_tile (atlas, deposit_gravel (detail.pixels, atlas.chips, 239), 2, 0);
    atlas_tile (atlas, deposit_gravel (detail.pixels, atlas.fines, 887), 2, 1);
    auto& road = atlas.wearing;
    const auto course =
      deposit_gravel (detail.pixels, road.stone, 947, &road.rolled_in);
    atlas_tile (atlas, course, 3, 0);
    atlas_tile (atlas, line_paint (course, detail.pixels, road), 3, 1);
    return atlas;
  }
}
