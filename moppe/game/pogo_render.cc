#include <moppe/game/pogo_render.hh>

#include <moppe/game/rescue_equipment_render.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/mov/pogo.hh>
#include <moppe/render/tube.hh>
#include <moppe/shared/avatar.hh>
#include <moppe/shared/figure.hh>

#include <cmath>

namespace moppe::game {
  namespace {
    namespace pogo_render_parts {
      // Draws a 3D helical coil spring between y0 and y1 along local +Y.
      void draw_coil_spring (render::DrawList& dl,
                             meters_t y0,
                             meters_t y1,
                             meters_t coil_radius,
                             meters_t wire_radius,
                             int turns,
                             int steps_per_turn) {
        const int total = turns * steps_per_turn;
        constexpr int ring = 6;
        const meters_t span = y1 - y0;
        render::cord (
          dl, { wire_radius, ring }, total + 1, [&] (std::size_t i) {
            const proportion_t t =
              (static_cast<float> (i) / total) * proportion[one];
            const radians_t a = (PI2 * static_cast<float> (turns)) *
                                t.numerical_value_in (one) * u::rad;
            return displacement (coil_radius * libm::cos (a),
                                 y0 + span * t.numerical_value_in (one),
                                 coil_radius * libm::sin (a));
          });
      }

      Mat4 pogo_frame (const PogoPose& pogo) {
        const direction_t up = unit_direction (Vec3 (0, 1, 0));
        Vec3 level = direction_value (pogo.heading);
        level[1] = 0.0f;
        const direction_t fwd = unit_direction (
          length2 (level) > 1e-6f ? normalized (level) : Vec3 (0, 0, 1));
        const direction_t right = unit_direction (
          normalized (cross (direction_value (up), direction_value (fwd))));
        return Mat4::translation (position_value (pogo.position)) *
               Mat4::basis (direction_value (right),
                            direction_value (up),
                            direction_value (fwd)) *
               Mat4::rotation (pogo.pitch, Vec3 (1, 0, 0)) *
               Mat4::rotation (pogo.roll, Vec3 (0, 0, 1));
      }

      AvatarSkeleton pose_pogo_rider (const Mat4& frame,
                                      const PogoPose& pogo,
                                      seconds_t time) {
        const direction_t forward =
          unit_direction (normalized (frame.transform_vector (Vec3 (0, 0, 1))));
        const direction_t up =
          unit_direction (normalized (frame.transform_vector (Vec3 (0, 1, 0))));
        const direction_t right = unit_direction (
          normalized (cross (direction_value (up), direction_value (forward))));

        const proportion_t comp = pogo.compression;
        const meters_t peg_y = 0.62f * u::m - comp.numerical_value_in (one) *
                                                mov::Pogo::spring_travel;
        const meters_t bar_y = peg_y + 1.00f * u::m;
        constexpr meters_t shaft_z = 0.07f * u::m;

        // Knees bend deeply as the coil spring compresses and extend joyfully
        // on launch; subtle breathing micro-sway in the air.
        const meters_t crouch =
          (0.10f + 0.24f * comp.numerical_value_in (one)) * u::m;
        const meters_t breath =
          pogo.body.active
            ? meters_t {}
            : .008f * u::m * libm::sin (time * (3.f * u::rad / u::s));
        const displacement_t pelvis_local = displacement (
          0.0f * u::m, peg_y + 0.90f * u::m - crouch + breath, -0.14f * u::m);

        HoldPose hold;
        hold.body = pogo.body;
        hold.facing = forward;
        hold.up = up;
        hold.pelvis =
          position (frame.transform_point (displacement_value (pelvis_local)));
        hold.lean = (0.14f + 0.16f * comp.numerical_value_in (one)) * u::rad;
        hold.gaze = normalized (direction_value (forward) +
                                direction_value (up) *
                                  libm::sin (radians_t (pogo.look_pitch)));
        hold.head_up = direction_value (up);
        hold.sole = forward;
        hold.instep = up;

        for (int i = 0; i < 2; ++i) {
          const int sign = i == 0 ? -1 : 1;
          const displacement_t grip =
            displacement (sign * .24f * u::m, bar_y, shaft_z);
          const displacement_t peg = displacement (
            sign * .16f * u::m, peg_y + .108f * u::m, -.04f * u::m);
          hold.grasp (
            i,
            position (frame.transform_point (displacement_value (grip))),
            { -up, forward });
          hold.elbow_pole[i] = direction_value (right) * (sign * 0.55f) -
                               direction_value (up) * 0.85f -
                               direction_value (forward) * 0.35f;
          hold.ankle[i] =
            position (frame.transform_point (displacement_value (peg)));
          hold.knee_pole[i] = direction_value (forward) * 0.9f +
                              direction_value (right) * (sign * 0.30f);
        }
        // Holding the fire hose while bouncing: left hand (i=1, +X) keeps the
        // T-bar, right hand (i=0, -X) aims the nozzle clearly out to the right
        // so both water stream and hose stay completely clear of the body.
        if (pogo.hose) {
          const direction_t aim =
            unit_direction (normalized (direction_value (pogo.hose->aim)));
          const position_t shoulder_r =
            hold.pelvis +
            quantity_cast<isq::position_vector> (along (up, 0.42f * u::m) +
                                                 along (-right, 0.20f * u::m));
          hold.grasp (0,
                      shoulder_r + quantity_cast<isq::position_vector> (
                                     along (aim, .44f * u::m) +
                                     along (-right, .14f * u::m) +
                                     along (up, -.04f * u::m)),
                      { aim, -right });
          hold.elbow_pole[0] =
            -direction_value (right) * 0.70f - direction_value (up) * 0.80f;
        }
        return pose_holding (hold);
      }
    }
  }

  void render_pogo (render::DrawList& dl,
                    const PogoPose& pogo,
                    seconds_t time,
                    Outfit outfit,
                    bool show_rider) {
    namespace pr = pogo_render_parts;
    const Mat4 frame = pr::pogo_frame (pogo);
    const proportion_t comp = pogo.compression;
    const meters_t peg_y =
      0.62f * u::m - comp.numerical_value_in (one) * mov::Pogo::spring_travel;
    const meters_t bar_y = peg_y + 1.00f * u::m;
    constexpr meters_t shaft_z = 0.07f * u::m;
    const scale_factor_t tip_squish =
      (1.0f - 0.25f * comp.numerical_value_in (one)) * scale_factor[one];
    const scale_factor_t tip_wide =
      (1.0f + 0.22f * comp.numerical_value_in (one)) * scale_factor[one];

    // Bright Candy Orange enamel (matches Trail 90!), glowing slightly warmer
    // as bounce charge builds up.
    const proportion_t charge = pogo.charge;
    const DisplayColor enamel (0.95f + 0.05f * charge.numerical_value_in (one),
                               0.34f + 0.20f * charge.numerical_value_in (one),
                               0.05f);
    const DisplayColor chrome (0.88f, 0.90f, 0.93f);
    const DisplayColor rubber (0.10f, 0.10f, 0.11f);
    const DisplayColor grip_color (0.90f, 0.16f, 0.10f);

    constexpr meters_t zero = 0.0f * u::m;

    dl.push ();
    dl.mult (frame);
    render::DrawState solid;
    solid.cull = false;
    dl.state (solid);
    dl.lit (true);
    dl.fogged (true);

    // 1. Chunky black rubber bounce tip (slightly squished at bottom dead
    // centre).
    dl.material (0.0f * proportion[one],
                 0.82f * proportion[one],
                 0.0f * proportion[one],
                 0.0f * proportion[one]);
    dl.color (rubber);
    dl.push ();
    dl.translate (displacement (
      zero, 0.075f * u::m * tip_squish.numerical_value_in (one), shaft_z));
    dl.scale (tip_wide.numerical_value_in (one),
              tip_squish.numerical_value_in (one),
              tip_wide.numerical_value_in (one));
    dl.sphere (0.085f * u::m, 14, 10);
    dl.pop ();

    // 2. Chrome lower telescoping piston rod + big exposed helical coil spring.
    dl.material (0.95f * proportion[one],
                 0.16f * proportion[one],
                 0.40f * proportion[one],
                 0.0f * proportion[one]);
    dl.color (chrome);
    dl.push ();
    dl.translate (displacement (zero, zero, shaft_z));
    dl.begin (render::Prim::Triangles);
    render::tube (dl,
                  displacement (zero, 0.07f * u::m, zero),
                  displacement (zero, peg_y + 0.12f * u::m, zero),
                  0.028f * u::m,
                  12);
    render::tube (dl,
                  displacement (zero, 0.11f * u::m, zero),
                  displacement (zero, 0.15f * u::m, zero),
                  0.078f * u::m,
                  14);
    render::tube (dl,
                  displacement (zero, peg_y - 0.04f * u::m, zero),
                  displacement (zero, peg_y + 0.02f * u::m, zero),
                  0.080f * u::m,
                  14);
    dl.end ();
    pr::draw_coil_spring (dl,
                          0.14f * u::m,
                          peg_y - 0.035f * u::m,
                          0.068f * u::m,
                          0.016f * u::m,
                          8,
                          12);
    dl.begin (render::Prim::Triangles);
    render::tube (dl,
                  displacement (zero, bar_y - 0.14f * u::m, zero),
                  displacement (zero, bar_y + 0.02f * u::m, zero),
                  0.028f * u::m,
                  12);
    render::tube (dl,
                  displacement (-0.20f * u::m, bar_y, zero),
                  displacement (0.20f * u::m, bar_y, zero),
                  0.022f * u::m,
                  12);
    dl.end ();
    dl.pop ();

    // 3. Glossy Candy Orange outer housing tube + footpeg cross-bracket.
    dl.material (0.15f * proportion[one],
                 0.18f * proportion[one],
                 0.90f * proportion[one],
                 0.0f * proportion[one]);
    dl.color (enamel);
    dl.begin (render::Prim::Triangles);
    render::tube (dl,
                  displacement (zero, peg_y + 0.01f * u::m, shaft_z),
                  displacement (zero, bar_y - 0.11f * u::m, shaft_z),
                  0.048f * u::m,
                  14);
    // Angled footpeg bridge back to the feet.
    render::tube (dl,
                  displacement (zero, peg_y, shaft_z),
                  displacement (zero, peg_y, zero),
                  0.030f * u::m,
                  12);
    render::tube (dl,
                  displacement (-0.09f * u::m, peg_y, zero),
                  displacement (0.09f * u::m, peg_y, zero),
                  0.028f * u::m,
                  12);
    dl.end ();

    // 4. Ribbed rubber footpegs.
    dl.material (0.0f * proportion[one],
                 0.78f * proportion[one],
                 0.0f * proportion[one],
                 0.0f * proportion[one]);
    dl.color (rubber);
    dl.begin (render::Prim::Triangles);
    render::tube (dl,
                  displacement (-0.24f * u::m, peg_y, zero),
                  displacement (-0.08f * u::m, peg_y, zero),
                  0.028f * u::m,
                  12);
    render::tube (dl,
                  displacement (0.08f * u::m, peg_y, zero),
                  displacement (0.24f * u::m, peg_y, zero),
                  0.028f * u::m,
                  12);
    dl.end ();

    // 5. Textured red rubber handgrips at the T-bar ends.
    dl.material (0.0f * proportion[one],
                 0.65f * proportion[one],
                 0.15f * proportion[one],
                 0.0f * proportion[one]);
    dl.color (grip_color);
    dl.begin (render::Prim::Triangles);
    render::tube (dl,
                  displacement (-0.32f * u::m, bar_y, shaft_z),
                  displacement (-0.17f * u::m, bar_y, shaft_z),
                  0.028f * u::m,
                  12);
    render::tube (dl,
                  displacement (0.17f * u::m, bar_y, shaft_z),
                  displacement (0.32f * u::m, bar_y, shaft_z),
                  0.028f * u::m,
                  12);
    dl.end ();

    dl.plain ();
    dl.state (render::DrawState ());
    dl.pop ();

    if (show_rider || pogo.hose) {
      const AvatarSkeleton rider = pr::pose_pogo_rider (frame, pogo, time);
      if (show_rider)
        figure::draw (dl, rider, outfit);
      if (pogo.hose)
        draw_fire_nozzle (
          dl, hand_grip (rider, 0), pogo.hose->aim, pogo.hose->spraying);
    }
  }

  position_t pogo_hose_grip (const PogoPose& pogo, seconds_t time) {
    namespace pr = pogo_render_parts;
    return hand_grip (pr::pose_pogo_rider (pr::pogo_frame (pogo), pogo, time),
                      0);
  }
}
