#include <moppe/game/mesh_primitives.hh>

#include <array>
#include <random>

namespace moppe::game {
  namespace {
    namespace alpine {
      using namespace mesh_primitives;

      constexpr DisplayColor limestone (.86f, .82f, .71f);
      constexpr DisplayColor glass (.14f, .30f, .39f);
      constexpr DisplayColor copper (.80f, .31f, .15f);

      // Shared radial profiles keep the ridgeline closed, including the
      // last saddle. Carry each peak down into its own fluted foothills.
      void mountains (render::DrawList& dl) {
        std::minstd_rand rng (703);
        constexpr int slices = 224;
        using Profile = std::array<displacement_t, 9>;
        auto profile = [&] (int i) -> Profile {
          const radians_t a = tau * i / slices;
          const meters_t summit =
            440.f * u::m + 94.f * u::m * libm::sin (a * 7) +
            78.f * u::m * libm::cos (a * 17) +
            54.f * u::m * libm::sin (a * 31) + (rng () % 85) * u::m;
          const meters_t crest = 903.f * u::m +
                                 83.f * u::m * libm::cos (a * 9) +
                                 (rng () % 58) * u::m;
          auto point = [a] (meters_t r, meters_t h) {
            return displacement (r * libm::cos (a), h, r * libm::sin (a));
          };
          return { point (m0, .02f * u::m),
                   point (535.f * u::m, .02f * u::m),
                   point (590.f * u::m, (10 + rng () % 37) * u::m),
                   point (650.f * u::m, summit * .17f + (rng () % 50) * u::m),
                   point (crest * .83f, summit * .44f + (rng () % 60) * u::m),
                   point (crest * .92f, summit * .72f + (rng () % 45) * u::m),
                   point (crest, summit),
                   point (1120.f * u::m, summit * .55f),
                   point (1340.f * u::m, m0) };
        };
        auto face = [&] (const displacement_t& a,
                         const displacement_t& b,
                         const displacement_t& c) {
          const auto n = normalized (
            cross (displacement_value (b - a), displacement_value (c - a)));
          const meters_t h = (y_of (a) + y_of (b) + y_of (c)) / 3;
          // Snow reaches farther down the shoulders than the cliff faces.
          const meters_t snow = (370.f - 145.f * n[1]) * u::m;
          dl.normal (n);
          dl.color (h > snow           ? DisplayColor (.93f, .96f, 1.f)
                    : h > 155.f * u::m ? DisplayColor (.39f, .42f, .49f)
                    : h > 55.f * u::m  ? DisplayColor (.20f, .32f, .29f)
                                       : DisplayColor (.39f, .52f, .32f));
          dl.vertex (a);
          dl.vertex (b);
          dl.vertex (c);
        };
        dl.begin (render::Prim::Triangles);
        const Profile first = profile (0);
        Profile prev = first;
        for (int i = 1; i <= slices; ++i) {
          const Profile next = i == slices ? first : profile (i);
          face (prev[0], next[1], prev[1]);
          for (size_t j = 2; j < prev.size (); ++j) {
            face (prev[j - 1], next[j - 1], prev[j]);
            face (prev[j], next[j - 1], next[j]);
          }
          prev = next;
        }
        dl.end ();
      }

      void rectangle (render::DrawList& dl,
                      meters_t x,
                      meters_t z,
                      meters_t w,
                      meters_t d,
                      meters_t y,
                      DisplayColor color) {
        dl.begin (render::Prim::Quads);
        dl.color (color);
        dl.normal (world_up);
        emit_vertex (dl, x - w, y, z + d);
        emit_vertex (dl, x + w, y, z + d);
        emit_vertex (dl, x + w, y, z - d);
        emit_vertex (dl, x - w, y, z - d);
        dl.end ();
      }

      // A recessed-looking ribbon per storey group instead of individual
      // panes. Alternate long office strips with vertical curtain walls.
      void block (render::DrawList& dl,
                  meters_t w,
                  meters_t d,
                  int floors,
                  DisplayColor wall,
                  bool vertical) {
        const meters_t h = floors * 4.f * u::m;
        emit_box (dl, -w, m0, -d, w, h, d, wall);
        dl.push ();
        dl.begin (render::Prim::Quads);
        for (int side = 0; side < 4; ++side) {
          dl.normal (axis_z);
          const meters_t front = d + .08f * u::m;
          const int count = vertical ? 4 : (floors + 1) / 2;
          const meters_t step = (vertical ? 2 * w : h) / count;
          for (int j = 0; j < count; ++j) {
            const meters_t left = vertical ? (j + .18f) * step : 1.4f * u::m;
            const meters_t right = vertical ? (j + .82f) * step : 2 * w - left;
            const meters_t lo = vertical ? 3.f * u::m : (j + .29f) * step;
            const meters_t hi = vertical ? h - 2.f * u::m : (j + .84f) * step;
            dl.color ((j + side) % 4 == 0 ? DisplayColor (.37f, .55f, .61f)
                                          : glass);
            emit_vertex (dl, left - w, lo, front);
            emit_vertex (dl, right - w, lo, front);
            emit_vertex (dl, right - w, hi, front);
            emit_vertex (dl, left - w, hi, front);
          }
          dl.rotate (tau / 4, world_up);
          std::swap (w, d);
        }
        dl.end ();
        dl.pop ();
      }

      void needle (render::DrawList& dl) {
        auto tier = [&] (meters_t y,
                         meters_t top,
                         meters_t r,
                         meters_t end,
                         DisplayColor color) {
          emit_cyl_y (dl, m0, m0, y, top, r, end, 24, color);
        };
        tier (m0, 155.f * u::m, 11.f * u::m, 4.f * u::m, limestone);
        tier (155.f * u::m, 165.f * u::m, 4.f * u::m, 18.f * u::m, copper);
        tier (165.f * u::m, 174.f * u::m, 18.f * u::m, 19.f * u::m, glass);
        tier (174.f * u::m, 179.f * u::m, 21.f * u::m, 7.f * u::m, limestone);
        tier (179.f * u::m, 198.f * u::m, 5.f * u::m, 2.f * u::m, copper);
        tier (198.f * u::m, 229.f * u::m, 2.f * u::m, .3f * u::m, limestone);
      }
    }
  }

  void build_alpine_city (render::DrawList& dl) {
    using namespace alpine;
    mountains (dl);
    constexpr DisplayColor asphalt (.24f, .26f, .29f);
    constexpr DisplayColor walls[] = { limestone,
                                       { .56f, .69f, .72f },
                                       { .73f, .50f, .39f },
                                       { .83f, .69f, .49f },
                                       { .43f, .54f, .61f },
                                       { .74f, .76f, .76f } };
    constexpr meters_t pitch = 32.f * u::m;
    std::minstd_rand rng (937);
    for (int i = -16; i <= 16; ++i) {
      for (int j = -16; j <= 16; ++j) {
        const meters_t x = i * pitch;
        const meters_t z = j * pitch;
        const meters_t radius = hypot (x, z);
        if (radius > 510.f * u::m)
          continue;
        // Each lot owns the street on its south and east edges.
        if (radius < 270.f * u::m || i % 3 == 0)
          rectangle (
            dl, x + pitch / 2, z, 4.f * u::m, pitch / 2, .07f * u::m, asphalt);
        if (radius < 270.f * u::m || j % 3 == 0)
          rectangle (
            dl, x, z + pitch / 2, pitch / 2, 4.f * u::m, .08f * u::m, asphalt);
        const bool outer = radius > 250.f * u::m;
        if (outer && (radius < 350.f * u::m || rng () % 3 != 0))
          continue;
        rectangle (dl,
                   x,
                   z,
                   12.f * u::m,
                   12.f * u::m,
                   .16f * u::m,
                   DisplayColor (.59f, .59f, .56f));
        dl.push ();
        dl.translate (displacement (x, m0, z));
        if (i == 0 && j == 0) {
          needle (dl);
        } else if (i == -2 && (j == 2 || j == 3)) {
          block (dl, 11.f * u::m, 10.f * u::m, 36, limestone, true);
          emit_box (dl,
                    -8.f * u::m,
                    144.f * u::m,
                    -7.f * u::m,
                    8.f * u::m,
                    154.f * u::m,
                    7.f * u::m,
                    copper);
          if (j == 2)
            emit_box (dl,
                      -5.f * u::m,
                      117.f * u::m,
                      10.f * u::m,
                      5.f * u::m,
                      125.f * u::m,
                      22.f * u::m,
                      glass);
        } else {
          const int range = radius < 125.f * u::m ? 25 : 10;
          const int floors = outer ? 2 + rng () % 3 : 4 + rng () % range;
          const meters_t w = (7 + rng () % 5) * u::m;
          const meters_t d = (7 + rng () % 5) * u::m;
          block (dl,
                 w,
                 d,
                 floors,
                 walls[rng () % std::size (walls)],
                 floors > 12 && floors % 2 == 0);
          const meters_t h = floors * 4.f * u::m;
          if (outer)
            rectangle (dl, m0, m0, w, d, h + .08f * u::m, copper);
          else if (floors % 3 != 0)
            emit_box (
              dl, -w / 2, h, -d / 2, w / 2, h + 3.f * u::m, d / 2, asphalt);
        }
        dl.pop ();
      }
    }
  }
}
