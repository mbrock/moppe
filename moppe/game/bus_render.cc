#include <moppe/game/bus_render.hh>

#include <moppe/game/bus_model.hh>
#include <moppe/game/model_mesh.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/render/draw.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace moppe::game {
  namespace {
    namespace bus_render_parts {
      const direction_t up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));

      direction_t left_of (const direction_t& forward) {
        return unit_direction (Vec3 (
          direction_value (forward)[2], 0.0f, -direction_value (forward)[0]));
      }

      // A box of `size` (whole extents) about `centre`, in the frame
      // the list stands in.
      void box (render::DrawList& dl,
                const displacement_t& centre,
                const spatial_extent_t& size) {
        dl.push ();
        dl.translate (centre);
        dl.scale (extent_value (size));
        dl.cube (1.0f);
        dl.pop ();
      }

      // A stop: in the frame of its sign's foot (x along the road against
      // the buses' way, y up, z toward the road), a post with the yellow
      // plate and green H of a Swedish hållplats; and behind it, in the
      // shelter's own frame, a falu-red timber shelter with its open
      // front to the road, a bench inside, and a roof sloping back.
      void record_sign (render::DrawList& dl) {
        dl.color (0.55f, 0.56f, 0.57f);
        box (dl,
             displacement (Vec3 (0, 1.2f, 0)),
             spatial_extent_in_metres (Vec3 (0.07f, 2.6f, 0.07f)));
        dl.color (0.97f, 0.80f, 0.12f);
        box (dl,
             displacement (Vec3 (0, 2.25f, 0)),
             spatial_extent_in_metres (Vec3 (0.5f, 0.6f, 0.03f)));
        dl.color (0.06f, 0.42f, 0.22f);
        for (const int side : { 1, -1 }) {
          // The H on each face of the plate, standing just proud of it.
          const meters_t face = static_cast<float> (side) * 0.017f * u::m;
          box (dl,
               displacement (Vec3 (-0.12f, 2.25f, meters_value (face))),
               spatial_extent_in_metres (Vec3 (0.06f, 0.36f, 0.004f)));
          box (dl,
               displacement (Vec3 (0.12f, 2.25f, meters_value (face))),
               spatial_extent_in_metres (Vec3 (0.06f, 0.36f, 0.004f)));
          box (dl,
               displacement (Vec3 (0, 2.25f, meters_value (face))),
               spatial_extent_in_metres (Vec3 (0.24f, 0.06f, 0.004f)));
        }
      }

      constexpr meters_t shelter_half_width = 1.6f * u::m,
                         shelter_half_depth = 0.8f * u::m;

      void record_shelter (render::DrawList& dl) {
        constexpr meters_t hw = shelter_half_width;
        constexpr meters_t hd = shelter_half_depth;
        const auto pos = [] (meters_t x, meters_t y, meters_t z) {
          return displacement (
            Vec3 (meters_value (x), meters_value (y), meters_value (z)));
        };
        const auto ext = [] (meters_t x, meters_t y, meters_t z) {
          return spatial_extent_in_metres (
            Vec3 (meters_value (x), meters_value (y), meters_value (z)));
        };
        const DisplayColor falu (0.50f, 0.13f, 0.09f);
        const DisplayColor white (0.90f, 0.89f, 0.85f);
        // A footing of gravel and stone, sunk into the ground.
        dl.color (0.52f, 0.50f, 0.46f);
        box (
          dl,
          pos (0.0f * u::m, -0.2f * u::m, 0.0f * u::m),
          ext (2.0f * hw + 0.4f * u::m, 0.5f * u::m, 2.0f * hd + 0.4f * u::m));
        // The back wall and the two sides.
        dl.color (falu);
        box (dl,
             pos (0.0f * u::m, 1.0f * u::m, -hd + 0.05f * u::m),
             ext (2.0f * hw, 2.0f * u::m, 0.1f * u::m));
        for (const meters_t x : { -hw + 0.05f * u::m, hw - 0.05f * u::m })
          box (dl,
               pos (x, 1.05f * u::m, -0.1f * u::m),
               ext (0.1f * u::m, 2.1f * u::m, 2.0f * hd - 0.2f * u::m));
        // White corner posts and the eaves' board.
        dl.color (white);
        for (const meters_t x : { -hw, hw })
          for (const meters_t z : { -hd + 0.05f * u::m, hd - 0.1f * u::m })
            box (dl,
                 pos (x, 1.1f * u::m, z),
                 ext (0.12f * u::m, 2.2f * u::m, 0.12f * u::m));
        box (dl,
             pos (0.0f * u::m, 2.2f * u::m, hd - 0.1f * u::m),
             ext (2.0f * hw + 0.12f * u::m, 0.16f * u::m, 0.1f * u::m));
        // The roof, sloping down to the back.
        dl.color (0.20f, 0.20f, 0.21f);
        dl.push ();
        dl.translate (pos (0.0f * u::m, 2.28f * u::m, 0.0f * u::m));
        dl.rotate (-0.12f * u::rad, unit_direction (Vec3 (1, 0, 0)));
        dl.scale (extent_value (ext (
          2.0f * hw + 0.4f * u::m, 0.06f * u::m, 2.0f * hd + 0.5f * u::m)));
        dl.cube (1.0f);
        dl.pop ();
        // The bench along the back wall.
        dl.color (0.62f, 0.45f, 0.28f);
        box (dl,
             pos (0.0f * u::m, 0.45f * u::m, -hd + 0.35f * u::m),
             ext (2.0f * hw - 0.4f * u::m, 0.06f * u::m, 0.4f * u::m));
        dl.color (0.25f, 0.24f, 0.23f);
        for (const meters_t x : { -hw + 0.5f * u::m, hw - 0.5f * u::m })
          box (dl,
               pos (x, 0.22f * u::m, -hd + 0.35f * u::m),
               ext (0.06f * u::m, 0.45f * u::m, 0.3f * u::m));
      }

      // The frame a stop's things stand in: x along the road against the
      // buses' way, y up, and z out toward the road.
      Mat4 facing_road (const terrain::torus_position_t& at,
                        const direction_t& buses_way) {
        const direction_t toward_road = left_of (buses_way);
        return Mat4::translation (terrain::torus_position_value (at)) *
               Mat4::basis (direction_value (left_of (toward_road)),
                            direction_value (up),
                            direction_value (toward_road));
      }

      // The bus's model as render_car reads it: its driver at the wheel
      // and a rider in front seat `seat` (bus_seat_in_model), feet on
      // the floor.
      CarModel bus_car_for (std::size_t seat) {
        namespace m = bus_model;
        const displacement_t at = bus_seat_in_model (seat);
        return {
          .steering_ratio = 6.0f * scale_factor[one],
          .steering_hub = displacement (m::steering_hub),
          .steering_column = displacement (m::steering_column),
          .grip_left = displacement (m::grip_left),
          .grip_right = displacement (m::grip_right),
          .seat_driver = displacement (m::seat_driver),
          .seat_passenger = at,
          .pedal_left = displacement (m::pedal_left),
          .pedal_right = displacement (m::pedal_right),
          .footrest_left =
            displacement (Vec3 (displacement_value (at)[0] + 0.12f,
                                m::aisle[1],
                                displacement_value (at)[2] + 0.45f)),
          .footrest_right =
            displacement (Vec3 (displacement_value (at)[0] - 0.12f,
                                m::aisle[1],
                                displacement_value (at)[2] + 0.45f)),
          .wheels = { displacement (m::wheel_fl),
                      displacement (m::wheel_fr),
                      displacement (m::wheel_rl),
                      displacement (m::wheel_rr) },
          .lean = -0.10f * u::rad,
          .sole_tilt = 0.30f * grade[one],
          .knee_ahead = 0.5f * scale_factor[one],
          .knee_out = 0.15f * scale_factor[one],
        };
      }

      const CarModel& bus_car (std::size_t seat = 0) {
        static const CarModel models[8] = {
          bus_car_for (0), bus_car_for (1), bus_car_for (2), bus_car_for (3),
          bus_car_for (4), bus_car_for (5), bus_car_for (6), bus_car_for (7),
        };
        return models[std::min<std::size_t> (seat, 7)];
      }
    }
  }

  std::string bus_due_words (const BusDue& due) {
    const seconds_t wait = due.wait;
    if (due.here)
      return wait < 5.0f * u::s
               ? "Bus here, leaving"
               : "Bus here, leaves in " +
                   std::to_string (static_cast<int> (seconds_value (wait))) +
                   " s";
    if (wait < 60.0f * u::s)
      return "Bus in " +
             std::to_string (static_cast<int> (seconds_value (wait))) + " s";
    return "Bus in " +
           std::to_string (
             static_cast<int> (std::ceil (seconds_value (wait) / 60.0f))) +
           " min";
  }

  std::vector<mov::Trunk> bus_stop_colliders (const BusLine& line) {
    using namespace bus_render_parts;
    std::vector<mov::Trunk> colliders;
    for (const BusStop& stop : line.stops ()) {
      colliders.push_back (
        { .root = position (terrain::torus_position_value (stop.sign) +
                            Vec3 (0, -0.2f, 0)),
          .axis = up,
          .height = 2.8f * u::m,
          .radius = 0.12f * u::m });
      if (!stop.shelter)
        continue;
      const Mat4 frame = facing_road (*stop.shelter, stop.forward);
      const auto post = [&] (meters_t x, meters_t z) {
        colliders.push_back ({ .root = position (frame.transform_point (Vec3 (
                                 meters_value (x), -0.3f, meters_value (z)))),
                               .axis = up,
                               .height = 2.6f * u::m,
                               .radius = 0.3f * u::m });
      };
      for (meters_t x = -shelter_half_width + 0.3f * u::m;
           x <= shelter_half_width;
           x += 0.6f * u::m)
        post (x, -shelter_half_depth + 0.3f * u::m);
      for (const meters_t x : { -shelter_half_width + 0.3f * u::m,
                                shelter_half_width - 0.3f * u::m })
        post (x, 0.2f * u::m);
    }
    return colliders;
  }

  void BusView::rebuild (render::Renderer& renderer,
                         const BusLine& line,
                         plan_extent_t period) {
    using namespace bus_render_parts;
    m_period = period;
    m_stops.clear ();
    const auto lit = [] (render::DrawList& dl) {
      render::DrawState solid;
      solid.cull = false;
      dl.state (solid);
      dl.lit (true);
      dl.fogged (true);
    };
    for (const BusStop& stop : line.stops ()) {
      render::DrawList dl;
      lit (dl);
      dl.push ();
      dl.mult (facing_road (stop.sign, stop.forward));
      record_sign (dl);
      dl.pop ();
      if (stop.shelter) {
        dl.push ();
        dl.mult (facing_road (*stop.shelter, stop.forward));
        record_shelter (dl);
        dl.pop ();
      }
      dl.state (render::DrawState ());
      m_stops.push_back (renderer.create_mesh (dl));
    }
    m_bus = {};
    m_doors = {};
    if (line.empty ())
      return;
    namespace m = bus_model;
    m_bus.body = { { model_mesh::bake (renderer, m::body) } };
    m_bus.steering_wheel = model_mesh::bake (renderer, m::steering_wheel);
    m_bus.wheel = model_mesh::bake (renderer, m::wheel);
    m_bus.rear_wheel = model_mesh::bake (renderer, m::wheel_rear);
    // The windows seen from the seats as well as from outside: the
    // model's panes face out, so each is drawn again facing in, for a
    // rider looking out through them.
    {
      render::DrawList glass;
      model_mesh::record (glass, m::glass);
      model_mesh::record (glass, m::glass, true);
      m_bus.glass = { { renderer.create_mesh (glass) } };
    }
    m_doors = { model_mesh::bake (renderer, m::door_fore),
                model_mesh::bake (renderer, m::door_aft) };
  }

  position_t BusView::near_copy (const position_t& at,
                                 const position_t& camera) const {
    return terrain::nearest_image (at, camera, m_period);
  }

  void BusView::draw (render::Renderer& renderer,
                      const BusLine& line,
                      play_time_t now,
                      const position_t& camera,
                      std::uint64_t motion_base,
                      std::span<const BusRider> riders) {
    using namespace bus_render_parts;
    constexpr meters_t stop_reach = 1500.0f * u::m;
    constexpr meters_t bus_reach = 2500.0f * u::m;
    std::uint64_t id = motion_base;
    for (std::size_t i = 0; i < m_stops.size () && i < line.stops ().size ();
         ++i) {
      const terrain::torus_position_t& sign = line.stops ()[i].sign;
      const position_t at =
        sign.point_for (terrain::world_origin, camera, m_period);
      if (m_stops[i] &&
          dot (at - camera, at - camera) < stop_reach * stop_reach)
        renderer.draw_mesh (
          *m_stops[i],
          Mat4::translation (position_value (at) -
                             terrain::torus_position_value (sign)));
    }
    if (!m_bus.wheel)
      return;
    line.where (now, m_buses);
    struct Seated {
      Outfit outfit = Outfit::blue_jacket;
      const AvatarCustomization* avatar = nullptr;
      bool headless = false;
    };
    for (std::size_t k = 0; k < m_buses.size (); ++k) {
      const BusPose& pose = m_buses[k];
      id += 16;
      const position_t at = near_copy (pose.position, camera);
      if (dot (at - camera, at - camera) > bus_reach * bus_reach ||
          !renderer.in_scene (at, 12.0f * u::m))
        continue;
      const CarPose car { .position = at,
                          .forward = pose.forward,
                          .up = pose.up,
                          .steer = pose.steer,
                          .wheel_spin = pose.wheel_spin };
      // A seated torso spans about one metre. Once it covers fewer than
      // three scene pixels behind the glass, omit the skinned occupants.
      const scale_factor_t focal =
        renderer.scene_focal_pixels () * scale_factor[one];
      const meters_t rider_reach =
        (focal.numerical_value_in (one) / 3.0f) * u::m;
      const bool show_riders =
        focal <= 0.0f * scale_factor[one] ||
        dot (at - camera, at - camera) <= rider_reach * rider_reach;
      // Its riders, by seat (front eight seats).
      std::array<std::optional<Seated>, 8> seated;
      for (const BusRider& rider : riders)
        if (rider.bus == k && rider.seen)
          seated[std::min<std::size_t> (rider.seat, seated.size () - 1)] = {
            .outfit = rider.outfit,
            .avatar = rider.avatar,
            .headless = rider.headless,
          };
      m_occupants.clear ();
      render_car (renderer,
                  m_occupants,
                  car,
                  { .driver = show_riders,
                    .passenger = show_riders && seated[0].has_value (),
                    .driver_outfit = Outfit::green_jacket,
                    .passenger_outfit =
                      seated[0] ? seated[0]->outfit : Outfit::blue_jacket,
                    .passenger_avatar = seated[0] ? seated[0]->avatar : nullptr,
                    .passenger_headless = seated[0] && seated[0]->headless },
                  id,
                  bus_car (),
                  m_bus);
      if (show_riders)
        for (std::size_t s = 1; s < seated.size (); ++s)
          if (seated[s])
            seat_car_passenger (m_occupants,
                                car,
                                bus_car (s),
                                seated[s]->outfit,
                                seated[s]->avatar,
                                seated[s]->headless);
      // Each bus owns its occupants' motion history as buses enter or
      // leave view. The walker's vertices keep their own correspondence.
      if (!m_occupants.empty ())
        renderer.draw_list (m_occupants, id);
      // Its doors, folding out about their hinges at a stop.
      const Mat4 frame = model_mesh::body_frame (at, pose.forward, pose.up);
      // The doors' swing when they stand fully open.
      const radians_t swing = radians_t (1.536f * pose.door_open * u::rad);
      renderer.draw_mesh (*m_doors[0],
                          frame *
                            Mat4::translation (bus_model::door_fore_hinge) *
                            Mat4::rotation (swing, Vec3 (0, 1, 0)),
                          id + 14);
      renderer.draw_mesh (*m_doors[1],
                          frame *
                            Mat4::translation (bus_model::door_aft_hinge) *
                            Mat4::rotation (-swing, Vec3 (0, 1, 0)),
                          id + 15);
    }
  }

  void BusView::cast_shadows (render::Renderer& renderer,
                              const BusLine& line,
                              play_time_t now,
                              const position_t& camera) const {
    using namespace bus_render_parts;
    constexpr meters_t shadow_reach = 160.0f * u::m;
    for (std::size_t i = 0; i < m_stops.size () && i < line.stops ().size ();
         ++i) {
      const terrain::torus_position_t& sign = line.stops ()[i].sign;
      const position_t at =
        sign.point_for (terrain::world_origin, camera, m_period);
      if (m_stops[i] &&
          dot (at - camera, at - camera) < shadow_reach * shadow_reach)
        renderer.draw_mesh (
          *m_stops[i],
          Mat4::translation (position_value (at) -
                             terrain::torus_position_value (sign)));
    }
    if (m_bus.body.empty ())
      return;
    line.where (now, m_buses);
    for (const BusPose& pose : m_buses) {
      const position_t at = near_copy (pose.position, camera);
      if (dot (at - camera, at - camera) < shadow_reach * shadow_reach)
        renderer.draw_mesh (*m_bus.body.front ().mesh,
                            model_mesh::body_frame (at, pose.forward, pose.up));
    }
  }

}
