#include <moppe/game/helicopter_model.hh>
#include <moppe/game/helicopter_render.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/shared/avatar.hh>
#include <moppe/shared/figure.hh>
#include <moppe/shared/model_mesh.hh>

#include <cmath>

namespace moppe::game {
  namespace {
    struct HelicopterMeshes {
      render::MeshPtr body;
      render::MeshPtr main_rotor;
      render::MeshPtr tail_rotor;
      render::MeshPtr cyclic;
      render::MeshPtr horizon;
      render::MeshPtr compass;
    };

    const HelicopterMeshes& helicopter_meshes (render::Renderer& r) {
      return model_mesh::styled_cache<HelicopterMeshes> (
        r,
        model_mesh::active_vehicle_style (),
        [&r] (const VehiclePaint* style) {
          HelicopterMeshes m;
          m.body = model_mesh::bake_body (r, helicopter_model::body, style);
          m.main_rotor = model_mesh::bake (r, helicopter_model::main_rotor);
          m.tail_rotor = model_mesh::bake (r, helicopter_model::tail_rotor);
          m.cyclic = model_mesh::bake (r, helicopter_model::cyclic);
          m.horizon = model_mesh::bake (r, helicopter_model::horizon);
          m.compass = model_mesh::bake (r, helicopter_model::compass);
          return m;
        });
    }

    // Express gravity in the aircraft's frame. Both the instrument and
    // the stick use this bank and pitch, available on remote players too.
    struct Attitude {
      direction_t left;
      direction_t up;
      direction_t ahead;

      Mat4 cyclic () const {
        // A modest throw towards the low side of the aircraft. Its grip
        // and the pilot's hand below use this very same transform.
        const radians_t pitch = -0.24f * direction_value (ahead)[1] * u::rad;
        const radians_t roll = 0.21f * direction_value (left)[1] * u::rad;
        return Mat4::translation (helicopter_model::stick_pivot) *
               Mat4::rotation (roll, Vec3 (0, 0, 1)) *
               Mat4::rotation (pitch, Vec3 (1, 0, 0));
      }

      static direction_t panel_up () {
        return direction_of (
          displacement (helicopter_model::panel_up - helicopter_model::gyro));
      }

      Mat4 compass () const {
        namespace m = helicopter_model;
        // The map's north is -Z. Turning east puts north on the
        // pilot's left, positive X in the aircraft.
        const auto& f = direction_value (ahead);
        const radians_t bearing = std::atan2 (f[0], -f[2]) * u::rad;
        const direction_t normal = unit_direction (
          cross (direction_value (panel_up ()), Vec3 (1, 0, 0)));
        return Mat4::translation (m::compass_pin) *
               Mat4::rotation (bearing, direction_value (normal));
      }

      Mat4 horizon () const {
        namespace m = helicopter_model;
        const auto high = direction_value (panel_up ());
        const direction_t port = unit_direction (Vec3 (1, 0, 0));
        const auto& p = direction_value (port);
        const Mat4 panel = Mat4::basis (p, high, cross (p, high), m::gyro);
        // The visible hemisphere faces -z. Raising the nose should bring
        // sky down the face, so mirror the forward component of world up.
        const direction_t vertical =
          unit_direction (Vec3 (direction_value (left)[1],
                                direction_value (up)[1],
                                -direction_value (ahead)[1]));
        const auto& y = direction_value (vertical);
        const auto edge = cross (y, Vec3 (0, 0, 1));
        const direction_t horizontal =
          length2 (edge) < 1e-8f ? port : unit_direction (normalized (edge));
        const auto& x = direction_value (horizontal);
        return panel * Mat4::basis (x, y, cross (x, y), Vec3 ());
      }
    };

    AvatarSkeleton crew_member (const Attitude& axes,
                                const Mat4& basis,
                                const Mat4& stick,
                                bool pilot,
                                const BodyPose& vitals) {
      namespace m = helicopter_model;
      HoldPose hold;
      hold.body = vitals;
      hold.facing = axes.ahead;
      hold.up = axes.up;
      hold.wearing_pack = false;
      hold.lean = (pilot ? 0.068f : -0.09f) * u::rad;
      const auto& ahead = direction_value (axes.ahead);
      const auto& up = direction_value (axes.up);
      const auto& left = direction_value (axes.left);
      hold.head_up = up;
      hold.gaze = ahead - (pilot ? 0.115f : 0.032f) * up;
      const auto at = [&basis] (const displacement_t& p) {
        return position (basis.transform_point (displacement_value (p)));
      };
      const auto seat =
        displacement (pilot ? m::seat_pilot : m::seat_passenger);
      hold.pelvis =
        at (seat + displacement (0.f * u::m, 0.09f * u::m, 0.f * u::m));
      hold.sole = unit_direction (normalized (ahead + up * 0.40f));
      hold.instep = unit_direction (normalized (up - ahead * 0.40f));
      if (pilot) {
        const auto grip =
          displacement (stick.transform_point (m::stick_grip - m::stick_pivot));
        hold.grasp (0, at (grip), { axes.ahead, -axes.left });
        hold.grasp (
          1, at (displacement (m::collective_grip)), { axes.left, axes.up });
      }
      for (int i = 0; i < 2; ++i) {
        const auto side = i ? 1.f : -1.f;
        const auto pedal = pilot ? (i ? m::pilot_left : m::pilot_right)
                                 : (i ? m::crew_left : m::crew_right);
        foot_on_pedal (hold, i, at (displacement (pedal)), 0.f * u::rad);
        hold.knee_pole[i] = up + ahead * 0.42f + side * left * 0.38f;
        hold.elbow_pole[i] = left * side - up * 0.45f - ahead * 0.64f;
        if (!pilot) {
          hold.wrist[i] =
            at (seat + displacement (
                         side * 0.14f * u::m, 0.265f * u::m, 0.318f * u::m));
          hold.relax[i] = 0.72f * blend_weight[one];
        }
      }
      return pose_holding (hold);
    }
  }

  void render_helicopter (const FleetScene& scene,
                          const HelicopterPose& helicopter,
                          const Riders& who,
                          uint64_t motion_base) {
    auto& r = scene.r;
    const HelicopterMeshes& meshes = helicopter_meshes (r);
    const Mat4 frame = model_mesh::body_frame (
      helicopter.position, helicopter.forward, helicopter.up);
    // Take the orthonormal axes from the same frame as the airframe.
    const Attitude axes {
      unit_direction (frame.transform_vector (Vec3 (1, 0, 0))),
      unit_direction (frame.transform_vector (Vec3 (0, 1, 0))),
      unit_direction (frame.transform_vector (Vec3 (0, 0, 1)))
    };
    const Mat4 stick = axes.cyclic ();
    if (who.driver || who.passenger) {
      // Solve limbs near zero. Helicopters regularly fly tens of
      // kilometres from the origin, where finger-sized offsets get lost.
      const Mat4 basis =
        model_mesh::body_frame ({}, helicopter.forward, helicopter.up);
      auto& dl = scene.dl;
      dl.push ();
      dl.translate (helicopter.position);
      if (who.driver)
        figure::draw (dl,
                      crew_member (axes, basis, stick, true, helicopter.body),
                      *who.driver);
      if (who.passenger) {
        const figure::ScopedAvatar guard (who.passenger_avatar);
        const figure::ScopedHeadless camera (who.passenger_headless);
        figure::draw (
          dl,
          crew_member (axes, basis, stick, false, who.passenger_body),
          *who.passenger);
      }
      dl.pop ();
    }
    // The mast is the frame's up, the tail rotor's axle its left.
    const direction_t mast = unit_direction (Vec3 (0, 1, 0));
    const direction_t axle = unit_direction (Vec3 (1, 0, 0));
    const displacement_t rotor_hub = displacement (helicopter_model::rotor_hub);
    const displacement_t tail_hub = displacement (helicopter_model::tail_hub);
    r.draw_mesh (*meshes.cyclic, frame * stick, motion_base + 4);
    r.draw_mesh (*meshes.horizon, frame * axes.horizon (), motion_base + 5);
    r.draw_mesh (*meshes.compass, frame * axes.compass (), motion_base + 6);
    r.draw_mesh (*meshes.body, frame, motion_base + 1);
    r.draw_mesh (*meshes.main_rotor,
                 frame * Mat4::translation (displacement_value (rotor_hub)) *
                   Mat4::rotation (helicopter.rotor, direction_value (mast)),
                 motion_base + 2);
    r.draw_mesh (*meshes.tail_rotor,
                 frame * Mat4::translation (displacement_value (tail_hub)) *
                   Mat4::rotation (helicopter.tail, direction_value (axle)),
                 motion_base + 3);
  }
}
