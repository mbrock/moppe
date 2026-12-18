#include <moppe/game/frame_view.hh>
#include <moppe/game/sauna_fx.hh>
#include <moppe/game/sauna_model.hh>
#include <moppe/game/sauna_room.hh>
#include <moppe/game/sauna_site.hh>
#include <moppe/game/sprites.hh>
#include <moppe/game/wildfire.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/render/draw.hh>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace moppe::game {
  namespace sauna_air {
    const auto up = unit_direction (Vec3 (0, 1, 0));

    // Flow along V, with no seam as the vapour moves through the sheet.
    // Warping the contours of a second noise field rolls the thin, bright
    // filaments around darker pockets. One 96x96 tile per renderer.
    render::TexturePtr vapour (render::Renderer& r) {
      constexpr int n = 96;
      std::vector<std::uint8_t> pixels (n * n * 4, 255);
      for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i) {
          const auto u = (i + .5f) / n;
          const auto v = (j + .5f) / n;
          const auto noise = [] (float a, float b, int freq, int seed) {
            return periodic_noise (
                     a * proportion[one], b * proportion[one], freq, seed)
                     .numerical_value_in (one) -
                   .5f;
          };
          const auto a =
            u + .36f * noise (u, v, 3, 47) + .09f * noise (u, v, 9, 107);
          const auto b = v + .31f * noise (u, v, 3, 65);
          const auto fold = noise (a, b, 5, 159) + .42f * noise (a, b, 11, 24) +
                            .18f * noise (a, b, 24, 132);
          const auto veil = .08f + .56f * smoothstep (-.31f, .29f, fold);
          const auto edge =
            .36f * (1.f - smoothstep (.01f, .115f, std::abs (fold)));
          const auto side = std::abs (2.f * u - 1.f);
          const auto cover =
            (veil + edge) * (1.f - smoothstep (.15f, .99f, side));
          pixels[4 * (j * n + i) + 3] = std::uint8_t (255.f * cover);
        }
      render::TextureDesc desc;
      desc.width = desc.height = n;
      desc.format = render::TextureFormat::RGBA8;
      desc.filter = render::TextureFilter::Linear;
      desc.wrap = render::TextureWrap::Repeat;
      return r.create_texture (desc, pixels.data ());
    }

    // Irregular cracks glow between flakes of charcoal. The difference
    // of the two nearest distances vanishes at a meeting of the cells.
    // Share this little tile between the coal bed and the curved billets.
    render::TexturePtr charcoal (render::Renderer& r) {
      constexpr int w = 192, h = 48;
      std::vector<std::uint8_t> pixels (w * h * 4, 255);
      for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i) {
          const auto grain = hash_lane (j * w + i, 5);
          const auto x = (i + .5f) / 8.f + .19f * (grain - .5f);
          const auto y =
            (j + .5f) / 8.f + .15f * (hash_lane (j * w + i, 3) - .5f);
          auto first = 8.f, second = 8.f;
          auto lump = 0u;
          for (int b = int (y) - 1; b <= int (y) + 1; ++b)
            for (int a = int (x) - 1; a <= int (x) + 1; ++a) {
              const auto id =
                std::uint32_t ((a + 24) % 24 + 24 * ((b + 6) % 6));
              const auto dx = x - (a + .06f + .88f * hash_lane (id, 0));
              const auto dy = y - (b + .06f + .88f * hash_lane (id, 1));
              const auto d = dx * dx + dy * dy;
              if (d < first) {
                second = first;
                first = d;
                lump = id;
              } else
                second = std::min (second, d);
            }
          const auto ash = hash_lane (lump, 6);
          const auto seam = 1.f - smoothstep (.03f, .52f, second - first);
          const auto edge = 1.f - smoothstep (.01f, .14f, second - first);
          const auto red =
            .19f + .18f * grain + .07f * ash + seam * (.5f + .37f * ash);
          const auto amber =
            .08f + .05f * grain + .35f * edge + .27f * seam * ash;
          const auto k = 4 * (j * w + i);
          pixels[k] = std::uint8_t (255.f * std::min (1.f, red));
          pixels[k + 1] = std::uint8_t (255.f * amber);
          pixels[k + 2] =
            std::uint8_t (255.f * (.042f + .09f * grain + .1f * edge));
        }
      render::TextureDesc desc;
      desc.width = w;
      desc.height = h;
      desc.format = render::TextureFormat::RGBA8;
      desc.filter = render::TextureFilter::Mipmap;
      desc.wrap = render::TextureWrap::Repeat;
      return r.create_texture (desc, pixels.data ());
    }

    // The local frame is translated by the recorder once. Millimetre
    // details on the grate survive at the far end of an 80 km valley.
    struct Effects {
      render::DrawList& dl;
      const FrameView& frame;
      const Sauna& heat;
      direction_t x, z;

      displacement_t offset (displacement_t d) const {
        return along (x, x_of (d)) + along (up, y_of (d)) + along (z, z_of (d));
      }

      void oval (displacement_t p,
                 displacement_t a,
                 displacement_t b,
                 DisplayColor c,
                 proportion_t alpha) const {
        if (alpha < .002f * proportion[one])
          return;
        dl.color (c, alpha);
        dl.uv (0, 0);
        dl.vertex (p - a - b);
        dl.uv (1, 0);
        dl.vertex (p + a - b);
        dl.uv (1, 1);
        dl.vertex (p + a + b);
        dl.uv (0, 1);
        dl.vertex (p - a + b);
      }

      // The textured cross-sections share edges. V moves with the flow
      // so the fine structure travels through a bend instead of boiling
      // in place on the screen. The short wisps can peel off a long jet.
      struct Edge {
        displacement_t centre, span;
        DisplayColor tint;
        proportion_t alpha;
        float v;
      };

      void link (const Edge& a, const Edge& b) const {
        if (std::max (a.alpha, b.alpha) < .002f * proportion[one])
          return;
        const auto tip = [&] (const Edge& e, int side) {
          dl.color (e.tint, e.alpha);
          dl.uv (side > 0 ? 1.f : 0.f, e.v);
          dl.vertex (e.centre + e.span * side);
        };
        tip (a, -1);
        tip (a, 1);
        tip (b, 1);
        tip (b, -1);
      }

      void wisp (displacement_t p,
                 meters_t radius,
                 meters_t height,
                 radians_t tilt,
                 DisplayColor tint,
                 proportion_t alpha,
                 float scroll) const {
        if (alpha < .002f * proportion[one])
          return;
        const auto c = libm::cos (tilt), s = libm::sin (tilt);
        const auto a = along (frame.camera.right, radius * c) +
                       along (frame.camera.up, radius * s);
        const auto b = along (frame.camera.up, height * c) -
                       along (frame.camera.right, height * s);
        const auto mid = Edge { p, a, tint, alpha, scroll };
        const auto base = Edge { p - b, a * .59f, tint, {}, scroll - .41f };
        const auto cap = Edge { p + b, a * .77f, tint, {}, scroll + .41f };
        link (base, mid);
        link (mid, cap);
      }

      void coals (proportion_t glow) const {
        constexpr auto mm = .001f * u::m;
        const auto stove = offset (sauna_layout::stove);
        const auto now = frame.environment.time;
        // Match the visible half of each split in the hearth. The small
        // relief follows the wood's convex side, with a cooler crown.
        for (int i = 0; i < heat.logs (); ++i) {
          const auto base = stove + along (x, (i % 2 ? 8 : -8) * mm) +
                            along (up, (225 + i / 2 * 87) * mm) +
                            along (z, (98 + i % 2 * 136) * mm);
          for (int j = 0; j < 5; ++j) {
            const auto corner = [&] (int k, int side) {
              const auto a = k * 22.5f * u::deg;
              const auto at = base + along (x, side * 190 * mm) +
                              along (up, 89.5f * mm * libm::sin (a)) +
                              along (z, 69.f * mm * libm::cos (a));
              dl.color ({ .95f, .71f, .5f }, glow * (.5f - .08f * k));
              dl.uv (.31f * i + .31f * side, k * .135f + i * .21f);
              dl.vertex (at);
            };
            corner (j, -1);
            corner (j, 1);
            corner (j + 1, 1);
            corner (j + 1, -1);
          }
        }
        // The front split ends at 302 mm, the sill at 350. A low bank
        // of coals fills this gap. It falls away towards the viewer.
        const int back = heat.logs () >= 2 ? 0 : heat.logs () == 1 ? -2 : -4;
        for (int j = back; j < 4; ++j)
          for (int i = 0; i < 18; ++i) {
            const auto corner = [&] (int a, int b) {
              const auto id = (b + 4) * 19 + a;
              const auto seed = hash_lane (id, 0);
              const auto height =
                b == 4
                  ? 219 * mm
                  : (253.f - std::abs (b) * 6.f + 21.f * hash_lane (id, 1)) *
                      mm;
              const auto depth = b == 4 ? 347 * mm
                                        : (304.f + b * (b < 0 ? 65.f : 11.f) +
                                           7.f * hash_lane (id, 2)) *
                                            mm;
              const auto at =
                stove + along (x, ((a - 9) * 23.f + 13.f * (seed - .5f)) * mm) +
                along (up, height) + along (z, depth);
              const auto pulse =
                libm::sin (now * (1.7f + 2.4f * seed) * u::rad / u::s +
                           id * 2.39f * u::rad);
              const auto red = .779f + .17f * seed + .14f * pulse;
              dl.color ({ red, .91f * red, .76f * red }, glow);
              dl.uv (a / 18.f, b * (b < 0 ? .43f : .171f));
              dl.vertex (at);
            };
            corner (i, j);
            corner (i + 1, j);
            corner (i + 1, j + 1);
            corner (i, j + 1);
          }
      }

      // The tinder itself is a retained mesh. Its halo follows the hand
      // until the instant of contact and fades into the first flame.
      void spark (displacement_t at, proportion_t power) const {
        constexpr auto mm = .001f * u::m;
        const auto flicker =
          libm::sin (frame.environment.time * 27.f * u::rad / u::s);
        const auto p = offset (at) + along (up, (23.f + 4.f * flicker) * mm);
        oval (p,
              along (frame.camera.right, 66 * mm),
              along (frame.camera.up, 76 * mm),
              { 1.f, .43f, .082f },
              power * .52f);
        oval (p,
              along (frame.camera.right, 15 * mm),
              along (up, (32.f + 5.f * flicker) * mm),
              { 1.f, .87f, .49f },
              power);
      }

      void fire (proportion_t glow,
                 seconds_t burning,
                 meters_t slide,
                 render::Renderer& renderer) const {
        constexpr auto mm = .001f * u::m;
        const auto now = frame.environment.time;
        const auto fuel = heat.flame.numerical_value_in (one);
        const auto intensity = std::sqrt (fuel) * proportion[one];
        const auto spread =
          band (seconds_t {}, .66f * u::s, burning).numerical_value_in (one);
        const auto stove = offset (sauna_layout::stove);
        const auto base = offset (sauna_layout::firebox) - along (z, 23 * mm);
        const auto flicker = .89f +
                             .061f * libm::sin (now * 14.2f * u::rad / u::s) +
                             .049f * libm::cos (now * 8.8f * u::rad / u::s);
        // Firelight caught on the inside faces of the cast iron box. The
        // existing logs occlude these glows as well as the deeper flames.
        const auto bounce = (.3f * glow + .7f * intensity * spread) * flicker;
        const DisplayColor copper { 1.f, .39f, .075f };
        const auto reflected = [&] (displacement_t p,
                                    displacement_t across,
                                    displacement_t vertical,
                                    proportion_t power) {
          dl.color (copper, power);
          dl.uv (.23f, .48f);
          dl.vertex (p - across);
          dl.uv (.77f, .48f);
          dl.vertex (p + across);
          dl.uv (.77f, .93f);
          dl.vertex (p + across + vertical);
          dl.uv (.23f, .93f);
          dl.vertex (p - across + vertical);
        };
        const auto low = stove + along (up, 225 * mm);
        reflected (low + along (z, 30 * mm),
                   along (x, 220 * mm),
                   along (up, 270 * mm),
                   .55f * bounce);
        for (const int side : { -1, 1 })
          reflected (low + along (x, side * 219 * mm) + along (z, 189 * mm),
                     along (z, 160 * mm),
                     along (up, 270 * mm),
                     .40f * bounce);
        reflected (stove + along (up, 493 * mm) + along (z, 30 * mm),
                   along (x, 220 * mm),
                   along (z, 310 * mm),
                   .12f * bounce);
        oval (base - along (up, 37 * mm),
              along (x, 255 * mm),
              along (up, 97 * mm),
              copper,
              .24f * bounce);

        // These recesses are 16 mm wide. The real sliding shutter sits
        // one millimetre in front of them and closes over their light.
        const auto half =
          std::clamp ((slide - 2 * mm) / 2.f, meters_t {}, 8 * mm);
        if (half > meters_t {})
          for (int i = -4; i <= 4; ++i)
            oval (stove + along (x, (i * 39 - 8) * mm + half) +
                    along (up, 144 * mm) + along (z, 364.5f * mm),
                  along (x, half),
                  along (up, 25 * mm),
                  copper,
                  .53f * bounce);
        if (!heat.burning ())
          return;
        // A few points tear off the charge in the draught. The streaks
        // live inside the glass, each on a differently timed upstroke.
        for (int i = 0; i < 9; ++i) {
          const auto cycle =
            scalar_value (now / ((1.01f + .11f * i) * u::s)) + .618034f * i;
          const auto a = 3.65f * (cycle - std::floor (cycle));
          if (a >= 1.f)
            continue;
          const auto swirl = (a * 3.1f + i * 2.39f) * u::rad;
          const auto p =
            base + along (x, ((i - 4) * 39.f + 15.f * libm::sin (swirl)) * mm) +
            along (up, (-68.f + 184.f * a) * mm);
          oval (p,
                along (x, 4.f * mm),
                along (up, (6.f + 7.f * a) * mm) +
                  along (x, 4.f * mm * libm::cos (swirl)),
                { 1.f, .72f, .24f },
                intensity * spread * std::sin (PI * a));
        }
        // Each strand carries an upward disturbance. It bends inwards as
        // the flames draw together and the outer rim burns off.
        dl.end ();
        dl.set_texture (flame_texture (renderer));
        dl.begin (render::Prim::Quads);
        const auto logs = heat.logs ();
        for (int i = 0; i < 11; ++i) {
          const auto seed = (i * 2.39996f + hash_lane (i, 21)) * u::rad;
          const auto wave = now * (9.1f + .57f * i) * u::rad / u::s + seed;
          const auto surge = .76f + .16f * libm::sin (wave) +
                             .08f * libm::cos (wave * 1.74f + seed);
          // The flame starts where the splint touched the coals and
          // travels outwards. A banked or already burning fire is steady.
          const auto delay =
            (.087f * std::abs (i - 5) + .07f * hash_lane (i, 39)) * u::s;
          const auto caught =
            band (delay - .025f * u::s, delay + .25f * u::s, burning);
          if (caught <= proportion_t {})
            continue;
          const auto behind = i % 3 == 1;
          const auto upper = logs >= 4 ? 379 * mm : 288 * mm;
          const auto floor = behind && logs >= 2 ? upper : 251 * mm;
          const auto depth =
            behind ? 276 * mm : (329.f + 13.f * libm::cos (seed)) * mm;
          const auto root =
            stove + along (x, ((i - 5) * 34.f + 8.f * libm::cos (seed)) * mm) +
            along (up, floor) + along (z, depth);
          const auto height = surge * (.42f + .58f * fuel) *
                              (485 * mm - floor) *
                              (.80f + .19f * libm::sin (seed * 1.63f));
          struct Slice {
            displacement_t p, edge;
            proportion_t opacity;
            DisplayColor color;
          };
          const auto slice = [&] (int row) {
            const auto v = row / 12.f;
            const auto curl = wave - v * 7.85f * u::rad;
            const auto bend =
              v * libm::sin (curl) + .35f * libm::cos (curl * 1.43f + seed);
            const auto pinch = .5f + .5f * libm::sin (curl * .84f - seed);
            const auto span =
              56 * mm * std::sqrt (1.f - v) * (1.f - .86f * v * pinch);
            return Slice {
              root + along (up, v * height) +
                along (x, (22.f * bend - 5.7f * (i - 5) * v * v) * mm) -
                along (z, (13.f + 12.f * libm::sin (curl)) * mm * v),
              along (x, span) + along (z, span * .36f * libm::sin (curl)),
              intensity * caught.numerical_value_in (one) *
                (1.f - .63f * pinch * v) * smoothstep (0, .15f, v) *
                (1.f - smoothstep (.70f, 1.f, v)),
              { 1.f, .97f - .47f * v, .48f * (1.f - v) }
            };
          };
          auto a = slice (0);
          for (int row = 1; row <= 12; ++row) {
            const auto b = slice (row);
            const auto put = [&] (const Slice& s, int side, int j) {
              dl.color (s.color, s.opacity);
              dl.uv (side > 0 ? 1 : 0,
                     j / 18.f - seconds_value (now) + .31f * i);
              dl.vertex (s.p + s.edge * side);
            };
            put (a, -1, row - 1);
            put (a, 1, row - 1);
            put (b, 1, row);
            put (b, -1, row);
            a = b;
          }
        }
      }

      void steam (const SaunaRoom& room) const {
        const auto now = frame.environment.time;
        const auto sun = frame.lighting.daylight.numerical_value_in (one);
        const auto firelight = heat.flame.numerical_value_in (one);
        const auto light = .66f + .19f * sun;
        const auto door = room.door.numerical_value_in (one);
        // Steam starts where the stream hits the stones. The front
        // advances once, independent of the decay of the hiss. Preserve
        // the humid air already in the room when a second ladle lands.
        const auto origin = offset (sauna_layout::water_strike);
        const auto arrived = [&] (seconds_t travel) {
          if (room.splash < seconds_t {})
            return 1.f;
          return band (travel - .045f * u::s, travel + .11f * u::s, room.splash)
            .numerical_value_in (one);
        };
        const auto carried = std::min (heat.steam, .31f * heat.humidity);
        const auto mist = [&] (seconds_t travel) {
          return carried + (heat.steam - carried) * arrived (travel);
        };
        if (heat.steam > .009f * proportion[one]) {
          for (int i = 0; i < 3; ++i) {
            const auto travel = (.97f + i * .136f) * u::s;
            const auto seed = i * 2.0944f * u::rad;
            const auto slice = [&] (int j) {
              const auto a = j / 14.f;
              const seconds_t age = a * travel;
              const auto birth = now - age;
              const auto t = birth * (3.1f * u::rad / u::s);
              const auto curl =
                t + seed + .56f * libm::sin (t * 1.53f + seed) * u::rad;
              const auto billow = libm::sin (curl * 1.49f - seed);
              const auto spread = (.038f + .172f * a) * u::m;
              const auto dx = libm::cos (curl) * spread - .37f * a * a * u::m;
              const auto dz =
                libm::sin (curl) * spread + (.09f + .37f * door) * a * u::m;
              const auto rise = (a * (1.54f - .46f * a) - .06f) * u::m;
              const auto p =
                origin + along (up, rise) + along (x, dx) + along (z, dz);
              const auto size =
                (.11f + .347f * a) * (1.f + .24f * billow) * u::m;
              const auto edge =
                along (frame.camera.right, size) +
                along (frame.camera.up, size * (.061f * billow + .094f * a));
              const auto alpha =
                (mist (age) * .44f +
                 heat.hiss * (.33f * arrived (age) * (1.f - a))) *
                smoothstep (0, .085f, a) * (1.f - smoothstep (.48f, 1.f, a));
              const auto warm = (1.f - a) * firelight;
              const DisplayColor colour { light + .14f * warm,
                                          light - .04f,
                                          light + .044f - .21f * warm };
              return Edge { p,
                            edge,
                            colour,
                            alpha,
                            i * .324f - scalar_value (birth / (.88f * u::s)) };
            };
            auto previous = slice (0);
            for (int j = 1; j <= 14; ++j) {
              const auto next = slice (j);
              link (previous, next);
              previous = next;
            }
          }
          // The billows detach and spread as the jets hit the rafters.
          for (int i = 0; i < 18; ++i) {
            const auto life = (1.55f + .18f * (i % 3)) * u::s;
            const auto phase = scalar_value (now / life) + i * .618034f;
            const auto a = phase - std::floor (phase);
            const auto spin = (2.4f * i + a * 4.7f) * u::rad;
            const auto dx = (.28f * libm::cos (spin) - a * a * 1.11f) * u::m;
            const auto rise = (.075f + .91f * a * (2.f - a)) * u::m;
            const auto dz = (.23f * libm::sin (spin) + .36f * a) * u::m;
            const auto p =
              origin + along (up, rise) + along (x, dx) + along (z, dz);
            const auto alpha =
              mist (a * life) * (.214f * smoothstep (0, .23f, a) *
                                 (1.f - smoothstep (.48f, 1.f, a)));
            wisp (p,
                  (.13f + .54f * a) * u::m,
                  (.28f + .084f * libm::cos (spin)) * u::m,
                  (.33f * libm::sin (spin) + .18f) * u::rad,
                  { light + .025f, light - .03f, light + .024f },
                  alpha,
                  i * .141f - a * .32f);
          }
        }

        // Two slower return flows. One rolls along the upper bench, the
        // other escapes under the lintel when the door swings open.
        if (heat.humidity <= .015f * proportion[one])
          return;
        for (int i = 0; i < 19; ++i) {
          const auto phase =
            scalar_value (now / ((5.f + .74f * (i % 3)) * u::s)) + i * .618034f;
          const auto a = phase - std::floor (phase);
          const auto spin = (2.4f * i + 6.f * a) * u::rad;
          const auto rise = (.935f + .085f * libm::sin (spin)) * u::m;
          const auto dz = (.48f + .53f * libm::cos (spin) + .46f * a) * u::m;
          const auto p = origin - along (x, (.23f + 3.42f * a) * u::m) +
                         along (up, rise) + along (z, dz);
          const auto alpha =
            heat.humidity * (.151f * (1.f - .39f * door) * std::sin (PI * a));
          wisp (p,
                (.62f + a * .45f) * u::m,
                (.26f + .075f * libm::sin (spin)) * u::m,
                .14f * libm::cos (spin) * u::rad,
                { light, light - .04f, light - .061f },
                alpha,
                i * .253f - .39f * a);
        }
        if (door <= .01f)
          return;
        for (int i = 0; i < 16; ++i) {
          const auto time = 1.94f * u::s;
          const auto phase = scalar_value (now / time) + i / 16.f;
          const auto a = phase - std::floor (phase);
          const auto spin = (2.4f * i + 5.2f * a) * u::rad;
          const auto flow = room.latch >= seconds_t {} && heat.door_open
                              ? band ((a - .24f) * time, a * time, room.latch)
                                  .numerical_value_in (one)
                              : 1.f;
          const auto outside = smoothstep (.68f, .94f, a);
          const auto dx =
            .115f * libm::sin (spin) - .39f * (1.f - a) * (1.f - a);
          const auto p =
            offset (sauna_layout::threshold) + along (x, dx * u::m) +
            along (z, (-2.67f + 4.34f * a) * u::m) +
            along (up,
                   (1.79f + .08f * libm::cos (spin) + .26f * outside) * u::m);
          const auto alpha =
            heat.humidity * (door * flow * .37f * std::sin (PI * a));
          wisp (
            p,
            (.42f + .28f * outside) * u::m,
            (.25f + .27f * outside) * u::m,
            .23f * libm::sin (spin) * u::rad,
            { light - .12f * outside, light - .043f, light + .05f * outside },
            alpha,
            i * .239f - .2f * a);
        }
      }

      void chimney (meters_t distance) const {
        const auto root = offset (sauna_layout::flue);
        const auto now = frame.environment.time;
        const auto daylight = frame.lighting.daylight.numerical_value_in (one);
        const auto density =
          std::max (heat.flame, .21f * heat.embers) *
          (1.f -
           band (90.f * u::m, 110.f * u::m, distance).numerical_value_in (one));
        const auto wind = WildfireSystem::wind_direction (now);
        for (int i = 0; i < 35; ++i) {
          const auto age = scalar_value (now / (6.6f * u::s)) + i / 35.f;
          const auto a = age - std::floor (age);
          const auto angle = now * (1.35f * u::rad / u::s) - 8.6f * a * u::rad;
          const auto swirl = angle + (i % 3) * 2.1f * u::rad;
          const auto bend = libm::sin (angle) * a * .69f * u::m;
          const auto p =
            root +
            along (wind, (.053f + .69f * a + 5.8f * a * a) * u::m + bend) +
            along (up, (.018f + 6.9f * a - 1.6f * a * a) * u::m) +
            along (x, libm::sin (swirl) * (.104f + .41f * a) * u::m) +
            along (z, libm::cos (swirl) * (.104f + .41f * a) * u::m);
          const auto size =
            (.225f + a * (1.38f + .36f * libm::sin (swirl))) * u::m;
          const auto shade = .255f + daylight * (.38f + .17f * a);
          wisp (p,
                size,
                size * 1.41f,
                (.62f * a + .31f * libm::cos (swirl)) * u::rad,
                { shade, shade, 1.08f * shade },
                density *
                  (.41f * smoothstep (0, .025f, a) * (1.f - a) * (1.f - a)),
                i * .43f - a * .67f);
        }
      }
    };
  }

  void draw_sauna_effects (render::DrawList& dl,
                           const SaunaSite& site,
                           const SaunaRoom& room,
                           const FrameView& frame,
                           bool cutaway,
                           render::Renderer& renderer) {
    const auto& heat = room.heat;
    const auto lit = heat.burning () || heat.embers > .012f * proportion[one];
    const auto wet = heat.steam > .009f * proportion[one] ||
                     heat.humidity > .028f * proportion[one];
    if (!lit && !wet && !room.stove.active ())
      return;
    const auto distance = (frame.camera.position - site.at).magnitude ();
    const auto inside = distance < 40.f * u::m;
    const auto smoke = !cutaway && lit && distance < 110.f * u::m;
    if (!inside && !smoke)
      return;
    const auto& f = direction_value (site.forward);
    const sauna_air::Effects effects {
      dl, frame, heat, unit_direction (Vec3 (f[2], 0, -f[0])), site.forward
    };
    const auto previous = dl.state ();
    dl.push ();
    dl.translate (site.at);
    dl.plain ();
    dl.lit (false);
    dl.fogged (true);
    render::DrawState state;
    state.blend = true;
    state.cull = false;
    state.depth_write = false;
    const auto motion = inside ? stove_motion (room.stove) : StoveMotion {};
    if (inside && (lit || motion.tinder)) {
      const auto just_lit = heat.burning () && room.stove.active () &&
                            room.stove.action == SaunaAction::light &&
                            room.stove.age >= room.stove.contact () &&
                            room.load >= seconds_t {};
      const auto age =
        just_lit ? room.stove.age - room.stove.contact () : 1.f * u::s;
      const auto heatup =
        band (seconds_t {}, .83f * u::s, age).numerical_value_in (one);
      const auto glow = std::max (
        heat.embers,
        .86f * heatup * std::sqrt (heat.flame.numerical_value_in (one)) *
          proportion[one]);
      if (lit) {
        static constexpr int coal_key = 0;
        dl.set_texture (
          renderer.cached_texture (&coal_key, sauna_air::charcoal));
        dl.state (state);
        dl.begin (render::Prim::Quads);
        effects.coals (glow);
        dl.end ();
      }
      dl.set_texture (soft_disc_texture (renderer));
      state.additive = true;
      dl.state (state);
      dl.begin (render::Prim::Quads);
      if (motion.tinder)
        effects.spark (motion.grip + sauna_layout::tinder_tip,
                       1.f * proportion[one]);
      if (lit) {
        if (age < .43f * u::s) {
          const auto power = band (.43f * u::s, seconds_t {}, age);
          auto strike = room.stove;
          strike.age = strike.contact ();
          effects.spark (stove_motion (strike).grip + sauna_layout::tinder_tip,
                         power);
        }
        effects.fire (
          glow,
          age,
          motion.vent.value_or (heat.draft_open ? .019f * u::m : meters_t {}),
          renderer);
      }
      dl.end ();
    }
    if (smoke || (inside && wet)) {
      static constexpr int vapour_key = 0;
      dl.set_texture (renderer.cached_texture (&vapour_key, sauna_air::vapour));
      state.additive = false;
      dl.state (state);
      dl.begin (render::Prim::Quads);
      if (smoke)
        effects.chimney (distance);
      if (inside && wet)
        effects.steam (room);
      dl.end ();
    }
    dl.set_texture (nullptr);
    dl.state (previous);
    dl.lit (true);
    dl.pop ();
  }
}
