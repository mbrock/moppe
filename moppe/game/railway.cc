#include <moppe/game/city_model.hh>
#include <moppe/game/lift_bridge.hh>
#include <moppe/game/mesh_primitives.hh>
#include <moppe/game/railway.hh>
#include <moppe/game/world_ground.hh>

namespace moppe::game {
  void
  build_train_car (render::DrawList&, bool locomotive, bool distant, bool rear);

  // One reusable four-metre panel. A full lap has over 130,000 sleepers;
  // only the formation and the supports need their own survey geometry.
  static render::MeshPtr track_panel (render::Renderer& renderer) {
    using namespace mesh_primitives;
    using u::m;
    render::DrawList dl;
    const DisplayColor iron (.34f, .23f, .17f), zinc (.71f, .74f, .75f);
    for (int j = -5; j <= 5; j += 2) {
      const auto z = (j / 3.f) * m;
      emit_box (dl,
                -1.3f * m,
                -.3f * m,
                z - .115f * m,
                1.3f * m,
                -.16f * m,
                z + .115f * m,
                DisplayColor (.57f, .54f, .49f));
      for (int side : { -1, 1 }) {
        const auto x = side * .75f * m;
        emit_box (dl,
                  x - .15f * m,
                  -.16f * m,
                  z - .1f * m,
                  x + .15f * m,
                  -.135f * m,
                  z + .1f * m,
                  iron);
        for (int edge : { -1, 1 }) {
          const auto clip = x + edge * .095f * m;
          emit_box (dl,
                    clip - .03f * m,
                    -.14f * m,
                    z - .055f * m,
                    clip + .03f * m,
                    -.09f * m,
                    z + .055f * m,
                    DisplayColor (.54f, .32f, .19f));
        }
      }
    }
    for (int side : { -1, 1 }) {
      const auto x = side * .75f * m;
      emit_box (dl,
                x - .07f * m,
                -.135f * m,
                -2.02f * m,
                x + .07f * m,
                -.115f * m,
                2.02f * m,
                iron);
      emit_box (dl,
                x - .023f * m,
                -.115f * m,
                -2.02f * m,
                x + .023f * m,
                -.05f * m,
                2.02f * m,
                iron);
      emit_box (dl,
                x - .045f * m,
                -.05f * m,
                -2.02f * m,
                x + .045f * m,
                m0,
                2.02f * m,
                zinc);
    }
    emit_box (dl,
              -.014f * m,
              5.53f * m,
              -2.04f * m,
              .014f * m,
              5.558f * m,
              2.04f * m,
              iron);
    return renderer.create_mesh (dl);
  }

  void Railway::plan (const BusLine& line, PlacesPlan& layout) {
    using u::m;
    if (line.empty ())
      return;
    auto cells = [] (meters_t span) {
      return static_cast<std::size_t> (span.numerical_value_in (m) / 4) + 1;
    };
    layout.track.resize (cells (x_of (layout.period)) *
                         cells (z_of (layout.period)));
    for (meters_t s {}; s < line.length (); s += 2.0f * m) {
      const auto p = line.point (s);
      for (int i = -2; i <= 2; ++i)
        for (int j = -2; j <= 2; ++j)
          layout.track[layout.track_cell (
            position (position_value (p) + Vec3 (3 * i, 0, 3 * j)))] = true;
    }
    for (const auto& stop : line.stops ())
      for (int i = -3; i <= 2; ++i)
        layout.clearings.push_back (
          { line.point (stop.along + i * 12.0f * m), 14.0f * m });
  }

  void Railway::rebuild (render::Renderer& r,
                         const WorldGround& ground,
                         const BusLine& line,
                         const LiftBridge& lift) {
    using namespace mesh_primitives;
    using u::m;
    m_track.clear ();
    m_piers.clear ();
    m_platforms.clear ();
    if (line.empty ())
      return;
    render::DrawList dl;
    for (bool distant : { false, true }) {
      auto& train = distant ? m_distant : m_express;
      const auto car = [&] (bool engine, bool rear) {
        dl.clear ();
        build_train_car (dl, engine, distant, rear);
        return r.create_mesh (dl);
      };
      train.engine = car (true, false);
      train.coach = car (false, false);
      train.tail = car (true, true);
    }
    m_panel = track_panel (r);
    const DisplayColor stone (.64f, .61f, .55f), steel (.23f, .26f, .28f),
      teal (.06f, .29f, .31f), yellow (1, .74f, .12f);
    // A clock alongside each station name, facing both approaches. Keep
    // the hands separate so changing the time never rebuilds the face.
    dl.clear ();
    const DisplayColor enamel (.98f, .95f, .81f), ink (.05f, .09f, .14f);
    emit_cyl_z (
      dl, m0, m0, -.105f * m, .105f * m, .46f * m, .46f * m, 48, teal, ink);
    emit_cyl_z (
      dl, m0, m0, -.12f * m, .12f * m, .413f * m, .413f * m, 48, steel, enamel);
    emit_box (dl,
              -.038f * m,
              .44f * m,
              -.038f * m,
              .038f * m,
              .88f * m,
              .038f * m,
              steel);
    emit_box (
      dl, -.08f * m, .8f * m, -.05f * m, 1.09f * m, .9f * m, .05f * m, steel);
    for (int i = 0; i < 60; ++i) {
      const auto width = (i % 5 == 0 ? .019f : .007f) * m;
      const auto low = (i % 5 == 0 ? .294f : .365f) * m;
      dl.push ();
      dl.rotate (tau * (i / 60.f), axis_z);
      emit_box (dl, -width, low, -.13f * m, width, .39f * m, .13f * m, ink);
      dl.pop ();
    }
    m_clock = r.create_mesh (dl);
    dl.clear ();
    emit_box (dl,
              -.025f * m,
              -.06f * m,
              .14f * m,
              .025f * m,
              .245f * m,
              .154f * m,
              ink);
    m_hour = r.create_mesh (dl);
    dl.clear ();
    emit_box (
      dl, -.014f * m, -.08f * m, .16f * m, .014f * m, .35f * m, .174f * m, ink);
    emit_cyl_z (dl,
                m0,
                m0,
                .175f * m,
                .19f * m,
                .042f * m,
                .042f * m,
                16,
                ink,
                DisplayColor (1, .16f, .08f));
    m_minute = r.create_mesh (dl);
    if (!m_font)
      m_font = render::Font::load (r, "fonts/Geomini-SemiBold.ttf");
    render::TextList names;
    // The boarding point is on the platform, above the town pavement.
    for (const auto& stop : line.stops ()) {
      const auto door = position (terrain::torus_position_value (stop.sign));
      dl.clear ();
      dl.mult (
        model_mesh::body_frame (position (Vec3 ()), stop.forward, world_up));
      const auto left = unit_direction (
        cross (direction_value (world_up), direction_value (stop.forward)));
      // Double-sided enamel boards hang across the platform. The Slug
      // outlines are set in millimetres before placing them in the world.
      for (int end : { -1, 1 }) {
        const auto z = end * 9.f * m;
        for (int side : { -1, 1 }) {
          const auto x = side * 1.45f * m;
          emit_box (dl,
                    x - .03f * m,
                    3.1f * m,
                    z - .03f * m,
                    x + .03f * m,
                    4.6f * m,
                    z + .03f * m,
                    steel);
        }
        emit_box (dl,
                  -2.f * m,
                  2.5f * m,
                  z - .08f * m,
                  2.f * m,
                  3.16f * m,
                  z + .08f * m,
                  DisplayColor (.025f, .14f, .21f));
        emit_box (dl,
                  -2.f * m,
                  2.47f * m,
                  z - .08f * m,
                  2.f * m,
                  2.51f * m,
                  z + .08f * m,
                  yellow);
        if (!m_font->ok ())
          continue;
        for (int face : { -1, 1 }) {
          const auto first = names.quads ().size ();
          m_font->draw (
            names, 0, 0, stop.name, { .size = 345 }, render::TextAlign::Center);
          const auto base =
            door + quantity_cast<isq::position_vector> (
                     along (stop.forward, z + face * .105f * m) +
                     along (world_up, 2.71f * m));
          names.place (position_value (base),
                       direction_value (left) * (face * .001f),
                       direction_value (world_up) * .001f,
                       first);
        }
      }
      // Follow the ground from the concourse out to the shop pavements.
      const auto site = [&] (int x, int z) {
        return moppe::plan (door) + moppe::plan (along (left, x * m)) +
               moppe::plan (along (stop.forward, z * m));
      };
      // Fold the flights alongside the platform so a high viaduct can
      // still be reached without crossing the street or the shops.
      const auto tread = [&] (meters_t x,
                              meters_t z,
                              meters_t y,
                              meters_t width,
                              meters_t depth) {
        const auto center = door + quantity_cast<isq::position_vector> (
                                     along (left, x) + along (stop.forward, z) +
                                     along (world_up, y - .2f * m));
        const auto at = moppe::plan (center);
        if (y_of (door) + y <
            y_of (terrain::at_elevation (at, ground.elevation (at))) - .3f * m)
          return false;
        emit_box (dl,
                  x - width,
                  y - .4f * m,
                  z - depth,
                  x + width,
                  y,
                  z + depth,
                  stone);
        m_platforms.push_back (
          { center,
            left,
            world_up,
            stop.forward,
            spatial_extent_in_metres (
              Vec3 (meters_value (width), .2f, meters_value (depth))),
            true });
        return true;
      };
      meters_t level {};
      for (int flight = 0;; ++flight) {
        const bool back = flight % 2;
        if (!tread (
              6.f * m, (back ? 7.6f : 0.f) * m, level, 2.3f * m, 1.1f * m))
          break;
        bool landed = false;
        for (int i = 0; i < 18; ++i) {
          level -= .165f * m;
          const auto offset = (i + .5f) * .3f * m;
          if (!tread ((back ? 7.15f : 4.85f) * m,
                      back ? 6.5f * m - offset : 1.1f * m + offset,
                      level,
                      1.15f * m,
                      .15f * m)) {
            landed = true;
            break;
          }
        }
        if (landed)
          break;
      }
      dl.begin (render::Prim::Quads);
      dl.normal (world_up);
      const auto corner = [&] (int x, int z) {
        const auto h =
          terrain::at_elevation (site (x, z), ground.elevation (site (x, z)));
        dl.vertex (
          displacement (x * m, y_of (h) - y_of (door) + .16f * m, z * m));
      };
      for (int z = -25; z < 25; ++z)
        for (int x = 3; x < 6; ++x) {
          const auto p = site (x, z);
          if (ground.water_depth (p) > m0 || ground.on_road (p, 1.0f * m, true))
            continue;
          const bool band = x == 5 || z % 10 == 0;
          dl.color (band ? stone : DisplayColor (.41f, .40f, .38f));
          corner (x, z);
          corner (x, z + 1);
          corner (x + 1, z + 1);
          corner (x + 1, z);
        }
      dl.end ();
      m_track.push_back ({ door, r.create_mesh (dl) });
    }
    m_names = names.empty () ? nullptr : r.create_world_text (names);
    // Start at the far abutment and finish at the near one. Only the
    // movable deck fills the intervening gap, even at the world seam.
    const auto start = lift.active () ? lift.centre () + lift.half_span () : m0;
    const auto run =
      line.length () - (lift.active () ? 2 * lift.half_span () : m0);
    const int count =
      static_cast<int> (std::ceil (run.numerical_value_in (m) / 4));
    const auto stride = run / count;
    meters_t last_pier = start - 24.0f * m;
    for (int first = 0; first < count; first += 48) {
      dl.clear ();
      const auto origin = line.point (start + first * stride);
      std::vector<Mat4> panels;
      panels.reserve (48);
      for (int i = first; i < std::min (first + 48, count); ++i) {
        const auto s = start + i * stride;
        const auto a = line.point (s), b = line.point (s + stride);
        const auto mid =
          position ((position_value (a) + position_value (b)) * 0.5f);
        const auto forward =
          direction_of (quantity_cast<isq::displacement> (b - a));
        const auto half =
          length (position_value (b) - position_value (a)) * 0.5f * m;
        dl.push ();
        const auto frame = model_mesh::body_frame (
          position (position_value (mid) - position_value (origin)),
          forward,
          world_up);
        dl.mult (frame);
        panels.push_back (frame *
                          Mat4::scaling (Vec3 (1, 1, meters_value (half) / 2)));
        auto beam =
          [&] (meters_t x, meters_t y, meters_t w, meters_t h, DisplayColor c) {
            emit_box (dl,
                      x - w / 2,
                      y,
                      -half - 0.035f * m,
                      x + w / 2,
                      y + h,
                      half + 0.035f * m,
                      c);
          };
        const auto at = moppe::plan (mid);
        const auto root = terrain::at_elevation (at, ground.elevation (at));
        const auto rise = y_of (mid) - y_of (root);
        const bool bridge = rise > 8.f * m || ground.water_depth (at) > m0 ||
                            ground.on_road (at, 5.0f * m, true);
        if (bridge) {
          beam (m0, -.68f * m, 4.5f * m, .35f * m, stone);
          for (int side : { -1, 1 }) {
            beam (side * 1.45f * m, -1.5f * m, .28f * m, .83f * m, steel);
            beam (side * 1.45f * m, -1.54f * m, .56f * m, .09f * m, teal);
            beam (side * 2.16f * m, -.35f * m, .17f * m, .28f * m, stone);
            beam (side * 2.16f * m, .87f * m, .06f * m, .06f * m, steel);
            emit_box (dl,
                      side * 2.16f * m - .04f * m,
                      -.1f * m,
                      -.04f * m,
                      side * 2.16f * m + .04f * m,
                      .9f * m,
                      .04f * m,
                      steel);
          }
        } else {
          // Shoulder and grassed batter. Extend the toe into the terrain
          // so the bank closes against the hillside on the downhill side.
          beam (m0,
                -rise - 1.0f * m,
                4.0f * m,
                rise + .66f * m,
                DisplayColor (.4f, .35f, .29f));
          for (int side : { -1, 1 }) {
            const auto toe = 2.0f * m + rise * 1.5f;
            const auto z = (half + .14f * m) * side;
            dl.begin (render::Prim::Quads);
            dl.normal (unit_direction (normalized (Vec3 (side, 1.5f, 0))));
            dl.color (DisplayColor (.42f, .44f, .29f));
            dl.vertex (displacement (side * 2.f * m, -.35f * m, -z));
            dl.vertex (displacement (side * 2.f * m, -.35f * m, z));
            dl.vertex (displacement (side * toe, -rise - 1.f * m, z));
            dl.vertex (displacement (side * toe, -rise - 1.f * m, -z));
            dl.end ();
          }
        }
        // Contact wire at the pantograph shoe. The lift span is a dead
        // section; the train coasts between the two abutments.
        if (i % 10 == 0) {
          const auto base = bridge ? -.35f * m : -rise - 1.5f * m;
          emit_box (dl,
                    -2.2f * m,
                    base,
                    -.11f * m,
                    -2.02f * m,
                    6.6f * m,
                    .11f * m,
                    steel);
          emit_box (dl,
                    -2.15f * m,
                    6.24f * m,
                    -.06f * m,
                    .45f * m,
                    6.36f * m,
                    .06f * m,
                    steel);
          emit_box (dl,
                    -.035f * m,
                    5.54f * m,
                    -.035f * m,
                    .035f * m,
                    6.28f * m,
                    .035f * m,
                    steel);
          for (int j = 0; j < 4; ++j)
            emit_cyl_y (dl,
                        m0,
                        m0,
                        (5.88f + j * .08f) * m,
                        (5.92f + j * .08f) * m,
                        .09f * m,
                        .09f * m,
                        8,
                        teal);
        }
        beam (
          m0, -.38f * m, 4.f * m, .14f * m, DisplayColor (.34f, .31f, .29f));
        if (bridge && rise > 2.25f * m && s - last_pier >= 22.0f * m &&
            !ground.on_road (at, 7.0f * m, true)) {
          last_pier = s;
          emit_box (dl,
                    -.94f * m,
                    -rise - 3.0f * m,
                    -.8f * m,
                    .94f * m,
                    -1.5f * m,
                    .8f * m,
                    stone);
          emit_box (dl,
                    -1.92f * m,
                    -2.25f * m,
                    -1.12f * m,
                    1.92f * m,
                    -1.49f * m,
                    1.12f * m,
                    stone);
          m_piers.push_back ({ root, world_up, rise, 1.0f * m });
        }
        for (const auto& stop : line.stops ()) {
          const auto d = terrain::minimum_image_delta (
            s + stride / 2 - stop.along, line.length ());
          if (d < -37.0f * m || d > 25.0f * m)
            continue;
          beam (5.3f * m, -1.5f * m, 7.0f * m, 2.5f * m, stone);
          const auto lateral = unit_direction (normalized (
            cross (direction_value (world_up), direction_value (forward))));
          const auto up = unit_direction (
            cross (direction_value (forward), direction_value (lateral)));
          m_platforms.push_back (
            { mid + quantity_cast<isq::position_vector> (
                      along (lateral, 5.3f * m) - along (up, .25f * m)),
              lateral,
              up,
              forward,
              spatial_extent_in_metres (
                Vec3 (3.5f, 1.25f, meters_value (half) + .035f)),
              true });
          beam (2.25f * m, 1.0f * m, .3f * m, .025f * m, yellow);
          beam (1.92f * m, 1.f * m, .22f * m, .016f * m, enamel);
          // Tactile paving, transverse joints and recessed strip lights.
          for (int j = 0; j < 4; ++j)
            beam ((2.51f + .06f * j) * m,
                  1.f * m,
                  .034f * m,
                  .018f * m,
                  DisplayColor (.76f, .73f, .67f));
          emit_box (dl,
                    2.8f * m,
                    1.f * m,
                    -.015f * m,
                    8.6f * m,
                    1.006f * m,
                    .015f * m,
                    steel);
          for (int j : { -1, 1 }) {
            const auto z = half * (.5f * j);
            emit_box (dl,
                      4.6f * m,
                      4.85f * m,
                      z - .72f * m,
                      4.84f * m,
                      5.f * m,
                      z + .72f * m,
                      ink);
            emit_box (dl,
                      4.62f * m,
                      4.83f * m,
                      z - .69f * m,
                      4.82f * m,
                      4.86f * m,
                      z + .69f * m,
                      enamel);
          }
          if (i % 2 && abs (d) > 6.f * m) {
            dl.push ();
            dl.translate (panel_point (7.6f * m, 1.f * m, m0));
            dl.rotate (-tau / 4, world_up);
            model_mesh::record (dl, city_model::bench);
            dl.pop ();
            m_platforms.push_back (
              { mid + quantity_cast<isq::position_vector> (
                        along (lateral, 7.6f * m) + along (up, 1.38f * m)),
                lateral,
                up,
                forward,
                spatial_extent_in_metres (Vec3 (.3f, .38f, .94f)),
                false });
          }
          if (abs (d) > 3.f * m) {
            beam (8.7f * m, 1.0f * m, .2f * m, .45f * m, stone);
            beam (8.7f * m, 2.05f * m, .09f * m, .08f * m, teal);
            emit_box (dl,
                      8.65f * m,
                      1.4f * m,
                      -.05f * m,
                      8.75f * m,
                      2.1f * m,
                      .05f * m,
                      teal);
          }
          beam (5.8f * m, 5.0f * m, 6.4f * m, .32f * m, teal);
          beam (2.7f * m, 4.9f * m, .2f * m, .12f * m, yellow);
          for (int j = 0; j < 6; ++j)
            beam ((3.2f + j * .8f) * m,
                  4.94f * m,
                  .13f * m,
                  .07f * m,
                  DisplayColor (.67f, .43f, .24f));
          beam (8.95f * m, 5.05f * m, .14f * m, .14f * m, yellow);
          emit_box (dl,
                    2.85f * m,
                    4.72f * m,
                    -.09f * m,
                    8.7f * m,
                    5.f * m,
                    .09f * m,
                    steel);
          if (i % 2 == 0 && abs (d) > 3.0f * m &&
              !ground.on_road (at, 12.0f * m, true)) {
            emit_box (dl,
                      7.4f * m,
                      -rise - 3.0f * m,
                      -.28f * m,
                      8.0f * m,
                      5.0f * m,
                      .28f * m,
                      teal);
            m_piers.push_back ({ root + quantity_cast<isq::position_vector> (
                                          along (lateral, 7.7f * m)),
                                 world_up,
                                 rise + 5.0f * m,
                                 .34f * m });
          }
        }
        dl.pop ();
      }
      m_track.push_back ({ origin, r.create_mesh (dl), std::move (panels) });
    }
    // The survey crosses the seam. TrunkField places periodic copies of
    // canonical shapes, even when the track mesh belongs to the next lap.
    const auto canonical = [&] (position_t p) {
      return position (terrain::torus_position_value (
        p.point_for (terrain::torus_origin, line.period ())));
    };
    for (auto& pier : m_piers)
      pier.root = canonical (pier.root);
    for (auto& floor : m_platforms)
      floor.center = canonical (floor.center);
  }

  void Railway::draw (render::Renderer& r,
                      const BusLine& line,
                      const LiftBridge& lift,
                      play_time_t now,
                      hours_t clock,
                      const position_t& camera) const {
    using u::m;
    if (m_track.empty ())
      return;
    const auto detail =
      std::clamp (r.scene_focal_pixels () * .28f * m, 110.f * m, 320.f * m);
    for (const auto& section : m_track) {
      const auto at =
        terrain::nearest_image (section.origin, camera, line.period ());
      const auto distance =
        length (position_value (at) - position_value (camera)) * m;
      if (distance > 2300.f * m)
        continue;
      const auto model = Mat4::translation (position_value (at));
      r.draw_mesh (*section.mesh, model);
      if (distance < detail + 200.f * m) {
        const auto eye = position_value (camera) - position_value (at);
        for (const auto& panel : section.panels)
          if (length (panel.transform_point (Vec3 ()) - eye) * m < detail)
            r.draw_mesh (*m_panel, model * panel);
      }
    }
    if (m_names)
      r.draw_world_text (*m_names);
    using namespace mesh_primitives;
    for (const auto& stop : line.stops ()) {
      const auto door =
        stop.sign.point_for (terrain::world_origin, camera, line.period ());
      if (length (position_value (door) - position_value (camera)) * m > detail)
        continue;
      const auto platform =
        model_mesh::body_frame (door, stop.forward, world_up);
      for (int end : { -1, 1 }) {
        const auto dial =
          platform * Mat4::translation (Vec3 (-2.5f, 2.92f, end * 9.f));
        r.draw_mesh (*m_clock, dial);
        const auto face =
          dial * Mat4::rotation (tau / 2, direction_value (world_up));
        const auto hours = clock.numerical_value_in (u::h);
        for (const auto& side : { dial, face }) {
          r.draw_mesh (*m_hour,
                       side * Mat4::rotation (-tau * (hours / 12),
                                              direction_value (axis_z)));
          r.draw_mesh (
            *m_minute,
            side * Mat4::rotation (-tau * hours, direction_value (axis_z)));
        }
      }
    }
    lift.draw (r, line, now, camera);
    for (std::size_t k = 0; k < line.buses (); ++k) {
      const auto train = *line.bus_at (k, now);
      const auto centre =
        terrain::nearest_image (train.position, camera, line.period ());
      const auto distance =
        length (position_value (centre) - position_value (camera)) * m;
      if (distance > 1800.0f * m)
        continue;
      const auto& cars = distance < detail ? m_express : m_distant;
      for (int i = 0; i < 4; ++i) {
        const auto s = train.along + (1 - i) * 14.0f * m;
        const auto at =
          terrain::nearest_image (line.point (s), camera, line.period ());
        const auto ahead = line.carriage_heading (s);
        // Keep temporal history per car, even as other trains leave view.
        r.draw_mesh (i == 0   ? *cars.engine
                     : i == 3 ? *cars.tail
                              : *cars.coach,
                     model_mesh::body_frame (
                       at, i == 3 ? -ahead : ahead, mesh_primitives::world_up),
                     0x310000000ULL + 4 * k + i);
      }
    }
  }
}
