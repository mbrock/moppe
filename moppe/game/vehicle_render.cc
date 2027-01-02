#include <moppe/game/bike_model.hh>
#include <moppe/game/boarding.hh>
#include <moppe/game/k5_bike_model.hh>
#include <moppe/game/sprites.hh>
#include <moppe/game/vehicle_render.hh>
#include <moppe/game/vehicle_transforms.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/render/renderer.hh>
#include <moppe/shared/avatar.hh>
#include <moppe/shared/figure.hh>
#include <moppe/shared/model_mesh.hh>

#include <algorithm>
#include <cmath>

namespace moppe {
  namespace game {
    displacement_t pedal_centre (const displacement_t& bracket,
                                 const displacement_t& crank_end,
                                 meters_t outboard,
                                 radians_t crank,
                                 int side) {
      // The right crank points down at zero, opposite the left crank.
      const displacement_t arm = crank_end - bracket;
      const displacement_t offset = displacement (
        x_of (arm) + outboard,
        y_of (arm) * libm::cos (crank) - z_of (arm) * libm::sin (crank),
        y_of (arm) * libm::sin (crank) + z_of (arm) * libm::cos (crank));
      return bracket + (side < 0 ? -offset : offset);
    }

    static degrees_t boost_nozzle_angle (const VehiclePose& vehicle) {
      // The exhaust points opposite the force: backward when boosting
      // forward, straight down at neutral drive, and forward in reverse.
      return 90.0f * u::deg + quantity_cast<isq::angular_measure> (
                                60.0f * u::deg * vehicle.boost_drive);
    }

    // -- baked bike assemblies ------------------------------------------
    //
    // The bike is modelled in models/bike.blend as rigid assemblies, each
    // exported in its own frame (game/bike_model.*), recorded once into
    // retained meshes, and replayed with a model matrix. The swingarm
    // swings, the shock's halves turn to stay aimed at each other, and
    // the sliders telescope along the fork tubes. Only the spring scales.
    namespace {
      struct BikeMeshes {
        render::MeshPtr helmet;
        render::MeshPtr front_wheel;
        render::MeshPtr rear_wheel;
        render::MeshPtr front_wheel_far {};
        render::MeshPtr rear_wheel_far {};
        render::MeshPtr chassis;  // rigid frame cluster in bike space
        render::MeshPtr steering; // clamp cluster about the steering head
        render::MeshPtr sliders;  // fork lowers about the front axle
        render::MeshPtr swingarm; // about its pivot
        render::MeshPtr shock_body;
        render::MeshPtr shock_shaft;
        render::MeshPtr spring;
        render::MeshPtr nozzle; // one jump-jet bell along +z
      };

      const BikeMeshes& bike_meshes (render::Renderer& r) {
        return model_mesh::styled_cache<BikeMeshes> (
          r,
          model_mesh::active_vehicle_style (),
          [&r] (const VehiclePaint* style) {
            BikeMeshes b;
            b.helmet = model_mesh::bake_body (r, bike_model::helmet, style);
            b.front_wheel =
              model_mesh::bake_wheel (r, bike_model::front_wheel, style);
            b.rear_wheel =
              model_mesh::bake_wheel (r, bike_model::rear_wheel, style);
            b.front_wheel_far =
              model_mesh::bake_wheel (r, bike_model::front_wheel_far, style);
            b.rear_wheel_far =
              model_mesh::bake_wheel (r, bike_model::rear_wheel_far, style);
            b.spring = model_mesh::bake (r, bike_model::spring);
            b.chassis = model_mesh::bake_body (r, bike_model::chassis, style);
            b.sliders =
              model_mesh::bake_body (r, bike_model::fork_sliders, style);
            b.swingarm = model_mesh::bake (r, bike_model::swingarm);
            b.shock_body = model_mesh::bake (r, bike_model::shock_body);
            b.shock_shaft = model_mesh::bake (r, bike_model::shock_shaft);
            b.nozzle = model_mesh::bake (r, bike_model::nozzle);

            // The headlamp and its glow both follow the fork.
            b.steering = model_mesh::bake_body (r, bike_model::steering, style);
            return b;
          });
      }

      // Both K5 levels keep the MX hardpoints and the numbered livery.
      // Scale alone must never change a garage bike into the miniature.
      const BikeMeshes& miniature_meshes (render::Renderer& r, bool far) {
        namespace m = k5_bike_model;
        static constexpr int keys[2] {};
        return r.cached_resource<BikeMeshes> (
          &keys[far], [far] (render::Renderer& renderer) {
            const auto bake = [&] (const model_mesh::Mesh& mesh) {
              return model_mesh::bake (renderer, mesh);
            };
            return BikeMeshes {
              .helmet = bake (m::helmet),
              .front_wheel = bake (far ? m::front_wheel_far : m::front_wheel),
              .rear_wheel = bake (far ? m::rear_wheel_far : m::rear_wheel),
              .chassis = bake (far ? m::chassis_far : m::chassis),
              .steering = bake (far ? m::steering_far : m::steering),
              .sliders = bake (m::fork_sliders),
              .swingarm = bake (far ? m::swingarm_far : m::swingarm),
              .shock_body = bake (m::shock_body),
              .shock_shaft = bake (m::shock_shaft),
              .spring = bake (m::spring),
              .nozzle = bake (m::nozzle),
            };
          });
      }

      // -- baked flame cones --------------------------------------------
      //
      // Each additive layer is a unit cone (base radius 1 at z=0, apex
      // at z=1) with its color and glow state baked in; per frame only
      // the model matrix changes, stretching the cone with thrust and
      // engine flicker.  Unlit, so the non-uniform scale needs no
      // normal correction.
      struct FlameMeshes {
        render::MeshPtr lick_outer; // exhaust flame, warm sheath
        render::MeshPtr lick_core;  // exhaust flame, pale core
      };

      render::MeshPtr record_flame_cone (render::Renderer& r,
                                         int slices,
                                         int stacks,
                                         DisplayColor colour,
                                         proportion_t opacity) {
        render::DrawList dl;
        render::DrawState glow;
        glow.blend = true;
        glow.additive = true;
        glow.depth_write = false;
        dl.state (glow);
        dl.lit (false);
        dl.color (colour, opacity);
        dl.cone (1.0f * u::m, 1.0f * u::m, slices, stacks);
        return r.create_mesh (dl);
      }

      const FlameMeshes& flame_meshes (render::Renderer& r) {
        static constexpr int flame_meshes_key = 0;
        return r.cached_resource<FlameMeshes> (
          &flame_meshes_key, [] (render::Renderer& renderer) {
            FlameMeshes f;
            f.lick_outer = record_flame_cone (renderer,
                                              8,
                                              2,
                                              DisplayColor (1.0f, 0.45f, 0.08f),
                                              0.55f * proportion[one]);
            f.lick_core = record_flame_cone (renderer,
                                             8,
                                             2,
                                             DisplayColor (1.0f, 0.85f, 0.45f),
                                             0.75f * proportion[one]);
            return f;
          });
      }

      // The bike's frame about its axle midpoint. The map position stays
      // separate so the forks and helmet never round to map coordinates.
      Mat4 vehicle_frame (const VehiclePose& vehicle) {
        const direction_t fwd = unit_direction (
          normalized (direction_value (vehicle.render_orientation)));
        const direction_t right = unit_direction (normalized (cross (
          direction_value (vehicle.render_normal), direction_value (fwd))));
        const direction_t up = unit_direction (
          cross (direction_value (fwd), direction_value (right)));

        // Follow the smoothed surface frame on the ground and the velocity
        // arc in flight; lean into the corner. The bike is modelled at
        // life size about the point midway between its axles.
        return Mat4::basis (direction_value (right),
                            direction_value (up),
                            direction_value (fwd)) *
               Mat4::rotation (vehicle.lean, Vec3 (0, 0, 1)) *
               Mat4::scaling (Vec3 (1, 1, 1) *
                              vehicle.scale.numerical_value_in (one));
      }
    }

    Mat4 bike_steering_rotation (radians_t fork) {
      return vehicle_transforms::steering_rotation (fork);
    }

    std::array<position_t, 4> bike_lift_points (const VehiclePose& bike) {
      const auto frame = Mat4::translation (position_value (bike.position)) *
                         vehicle_frame (bike);
      const auto steering =
        vehicle_transforms::steering_frame (frame, bike.fork);
      const auto& head = bike_model::steering_head;
      return {
        position (steering.transform_point (bike_model::clamp_left - head)),
        position (steering.transform_point (bike_model::clamp_right - head)),
        position (frame.transform_point (bike_model::grab_left)),
        position (frame.transform_point (bike_model::grab_right))
      };
    }

    std::array<ClothCollider, 8> motocross_obstacles (const VehiclePose& bike) {
      namespace m = bike_model;
      const auto frame = vehicle_frame (bike);
      const auto capsule =
        [&] (displacement_t a, displacement_t b, meters_t radius) {
          return ClothCollider {
            position (frame.transform_point (displacement_value (a))),
            position (frame.transform_point (displacement_value (b))),
            radius * bike.scale.numerical_value_in (one)
          };
        };
      const auto yz = [] (meters_t y, meters_t z = {}) {
        return displacement (meters_t {}, y, z);
      };
      // Fit the tapered ribs, rear cowl and tank of tools/figure/bike.py.
      // The tops of the first two capsules meet the foam and grab strap.
      const auto seat = displacement (m::saddle) - yz (.113f * u::m);
      const auto rear =
        displacement ((m::grab_left + m::grab_right) * .5f) - yz (.066f * u::m);
      const auto axle =
        vehicle_transforms::rear_suspension (bike.rear_wheel_drop).axle;
      const auto crown = axle + yz (.222f * u::m);
      const auto back = axle + yz (.158f * u::m, -.158f * u::m);
      const auto tank =
        displacement (m::steering_head) - yz (.026f * u::m, .12f * u::m);
      return {
        capsule (seat, rear, .119f * u::m),
        capsule (rear, yz (.535f * u::m, -.845f * u::m), .101f * u::m),
        capsule (seat, tank, .14f * u::m),
        capsule (displacement (m::shock_top),
                 displacement (m::shock_bottom),
                 .134f * u::m),
        capsule (displacement (m::muffler_inlet),
                 displacement (m::muffler_tip),
                 .066f * u::m),
        // The narrow edge of the rolling tyre needs a curved surface.
        // A sphere the wheel's diameter pushes the hem past both boots.
        capsule (axle + yz (.14f * u::m, .17f * u::m), crown, .081f * u::m),
        capsule (crown, back, .081f * u::m),
        capsule (back, axle + yz (-.021f * u::m, -.221f * u::m), .081f * u::m)
      };
    }

    // The tyres ask for an immediate brace. A winded or startled rider
    // can still be guarding after they straighten up. Leave the last
    // fraction of travel to the balance controls in either case.
    static proportion_t riding_brace (const VehiclePose& bike) {
      const auto room = 1.f * proportion[one] - bike.rider_tension;
      return bike.rider_tension +
             room * (.66f * bike.body.tension.numerical_value_in (one));
    }

    void hold_cycle_bars (HoldPose& h,
                          const VehiclePose& bike,
                          const position_t (&grip)[2]) {
      h.body = bike.body;
      if (!h.body.active) {
        hold_handlebars (h, grip);
        return;
      }

      // The bike rocks under the rider as the weight changes foot.
      // Drive this from the crank, not throttle, so coasting holds
      // that balance. Keep the sole and instep in the pedal frame.
      const auto brace = riding_brace (bike).numerical_value_in (one);
      const auto tired = h.body.fatigue.numerical_value_in (one);
      const auto breath = scalar_value (breathing_wave (h.body, {}));
      const auto& ahead = direction_value (h.facing);
      const auto& up = direction_value (h.instep);
      const auto side = cross (up, ahead);
      const auto stroke = libm::sin (bike.crank);
      const auto turn =
        std::tanh (1.7f * radians_value (bike.fork) + 1.3f * side[1]);
      const auto rock = (.021f + .035f * tired) * stroke;
      h.up = unit_direction (normalized (up + side * (.24f * side[1] + rock)));
      h.head_up = normalized (up + side * (.61f * side[1] + .30f * rock));
      h.gaze =
        normalized (h.gaze - side * (.36f * turn) -
                    up * (.064f * brace + .075f * tired - .016f * breath));
      hold_handlebars (h, grip);
      // The hardtail already asks for a long reach over its top tube.
      // Fold from that solved angle, not a fixed extra racing pose.
      const auto room = std::max (radians_t {}, 1.31f * u::rad - h.lean);
      h.lean += std::min (room, .61f * u::rad) *
                (.24f * brace + .15f * tired - .035f * breath +
                 .018f * (1.f - stroke * stroke));
      for (int i = 0; i < 2; ++i) {
        const auto outside = i ? turn : -turn;
        h.elbow_pole[i] += up * (.26f * outside - .39f * brace - .12f * tired);
      }
    }

    namespace {
      // Lean over the bars and rise on the pegs as the suspension
      // unloads. In a wheelie the rider slides back on the saddle and
      // hangs from the bars on straight arms, eyes on the way ahead.
      AvatarSkeleton pose_rider (const VehiclePose& vehicle,
                                 const Mat4& frame,
                                 const Mat4& steering,
                                 seconds_t time,
                                 bool miniature = false) {
        // The rider's measures: the pelvis above the saddle (less when
        // leaning back) and behind it as far as the lean goes, the eyes
        // below the level and, in a wheelie, below the way ahead, the
        // trunk's rear limit and the ankle above and behind the peg.
        constexpr meters_t seat_rise = 0.1f * u::m;
        constexpr meters_t seat_drop_back = 0.04f * u::m;
        constexpr meters_t seat_slide = 0.2f * u::m;
        constexpr radians_t gaze_down = 0.095f * u::rad;
        constexpr radians_t ahead_down = 0.15f * u::rad;
        constexpr radians_t lean_back_most = -0.5f * u::rad;
        constexpr meters_t ankle_rise = 0.085f * u::m;
        constexpr meters_t ankle_back = 0.03f * u::m;

        const direction_t up =
          unit_direction (normalized (frame.transform_vector (Vec3 (0, 1, 0))));
        const direction_t facing =
          unit_direction (normalized (frame.transform_vector (Vec3 (0, 0, 1))));
        const direction_t right = unit_direction (
          normalized (cross (direction_value (up), direction_value (facing))));
        const Vec3& up_vec = direction_value (up);
        const Vec3& facing_vec = direction_value (facing);
        const Vec3& right_vec = direction_value (right);
        const auto& head = bike_model::steering_head;
        const position_t grip[2] = {
          position (steering.transform_point (bike_model::grip_left - head)),
          position (steering.transform_point (bike_model::grip_right - head))
        };
        const position_t peg[2] = {
          position (frame.transform_point (bike_model::peg_left)),
          position (frame.transform_point (bike_model::peg_right))
        };

        // In a wheelie the trunk keeps nearer the world's upright than the
        // bike's as the bike rears, the pelvis goes back off the saddle (or
        // forward, balancing), and the eyes stay on the way ahead.
        const control_signal_t back = std::clamp (vehicle.rider_lean,
                                                  -1.0f * control_signal[one],
                                                  1.0f * control_signal[one]);
        const control_signal_t back_only =
          std::max (back, 0.0f * control_signal[one]);
        const blend_weight_t posture =
          std::clamp (
            2.1f * std::abs (back.numerical_value_in (one)), 0.0f, 1.0f) *
          blend_weight[one];
        const radians_t rearing =
          std::clamp (
            std::asin (std::clamp (facing_vec[1], -1.0f, 1.0f)), 0.0f, 1.3f) *
          u::rad;
        // The pelvis only rolls back with a pull on the bars. During
        // a forward correction the arms need that space to fold.
        const radians_t rear =
          back_only.numerical_value_in (one) * 0.85f * rearing;
        // The fork leads a turn, then the chassis banks even when the
        // bars are nearly straight at speed. In bike coordinates +X
        // points left, so a right turn lifts the +X grip. Keep some
        // weight on that outside peg and look through the bend.
        const auto planted = 1.f * blend_weight[one] - posture;
        const auto seated = planted.numerical_value_in (one);
        const auto bank = right_vec[1] * seated;
        const auto turn =
          seated *
          std::tanh (2.4f * radians_value (vehicle.fork) + 1.35f * bank);
        // Quiet the stray glance, never the look through the turn. Leave
        // the wheelie balance pose in charge as the rider leans back.
        constexpr radians_t tuck = .30f * u::rad;
        constexpr radians_t chin_drop = .14f * u::rad;
        const proportion_t guard = riding_brace (vehicle) * seated;
        const auto tired =
          vehicle.body.fatigue.numerical_value_in (one) * seated;
        const auto breath = scalar_value (breathing_wave (vehicle.body, time)) *
                            (1.f - .75f * guard.numerical_value_in (one));
        const auto glance = libm::sin (time * (.91f * u::rad / u::s)) *
                            libm::cos (time * (.42f * u::rad / u::s)) *
                            (1.f - guard.numerical_value_in (one));
        const auto twist = .28f * turn * u::rad;
        const auto upright = normalized (up_vec + right_vec * (.34f * bank));
        const auto across = cross (upright, facing_vec);
        // Nose-up brings the fork towards world up. Counter-rotate
        // the hips towards that fork, leaving enough reach at vertical.
        const auto forward =
          facing_vec * libm::cos (rear) - upright * libm::sin (rear);
        HoldPose hold;
        hold.body = vehicle.body;
        hold.facing = unit_direction (forward * libm::cos (twist) -
                                      across * libm::sin (twist));
        hold.up = unit_direction (upright * libm::cos (rear) +
                                  facing_vec * libm::sin (rear));

        // Unweight the saddle as both wheels extend over a crest. The
        // arms fold into a landing. Follow the springs rather than the
        // instantaneous jet switch, which jumps the whole skeleton.
        const meters_t travel =
          (vehicle.front_wheel_drop + vehicle.rear_wheel_drop) * 0.5f;
        const auto ease = [] (magnitude_t fraction) {
          const auto x = std::clamp (scalar_value (fraction), 0.0f, 1.0f);
          return x * x * (3.0f - 2.0f * x) * blend_weight[one];
        };
        const blend_weight_t light =
          ease ((travel - 0.004f * u::m) / (0.055f * u::m));
        const blend_weight_t impact = ease (-travel / (0.11f * u::m));
        const blend_weight_t lift = planted * light.numerical_value_in (one);
        // Move forward over the tank as the rear squats under power;
        // brace back on the pegs when the fork dives under braking.
        const meters_t brace =
          seated * std::clamp (.42f * (vehicle.rear_wheel_drop -
                                       vehicle.front_wheel_drop),
                               -.055f * u::m,
                               .055f * u::m);
        // The pocket bike is ridden standing. The hips stay above the
        // pegs while the bike pitches underneath, then fold on impact.
        const meters_t rise =
          miniature
            ? seat_rise +
                (.094f + .055f * light.numerical_value_in (one) -
                 .09f * vehicle.rider_tension.numerical_value_in (one)) *
                  u::m
            : seat_rise + meters_t (0.13f * u::m * lift) -
                meters_t (seat_drop_back * back_only);
        const auto slide = brace + meters_t (seat_slide * back) -
                           meters_t (.035f * u::m * lift) -
                           .031f * turn * turn * u::m;
        const auto shift = along (right, -.044f * turn * u::m);
        hold.pelvis = position (frame.transform_point (bike_model::saddle) +
                                displacement_value (shift) +
                                displacement_value (along (up, rise)) -
                                displacement_value (along (facing, slide)));
        const auto look = (.54f * turn + .071f * glance * seated) * u::rad;
        const auto dip = gaze_down +
                         (.023f * breath * seated + .076f * tired) * u::rad +
                         radians_t (chin_drop * guard);
        hold.head_up = normalized (up_vec + right_vec * (.71f * bank));
        const auto horizon = cross (hold.head_up, facing_vec);
        const auto target =
          facing_vec * libm::cos (look) - horizon * libm::sin (look);
        hold.gaze = target * libm::cos (dip) - hold.head_up * libm::sin (dip);
        // Pitch back down in the fork plane. Projecting the forward
        // axis onto the horizon flips the helmet at vertical.
        // Keep watching the road through the instant the rider
        // passes through neutral to catch the falling front wheel.
        const auto track =
          std::max (posture.numerical_value_in (one),
                    smoothstep (.24f, .82f, radians_value (rearing)));
        if (track > 0.f) {
          const auto pitch = rearing + ahead_down;
          const auto ahead =
            facing_vec * libm::cos (pitch) - up_vec * libm::sin (pitch);
          const auto crown =
            up_vec * libm::cos (pitch) + facing_vec * libm::sin (pitch);
          hold.gaze = normalized (hold.gaze + (ahead - hold.gaze) * track);
          hold.head_up =
            normalized (hold.head_up + (crown - hold.head_up) * track);
        }
        hold.sole = unit_direction (facing_vec);
        hold.instep = unit_direction (up_vec);

        const auto crouch =
          radians_t (tuck * guard) +
          ((.38f + .024f * breath) * seated + .13f * turn * turn +
           .090f * tired + .26f * lift.numerical_value_in (one) +
           .19f * seated * impact.numerical_value_in (one)) *
            u::rad;
        const auto lean =
          miniature
            ? .62f * u::rad + .76f * rearing +
                .30f * u::rad * vehicle.rider_tension.numerical_value_in (one)
            : crouch + lean_back_most * back_only.numerical_value_in (one);
        hold_handlebars (hold, grip, lean);
        for (int i = 0; i < 2; ++i) {
          const int side = i == 0 ? -1 : 1;
          // Lift the outside elbow, tuck the knee against the tank,
          // and open the inside leg. Hands and boots stay planted.
          const auto outside = turn * side;
          // Pull the elbows back as the chest folds. A downward
          // pole can pass through the arm axis near full steering lock.
          hold.elbow_pole[i] =
            right_vec * side +
            up_vec * (-.14f + .55f * outside -
                      .45f * guard.numerical_value_in (one) - .17f * tired) -
            facing_vec * (1.86f + 1.15f * guard.numerical_value_in (one));
          hold.ankle[i] =
            position (position_value (peg[i]) +
                      displacement_value (along (up, ankle_rise)) -
                      displacement_value (along (facing, ankle_back)));
          hold.knee_pole[i] =
            facing_vec + right_vec * (side * (.32f - .17f * outside));
        }
        auto rider = pose_holding (hold);
        rider.full_face_helmet = true;
        rider.pack_roll = -.046f * turn * u::rad;
        rider.pack_lift =
          (.003f * breath + .014f * impact.numerical_value_in (one)) * u::m;
        rider.strap_swing =
          (.045f + .08f * turn * turn + .17f * lift.numerical_value_in (one)) *
          u::rad;
        return rider;
      }
    }

    AvatarSkeleton motocross_rider (const VehiclePose& bike, seconds_t time) {
      const auto frame = vehicle_frame (bike);
      return pose_rider (bike,
                         frame,
                         vehicle_transforms::steering_frame (frame, bike.fork),
                         time);
    }

    void render_bike_helmet (render::Renderer& r,
                             const Mat4& helmet,
                             position_t origin,
                             uint64_t motion_base) {
      r.draw_mesh_at (
        *bike_meshes (r).helmet, { helmet, origin }, motion_base + 0x40);
    }

    namespace {
      // Sew two luminous chevrons around each guard. Work in the same
      // local frame as the posed limbs so the trim follows every trick.
      void night_rider (render::DrawList& dl,
                        const AvatarSkeleton& pose,
                        proportion_t boost,
                        seconds_t time,
                        bool helmet) {
        const auto burn = boost.numerical_value_in (one);
        const auto wave = time * 5.f * u::rad / u::s;
        dl.set_texture (nullptr);
        dl.state (render::DrawState ());
        dl.plain ();
        dl.lit (false);
        dl.fogged (true);
        dl.begin (render::Prim::Quads);
        const auto bands = [&] (position_t centre,
                                direction_t axis,
                                direction_t across,
                                meters_t radius,
                                meters_t depth,
                                radians_t delay) {
          const auto around = unit_direction (
            cross (direction_value (axis), direction_value (across)));
          const auto pulse =
            .9f + burn * (1.3f + .7f * libm::cos (wave - delay));
          for (int stripe = 0; stripe < 2; ++stripe) {
            if (stripe)
              dl.color (.66f * pulse, .18f * pulse, 1.45f * pulse);
            else
              dl.color (.06f * pulse, 1.44f * pulse, 1.19f * pulse);
            const auto vertex = [&] (int i, meters_t offset) {
              const auto angle = i * 6.2831853f * u::rad / 24.f;
              const auto x = libm::cos (angle);
              const auto y = libm::sin (angle);
              const auto chevron = .024f * u::m * (std::abs (x) - .5f);
              dl.vertex (
                centre +
                as_move (
                  along (across, radius * x) + along (around, depth * y) +
                  along (axis, chevron + stripe * .032f * u::m + offset)));
            };
            const meters_t width = (stripe ? .010f : .020f) * u::m;
            for (int i = 0; i < 24; ++i) {
              vertex (i, {});
              vertex (i + 1, {});
              vertex (i + 1, width);
              vertex (i, width);
            }
          }
        };
        const auto guard =
          [&] (position_t a, position_t b, meters_t radius, radians_t phase) {
            const auto axis = direction_of (b - a);
            const auto n = direction_value (axis);
            const auto ref =
              std::abs (n[1]) < .9f ? Vec3 (0, 1, 0) : Vec3 (0, 0, 1);
            bands (a + as_move ((b - a) * .53f),
                   axis,
                   unit_direction (normalized (cross (n, ref))),
                   radius,
                   radius,
                   phase);
          };
        for (int i = 0; i < 2; ++i) {
          guard (pose.shoulder[i], pose.elbow[i], .073f * u::m, 1.f * u::rad);
          guard (pose.elbow[i], pose.wrist[i], .055f * u::m, 2.f * u::rad);
          guard (pose.knee[i], pose.ankle[i], .071f * u::m, 3.f * u::rad);
        }
        if (helmet) {
          // The shell's origin is the neck pivot in tools/figure/bike.py.
          const auto frame = helmet_on_head (pose);
          bands (position (frame.transform_point (Vec3 (0, .097f, .016f))),
                 pose.head_up,
                 unit_direction (frame.transform_vector (Vec3 (1, 0, 0))),
                 .128f * u::m,
                 .143f * u::m,
                 {});
        }
        dl.end ();
        dl.lit (true);
      }
    }

    void render_vehicle (render::Renderer& r,
                         render::DrawList& dl,
                         const VehiclePose& vehicle,
                         bool ridden,
                         uint64_t motion_base,
                         Outfit outfit,
                         bool from_the_seat,
                         seconds_t time,
                         BikeVariant variant) {
      const BikeMeshes& bm =
        variant == BikeVariant::Standard
          ? bike_meshes (r)
          : miniature_meshes (r, variant == BikeVariant::MiniatureFar);
      const Mat4 frame = vehicle_frame (vehicle);
      const auto parts =
        vehicle_transforms::bike_frames (frame,
                                         vehicle.fork,
                                         vehicle.wheel_spin,
                                         vehicle.front_wheel_drop,
                                         vehicle.rear_wheel_drop);
      if (ridden) {
        const auto rider = pose_rider (vehicle,
                                       frame,
                                       parts.steering,
                                       time,
                                       variant != BikeVariant::Standard);
        const auto obstacles = motocross_obstacles (vehicle);
        const figure::ScopedSeat seat (obstacles);
        dl.push ();
        dl.translate (vehicle.position);
        figure::draw (dl, rider, outfit);
        night_rider (dl, rider, vehicle.boost_level, time, !from_the_seat);
        dl.pop ();
        if (!from_the_seat)
          r.draw_mesh_at (*bm.helmet,
                          { helmet_on_head (rider), vehicle.position },
                          motion_base + 0x40);
      }
      uint64_t motion_part = motion_base;
      const auto draw_part = [&] (const render::Mesh& mesh,
                                  const Mat4& transform) {
        r.draw_mesh_at (mesh, { transform, vehicle.position }, ++motion_part);
      };
      // The world draw list is anchored at the eye. Merge the tread when
      // a block's height falls below a scene pixel, including scaled bikes.
      constexpr meters_t tread = .013f * u::m;
      const auto reach = tread * vehicle.scale.numerical_value_in (one) *
                         r.scene_focal_pixels ();
      const bool far = variant == BikeVariant::Standard &&
                       reach > meters_t {} &&
                       (vehicle.position - dl.origin ()).magnitude () > reach;
      draw_part (*bm.swingarm, parts.swingarm);
      draw_part (*(far ? bm.rear_wheel_far : bm.rear_wheel), parts.rear_wheel);
      draw_part (*bm.shock_body, parts.shock_body);
      draw_part (*bm.shock_shaft, parts.shock_shaft);
      draw_part (*bm.spring, parts.spring);
      draw_part (*bm.chassis, frame);
      draw_part (*bm.steering, parts.steering);
      draw_part (*bm.sliders, parts.sliders);
      draw_part (*(far ? bm.front_wheel_far : bm.front_wheel),
                 parts.front_wheel);

      // Gimballed jump-jet nozzles under the frame.
      for (const displacement_t& nozzle :
           { displacement (bike_model::nozzle_left),
             displacement (bike_model::nozzle_right) })
        draw_part (*bm.nozzle,
                   vehicle_transforms::nozzle_frame (
                     frame, nozzle, boost_nozzle_angle (vehicle)));
    }

    namespace {
      // One soft additive sprite about `centre`, stretched `half_length`
      // along `axis` as the camera sees it and `half_width` across.
      void jet_sprite (render::DrawList& dl,
                       const position_t& camera,
                       const position_t& centre,
                       const direction_t& axis,
                       meters_t half_length,
                       meters_t half_width,
                       DisplayColor colour,
                       proportion_t opacity) {
        const direction_t view = direction_of (camera - centre);
        Vec3 across = cross (direction_value (axis), direction_value (view));
        if (length2 (across) < 1e-8f)
          across = cross (Vec3 (0, 1, 0), direction_value (view));
        const direction_t side = unit_direction (normalized (across));
        const direction_t up = unit_direction (
          cross (direction_value (view), direction_value (side)));
        // How nearly the camera looks down the jet.
        const proportion_t end_on =
          std::fabs (dot (direction_value (axis), direction_value (view))) *
          proportion[one];
        const meters_t along_view =
          half_length + meters_t ((half_width - half_length) * end_on * end_on);
        const displacement_t u = along (up, along_view),
                             v = along (side, half_width);
        dl.color (colour, opacity);
        dl.uv (0, 0);
        dl.vertex (centre - as_move (u) - as_move (v));
        dl.uv (1, 0);
        dl.vertex (centre - as_move (u) + as_move (v));
        dl.uv (1, 1);
        dl.vertex (centre + as_move (u) + as_move (v));
        dl.uv (0, 1);
        dl.vertex (centre + as_move (u) - as_move (v));
      }

      // Twin curtains of light. The wave travels out from each bell,
      // with a thin bright seam inside a much softer halo.
      void aurora_jet (render::DrawList& dl,
                       position_t camera,
                       position_t mouth,
                       direction_t axis,
                       direction_t side,
                       proportion_t power,
                       seconds_t time) {
        if (power < .04f * proportion[one])
          return;
        const auto lift = unit_direction (
          normalized (cross (direction_value (axis), direction_value (side))));
        const auto reach = meters_t (6.6f * u::m * power);
        const auto point = [&] (proportion_t t) {
          const auto f = t.numerical_value_in (one);
          const auto phase = 9.f * f * u::rad - time * 5.f * u::rad / u::s;
          const auto d = reach * f;
          return mouth +
                 as_move (along (axis, d) +
                          along (side, d * (.17f + .092f * libm::sin (phase))) +
                          along (lift, d * .076f * libm::cos (phase)));
        };
        constexpr int count = 36;
        auto a = mouth;
        for (int i = 1; i <= count; ++i) {
          const auto t = i * proportion[one] / float (count);
          const auto f = t.numerical_value_in (one);
          const auto b = point (t);
          const auto centre = a + as_move ((b - a) * .5f);
          const auto tangent = direction_of (b - a);
          const auto fade = power * (1.f - f) * std::min (1.f, 5.f * f);
          const auto violet = std::max (0.f, 2.f * f - 1.f);
          const DisplayColor colour (
            .09f + violet, 1.f - .84f * f, .46f + std::min (.54f, f));
          const auto span = (b - a).magnitude ();
          if ((camera - centre).magnitude () > .6f * u::m) {
            jet_sprite (dl,
                        camera,
                        centre,
                        tangent,
                        1.8f * span,
                        (.20f + .35f * f) * u::m,
                        colour,
                        .36f * fade);
            jet_sprite (dl,
                        camera,
                        centre,
                        tangent,
                        1.4f * span,
                        (.067f + .055f * f) * u::m,
                        colour,
                        fade);
          }
          a = b;
        }
      }

      void render_jets (render::Renderer& r,
                        const VehiclePose& vehicle,
                        const Mat4& frame,
                        const position_t& camera,
                        seconds_t time,
                        uint64_t motion_id) {
        // The jet's mouth, this far out along the nozzle's bell, and how
        // fast its flame flickers, wobbles, and its diamonds pulse.
        constexpr meters_t mouth_out = 0.08f * u::m;
        constexpr auto flicker_fast = 53.0f * u::rad / u::s;
        constexpr auto flicker_slow = 31.0f * u::rad / u::s;
        constexpr auto wobble_rate = 37.0f * u::rad / u::s;
        constexpr auto pulse_rate = 61.0f * u::rad / u::s;

        SpriteBatch batch (r, SpriteBatch::Kind::glow, vehicle.position);
        auto& dl = batch.list ();
        dl.translate (vehicle.position);

        const proportion_t k = vehicle.boost_level;
        for (const displacement_t& nozzle :
             { displacement (bike_model::nozzle_left),
               displacement (bike_model::nozzle_right) }) {
          const Mat4 jet = vehicle_transforms::nozzle_frame (
            frame, nozzle, boost_nozzle_angle (vehicle));
          const position_t mouth = position (
            jet.transform_point (Vec3 (0, 0, meters_value (mouth_out))));
          const direction_t axis =
            unit_direction (normalized (jet.transform_vector (Vec3 (0, 0, 1))));
          const auto outward = displacement_value (nozzle)[0] > 0 ? 1.f : -1.f;
          aurora_jet (dl,
                      camera,
                      mouth,
                      axis,
                      unit_direction (normalized (
                        jet.transform_vector (Vec3 (outward, 0, 0)))),
                      k,
                      time);
          // Each jet flickers on its own phase.
          const radians_t phase =
            displacement_value (nozzle)[0] > 0 ? 0.0f * u::rad : 2.1f * u::rad;
          const scale_factor_t flicker =
            (0.85f +
             0.15f * std::sin (radians_value (time * flicker_fast + phase)) *
               std::sin (radians_value (time * flicker_slow + 1.3f * phase))) *
            scale_factor[one];
          const meters_t length = (1.4f * u::m + meters_t (2.6f * u::m * k)) *
                                  flicker.numerical_value_in (one);

          // The heat round the mouth, and the white-hot throat.
          jet_sprite (dl,
                      camera,
                      mouth,
                      axis,
                      0.34f * u::m,
                      0.34f * u::m,
                      DisplayColor (0.12f, 1.f, .76f),
                      0.35f * k);
          jet_sprite (dl,
                      camera,
                      mouth + as_move (along (axis, 0.10f * u::m)),
                      axis,
                      0.20f * u::m,
                      0.11f * u::m,
                      DisplayColor (0.85f, 0.92f, 1.0f),
                      0.95f * k);

          // The body: blobs cooling and widening down the jet.
          constexpr int blobs = 7;
          for (int i = 0; i < blobs; ++i) {
            // How far down the jet, as a share of its length.
            const proportion_t t = (i + 0.5f) / blobs * proportion[one];
            const meters_t wobble =
              0.03f * u::m *
              std::sin (radians_value (time * wobble_rate +
                                       radians_t (5.0f * u::rad * t) + phase));
            const position_t centre =
              mouth + as_move (along (axis, meters_t (t * length))) +
              as_move (
                displacement (cross (direction_value (axis), Vec3 (0, 1, 0)) *
                              meters_value (meters_t (wobble * t))));
            const DisplayColor colour =
              t < 0.35f * proportion[one]   ? DisplayColor (.66f, 1.f, .88f)
              : t < 0.70f * proportion[one] ? DisplayColor (.08f, .98f, .69f)
                                            : DisplayColor (.12f, .53f, 1.f);
            const proportion_t fade = quantity_cast<proportion> (
              (1.0f * proportion[one] - t) * (1.0f * proportion[one] - t));
            jet_sprite (dl,
                        camera,
                        centre,
                        axis,
                        0.75f * length / blobs + 0.12f * u::m,
                        0.08f * u::m + meters_t (0.20f * u::m * t),
                        colour,
                        quantity_cast<proportion> (
                          (0.25f * proportion[one] + 0.55f * fade) * k));
          }

          // The core: narrow and near white, burning through the first
          // half, so the additive layers sum past what bloom picks up.
          constexpr int cores = 4;
          for (int i = 0; i < cores; ++i) {
            const proportion_t t = (i + 0.5f) / cores * 0.45f * proportion[one];
            jet_sprite (dl,
                        camera,
                        mouth + as_move (along (axis, meters_t (t * length))),
                        axis,
                        0.16f * length / cores + 0.08f * u::m,
                        0.05f * u::m + meters_t (0.06f * u::m * t),
                        DisplayColor (1.0f, 0.95f, 0.80f),
                        quantity_cast<proportion> (
                          (0.85f * proportion[one] - 0.8f * t) * k));
          }

          // Shock diamonds: knots that pulse where the jet re-compresses.
          for (int i = 0; i < 3; ++i) {
            const proportion_t t =
              0.16f * proportion[one] + 0.15f * proportion[one] * i;
            const proportion_t pulse =
              (0.65f +
               0.35f * std::sin (radians_value (time * pulse_rate +
                                                2.4f * u::rad * i + phase))) *
              proportion[one];
            jet_sprite (
              dl,
              camera,
              mouth + as_move (along (axis, meters_t (t * length))),
              axis,
              0.10f * u::m,
              0.075f * u::m - 0.012f * u::m * i,
              DisplayColor (1.0f, 0.96f, 0.86f),
              quantity_cast<proportion> (
                (0.9f * proportion[one] - 0.2f * proportion[one] * i) * pulse *
                k));
          }
        }
        batch.draw (motion_id);
      }
    }

    // The additive exhaust lick and jump-jet plumes, replayed as baked
    // unit cones under breathing scale matrices.  Called after the
    // world draw list plays so the glow blends over the solids, the
    // same reason the star halos draw last.
    void render_vehicle_flames (render::Renderer& r,
                                const VehiclePose& vehicle,
                                const position_t& camera,
                                seconds_t time,
                                uint64_t motion_base) {
      // How fast the exhaust's lick breathes, and how wide its layers are.
      constexpr auto lick_fast = 47.0f * u::rad / u::s;
      constexpr auto lick_slow = 31.0f * u::rad / u::s;
      constexpr meters_t outer_radius = 0.040f * u::m;
      constexpr meters_t core_radius = 0.019f * u::m;

      const control_signal_t thrust = abs (vehicle.thrust);
      const bool exhaust = thrust > 0.1f * control_signal[one];
      const bool boosting = vehicle.boost_level > 0.001f * proportion[one];
      if (!exhaust && !boosting)
        return;

      const FlameMeshes& fm = flame_meshes (r);
      const Mat4 frame = vehicle_frame (vehicle);
      uint64_t motion_part = motion_base + 0x100;
      const auto draw_part = [&] (const render::Mesh& mesh,
                                  const Mat4& transform) {
        r.draw_mesh_at (mesh, { transform, vehicle.position }, ++motion_part);
      };
      // A unit flame cone stretched to a radius and a length.
      const auto cone_of = [] (meters_t radius, meters_t length) {
        return Mat4::scaling (Vec3 (
          meters_value (radius), meters_value (radius), meters_value (length)));
      };

      // Exhaust flame licking out of the muffler under load: an
      // additive two-layer lick with a pale core.
      if (exhaust) {
        const scale_factor_t lick =
          (0.85f +
           0.15f * std::sin (radians_value (
                     time * lick_fast +
                     std::sin (radians_value (time * lick_slow)) * u::rad))) *
          scale_factor[one];
        const Mat4 muffler =
          frame * Mat4::translation (bike_model::muffler_tip) *
          vehicle_transforms::turn_about_x (
            displacement (Vec3 (0, 0, 1)),
            displacement (bike_model::muffler_tip - bike_model::muffler_inlet));
        draw_part (
          *fm.lick_outer,
          muffler * cone_of (outer_radius,
                             (0.16f * u::m + meters_t (0.30f * u::m * thrust)) *
                               lick.numerical_value_in (one)));
        draw_part (
          *fm.lick_core,
          muffler * cone_of (core_radius,
                             (0.22f * u::m + meters_t (0.36f * u::m * thrust)) *
                               lick.numerical_value_in (one)));
      }

      // Live jump-jet output, built fresh each frame from soft sprites that
      // face the camera: a white-hot throat, then overlapping blobs
      // stretched along the jet that cool from yellow through orange to a
      // fading red tail, with shock diamonds -- bright knots standing in
      // the exhaust -- pulsing down its first half and a heat glow round
      // each nozzle's mouth. Seen end-on, the stretched blobs round out, so
      // the jet never shows an edge.
      if (boosting) {
        const auto eye = position (position_value (camera) -
                                   position_value (vehicle.position));
        render_jets (r, vehicle, frame, eye, time, motion_part);
      }
    }
  }
}
