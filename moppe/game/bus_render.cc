#include <moppe/game/bus_render.hh>

#include <moppe/game/bus_model.hh>
#include <moppe/game/mesh_primitives.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/render/draw.hh>
#include <moppe/shared/figure.hh>
#include <moppe/shared/model_mesh.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>

namespace moppe::game {
  namespace {
    namespace bus_render_parts {
      const direction_t up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));

      using spatial::left_of;

      struct DistanceModels {
        CarMeshes mid;
        render::MeshPtr far;
      };

      const DistanceModels& distance_models (render::Renderer& renderer,
                                             const CarMeshes& near) {
        static constexpr int key = 0;
        return renderer.cached_resource<DistanceModels> (
          &key, [&] (render::Renderer& r) {
            namespace m = bus_model;
            DistanceModels out;
            out.mid.body = { { model_mesh::bake (r, m::body_mid) } };
            out.mid.wheel = model_mesh::bake (r, m::wheel_mid);
            out.mid.steering_wheel = near.steering_wheel;
            out.mid.glass = near.glass;
            out.far = model_mesh::bake (r, m::body_far);
            return out;
          });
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
        // Dark-iron & warm-glass ceiling lantern under the front soffit.
        dl.color (0.14f, 0.15f, 0.16f);
        box (dl,
             pos (0.0f * u::m, 2.16f * u::m, 0.34f * u::m),
             ext (0.22f * u::m, 0.05f * u::m, 0.22f * u::m));
        box (dl,
             pos (0.0f * u::m, 1.98f * u::m, 0.34f * u::m),
             ext (0.16f * u::m, 0.03f * u::m, 0.16f * u::m));
        dl.color (0.95f, 0.88f, 0.68f);
        box (dl,
             pos (0.0f * u::m, 2.06f * u::m, 0.34f * u::m),
             ext (0.13f * u::m, 0.14f * u::m, 0.13f * u::m));
        // Framed Swedish bus timetable board (tidtabell) on the back wall.
        dl.color (0.16f, 0.17f, 0.18f);
        box (dl,
             pos (-0.82f * u::m, 1.32f * u::m, -hd + 0.115f * u::m),
             ext (0.58f * u::m, 0.72f * u::m, 0.03f * u::m));
        dl.color (0.94f, 0.93f, 0.89f);
        box (dl,
             pos (-0.82f * u::m, 1.30f * u::m, -hd + 0.132f * u::m),
             ext (0.50f * u::m, 0.62f * u::m, 0.01f * u::m));
        dl.color (0.97f, 0.80f, 0.12f);
        box (dl,
             pos (-0.82f * u::m, 1.56f * u::m, -hd + 0.138f * u::m),
             ext (0.50f * u::m, 0.10f * u::m, 0.008f * u::m));
        // Slatted timber waste bin outside the right corner post.
        dl.color (0.24f, 0.22f, 0.20f);
        box (dl,
             pos (hw + 0.28f * u::m, 0.32f * u::m, 0.24f * u::m),
             ext (0.06f * u::m, 0.72f * u::m, 0.06f * u::m));
        dl.color (0.34f, 0.30f, 0.24f);
        box (dl,
             pos (hw + 0.28f * u::m, 0.48f * u::m, 0.30f * u::m),
             ext (0.30f * u::m, 0.42f * u::m, 0.26f * u::m));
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

  std::string bus_due_words (const BusDue& due, const std::string& vehicle) {
    if (due.service == BusDue::Service::closed)
      return "Boarding opens at 06:00";
    const auto& name =
      due.service == BusDue::Service::last ? "Last ferry" : vehicle;
    const seconds_t wait = due.wait;
    if (due.here)
      return wait < 5.0f * u::s
               ? name + " here, leaving"
               : name + " here, leaves in " +
                   std::to_string (static_cast<int> (seconds_value (wait))) +
                   " s";
    if (wait < 60.0f * u::s)
      return name + " in " +
             std::to_string (static_cast<int> (seconds_value (wait))) + " s";
    return name + " in " +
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
    m_shelter_lanterns.clear ();
    m_stop_text.reset ();
    const auto lit = [] (render::DrawList& dl) {
      render::DrawState solid;
      solid.cull = false;
      dl.state (solid);
      dl.lit (true);
      dl.fogged (true);
    };
    render::TextList fascia_text;
    bool has_named_shelter = false;
    for (const BusStop& stop : line.stops ())
      if (stop.shelter && !stop.name.empty ()) {
        has_named_shelter = true;
        break;
      }
    if (has_named_shelter && !m_font)
      m_font = render::Font::load (renderer, "fonts/Geomini-SemiBold.ttf");
    bool logged_shelter = false;
    for (const BusStop& stop : line.stops ()) {
      render::DrawList dl;
      lit (dl);
      dl.push ();
      dl.mult (facing_road (stop.sign, stop.forward));
      record_sign (dl);
      dl.pop ();
      if (stop.shelter) {
        const Mat4 frame = facing_road (*stop.shelter, stop.forward);
        dl.push ();
        dl.mult (frame);
        record_shelter (dl);
        dl.pop ();
        m_shelter_lanterns.push_back (
          position (frame.transform_point (Vec3 (0.0f, 2.04f, 0.34f))));
        if (!logged_shelter && !stop.name.empty ()) {
          logged_shelter = true;
          const auto p = terrain::torus_position_value (*stop.shelter);
          const direction_t to_road = left_of (stop.forward);
          std::cerr << "moppe: bus: a shelter (" << stop.name << ") at " << p[0]
                    << " " << p[1] << " " << p[2] << " facing "
                    << direction_value (to_road)[0] << " "
                    << direction_value (to_road)[2] << std::endl;
        }
        if (m_font && m_font->ok () && !stop.name.empty ()) {
          const direction_t right = unit_direction (
            normalized (frame.transform_vector (Vec3 (1.0f, 0.0f, 0.0f))));
          render::TextStyle style;
          style.size = 104.0f; // millimetres on the white front eaves fascia
          style.red = 0.06f;
          style.green = 0.34f;
          style.blue = 0.18f;
          const meters_t room = 2.95f * u::m;
          const meters_t wanted =
            m_font->measure (stop.name, style) * 0.001f * u::m;
          if (wanted > room && wanted > 0.0f * u::m)
            style.size *= (room / wanted).numerical_value_in (one);
          const meters_t baseline =
            0.5f * m_font->cap_height (style.size) * 0.001f * u::m;
          const std::size_t first = fascia_text.quads ().size ();
          m_font->draw (fascia_text,
                        0.0f,
                        baseline.numerical_value_in (si::milli<si::metre>),
                        stop.name,
                        style,
                        render::TextAlign::Center);
          const position_t origin = position (frame.transform_point (
            Vec3 (0.0f, 2.20f, meters_value (shelter_half_depth) - 0.045f)));
          fascia_text.place (position_value (origin),
                             direction_value (right) * 0.001f,
                             direction_value (up) * 0.001f,
                             first);

          // Printed Swedish timetable lettering on the inside back wall board.
          const auto emit_tt = [&] (const std::string& txt,
                                    meters_t y_pos,
                                    const render::TextStyle& base_ts) {
            render::TextStyle ts = base_ts;
            const meters_t w_room = 0.44f * u::m;
            const meters_t w_need = m_font->measure (txt, ts) * 0.001f * u::m;
            if (w_need > w_room && w_need > 0.0f * u::m)
              ts.size *= (w_room / w_need).numerical_value_in (one);
            const meters_t bl =
              0.5f * m_font->cap_height (ts.size) * 0.001f * u::m;
            const std::size_t f0 = fascia_text.quads ().size ();
            m_font->draw (fascia_text,
                          0.0f,
                          bl.numerical_value_in (si::milli<si::metre>),
                          txt,
                          ts,
                          render::TextAlign::Center);
            const position_t o = position (frame.transform_point (
              Vec3 (-0.82f,
                    meters_value (y_pos),
                    -meters_value (shelter_half_depth) + 0.146f)));
            fascia_text.place (position_value (o),
                               direction_value (right) * 0.001f,
                               direction_value (up) * 0.001f,
                               f0);
          };
          render::TextStyle tt_hdr;
          tt_hdr.size = 44.0f;
          tt_hdr.red = 0.08f;
          tt_hdr.green = 0.10f;
          tt_hdr.blue = 0.09f;
          emit_tt ("TIDTABELL", 1.56f * u::m, tt_hdr);
          render::TextStyle tt_stop;
          tt_stop.size = 42.0f;
          tt_stop.red = 0.08f;
          tt_stop.green = 0.28f;
          tt_stop.blue = 0.16f;
          emit_tt (stop.name, 1.41f * u::m, tt_stop);
          const int headway_min =
            line.buses () > 0
              ? std::max (1,
                          static_cast<int> (std::lround (
                            seconds_value (line.round_trip ()) /
                            (60.0f * static_cast<float> (line.buses ())))))
              : 10;
          render::TextStyle tt_body;
          tt_body.size = 30.0f;
          tt_body.red = 0.18f;
          tt_body.green = 0.19f;
          tt_body.blue = 0.20f;
          emit_tt ("Linje 1 · var " + std::to_string (headway_min) + " min",
                   1.29f * u::m,
                   tt_body);
          tt_body.size = 28.0f;
          emit_tt ("06:00 – 23:30", 1.17f * u::m, tt_body);
        }
      }
      dl.state (render::DrawState ());
      m_stops.push_back (renderer.create_mesh (dl));
    }
    if (!fascia_text.empty ())
      m_stop_text = renderer.create_world_text (fascia_text);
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
    // Upload both tiers here, before the first shadow pass.
    distance_models (renderer, m_bus);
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
    if (m_stop_text)
      renderer.draw_world_text (*m_stop_text);
    if (!m_bus.wheel)
      return;
    const auto& models = distance_models (renderer, m_bus);
    // Keep the handrails while their width spans a pixel, and the
    // articulated coach until a seated torso covers fewer than three.
    const magnitude_t focal = renderer.scene_focal_pixels () * one;
    constexpr meters_t rail_width = 0.042f * u::m;
    // The chase camera sits 15 m behind the front seat even on a phone.
    const meters_t detail_reach = std::max (16.0f * u::m, rail_width * focal);
    const meters_t rider_reach =
      std::max (detail_reach, 1.0f * u::m * focal / 3.0f);
    line.where (now, m_buses);
    for (std::size_t k = 0; k < m_buses.size (); ++k) {
      const BusPose& pose = m_buses[k];
      id += 16;
      const position_t at = near_copy (pose.position, camera);
      const auto distance2 = dot (at - camera, at - camera);
      if (distance2 > bus_reach * bus_reach ||
          !renderer.in_scene (at, 12.0f * u::m))
        continue;
      if (focal > 0.0f * one && distance2 > rider_reach * rider_reach) {
        renderer.draw_mesh (*models.far,
                            model_mesh::body_frame (at, pose.forward, pose.up),
                            id + 1);
        continue;
      }
      const bool detailed =
        focal <= 0.0f * one || distance2 <= detail_reach * detail_reach;
      const CarPose car { .position = at,
                          .forward = pose.forward,
                          .up = pose.up,
                          .steer = pose.steer,
                          .wheel_spin = pose.wheel_spin };
      // Its riders, by seat (front eight seats).
      std::array<const BusRider*, 8> seated {};
      for (const BusRider& rider : riders)
        if (rider.bus == k && rider.seen)
          seated[std::min<std::size_t> (rider.seat, seated.size () - 1)] =
            &rider;
      // Like the player, stream each posed vertex once. Expanding one
      // driver to triangle soup twice (now and previous) consumed over
      // 13 MiB of the 16 MiB frame arena on a passing Caddy.
      // Reserve a block of body slots for each coach. Seat numbers keep
      // their motion history even when an earlier passenger gets off.
      const auto slot = 0x80000000u + static_cast<std::uint32_t> (k) * 16;
      const auto clock = seconds_between (now, play_time (0));
      m_occupants.clear ();
      {
        const figure::ScopedStream driver (renderer, slot, clock);
        render_car (renderer,
                    m_occupants,
                    car,
                    { .driver = true, .driver_outfit = Outfit::green_jacket },
                    id,
                    bus_car (),
                    detailed ? m_bus : models.mid);
      }
      for (std::uint32_t s = 0; s < seated.size (); ++s)
        if (const auto* rider = seated[s]) {
          const figure::ScopedStream passenger (renderer, slot + 1 + s, clock);
          seat_car_passenger (m_occupants,
                              car,
                              bus_car (s),
                              rider->outfit,
                              rider->avatar,
                              rider->headless,
                              {},
                              rider->body);
        }
      // Renderers without indexed deformation still get a complete list.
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
    const auto& shadow = distance_models (renderer, m_bus).mid.body.front ();
    line.where (now, m_buses);
    for (const BusPose& pose : m_buses) {
      const position_t at = near_copy (pose.position, camera);
      if (dot (at - camera, at - camera) < shadow_reach * shadow_reach)
        renderer.draw_mesh (*shadow.mesh,
                            model_mesh::body_frame (at, pose.forward, pose.up));
    }
  }

  void BusView::draw_glows (render::Renderer& renderer,
                            const position_t& camera,
                            proportion_t daylight,
                            seconds_t time) const {
    if (m_shelter_lanterns.empty ())
      return;
    const proportion_t dusk =
      (1.0f - smoothstep (0.14f, 0.72f, daylight.numerical_value_in (one))) *
      proportion[one];
    if (dusk <= 0.02f * proportion[one])
      return;

    SpriteBatch batch (renderer);
    auto& dl = batch.list ();

    constexpr meters_t reach = 900.0f * u::m;
    const square_meters_t reach2 = reach * reach;
    const auto dusk_n = dusk.numerical_value_in (one);
    for (std::size_t i = 0; i < m_shelter_lanterns.size (); ++i) {
      const position_t near = near_copy (m_shelter_lanterns[i], camera);
      const displacement_t delta = camera - near;
      if (dot (delta, delta) > reach2)
        continue;
      const radians_t phase = static_cast<float> (i) * 1.73f * u::rad;
      const scale_factor_t flicker =
        (1.0f + 0.025f * std::sin (seconds_value (time) * 5.9f +
                                   radians_value (phase))) *
        scale_factor[one];
      const auto fl = flicker.numerical_value_in (one);
      const position_t lit_pos =
        length2 (displacement_value (delta)) > 1e-4f
          ? near + quantity_cast<isq::position_vector> (
                     along (direction_of (delta), 0.10f * u::m))
          : near;
      mesh_primitives::emit_halo (dl,
                                  camera,
                                  lit_pos,
                                  (0.13f + 0.04f * dusk_n) * u::m,
                                  DisplayColor (1.0f, 0.94f, 0.74f),
                                  std::clamp (0.86f * dusk_n * fl, 0.0f, 1.0f) *
                                    proportion[one]);
      mesh_primitives::emit_halo (dl,
                                  camera,
                                  lit_pos,
                                  (0.30f + 0.14f * dusk_n) * u::m,
                                  DisplayColor (1.0f, 0.76f, 0.36f),
                                  std::clamp (0.18f * dusk_n * fl, 0.0f, 1.0f) *
                                    proportion[one]);
      mesh_primitives::emit_halo (dl,
                                  camera,
                                  lit_pos,
                                  (0.56f + 0.22f * dusk_n) * u::m,
                                  DisplayColor (1.0f, 0.64f, 0.24f),
                                  std::clamp (0.07f * dusk_n * fl, 0.0f, 1.0f) *
                                    proportion[one]);
    }
    batch.draw ();
  }

}
