#include <moppe/render/weave.hh>

#include <moppe/gfx/signal.hh>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace moppe::render {
  namespace {
    namespace weave {
      // Noise coordinates below are in laps of the same swatch. Every
      // feature, down to a fibre, is anchored to the material rather than
      // to the resolution of the texture being made.
      magnitude_t fraction (magnitude_t x) {
        return x - std::floor (scalar_value (x));
      }

      magnitude_t ramp (magnitude_t lo, magnitude_t hi, magnitude_t x) {
        return smoothstep (
          scalar_value (lo), scalar_value (hi), scalar_value (x));
      }

      struct Point {
        int i, j;
        proportion_t u, v;
      };

      // Reuse lattice knots along whole yarns. The extra row and column
      // are the first row and column again, even on a non-square lattice.
      class Grain {
        struct Knot {
          int first;
          blend_weight_t blend;
        };
        static Knot knot (proportion_t s, int cells) {
          const auto q = s.numerical_value_in (one) * cells;
          const int k = std::min (int (q), cells - 1);
          return { k, smoothstep (0.f, 1.f, q - k) * blend_weight[one] };
        }

        magnitude_t interpolate (Knot x, Knot y) const {
          const auto* p = &m_knots[y.first * (m_columns + 1) + x.first];
          const auto* q = p + m_columns + 1;
          const auto a = x.blend.numerical_value_in (one);
          const auto low = p[0] + a * (p[1] - p[0]);
          const auto high = q[0] + a * (q[1] - q[0]);
          return quantity_cast<moppe::dimensionless> (
            low + y.blend.numerical_value_in (one) * (high - low));
        }

      public:
        Grain (int n, int columns, int rows, std::uint32_t lane)
            : m_columns (columns), m_rows (rows),
              m_knots ((columns + 1) * (rows + 1)), m_x (n), m_y (n) {
          // Regular samples share their interpolation weights with the
          // rest of a scanline. Warped grain takes the direct path.
          const auto step = 1.f * proportion[one] / n;
          for (int i = 0; i < n; ++i) {
            const auto t = (i + .5f) * step;
            m_x[i] = knot (t, columns);
            m_y[i] = knot (t, rows);
          }
          for (int j = 0; j <= rows; ++j)
            for (int i = 0; i <= columns; ++i) {
              const auto id =
                lattice_hash (i == columns ? 0 : i, j == rows ? 0 : j, lane);
              m_knots[j * (columns + 1) + i] =
                (2.f * unit_hash (id) - 1.f) * noise_signal[one];
            }
        }

        auto operator() (magnitude_t u, magnitude_t v) const {
          return interpolate (knot (quantity_cast<proportion> (u), m_columns),
                              knot (quantity_cast<proportion> (v), m_rows));
        }

        auto operator() (Point q) const {
          return interpolate (m_x[q.i], m_y[q.j]);
        }

      private:
        int m_columns, m_rows;
        std::vector<noise_signal_t> m_knots;
        std::vector<Knot> m_x, m_y;
      };

      // Broad-band linear tint. Warm fibres take up less blue light,
      // cold highlights less red. Keep isolated thread tips off white.
      DisplayColor dye (magnitude_t value, magnitude_t warmth) {
        return { std::clamp (scalar_value (value + warmth), 0.f, 1.42f),
                 std::clamp (scalar_value (value), 0.f, 1.42f),
                 std::clamp (scalar_value (value - warmth), 0.f, 1.42f) };
      }

      struct Fabric {
        SurfaceDetail kind;
        int n, ends, picks;
        Grain bow { n, 7, 5, 10 }, skew { n, 4, 8, 11 }, wash { n, 13, 12, 12 };
        Grain warp, fill;
        Grain twist { n, 269, 71, 15 }, nap { n, 413, 389, 16 };

        Fabric (int n, SurfaceDetail k)
            : kind (k), n (n), ends (k == SurfaceDetail::Linen ? 142 : 164),
              picks (k == SurfaceDetail::Linen ? 112 : 140),
              warp (n, ends, 11, 13), fill (n, 15, picks, 14) {}

        // A flattened elliptical yarn section. Between crossings a pair
        // of threads beds into the gap left by the opposing pair.
        static auto arch (magnitude_t u) {
          const auto q = fraction (u);
          return 4.f * q * (1.f - q);
        }

        auto shed (magnitude_t x, magnitude_t y) const {
          if (kind == SurfaceDetail::Twill) {
            // Every pick advances the over-three, under-one crossing
            // by one end. The pale weft peeks through on the diagonal.
            const auto across = fraction (.25f * (x + y));
            const auto arc = abs (across - .5f);
            return 1.f - 2.f * ramp (.24f, .48f, arc);
          }
          const auto phase = kind == SurfaceDetail::Linen ? .5f : .25f;
          const auto wave = [phase] (magnitude_t q) {
            const auto t = 1.f - 4.f * abs (fraction (phase * q + .25f) - .5f);
            return t * (1.5f - .5f * t * t);
          };
          return wave (x) * wave (y);
        }

        SurfaceTexel operator() (Point uv) const {
          const auto u = quantity_cast<moppe::dimensionless> (uv.u),
                     v = quantity_cast<moppe::dimensionless> (uv.v);
          const bool linen = kind == SurfaceDetail::Linen;
          const bool denim = kind == SurfaceDetail::Twill;
          // A little wandering of the threads, plus local changes in
          // diameter where fibres bunch up in the spun flax.
          const auto warp_slub = warp (uv);
          const auto fill_slub = fill (uv);
          const auto bend = bow (uv), bias = skew (uv);
          const auto flex = linen ? .74f : .44f;
          const auto x = ends * u + flex * bend + .115f * warp_slub;
          const auto y = picks * v + flex * bias + .115f * fill_slub;
          const auto round = [this, linen] (magnitude_t t, magnitude_t slub) {
            const auto broad = kind == SurfaceDetail::Canvas
                                 ? .58f * arch (t) + .42f * arch (.5f * t)
                                 : arch (t);
            return (.41f + .59f * broad) *
                   (1.f + (linen ? .281f : .177f) * slub);
          };
          const auto a = round (x, warp_slub);
          const auto b = round (y, fill_slub);
          const auto lift = (linen ? .23f : .33f) * shed (x, y);
          const auto top = std::max (a + lift, b - lift);
          const auto vertical = ramp (-.44f, .44f, a - b + 2.f * lift);
          const auto dyeing = wash (uv);
          const auto lint = nap (uv);
          const auto strand = fill_slub + vertical * (warp_slub - fill_slub);
          const auto ply = twist (fraction (u + v), fraction (v - u));
          const auto groove = 1.f - ramp (.38f, 1.02f, top);
          const auto shift =
            (denim ? .237f : .131f) * ((denim ? .734f : .5f) - vertical);
          const auto shade = 1.009f + shift + .116f * strand + .073f * dyeing +
                             .092f * lint + .039f * ply - .066f * groove;
          const auto thickness = (linen   ? .158f
                                  : denim ? .171f
                                          : .219f) *
                                 .001f * u::m;
          return { dye (shade, .017f * strand + .008f * dyeing + .15f * shift),
                   .047f * lint + .068f * dyeing + .069f * groove +
                     .179f * shift,
                   thickness * (top - .86f + .14f * ply + .21f * lint +
                                .23f * bend + .19f * bias),
                   (1.f - .215f * groove) * proportion[one] };
        }
      };

      struct Hide {
        // The grain of a hide is a network of shallow creases between
        // irregular, slightly domed patches. Give each a different finish.
        struct Cell {
          magnitude_t x, y, patina;
        };
        static constexpr int cols = 68, rows = 42;
        std::vector<Cell> cells;
        int n;
        Grain stretch { n, 12, 9, 20 }, folds { n, 9, 11, 21 };
        Grain lines { n, 77, 65, 22 }, pores { n, 179, 147, 23 };
        Grain scuff { n, 325, 293, 24 }, stain { n, 6, 5, 25 };

        explicit Hide (int n) : n (n) {
          cells.reserve ((rows + 2) * (cols + 2));
          for (int y = -1; y <= rows; ++y)
            for (int x = -1; x <= cols; ++x) {
              const auto id =
                lattice_hash ((x + cols) % cols, (y + rows) % rows, 26);
              cells.push_back ({ x + .11f + .78f * hash_lane (id, 1),
                                 y + .11f + .78f * hash_lane (id, 2),
                                 hash_lane (id, 3) - .5f });
            }
        }

        SurfaceTexel operator() (Point uv) const {
          const auto u = quantity_cast<moppe::dimensionless> (uv.u),
                     v = quantity_cast<moppe::dimensionless> (uv.v);
          const auto fine = lines (uv);
          const auto p = stretch (uv), q = folds (uv);
          const auto x = cols * fraction (u + (.73f * p + .237f * fine) / cols);
          const auto y = rows * fraction (v + (.77f * q - .169f * fine) / rows);
          magnitude_t first = 8.f * one, second = first, worn {};
          for (int j = 0; j < 3; ++j) {
            const Cell* c =
              &cells[(std::min (int (scalar_value (y)), rows - 1) + j) *
                       (cols + 2) +
                     std::min (int (scalar_value (x)), cols - 1)];
            for (int i = 0; i < 3; ++i) {
              const auto dx = x - c[i].x, dy = y - c[i].y;
              const auto d = dx * dx + dy * dy + .163f * (.5f - c[i].patina);
              worn = d < first ? c[i].patina : worn;
              second = std::min (second, std::max (first, d));
              first = std::min (first, d);
            }
          }
          const auto gap = sqrt (second) - sqrt (first);
          const auto crease =
            (1.f - ramp (.008f, .185f, gap)) * (.77f + .36f * fine);
          const auto pit = ramp (.32f, .94f, pores (uv));
          const auto rub = scuff (uv), tan = stain (uv);
          const auto valley = .53f * crease + .40f * pit;
          const auto tone =
            1.018f + .061f * worn + .102f * tan + .054f * rub - .147f * valley;
          return { dye (tone, .036f * tan + .012f * valley),
                   .114f * valley + .046f * fine - .11f * worn,
                   (.075f * p + .064f * q + .061f * fine + .038f * rub -
                    .136f * valley - .060f * first) *
                     .001f * u::m,
                   (1.f - .247f * valley) * proportion[one] };
        }
      };

      struct Steel {
        int n;
        Grain draw { n, 4, 194, 31 }, brush { n, 21, 437, 32 };
        Grain polish { n, 7, 27, 33 }, scratches { n, 13, 144, 34 };
        Grain speck { n, 323, 401, 35 };

        SurfaceTexel operator() (Point uv) const {
          const auto u = quantity_cast<moppe::dimensionless> (uv.u),
                     v = quantity_cast<moppe::dimensionless> (uv.v);
          const Point vu { uv.j, uv.i, uv.v, uv.u };
          // Brushing changes the width of the highlight more than it
          // changes the colour. Sparse handling marks cross the polish.
          const auto stroke = draw (vu);
          const auto edge = brush (vu);
          const auto frost = polish (vu);
          const auto rake = 2.f * u - v + .005f * frost;
          const auto nick = ramp (.73f, .97f, scratches (v, fraction (rake)));
          const auto tooth = .59f * stroke + .41f * edge;
          const auto cut = .045f * speck (uv) + .11f * tooth - .105f * nick;
          return { dye (1.f + cut + .026f * frost, -.009f * frost),
                   .16f * tooth + .059f * frost + .11f * nick,
                   (.022f * tooth + .034f * cut - .029f * nick) * .001f * u::m,
                   (1.f - .107f * nick) * proportion[one] };
        }
      };

      // Cast against boards. Rain darkens a few tracks in the cement
      // skin. Broken air pockets expose rough, darker aggregate. The
      // same cavities affect the normal and the diffuse light.
      struct Concrete {
        int n;
        Grain lime { n, 5, 6, 51 }, wash { n, 21, 3, 52 };
        Grain bleed { n, 83, 7, 53 }, sand { n, 433, 401, 54 };
        Grain gravel { n, 163, 183, 55 }, holes { n, 244, 217, 56 };
        Grain mortar { n, 44, 49, 57 };

        SurfaceTexel operator() (Point uv) const {
          const auto v = quantity_cast<moppe::dimensionless> (uv.v);
          const auto air = ramp (.55f, .93f, holes (uv) + .13f * sand (uv));
          const auto pore = ramp (.72f, .94f, mortar (uv));
          const auto track = ramp (.12f, .83f, wash (uv) + .47f * bleed (uv));
          const auto form = fraction (8.f * v + .005f * mortar (uv));
          const auto seam = 1.f - ramp (.003f, .029f, abs (form - .5f));
          const auto pit = .81f * air + .54f * pore;
          const auto chips = .62f * gravel (uv) + .38f * sand (uv);
          const auto stain = .18f * track + .082f * seam;
          const auto tone = 1.03f + .116f * lime (uv) + .084f * mortar (uv) +
                            .24f * chips - .47f * pit - stain;
          return { dye (tone, .036f * lime (uv) + .11f * stain),
                   .12f * pit + .095f * chips - .042f * track,
                   (.71f * chips + .15f * mortar (uv) - 1.39f * pit -
                    .41f * seam) *
                     u::mm,
                   (1.f - .39f * pit - .12f * seam) * proportion[one] };
        }
      };

      // Uneven zinc bloom on a rolled section. Most of the variation
      // is in the width of the reflection, with very little relief.
      struct Zinc {
        int n;
        Grain frost { n, 106, 92, 61 }, grain { n, 383, 403, 62 };
        Grain oxide { n, 9, 13, 63 }, roll { n, 13, 161, 64 };

        SurfaceTexel operator() (Point uv) const {
          const auto flake = ramp (-.22f, .22f, frost (uv)) - .5f;
          const auto tooth =
            .59f * flake + .26f * grain (uv) + .15f * roll (uv);
          const auto film = oxide (uv);
          return { dye (1.f + .14f * tooth + .075f * film, -.026f * film),
                   .25f * tooth + .089f * film,
                   (.051f * tooth + .016f * film) * u::mm,
                   1.f * proportion[one] };
        }
      };

      struct Timber {
        int n;
        Grain wave { n, 4, 3, 40 }, grain { n, 17, 4, 41 };
        Grain pores { n, 317, 37, 42 }, fibre { n, 173, 9, 43 };
        Grain sun { n, 15, 5, 44 }, flecks { n, 289, 163, 45 };

        SurfaceTexel operator() (Point uv) const {
          const auto u = quantity_cast<moppe::dimensionless> (uv.u),
                     v = quantity_cast<moppe::dimensionless> (uv.v);
          // The fibres turn around a small branch. Both the deflection
          // and the growth rings return to the undisturbed grain well
          // inside the tile.
          const auto wide = wave (uv), narrow = grain (uv);
          const auto dx = u - .347f,
                     dy = .65f * (v - .638f) + .17f * dx + .022f * narrow;
          const auto r2 = dx * dx + dy * dy;
          const auto bend = 1.f - ramp (0.f, .012f, r2);
          const auto knot = 1.f - ramp (.00019f, .0016f, r2);
          const auto across =
            u - .53f * dx * bend + .044f * wide + .009f * narrow;
          const auto strip = fibre (fraction (across), v);
          const auto year = 61.f * across + .12f * strip;
          const auto ring = fraction (year + knot * 3450.f * r2);
          const auto late =
            ramp (.23f, .86f, ring) * (1.f - ramp (.8f, 1.f, ring));
          const auto pore = ramp (.38f, .98f, pores (fraction (across), v));
          const auto worn = sun (uv), flake = flecks (uv);
          const auto shade = .08f * worn + .073f * strip + .049f * flake -
                             .207f * (late - .37f) - .117f * pore - .19f * knot;
          return { dye (1.f + shade, .036f * (late - .36f) - .015f * flake),
                   .092f * pore + .06f * flake - .082f * (late - .36f),
                   (.136f * wide + .095f * narrow + .049f * strip +
                    .038f * flake + .083f * late - .112f * pore) *
                     .001f * u::m,
                   (1.f - .18f * pore - .043f * knot) * proportion[one] };
        }
      };

      // Small preview tiles integrate several samples per texel. At atlas
      // resolution the lattice is designed for one sample per texel.
      void fill (std::span<SurfaceTexel> tile, int size, const auto& pattern) {
        const auto count = pattern.n / size;
        const auto dx = 1.f * proportion[one] / pattern.n;
        const auto sample = [&] (int i, int j) {
          return pattern (Point { i, j, (i + .5f) * dx, (j + .5f) * dx });
        };
        const auto weight = 1.f / (count * count);
        auto height = 0. * u::m;
        for (int j = 0; j < size; ++j)
          for (int i = 0; i < size; ++i) {
            auto& out = tile[j * size + i];
            if (count == 1) {
              out = sample (i, j);
              height += out.height;
              continue;
            }
            out = { {}, {}, {}, {} };
            for (int y = 0; y < count; ++y)
              for (int x = 0; x < count; ++x) {
                const auto p = sample (i * count + x, j * count + y);
                for (int c = 0; c < 3; ++c)
                  out.tint[c] += p.tint[c] * weight;
                out.height += p.height * weight;
                out.roughness += p.roughness * weight;
                out.cavity += p.cavity * weight;
              }
            // Renormalise tiny floating point overshoots in the box sum.
            out.cavity = std::min (out.cavity, 1.f * proportion[one]);
            height += out.height;
          }
        const auto mean = mp_units::value_cast<float> (height / tile.size ());
        for (auto& p : tile)
          p.height -= mean;
      }
    }
  }

  void weave_tile (SurfaceDetail kind, std::span<SurfaceTexel> tile, int size) {
    if (size <= 0 || tile.size () != std::size_t (size) * size)
      throw std::invalid_argument ("weave_tile needs one square tile");
    const auto n = size * std::clamp (480 / size, 1, 6);
    switch (kind) {
    case SurfaceDetail::Linen:
    case SurfaceDetail::Twill:
    case SurfaceDetail::Canvas:
      return weave::fill (tile, size, weave::Fabric (n, kind));
    case SurfaceDetail::Leather:
      return weave::fill (tile, size, weave::Hide { n });
    case SurfaceDetail::Metal:
      return weave::fill (tile, size, weave::Steel { n });
    case SurfaceDetail::Wood:
      return weave::fill (tile, size, weave::Timber { n });
    case SurfaceDetail::Concrete:
      return weave::fill (tile, size, weave::Concrete { n });
    case SurfaceDetail::Zinc:
      return weave::fill (tile, size, weave::Zinc { n });
    default:
      throw std::invalid_argument ("unknown weave_tile material");
    }
  }
}
