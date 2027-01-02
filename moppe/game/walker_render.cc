#include <moppe/game/walker_render.hh>
#include <moppe/shared/customization.hh>

#include <moppe/game/blob_shadow.hh>
#include <moppe/game/rescue_equipment_render.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/shared/avatar.hh>
#include <moppe/shared/figure.hh>
#include <moppe/shared/fishing.hh>
#include <moppe/shared/mesh_primitives.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game {
  namespace {
    constexpr radians_t basket_tau = 6.2831853f * u::rad;
    // The basket's rim, half its length and width, the depth of its
    // body, and the height of the handle's arch over the rim.
    constexpr meters_t rim_length = 0.19f * u::m;
    constexpr meters_t rim_width = 0.13f * u::m;
    constexpr meters_t basket_depth = 0.13f * u::m;
    constexpr meters_t handle_rise = basket_handle_height - basket_depth;
    // How many of the gathered mushrooms show in it.
    constexpr std::size_t basket_shown = 18;

    struct BasketFrame {
      position_t rim;      // centre of the rim
      direction_t forward; // along its length
      direction_t side;    // across it
      direction_t up;
    };

    // The basket hangs from the left hand, its handle in the fingers, a
    // little out from the thigh so the legs swing past it.
    BasketFrame basket_frame (const AvatarSkeleton& k) {
      const direction_t up = unit_direction (Vec3 (0, 1, 0));
      Vec3 level = direction_value (k.forward);
      level[1] = 0.0f;
      const direction_t forward = unit_direction (
        length2 (level) > 1e-6f ? normalized (level) : Vec3 (0, 0, 1));
      const direction_t side = unit_direction (
        cross (direction_value (up), direction_value (forward)));
      return { .rim = hand_grip (k, 0) - as_move (along (up, handle_rise)),
               .forward = forward,
               .side = side,
               .up = up };
    }

    // A point on the wicker's surface: `around` the axis, `down` from the
    // rim (0) to the floor (1).
    position_t
    wicker_point (const BasketFrame& b, radians_t around, proportion_t down) {
      // The share of the rim's size the wicker keeps that far down.
      const proportion_t taper = 1.0f * proportion[one] - 0.22f * down;

      return b.rim +
             as_move (along (
               b.forward, meters_t (rim_length * taper * libm::cos (around)))) +
             as_move (along (
               b.side, meters_t (rim_width * taper * libm::sin (around)))) -
             as_move (along (b.up, meters_t (basket_depth * down)));
    }

    direction_t wicker_normal (const BasketFrame& b, radians_t around) {

      const auto bulge = b.forward * (libm::cos (around) / rim_length) +
                         b.side * (libm::sin (around) / rim_width) +
                         b.up * (-1.5f / u::m);
      return unit_direction (
        normalized (bulge.numerical_value_in (one / u::m)));
    }

    void draw_wicker (render::DrawList& dl, const BasketFrame& b) {
      constexpr int sides = 18;
      constexpr int bands = 6;
      // Woven willow: bands of light and darker withies.
      const DisplayColor light (0.70f, 0.52f, 0.30f);
      const DisplayColor dark (0.52f, 0.36f, 0.19f);
      for (int band = 0; band < bands; ++band) {
        const proportion_t d0 =
          static_cast<float> (band) / bands * proportion[one];
        const proportion_t d1 =
          static_cast<float> (band + 1) / bands * proportion[one];
        for (int s = 0; s < sides; ++s) {
          const radians_t a0 = basket_tau * s / sides;
          const radians_t a1 = basket_tau * (s + 1) / sides;
          // A checker of over and under.
          dl.color ((band + s) % 2 ? light : dark);
          const auto put = [&] (radians_t a, proportion_t d) {
            dl.normal (wicker_normal (b, a));
            dl.vertex (wicker_point (b, a, d));
          };
          put (a0, d0);
          put (a0, d1);
          put (a1, d1);
          put (a0, d0);
          put (a1, d1);
          put (a1, d0);
        }
      }
      // The floor.
      const proportion_t floor = 1.0f * proportion[one];
      dl.color (dark);
      dl.normal (b.up);
      const position_t middle = b.rim - as_move (along (b.up, basket_depth));
      for (int s = 0; s < sides; ++s) {
        dl.vertex (middle);
        dl.vertex (wicker_point (b, basket_tau * s / sides, floor));
        dl.vertex (wicker_point (b, basket_tau * (s + 1) / sides, floor));
      }
      // A thick rolled rim and the handle's arch, both as tubes, `centre`
      // giving the spine at a share of the way along.
      const auto tube = [&] (auto centre, int segments, meters_t radius) {
        constexpr int round = 6;
        for (int i = 0; i < segments; ++i) {
          const position_t p0 =
            centre (static_cast<float> (i) / segments * proportion[one]);
          const position_t p1 =
            centre (static_cast<float> (i + 1) / segments * proportion[one]);
          const direction_t axis = direction_of (p1 - p0);
          Vec3 u = cross (direction_value (axis), direction_value (b.up));
          if (length2 (u) < 1e-6f)
            u = cross (direction_value (axis), direction_value (b.side));
          u = normalized (u);
          const Vec3 v = cross (direction_value (axis), u);
          for (int r = 0; r < round; ++r) {
            const radians_t t0 = basket_tau * r / round;
            const radians_t t1 = basket_tau * (r + 1) / round;
            const direction_t n0 =
              unit_direction (u * libm::cos (t0) + v * libm::sin (t0));
            const direction_t n1 =
              unit_direction (u * libm::cos (t1) + v * libm::sin (t1));
            const auto put = [&] (const position_t& p, const direction_t& n) {
              dl.normal (n);
              dl.vertex (p + as_move (along (n, radius)));
            };
            put (p0, n0);
            put (p1, n0);
            put (p1, n1);
            put (p0, n0);
            put (p1, n1);
            put (p0, n1);
          }
        }
      };
      dl.color (light);
      tube (
        [&] (proportion_t t) {
          return wicker_point (
            b, radians_t (basket_tau * t), 0.0f * proportion[one]);
        },
        sides,
        0.012f * u::m);
      tube (
        [&] (proportion_t t) {
          const radians_t around = radians_t (PI * u::rad * t);
          return b.rim +
                 as_move (
                   along (b.forward, 0.96f * rim_length * libm::cos (around))) +
                 as_move (along (b.up, handle_rise * libm::sin (around)));
        },
        10,
        0.011f * u::m);
    }

    // The gathered mushrooms lie heaped in it, the latest on top.
    void draw_contents (render::DrawList& dl,
                        const BasketFrame& b,
                        std::span<const MushroomSite> basket) {
      const std::size_t first =
        basket.size () > basket_shown ? basket.size () - basket_shown : 0;
      for (std::size_t i = first; i < basket.size (); ++i) {
        const std::size_t place = i - first;
        const std::uint32_t seed = basket[i].seed;
        // A ring of places around the floor, then another a layer up.
        const std::size_t layer = place / 7;
        const radians_t around =
          basket_tau * (static_cast<float> (place % 7) / 7 + 0.5f * layer / 3 +
                        0.08f * hash_lane (seed, 21));
        const proportion_t out =
          (place % 7 == 6 ? 0.0f : 0.55f) * proportion[one];
        const proportion_t depth =
          std::max (0.25f, 0.85f - 0.3f * layer) * proportion[one];

        MushroomSite lying = basket[i];
        const position_t at =
          b.rim +
          as_move (along (b.forward,
                          meters_t (out * rim_length * libm::cos (around)))) +
          as_move (
            along (b.side, meters_t (out * rim_width * libm::sin (around)))) -
          as_move (along (b.up, meters_t (basket_depth * depth)));
        lying.scale = 0.5f * basket[i].scale;
        lying.lean = (0.5f + 0.8f * hash_lane (seed, 22)) * inclination[u::rad];
        lying.lean_toward =
          radians_value (basket_tau * hash_lane (seed, 23)) * heading[u::rad];
        draw_mushroom (dl, lying, at);
      }
    }

    // A hemp rope from the right hand to where it is tied, sagging a
    // little: a thin tube of four sides.
    void draw_rope (render::DrawList& dl,
                    const position_t& from,
                    const position_t& to) {
      constexpr int pieces = 12;
      constexpr meters_t thick = 0.014f * u::m;
      const displacement_t line = to - from;
      const meters_t span = length (displacement_value (line)) * u::m;
      if (span < 1e-3f * u::m)
        return;
      const Vec3 axis =
        displacement_value (line) * (1.0f / meters_value (span));
      const Vec3 across = cross (axis, Vec3 (0, 1, 0));
      const direction_t side = unit_direction (
        length2 (across) > 1e-6f ? normalized (across) : Vec3 (1, 0, 0));
      const direction_t over =
        unit_direction (cross (direction_value (side), axis));
      const direction_t up = unit_direction (Vec3 (0, 1, 0));
      const meters_t sag = 0.04f * span;
      const auto at = [&] (int piece) {
        const proportion_t t =
          static_cast<float> (piece) / pieces * proportion[one];
        return from + as_move (displacement_t (line * t)) -
               as_move (along (
                 up, meters_t (sag * 4.0f * t * (1.0f * proportion[one] - t))));
      };
      const render::DrawList::Object rope (dl);
      dl.state ().cull = false;
      dl.begin (render::Prim::Triangles);
      dl.color (DisplayColor (0.60f, 0.50f, 0.32f));
      const direction_t faces[4] = { side, over, -side, -over };
      for (int piece = 0; piece < pieces; ++piece) {
        const position_t a = at (piece), b = at (piece + 1);
        for (int f = 0; f < 4; ++f) {
          const displacement_t u = along (faces[f], thick),
                               v = along (faces[(f + 1) % 4], thick);
          dl.normal (
            unit_direction (normalized (direction_value (faces[f]) +
                                        direction_value (faces[(f + 1) % 4]))));
          dl.vertex (a + as_move (u));
          dl.vertex (b + as_move (u));
          dl.vertex (b + as_move (v));
          dl.vertex (a + as_move (u));
          dl.vertex (b + as_move (v));
          dl.vertex (a + as_move (v));
        }
      }
      dl.end ();
    }

    void draw_board (render::DrawList& dl, const AvatarSkeleton::Board& b) {
      using namespace mesh_primitives;
      constexpr auto mm = .001f * u::m;
      constexpr DisplayColor maple (.96f, .52f, .18f);
      constexpr DisplayColor grip (.09f, .13f, .16f);
      constexpr DisplayColor alloy (.56f, .63f, .69f);
      constexpr DisplayColor wheel (1.f, .89f, .61f);
      const auto x = direction_value (b.forward);
      const auto y = direction_value (b.up);
      dl.push ();
      dl.mult (Mat4::basis (x, y, cross (x, y), position_value (b.deck)));
      constexpr auto end = 310 * mm;
      constexpr auto width = 110 * mm;
      emit_box (dl, -end, -18 * mm, -width, end, -3 * mm, width, maple);
      emit_box (dl, -end, -3 * mm, -width, end, m0, width, grip);
      for (int side : { -1, 1 }) {
        // Rounded kicktail and nose, with the grip tape carried up the lip.
        dl.push ();
        dl.translate (displacement (side * end, m0, m0));
        dl.rotate (side * .20f * u::rad, axis_z);
        emit_cyl_y (dl, m0, m0, -18 * mm, -3 * mm, width, width, 20, maple);
        emit_cyl_y (dl, m0, m0, -3 * mm, m0, width, width, 20, grip);
        dl.pop ();

        const auto truck = side * 225 * mm;
        emit_box (dl,
                  truck - 24 * mm,
                  -66 * mm,
                  -27 * mm,
                  truck + 24 * mm,
                  -18 * mm,
                  27 * mm,
                  alloy);
        emit_cyl_z (dl,
                    truck,
                    -66 * mm,
                    -111 * mm,
                    111 * mm,
                    10 * mm,
                    10 * mm,
                    10,
                    alloy,
                    grip);
        for (int hub : { -88, 88 })
          emit_cyl_z (dl,
                      truck,
                      -66 * mm,
                      (hub - 21) * mm,
                      (hub + 21) * mm,
                      34 * mm,
                      34 * mm,
                      16,
                      wheel,
                      wheel);
      }
      dl.pop ();
    }

    // One continuous tapered shaft, from a cork grip through two
    // telescoping tubes to the powder basket and carbide point. The
    // grip follows the curled fingers even at the limit of the reach.
    void draw_poles (render::DrawList& dl, const AvatarSkeleton& k) {
      constexpr DisplayColor black (.057f, .083f, .116f);
      constexpr DisplayColor alloy (.62f, .69f, .75f);
      constexpr DisplayColor orange (.99f, .42f, .08f);
      constexpr DisplayColor blue (.08f, .54f, .71f);
      constexpr DisplayColor cork (.78f, .53f, .28f);
      constexpr int sides = 8;
      const render::DrawList::Object poles (dl);
      dl.state ().cull = false;
      dl.begin (render::Prim::Triangles);
      for (int i = 0; i < 2; ++i) {
        if (!k.ski_pole[i])
          continue;
        const auto axis = *k.ski_pole[i];
        const auto grip = hand_grip (k, i);
        const auto x = normalized (
          cross (direction_value (axis), direction_value (k.right)));
        const auto y = cross (direction_value (axis), x);
        std::array<direction_t, sides> rim;
        for (int j = 0; j < sides; ++j) {
          const auto a = basket_tau * (j / static_cast<float> (sides));
          rim[j] = unit_direction (x * libm::cos (a) + y * libm::sin (a));
        }
        meters_t from = -.093f * u::m;
        meters_t radius {};
        const auto ring = [&] (meters_t to, meters_t size, DisplayColor paint) {
          dl.color (paint);
          const auto a = grip + as_move (along (axis, from));
          const auto b = grip + as_move (along (axis, to));
          const auto slope = to - from;
          const auto taper = radius - size;
          for (int j = 0; j < sides; ++j) {
            const auto v = rim[j], u = rim[(j + 1) % sides];
            const auto normal = [&] (direction_t out) {
              return direction_of (along (out, slope) + along (axis, taper));
            };
            const auto p = a + as_move (along (v, radius));
            const auto q = a + as_move (along (u, radius));
            const auto r = b + as_move (along (u, size));
            const auto s = b + as_move (along (v, size));
            const auto nv = normal (v), nu = normal (u);
            dl.normal (nv);
            dl.vertex (p);
            dl.normal (nu);
            dl.vertex (q);
            dl.vertex (r);
            dl.normal (nv);
            dl.vertex (p);
            dl.normal (nu);
            dl.vertex (r);
            dl.normal (nv);
            dl.vertex (s);
          }
          from = to;
          radius = size;
        };
        ring (-.084f * u::m, .027f * u::m, orange);
        ring (-.066f * u::m, .025f * u::m, black);
        ring (-.054f * u::m, .017f * u::m, cork);
        ring (.065f * u::m, .0165f * u::m, cork);
        ring (.083f * u::m, .022f * u::m, black);
        ring (.101f * u::m, .0115f * u::m, black);
        ring (.152f * u::m, .011f * u::m, orange);
        ring (.342f * u::m, .0105f * u::m, blue);
        ring (.479f * u::m, .010f * u::m, black);
        ring (.523f * u::m, .012f * u::m, orange);
        ring (.55f * u::m, .008f * u::m, black);
        ring (pole_reach - .15f * u::m, .007f * u::m, alloy);
        ring (pole_reach - .104f * u::m, .012f * u::m, black);
        ring (pole_reach - .082f * u::m, .055f * u::m, black);
        ring (pole_reach - .073f * u::m, .058f * u::m, orange);
        ring (pole_reach - .069f * u::m, .012f * u::m, black);
        ring (pole_reach - .025f * u::m, .009f * u::m, black);
        ring (pole_reach, meters_t {}, alloy);
      }
      dl.end ();
    }

    void draw_basket (render::DrawList& dl,
                      const BasketFrame& b,
                      std::span<const MushroomSite> basket) {
      const render::DrawList::Object wicker (dl);
      dl.state ().cull = false;
      dl.begin (render::Prim::Triangles);
      draw_wicker (dl, b);
      draw_contents (dl, b, basket);
      dl.end ();
    }

    void draw_spoon (render::DrawList& dl, const AvatarSkeleton& k) {
      const auto& axis = direction_value (k.spoon->axis);
      const auto side = normalized (cross (Vec3 (0, 1, 0), axis));
      const render::DrawList::Object spoon (dl);
      dl.mult (Mat4::basis (
        side, cross (axis, side), axis, position_value (hand_grip (k, 1))));
      dl.color (.67f, .39f, .16f);
      dl.push ();
      dl.translate (displacement (meters_t {}, meters_t {}, .022f * u::m));
      dl.scale (1.24f, .79f, 10.1f);
      dl.sphere (.009f * u::m, 8, 6);
      dl.pop ();
      dl.translate (displacement (meters_t {}, meters_t {}, SpoonFrame::reach));
      dl.color (.83f, .54f, .28f);
      dl.scale (1.f, .42f, 1.48f);
      dl.sphere (.024f * u::m, 10, 6);
    }

    void draw_canteen (render::DrawList& dl,
                       const CanteenFrame& frame,
                       bool filtered,
                       seconds_t time) {
      const direction_t fwd = frame.front;
      const direction_t up = frame.axis;
      const direction_t right =
        unit_direction (cross (direction_value (fwd), direction_value (up)));
      const auto place_part = [&] (const position_t& center,
                                   meters_t radius,
                                   meters_t height,
                                   DisplayColor colour,
                                   proportion_t metallic,
                                   proportion_t roughness) {
        dl.color (colour);
        dl.material (metallic,
                     roughness,
                     0.35f * proportion[one],
                     0.0f * proportion[one],
                     0.15f * proportion[one]);
        const int sides = 10;
        const position_t top_c = center + as_move (along (up, height));
        dl.begin (render::Prim::Triangles);
        for (int i = 0; i < sides; ++i) {
          const radians_t a0 =
            (2.0f * PI * static_cast<float> (i) / static_cast<float> (sides)) *
            u::rad;
          const radians_t a1 = (2.0f * PI * static_cast<float> (i + 1) /
                                static_cast<float> (sides)) *
                               u::rad;
          const direction_t n0 =
            unit_direction (direction_value (right) * libm::cos (a0) +
                            direction_value (fwd) * libm::sin (a0));
          const direction_t n1 =
            unit_direction (direction_value (right) * libm::cos (a1) +
                            direction_value (fwd) * libm::sin (a1));
          const position_t b0 = center + as_move (along (n0, radius));
          const position_t b1 = center + as_move (along (n1, radius));
          const position_t t0 = top_c + as_move (along (n0, radius));
          const position_t t1 = top_c + as_move (along (n1, radius));
          dl.normal (n0);
          dl.vertex (b0);
          dl.normal (n1);
          dl.vertex (b1);
          dl.normal (n1);
          dl.vertex (t1);
          dl.normal (n0);
          dl.vertex (b0);
          dl.normal (n1);
          dl.vertex (t1);
          dl.normal (n0);
          dl.vertex (t0);
          dl.normal (up);
          dl.vertex (top_c);
          dl.vertex (t0);
          dl.vertex (t1);
          dl.normal (-up);
          dl.vertex (center);
          dl.vertex (b1);
          dl.vertex (b0);
        }
        dl.end ();
      };

      const render::DrawList::Object canteen (dl);

      const DisplayColor steel (0.76f, 0.79f, 0.82f);
      const DisplayColor band = filtered ? DisplayColor (0.20f, 0.68f, 0.96f)
                                         : DisplayColor (0.86f, 0.56f, 0.18f);
      const DisplayColor cap_col (0.14f, 0.16f, 0.18f);

      const auto& bottle = frame.base;
      place_part (bottle,
                  .058f * u::m,
                  .16f * u::m,
                  steel,
                  .78f * proportion[one],
                  .26f * proportion[one]);
      place_part (bottle + as_move (along (up, .05f * u::m)),
                  .061f * u::m,
                  .045f * u::m,
                  band,
                  .10f * proportion[one],
                  .30f * proportion[one]);
      place_part (bottle + as_move (along (up, .157f * u::m)),
                  .046f * u::m,
                  .013f * u::m,
                  steel,
                  .78f * proportion[one],
                  .26f * proportion[one]);
      place_part (bottle + as_move (along (up, .169f * u::m)),
                  .025f * u::m,
                  CanteenFrame::spout - .169f * u::m,
                  cap_col,
                  .10f * proportion[one],
                  .65f * proportion[one]);

      if (frame.cartridge) {
        const auto& filter_body = *frame.cartridge;
        // Pocket filter cartridge above the canteen.
        place_part (filter_body,
                    0.044f * u::m,
                    0.14f * u::m,
                    DisplayColor (0.24f, 0.34f, 0.24f),
                    0.12f * proportion[one],
                    0.62f * proportion[one]);
        place_part (filter_body + as_move (along (up, 0.13f * u::m)),
                    0.036f * u::m,
                    0.03f * u::m,
                    cap_col,
                    0.10f * proportion[one],
                    0.70f * proportion[one]);
      }
      if (frame.flowing) {
        // Droplets fall only while the filter is over the bottle.
        dl.color (DisplayColor (0.45f, 0.86f, 1.0f));
        dl.material (0.05f * proportion[one],
                     0.08f * proportion[one],
                     0.90f * proportion[one],
                     0.0f * proportion[one],
                     0.04f * proportion[one]);
        for (int i = 0; i < 3; ++i) {
          const proportion_t phase =
            std::fmod (seconds_value (time) * 2.8f +
                         static_cast<float> (i) * 0.333f,
                       1.0f) *
            proportion[one];
          const meters_t drop_h =
            (0.27f - 0.11f * phase.numerical_value_in (one)) * u::m;
          dl.push ();
          dl.translate (bottle + as_move (along (up, drop_h)));
          dl.sphere (0.014f * u::m, 8, 6);
          dl.pop ();
        }
      }
    }

    // Sleek 3D smartphone held in the hiker's right hand when texting: dark
    // titanium frame, camera island on the back, and glowing chat OLED front.
    void draw_phone (render::DrawList& dl, const AvatarSkeleton& k) {
      const direction_t fwd = k.chest_forward;
      const direction_t up = k.chest_up;
      // Tilt the phone back slightly so the screen faces the hiker's eyes.
      const radians_t tilt = 0.48f * u::rad;
      const direction_t face_n =
        unit_direction (normalized (-direction_value (fwd) * libm::cos (tilt) +
                                    direction_value (up) * libm::sin (tilt)));
      const direction_t top_d =
        unit_direction (normalized (direction_value (up) * libm::cos (tilt) +
                                    direction_value (fwd) * libm::sin (tilt)));
      const direction_t side_d = unit_direction (
        normalized (cross (direction_value (top_d), direction_value (face_n))));

      const position_t origin =
        hand_grip (k, 1) +
        as_move (along (top_d, .031f * u::m) + along (side_d, .024f * u::m));

      const auto place_slab = [&] (meters_t ox,
                                   meters_t oy,
                                   meters_t oz,
                                   meters_t sx,
                                   meters_t sy,
                                   meters_t sz,
                                   DisplayColor col,
                                   bool lit_surface) {
        const position_t p =
          origin +
          as_move (along (side_d, ox) + along (top_d, oy) + along (face_n, oz));
        Mat4 basis = Mat4::identity ();
        basis.set (0, 0, direction_value (side_d)[0]);
        basis.set (0, 1, direction_value (side_d)[1]);
        basis.set (0, 2, direction_value (side_d)[2]);
        basis.set (1, 0, direction_value (top_d)[0]);
        basis.set (1, 1, direction_value (top_d)[1]);
        basis.set (1, 2, direction_value (top_d)[2]);
        basis.set (2, 0, direction_value (face_n)[0]);
        basis.set (2, 1, direction_value (face_n)[1]);
        basis.set (2, 2, direction_value (face_n)[2]);
        dl.lit (lit_surface);
        dl.color (col);
        dl.push ();
        dl.translate (p);
        dl.mult (basis);
        dl.scale (meters_value (sx), meters_value (sy), meters_value (sz));
        dl.cube (1.0f);
        dl.pop ();
      };

      const render::DrawList::Object phone (dl);
      dl.state ().cull = false;
      dl.material (0.72f * proportion[one],
                   0.28f * proportion[one],
                   0.55f * proportion[one],
                   0.0f * proportion[one]);

      // Dark titanium handset chassis.
      place_slab (0.0f * u::m,
                  0.0f * u::m,
                  0.0f * u::m,
                  0.086f * u::m,
                  0.172f * u::m,
                  0.011f * u::m,
                  DisplayColor (0.12f, 0.14f, 0.18f),
                  true);
      // Camera bump & dual lenses on the back (-face_n) visible from behind!
      place_slab (-0.018f * u::m,
                  0.048f * u::m,
                  -0.007f * u::m,
                  0.034f * u::m,
                  0.038f * u::m,
                  0.005f * u::m,
                  DisplayColor (0.07f, 0.08f, 0.11f),
                  true);
      place_slab (-0.024f * u::m,
                  0.056f * u::m,
                  -0.010f * u::m,
                  0.011f * u::m,
                  0.011f * u::m,
                  0.003f * u::m,
                  DisplayColor (0.16f, 0.24f, 0.36f),
                  true);
      place_slab (-0.024f * u::m,
                  0.040f * u::m,
                  -0.010f * u::m,
                  0.011f * u::m,
                  0.011f * u::m,
                  0.003f * u::m,
                  DisplayColor (0.16f, 0.24f, 0.36f),
                  true);

      // Softly glowing OLED display face with tiny chat bubble bars on front!
      dl.plain ();
      place_slab (0.0f * u::m,
                  0.0f * u::m,
                  0.0062f * u::m,
                  0.076f * u::m,
                  0.158f * u::m,
                  0.0015f * u::m,
                  DisplayColor (0.16f, 0.23f, 0.34f),
                  false);
      // Header bar + friend incoming bubble + outgoing blue bubble.
      place_slab (0.0f * u::m,
                  0.062f * u::m,
                  0.0074f * u::m,
                  0.070f * u::m,
                  0.022f * u::m,
                  0.001f * u::m,
                  DisplayColor (0.24f, 0.80f, 0.54f),
                  false);
      place_slab (-0.010f * u::m,
                  0.024f * u::m,
                  0.0074f * u::m,
                  0.046f * u::m,
                  0.022f * u::m,
                  0.001f * u::m,
                  DisplayColor (0.78f, 0.84f, 0.92f),
                  false);
      place_slab (0.012f * u::m,
                  -0.012f * u::m,
                  0.0074f * u::m,
                  0.044f * u::m,
                  0.022f * u::m,
                  0.001f * u::m,
                  DisplayColor (0.20f, 0.62f, 1.0f),
                  false);
    }
  }

  void render_spoon (render::DrawList& dl, const AvatarSkeleton& k) {
    if (k.spoon)
      draw_spoon (dl, k);
  }

  void render_canteen (render::DrawList& dl,
                       const CanteenFrame& frame,
                       bool filtered,
                       seconds_t time) {
    draw_canteen (dl, frame, filtered, time);
  }

  void render_walker (render::DrawList& draw,
                      const WalkerPose& walker,
                      seconds_t time,
                      std::span<const MushroomSite> basket,
                      Outfit outfit,
                      Footing footing,
                      BlobShadow* shadow,
                      std::optional<AvatarSkeleton::Pack> hanging,
                      const AvatarSkeleton* posed) {
    // A breath moves the chest by less than a float step on a large
    // map. Solve the whole chain near zero, including the hand props.
    // Apply the one world translation to the camera-relative matrix.
    const auto local = local_walker (walker, walker.position);
    if (walker.carry.load != Load::none || walker.carry.carried_by)
      basket = {};
    footing.origin = walker.position;
    auto k =
      posed ? *posed : pose_avatar (local, time, !basket.empty (), footing);
    if (hanging) {
      k.wearing_pack = false;
      k.loose_pack = hanging;
    }
    if (footing.surface && shadow && !walker.swimming)
      shadow->under_walker (draw,
                            *footing.surface,
                            k,
                            walker.position,
                            footing.snow,
                            footing.scale);
    draw.push ();
    draw.translate (walker.position);
    draw.scale (figure::ScopedAvatar::wearer ().scale ());
    figure::draw (draw, k, outfit);
    if (walker.flashlight) {
      // Clip the lamp to the strap so either hand can still wave or lift.
      using namespace mesh_primitives;
      const auto axis = direction_value (walker.beam ());
      const auto side = normalized (cross (Vec3 (0, 1, 0), axis));
      const auto clip =
        k.shoulder[1] + as_move (along (k.chest_forward, .135f * u::m) -
                                 along (k.chest_up, .085f * u::m) +
                                 (k.shoulder[0] - k.shoulder[1]) * .21f);
      draw.push ();
      draw.mult (
        Mat4::basis (side, cross (axis, side), axis, position_value (clip)));
      constexpr auto mm = .001f * u::m;
      constexpr DisplayColor rubber { .075f, .12f, .14f };
      emit_cyl_z (draw,
                  m0,
                  m0,
                  -65 * mm,
                  34 * mm,
                  29 * mm,
                  29 * mm,
                  14,
                  { .98f, .56f, .08f },
                  rubber);
      emit_cyl_z (
        draw, m0, m0, 32 * mm, 72 * mm, 29 * mm, 45 * mm, 14, rubber, rubber);
      emit_cyl_z (draw,
                  m0,
                  m0,
                  72 * mm,
                  74 * mm,
                  39 * mm,
                  39 * mm,
                  14,
                  rubber,
                  { 1.f, 1.f, .82f });
      draw.pop ();
    }
    if (k.skis)
      draw_poles (draw, k);
    if (k.board)
      draw_board (draw, *k.board);
    const bool filtering = k.canteen && k.canteen->cartridge.has_value ();
    if (!basket.empty () && !walker.swimming && !walker.hose && !filtering)
      draw_basket (draw,
                   basket_frame (k),
                   walker.pick_age < WalkerPose::pick_time
                     ? basket.first (basket.size () - 1)
                     : basket);
    if (walker.rope_end)
      draw_rope (draw, hand_grip (k, 1), *local.rope_end);
    if (walker.rod)
      draw_rod (draw, k, *local.rod, time);
    if (walker.hose)
      draw_fire_nozzle (
        draw, hand_grip (k, 0), walker.hose->aim, walker.hose->spraying);
    if (k.canteen)
      draw_canteen (draw, *k.canteen, walker.canteen->filtered, time);
    render_spoon (draw, k);
    if (walker.holding_phone && !walker.swimming && !walker.hose &&
        !walker.rod && !walker.rope_end)
      draw_phone (draw, k);
    draw.pop ();
  }

  void render_pick (render::DrawList& draw,
                    const WalkerPose& walker,
                    seconds_t time,
                    MushroomSite cap,
                    const position_t& base,
                    Footing footing) {
    // Let the walker bend first. The cap meets the hand, travels with
    // it and tumbles into the basket over the last quarter second.
    const seconds_t age = walker.pick_age;
    const proportion_t pluck = band (.19f * u::s, .34f * u::s, age);
    const proportion_t drop = band (.54f * u::s, WalkerPose::pick_time, age);
    const auto k = pose_avatar (walker, time, true, footing);
    const auto b = basket_frame (k);
    const position_t hand =
      hand_grip (k, 1) - as_move (along (b.up, .068f * u::m));
    position_t at =
      base + as_move ((hand - base) * pluck.numerical_value_in (one));
    const radians_t arc = 3.141593f * u::rad * drop.numerical_value_in (one);
    const meters_t rise = .20f * u::m * libm::sin (arc) -
                          .115f * u::m * drop.numerical_value_in (one);
    at += as_move ((b.rim - at) * drop.numerical_value_in (one) +
                   along (b.up, rise));
    cap.scale *= 1.f - .5f * pluck.numerical_value_in (one);
    cap.yaw +=
      (1.2f * pluck + 2.3f * drop).numerical_value_in (one) * heading[u::rad];
    cap.lean += .94f * drop.numerical_value_in (one) * inclination[u::rad];
    draw.state (render::DrawState ());
    draw.lit (true);
    draw.fogged (true);
    draw.begin (render::Prim::Triangles);
    draw_mushroom (draw, cap, at);
    draw.end ();
  }

  position_t
  walker_hose_grip (const WalkerPose& walker, seconds_t time, Footing footing) {
    return hand_grip (pose_avatar (walker, time, false, footing), 0);
  }

  void render_basket_set_down (render::DrawList& draw,
                               const position_t& floor,
                               const direction_t& forward,
                               std::span<const MushroomSite> basket) {
    const direction_t up = unit_direction (Vec3 (0, 1, 0));
    Vec3 level = direction_value (forward);
    level[1] = 0.0f;
    const direction_t lengthwise = unit_direction (
      length2 (level) > 1e-6f ? normalized (level) : Vec3 (0, 0, 1));
    draw_basket (draw,
                 { .rim = floor + as_move (along (up, basket_depth)),
                   .forward = lengthwise,
                   .side = unit_direction (cross (
                     direction_value (up), direction_value (lengthwise))),
                   .up = up },
                 basket);
  }
}
