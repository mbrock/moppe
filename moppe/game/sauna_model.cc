#include <moppe/game/sauna_model.hh>

#include <moppe/game/bastu_model.hh>
#include <moppe/game/mesh_primitives.hh>
#include <moppe/game/sauna_site.hh>
#include <moppe/game/structure_shading.hh>
#include <moppe/game/tiled_texture.hh>
#include <moppe/platform/platform.hh>
#include <moppe/render/draw.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <utility>

namespace moppe::game {
  namespace {
    namespace bath {
      namespace mp = mesh_primitives;
      namespace at = sauna_layout;
      using render::Prim;

      // The joinery is dimensioned in millimetres. Everything goes into the
      // recorder in metres, relative to the floor, including the fittings.
      constexpr meters_t mm = .001f * u::m;
      constexpr DisplayColor frame { .50f, .352f, .241f };
      constexpr DisplayColor bark { .413f, .302f, .213f };
      constexpr DisplayColor lining { .686f, .497f, .343f };
      constexpr DisplayColor iron { .16f, .165f, .175f };
      constexpr DisplayColor zinc { .33f, .34f, .35f };
      constexpr DisplayColor brass { .71f, .49f, .24f };
      constexpr DisplayColor ash { .20f, .17f, .155f };
      constexpr DisplayColor pine { .80f, .58f, .39f };
      constexpr DisplayColor aspen { .91f, .72f, .49f };
      constexpr DisplayColor heart { .64f, .40f, .25f };
      constexpr DisplayColor silver { .60f, .52f, .44f };
      constexpr DisplayColor red { .68f, .235f, .16f };
      constexpr DisplayColor chalk { .98f, .95f, .84f };
      constexpr DisplayColor tar { .205f, .23f, .25f };

      // Give each cut its own growth rings and a little variation in stain.
      proportion_t sample (std::uint32_t key) {
        key *= 0x9e3779b9u;
        key ^= key >> 16;
        key *= 0x85ebca6bu;
        return static_cast<float> (key >> 8) * (1.f / 16777216) *
               proportion[one];
      }

      constexpr meters_t sill = 377 * mm;
      constexpr meters_t ladle_radius = 63 * mm;
      constexpr meters_t rim = 42 * mm;
      constexpr meters_t water_radius = 167 * mm;

      radians_t reading (sauna_temperature_t temperature) {
        const auto c = std::clamp (sauna_degrees (temperature), -20.f, 120.f);
        return (90.f - 1.8f * c) * u::deg;
      }

      struct Joinery {
        render::DrawList d;
        const render::Texture* grain;
        const render::Texture* spruce;
        const render::Texture* end_grain;
        const render::Texture* steel;
        int cuts = 0;
        bool far = false;

        Joinery (const render::Texture* wood,
                 const render::Texture* facing,
                 const render::Texture* end,
                 const render::Texture* roof)
            : grain (wood), spruce (facing), end_grain (end), steel (roof) {}

        void box (meters_t x0,
                  meters_t y0,
                  meters_t z0,
                  meters_t x1,
                  meters_t y1,
                  meters_t z1,
                  DisplayColor col) {
          mp::emit_box (d, x0, y0, z0, x1, y1, z1, col);
        }

        // Extrude an eased plank with its grain running down the length.
        // On the profile, U wraps the long arrises and V tracks the fibres.
        void board (meters_t x0,
                    meters_t y0,
                    meters_t z0,
                    meters_t x1,
                    meters_t y1,
                    meters_t z1,
                    DisplayColor colour,
                    meters_t edge = 3 * mm) {
          d.material (0, .67f, .025f);
          if (far) {
            box (x0,
                 y0,
                 z0,
                 x1,
                 y1,
                 z1,
                 scale_display (colour, .88f * scale_factor[one]));
            return;
          }
          const bool wet = y1 <= 1 * mm && y1 >= -6 * mm;
          const bool seat = y1 == at::seat_height || y1 == at::step_height;
          ++cuts;
          const auto wear = sample (cuts + 42).numerical_value_in (one);
          // The horizontal surfaces catch the light very differently.
          // Vary the film of water without varying seam alignment.
          const auto rough =
            wet ? .28f + .17f * wear : (seat ? .47f : .62f) + .11f * wear;
          const auto coat = wet ? .37f + .28f * wear : (seat ? .09f : .02f);
          d.material (0.f * proportion[one],
                      rough * proportion[one],
                      coat * proportion[one],
                      0.f * proportion[one],
                      (wet ? .18f : .29f) * proportion[one]);
          const auto tone = scale_display (
            colour,
            (.93f + .13f * sample (cuts).numerical_value_in (one)) *
              scale_factor[one]);
          d.push ();
          d.translate (
            displacement ((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2));
          meters_t x = (x1 - x0) / 2, y = (y1 - y0) / 2, z = (z1 - z0) / 2;
          if (x > z && x > y) {
            std::swap (x, z);
            d.rotate (90.f * u::deg, mp::world_up);
          } else if (y > z) {
            std::swap (y, z);
            d.rotate (-90.f * u::deg, mp::axis_x);
          }
          const meters_t e = std::min ({ edge, x / 2, y / 2 });
          const std::array<meters_t, 8> px { -x + e, x - e,  x,  x,
                                             x - e,  -x + e, -x, -x };
          const std::array<meters_t, 8> py { -y, -y, -y + e, y - e,
                                             y,  y,  y - e,  -y + e };
          const auto u = sample (cuts + 73).numerical_value_in (one);
          const auto v = sample (cuts + 147).numerical_value_in (one);
          const bool timber = std::max (x, y) >= 38 * mm;
          d.set_texture (timber ? spruce : grain, true);
          d.begin (Prim::Quads);
          meters_t around {};
          for (int i = 0; i < 8; i++) {
            const int j = (i + 1) % 8;
            const auto dx = px[j] - px[i], dy = py[j] - py[i];
            const auto next = around + mp_units::abs (dx) + mp_units::abs (dy);
            d.normal (direction_of (displacement (dy, -dx, 0 * mm)));
            d.color (i % 2 ? scale_display (tone, 1.052f * scale_factor[one])
                           : tone);
            const auto emit = [&] (int k, meters_t len, meters_t h) {
              d.uv (u + meters_value (len) / .68f,
                    v + meters_value (h) / 1.62f);
              d.vertex (displacement (px[k], py[k], h));
            };
            emit (i, around, -z);
            emit (j, next, -z);
            emit (j, next, z);
            emit (i, around, z);
            around = next;
          }
          d.end ();
          d.set_texture (end_grain, true);
          d.color (scale_display (tone, .87f * scale_factor[one]));
          for (int side : { -1, 1 }) {
            d.normal (side == 1 ? mp::axis_z : -mp::axis_z);
            d.begin (Prim::Polygon);
            for (int i = 0; i < 8; i++) {
              const int j = side == 1 ? i : 7 - i;
              d.uv (.4f + u * .2f + meters_value (px[j]) / .41f,
                    .4f + v * .2f + meters_value (py[j]) / .41f);
              d.vertex (displacement (px[j], py[j], side * z));
            }
            d.end ();
          }
          d.set_texture (nullptr);
          d.pop ();
        }

        void glass (meters_t x0,
                    meters_t y0,
                    meters_t x1,
                    meters_t y1,
                    meters_t z,
                    proportion_t tint) {
          const auto before = d.state ();
          d.state ().blend = d.state ().glass = true;
          d.state ().depth_write = false;
          d.material (0, .09f, .47f);
          d.begin (Prim::Quads);
          for (int s : { -1, 1 }) {
            const auto a = s == 1 ? x0 : x1, b = s == 1 ? x1 : x0;
            d.normal (s == 1 ? mp::axis_z : -mp::axis_z);
            d.color ({ .59f, .70f, .75f }, s == 1 ? tint : .46f * tint);
            d.vertex (displacement (a, y0, z));
            d.vertex (displacement (b, y0, z));
            d.vertex (displacement (b, y1, z));
            d.vertex (displacement (a, y1, z));
          }
          d.end ();
          d.state (before);
        }

        // 30/40/30 spruce core, a drained outer face and an aspen
        // lining. Boards on separate panels meet at the same courses,
        // even at the sill and corners. Only the exposed profiles are
        // extruded. This keeps the side walls cheap from the jetty.
        void panel (meters_t left,
                    meters_t right,
                    meters_t bottom,
                    meters_t top,
                    meters_t face) {
          if (far) {
            box (left, bottom, face - 165 * mm, right, top, face, bark);
            return;
          }
          d.material (0, .81f, 0);
          box (left, bottom, face - 151 * mm, right, top, face - 51 * mm, ash);
          // The backing is recessed in the V joints between courses.
          for (int side : { 1, -1 }) {
            const auto pitch = side == 1 ? 173 * mm : 146 * mm;
            const auto plane = side == 1 ? face : face - 170 * mm;
            const auto base = side == 1 ? bark : lining;
            const auto width = right - left;
            d.material (0, side == 1 ? .69f : .54f, .036f);
            d.set_texture (spruce, true);
            d.begin (Prim::Quads);
            for (int i = 0; i * pitch < top; ++i) {
              const auto low = std::max (i * pitch, bottom);
              const auto high = std::min ((i + 1) * pitch, top);
              if (high - low < 2 * mm)
                continue;
              const auto seed = (side + 3) * 317 + i * 19 + cuts;
              const auto u = sample (seed + 33).numerical_value_in (one);
              const auto v = sample (seed + 3).numerical_value_in (one);
              const auto wear = sample (seed + 523).numerical_value_in (one);
              const auto value = .87f + .20f * wear;
              const auto lip =
                std::min (side == 1 ? 9 * mm : 5 * mm, (high - low) / 3);
              const auto fall = side == 1 ? 12 * mm : 5 * mm;
              const auto front = plane + side * wear * 2 * mm;
              const auto a = side == 1 ? left : right;
              const auto b = side == 1 ? right : left;
              const auto vert =
                [&] (meters_t x, meters_t y, meters_t inset, float strength) {
                  d.color (
                    scale_display (base, strength * value * scale_factor[one]));
                  d.uv (u + meters_value (y) / .86f,
                        v + meters_value (x + .4f * width) / 2.92f);
                  d.vertex (displacement (x, y, front - side * inset));
                };
              const auto band = [&] (meters_t y0,
                                     meters_t z0,
                                     meters_t y1,
                                     meters_t z1,
                                     float dark,
                                     float light) {
                d.normal (direction_of (
                  displacement (0 * mm, z1 - z0, side * (y1 - y0))));
                vert (a, y0, z0, dark);
                vert (b, y0, z0, dark);
                vert (b, y1, z1, light);
                vert (a, y1, z1, light);
              };
              band (low, fall, low + lip, 0 * mm, .39f, .87f);
              band (low + lip, 0 * mm, high - lip, 0 * mm, .98f, 1.01f);
              band (high - lip, 0 * mm, high, fall, 1.09f, .58f);
            }
            d.end ();
            d.set_texture (nullptr);
          }
          ++cuts;
        }

        // Recessed single lights with a beveled deep seat on the room
        // side. The transom-free pane keeps the horizon unbroken.
        void window (at::Window opening) {
          const auto [a, b, low, high] = opening;
          if (far) {
            box (a, low, 1802 * mm, b, high, 1808 * mm, { .17f, .21f, .24f });
            return;
          }
          for (const auto x : { a, b }) {
            board (x - 37 * mm,
                   low - 15 * mm,
                   1690 * mm,
                   x + 37 * mm,
                   high + 15 * mm,
                   1920 * mm,
                   frame,
                   6 * mm);
            board (x - 24 * mm,
                   low + 22 * mm,
                   1675 * mm,
                   x + 24 * mm,
                   high - 24 * mm,
                   1692 * mm,
                   heart);
            board (x - 12 * mm,
                   low + 19 * mm,
                   1915 * mm,
                   x + 13 * mm,
                   high - 19 * mm,
                   1932 * mm,
                   bark);
          }
          for (const auto y : { low, high }) {
            board (a - 51 * mm,
                   y - 36 * mm,
                   1670 * mm,
                   b + 51 * mm,
                   y + 36 * mm,
                   1922 * mm,
                   frame,
                   5 * mm);
            const auto in = (y == low ? 1 : -1) * 36 * mm;
            board (a + 32 * mm,
                   y + in - 7 * mm,
                   1769 * mm,
                   b - 32 * mm,
                   y + in + 7 * mm,
                   1812 * mm,
                   ash);
          }
          board (a - 72 * mm,
                 low - 36 * mm,
                 1583 * mm,
                 b + 72 * mm,
                 low + 5 * mm,
                 1672 * mm,
                 heart,
                 6 * mm);
          // Projecting weather sill with a dark metal drip edge.
          board (a - 62 * mm,
                 low - 47 * mm,
                 1900 * mm,
                 b + 62 * mm,
                 low - 14 * mm,
                 1982 * mm,
                 frame,
                 6 * mm);
          d.material (.57f, .52f, 0);
          box (a - 67 * mm,
               high + 29 * mm,
               1880 * mm,
               b + 67 * mm,
               high + 38 * mm,
               1964 * mm,
               tar);
          glass (a + 32 * mm,
                 low + 31 * mm,
                 b - 32 * mm,
                 high - 31 * mm,
                 1815 * mm,
                 .17f * proportion[one]);
        }

        void window_wall (at::Window opening, meters_t end) {
          const auto [a, b, low, high] = opening;
          const auto z = at::half_depth;
          panel (-2230 * mm, a, 0 * mm, 2390 * mm, z);
          panel (b, end, 0 * mm, 2390 * mm, z);
          panel (a, b, 0 * mm, low, z);
          panel (a, b, high, 2390 * mm, z);
          window (opening);
        }

        void back_wall () {
          d.push ();
          d.rotate (180.f * u::deg, mp::world_up);
          constexpr auto w = at::grove;
          window_wall ({ -w.right, -w.left, w.low, w.high }, 2230 * mm);
          d.pop ();
        }

        // Zero is the intact shell. The signed variants open only the two
        // sides between the lens and the room, never the shadow caster.
        void walls (int cut) {
          for (int s : { -1, 1 }) {
            d.push ();
            d.rotate (s * 90.f * u::deg, mp::world_up);
            panel (-at::half_depth,
                   at::half_depth,
                   0 * mm,
                   s == cut ? sill : 2390 * mm,
                   at::half_width);
            d.pop ();
            for (int back : { -1, 1 }) {
              const auto x = s * 2355 * mm, z = back * 1855 * mm;
              board (x - (s > 0 ? 145 : 67) * mm,
                     0 * mm,
                     z - 67 * mm,
                     x + (s < 0 ? 145 : 67) * mm,
                     s == cut && back == 1 ? sill : 2420 * mm,
                     z + 67 * mm,
                     frame,
                     8 * mm);
              if (!far) {
                const auto ix = s * 2215 * mm, iz = back * 1715 * mm;
                board (ix - 30 * mm,
                       0 * mm,
                       iz - 30 * mm,
                       ix + 30 * mm,
                       s == cut && back == 1 ? sill : 2340 * mm,
                       iz + 30 * mm,
                       heart);
              }
            }
          }
          if (cut) {
            panel (-2230 * mm, 1030 * mm, 0 * mm, sill, at::half_depth);
            panel (1970 * mm, 2230 * mm, 0 * mm, sill, at::half_depth);
            return;
          }
          window_wall (at::lake, 1030 * mm);
          panel (1970 * mm, 2230 * mm, 0 * mm, 2390 * mm, at::half_depth);
          panel (1030 * mm, 1970 * mm, 2010 * mm, 2390 * mm, at::half_depth);
        }

        // Two piles under each bearer. The outer pair support the
        // winter seats on the return of the porch.
        void floor () {
          using namespace sauna_layout;
          d.material (0, .83f, 0);
          box (-half_width,
               -225 * mm,
               -half_depth,
               half_width,
               -31 * mm,
               half_depth,
               ash);
          for (int i = 0; i < 4; ++i) {
            const auto x = (i == 0   ? -4370
                            : i == 1 ? -2330
                            : i == 2 ? -510
                                     : 2340) *
                           mm;
            const auto end = x < porch_break ? porch_front : deck_end;
            const auto back = i ? -1900 * mm : 1910 * mm;
            board (x - 85 * mm,
                   -307 * mm,
                   back,
                   x + 85 * mm,
                   -52 * mm,
                   end - 46 * mm,
                   frame,
                   8 * mm);
            for (const auto z : { back + 145 * mm, end - 237 * mm }) {
              board (x - 95 * mm,
                     -1300 * mm,
                     z - 95 * mm,
                     x + 95 * mm,
                     -285 * mm,
                     z + 95 * mm,
                     ash,
                     12 * mm);
              if (!far) {
                d.material (.49f, .52f, 0);
                box (x - 102 * mm,
                     -389 * mm,
                     z - 102 * mm,
                     x + 102 * mm,
                     -348 * mm,
                     z + 102 * mm,
                     iron);
              }
            }
          }
          for (int i = 0; i < 2; ++i) {
            const auto a = i ? porch_break : porch_left;
            const auto b = i ? porch_right : porch_break;
            const auto z = i ? deck_end : porch_front;
            board (a + 11 * mm,
                   -206 * mm,
                   z - 81 * mm,
                   b - 11 * mm,
                   -51 * mm,
                   z - 13 * mm,
                   silver,
                   6 * mm);
          }
          board (porch_left + 12 * mm,
                 -207 * mm,
                 half_depth,
                 porch_left + 57 * mm,
                 -51 * mm,
                 porch_front - 81 * mm,
                 frame);
          board (porch_break - 48 * mm,
                 -207 * mm,
                 deck_end - 11 * mm,
                 porch_break - 12 * mm,
                 -51 * mm,
                 porch_front - 81 * mm,
                 frame);
          if (far) {
            box (porch_left,
                 -60 * mm,
                 half_depth,
                 porch_right,
                 0 * mm,
                 deck_end,
                 silver);
            box (porch_left,
                 -60 * mm,
                 deck_end,
                 porch_break,
                 0 * mm,
                 porch_front,
                 silver);
            return;
          }
          // Leave a 3 mm shadow line between the boards. The knot
          // pattern and the gloss of each board are independent.
          for (int i = 0; i < 32; ++i) {
            const auto x = (i - 16) * 140 * mm;
            board (x,
                   -38 * mm,
                   -1740 * mm,
                   x + 137 * mm,
                   0 * mm,
                   1740 * mm,
                   { .527f, .364f, .242f },
                   4 * mm);
          }
          const auto course =
            [&] (meters_t a, meters_t b, meters_t z0, meters_t z1, int n) {
              const auto pitch = (z1 - z0) / n;
              for (int i = 0; i < n; ++i) {
                const auto z = z0 + pitch * i;
                const auto wobble = sample (i + 67).numerical_value_in (one);
                const auto off = (7 * wobble - 3) * mm;
                board (a + off,
                       -54 * mm,
                       z + 5 * mm,
                       b + off,
                       0 * mm,
                       z + pitch,
                       silver,
                       5 * mm);
                for (const auto x :
                     { -4370 * mm, -2330 * mm, -510 * mm, 2340 * mm }) {
                  if (x < a || x > b)
                    continue;
                  d.material (.57f, .48f, 0);
                  mp::emit_cyl_y (d,
                                  x + off,
                                  z + 32 * mm,
                                  -3 * mm,
                                  mm,
                                  6 * mm,
                                  6 * mm,
                                  6,
                                  iron);
                }
              }
            };
          course (porch_left, porch_right, half_depth, deck_end, 11);
          course (porch_left, porch_break, deck_end, porch_front, 3);
        }

        // Draw-bored pegs and proud tenons pick up a rim of light at
        // the lap. The braces sit in the plane of the posts.
        void peg (meters_t x, meters_t y, meters_t z) {
          if (far)
            return;
          d.material (0, .65f, .02f);
          mp::emit_cyl_z (
            d, x, y, z - 8 * mm, z + 7 * mm, 17 * mm, 14 * mm, 9, heart, aspen);
        }

        void post (meters_t x, meters_t z, int side, meters_t height) {
          board (x - 85 * mm,
                 17 * mm,
                 z - 85 * mm,
                 x + 85 * mm,
                 height,
                 z + 85 * mm,
                 frame,
                 8 * mm);
          box (x - 80 * mm,
               0 * mm,
               z - 80 * mm,
               x + 80 * mm,
               60 * mm,
               z + 80 * mm,
               iron);
          if (far)
            return;
          const auto beam = height - 108 * mm;
          d.push ();
          d.translate (displacement (x + side * 289 * mm, beam - 289 * mm, z));
          d.rotate (side * -45.f * u::deg, mp::axis_z);
          board (-52 * mm,
                 -333 * mm,
                 -60 * mm,
                 52 * mm,
                 333 * mm,
                 60 * mm,
                 heart,
                 6 * mm);
          d.pop ();
          board (x - 37 * mm,
                 height - 104 * mm,
                 z + 80 * mm,
                 x + 37 * mm,
                 height - 49 * mm,
                 z + 116 * mm,
                 heart);
          peg (x, beam - 491 * mm, z + 85 * mm);
          peg (x + side * 506 * mm, beam, z + 98 * mm);
          for (auto y : { 113 * mm, 169 * mm }) {
            d.material (.7f, .54f, 0);
            mp::emit_cyl_z (d,
                            x,
                            y,
                            z + 83 * mm,
                            z + 93 * mm,
                            13 * mm,
                            11 * mm,
                            6,
                            zinc,
                            iron);
          }
        }

        // Galvanised pans. Their folds run with the fall, with a folded
        // verge beyond the last bargeboard. The shorter western return
        // shelters the chairs without extending the heated envelope.
        void pan (meters_t x0, meters_t x1, meters_t low, meters_t high) {
          d.material (.55f, .43f, .045f);
          box (x0, -57 * mm, low, x1, -3 * mm, high, tar);
          if (far)
            return;
          const auto count =
            std::max (1, int (meters_value (x1 - x0) / .48f + .5f));
          const auto step = (x1 - x0) / count;
          d.set_texture (steel, true);
          d.color ({ .24f, .255f, .27f });
          d.normal (mp::world_up);
          d.begin (Prim::Quads);
          const auto vertex = [&] (meters_t x, meters_t z) {
            d.uv (.25f * scalar_value ((x - x0) / step),
                  meters_value (z) / 2.4f);
            d.vertex (displacement (x, 0 * mm, z));
          };
          vertex (x0, low);
          vertex (x0, high);
          vertex (x1, high);
          vertex (x1, low);
          d.end ();
          d.set_texture (nullptr);
          for (int i = 0; i <= count; ++i) {
            const auto x = x0 + i * step;
            box (x - 7 * mm,
                 -5 * mm,
                 low + 6 * mm,
                 x + 7 * mm,
                 23 * mm,
                 high - 4 * mm,
                 tar);
          }
          // A glimpse of the purlin ends and the tongue beneath the tin.
          for (int i = 0; i < count; i += 2) {
            const auto x = x0 + .5f * step + i * step;
            board (x - 34 * mm,
                   -151 * mm,
                   low + 37 * mm,
                   x + 34 * mm,
                   -55 * mm,
                   high - 36 * mm,
                   heart,
                   6 * mm);
          }
          for (const auto x : { x0, x1 })
            board (x - 16 * mm,
                   -157 * mm,
                   low,
                   x + 16 * mm,
                   8 * mm,
                   high,
                   frame,
                   5 * mm);
        }

        void roof () {
          constexpr auto peak = 3450 * mm;
          constexpr auto hip = 2720 * mm;
          constexpr auto west = -4680 * mm;
          for (int dir : { -1, 1 }) {
            const bool front = dir == 1;
            const radians_t pitch = (front ? 14.75f : -24.f) * u::deg;
            const auto end = (front ? 4010 : -2260) * mm / libm::cos (pitch);
            d.push ();
            d.translate (displacement (0 * mm, peak, 0 * mm));
            d.rotate (pitch, mp::axis_x);
            pan (-hip, hip, std::min (0 * mm, end), std::max (0 * mm, end));
            if (front)
              pan (west, -hip, 1675 * mm / libm::cos (pitch), end);
            const auto left = front ? west : -hip;
            board (left,
                   -168 * mm,
                   end - 23 * mm,
                   hip,
                   -2 * mm,
                   end + 23 * mm,
                   frame,
                   6 * mm);
            d.material (.67f, .41f, .065f);
            box (left - 22 * mm,
                 -33 * mm,
                 end - 34 * mm,
                 hip + 20 * mm,
                 8 * mm,
                 end + 34 * mm,
                 tar);
            d.pop ();
          }
          // The upper walls close the gables under the two different
          // pitches. The same solid roof occludes sunlight in cutaway.
          for (int s : { -1, 1 }) {
            d.push ();
            d.rotate (s * 90.f * u::deg, mp::world_up);
            const int strips = far ? 1 : 7;
            for (int i = 0; i < strips; ++i) {
              const auto low = (2381 + i * 1021 / strips) * mm;
              const auto high = (2381 + (i + 1) * 1021 / strips) * mm;
              const auto x0 = [&] (meters_t y) {
                return -std::min (1900 * mm,
                                  (3402 * mm - y) * (s == 1 ? 3.79f : 2.246f));
              };
              const auto x1 = [&] (meters_t y) {
                return std::min (1900 * mm,
                                 (3402 * mm - y) * (s == 1 ? 2.246f : 3.79f));
              };
              d.set_texture (far ? nullptr : spruce, !far);
              d.material (0.f, .69f, 0);
              d.normal (mp::axis_z);
              d.begin (Prim::Quads);
              const auto vertex = [&] (meters_t x, meters_t h) {
                d.uv (meters_value (h), meters_value (x) / 2.92f);
                d.color (scale_display (
                  bark, (h == low ? .77f : 1.f) * scale_factor[one]));
                d.vertex (displacement (x, h, at::half_width));
              };
              vertex (x0 (low), low);
              vertex (x1 (low), low);
              vertex (x1 (high), high);
              vertex (x0 (high), high);
              d.end ();
              d.set_texture (nullptr);
            }
            d.pop ();
          }
          panel (-2400 * mm, 2400 * mm, 2388 * mm, 2895 * mm, 1900 * mm);
          d.push ();
          d.rotate (180.f * u::deg, mp::world_up);
          panel (-2400 * mm, 2400 * mm, 2388 * mm, 2555 * mm, 1900 * mm);
          d.pop ();
          box (-2750 * mm,
               peak - 25 * mm,
               -74 * mm,
               2750 * mm,
               peak + 32 * mm,
               74 * mm,
               tar);
          post (-4370 * mm, 3495 * mm, 1, 2390 * mm);
          post (-4370 * mm, 2030 * mm, 1, 2780 * mm);
          post (2350 * mm, 3450 * mm, -1, 2450 * mm);
          // The front rail spans the two posts. Its exposed ends show
          // the end grain and a weather check. A short set of mortised
          // lookouts projects from the wall above the window.
          board (-4610 * mm,
                 2210 * mm,
                 3385 * mm,
                 2610 * mm,
                 2402 * mm,
                 3590 * mm,
                 frame,
                 10 * mm);
          board (-4610 * mm,
                 2545 * mm,
                 1936 * mm,
                 2610 * mm,
                 2765 * mm,
                 2124 * mm,
                 frame,
                 10 * mm);
          board (-2440 * mm,
                 2325 * mm,
                 -1970 * mm,
                 2440 * mm,
                 2476 * mm,
                 -1780 * mm,
                 frame,
                 6 * mm);
          if (!far) {
            for (const auto x : { -4370 * mm, -2310 * mm, 0 * mm, 2350 * mm }) {
              d.push ();
              d.translate (displacement (x, 2861 * mm, 1830 * mm));
              d.rotate (14.75f * u::deg, mp::axis_x);
              board (-76 * mm,
                     -152 * mm,
                     -110 * mm,
                     76 * mm,
                     19 * mm,
                     2260 * mm,
                     heart,
                     9 * mm);
              d.pop ();
            }
            // Line the ceiling with wood. Shadows still see the room as
            // closed while the visitor looks through its cut planes.
            box (-2260 * mm,
                 2338 * mm,
                 -1800 * mm,
                 2260 * mm,
                 2390 * mm,
                 1800 * mm,
                 lining);
            for (const auto z : { -1630 * mm, -580 * mm, 520 * mm, 1630 * mm })
              board (-2240 * mm,
                     2210 * mm,
                     z - 46 * mm,
                     2240 * mm,
                     2342 * mm,
                     z + 46 * mm,
                     heart,
                     6 * mm);
          }
          d.push ();
          d.translate (at::flue);
          d.material (.55f, .52f, .02f);
          const int sides = far ? 8 : 20;
          mp::emit_cyl_y (d,
                          0 * mm,
                          0 * mm,
                          -1370 * mm,
                          -15 * mm,
                          133 * mm,
                          133 * mm,
                          sides,
                          tar);
          mp::emit_cyl_y (d,
                          0 * mm,
                          0 * mm,
                          -1260 * mm,
                          -1020 * mm,
                          214 * mm,
                          144 * mm,
                          sides,
                          zinc);
          mp::emit_cyl_y (d,
                          0 * mm,
                          0 * mm,
                          50 * mm,
                          114 * mm,
                          221 * mm,
                          47 * mm,
                          sides,
                          iron);
          for (int s : { -1, 1 })
            box (s * 106 * mm - 13 * mm,
                 -50 * mm,
                 -13 * mm,
                 s * 106 * mm + 13 * mm,
                 68 * mm,
                 13 * mm,
                 iron);
          d.pop ();
        }

        void jambs () {
          for (const auto x : { 980 * mm, 2020 * mm })
            board (x - 50 * mm,
                   0 * mm,
                   1709 * mm,
                   x + 50 * mm,
                   2030 * mm,
                   1930 * mm,
                   frame,
                   7 * mm);
          board (906 * mm,
                 2010 * mm,
                 1705 * mm,
                 2094 * mm,
                 2124 * mm,
                 1934 * mm,
                 frame,
                 7 * mm);
          board (1030 * mm,
                 -40 * mm,
                 1722 * mm,
                 1970 * mm,
                 10 * mm,
                 1940 * mm,
                 silver);
          if (far) {
            box (1030 * mm,
                 0 * mm,
                 1870 * mm,
                 1970 * mm,
                 2010 * mm,
                 1910 * mm,
                 heart);
            return;
          }
          board (1040 * mm,
                 1986 * mm,
                 1847 * mm,
                 1960 * mm,
                 2019 * mm,
                 1871 * mm,
                 pine);
          // Recessed pine stops. The leaf swings out over the landing.
          for (const auto x : { 1034 * mm, 1966 * mm }) {
            board (x - 13 * mm,
                   0 * mm,
                   1847 * mm,
                   x + 13 * mm,
                   2010 * mm,
                   1871 * mm,
                   pine);
            const auto trim = x < 1500 * mm ? 965 * mm : 2035 * mm;
            board (trim - 63 * mm,
                   0 * mm,
                   1679 * mm,
                   trim + 63 * mm,
                   2070 * mm,
                   1714 * mm,
                   pine);
          }
          board (890 * mm,
                 2003 * mm,
                 1677 * mm,
                 2110 * mm,
                 2133 * mm,
                 1710 * mm,
                 pine);
        }

        void door (bool section) {
          // Keep the pivot at the origin of the rigid leaf mesh.
          d.push ();
          d.translate (-at::hinge);
          d.material (0, .78f, 0);
          box (1037 * mm,
               20 * mm,
               1880 * mm,
               1963 * mm,
               section ? sill - mm : 1997 * mm,
               1922 * mm,
               ash);
          for (int i = 0; i < 7; i++) {
            const auto x = (1036 + 133 * i) * mm;
            board (x,
                   19 * mm,
                   1872 * mm,
                   x + 131 * mm,
                   section ? sill : 1999 * mm,
                   1931 * mm,
                   { .58f, .396f, .257f },
                   6 * mm);
          }
          for (const auto y : { 303 * mm, 1706 * mm }) {
            if (section && y > sill)
              break;
            board (1078 * mm,
                   y - 62 * mm,
                   1841 * mm,
                   1921 * mm,
                   y + 62 * mm,
                   1874 * mm,
                   heart);
            d.material (.63f, .44f, .03f);
            box (1315 * mm,
                 y - 20 * mm,
                 1928 * mm,
                 1991 * mm,
                 y + 20 * mm,
                 1943 * mm,
                 iron);
            mp::emit_cyl_y (d,
                            1990 * mm,
                            1940 * mm,
                            y - 74 * mm,
                            y + 74 * mm,
                            19 * mm,
                            19 * mm,
                            10,
                            iron);
            for (const auto x : { 1335 * mm, 1550 * mm, 1890 * mm })
              mp::emit_cyl_z (
                d, x, y, 1940 * mm, 1952 * mm, 11 * mm, 9 * mm, 8, zinc, zinc);
          }
          if (section) {
            board (1035 * mm,
                   sill - mm,
                   1865 * mm,
                   1967 * mm,
                   sill + 27 * mm,
                   1938 * mm,
                   aspen);
            d.pop ();
            return;
          }
          for (int s : { -1, 1 }) {
            const auto z = (1901 + 99 * s) * mm;
            for (const auto y : { 878 * mm, 1162 * mm })
              board (1125 * mm,
                     y - 22 * mm,
                     std::min (z, 1901 * mm),
                     1175 * mm,
                     y + 22 * mm,
                     std::max (z, 1901 * mm),
                     heart);
            board (1123 * mm,
                   826 * mm,
                   z - 24 * mm,
                   1177 * mm,
                   1214 * mm,
                   z + 24 * mm,
                   aspen,
                   11 * mm);
          }
          d.pop ();
        }
        // Broken facets, with a rounder upper belt than split firewood.
        void stone (
          std::uint32_t seed, meters_t x, meters_t y, meters_t z, meters_t r) {
          const auto centre = displacement (x, y, z);
          const auto tone = scale_display (
            { .25f, .245f, .24f },
            (.61f + sample (seed).numerical_value_in (one) * .81f) *
              scale_factor[one]);
          auto ring = [&] (int i, int level) {
            const auto theta =
              mp::tau * ((i % 7) / 7.f +
                         .08f * sample (seed + 23).numerical_value_in (one));
            const auto a =
              sample (seed + i % 7 + level * 13).numerical_value_in (one);
            const auto radius = r * ((level == 1 ? .93f : .52f) + .23f * a);
            return centre + displacement (radius * libm::cos (theta),
                                          r * ((level - 1) * .52f + .22f * a),
                                          radius * libm::sin (theta));
          };
          auto face = [&] (const auto& a, const auto& b, const auto& c) {
            d.normal (normalized (
              cross (displacement_value (b - a), displacement_value (c - a))));
            d.vertex (a);
            d.vertex (b);
            d.vertex (c);
          };
          d.begin (Prim::Triangles);
          for (int i = 0; i < 7; i++) {
            for (int j = 0; j < 2; j++) {
              d.color (j ? tone
                         : scale_display (tone, .77f * scale_factor[one]));
              const auto a = ring (i, j), b = ring (i, j + 1);
              const auto c = ring (i + 1, j + 1), f = ring (i + 1, j);
              face (a, b, c);
              face (a, c, f);
            }
            face (ring (i, 2),
                  centre + along (mp::world_up, r * .81f),
                  ring (i + 1, 2));
            face (ring (i + 1, 0),
                  centre - along (mp::world_up, r * .63f),
                  ring (i, 0));
          }
          d.end ();
        }

        void thermometer () {
          d.push ();
          d.translate (at::thermometer);
          d.material (0, .61f, .03f);
          mp::emit_cyl_z (d,
                          0 * mm,
                          0 * mm,
                          -84 * mm,
                          -19 * mm,
                          174 * mm,
                          165 * mm,
                          40,
                          heart,
                          pine);
          d.material (.66f, .32f, .11f);
          mp::emit_cyl_z (d,
                          0 * mm,
                          0 * mm,
                          -21 * mm,
                          -2 * mm,
                          164 * mm,
                          159 * mm,
                          40,
                          brass,
                          brass);
          d.material (0, .52f, .09f);
          mp::emit_cyl_z (d,
                          0 * mm,
                          0 * mm,
                          -4 * mm,
                          0 * mm,
                          150 * mm,
                          149 * mm,
                          40,
                          ash,
                          chalk);
          d.color (brass);
          d.torus (4 * mm, 151 * mm, 6, 40);
          for (int c = -20; c <= 120; c += 5) {
            d.push ();
            d.rotate (reading (sauna_celsius (c)), mp::axis_z);
            const auto half = (c % 20 == 0 ? 3 : 1.4f) * mm;
            const auto inner = (c % 20 == 0 ? 116 : 129) * mm;
            box (
              -half, inner, -mm, half, 141 * mm, 2 * mm, c >= 80 ? red : iron);
            d.pop ();
          }
          d.pop ();
        }

        void needle () {
          d.material (.21f, .42f, 0);
          box (-4 * mm, -34 * mm, 9 * mm, 4 * mm, 112 * mm, 13 * mm, red);
          box (-7 * mm, -43 * mm, 8 * mm, 7 * mm, -12 * mm, 14 * mm, iron);
          mp::emit_cyl_z (d,
                          0 * mm,
                          0 * mm,
                          0 * mm,
                          21 * mm,
                          13 * mm,
                          11 * mm,
                          18,
                          iron,
                          brass);
        }

        void stove () {
          d.push ();
          d.translate (at::stove);
          // Slate hearth, rear heat shield and the sweep of the flue.
          d.material (.06f, .78f, 0);
          for (int i = 0; i < 3; i++) {
            const auto z = (-588 + 482 * i) * mm;
            box (-605 * mm,
                 -2 * mm,
                 z,
                 510 * mm,
                 34 * mm,
                 z + 478 * mm,
                 { .285f, .275f, .27f });
          }
          d.material (.45f, .56f, 0);
          box (-625 * mm,
               36 * mm,
               -573 * mm,
               495 * mm,
               1650 * mm,
               -545 * mm,
               zinc);
          for (int i = 0; i < 5; i++) {
            const auto off = (-570 + i * 244) * mm;
            box (off,
                 40 * mm,
                 -547 * mm,
                 off + 11 * mm,
                 1650 * mm,
                 -531 * mm,
                 tar);
          }
          d.material (.64f, .40f, .02f);
          mp::emit_cyl_y (d,
                          0 * mm,
                          -230 * mm,
                          660 * mm,
                          2380 * mm,
                          93 * mm,
                          93 * mm,
                          24,
                          iron);
          for (const auto y : { 990 * mm, 1620 * mm, 2250 * mm })
            mp::emit_cyl_y (d,
                            0 * mm,
                            -230 * mm,
                            y,
                            y + 21 * mm,
                            102 * mm,
                            102 * mm,
                            24,
                            zinc);
          mp::emit_cyl_y (d,
                          0 * mm,
                          -230 * mm,
                          2280 * mm,
                          2330 * mm,
                          159 * mm,
                          177 * mm,
                          24,
                          tar);

          // The door has a real opening. Leave room for the charge and fire
          // behind the kerb, and keep glass out of the depth and shadow pass.
          d.material (.48f, .44f, .035f);
          box (
            -353 * mm, 89 * mm, -348 * mm, 353 * mm, 225 * mm, 350 * mm, iron);
          box (
            -353 * mm, 495 * mm, -348 * mm, 353 * mm, 626 * mm, 350 * mm, iron);
          box (
            -250 * mm, 207 * mm, -340 * mm, 250 * mm, 509 * mm, 27 * mm, ash);
          for (int s : { -1, 1 }) {
            const auto x = 287 * s * mm;
            box (x - 66 * mm,
                 220 * mm,
                 -348 * mm,
                 x + 66 * mm,
                 500 * mm,
                 348 * mm,
                 iron);
            for (const auto z : { -265 * mm, 265 * mm })
              box (x - 43 * mm,
                   33 * mm,
                   z - 45 * mm,
                   x + 43 * mm,
                   100 * mm,
                   z + 45 * mm,
                   iron);
            for (int j = 0; j < 6; j++) {
              const auto z = (-275 + 97 * j) * mm;
              box (s * 353 * mm - 2 * mm,
                   174 * mm,
                   z,
                   s * 353 * mm + 2 * mm,
                   551 * mm,
                   z + 25 * mm,
                   tar);
            }
          }
          for (int i = -3; i <= 3; i++)
            box ((i * 77 - 29) * mm,
                 562 * mm,
                 349 * mm,
                 (i * 77 + 29) * mm,
                 580 * mm,
                 353 * mm,
                 { .055f, .05f, .046f });
          // Slotted ash drawer. The damper slides over the actual vents.
          d.material (.59f, .53f, 0);
          box (
            -217 * mm, 104 * mm, 344 * mm, 217 * mm, 183 * mm, 361 * mm, zinc);
          for (int i = -4; i <= 4; i++)
            box ((i * 39 - 8) * mm,
                 119 * mm,
                 359 * mm,
                 (i * 39 + 8) * mm,
                 168 * mm,
                 364 * mm,
                 iron);

          // Angle iron basket with three retaining bands around the stones.
          box (
            -390 * mm, 609 * mm, -370 * mm, 390 * mm, 646 * mm, 370 * mm, tar);
          for (int s : { -1, 1 }) {
            const auto x = s * 377 * mm, z = s * 356 * mm;
            for (int t : { -1, 1 })
              box (x - 17 * mm,
                   609 * mm,
                   t * 356 * mm - 17 * mm,
                   x + 17 * mm,
                   863 * mm,
                   t * 356 * mm + 17 * mm,
                   iron);
            for (const auto y : { 681 * mm, 762 * mm, 842 * mm }) {
              box (x - 10 * mm,
                   y,
                   -362 * mm,
                   x + 10 * mm,
                   y + 17 * mm,
                   362 * mm,
                   tar);
              box (-374 * mm,
                   y,
                   z - 12 * mm,
                   374 * mm,
                   y + 17 * mm,
                   z + 12 * mm,
                   tar);
              mp::emit_cyl_z (d,
                              x,
                              y + 9 * mm,
                              370 * mm,
                              379 * mm,
                              6 * mm,
                              6 * mm,
                              6,
                              iron,
                              zinc);
            }
          }
          d.material (0, .81f, .07f);
          for (int layer = 0; layer < 2; layer++)
            for (int i = 0; i < 4; i++)
              for (int j = 0; j < 4; j++) {
                const auto seed = 77 + i * 31 + j * 131 + layer * 47;
                auto offset = [&] (int lane) {
                  return sample (seed + lane).numerical_value_in (one) - .5f;
                };
                const auto x = (i * 172 - 258 + offset (14) * 47) * mm;
                const auto z = (j * 161 - 241 + offset (19) * 42) * mm;
                const auto y = (layer ? 866 : 712) * mm +
                               (i > 0 && i < 3 && j > 0 && j < 3 ? 31 : 0) * mm;
                const auto radius =
                  (layer ? 102 : 112) * mm + offset (31) * 36 * mm;
                stone (seed, x, y + offset (15) * 38 * mm, z, radius);
                if (layer && i == 1 && j == 1)
                  stone (seed + 67, 0 * mm, 902 * mm, 0 * mm, 84 * mm);
                else if (layer && i < 3 && j < 3)
                  stone (seed + 67,
                         (i - 1) * 153 * mm,
                         840 * mm + offset (23) * 78 * mm,
                         (j - 1) * 158 * mm,
                         (66 + offset (41) * 33) * mm);
              }
          d.pop ();
        }

        void hatch () {
          d.push ();
          d.translate (at::stove - at::hatch_hinge);
          d.material (.48f, .44f, .035f);
          for (int s : { -1, 1 }) {
            box (s * 245 * mm - 25 * mm,
                 215 * mm,
                 346 * mm,
                 s * 245 * mm + 25 * mm,
                 504 * mm,
                 404 * mm,
                 tar);
            const auto y = (360 + 152 * s) * mm;
            box (-270 * mm,
                 y - 18 * mm,
                 347 * mm,
                 270 * mm,
                 y + 18 * mm,
                 402 * mm,
                 tar);
            box (-220 * mm,
                 y - 6 * mm,
                 401 * mm,
                 220 * mm,
                 y + 6 * mm,
                 409 * mm,
                 zinc);
            mp::emit_cyl_y (d,
                            280 * mm,
                            374 * mm,
                            y - 37 * mm,
                            y + 37 * mm,
                            19 * mm,
                            19 * mm,
                            10,
                            zinc);
            for (int edge : { -1, 1 })
              mp::emit_cyl_z (d,
                              edge * 242 * mm,
                              y,
                              401 * mm,
                              411 * mm,
                              9 * mm,
                              8 * mm,
                              6,
                              iron,
                              brass);
          }
          mp::emit_cyl_z (d,
                          -249 * mm,
                          360 * mm,
                          383 * mm,
                          451 * mm,
                          25 * mm,
                          22 * mm,
                          12,
                          zinc,
                          brass);
          mp::emit_cyl_y (d,
                          -249 * mm,
                          441 * mm,
                          243 * mm,
                          359 * mm,
                          16 * mm,
                          12 * mm,
                          12,
                          heart);
          glass (-220 * mm,
                 225 * mm,
                 220 * mm,
                 495 * mm,
                 392 * mm,
                 .103f * proportion[one]);

          d.pop ();
        }

        void tinder () {
          const auto tip = at::tinder_tip;
          rod ({}, tip, 6 * mm, 5 * mm, aspen);
          d.lit (false);
          rod (tip,
               tip + displacement (-6 * mm, 42 * mm, 0 * mm),
               12 * mm,
               2 * mm,
               { 1.f, .46f, .05f });
          rod (tip,
               tip + displacement (0 * mm, 21 * mm, 0 * mm),
               13 * mm,
               5 * mm,
               { 1.f, .94f, .57f });
          d.lit (true);
        }

        void damper () {
          d.material (.58f, .37f, .04f);
          for (int i = -4; i <= 4; i++) {
            const auto x = i * 39 * mm;
            box (x - 10 * mm,
                 114 * mm,
                 365 * mm,
                 x + 10 * mm,
                 175 * mm,
                 370 * mm,
                 zinc);
          }
          box (
            -186 * mm, 109 * mm, 363 * mm, 189 * mm, 116 * mm, 372 * mm, tar);
          mp::emit_cyl_z (d,
                          179 * mm,
                          144 * mm,
                          360 * mm,
                          399 * mm,
                          11 * mm,
                          16 * mm,
                          12,
                          iron,
                          brass);
        }
        void rod (const displacement_t& a,
                  const displacement_t& b,
                  meters_t r0,
                  meters_t r1,
                  DisplayColor colour,
                  int sides = 8) {
          const auto dir = direction_of (b - a);
          const auto up = std::abs (direction_value (dir)[1]) > .9f
                            ? mp::axis_x
                            : mp::world_up;
          d.push ();
          d.translate (a);
          d.mult (model_mesh::body_frame ({}, dir, up));
          const meters_t len = length (displacement_value (b - a)) * u::m;
          mp::emit_cyl_z (
            d, 0 * mm, 0 * mm, -mm, len + mm, r0, r1, sides, colour, colour);
          d.pop ();
        }

        // Turn an open profile around the vertical. Negative travel back
        // down the wall also reverses the normals inside the bowl.
        void ring (meters_t y0,
                   meters_t r0,
                   meters_t y1,
                   meters_t r1,
                   DisplayColor tone,
                   int sides = 20) {
          d.color (tone);
          d.begin (Prim::Quads);
          auto point = [&] (int i, meters_t y, meters_t r) {
            const auto theta = mp::tau * i / sides;
            const auto x = libm::cos (theta), z = libm::sin (theta);
            d.normal (direction_of (
              displacement ((y1 - y0) * x, r0 - r1, (y1 - y0) * z)));
            d.vertex (displacement (r * x, y, r * z));
          };
          for (int i = 0; i < sides; i++) {
            point (i, y0, r0);
            point (i, y1, r1);
            point (i + 1, y1, r1);
            point (i + 1, y0, r0);
          }
          d.end ();
        }

        void bucket () {
          d.push ();
          d.translate (at::bucket);
          // Separate tapered staves, an actual inside, and a wire handle
          // wrapped in flax. The handle leans away from the ladle.
          d.material (0, .61f, .07f);
          mp::emit_cyl_y (
            d, 0 * mm, 0 * mm, 3 * mm, 31 * mm, 150 * mm, 150 * mm, 20, heart);
          ring (28 * mm, 149 * mm, 257 * mm, 175 * mm, heart);
          ring (257 * mm, 170 * mm, 26 * mm, 144 * mm, heart);
          for (int i = 0; i < 20; i++) {
            d.push ();
            d.rotate (mp::tau * i / 20, mp::world_up);
            d.translate (displacement (0 * mm, 0 * mm, 148 * mm));
            d.rotate (6.6f * u::deg, mp::axis_x);
            const auto rise =
              274 * mm + 5 * mm * sample (i).numerical_value_in (one);
            // The tiny taper is taken up in the dark caulking.
            board (
              -23 * mm, 3 * mm, -12 * mm, 23 * mm, rise, 7 * mm, aspen, 2 * mm);
            d.pop ();
          }
          d.material (.72f, .41f, .03f);
          for (const auto y : { 47 * mm, 212 * mm }) {
            const auto r = 161 * mm + .115f * y;
            ring (y, r, y + 29 * mm, r + 3 * mm, zinc);
            ring (y + 29 * mm, r + 3 * mm, y + 29 * mm, r - 3 * mm, brass);
            for (int i = 0; i < 8; i++) {
              d.push ();
              d.rotate (mp::tau * i / 8, mp::world_up);
              mp::emit_cyl_z (d,
                              0 * mm,
                              y + 15 * mm,
                              r,
                              r + 6 * mm,
                              5 * mm,
                              4 * mm,
                              6,
                              iron,
                              brass);
              d.pop ();
            }
          }
          auto point = [] (int i) {
            const auto a = mp::tau * i / 36;
            return displacement (210 * mm * libm::sin (a),
                                 231 * mm + 99 * mm * libm::sin (a),
                                 191 * mm * libm::cos (a));
          };
          for (int i = 0; i < 18; i++) {
            d.material (0, .81f, 0);
            rod (
              point (i), point (i + 1), 10 * mm, 10 * mm, i % 2 ? pine : aspen);
          }
          for (int s : { -1, 1 }) {
            d.material (.56f, .31f, 0);
            d.push ();
            d.translate (displacement (0 * mm, 230 * mm, s * 190 * mm));
            d.color (brass);
            d.torus (4 * mm, 15 * mm, 6, 12);
            d.pop ();
          }
          d.pop ();
        }

        void ladle () {
          // Turn the handle and cup from the same billet. Follow the
          // growth rings smoothly round the lip and along the raised grip.
          struct Cut {
            meters_t y, r, bend {};
          };
          d.material (0, .52f, .085f);
          d.set_texture (grain, true);
          const auto carve = [&] (const auto& cuts, int sides, bool shaft) {
            const int last = static_cast<int> (cuts.size ()) - 1;
            const auto corner = [&] (int i, int j) {
              const auto a = mp::tau * j / sides;
              const auto c = libm::cos (a), s = libm::sin (a);
              const auto [y, r, bend] = cuts[i];
              const auto lo = cuts[std::max (0, i - 1)],
                         hi = cuts[std::min (last, i + 1)];
              const auto dy = hi.y - lo.y;
              d.normal (direction_of (displacement (
                dy * c, lo.r - hi.r + (lo.bend - hi.bend) * s, dy * s)));
              const auto z = bend + r * s;
              const auto along = shaft ? y : z + 320 * mm;
              const auto across = r * c + .18f * (shaft ? z : -y);
              d.uv (.54f + meters_value (across) / .29f,
                    .22f + meters_value (along) / .71f);
              d.vertex (displacement (r * c, y, z));
            };
            d.begin (Prim::Quads);
            for (int i = 0; i < last; i++) {
              d.color (shaft ? (i == 2 ? heart : aspen)
                             : (i > 9 ? pine : aspen));
              for (int j = 0; j < sides; j++) {
                corner (i, j);
                corner (i + 1, j);
                corner (i + 1, j + 1);
                corner (i, j + 1);
              }
            }
            d.end ();
          };

          d.push ();
          d.translate (at::bowl);
          std::array<Cut, 15> bowl { { { -40 * mm, mm },
                                       { -39 * mm, 20 * mm },
                                       { -32 * mm, 40 * mm },
                                       { -14 * mm, 57 * mm },
                                       { 5 * mm, 68 * mm },
                                       { 24 * mm, 73 * mm },
                                       { 36 * mm, 74 * mm },
                                       { rim, 71 * mm },
                                       { rim, ladle_radius } } };
          // The inside is a hemisphere. Its level waterline is always a
          // circle, even as the handle tilts to pour.
          for (int i = 1; i <= 6; i++) {
            const auto a = i * mp::tau / 24;
            bowl[8 + i] = { rim - ladle_radius * libm::sin (a),
                            i == 6 ? mm : ladle_radius * libm::cos (a) };
          }
          carve (bowl, 24, false);
          d.pop ();
          d.push ();
          d.rotate (90.f * u::deg, mp::axis_x);
          constexpr std::array<Cut, 10> shaft {
            { { -76 * mm, mm },
              { -74 * mm, 17 * mm },
              { -70 * mm, 19 * mm },
              { -65 * mm, 19 * mm },
              { -42 * mm, 17 * mm },
              { 78 * mm, 15 * mm },
              { 158 * mm, 12 * mm, 3 * mm },
              { 200 * mm, 13 * mm, 7 * mm },
              { 238 * mm, 16 * mm, 16 * mm },
              { 257 * mm, 19 * mm, 25 * mm } }
          };
          carve (shaft, 14, true);
          d.pop ();
          d.set_texture (nullptr);
          d.push ();
          d.translate (at::bowl);
          mp::emit_cyl_y (
            d, 0 * mm, 0 * mm, -40 * mm, -21 * mm, 2 * mm, 2 * mm, 8, pine);
          d.pop ();
          d.push ();
          d.translate (displacement (0 * mm, -24 * mm, -68 * mm));
          d.color (heart);
          d.torus (3 * mm, 24 * mm, 6, 16);
          d.pop ();
        }

        void water () {
          d.material (.08f, .09f, .69f);
          mp::emit_cyl_y (d,
                          0 * mm,
                          0 * mm,
                          -4 * mm,
                          0 * mm,
                          water_radius,
                          water_radius,
                          24,
                          { .15f, .28f, .31f });
          ring (0 * mm, 166 * mm, mm, 160 * mm, { .34f, .45f, .45f }, 24);
        }
        // Rolled metal lip and an enamel shade, hung below the lake beam.
        void porch_lantern (bool lit) {
          d.push ();
          d.translate (at::porch_light);
          const auto ring =
            [&] (int low, int high, int foot, int neck, DisplayColor colour) {
              mp::emit_cyl_y (d,
                              0 * mm,
                              0 * mm,
                              low * mm,
                              high * mm,
                              foot * mm,
                              neck * mm,
                              20,
                              colour);
            };
          if (lit) {
            d.lit (false);
            ring (-74, 52, 48, 46, { 1.f, .77f, .43f });
            d.lit (true);
          } else {
            d.material (.57f, .38f, .07f);
            ring (-96, -84, 40, 65, iron);
            ring (-84, -73, 65, 64, brass);
            ring (44, 52, 153, 153, brass);
            ring (52, 102, 151, 59, tar);
            ring (102, 128, 59, 52, iron);
            ring (128, 135, 52, 45, brass);
            ring (135, 280, 6, 6, iron);
            ring (254, 283, 32, 54, iron);
            for (int i = 0; i < 5; ++i) {
              d.push ();
              d.rotate (mp::tau * i / 5, mp::world_up);
              box (-3 * mm, -74 * mm, 53 * mm, 3 * mm, 51 * mm, 58 * mm, iron);
              d.pop ();
            }
          }
          d.pop ();
        }

        void fixture (bool inside, bool lit) {
          if (!inside)
            porch_lantern (lit);
          d.push ();
          d.translate (inside ? at::lamp : at::sconce);
          const auto r = (inside ? 110 : 73) * mm;
          const auto h = (inside ? 145 : 87) * mm;
          if (!lit) {
            d.material (.57f, .44f, 0);
            const auto colour = inside ? heart : iron;
            box (-49 * mm,
                 -71 * mm,
                 -202 * mm,
                 49 * mm,
                 71 * mm,
                 -53 * mm,
                 colour);
            for (int s : { -1, 1 })
              mp::emit_cyl_y (d,
                              0 * mm,
                              0 * mm,
                              s * h - 12 * mm,
                              s * h + 12 * mm,
                              r,
                              r,
                              16,
                              colour);
            if (!inside)
              mp::emit_cyl_y (
                d, 0 * mm, 0 * mm, h, h + 66 * mm, 131 * mm, 28 * mm, 16, tar);
            const int count = inside ? 14 : 6;
            for (int i = 0; i < count; i++) {
              d.push ();
              d.rotate (mp::tau * i / count, mp::world_up);
              if (inside)
                board (-14 * mm,
                       -h - 21 * mm,
                       r - 7 * mm,
                       14 * mm,
                       h + 21 * mm,
                       r + 9 * mm,
                       aspen);
              else
                box (-4 * mm, -h, r - 8 * mm, 4 * mm, h, r + 4 * mm, tar);
              d.pop ();
            }
          }
          d.lit (!lit);
          d.material (0, .42f, 0);
          const auto radius = r * (lit ? .72f : .68f);
          mp::emit_cyl_y (d,
                          0 * mm,
                          0 * mm,
                          -h + 6 * mm,
                          h - 6 * mm,
                          radius,
                          radius,
                          16,
                          lit ? DisplayColor { .96f, .655f, .28f } : ash);
          d.lit (true);
          d.pop ();
        }

        // A birch round and its two halves share the same sawn section.
        void billet (bool split, bool charred) {
          const auto r = 88 * mm;
          const auto len = 191 * mm;
          d.material (0, .83f, 0);
          const auto bark = charred ? ash : silver;
          const auto end = charred ? heart : aspen;
          const auto point = [&] (int i, meters_t radius, meters_t z) {
            const auto a = i * mp::tau / 16;
            return displacement (
              radius * libm::cos (a), radius * libm::sin (a), z);
          };
          d.begin (Prim::Quads);
          const int sides = split ? 8 : 16;
          for (int i = 0; i < sides; i++) {
            const auto a = point (i, r, 0 * mm), b = point (i + 1, r, 0 * mm);
            const auto light =
              (.79f + sample (i + 14).numerical_value_in (one) * .37f);
            d.color (scale_display (i % 3 ? bark : (charred ? iron : aspen),
                                    light * scale_factor[one]));
            d.normal (direction_of (a + b));
            d.vertex (point (i, r, -len));
            d.vertex (point (i + 1, r, -len));
            d.vertex (point (i + 1, r, len));
            d.vertex (point (i, r, len));
            for (int s : { -1, 1 }) {
              d.normal (s == 1 ? mp::axis_z : -mp::axis_z);
              const auto j = i + (s > 0 ? 1 : 0), k = i + (s < 0 ? 1 : 0);
              auto band =
                [&] (meters_t outside, meters_t inside, DisplayColor col) {
                  d.color (col);
                  d.vertex (point (k, outside, s * len));
                  d.vertex (point (j, outside, s * len));
                  d.vertex (point (j, inside, s * len));
                  d.vertex (point (k, inside, s * len));
                };
              band (r, r - 9 * mm, charred ? iron : heart);
              if (!split && s == 1) {
                band (r - 9 * mm, 54 * mm, aspen);
                band (54 * mm, 51 * mm, pine);
                band (51 * mm, 23 * mm, { .87f, .655f, .44f });
              }
            }
          }
          if (split) {
            d.normal (-mp::world_up);
            d.color (end);
            d.vertex (displacement (-r, 0 * mm, -len));
            d.vertex (displacement (r, 0 * mm, -len));
            d.vertex (displacement (r, 0 * mm, len));
            d.vertex (displacement (-r, 0 * mm, len));
          }
          d.end ();
          for (int s : { -1, 1 }) {
            d.normal (s == 1 ? mp::axis_z : -mp::axis_z);
            const bool cut = !split && s == 1;
            d.color (cut ? pine : end);
            d.begin (Prim::TriangleFan);
            d.vertex (displacement (0 * mm, 0 * mm, s * len));
            for (int i = 0; i <= sides; i++)
              d.vertex (point (
                s == 1 ? i : sides - i, cut ? 23 * mm : r - 9 * mm, s * len));
            d.end ();
          }
        }

        void stores () {
          d.push ();
          d.translate (at::stack);
          board (-448 * mm,
                 -277 * mm,
                 -215 * mm,
                 448 * mm,
                 -229 * mm,
                 215 * mm,
                 silver);
          for (int s : { -1, 1 }) {
            const auto x = 403 * s * mm;
            board (x - 25 * mm,
                   -370 * mm,
                   -193 * mm,
                   x + 25 * mm,
                   397 * mm,
                   191 * mm,
                   heart);
          }
          board (-476 * mm,
                 372 * mm,
                 -223 * mm,
                 476 * mm,
                 415 * mm,
                 256 * mm,
                 silver);
          d.pop ();
          d.push ();
          d.translate (at::block);
          d.material (0, .88f, 0);
          if (far) {
            mp::emit_cyl_y (d,
                            0 * mm,
                            0 * mm,
                            -480 * mm,
                            0 * mm,
                            216 * mm,
                            204 * mm,
                            11,
                            heart);
          } else {
            // Furrowed bark. Each ridge follows a split in the end grain.
            auto bark = [&] (int i, bool top) {
              const auto a = mp::tau * i / 36;
              const auto r = (top ? 202 : 223) * mm +
                             (i % 2 ? 10 : -4) * mm *
                               sample (i % 36 + 8).numerical_value_in (one);
              return displacement (
                r * libm::cos (a), top ? 0 * mm : -480 * mm, r * libm::sin (a));
            };
            d.begin (Prim::Quads);
            for (int i = 0; i < 36; i++) {
              const auto lo = bark (i, false), hi = bark (i, true),
                         end = bark (i + 1, true);
              const auto tint =
                (.77f + .37f * sample (i + 3).numerical_value_in (one));
              d.color (scale_display ({ .41f, .325f, .242f },
                                      tint * scale_factor[one]));
              d.normal (normalized (cross (displacement_value (hi - lo),
                                           displacement_value (end - hi))));
              d.vertex (lo);
              d.vertex (hi);
              d.vertex (end);
              d.vertex (bark (i + 1, false));
            }
            d.end ();
            ring (0 * mm, 213 * mm, mm, 178 * mm, heart, 36);
            ring (mm, 178 * mm, 2 * mm, 174 * mm, aspen, 36);
            ring (2 * mm, 174 * mm, 3 * mm, 112 * mm, pine, 36);
            ring (3 * mm, 112 * mm, 4 * mm, 105 * mm, heart, 36);
            ring (4 * mm, 105 * mm, 5 * mm, mm, pine, 36);
            for (const auto i : { 3, 11, 16, 24 }) {
              d.push ();
              d.rotate (mp::tau * i / 36, mp::world_up);
              d.color (ash);
              d.normal (mp::world_up);
              d.begin (Prim::Triangles);
              d.vertex (displacement (0 * mm, 6 * mm, (41 + i * 5) * mm));
              d.vertex (displacement (-4 * mm, 3 * mm, 195 * mm));
              d.vertex (displacement (3 * mm, 3 * mm, 195 * mm));
              d.end ();
              d.pop ();
            }
          }
          d.pop ();
          if (far) {
            box (-1800 * mm,
                 141 * mm,
                 1950 * mm,
                 -1040 * mm,
                 690 * mm,
                 2360 * mm,
                 pine);
            return;
          }
          d.push ();
          d.translate (at::wood);
          d.material (.46f, .55f, 0);
          box (-225 * mm,
               -282 * mm,
               -207 * mm,
               225 * mm,
               -252 * mm,
               207 * mm,
               iron);
          for (int s : { -1, 1 }) {
            const auto z = s * 200 * mm;
            for (int j : { -1, 1 }) {
              const auto x = j * 185 * mm;
              box (x - 10 * mm,
                   -360 * mm,
                   z - 9 * mm,
                   x + 10 * mm,
                   244 * mm,
                   z + 9 * mm,
                   iron);
            }
            box (-194 * mm,
                 224 * mm,
                 z - 9 * mm,
                 194 * mm,
                 244 * mm,
                 z + 9 * mm,
                 brass);
          }
          d.pop ();
        }
        void benches () {
          for (int level = 0; level < 2; level++) {
            const auto y = level ? at::seat_height : at::step_height;
            const auto z = (level ? -1685 : -988) * mm;
            const int count = level ? 7 : 6;
            const auto pitch = (level ? 96 : 102) * mm;
            for (int j = 0; j < count; j++)
              board (-2201 * mm,
                     y - 44 * mm,
                     z + j * pitch,
                     820 * mm,
                     y,
                     z + (j + 1) * pitch - 9 * mm,
                     aspen,
                     7 * mm);
            for (const auto x : { -2050 * mm, -710 * mm, 698 * mm }) {
              board (x - 41 * mm,
                     y - 119 * mm,
                     z + 10 * mm,
                     x + 41 * mm,
                     y - 43 * mm,
                     z + count * pitch - 54 * mm,
                     heart);
              for (const auto depth :
                   { z + 87 * mm, z + pitch * count - 94 * mm })
                board (x - 37 * mm,
                       0 * mm,
                       depth - 37 * mm,
                       x + 37 * mm,
                       y - 111 * mm,
                       depth + 37 * mm,
                       heart);
            }
            for (int i = 0; i < 2; i++) {
              const auto bottom = y - (143 + 106 * i) * mm;
              board (-2188 * mm,
                     bottom,
                     z + pitch * count - 51 * mm,
                     804 * mm,
                     bottom + 86 * mm,
                     z + pitch * count - 25 * mm,
                     pine,
                     4 * mm);
            }
          }
          for (const auto x : { -1970 * mm, -740 * mm, 614 * mm })
            board (x - 33 * mm,
                   1012 * mm,
                   -1733 * mm,
                   x + 33 * mm,
                   1525 * mm,
                   -1640 * mm,
                   heart);
          for (int i = 0; i < 4; i++) {
            const auto y = (1035 + 123 * i) * mm;
            board (-2172 * mm,
                   y,
                   -1642 * mm,
                   805 * mm,
                   y + 102 * mm,
                   -1605 * mm,
                   aspen,
                   6 * mm);
          }
          // Hit-and-miss vent beneath the lower bench.
          d.push ();
          d.translate (displacement (0 * mm, -1730 * mm, 0 * mm));
          box (-1890 * mm,
               1900 * mm,
               -1734 * mm,
               -1510 * mm,
               2110 * mm,
               -1712 * mm,
               iron);
          for (int i = 0; i < 5; i++) {
            const auto y = (1901 + 45 * i) * mm;
            board (-1903 * mm,
                   y,
                   -1714 * mm,
                   -1497 * mm,
                   y + 26 * mm,
                   -1682 * mm,
                   pine);
          }
          d.pop ();
        }

        // A folded linen towel falling over the slats. Both its weave bands
        // and the small ripples continue round the turn of the cloth.
        void linen () {
          d.push ();
          d.translate (displacement (-1700 * mm, at::seat_height, -1022 * mm));
          d.material (0, .93f, 0, .50f);
          constexpr DisplayColor cream { .93f, .86f, .73f };
          constexpr DisplayColor madder { .67f, .23f, .16f };
          struct Fold {
            meters_t y, z;
          };
          constexpr std::array<Fold, 12> path { { { 3 * mm, -37 * mm },
                                                  { 5 * mm, -426 * mm },
                                                  { 16 * mm, -436 * mm },
                                                  { 30 * mm, -422 * mm },
                                                  { 32 * mm, -360 * mm },
                                                  { 33 * mm, -283 * mm },
                                                  { 28 * mm, -70 * mm },
                                                  { 24 * mm, 0 * mm },
                                                  { 15 * mm, 22 * mm },
                                                  { -6 * mm, 33 * mm },
                                                  { -68 * mm, 34 * mm },
                                                  { -160 * mm, 39 * mm } } };
          auto point = [&] (int i, int j) {
            const auto a = i * 1.41f * u::rad;
            const auto ripple =
              libm::cos (a) * 4 * mm + libm::sin (a * .43f) * 4 * mm;
            const auto [y, z] = path[j];
            return displacement ((i - 12) * 21 * mm,
                                 y + (j >= 2 ? ripple : 0 * mm),
                                 z + (j > 7 ? ripple : 0 * mm));
          };
          d.state ().cull = false;
          d.begin (Prim::Quads);
          for (int i = 0; i < 24; i++) {
            for (int j = 0; j < 11; j++) {
              d.color ((i == 1 || i == 3 || i == 20 || i == 22 || j == 4)
                         ? madder
                         : cream);
              const auto a = point (i, j), b = point (i, j + 1);
              const auto c = point (i + 1, j + 1), f = point (i + 1, j);
              d.normal (normalized (cross (displacement_value (b - a),
                                           displacement_value (f - a))));
              d.vertex (a);
              d.vertex (b);
              d.vertex (c);
              d.vertex (f);
            }
          }
          d.end ();
          d.state ().cull = true;
          for (int i = 0; i < 24; i++) {
            const auto p = point (i, 11);
            rod (p,
                 p + displacement (2 * mm, (-21 + 3 * (i % 3)) * mm, 3 * mm),
                 4 * mm,
                 2 * mm,
                 cream,
                 5);
          }
          d.pop ();
        }

        // A hand-tied bundle of young birch shoots. Each leaf folds down
        // either side of its vein, catching a different patch of lamplight.
        void birch () {
          d.push ();
          d.translate (displacement (-142 * mm, 933 * mm, -1184 * mm));
          d.rotate (19.f * u::deg, mp::world_up);
          for (int i = 0; i < 9; i++) {
            const auto root = displacement (
              0 * mm, (i % 3 - 1) * 11 * mm, (i / 3 - 1) * 11 * mm);
            const auto neck = root + displacement (167 * mm, 0 * mm, 0 * mm);
            const auto end = neck + displacement ((411 + (i * 73) % 186) * mm,
                                                  (i % 3) * 49 * mm,
                                                  (i - 4) * 43 * mm);
            d.material (0, .92f, 0);
            rod (root, neck, 6 * mm, 5 * mm, heart, 5);
            rod (neck, end, 5 * mm, 2 * mm, heart, 5);
            d.material (0, .67f, 0, .13f);
            d.state ().cull = false;
            for (int j = 0; j < 9; j++) {
              const auto origin = neck + (end - neck) * ((j + 2) * .091f);
              const auto side = (i + j) % 2 == 0 ? 1 : -1;
              const auto dx = (54 + (i * 11 + j * 19) % 53) * mm;
              const auto dz = side * (39 + j * 4) * mm;
              const auto rise = (34 + (i * 19 + j * 7) % 41) * mm;
              const auto tip = origin + displacement (dx, rise / 4, dz);
              const auto middle = origin + displacement (dx / 2, rise, dz / 2);
              const auto width = displacement (dz * .34f, 0 * mm, -dx * .34f);
              d.begin (Prim::Triangles);
              for (int s : { -1, 1 }) {
                d.color (s == 1 ? DisplayColor { .34f, .45f, .17f }
                                : DisplayColor { .45f, .54f, .23f });
                const auto edge =
                  middle + s * width - along (mp::world_up, 22 * mm);
                for (const auto& p : { origin, tip }) {
                  const auto n =
                    normalized (cross (displacement_value (edge - p),
                                       displacement_value (middle - p)));
                  d.normal (n[1] < 0 ? -n : n);
                  d.vertex (p);
                  d.vertex (n[1] < 0 ? middle : edge);
                  d.vertex (n[1] < 0 ? edge : middle);
                }
              }
              d.end ();
            }
            d.state ().cull = true;
          }
          for (int i = 0; i < 6; i++) {
            const auto x = (106 + 8 * i) * mm;
            rod (displacement (x, 0 * mm, 0 * mm),
                 displacement (x + 5 * mm, 0 * mm, 0 * mm),
                 24 * mm,
                 24 * mm,
                 i % 2 ? aspen : pine,
                 12);
          }
          d.pop ();
        }

        // The bank determines how many bays are needed to reach open water.
        // Keep the walk level with the deck, with piles below each pair of
        // stringers. The ladder can then sit on the side of the final bay.
        void landing (bool distant) {
          far = distant;
          const meters_t w = at::landing_half_width;
          const meters_t end = at::landing_step;
          if (far) {
            box (-w, -186 * mm, 0 * mm, w, 0 * mm, end, { .48f, .415f, .346f });
          } else {
            const auto pitch = end / 14;
            for (int i = 0; i < 14; i++) {
              const auto z = i * pitch;
              board (-w,
                     -49 * mm,
                     z + 3 * mm,
                     w,
                     0 * mm,
                     z + pitch - 3 * mm,
                     silver,
                     5 * mm);
            }
            board (-729 * mm,
                   -262 * mm,
                   1660 * mm,
                   729 * mm,
                   -167 * mm,
                   1850 * mm,
                   heart);
          }
          for (int side : { -1, 1 }) {
            const auto x = side * 602 * mm;
            if (!far) {
              board (x - 72 * mm,
                     -170 * mm,
                     0 * mm,
                     x + 72 * mm,
                     -47 * mm,
                     end,
                     heart);
              d.material (.62f, .32f, .03f);
              for (int i : { 0, 6, 12, 13 }) {
                const auto z = (i + .5f) * end / 14;
                mp::emit_cyl_y (
                  d, x, z, -2 * mm, 2 * mm, 9 * mm, 7 * mm, 6, tar);
              }
            }
            d.material (0, .8f, 0);
            mp::emit_cyl_y (d,
                            x,
                            1750 * mm,
                            -2500 * mm,
                            far ? -179 * mm : -259 * mm,
                            113 * mm,
                            97 * mm,
                            far ? 6 : 12,
                            ash);
          }
          far = false;
        }

        void ladder () {
          d.material (.81f, .25f, .1f);
          constexpr DisplayColor metal { .66f, .69f, .70f };
          for (int side : { -1, 1 }) {
            const auto z = side * 251 * mm;
            auto bend = [&] (int i) {
              const auto a = i * mp::tau / 24;
              return displacement (-47 * mm + 217 * mm * libm::cos (a),
                                   469 * mm + 217 * mm * libm::sin (a),
                                   z);
            };
            for (int i = 0; i < 12; i++)
              rod (bend (i), bend (i + 1), 22 * mm, 22 * mm, metal);
            rod (displacement (170 * mm, 0 * mm, z),
                 bend (0),
                 22 * mm,
                 22 * mm,
                 metal);
            rod (displacement (-264 * mm, -1260 * mm, z),
                 bend (12),
                 22 * mm,
                 22 * mm,
                 metal);
            mp::emit_cyl_y (
              d, 170 * mm, z, -4 * mm, 28 * mm, 49 * mm, 34 * mm, 12, zinc);
          }
          for (int i = 0; i < 5; i++) {
            const auto y = (-160 - 253 * i) * mm;
            box (
              -306 * mm, y - 20 * mm, -251 * mm, -222 * mm, y, 251 * mm, metal);
            box (-303 * mm, y, -230 * mm, -225 * mm, y + 6 * mm, 230 * mm, tar);
          }
        }

        void porch_furniture () {
          using namespace bastu_model;
          if (far) {
            model_mesh::record (d, porch_far);
            return;
          }
          const auto& left = sauna_chairs ()[0];
          const auto& right = sauna_chairs ()[1];
          const model_mesh::ReliefPaint materials[] {
            { paint_left_skid, grain, left.facing },
            { paint_right_skid, grain, right.facing },
            { paint_left_bearer, grain, left.across () },
            { paint_right_bearer, grain, right.across () },
            { paint_bark, spruce, mp::world_up },
          };
          model_mesh::record (d, porch, false, nullptr, materials);
        }

        void hooks () {
          board (2196 * mm,
                 1510 * mm,
                 46 * mm,
                 2235 * mm,
                 1630 * mm,
                 1710 * mm,
                 frame,
                 8 * mm);
          for (int i = 0; i < 4; ++i) {
            const auto z = (180 + i * 470) * mm;
            rod (displacement (2200 * mm, 1563 * mm, z),
                 displacement (2120 * mm, 1610 * mm, z),
                 16 * mm,
                 21 * mm,
                 heart,
                 12);
            rod (displacement (2126 * mm, 1606 * mm, z),
                 displacement (2111 * mm, 1617 * mm, z),
                 21 * mm,
                 18 * mm,
                 aspen,
                 12);
          }
          for (const auto z : { 83 * mm, 875 * mm, 1675 * mm })
            rod (displacement (2198 * mm, 1570 * mm, z),
                 displacement (2190 * mm, 1570 * mm, z),
                 10 * mm,
                 9 * mm,
                 brass,
                 8);
        }

        void pegs () {
          board (-2235 * mm,
                 1507 * mm,
                 -445 * mm,
                 -2190 * mm,
                 1634 * mm,
                 977 * mm,
                 heart);
          for (int i = 0; i < 4; i++) {
            const auto z = (-272 + 360 * i) * mm;
            rod (displacement (-2195 * mm, 1563 * mm, z),
                 displacement (-2042 * mm, 1599 * mm, z),
                 18 * mm,
                 26 * mm,
                 aspen,
                 10);
          }
        }

        void shield () {
          d.push ();
          d.translate (at::stove);
          d.material (.45f, .56f, 0);
          box (
            490 * mm, 36 * mm, -580 * mm, 510 * mm, 1650 * mm, 512 * mm, zinc);
          for (int i = 0; i < 5; i++) {
            const auto off = (-570 + i * 244) * mm;
            box (
              478 * mm, 40 * mm, off, 495 * mm, 1650 * mm, off + 11 * mm, tar);
          }
          d.pop ();
        }

        // Seal the section like a joiner's model. A darker line under the
        // pale cut, lapped ends and timber pins distinguish it from a fence.
        void cap (meters_t left, meters_t right, meters_t z, meters_t y) {
          board (left,
                 y - 19 * mm,
                 z - 101 * mm,
                 right,
                 y + 2 * mm,
                 z + 106 * mm,
                 heart);
          board (left,
                 y,
                 z - 105 * mm,
                 right,
                 y + 34 * mm,
                 z + 110 * mm,
                 frame,
                 6 * mm);
          for (auto x : { left + 64 * mm, right - 64 * mm }) {
            for (int side : { -1, 1 })
              mp::emit_cyl_y (d,
                              x,
                              z + side * 54 * mm,
                              y + 32 * mm,
                              y + 36 * mm,
                              10 * mm,
                              9 * mm,
                              8,
                              heart);
          }
        }

        void reveal (int cut) {
          const auto low = sill, high = 2420 * mm;
          board (1030 * mm,
                 -40 * mm,
                 1722 * mm,
                 1970 * mm,
                 10 * mm,
                 1940 * mm,
                 silver);
          for (const auto x : { 980 * mm, 2020 * mm })
            board (x - 49 * mm,
                   0 * mm,
                   1709 * mm,
                   x + 49 * mm,
                   low,
                   1930 * mm,
                   frame);
          cap (-2211 * mm, 1031 * mm, 1814 * mm, low);
          cap (1970 * mm, 2211 * mm, 1814 * mm, low);
          cap (-2211 * mm, 2211 * mm, -1814 * mm, high);
          board (-2230 * mm,
                 2321 * mm,
                 -1918 * mm,
                 2230 * mm,
                 high,
                 -1701 * mm,
                 heart);
          for (int s : { -1, 1 }) {
            d.push ();
            d.rotate (s * 90.f * u::deg, mp::world_up);
            const auto head = s == cut ? low : high;
            if (s != cut)
              board (-1900 * mm,
                     2321 * mm,
                     2214 * mm,
                     1900 * mm,
                     head,
                     2414 * mm,
                     heart);
            cap ((s == cut && s < 0 ? -1710 : -1920) * mm,
                 (s == cut && s > 0 ? 1710 : 1920) * mm,
                 2316 * mm,
                 head);
            d.pop ();
          }
          // Retain a solid end cap on the exposed rear corner.
          const auto x = cut * 2316 * mm;
          board (x - 104 * mm,
                 0 * mm,
                 -1876 * mm,
                 x + 103 * mm,
                 high,
                 -1714 * mm,
                 heart);
          board (x - 106 * mm,
                 high - 2 * mm,
                 -1921 * mm,
                 x + 106 * mm,
                 high + 34 * mm,
                 -1710 * mm,
                 frame);
          d.push ();
          d.translate (at::stove);
          d.material (.56f, .44f, 0);
          mp::emit_cyl_y (d,
                          0 * mm,
                          -230 * mm,
                          2360 * mm,
                          2390 * mm,
                          114 * mm,
                          114 * mm,
                          24,
                          zinc);
          mp::emit_cyl_y (d,
                          0 * mm,
                          -230 * mm,
                          2389 * mm,
                          2392 * mm,
                          90 * mm,
                          90 * mm,
                          24,
                          iron);
          d.pop ();
        }

        void shell (int cut) {
          walls (cut);
          if (cut)
            reveal (cut);
          else {
            jambs ();
            roof ();
            if (!far)
              fixture (false, false);
          }
          if (!far && cut >= 0)
            pegs ();
          if (!far && cut <= 0) {
            hooks ();
            shield ();
          }
        }

        void room () {
          floor ();
          back_wall ();
          stores ();
          porch_furniture ();
          if (far)
            return;
          stove ();
          thermometer ();
          fixture (true, false);
          fixture (true, true);
          benches ();
          linen ();
          birch ();
          bucket ();
        }
      };

      // Retain the Geomini outlines once, sharing the pointer's calibration.
      render::TextList dial_scale (render::Renderer& renderer) {
        render::Font font (render::TrueTypeFont::load (platform::asset_path (
                             "fonts/Geomini-SemiBold.ttf")),
                           U"012468−°C");
        font.upload (renderer);
        render::TextList list;
        render::TextStyle style;
        style.size = 28.f; // millimetres
        style.red = .20f;
        style.green = .17f;
        style.blue = .14f;
        for (int c = -20; c <= 120; c += 20) {
          const auto a = reading (sauna_celsius (c));
          font.draw (list,
                     -82.f * libm::sin (a),
                     11.f - 82.f * libm::cos (a),
                     c < 0 ? "−20" : std::to_string (c),
                     style,
                     render::TextAlign::Center);
        }
        font.draw (list, 0, 106.f, "°C", style, render::TextAlign::Center);
        return list;
      }

      Mat4 shift (const displacement_t& at) {
        return Mat4::translation (displacement_value (at));
      }
    }
  }

  void SaunaModel::rebuild (render::Renderer& renderer,
                            StructureShading* batch) {
    m_room.reset ();
    m_pine = load_tiled_tga (renderer, "textures/weathered-timber.tga");
    m_spruce = load_tiled_tga (renderer, "textures/sauna-spruce.tga");
    m_end = load_tiled_tga (renderer, "textures/sauna-end.tga");
    m_metal = load_tiled_tga (renderer, "textures/folded-sheet.tga");
    bath::Joinery shop (
      m_pine.get (), m_spruce.get (), m_end.get (), m_metal.get ());
    auto retain = [&] {
      shop.d.batch_static_materials ();
      auto mesh = renderer.create_mesh (shop.d);
      shop.d.clear ();
      return mesh;
    };
    shop.landing (true);
    m_landing_far = retain ();
    shop.landing (false);
    m_landing = retain ();
    shop.ladder ();
    m_ladder = retain ();
    shop.far = true;
    shop.room ();
    shop.shell (0);
    m_exterior = retain ();
    shop.far = false;
    const int first = shop.cuts;
    shop.door (true);
    m_cut_door = retain ();
    shop.cuts = first;
    shop.door (false);
    m_door = retain ();
    shop.fixture (false, true);
    m_lights = retain ();
    shop.needle ();
    m_needle = retain ();
    m_scale = bath::dial_scale (renderer);
    shop.hatch ();
    m_hatch = retain ();
    shop.tinder ();
    m_tinder = retain ();
    shop.damper ();
    m_draft = retain ();
    model_mesh::record (shop.d, bastu_model::cap);
    m_cap = retain ();
    model_mesh::record (shop.d, bastu_model::linen);
    m_linen = retain ();
    // Retain a row at each fill level. Only the top row may be
    // incomplete, so the whole outdoor stack takes three draws.
    const auto rows = [&] (auto& meshes, bool split, bool charred) {
      using bath::mm;
      for (int i = 0; i < static_cast<int> (meshes.size ()); i++) {
        shop.d.push ();
        if (split) {
          const auto z = charred ? (136 * i + 98) * mm : (187 * i - 93) * mm;
          shop.d.translate (displacement ((i * 16 - 8) * mm, 0 * mm, z));
          shop.d.rotate (90.f * u::deg, bath::mp::world_up);
          if (charred)
            shop.d.scale (.77f, 1.f, 1.f);
        } else {
          shop.d.translate (displacement (
            (i * 190 - 285) * mm, 0 * mm, (i * 23 % 37 - 18) * mm));
          shop.d.rotate ((i * 47.f) * u::deg, bath::mp::axis_z);
        }
        shop.billet (split, charred);
        shop.d.pop ();
        meshes[i] = renderer.create_mesh (shop.d);
      }
      shop.d.clear ();
    };
    rows (m_rounds, false, false);
    rows (m_splits, true, false);
    rows (m_charge, true, true);
    shop.ladle ();
    m_dipper = retain ();
    shop.water ();
    m_water = retain ();

    // Keep the entire interior, its crevice shading, and its motion IDs
    // intact as the camera crosses the threshold. Only the envelope swaps.
    const int before = shop.cuts;
    for (int i = 0; i < 2; i++) {
      shop.cuts = before;
      shop.shell (i ? 1 : -1);
      m_reveal[i] = retain ();
    }
    shop.cuts = before;
    shop.shell (0);
    m_shell = retain ();
    shop.room ();
    StructureShading::record (
      renderer,
      batch,
      std::move (shop.d),
      .48f * u::m,
      platform::cache_path ("ao-sauna.bin"),
      [this] (render::MeshPtr mesh) { m_room = std::move (mesh); });
  }

  void SaunaModel::draw_dipper (render::Renderer& renderer,
                                const render::MeshTransform& grip,
                                std::uint64_t id,
                                proportion_t fill) const {
    if (!m_dipper)
      return;
    renderer.draw_mesh_at (*m_dipper, grip, id);
    if (fill <= 0.f * one)
      return;
    // Keep the surface horizontal. No fill can stand higher than the
    // lowest point of the rim, so the water runs out naturally at 90°.
    const auto up = grip.local.transform_vector (Vec3 (0, 1, 0));
    const auto size = length (up);
    if (size <= 0 || up[1] <= 0)
      return;
    const auto vertical = up[1] / size;
    const auto tilt = std::sqrt (std::max (0.f, 1.f - vertical * vertical));
    const auto drop = std::max (
      tilt, 1.f - .95f * std::clamp (fill.numerical_value_in (one), 0.f, 1.f));
    if (drop >= .999f)
      return;
    const auto radius = bath::ladle_radius * std::sqrt (1.f - drop * drop);
    const auto scale =
      size * meters_value (radius) / meters_value (bath::water_radius);
    const auto lip = sauna_layout::bowl + along (bath::mp::world_up, bath::rim);
    auto centre = grip.local.transform_point (displacement_value (lip));
    centre[1] -= size * meters_value (bath::ladle_radius) * drop;
    const auto model =
      Mat4::translation (centre) * Mat4::scaling (Vec3 (scale, scale, scale));
    renderer.draw_mesh_at (*m_water, { model, grip.origin }, id ? id + 1 : 0);
  }

  void SaunaModel::draw (render::Renderer& renderer,
                         const render::MeshTransform& frame,
                         const SaunaPose& pose,
                         meters_t distance,
                         std::uint64_t base) const {
    namespace at = sauna_layout;
    using bath::mm;
    using bath::shift;
    if (!m_exterior || distance > 650.f * u::m)
      return;
    const auto place =
      [&] (const render::MeshPtr& mesh, const Mat4& local, int id) {
        renderer.draw_mesh_at (
          *mesh, { frame.local * local, frame.origin }, base ? base + id : 0);
      };
    const bool far = !m_room || distance > 68.f * u::m;
    auto tip = at::deck_end;
    for (int i = 0; i < 4 && pose.landing >= (i + 1) * at::landing_step; i++) {
      const auto p = displacement (at::landing_x, 0 * mm, tip);
      place (far ? m_landing_far : m_landing, shift (p), 16 + i);
      tip += at::landing_step;
    }
    if (far) {
      renderer.draw_mesh_at (*m_exterior, frame, base ? base + 15 : 0);
      return;
    }
    if (tip > at::deck_end) {
      const auto x = at::landing_x - at::landing_half_width;
      place (m_ladder, shift (displacement (x, 0 * mm, tip - 620 * mm)), 20);
    }
    const auto yaw = [] (radians_t angle) {
      return Mat4::rotation (angle, Vec3 (0, 1, 0));
    };
    const auto angle =
      at::swing * std::clamp (pose.door.numerical_value_in (one), 0.f, 1.f);
    const bool section = base && pose.cutaway;
    if (section) {
      place (m_reveal[pose.cut_right ? 1 : 0], {}, 25);
      if (pose.uncover < 1.f * proportion[one]) {
        const auto fade = [&] (const auto& mesh, Mat4 local, int id) {
          renderer.draw_mesh_at (
            *mesh,
            { frame.local * local, frame.origin, pose.uncover },
            base + id);
        };
        fade (m_shell, {}, 24);
        if (pose.lamp)
          fade (m_lights, {}, 2);
        fade (m_door, shift (at::hinge) * yaw (angle), 1);
      }
    } else {
      place (m_shell, {}, 24);
    }
    renderer.draw_mesh_at (*m_room, frame, base);
    if (!section || !pose.cut_right) {
      if (!pose.occupied[2])
        place (m_cap, {}, 30);
      if (!pose.occupied[3])
        place (m_linen, {}, 31);
    }
    if (section || distance < 10.f * u::m) {
      const auto pivot = shift (at::thermometer);
      place (m_needle,
             pivot * Mat4::rotation (bath::reading (pose.temperature),
                                     Vec3 (0, 0, 1)),
             21);
      if (base && !m_scale.empty ()) {
        auto marks = m_scale;
        const auto dial = frame.local * pivot;
        const auto origin = position_value (frame.origin) +
                            dial.transform_point (Vec3 (0, 0, .005f));
        marks.place (origin,
                     dial.transform_vector (Vec3 (.001f, 0, 0)),
                     dial.transform_vector (Vec3 (0, .001f, 0)));
        renderer.draw_world_labels (marks);
      }
    }
    place (section ? m_cut_door : m_door,
           shift (at::hinge) * yaw (angle),
           section ? 26 : 1);
    if (pose.lamp && !section)
      place (m_lights, {}, 2);
    const auto fire = stove_motion (pose.stove);
    place (m_hatch, shift (at::hatch_hinge) * yaw (fire.hatch), 27);
    if (fire.split)
      place (m_splits[0],
             shift (*fire.split + displacement (8 * mm, 0 * mm, 93 * mm)),
             28);
    if (fire.tinder)
      place (m_tinder, shift (fire.grip), 29);
    const auto vent = displacement (
      fire.vent.value_or ((pose.draft ? 19 : 0) * mm), 0 * mm, 0 * mm);
    place (m_draft, shift (at::stove + vent), 3);
    const auto level =
      std::clamp (pose.water.numerical_value_in (one), 0.f, 1.f);
    if (level > 0.f) {
      const auto y = at::water_low + (at::water_high - at::water_low) * level;
      const auto scale = .876f + .130f * level;
      place (
        m_water,
        shift (at::bucket + along (bath::mp::world_up, y - at::step_height)) *
          Mat4::scaling (Vec3 (scale, 1, scale)),
        4);
    }
    if (pose.dipper)
      place (m_dipper, shift (at::dipper) * yaw (90.f * u::deg), 5);
    auto stack = [&] (const auto& rows,
                      int n,
                      const displacement_t& at,
                      meters_t y0,
                      meters_t rise,
                      int id) {
      const int count = static_cast<int> (rows.size ());
      for (int i = 0; n > 0; i++, n -= count) {
        const auto up = along (bath::mp::world_up, y0 + i * rise);
        place (rows[std::min (n, count) - 1], shift (at + up), id + i);
      }
    };
    stack (
      m_rounds, std::min (pose.rounds, 12), at::stack, -141 * mm, 176 * mm, 6);
    stack (m_splits,
           std::min (pose.splits - (fire.split ? 1 : 0), 8),
           at::wood,
           -252 * mm,
           88 * mm,
           9);
    stack (m_charge, std::min (pose.logs, 4), at::stove, 225 * mm, 87 * mm, 13);
  }
}
