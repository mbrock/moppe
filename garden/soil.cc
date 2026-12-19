#include "soil.hh"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>

namespace moppe::garden {
  namespace {
    using namespace render;
    using u::m;
    const Vec3 up (0, 1, 0);

    // Both proposed and surveyed beds have a level soil surface.
    struct BedSurface {
      float w, d, layer;
      bool straw, leaves;
      std::mt19937 rng;

      explicit BedSurface (const Proposal& p)
          : w (meters_value (p.soil_width ())),
            d (meters_value (p.soil_depth ())),
            layer (meters_value (p.mulch.thickness)),
            straw (p.mulch.material == Covering::straw),
            leaves (p.mulch.material == Covering::leaves),
            rng (unsigned (w * 1003.f) + unsigned (d * 371.f)) {}

      float sample () {
        return std::generate_canonical<float, 24> (rng);
      }

      Vec3 point (float x, float z) const {
        // Tuck the loose layer inside the boards instead of leaving
        // unsupported edges. A few millimetres of height break the light.
        const float edge =
          std::min (.5f * w - std::abs (x), .5f * d - std::abs (z));
        const float tuck = std::clamp (edge * 16.f, 0.f, 1.f);
        const float wave = .0025f * std::sin (x * 39.f + z * 11.f) +
                           .0016f * std::sin (x * 15.f - z * 52.f);
        return Vec3 (x, .0055f + wave + layer * (.21f + .79f * tuck), z);
      }

      void base (DrawList& dl) {
        const int nx = std::clamp (int (w * 24.f), 4, 76);
        const int nz = std::clamp (int (d * 24.f), 4, 76);
        const DisplayColor colour = straw ? DisplayColor (.54f, .37f, .16f)
                                    : leaves
                                      ? DisplayColor (.36f, .21f, .095f)
                                      : DisplayColor (.278f, .188f, .135f);
        auto node = [&] (int i, int j) {
          return point (w * (float (i) / nx - .5f), d * (float (j) / nz - .5f));
        };
        auto corner = [&] (Vec3 v, float shade) {
          const auto edge =
            std::min (w * .5f - std::abs (v[0]), d * .5f - std::abs (v[2]));
          shade *= std::clamp (.71f + 3.8f * edge, .71f, 1.f);
          dl.color (scale_display (colour, shade * scale_factor[one]));
          dl.vertex (v);
        };
        for (int j = 0; j < nz; ++j)
          for (int i = 0; i < nx; ++i) {
            const auto a = node (i, j), b = node (i, j + 1),
                       c = node (i + 1, j + 1), d = node (i + 1, j);
            dl.normal (normalized (cross (b - d, c - a)));
            const auto tone = .88f + .25f * sample ();
            corner (a, tone);
            corner (b, tone);
            corner (c, tone);
            corner (a, tone);
            corner (c, tone);
            corner (d, tone);
          }
      }

      void scatter (DrawList& dl) {
        // Split straw catches the light along its ridge. Leaf and earth
        // fragments are shorter and broader, with muted undersides.
        const int n = std::clamp (int (w * d *
                                       (straw    ? 1240
                                        : leaves ? 570
                                                 : 330)),
                                  12,
                                  3400);
        for (int i = 0; i < n; ++i) {
          const float x = w * (sample () - .5f), z = d * (sample () - .5f);
          const float a = sample () * std::numbers::pi_v<float>;
          const auto axis = Vec3 (std::cos (a), 0, std::sin (a));
          const auto crosswise = cross (axis, up);
          const float half = (.27f + .73f * sample ()) * (straw    ? .079f
                                                          : leaves ? .041f
                                                                   : .017f);
          const float span = half * (straw ? .062f : .33f + .37f * sample ());
          const float r = .003f + sample () * (straw ? .009f : .004f);
          auto plot = [&] (Vec3 delta, float extra) {
            auto here = point (std::clamp (x + delta[0], -w * .5f, w * .5f),
                               std::clamp (z + delta[2], -d * .5f, d * .5f));
            return here + up * extra;
          };
          const auto tip = plot (axis * half, .0014f);
          const auto base = plot (axis * -half, .0005f);
          const auto ridge = plot ({}, r);
          const auto colour =
            straw    ? DisplayColor (.84f, .66f + sample () * .07f, .344f)
            : leaves ? DisplayColor (.59f, .25f + sample () * .22f, .095f)
                     : DisplayColor (.41f, .30f, .214f);
          const auto shade = .54f + .57f * sample ();
          for (float side : { -1.f, 1.f }) {
            const auto edge = plot (crosswise * (span * side), .002f);
            dl.normal (normalized (up + crosswise * (side * .53f)));
            dl.color (
              scale_display (colour, (.69f * shade) * scale_factor[one]));
            dl.vertex (base);
            dl.color (scale_display (colour, shade * scale_factor[one]));
            dl.vertex (ridge);
            dl.vertex (edge);
            dl.vertex (edge);
            dl.vertex (ridge);
            dl.vertex (tip);
          }
        }
      }
    };
  }

  BedFill soil_fill (const Survey& s, const Proposal& p) {
    if (p.kind != Kind::bed || p.existing)
      return {};
    // Integrate the positive distance to a level soil plane. Retain the
    // high side as a warning when the terrain would pierce the surface.
    auto inside = p;
    inside.width = p.soil_width ();
    inside.depth = p.soil_depth ();
    const auto count = [] (meters_t extent) {
      return std::clamp (
        int (std::ceil (scalar_value (extent / (.12f * m)))), 4, 48);
    };
    const int nx = count (inside.width), nz = count (inside.depth);
    const auto top = s.level (p.at) + p.height;
    BedFill fill { {}, p.height, p.height };
    meters_t sum {};
    for (int j = 0; j <= nz; ++j)
      for (int i = 0; i <= nx; ++i) {
        const auto at =
          inside.point (float (i) / nx - .5f, float (j) / nz - .5f);
        auto depth = top - s.level (at);
        fill.shallowest = std::min (fill.shallowest, depth);
        fill.deepest = std::max (fill.deepest, depth);
        const auto weight =
          (i == 0 || i == nx ? .5f : 1.f) * (j == 0 || j == nz ? .5f : 1.f);
        sum += weight * std::max (depth, meters_t {});
      }
    fill.volume = p.soil_area () * (sum / (nx * nz));
    return fill;
  }

  void draw_soil (DrawList& dl, const Survey& s, const Proposal& p) {
    if (p.kind != Kind::bed)
      return;
    BedSurface soil (p);
    dl.push ();
    dl.translate (s.on_ground (p.at, p.height));
    dl.rotate (-radians_t (p.angle), up);
    dl.state ().cull = false;
    dl.begin (render::Prim::Triangles);
    soil.base (dl);
    soil.scatter (dl);
    dl.end ();
    dl.state ().cull = true;
    dl.pop ();
  }

  DisplayColor wet_soil (const Bed& bed, cubic_meters_t landed) {
    // A visual record of this visit's delivered water. The same mean
    // depth as the panel drives the tint, without inferring soil moisture.
    const auto depth = landed / (bed.width * bed.depth);
    auto wet = std::clamp (scalar_value (depth / (.0008f * u::m)), 0.f, 1.f);
    return mix_display ({ 1.f, 1.f, 1.f },
                        { .66f, .62f, .61f },
                        std::sqrt (wet) * blend_weight[one]);
  }
}
