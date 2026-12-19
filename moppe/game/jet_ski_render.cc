#include <moppe/game/jet_ski_model.hh>
#include <moppe/game/jet_ski_render.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/shared/avatar.hh>
#include <moppe/shared/figure.hh>
#include <moppe/shared/model_mesh.hh>

#include <cmath>

namespace moppe::game {
  namespace {
    // The engine is a unity build; the other machines' drawing has
    // helpers of the same names.
    namespace jet_ski_drawing {
      struct JetSkiMeshes {
        render::MeshPtr hull;
        render::MeshPtr bars;
        render::MeshPtr nozzle;
      };

      const JetSkiMeshes& jet_ski_meshes (render::Renderer& r) {
        return model_mesh::styled_cache<JetSkiMeshes> (
          r,
          model_mesh::active_vehicle_style (),
          [&r] (const VehiclePaint* style) {
            return JetSkiMeshes {
              .hull = model_mesh::bake_body (r, jet_ski_model::hull, style),
              .bars = model_mesh::bake (r, jet_ski_model::bars),
              .nozzle = model_mesh::bake (r, jet_ski_model::nozzle),
            };
          });
      }

      // The bars turn about the column, which leans back toward the
      // rider, a little further than the nozzle swings: to the right
      // for a turn to the right.
      Mat4 bars_frame (const JetSkiPose& ski, const Mat4& frame) {
        const displacement_t column = displacement (jet_ski_model::column);
        const displacement_t column_top =
          displacement (jet_ski_model::column_top);
        const direction_t axis = direction_of (column_top - column);
        return frame * Mat4::translation (displacement_value (column)) *
               Mat4::rotation (-1.3f * ski.steer, direction_value (axis));
      }

      // The rider astride the saddle, a hand on each grip and a foot in
      // each well, their trunk forward over the cowl and leant further
      // into the turn than the hull banks.
      AvatarSkeleton pose_jet_ski_rider (const JetSkiPose& ski,
                                         const Mat4& frame,
                                         const Mat4& bars) {
        const direction_t hull_up =
          unit_direction (normalized (frame.transform_vector (Vec3 (0, 1, 0))));
        const direction_t facing =
          unit_direction (normalized (frame.transform_vector (Vec3 (0, 0, 1))));
        const direction_t hull_left = unit_direction (normalized (
          cross (direction_value (hull_up), direction_value (facing))));
        // Leaning to the right carries the head to starboard.
        const radians_t lean = 0.6f * ski.lean;
        const direction_t up = unit_direction (
          normalized (direction_value (hull_up) * libm::cos (lean) -
                      direction_value (hull_left) * libm::sin (lean)));
        const direction_t left = unit_direction (
          normalized (cross (direction_value (up), direction_value (facing))));
        const displacement_t foot[2] = {
          displacement (jet_ski_model::foot_right),
          displacement (jet_ski_model::foot_left),
        };
        const displacement_t grip[2] = {
          displacement (jet_ski_model::grip_right),
          displacement (jet_ski_model::grip_left),
        };
        const displacement_t column = displacement (jet_ski_model::column);
        const displacement_t seat = displacement (jet_ski_model::seat);

        HoldPose hold;
        hold.body = ski.body;
        hold.facing = facing;
        hold.up = up;
        hold.pelvis =
          position (frame.transform_point (displacement_value (seat))) +
          quantity_cast<isq::position_vector> (along (hull_up, 0.09f * u::m));
        const position_t grips[2] = {
          position (
            bars.transform_point (displacement_value (grip[0] - column))),
          position (
            bars.transform_point (displacement_value (grip[1] - column)))
        };
        hold_handlebars (hold, grips, 0.40f * u::rad);
        // Looking where the turn goes.
        hold.gaze = normalized (
          direction_value (facing) + direction_value (hull_up) * 0.04f -
          direction_value (hull_left) * radians_value (0.6f * ski.steer));
        hold.head_up = direction_value (hull_up);
        hold.sole = facing;
        hold.instep = hull_up;
        for (int i = 0; i < 2; ++i) {
          const scale_factor_t side =
            (i == 0 ? -1.0f : 1.0f) * scale_factor[one];
          hold.elbow_pole[i] =
            direction_value (left) * side.numerical_value_in (one) -
            direction_value (up) * 0.5f - direction_value (facing) * 0.2f;
          hold.ankle[i] =
            position (frame.transform_point (displacement_value (foot[i]))) +
            quantity_cast<isq::position_vector> (
              along (hull_up, 0.085f * u::m));
          hold.knee_pole[i] =
            direction_value (up) + direction_value (facing) * 0.7f +
            direction_value (left) * (side.numerical_value_in (one) * 0.55f);
        }
        return pose_holding (hold);
      }

      // Riding pillion (MachineKind::passenger_seat) on the saddle's
      // back half: astride it behind the rider, feet in the wells
      // further aft, and hands at the rider's waist.
      AvatarSkeleton pose_jet_ski_pillion (const JetSkiPose& ski,
                                           const Mat4& frame,
                                           const BodyPose& vitals) {
        const direction_t hull_up =
          unit_direction (normalized (frame.transform_vector (Vec3 (0, 1, 0))));
        const direction_t facing =
          unit_direction (normalized (frame.transform_vector (Vec3 (0, 0, 1))));
        const direction_t hull_left = unit_direction (normalized (
          cross (direction_value (hull_up), direction_value (facing))));
        const radians_t lean = 0.5f * ski.lean;
        const direction_t up = unit_direction (
          normalized (direction_value (hull_up) * libm::cos (lean) -
                      direction_value (hull_left) * libm::sin (lean)));
        const direction_t left = unit_direction (
          normalized (cross (direction_value (up), direction_value (facing))));
        // How far aft of the rider, in the model's frame.
        const displacement_t behind = displacement (Vec3 (0.0f, 0.03f, -0.5f));
        const displacement_t seat = displacement (jet_ski_model::seat);
        const displacement_t foot[2] = {
          displacement (jet_ski_model::foot_right) + behind,
          displacement (jet_ski_model::foot_left) + behind,
        };

        HoldPose hold;
        hold.body = vitals;
        hold.facing = facing;
        hold.up = up;
        hold.pelvis =
          position (
            frame.transform_point (displacement_value (seat + behind))) +
          quantity_cast<isq::position_vector> (along (hull_up, 0.09f * u::m));
        hold.lean = 0.25f * u::rad;
        hold.gaze = normalized (direction_value (facing) +
                                direction_value (hull_up) * 0.08f);
        hold.head_up = direction_value (hull_up);
        hold.sole = facing;
        hold.instep = hull_up;
        for (int i = 0; i < 2; ++i) {
          const scale_factor_t side =
            (i == 0 ? -1.0f : 1.0f) * scale_factor[one];
          const displacement_t hand_offset =
            displacement ((side.numerical_value_in (one) * 0.17f) * u::m,
                          0.30f * u::m,
                          -0.05f * u::m);
          hold.wrist[i] = position (
            frame.transform_point (displacement_value (seat + hand_offset)));
          hold.elbow_pole[i] =
            direction_value (left) * side.numerical_value_in (one) -
            direction_value (up) * 0.5f;
          hold.ankle[i] =
            position (frame.transform_point (displacement_value (foot[i]))) +
            quantity_cast<isq::position_vector> (
              along (hull_up, 0.085f * u::m));
          hold.knee_pole[i] =
            direction_value (up) + direction_value (facing) * 0.7f +
            direction_value (left) * (side.numerical_value_in (one) * 0.55f);
        }
        return pose_holding (hold);
      }
    }
  }
  using namespace jet_ski_drawing;

  void render_jet_ski (render::Renderer& r,
                       render::DrawList& dl,
                       const JetSkiPose& ski,
                       std::optional<Outfit> rider,
                       uint64_t motion_base,
                       std::optional<Outfit> pillion,
                       const AvatarCustomization* pillion_avatar,
                       bool pillion_headless,
                       const BodyPose& vitals) {
    const JetSkiMeshes& meshes = jet_ski_meshes (r);
    const Mat4 frame =
      model_mesh::body_frame (ski.position, ski.forward, ski.up);
    const Mat4 bars = bars_frame (ski, frame);
    if (rider) {
      auto k = pose_jet_ski_rider (ski, frame, bars);
      k.wearing_pack = !pillion;
      figure::draw (dl, k, *rider);
    }
    if (pillion) {
      const figure::ScopedAvatar pillion_guard (pillion_avatar);
      const figure::ScopedHeadless pillion_head (pillion_headless);
      figure::draw (dl, pose_jet_ski_pillion (ski, frame, vitals), *pillion);
    }

    r.draw_mesh (*meshes.hull, frame, motion_base + 1);
    r.draw_mesh (*meshes.bars, bars, motion_base + 2);
    // The nozzle swings about its pivot's up: its mouth to starboard to
    // turn the bow to the right.
    const displacement_t jet = displacement (jet_ski_model::jet);
    r.draw_mesh (*meshes.nozzle,
                 frame * Mat4::translation (displacement_value (jet)) *
                   Mat4::rotation (ski.steer, Vec3 (0, 1, 0)),
                 motion_base + 3);
  }
}
