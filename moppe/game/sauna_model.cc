#include <moppe/game/sauna_model.hh>

#include <moppe/game/bastu_loft_model.hh>
#include <moppe/game/bastu_model.hh>
#include <moppe/game/bastu_wood_model.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/loose_gear.hh>
#include <moppe/game/mesh_primitives.hh>
#include <moppe/game/sauna_site.hh>
#include <moppe/game/structure_shading.hh>
#include <moppe/platform/platform.hh>
#include <moppe/render/draw.hh>
#include <moppe/shared/tiled_texture.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace moppe::game {
  namespace {
    namespace bath {
      namespace mp = mesh_primitives;
      namespace at = sauna_layout;
      using render::Prim;

      // Only a changing quilt streams vertices. Both end poses live on
      // the GPU. The two exports have the same cutting pattern so every
      // stitch (including the contrast yarn) keeps its motion history.
      struct Quilt {
        render::IndexedMesh flat;
        std::vector<render::Vertex> full, folded;
        std::vector<std::uint16_t> corners;
        explicit Quilt (int i) {
          namespace loft = bastu_loft_model;
          flat = model_mesh::prepare (i ? loft::quilt_right : loft::quilt_left);
          auto lifted = model_mesh::prepare (i ? loft::quilt_right_sleep
                                               : loft::quilt_left_sleep);
          if (flat.vertices.size () != lifted.vertices.size () ||
              flat.vertices.size () > 65535 || flat.indices != lifted.indices)
            throw std::runtime_error ("Mismatched sauna quilt keyframes");
          full = std::move (lifted.vertices);
          folded = flat.vertices;
          corners.assign (flat.indices.begin (), flat.indices.end ());
          flat.indices.clear ();
        }

        bool draw (render::Renderer& renderer,
                   const render::MeshTransform& frame,
                   proportion_t load,
                   std::uint64_t id) {
          const auto phase = load.numerical_value_in (one);
          // First sweep the lip towards the feet. Its centre rises with
          // the knees and the hands draw it back over the shoulders.
          const auto gather =
            smoothstep (.157f, .409f, phase) - smoothstep (.597f, .941f, phase);
          const auto lift = smoothstep (.325f, .855f, phase);
          const auto tuck =
            smoothstep (.392f, .612f, phase) - smoothstep (.612f, .81f, phase);
          for (std::size_t n = 0; n < folded.size (); ++n) {
            const auto& a = flat.vertices[n];
            const auto& b = full[n];
            auto& out = folded[n];
            const auto to_foot = std::clamp ((.65f - a.pz) * .74f, 0.f, 1.f);
            const auto along = gather * to_foot;
            const auto raised = std::lerp (a.py, b.py, lift);
            const auto height =
              raised + along * (.048f + .024f * std::sin (a.pz * 30.f)) +
              tuck * std::max (0.f, b.py - a.py) * .68f;
            const auto p = frame.local.transform_point (
              Vec3 (a.px, height, a.pz + .855f * along));
            const Vec3 normal (std::lerp (a.nx, b.nx, lift),
                               std::lerp (a.ny, b.ny, lift),
                               std::lerp (a.nz, b.nz, lift));
            const auto v = frame.local.transform_vector (normalized (
              Vec3 (normal[0], normal[1], normal[2] * (1.f + 1.65f * gather))));
            out.px = p[0];
            out.py = p[1];
            out.pz = p[2];
            out.nx = v[0];
            out.ny = v[1];
            out.nz = v[2];
            out.wind = static_cast<std::uint8_t> (
              a.wind + (int (b.wind) - int (a.wind)) * lift + .5f);
          }
          return renderer.draw_deformed (
            { folded, corners, flat.runs, frame.origin, 1u }, id);
        }
      };

      bool move_quilt (render::Renderer& renderer,
                       const render::MeshTransform& frame,
                       int i,
                       proportion_t load,
                       std::uint64_t id) {
        if (load <= .157f * proportion[one] || load >= .941f * proportion[one])
          return false;
        static constexpr int keys[2] = {};
        auto& quilt = renderer.cached_resource<Quilt> (
          &keys[i], [i] (auto&) { return Quilt (i); });
        return quilt.draw (renderer, frame, load, id);
      }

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
      constexpr DisplayColor oxblood { .57f, .202f, .118f };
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
        render::DrawList& d;
        const render::Texture* grain;
        const render::Texture* spruce;
        const render::Texture* end_grain;
        const render::Texture* steel;
        int cuts = 0;
        bool far = false;

        Joinery (render::DrawList& list,
                 const render::Texture* wood,
                 const render::Texture* facing,
                 const render::Texture* end,
                 const render::Texture* roof)
            : d (list), grain (wood), spruce (facing), end_grain (end),
              steel (roof) {}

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
          // Carry the painted casing across the distant silhouette. Leave
          // the lake view clear, with putty only at the perimeter.
          for (const auto x : { a, b })
            board (x - 46 * mm,
                   low,
                   1915 * mm,
                   x + 46 * mm,
                   high,
                   1948 * mm,
                   oxblood);
          board (a - 72 * mm,
                 high - 38 * mm,
                 1917 * mm,
                 b + 72 * mm,
                 high + 39 * mm,
                 1954 * mm,
                 oxblood);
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
            const auto bead = x + (x == a ? 43 : -43) * mm;
            board (bead - 10 * mm,
                   low + 51 * mm,
                   1816 * mm,
                   bead + 10 * mm,
                   high - 51 * mm,
                   1851 * mm,
                   aspen);
            peg (x, high, 1954 * mm);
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
            const auto in = (y == low ? 1 : -1) * 44 * mm;
            board (a + 32 * mm,
                   y + in - 7 * mm,
                   1816 * mm,
                   b - 32 * mm,
                   y + in + 7 * mm,
                   1851 * mm,
                   aspen);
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
          box (a - 65 * mm,
               low - 21 * mm,
               1977 * mm,
               b + 65 * mm,
               low - 7 * mm,
               1991 * mm,
               zinc);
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

        // The three spaces have independent sight lines. The partition
        // is the edge of the hot room. The ladder lands on its dry side.
        void envelope (bool section) {
          const auto top = section ? sill : 2390 * mm;
          d.push ();
          d.rotate (-90.f * u::deg, mp::world_up);
          panel (-at::half_depth, at::half_depth, 0 * mm, top, at::half_width);
          if (section)
            cap (-1755 * mm, 1910 * mm, 2316 * mm, sill);
          d.pop ();
          constexpr auto left = at::entry_x - 470 * mm;
          constexpr auto right = at::entry_x + 470 * mm;
          if (!section) {
            window_wall (at::lake, left);
            panel (left, right, 2010 * mm, top, at::half_depth);
            d.push ();
            d.translate (at::shift_entry);
            jambs ();
            d.pop ();
          } else {
            panel (-2230 * mm, left, 0 * mm, top, at::half_depth);
            cap (-2211 * mm, left, 1814 * mm, sill);
            cap (right, 4400 * mm, 1814 * mm, sill);
          }
          panel (right, 4390 * mm, 0 * mm, top, at::half_depth);
          board (-2424 * mm,
                 0 * mm,
                 1760 * mm,
                 -2212 * mm,
                 top + 6 * mm,
                 1922 * mm,
                 frame,
                 8 * mm);
          if (!section && !far)
            pegs ();
        }

        void divider () {
          // A true 100 mm CLT panel. The door opens away from the stove.
          // Only the dry side has a stop, leaving the hot-side pull smooth.
          d.push ();
          d.rotate (90.f * u::deg, mp::world_up);
          constexpr auto high = 2360 * mm;
          const auto leaf = [&] (int a, int b, meters_t y, meters_t h) {
            if (h <= y)
              return;
            board (a * mm, y, 2299 * mm, b * mm, h, 2329 * mm, lining);
            board (a * mm, y, 2329 * mm, b * mm, h, 2369 * mm, heart);
            board (a * mm, y, 2369 * mm, b * mm, h, 2399 * mm, pine);
            const int count = std::max (1, (b - a + 81) / 137);
            for (int i = 0; i < count; ++i) {
              const auto x0 = (a + i * (b - a) / count) * mm;
              const auto x1 = (a + (i + 1) * (b - a) / count) * mm;
              board (x0, y, 2284 * mm, x1 - mm, h, 2300 * mm, lining);
              board (x0, y, 2397 * mm, x1 - mm, h, 2413 * mm, pine);
            }
          };
          leaf (-1740, -1450, 0 * mm, high);
          leaf (-550, 1735, 0 * mm, high);
          leaf (-1450, -550, 1990 * mm, high);
          for (int s : { -1, 1 }) {
            const auto x = (-1000 + s * 482) * mm;
            board (x - 37 * mm,
                   0 * mm,
                   2255 * mm,
                   x + 37 * mm,
                   2045 * mm,
                   2425 * mm,
                   frame,
                   6 * mm);
            for (auto y : { 216 * mm, 1844 * mm })
              peg (x, y, 2426 * mm);
          }
          board (-1542 * mm,
                 1982 * mm,
                 2255 * mm,
                 -458 * mm,
                 2056 * mm,
                 2425 * mm,
                 frame,
                 6 * mm);
          board (-1450 * mm,
                 0 * mm,
                 2248 * mm,
                 -550 * mm,
                 14 * mm,
                 2431 * mm,
                 heart);
          d.pop ();
        }

        // A small round borrowed light, set into the inner door's frame.
        void inner_door () {
          d.push ();
          d.translate (displacement (-22 * mm, 0 * mm, -458 * mm));
          d.rotate (90.f * u::deg, mp::world_up);
          constexpr auto high = 1968 * mm;
          board (
            -440 * mm, 41 * mm, -24 * mm, 440 * mm, 1170 * mm, 24 * mm, heart);
          for (int i = 0; i < 7; ++i) {
            const auto l = (i * 126 - 440) * mm;
            board (l,
                   41 * mm,
                   -28 * mm,
                   l + 124 * mm,
                   1170 * mm,
                   29 * mm,
                   lining,
                   4 * mm);
          }
          for (int s : { -1, 1 })
            board (s * 399 * mm - 41 * mm,
                   39 * mm,
                   -38 * mm,
                   s * 399 * mm + 41 * mm,
                   high,
                   39 * mm,
                   pine,
                   5 * mm);
          board (
            -365 * mm, 1630 * mm, -28 * mm, 365 * mm, high, 29 * mm, lining);
          for (int s : { -1, 1 }) {
            board (s * 295 * mm - 65 * mm,
                   1170 * mm,
                   -28 * mm,
                   s * 295 * mm + 65 * mm,
                   1630 * mm,
                   29 * mm,
                   lining);
            for (int y : { 822, 1066 })
              board (288 * mm,
                     (y - 19) * mm,
                     std::min (s * 92 * mm, 0 * mm),
                     332 * mm,
                     (y + 19) * mm,
                     std::max (s * 92 * mm, 0 * mm),
                     heart);
            board (286 * mm,
                   775 * mm,
                   (s * 93 - 21) * mm,
                   334 * mm,
                   1114 * mm,
                   (s * 93 + 21) * mm,
                   aspen,
                   10 * mm);
          }
          d.push ();
          d.translate (displacement (0 * mm, 1400 * mm, 0 * mm));
          bullseye (165 * mm, 230 * mm, 56 * mm, lining);
          for (int s : { -1, 1 }) {
            for (int j = 0; j < 32; ++j) {
              d.push ();
              d.rotate (j * mp::tau / 32, mp::axis_z);
              d.material (.57f, .43f, .052f);
              box (-20 * mm,
                   154 * mm,
                   s * 28 * mm - 10 * mm,
                   20 * mm,
                   187 * mm,
                   s * 28 * mm + 10 * mm,
                   brass);
              if (j % 4 == 0)
                peg (0 * mm, 171 * mm, s * 38 * mm);
              d.pop ();
            }
          }
          d.pop ();
          for (int y : { 232, 1727 }) {
            d.material (.58f, .35f, .082f);
            box (-467 * mm,
                 (y - 27) * mm,
                 38 * mm,
                 -229 * mm,
                 (y + 27) * mm,
                 50 * mm,
                 iron);
            mp::emit_cyl_y (d,
                            -454 * mm,
                            37 * mm,
                            (y - 68) * mm,
                            (y + 68) * mm,
                            15 * mm,
                            15 * mm,
                            16,
                            brass);
          }
          d.pop ();
        }

        void lobby () {
          d.push ();
          d.rotate (90.f * u::deg, mp::world_up);
          panel (-at::half_depth, at::half_depth, 0 * mm, 2390 * mm, at::east);
          d.pop ();
          d.push ();
          d.rotate (180.f * u::deg, mp::world_up);
          panel (-4390 * mm, -2230 * mm, 0 * mm, 2390 * mm, at::half_depth);
          d.pop ();
          for (int x : { -2320, 2350, 4480 }) {
            board ((x - 94) * mm,
                   0 * mm,
                   -1920 * mm,
                   (x + 94) * mm,
                   2390 * mm,
                   -1708 * mm,
                   frame,
                   8 * mm);
          }
          if (far)
            return;
          d.push ();
          d.translate (at::shift_hooks);
          hooks ();
          d.pop ();
          d.push ();
          d.translate (at::entry_lamp);
          d.rotate (-90.f * u::deg, mp::world_up);
          d.translate (-at::lamp);
          fixture (true, false);
          fixture (true, true);
          d.pop ();
        }

        void stair () {
          const radians_t pitch = libm::atan2 (785 * mm, 2460 * mm);
          for (int s : { -1, 1 }) {
            const auto z = (-405 + s * 373) * mm;
            d.push ();
            d.translate (displacement (3240 * mm, 0 * mm, z));
            d.rotate (pitch, mp::axis_z);
            board (-68 * mm,
                   -8 * mm,
                   -30 * mm,
                   68 * mm,
                   2730 * mm,
                   30 * mm,
                   frame,
                   8 * mm);
            d.pop ();
            board (2308 * mm,
                   2380 * mm,
                   z - 32 * mm,
                   2376 * mm,
                   3200 * mm,
                   z + 32 * mm,
                   pine,
                   7 * mm);
            for (int i = 1; i <= 10; ++i) {
              const auto x = (3240 - i * 78.5f) * mm;
              mp::emit_cyl_z (d,
                              x,
                              (i * 246 - 20) * mm,
                              z - 34 * mm,
                              z + 34 * mm,
                              12 * mm,
                              12 * mm,
                              10,
                              iron,
                              brass);
            }
          }
          for (int i = 1; i <= 10; i++) {
            const auto x = (3240 - i * 78.5f) * mm, y = i * 246 * mm;
            board (x - 58 * mm,
                   y - 42 * mm,
                   -746 * mm,
                   x + 58 * mm,
                   y,
                   -64 * mm,
                   aspen,
                   6 * mm);
          }
        }

        void loft () {
          // The 100 mm slab is the steamy room's inner ceiling.
          for (int i = 0; i < 3; i++) {
            const auto a = i == 0 ? 2360 : (i == 1 ? 2390 : 2430);
            const auto b = i == 0 ? 2390 : (i == 1 ? 2430 : 2460);
            board (-2240 * mm,
                   a * mm,
                   -1740 * mm,
                   2360 * mm,
                   b * mm,
                   1740 * mm,
                   i == 1 ? heart : pine,
                   4 * mm);
          }
          for (int s : { -1, 1 }) {
            d.push ();
            d.rotate (s * 90.f * u::deg, mp::world_up);
            panel (-at::half_depth,
                   at::half_depth,
                   2390 * mm,
                   wall_plate,
                   s < 0 ? at::half_width : at::east);
            d.pop ();
          }
          gable (false);
          if (far)
            return;
          for (int s : { -1, 1 }) {
            const auto a = (s < 0 ? -1720 : 22) * mm;
            const auto b = (s < 0 ? -863 : 1720) * mm;
            for (int i = 0; i <= (s < 0 ? 4 : 8); i++) {
              const auto z = a + i * (b - a) / (s < 0 ? 4 : 8);
              board (2273 * mm,
                     2455 * mm,
                     z - 17 * mm,
                     2308 * mm,
                     3062 * mm,
                     z + 17 * mm,
                     heart);
            }
            board (2250 * mm,
                   3058 * mm,
                   a - 28 * mm,
                   2332 * mm,
                   3128 * mm,
                   b + 28 * mm,
                   pine,
                   9 * mm);
          }
          d.material (.45f, .48f, .05f);
          mp::emit_cyl_y (d,
                          1690 * mm,
                          -1350 * mm,
                          2455 * mm,
                          4840 * mm,
                          165 * mm,
                          165 * mm,
                          26,
                          tar);
          for (int y : { 2460, 2520, 3680, 4570 })
            mp::emit_cyl_y (d,
                            1690 * mm,
                            -1350 * mm,
                            y * mm,
                            (y + 35) * mm,
                            (y == 2460 ? 245 : 179) * mm,
                            179 * mm,
                            28,
                            zinc);
          // Crossed spindles protect the insulated chimney from loose bedding.
          for (int x : { 1230, 2130 })
            board ((x - 23) * mm,
                   2460 * mm,
                   -936 * mm,
                   (x + 23) * mm,
                   3080 * mm,
                   -890 * mm,
                   iron);
          for (int y : { 2630, 2820, 3010 }) {
            rod (displacement (1230 * mm, y * mm, -905 * mm),
                 displacement (2130 * mm, y * mm, -905 * mm),
                 12 * mm,
                 12 * mm,
                 iron);
            rod (displacement (1230 * mm, y * mm, -905 * mm),
                 displacement (1230 * mm, y * mm, -1710 * mm),
                 12 * mm,
                 12 * mm,
                 iron);
          }
          d.push ();
          d.translate (at::loft_lamp - at::lamp);
          fixture (true, false);
          fixture (true, true);
          d.pop ();
        }

        // Two piles under each bearer. The outer pair support the
        // winter seats on the return of the porch.
        void floor () {
          using namespace sauna_layout;
          d.material (0, .83f, 0);
          box (-half_width,
               -225 * mm,
               -half_depth,
               east,
               -31 * mm,
               half_depth,
               ash);
          for (int i = 0; i < 5; ++i) {
            constexpr int piles[] { -4370, -2330, -510, 2340, 4480 };
            const auto x = piles[i] * mm;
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
          for (int i = 0; i < 48; ++i) {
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

        void porch_frame () {
          using namespace bastu_model;
          if (far) {
            model_mesh::record (d, veranda_far);
            return;
          }
          const model_mesh::ReliefPaint materials[] {
            { paint_plate, spruce, mp::axis_x },
            { paint_upright, spruce, mp::world_up },
            { paint_west_knee,
              spruce,
              direction_of (displacement (-mm, mm, {})) },
            { paint_east_knee,
              spruce,
              direction_of (displacement (mm, mm, {})) },
            { paint_rafter, spruce, mp::axis_z },
            { paint_soffit, spruce, mp::axis_x },
            { paint_oxblood, grain, mp::axis_x },
            { paint_oak_end, end_grain },
          };
          model_mesh::record (d, veranda, false, nullptr, materials);
        }

        // Galvanised pans. Their folds run with the fall, with a folded
        // verge beyond the last bargeboard. The shorter western return
        // shelters the chairs without extending the heated envelope.
        void pan (meters_t x0,
                  meters_t x1,
                  meters_t low,
                  meters_t high,
                  bool sarked = false) {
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
          for (int i = 0; !sarked && i < count; i += 2) {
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

        // The visible roof, the shell of the loft and the lid of the
        // hot room are independent. In particular we can remove the
        // roof for a view up the ladder without losing the floor above.
        static constexpr auto ridge = at::ridge;
        static constexpr auto peak = at::peak;
        static constexpr auto wall_plate = at::wall_plate;
        static constexpr auto eave = 357 * mm;

        // A circular through-opening. Rays at 45 degrees land exactly on
        // the corners of the square recess. No coplanar board behind glass.
        void bullseye (meters_t radius,
                       meters_t outer,
                       meters_t thickness,
                       DisplayColor timber) {
          const int count = far ? 12 : 48;
          for (int s : { -1, 1 }) {
            const auto face = s * thickness / 2;
            d.material (0, .58f, .04f);
            d.set_texture (far ? nullptr : spruce, !far);
            d.normal (s < 0 ? -mp::axis_z : mp::axis_z);
            d.begin (Prim::Quads);
            for (int i = 0; i < count; ++i) {
              const auto vertex = [&] (int n, bool outside) {
                const auto a = mp::tau * n / count;
                const auto c = libm::cos (a), t = libm::sin (a);
                const auto r = outside
                                 ? outer / std::max (std::abs (c), std::abs (t))
                                 : radius;
                d.color (s > 0 ? timber : lining);
                d.uv (meters_value (r * t) / .86f,
                      meters_value (r * c) / 2.92f);
                d.vertex (displacement (r * c, r * t, face));
              };
              vertex (i, false);
              vertex (i, true);
              vertex (i + s, true);
              vertex (i + s, false);
            }
            d.end ();
            d.set_texture (nullptr);
          }
          const auto before = d.state ();
          d.state ().blend = d.state ().glass = true;
          d.state ().depth_write = false;
          const bool marine = radius == 315 * mm;
          if (marine)
            radius = 300 * mm;
          d.push ();
          if (marine)
            d.translate (displacement (0 * mm, 0 * mm, -20 * mm));
          d.material (0, .085f, .47f);
          d.begin (Prim::Triangles);
          for (int s : { -1, 1 }) {
            d.normal (s > 0 ? mp::axis_z : -mp::axis_z);
            d.color ({ .41f, .60f, .72f },
                     (s > 0 ? .31f : .16f) * proportion[one]);
            for (int i = 0; i < count; ++i) {
              d.vertex (displacement_t {});
              for (int n : { i, i + s }) {
                const auto a = mp::tau * n / count;
                d.vertex (displacement (
                  radius * libm::cos (a), radius * libm::sin (a), 0 * mm));
              }
            }
          }
          d.end ();
          d.pop ();
          d.state (before);
        }

        // Fill the two rakes board by board, keeping the porthole clear.
        void gable (bool lake) {
          const int s = lake ? 1 : -1;
          const auto face = s * at::half_depth;
          const auto span = at::east + at::half_width;
          const int courses = far ? 6 : 46;
          const auto pitch = span / courses;
          const auto light = -500 * mm;
          const auto low = 3320 * mm;
          const auto square = 370 * mm;
          for (int i = 0; i < courses; ++i) {
            const auto a = -at::half_width + i * pitch;
            const auto b = a + pitch;
            const auto h = at::gable_top (a), k = at::gable_top (b);
            const auto make = [&] (meters_t l,
                                   meters_t r,
                                   meters_t lower,
                                   meters_t yl,
                                   meters_t yr) {
              if (r <= l || std::min (yl, yr) <= lower)
                return;
              const auto dark =
                .925f + .146f * sample (i + 19).numerical_value_in (one);
              const auto edge = std::min ((r - l) / 4, 5 * mm);
              d.set_texture (far ? nullptr : spruce, !far);
              d.material (0, .71f, .045f);
              d.begin (Prim::Quads);
              for (int side : { -1, 1 }) {
                const auto colour = side < 0 ? lining : bark;
                const auto z = face - (side < 0 ? s * 140 : 0) * mm;
                const auto plank = [&] (meters_t x0,
                                        meters_t x1,
                                        meters_t y0,
                                        meters_t y1,
                                        int f0,
                                        int f1) {
                  d.normal (direction_of (displacement (
                    s * (f1 - f0) * mm, 0 * mm, s * side * (x1 - x0))));
                  const auto point = [&] (meters_t x, meters_t y, int f) {
                    d.color (scale_display (
                      colour, (f ? .58f : dark) * scale_factor[one]));
                    d.uv (meters_value (x) / .86f,
                          meters_value (y + (i % 7) * 157 * mm) / 2.92f);
                    d.vertex (displacement (x, y, z - s * side * f * mm));
                  };
                  if (s * side > 0) {
                    point (x0, lower, f0);
                    point (x1, lower, f1);
                    point (x1, y1, f1);
                    point (x0, y0, f0);
                  } else {
                    point (x1, lower, f1);
                    point (x0, lower, f0);
                    point (x0, y0, f0);
                    point (x1, y1, f1);
                  }
                };
                if (far)
                  plank (l, r, yl, yr, 0, 0);
                else {
                  plank (l, l + edge, yl, yl, 6, 0);
                  plank (l + edge, r - edge, yl, yr, 0, 0);
                  plank (r - edge, r, yr, yr, 0, 6);
                }
              }
              d.end ();
              d.set_texture (nullptr);
            };
            const auto base = 2375 * mm;
            if (b <= light - square || a >= light + square) {
              make (a, b, base, h, k);
              continue;
            }
            const auto l = std::max (a, light - square);
            const auto r = std::min (b, light + square);
            make (a, l, base, h, at::gable_top (l));
            make (l, r, base, low - square, low - square);
            make (l, r, low + square, at::gable_top (l), at::gable_top (r));
            make (r, b, base, at::gable_top (r), k);
          }
          d.push ();
          d.translate (displacement (light, low, s * 1830 * mm));
          if (!lake)
            d.rotate (180.f * u::deg, mp::world_up);
          bullseye (315 * mm, square, 140 * mm, bark);
          d.pop ();
          for (int dir : { -1, 1 }) {
            const auto width =
              dir < 0 ? ridge + at::half_width : at::east - ridge;
            const radians_t pitch = libm::atan2 (peak - wall_plate, width);
            const auto length = width / libm::cos (pitch);
            d.push ();
            d.translate (displacement (ridge, peak, s * 1768 * mm));
            d.rotate (-dir * pitch, mp::axis_z);
            const auto end = dir * (length + 92 * mm);
            board (std::min (0 * mm, end),
                   -109 * mm,
                   -102 * mm,
                   std::max (0 * mm, end),
                   71 * mm,
                   102 * mm,
                   frame,
                   8 * mm);
            d.pop ();
          }
        }

        void roof () {
          // A separate lean-to keeps the old car seats out of the rain.
          // The high end fits under the sill of the upper round light.
          constexpr auto west = -4680 * mm;
          constexpr auto east = 4880 * mm;
          d.push ();
          d.translate (displacement (0 * mm, 2925 * mm, 1810 * mm));
          d.rotate (13.f * u::deg, mp::axis_x);
          pan (west, east, 0 * mm, 2115 * mm, true);
          d.material (.63f, .48f, .07f);
          box (west - 17 * mm,
               -45 * mm,
               2125 * mm,
               east + 17 * mm,
               7 * mm,
               2143 * mm,
               tar);
          d.pop ();
          for (int s : { -1, 1 }) {
            const auto run = s < 0 ? ridge + at::half_width : at::east - ridge;
            const radians_t pitch = libm::atan2 (peak - wall_plate, run);
            const auto end = (run + eave) / libm::cos (pitch);
            d.push ();
            d.translate (displacement (ridge, peak + 186 * mm, 0 * mm));
            d.rotate (s * 90.f * u::deg, mp::world_up);
            d.rotate (pitch, mp::axis_x);
            pan (-2260 * mm, 2260 * mm, -18 * mm, end);
            board (-2265 * mm,
                   -168 * mm,
                   end - 29 * mm,
                   2265 * mm,
                   2 * mm,
                   end + 17 * mm,
                   frame,
                   6 * mm);
            d.material (.67f, .41f, .065f);
            box (-2270 * mm,
                 -46 * mm,
                 end + 14 * mm,
                 2270 * mm,
                 7 * mm,
                 end + 31 * mm,
                 tar);
            for (auto z : { -2190 * mm, 2190 * mm }) {
              // Two overlapping windboards under the folded metal verge.
              const auto edge = z < 0 * mm ? -2280 * mm : 2280 * mm;
              board (edge - 18 * mm,
                     -176 * mm,
                     -23 * mm,
                     edge + 18 * mm,
                     -21 * mm,
                     end + 18 * mm,
                     oxblood);
              board (edge - 25 * mm,
                     -64 * mm,
                     -25 * mm,
                     edge + 25 * mm,
                     9 * mm,
                     end + 26 * mm,
                     silver);
              board (z - 50 * mm,
                     -214 * mm,
                     -23 * mm,
                     z + 50 * mm,
                     -54 * mm,
                     end,
                     frame,
                     6 * mm);
            }
            d.pop ();
          }
          board (ridge - 84 * mm,
                 peak - 120 * mm,
                 -2260 * mm,
                 ridge + 84 * mm,
                 peak + 140 * mm,
                 2260 * mm,
                 heart);
          box (ridge - 112 * mm,
               peak + 126 * mm,
               -2280 * mm,
               ridge + 112 * mm,
               peak + 220 * mm,
               2280 * mm,
               tar);
          porch_frame ();
          d.push ();
          d.translate (at::flue);
          d.material (.55f, .52f, .02f);
          const int sides = far ? 10 : 28;
          mp::emit_cyl_y (d,
                          0 * mm,
                          0 * mm,
                          -1100 * mm,
                          -15 * mm,
                          133 * mm,
                          133 * mm,
                          sides,
                          tar);
          mp::emit_cyl_y (d,
                          0 * mm,
                          0 * mm,
                          -1030 * mm,
                          -734 * mm,
                          240 * mm,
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
          // A proud lintel and oak pins above the outward swing.
          board (847 * mm,
                 2011 * mm,
                 1926 * mm,
                 2153 * mm,
                 2126 * mm,
                 1982 * mm,
                 oxblood,
                 7 * mm);
          board (822 * mm,
                 2120 * mm,
                 1900 * mm,
                 2178 * mm,
                 2155 * mm,
                 2010 * mm,
                 silver);
          for (const auto x : { 980 * mm, 2020 * mm })
            peg (x, 2065 * mm, 1982 * mm);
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
          d.translate (at::shift_entry - at::hinge);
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
            // Iron roses and brass pins travel with the leaf.
            for (const auto y : { 878 * mm, 1162 * mm }) {
              d.material (.71f, .36f, .07f);
              const auto base = (1901 + s * 31) * mm;
              mp::emit_cyl_z (d,
                              1150 * mm,
                              y,
                              base - 7 * mm,
                              base + 7 * mm,
                              46 * mm,
                              46 * mm,
                              16,
                              iron,
                              iron);
              mp::emit_cyl_z (d,
                              1150 * mm,
                              y,
                              z - 30 * mm,
                              z + 30 * mm,
                              12 * mm,
                              12 * mm,
                              10,
                              brass,
                              brass);
              board (1125 * mm,
                     y - 22 * mm,
                     std::min (z, 1901 * mm),
                     1175 * mm,
                     y + 22 * mm,
                     std::max (z, 1901 * mm),
                     heart);
            }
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

        void birch_log (const model_mesh::Mesh& log) {
          using namespace bastu_wood_model;
          const model_mesh::ReliefPaint materials[] {
            { paint_chalk, spruce, mp::axis_z },
            { paint_silver, spruce, mp::axis_z },
            { paint_lichen, spruce, mp::axis_z },
            { paint_fibre, spruce, mp::axis_z },
            { paint_straw, spruce, mp::axis_z },
            { paint_sap, end_grain },
            { paint_flesh, end_grain },
            { paint_pith, end_grain },
            { paint_knot, end_grain },
          };
          model_mesh::record (d, log, false, nullptr, materials);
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
        void linen (displacement_t at) {
          d.push ();
          d.translate (at);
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
        // A lifebuoy on the outer face of the porch post. It belongs to
        // the first bay, so a woodland sauna gets neither buoy nor pier.
        void lifebuoy () {
          d.push ();
          d.translate (displacement (
            -4534 * mm - at::landing_x, 1330 * mm, 3495 * mm - at::deck_end));
          d.rotate (-90.f * u::deg, mp::world_up);
          d.material (.64f, .43f, .04f);
          box (-36 * mm, 128 * mm, -94 * mm, 36 * mm, 223 * mm, -76 * mm, zinc);
          mp::emit_cyl_z (d,
                          0 * mm,
                          174 * mm,
                          -82 * mm,
                          54 * mm,
                          10 * mm,
                          10 * mm,
                          12,
                          brass,
                          brass);
          box (-9 * mm, 166 * mm, 44 * mm, 9 * mm, 211 * mm, 59 * mm, brass);
          constexpr DisplayColor orange { .99f, .264f, .071f };
          constexpr DisplayColor flax { .87f, .76f, .55f };
          constexpr int sectors = 64, sides = 12;
          constexpr meters_t radius = 254 * mm, tube = 69 * mm;
          d.material (0, .48f, .13f);
          d.begin (Prim::Quads);
          const auto point = [&] (int i, int j) {
            const auto theta = mp::tau * i / sectors, phi = mp::tau * j / sides;
            const auto r = radius + tube * libm::cos (phi);
            const auto x = libm::cos (theta), y = libm::sin (theta);
            d.normal (unit_direction (Vec3 (
              x * libm::cos (phi), y * libm::cos (phi), libm::sin (phi))));
            d.vertex (displacement (r * x, r * y, tube * libm::sin (phi)));
          };
          for (int i = 0; i < sectors; ++i) {
            d.color (i % 16 >= 6 && i % 16 < 10 ? chalk : orange);
            for (int j = 0; j < sides; ++j) {
              point (i, j);
              point (i + 1, j);
              point (i + 1, j + 1);
              point (i, j + 1);
            }
          }
          d.end ();
          // Four grab loops pass beneath the canvas bands.
          d.material (0, .86f, 0);
          const auto cord = [&] (int i) {
            const auto theta = mp::tau * i / sectors;
            const auto bow = libm::cos (2.f * theta);
            const auto r = radius + tube - 6 * mm + 58 * mm * bow * bow;
            return displacement (r * libm::cos (theta),
                                 r * libm::sin (theta) - 10 * mm * bow * bow,
                                 0 * mm);
          };
          for (int i = 0; i < sectors; ++i)
            rod (cord (i), cord (i + 1), 8 * mm, 8 * mm, flax, 6);
          d.pop ();
        }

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
              board (
                -w,
                -49 * mm,
                z + 3 * mm,
                w,
                0 * mm,
                z + pitch - 3 * mm,
                scale_display (
                  silver,
                  (.94f + .12f * sample (i + 81).numerical_value_in (one)) *
                    scale_factor[one]),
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
              for (int i = 0; i < 14; ++i) {
                const auto z = (i + .5f) * end / 14;
                mp::emit_cyl_y (
                  d, x, z, -2 * mm, 2 * mm, 9 * mm, 7 * mm, 6, tar);
              }
              // Weather boards protect the end grain at the edge.
              const auto outside = side * (w - 15 * mm);
              board (outside - 12 * mm,
                     -143 * mm,
                     3 * mm,
                     outside + 12 * mm,
                     -52 * mm,
                     end - 3 * mm,
                     bark,
                     4 * mm);
              d.material (.5f, .5f, .04f);
              for (int z : { 125, 1750 })
                rod (displacement (outside, -91 * mm, z * mm),
                     displacement (outside + side * 16 * mm, -91 * mm, z * mm),
                     13 * mm,
                     11 * mm,
                     zinc);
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

        // Cabin-space pieces. The two coarser bed meshes include their
        // covers. Keep each fine quilt independent of its sleeper.
        enum class LoftDetail { close, middle, distant };

        void loft_beds (LoftDetail level) {
          namespace loft = bastu_loft_model;
          model_mesh::record (d,
                              level == LoftDetail::close    ? loft::beds
                              : level == LoftDetail::middle ? loft::beds_mid
                                                            : loft::beds_far);
        }

        void loft_port (LoftDetail level) {
          namespace loft = bastu_loft_model;
          model_mesh::record (d,
                              level == LoftDetail::close    ? loft::port
                              : level == LoftDetail::middle ? loft::port_mid
                                                            : loft::port_far);
        }

        void dry_gear (LoftDetail level) {
          namespace loft = bastu_loft_model;
          if (level == LoftDetail::distant) {
            model_mesh::record (d, loft::dry_gear_far);
            return;
          }
          const model_mesh::ReliefPaint materials[] {
            { loft::paint_seat, grain, mp::axis_x },
            { loft::paint_rack, spruce, mp::axis_x },
            { loft::paint_slat, spruce, mp::axis_x },
            { loft::paint_bearer, grain, mp::axis_z },
            { loft::paint_leg, grain, mp::world_up },
          };
          const auto& mesh =
            level == LoftDetail::close ? loft::dry_gear : loft::dry_gear_mid;
          model_mesh::record (d, mesh, false, nullptr, materials);
        }

        void outdoor_kitchen () {
          d.push ();
          d.translate (at::grill);
          // A folded iron firebox, with an open shelf for dry birch below.
          const auto edge = 580 * mm;
          const auto top = grate_height;
          for (int side : { -1, 1 }) {
            const auto z = side * 510 * mm;
            for (int x : { -530, 530, 1310 })
              board ((x - 38) * mm,
                     -740 * mm,
                     z - 38 * mm,
                     (x + 38) * mm,
                     x > 0 ? top - 60 * mm : -54 * mm,
                     z + 38 * mm,
                     red);
            board (-570 * mm,
                   -438 * mm,
                   z - 40 * mm,
                   1350 * mm,
                   -355 * mm,
                   z + 40 * mm,
                   frame);
            const auto a = side * 560 * mm;
            box (a - 20 * mm, -65 * mm, -edge, a + 20 * mm, top, edge, iron);
            box (
              -edge, -65 * mm, a - 20 * mm, edge, 154 * mm, a + 20 * mm, iron);
            box (
              -edge, top - 33 * mm, a - 20 * mm, edge, top, a + 20 * mm, zinc);
          }
          box (-edge, -65 * mm, -edge, edge, 0 * mm, edge, ash);
          for (int i = 0; i < 7; ++i) {
            const auto z = (-570 + i * 164) * mm;
            board (edge, top - 60 * mm, z, 1400 * mm, top, z + 159 * mm, pine);
          }
          if (!far) {
            for (int i = -10; i <= 10; ++i) {
              const auto x = i * 51 * mm;
              box (
                x - 7 * mm, top - 15 * mm, -edge, x + 7 * mm, top, edge, zinc);
            }
            for (int i = 0; i < 12; ++i) {
              const auto x = (-490 + i * 150) * mm;
              board (x, -355 * mm, -edge, x + 136 * mm, -325 * mm, edge, bark);
            }
            for (int j = 0; j < 4; ++j)
              for (int i = 0; i < 5 - j; ++i) {
                const auto x = (640 + 130 * i + 63 * j) * mm;
                const auto y = (-260 + 111 * j) * mm;
                const auto end =
                  (495 + 46 * libm::sin ((i + 3 * j) * u::rad)) * mm;
                mp::emit_cyl_z (d,
                                x,
                                y,
                                -120 * mm,
                                end,
                                61 * mm,
                                64 * mm,
                                9,
                                (i + j) % 3 ? silver : bark,
                                aspen);
              }
            linen (displacement (1000 * mm, top, 564 * mm));
          }
          d.pop ();
        }

        void coffee_pot () {
          // A blue enamel coffee pot with a rolled lip and a bail.
          d.push ();
          d.translate (displacement (0 * mm, -120 * mm, 0 * mm));
          constexpr DisplayColor blue { .12f, .31f, .43f };
          d.material (.32f, .28f, .43f);
          ring (0 * mm, 114 * mm, 171 * mm, 99 * mm, blue);
          ring (171 * mm, 99 * mm, 206 * mm, 72 * mm, blue);
          ring (206 * mm, 78 * mm, 214 * mm, 78 * mm, chalk);
          ring (214 * mm, 78 * mm, 228 * mm, 0 * mm, blue);
          mp::emit_cyl_y (
            d, 0 * mm, 0 * mm, 224 * mm, 252 * mm, 17 * mm, 22 * mm, 12, iron);
          rod (displacement (-81 * mm, 76 * mm, 0 * mm),
               displacement (-188 * mm, 196 * mm, 0 * mm),
               41 * mm,
               20 * mm,
               blue);
          for (int s : { -1, 1 })
            rod (displacement (0 * mm, 145 * mm, s * 100 * mm),
                 displacement (0 * mm, 322 * mm, s * 61 * mm),
                 5 * mm,
                 5 * mm,
                 iron);
          mp::emit_cyl_z (d,
                          0 * mm,
                          322 * mm,
                          -63 * mm,
                          63 * mm,
                          13 * mm,
                          13 * mm,
                          10,
                          heart,
                          brass);
          d.pop ();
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

        void shell () {
          envelope (false);
          roof ();
          gable (true);
          if (!far)
            fixture (false, false);
        }

        void room () {
          floor ();
          back_wall ();
          lobby ();
          stores ();
          porch_furniture ();
          outdoor_kitchen ();
          if (far)
            return;
          stove ();
          thermometer ();
          fixture (true, false);
          fixture (true, true);
          benches ();
          linen (displacement (-1700 * mm, at::seat_height, -1022 * mm));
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

  void draw_coffee_pot (render::DrawList& dl) {
    bath::Joinery (dl, nullptr, nullptr, nullptr, nullptr).coffee_pot ();
  }

  void SaunaModel::rebuild (render::Renderer& renderer,
                            StructureShading* batch) {
    m_room.reset ();
    m_pine = load_tiled_tga (renderer, "textures/weathered-timber.tga");
    m_spruce = load_tiled_tga (renderer, "textures/sauna-spruce.tga");
    m_end = load_tiled_tga (renderer, "textures/sauna-end.tga");
    m_metal = load_tiled_tga (renderer, "textures/folded-sheet.tga");
    render::DrawList list;
    bath::Joinery shop (
      list, m_pine.get (), m_spruce.get (), m_end.get (), m_metal.get ());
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
    shop.landing (false);
    shop.lifebuoy ();
    m_landing_first = retain ();
    shop.ladder ();
    m_ladder = retain ();
    shop.far = true;
    shop.room ();
    shop.shell ();
    shop.loft ();
    using Detail = bath::Joinery::LoftDetail;
    shop.loft_port (Detail::distant);
    shop.d.push ();
    shop.d.translate (displacement (-1.f * u::m, {}, {}));
    shop.d.rotate (180.f * u::deg, bath::mp::world_up);
    shop.loft_port (Detail::distant);
    shop.d.pop ();
    shop.loft_beds (Detail::distant);
    shop.dry_gear (Detail::distant);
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
    // incomplete. The stack, cradle and firebox keep their slot positions
    // as the close meshes give way to the distant ones.
    namespace log = bastu_wood_model;
    namespace slots = sauna_layout;
    m_carrier = model_mesh::bake (renderer, log::carrier);
    m_carrier_far = model_mesh::bake (renderer, log::carrier_far);
    const auto row = [&] (auto& meshes, auto emit) {
      for (int i = 0; i < static_cast<int> (meshes.size ()); i++) {
        shop.d.push ();
        emit (i);
        shop.d.pop ();
        shop.d.batch_static_materials ();
        meshes[i] = renderer.create_mesh (shop.d);
      }
      shop.d.clear ();
    };
    constexpr std::array rounds {
      log::round_a, log::round_b, log::round_c, log::round_b
    };
    constexpr std::array splits { log::split_a, log::split_b };
    for (bool far : { false, true }) {
      row (far ? m_rounds_far : m_rounds, [&] (int i) {
        using bath::mm;
        shop.d.translate (
          displacement ((i * 190 - 285) * mm, 0 * mm, (i * 23 % 37 - 18) * mm));
        if (i == 3)
          shop.d.rotate (180.f * u::deg, bath::mp::world_up);
        if (far)
          model_mesh::record (shop.d, log::round_far);
        else
          shop.birch_log (rounds[i]);
      });
      row (far ? m_charge_far : m_charge, [&] (int i) {
        shop.d.translate (slots::fire_slot (i));
        shop.d.rotate ((i ? -90.f : 90.f) * u::deg, bath::mp::world_up);
        model_mesh::record (shop.d, far ? log::charge_far : log::charge);
      });
    }
    for (int side : { 0, 1 }) {
      shop.birch_log (splits[side]);
      m_held[side] = retain ();
      row (side ? m_reversed : m_splits, [&] (int i) {
        shop.d.translate (slots::split_slot (i));
        shop.d.rotate ((side == i ? 90.f : -90.f) * u::deg, bath::mp::world_up);
        shop.birch_log (splits[i]);
      });
    }
    row (m_splits_far, [&] (int i) {
      shop.d.translate (slots::split_slot (i));
      shop.d.rotate ((i ? -90.f : 90.f) * u::deg, bath::mp::world_up);
      model_mesh::record (shop.d, log::split_far);
    });
    shop.ladle ();
    m_dipper = retain ();
    shop.water ();
    m_water = retain ();

    // Keep the entire interior, its crevice shading, and its motion IDs
    // intact as the camera crosses the threshold. Only the envelope swaps.
    const int before = shop.cuts;
    shop.envelope (true);
    m_reveal = retain ();
    shop.cuts = before;
    shop.shell ();
    m_shell = retain ();
    shop.loft ();
    m_upper = retain ();
    shop.loft_port (Detail::close);
    m_brass = retain ();
    shop.loft_port (Detail::middle);
    m_port = retain ();
    shop.dry_gear (Detail::close);
    m_dry_gear = retain ();
    shop.dry_gear (Detail::middle);
    m_dry_gear_mid = retain ();
    shop.loft_beds (Detail::middle);
    m_middle = retain ();
    shop.loft_beds (Detail::close);
    m_bedding = retain ();
    for (unsigned i = 0; i < 2; ++i) {
      for (int j = 0; j < 2; ++j) {
        namespace loft = bastu_loft_model;
        const auto& left = j ? loft::quilt_left_sleep : loft::quilt_left;
        const auto& right = j ? loft::quilt_right_sleep : loft::quilt_right;
        m_covers[i][j] =
          renderer.create_indexed_mesh (model_mesh::prepare (i ? right : left));
      }
    }
    shop.divider ();
    shop.shield ();
    m_divider = retain ();
    shop.inner_door ();
    m_inner = retain ();
    shop.stair ();
    m_stair = retain ();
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
      place (far ? m_landing_far : (i == 0 ? m_landing_first : m_landing),
             shift (p),
             16 + i);
      tip += at::landing_step;
    }
    const bool detailed = !far && distance < 18.f * u::m;
    const auto& rounds = detailed ? m_rounds : m_rounds_far;
    // Turn intact rows as a unit so the stack shows both sawn ends and
    // the worn side of each log without giving up the three row draws.
    for (int i = 0, n = std::min (pose.rounds, 12); n > 0; i++, n -= 4) {
      const auto at_row =
        at::stack + along (bath::mp::world_up, (176 * i - 141) * mm);
      const auto turn =
        i == 0 ? Mat4 {}
               : Mat4::rotation (180.f * u::deg,
                                 i == 1 ? Vec3 (0, 1, 0) : Vec3 (1, 0, 0));
      place (rounds[std::min (n, 4) - 1], shift (at_row) * turn, 6 + i);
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
    const bool section = base && pose.cutaway;
    constexpr auto full = 1.f * proportion[one];
    const auto reveal = section ? pose.uncover : proportion_t {};
    const auto ceiling =
      reveal * (1.f - pose.upstairs.numerical_value_in (one));
    const auto entry =
      shift (at::hinge) * yaw (at::swing * pose.entry.numerical_value_in (one));
    const auto inner = shift (at::inner_hinge) *
                       yaw (-at::swing * pose.door.numerical_value_in (one));
    const auto fade =
      [&] (const auto& mesh, Mat4 local, int id, proportion_t t) {
        if (t < full)
          renderer.draw_mesh_at (*mesh,
                                 { frame.local * local, frame.origin, t },
                                 base ? base + id : 0);
      };
    fade (m_shell, {}, 24, reveal);
    if (pose.lamp)
      fade (m_lights, {}, 2, reveal);
    fade (m_door, entry, 1, reveal);
    if (section) {
      place (m_reveal, {}, 25);
      place (m_cut_door, entry, 26);
    }
    fade (m_upper, {}, 32, ceiling);
    const auto near = section || (base && distance < 22.f * u::m);
    // The pair of portlights straddles the cut. The lake one leaves
    // with the roof. Its twin over the pillows stays with the loft.
    fade (near ? m_brass : m_port, {}, 38, reveal);
    const auto aft =
      shift (displacement (-1000 * mm, {}, {})) * yaw (180.f * u::deg);
    fade (near ? m_brass : m_port, aft, 45, ceiling);
    if (near) {
      fade (m_bedding, {}, 39, ceiling);
      for (int i = 0; i < 2; ++i) {
        if (section && ceiling <= proportion_t {} &&
            bath::move_quilt (
              renderer, frame, i, pose.sleeping[i], base + 40 + i))
          continue;
        const auto sleeping = pose.sleeping[i] >= .5f * proportion[one];
        fade (m_covers[i][sleeping], {}, 40 + i, ceiling);
      }
    } else {
      fade (m_middle, {}, 42, ceiling);
    }
    fade (m_divider, {}, 33, pose.partition_fade);
    fade (m_inner, inner, 34, pose.partition_fade);
    fade (m_stair, {}, 37, pose.partition_fade);
    place (near ? m_dry_gear : m_dry_gear_mid, {}, 44);
    renderer.draw_mesh_at (*m_room, frame, base);
    if (!pose.occupied[2])
      place (m_cap, shift (at::shift_hooks), 30);
    if (!pose.occupied[3])
      place (m_linen, shift (at::shift_hooks), 31);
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
    const auto fire = stove_motion (pose.stove);
    place (m_hatch, shift (at::hatch_hinge) * yaw (fire.hatch), 27);
    if (fire.split) {
      const int top = std::max (0, pose.stove.splits - 1);
      const auto turn = (top / 2 % 2 == top % 2 ? 90.f : -90.f) * u::deg;
      place (m_held[top % 2], shift (*fire.split) * yaw (turn), 28);
    }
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
    // Only the visible close pass needs the individual willow strips.
    place (base && detailed ? m_carrier : m_carrier_far, shift (at::wood), 43);
    const int splits = std::min (pose.splits - (fire.split ? 1 : 0), 8);
    for (int i = 0, n = splits; n > 0; i++, n -= 2) {
      const auto& row = !detailed ? m_splits_far
                        : i % 2   ? m_reversed
                                  : m_splits;
      const auto up = along (bath::mp::world_up, (88 * i - 252) * mm);
      place (row[std::min (n, 2) - 1], shift (at::wood + up), 9 + i);
    }
    const auto& charge = detailed ? m_charge : m_charge_far;
    for (int i = 0, n = std::min (pose.logs, 4); n > 0; i++, n -= 2) {
      const auto up = along (bath::mp::world_up, (225 + 87 * i) * mm);
      place (charge[std::min (n, 2) - 1], shift (at::stove + up), 13 + i);
    }
  }
}
