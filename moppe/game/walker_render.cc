#include <moppe/game/walker_render.hh>

#include <moppe/game/avatar.hh>
#include <moppe/game/figure.hh>
#include <moppe/game/fire_hose.hh>
#include <moppe/game/fishing.hh>
#include <moppe/gfx/signal.hh>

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
    constexpr meters_t handle_rise = 0.20f * u::m;
    // How many of the gathered mushrooms show in it.
    constexpr std::size_t basket_shown = 18;

    // An offset as what moves a place (position_t is rooted in
    // isq::position_vector).
    auto shift (const displacement_t& offset) {
      return quantity_cast<isq::position_vector> (offset);
    }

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
      position_t hand = k.wrist[0];
      const displacement_t forearm = displacement (position_value (k.wrist[0]) -
                                                   position_value (k.elbow[0]));
      if (length2 (displacement_value (forearm)) > 1e-6f)
        hand += shift (along (direction_of (forearm), 0.07f * u::m));
      // Out from the body: the left hand's side.
      const displacement_t out = along (k.right, -0.09f * u::m);
      return { .rim = hand + shift (out) - shift (along (up, handle_rise)),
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
      const float a = radians_value (around);
      return b.rim +
             shift (along (b.forward,
                           meters_t (rim_length * taper * std::cos (a)))) +
             shift (
               along (b.side, meters_t (rim_width * taper * std::sin (a)))) -
             shift (along (b.up, meters_t (basket_depth * down)));
    }

    direction_t wicker_normal (const BasketFrame& b, radians_t around) {
      const float a = radians_value (around);
      const auto bulge = b.forward * (std::cos (a) / rim_length) +
                         b.side * (std::sin (a) / rim_width) +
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
      const position_t middle = b.rim - shift (along (b.up, basket_depth));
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
            const float t0 = radians_value (basket_tau * r / round);
            const float t1 = radians_value (basket_tau * (r + 1) / round);
            const direction_t n0 =
              unit_direction (u * std::cos (t0) + v * std::sin (t0));
            const direction_t n1 =
              unit_direction (u * std::cos (t1) + v * std::sin (t1));
            const auto put = [&] (const position_t& p, const direction_t& n) {
              dl.normal (n);
              dl.vertex (p + shift (along (n, radius)));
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
          const float a = radians_value (radians_t (PI * u::rad * t));
          return b.rim +
                 shift (along (b.forward, 0.96f * rim_length * std::cos (a))) +
                 shift (along (b.up, handle_rise * std::sin (a)));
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
        const float a = radians_value (around);
        MushroomSite lying = basket[i];
        const position_t at =
          b.rim +
          shift (
            along (b.forward, meters_t (out * rim_length * std::cos (a)))) +
          shift (along (b.side, meters_t (out * rim_width * std::sin (a)))) -
          shift (along (b.up, meters_t (basket_depth * depth)));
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
        return from + shift (displacement_t (line * t)) -
               shift (along (
                 up, meters_t (sag * 4.0f * t * (1.0f * proportion[one] - t))));
      };
      render::DrawState solid;
      solid.cull = false;
      dl.state (solid);
      dl.lit (true);
      dl.fogged (true);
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
          dl.vertex (a + shift (u));
          dl.vertex (b + shift (u));
          dl.vertex (b + shift (v));
          dl.vertex (a + shift (u));
          dl.vertex (b + shift (v));
          dl.vertex (a + shift (v));
        }
      }
      dl.end ();
      dl.state (render::DrawState ());
    }

    void draw_basket (render::DrawList& dl,
                      const BasketFrame& b,
                      std::span<const MushroomSite> basket) {
      render::DrawState solid;
      solid.cull = false;
      dl.state (solid);
      dl.lit (true);
      dl.fogged (true);
      dl.begin (render::Prim::Triangles);
      draw_wicker (dl, b);
      draw_contents (dl, b, basket);
      dl.end ();
      dl.state (render::DrawState ());
    }

    void draw_canteen (render::DrawList& dl,
                       const AvatarSkeleton& k,
                       const CanteenPose& canteen,
                       seconds_t time) {
      const direction_t fwd = k.chest_forward;
      const direction_t up = k.chest_up;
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
        const position_t top_c = center + shift (along (up, height));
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
          const position_t b0 = center + shift (along (n0, radius));
          const position_t b1 = center + shift (along (n1, radius));
          const position_t t0 = top_c + shift (along (n0, radius));
          const position_t t1 = top_c + shift (along (n1, radius));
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

      dl.state (render::DrawState ());
      dl.set_texture (nullptr);
      dl.lit (true);
      dl.fogged (true);

      const DisplayColor steel (0.76f, 0.79f, 0.82f);
      const DisplayColor band = canteen.filtered
                                  ? DisplayColor (0.20f, 0.68f, 0.96f)
                                  : DisplayColor (0.86f, 0.56f, 0.18f);
      const DisplayColor cap_col (0.14f, 0.16f, 0.18f);

      if (canteen.mode == CanteenPose::Mode::filtering) {
        // Canteen held cleanly in front of the chest with the cylindrical
        // pocket filter held directly above it and animated water drops
        // trickling down into the neck.
        const position_t bottle = k.chest + shift (along (fwd, 0.34f * u::m) -
                                                   along (up, 0.10f * u::m));
        const position_t filter_body =
          bottle + shift (along (up, 0.28f * u::m));
        place_part (bottle,
                    0.062f * u::m,
                    0.18f * u::m,
                    steel,
                    0.78f * proportion[one],
                    0.26f * proportion[one]);
        place_part (bottle + shift (along (up, 0.055f * u::m)),
                    0.065f * u::m,
                    0.045f * u::m,
                    DisplayColor (0.22f, 0.74f, 0.96f),
                    0.10f * proportion[one],
                    0.32f * proportion[one]);
        // Pocket filter cartridge above the canteen.
        place_part (filter_body,
                    0.044f * u::m,
                    0.14f * u::m,
                    DisplayColor (0.24f, 0.34f, 0.24f),
                    0.12f * proportion[one],
                    0.62f * proportion[one]);
        place_part (filter_body + shift (along (up, 0.13f * u::m)),
                    0.036f * u::m,
                    0.03f * u::m,
                    cap_col,
                    0.10f * proportion[one],
                    0.70f * proportion[one]);
        // Sparkling filtered water droplets falling from filter into canteen.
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
          dl.translate (bottle + shift (along (up, drop_h)));
          dl.sphere (0.014f * u::m, 8, 6);
          dl.pop ();
        }
        dl.plain ();
        return;
      }

      if (canteen.mode == CanteenPose::Mode::drinking) {
        // Raised and tilted toward the hiker's lips during the drink gulp.
        const proportion_t lift =
          std::sin (canteen.progress.numerical_value_in (one) * PI) *
          proportion[one];
        const position_t mouth =
          k.head + shift (along (fwd, 0.16f * u::m) - along (up, 0.04f * u::m) +
                          along (right, 0.03f * u::m));
        const position_t hand = k.chest + shift (along (fwd, 0.26f * u::m) +
                                                 along (right, 0.12f * u::m));
        const position_t pos =
          hand + shift (quantity_cast<isq::displacement> (mouth - hand) *
                        lift.numerical_value_in (one));
        place_part (pos,
                    0.058f * u::m,
                    0.17f * u::m,
                    steel,
                    0.78f * proportion[one],
                    0.26f * proportion[one]);
        place_part (pos + shift (along (up, 0.05f * u::m)),
                    0.061f * u::m,
                    0.045f * u::m,
                    DisplayColor (0.20f, 0.72f, 0.98f),
                    0.10f * proportion[one],
                    0.30f * proportion[one]);
        place_part (pos + shift (along (up, 0.165f * u::m)),
                    0.028f * u::m,
                    0.03f * u::m,
                    cap_col,
                    0.10f * proportion[one],
                    0.65f * proportion[one]);
        dl.plain ();
        return;
      }

      // Carrying: clipped cleanly on the hiker's right hip so you see raw
      // (amber band) vs filtered (sky-blue band) water at a glance!
      const position_t hip =
        k.pelvis + shift (along (right, 0.20f * u::m) +
                          along (fwd, 0.06f * u::m) - along (up, 0.08f * u::m));
      place_part (hip,
                  0.052f * u::m,
                  0.16f * u::m,
                  steel,
                  0.78f * proportion[one],
                  0.26f * proportion[one]);
      place_part (hip + shift (along (up, 0.05f * u::m)),
                  0.055f * u::m,
                  0.04f * u::m,
                  band,
                  0.10f * proportion[one],
                  0.32f * proportion[one]);
      place_part (hip + shift (along (up, 0.155f * u::m)),
                  0.026f * u::m,
                  0.026f * u::m,
                  cap_col,
                  0.10f * proportion[one],
                  0.65f * proportion[one]);
      dl.plain ();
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
        k.wrist[1] +
        shift (along (top_d, 0.055f * u::m) + along (face_n, 0.015f * u::m));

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
          shift (along (side_d, ox) + along (top_d, oy) + along (face_n, oz));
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

      render::DrawState solid;
      solid.cull = false;
      dl.state (solid);
      dl.fogged (true);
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
      dl.lit (true);
    }
  }

  void render_walker (render::DrawList& draw,
                      const WalkerPose& walker,
                      seconds_t time,
                      std::span<const MushroomSite> basket,
                      Outfit outfit) {
    const AvatarSkeleton k = pose_avatar (walker, time);
    figure::draw (draw, k, outfit);
    if (!walker.swimming && !walker.hose)
      draw_basket (draw, basket_frame (k), basket);
    if (walker.rope_end)
      draw_rope (draw,
                 k.wrist[1] +
                   shift (displacement (position_value (k.wrist[1]) -
                                        position_value (k.elbow[1])) *
                          0.25f),
                 *walker.rope_end);
    if (walker.rod)
      draw_rod (draw, k, *walker.rod, time);
    if (walker.hose)
      draw_fire_nozzle (
        draw, k.wrist[0], walker.hose->aim, walker.hose->spraying);
    if (walker.canteen && !walker.swimming && !walker.hose)
      draw_canteen (draw, k, *walker.canteen, time);
    if (walker.holding_phone && !walker.swimming && !walker.hose &&
        !walker.rod && !walker.rope_end)
      draw_phone (draw, k);
  }

  void render_basket (render::DrawList& draw,
                      const WalkerPose& walker,
                      seconds_t time,
                      std::span<const MushroomSite> basket) {
    if (walker.swimming)
      return;
    const AvatarSkeleton k = pose_avatar (walker, time);
    if (walker.hose) {
      draw_fire_nozzle (
        draw, k.wrist[0], walker.hose->aim, walker.hose->spraying);
      return;
    }
    draw_basket (draw, basket_frame (k), basket);
    if (walker.rod)
      draw_rod (draw, k, *walker.rod, time);
  }

  position_t walker_hose_grip (const WalkerPose& walker, seconds_t time) {
    return pose_avatar (walker, time).wrist[0];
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
                 { .rim = floor + shift (along (up, basket_depth)),
                   .forward = lengthwise,
                   .side = unit_direction (cross (
                     direction_value (up), direction_value (lengthwise))),
                   .up = up },
                 basket);
  }
}
