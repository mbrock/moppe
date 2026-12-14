#include <moppe/game/lift_bridge.hh>
#include <moppe/game/mesh_primitives.hh>
#include <moppe/game/railway.hh>
#include <moppe/game/world_ground.hh>

namespace moppe::game {
  void build_train_car (render::DrawList&, bool locomotive);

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
    build_train_car (dl, true);
    m_engine = r.create_mesh (dl);
    dl.clear ();
    build_train_car (dl, false);
    m_coach = r.create_mesh (dl);
    const DisplayColor stone (.64f, .61f, .55f), steel (.23f, .26f, .28f),
      teal (.06f, .29f, .31f), yellow (1, .74f, .12f);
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
      for (int i = 0; i < 24; ++i) {
        const auto x = (3.7f + i * .34f) * m;
        const auto y = -i * .165f * m;
        const auto center =
          door + quantity_cast<isq::position_vector> (
                   along (left, x + .17f * m) + along (world_up, y - .2f * m));
        if (y_of (door) + y <
            y_of (terrain::at_elevation (
              moppe::plan (center), ground.elevation (moppe::plan (center)))) -
              .3f * m)
          break;
        emit_box (
          dl, x, y - .4f * m, -2.f * m, x + .34f * m, y, 2.f * m, stone);
        m_platforms.push_back ({ center,
                                 left,
                                 world_up,
                                 stop.forward,
                                 spatial_extent_in_metres (Vec3 (.17f, .2f, 2)),
                                 true });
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
        dl.mult (model_mesh::body_frame (
          position (position_value (mid) - position_value (origin)),
          forward,
          world_up));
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
        beam (m0, 5.53f * m, .028f * m, .028f * m, steel);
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
        for (int j = -5; j <= 5; j += 2) {
          const auto z = half * j / 6;
          emit_box (dl,
                    -1.3f * m,
                    -.3f * m,
                    z - .11f * m,
                    1.3f * m,
                    -.16f * m,
                    z + .11f * m,
                    DisplayColor (.57f, .54f, .49f));
        }
        for (int side : { -1, 1 }) {
          beam (side * .75f * m,
                -.16f * m,
                .065f * m,
                .12f * m,
                DisplayColor (.37f, .23f, .16f));
          beam (side * .75f * m,
                -.05f * m,
                .09f * m,
                .05f * m,
                DisplayColor (.71f, .74f, .75f));
        }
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
      m_track.push_back ({ origin, r.create_mesh (dl) });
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
                      const position_t& camera) const {
    using u::m;
    if (m_track.empty ())
      return;
    for (const auto& section : m_track) {
      const auto at =
        terrain::nearest_image (section.origin, camera, line.period ());
      if (length (moppe::plan (at) - moppe::plan (camera)) < 2300.0f * m)
        r.draw_mesh (*section.mesh, Mat4::translation (position_value (at)));
    }
    if (m_names)
      r.draw_world_text (*m_names);
    lift.draw (r, line, now, camera);
    for (std::size_t k = 0; k < line.buses (); ++k) {
      const auto train = *line.bus_at (k, now);
      if (length (terrain::minimum_image (moppe::plan (train.position) -
                                            moppe::plan (camera),
                                          line.period ())) > 1800.0f * m)
        continue;
      for (int i = 0; i < 4; ++i) {
        const auto s = train.along + (1 - i) * 14.0f * m;
        const auto at =
          terrain::nearest_image (line.point (s), camera, line.period ());
        const auto ahead = line.carriage_heading (s);
        // Keep temporal history per car, even as other trains leave view.
        r.draw_mesh (i == 0 || i == 3 ? *m_engine : *m_coach,
                     model_mesh::body_frame (
                       at, i == 3 ? -ahead : ahead, mesh_primitives::world_up),
                     0x310000000ULL + 4 * k + i);
      }
    }
  }
}
