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
    // The ground-level lift lobby is where the passenger boards.
    for (const auto& stop : line.stops ()) {
      const auto door = position (terrain::torus_position_value (stop.sign));
      const auto top = y_of (line.point (stop.along)) - y_of (door) + 4.0f * m;
      dl.clear ();
      dl.mult (
        model_mesh::body_frame (position (Vec3 ()), stop.forward, world_up));
      emit_box (
        dl, -3.9f * m, -1.0f * m, -1.6f * m, -1.5f * m, top, 1.6f * m, teal);
      for (int side : { -1, 1 }) {
        const auto z = side * .5f * m;
        emit_box (dl,
                  -1.5f * m,
                  -.25f * m,
                  z - .48f * m,
                  -1.41f * m,
                  2.35f * m,
                  z + .48f * m,
                  steel);
        emit_box (dl,
                  -1.41f * m,
                  .95f * m,
                  z - .38f * m,
                  -1.39f * m,
                  2.1f * m,
                  z + .38f * m,
                  DisplayColor (.28f, .48f, .52f));
      }
      emit_box (dl,
                -1.5f * m,
                2.55f * m,
                -2.4f * m,
                1.3f * m,
                2.75f * m,
                2.4f * m,
                yellow);
      emit_box (dl,
                -1.5f * m,
                2.75f * m,
                -2.4f * m,
                1.3f * m,
                2.94f * m,
                2.4f * m,
                teal);
      const auto left = unit_direction (
        cross (direction_value (world_up), direction_value (stop.forward)));
      // Follow the ground from the concourse out to the shop pavements.
      const auto site = [&] (int x, int z) {
        return moppe::plan (door) + moppe::plan (along (left, x * m)) +
               moppe::plan (along (stop.forward, z * m));
      };
      dl.begin (render::Prim::Quads);
      dl.normal (world_up);
      const auto corner = [&] (int x, int z) {
        const auto h =
          terrain::at_elevation (site (x, z), ground.elevation (site (x, z)));
        dl.vertex (
          displacement (x * m, y_of (h) - y_of (door) + .16f * m, z * m));
      };
      for (int z = -25; z < 25; ++z)
        for (int x = -16; x < 4; ++x) {
          const auto p = site (x, z);
          if (ground.water_depth (p) > m0 || ground.on_road (p, 1.0f * m, true))
            continue;
          const bool band = x == -1 || x == 2 || z % 10 == 0;
          dl.color (band ? stone : DisplayColor (.41f, .40f, .38f));
          corner (x, z);
          corner (x, z + 1);
          corner (x + 1, z + 1);
          corner (x + 1, z);
        }
      dl.end ();
      m_track.push_back ({ door, r.create_mesh (dl) });
      for (int j : { -1, 1 })
        m_piers.push_back ({ door + quantity_cast<isq::position_vector> (
                                      along (left, -2.7f * m) +
                                      along (stop.forward, j * .65f * m)),
                             world_up,
                             top,
                             1.2f * m });
    }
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
        beam (m0, -1.5f * m, 4.2f * m, 1.2f * m, stone);
        for (int j = -2; j <= 2; ++j) {
          const auto z = half * (0.4f * j);
          emit_box (dl,
                    -1.3f * m,
                    -.3f * m,
                    z - .11f * m,
                    1.3f * m,
                    -.16f * m,
                    z + .11f * m,
                    steel);
        }
        for (int side : { -1, 1 }) {
          beam (side * .75f * m,
                -.16f * m,
                .14f * m,
                .16f * m,
                DisplayColor (.71f, .74f, .75f));
          beam (side * 2.04f * m, -.3f * m, .12f * m, .28f * m, stone);
        }
        const auto at = moppe::plan (mid);
        const auto root = terrain::at_elevation (at, ground.elevation (at));
        const auto rise = y_of (mid) - y_of (root);
        if (s - last_pier >= 22.0f * m &&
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
          beam (2.25f * m, 1.0f * m, .3f * m, .025f * m, yellow);
          beam (8.7f * m, 1.0f * m, .2f * m, 1.1f * m, teal);
          beam (5.8f * m, 5.0f * m, 6.4f * m, .32f * m, teal);
          beam (2.7f * m, 4.9f * m, .2f * m, .12f * m, yellow);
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
            const auto left = unit_direction (normalized (
              cross (direction_value (world_up), direction_value (forward))));
            m_piers.push_back ({ root + quantity_cast<isq::position_vector> (
                                          along (left, 7.7f * m)),
                                 world_up,
                                 rise + 5.0f * m,
                                 .34f * m });
          }
        }
        dl.pop ();
      }
      m_track.push_back ({ origin, r.create_mesh (dl) });
    }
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
    lift.draw (r, line, now, camera);
    for (const auto& train : line.where (now)) {
      if (length (terrain::minimum_image (moppe::plan (train.position) -
                                            moppe::plan (camera),
                                          line.period ())) > 1800.0f * m)
        continue;
      for (int i = 0; i < 4; ++i) {
        const auto s = train.along + (1 - i) * 14.0f * m;
        const auto at =
          terrain::nearest_image (line.point (s), camera, line.period ());
        const auto ahead = direction_of (quantity_cast<isq::displacement> (
          line.point (s + 5.0f * m) - line.point (s - 5.0f * m)));
        r.draw_mesh (
          i ? *m_coach : *m_engine,
          model_mesh::body_frame (at, ahead, mesh_primitives::world_up));
      }
    }
  }
}
