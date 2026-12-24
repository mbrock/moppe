#include "ride_render.hh"

#include "estate_drive.hh"
#include "view.hh"

#include <moppe/game/bike_model.hh>
#include <moppe/game/estate_model.hh>
#include <moppe/game/horse_model.hh>
#include <moppe/shared/cloth.hh>
#include <moppe/shared/figure.hh>
#include <moppe/shared/model_mesh.hh>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace moppe::garden {
  namespace {
    namespace bike = game::bike_model;
    namespace car = game::estate_model;
    namespace horse = game::horse_model;
    using u::m;
    constexpr auto half_turn = std::numbers::pi_v<float> * u::rad;
    const Vec3 up (0, 1, 0);

    Mat4 pitch (radians_t angle) {
      return Mat4::rotation (angle, Vec3 (1, 0, 0));
    }

    game::AvatarSkeleton rider (Ride ride,
                                radians_t wheel_turn,
                                const Mat4& bars,
                                scale_factor_t stature) {
      const auto scale = stature.numerical_value_in (one);
      const auto contact = [scale] (Vec3 p) { return position (p / scale); };
      game::HoldPose h;
      h.wearing_pack = false;
      if (ride == Ride::car) {
        h.pelvis = contact (car::seat_driver + up * .09f);
        h.lean = -.18f * u::rad;
        h.sole = unit_direction (normalized (Vec3 (0, .48f, 1)));
        h.instep = unit_direction (normalized (Vec3 (0, 1, -.48f)));
        game::hold_steering_wheel (
          h,
          contact (car::steering_hub),
          unit_direction (
            normalized (car::steering_column - car::steering_hub)),
          .5f * length (car::grip_left - car::grip_right) * m / scale,
          wheel_turn);
      } else if (ride == Ride::bike) {
        h.pelvis = contact (bike::saddle + up * .10f);
        const auto grip = [&] (Vec3 p) {
          return contact (bars.transform_point (p - bike::steering_head));
        };
        const position_t grips[] = { grip (bike::grip_left),
                                     grip (bike::grip_right) };
        game::hold_handlebars (h, grips, .38f * u::rad);
      } else {
        // Bareback, just behind the withers. Spread the knees around
        // the barrel and bring the hands together above the mane.
        h.pelvis = contact (Vec3 (0, 1.59f, -.07f));
        h.lean = .16f * u::rad;
      }
      // Limb zero is on -X. The car names that side right, the bike left.
      for (int i = 0; i < 2; ++i) {
        const int side = i ? 1 : -1;
        if (ride == Ride::car) {
          const auto pedal = i ? car::pedal_left : car::pedal_right;
          h.ankle[i] = contact (pedal + up * .085f);
          h.knee_pole[i] = Vec3 (.14f * side, 1, .62f);
          h.elbow_pole[i] = Vec3 (side, -.6f, -.2f);
        } else if (ride == Ride::bike) {
          const auto peg = i ? bike::peg_right : bike::peg_left;
          h.ankle[i] = contact (peg + Vec3 (0, .085f, -.03f));
          h.knee_pole[i] = Vec3 (.32f * side, 0, 1);
          h.elbow_pole[i] = Vec3 (side, -.14f, -1.86f);
        } else {
          h.ankle[i] = contact (Vec3 (.40f * side, .94f, .03f));
          h.knee_pole[i] = Vec3 (side, 0, .68f);
          h.wrist[i] = contact (Vec3 (.12f * side, 1.74f, .40f));
          h.elbow_pole[i] = Vec3 (.4f * side, -1, -.6f);
        }
      }
      return game::pose_holding (h);
    }
  }

  void draw_ride (render::Renderer& r,
                  render::DrawList& dl,
                  Ride ride,
                  const game::SiteFrame& ground,
                  direction_t vertical,
                  const RunningGear& gear,
                  meters_t travelled,
                  speed_t speed,
                  seconds_t now,
                  std::optional<std::size_t> avatar) {
    dl.clear ();
    radians_t wheel_turn {};
    auto bars = Mat4::identity ();
    auto frame = game::model_mesh::body_frame ({}, ground.forward, vertical);
    // Each generated assembly is a distinct, static mesh descriptor.
    const auto part = [&] (const game::model_mesh::Mesh& mesh,
                           const Mat4& local = Mat4::identity ()) {
      const auto& baked = r.cached_resource<render::MeshPtr> (
        &mesh, [&] (render::Renderer& renderer) {
          return game::model_mesh::bake (renderer, mesh);
        });
      r.draw_mesh_at (*baked, { frame * local, ground.at });
    };
    if (ride == Ride::horse) {
      constexpr speed_t trot = 1.4f * m / u::s;
      const auto pace = std::min (1.f, std::abs (scalar_value (speed / trot)));
      const auto phase =
        2.f * half_turn * scalar_value (travelled / (2.6f * m));
      const auto bob = .035f * m * pace * cos (2.f * phase);
      frame = frame * Mat4::translation (up * meters_value (bob));
      part (horse::body);
      const auto nod = .05f * u::rad * pace * sin (2.f * phase);
      const auto neck = Mat4::translation (horse::withers) * pitch (nod);
      part (horse::neck, neck);
      part (horse::head,
            neck * Mat4::translation (horse::poll - horse::withers));
      const auto swish = .24f * u::rad * sin (now * (1.9f * u::rad / u::s));
      part (horse::tail,
            Mat4::translation (horse::tail_root) * Mat4::rotation (swish, up) *
              pitch (.3f * u::rad * pace));

      // Diagonal pairs trot together. Fold only on the return stroke,
      // back at the carpus, forward at the hock.
      for (bool front : { true, false }) {
        const auto top = front ? horse::shoulder : horse::hip;
        const auto joint = front ? horse::carpus : horse::hock;
        for (int side : { -1, 1 }) {
          const int beat = front ? side : -side;
          const auto swing = .38f * u::rad * pace * beat * sin (phase);
          const auto fold = (front ? 1.f : -.72f) * u::rad * pace *
                            std::max (0.f, -beat * cos (phase));
          const auto upper =
            Mat4::translation (Vec3 (side * top[0], top[1], top[2])) *
            pitch (swing - .45f * fold);
          part (front ? horse::fore_upper : horse::hind_upper, upper);
          part (front ? horse::fore_lower : horse::hind_lower,
                upper * Mat4::translation (joint - top) * pitch (fold));
        }
      }
    } else {
      const auto radius =
        ride == Ride::car ? EstateDrive::wheel_radius : .29f * m;
      frame = frame * Mat4::translation (up * meters_value (radius));
      const auto spin = pitch (gear.spin);
      if (ride == Ride::car) {
        wheel_turn = 4.f * gear.steer;
        part (car::body);
        part (car::steering_wheel,
              Mat4::translation (car::steering_hub) *
                Mat4::rotation (wheel_turn,
                                car::steering_column - car::steering_hub));
        int wheel = 0;
        for (auto hub :
             { car::wheel_fl, car::wheel_fr, car::wheel_rl, car::wheel_rr }) {
          auto axle =
            Mat4::translation (hub - up * meters_value (gear.drop[wheel++]));
          if (hub[2] > 0)
            axle = axle * Mat4::rotation (-gear.steer, up);
          const auto turn =
            hub[0] > 0 ? Mat4::rotation (half_turn, up) : Mat4::identity ();
          part (car::wheel, axle * spin * turn);
        }
      } else {
        part (bike::chassis);
        const auto head = bike::steering_head;
        bars = Mat4::translation (head) *
               Mat4::rotation (-gear.steer, bike::fork_top - head);
        const auto axis = normalized (bike::front_axle - bike::fork_top);
        const auto front =
          bars *
          Mat4::translation (bike::front_axle - head -
                             axis * (meters_value (gear.drop[0]) / axis[1]));
        part (bike::steering, bars);
        part (bike::fork_sliders, front);
        part (bike::front_wheel, front * spin);

        const auto pivot = bike::swingarm_pivot;
        const auto arm = bike::rear_axle - pivot;
        const auto angle = [] (Vec3 v) {
          return std::atan2 (v[2], v[1]) * u::rad;
        };
        const auto y = std::clamp (
          (arm[1] - meters_value (gear.drop[1])) / length (arm), -.95f, .95f);
        const auto swing = pitch (-std::acos (y) * u::rad - angle (arm));
        const auto rear = Mat4::translation (pivot) * swing;
        part (bike::swingarm, rear);
        part (bike::rear_wheel, rear * Mat4::translation (arm) * spin);
        const auto foot = rear.transform_point (bike::shock_bottom - pivot);
        const auto top = bike::shock_top;
        const auto rest = bike::shock_bottom - top;
        const auto aim = pitch (angle (foot - top) - angle (rest));
        part (bike::shock_body, Mat4::translation (top) * aim);
        part (bike::shock_shaft, Mat4::translation (foot) * aim);
        const auto stretch =
          1.f + (length (foot - top) - length (rest)) /
                  length (bike::spring_bottom - bike::spring_top);
        part (bike::spring,
              Mat4::translation (top) * aim *
                Mat4::translation (bike::spring_top - top) *
                pitch (angle (rest)) * Mat4::scaling (Vec3 (1, stretch, 1)) *
                pitch (-angle (rest)));
        for (auto nozzle : { bike::nozzle_left, bike::nozzle_right })
          part (bike::nozzle,
                Mat4::translation (nozzle) * pitch (.5f * half_turn));
      }
    }

    if (avatar) {
      const auto& style = looks.at (*avatar).style;
      const game::figure::ScopedAvatar selected (&style);
      const game::figure::ScopedStream stream (r, 0, now);
      const game::figure::ScopedSeat seat ({});
      const auto body = rider (ride, wheel_turn, bars, style.scale ());
      dl.push ();
      dl.translate (ground.at);
      dl.mult (frame);
      dl.scale (style.scale ());
      game::figure::draw (dl, body, game::Outfit::blue_jacket);
      if (ride != Ride::car && style.portrait == game::Portrait::Marcel)
        game::draw_yule_hat (dl, body, false, {});
      dl.pop ();
      if (!dl.empty ())
        r.draw_list (dl);
    }
    if (ride == Ride::car)
      part (car::glass);
  }
}
