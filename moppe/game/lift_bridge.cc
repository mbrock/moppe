#include <moppe/game/lift_bridge.hh>

#include <moppe/game/bus.hh>
#include <moppe/game/mesh_primitives.hh>
#include <moppe/game/world_ground.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace lift_parts {
    using namespace mesh_primitives;
    using u::m;
    constexpr meters_t stroke = 10.0f * m;

    position_t shifted (position_t p, displacement_t d) {
      return p + quantity_cast<isq::position_vector> (d);
    }

    // A double-ended packet shuttles without turning. Probe its whole
    // beam, with another hull half-length beyond each stopping point.
    meters_t reach (const WorldGround& g,
                    position_t p,
                    direction_t course,
                    direction_t across) {
      const auto level = g.still_water (plan (p));
      for (int i = 0; i <= 106; ++i) {
        for (int side : { -1, 1 }) {
          const auto q = plan (p) + plan (along (course, side * i * 1.0f * m));
          if (g.on_road (q, 2.0f * m, true))
            return (i - 6.0f) * m;
          for (int j : { -1, 0, 1 }) {
            const auto at = q + plan (along (across, j * 1.8f * m));
            if (g.water_depth (at) < 0.8f * m ||
                abs (g.still_water (at) - level) > 0.15f * m ||
                g.frozen_water (at))
              return (i - 6.0f) * m;
          }
        }
      }
      return 100.0f * m;
    }

    // Board from solid ground. A timber jetty spans the shallow water
    // between the sign and the end of the navigable channel.
    std::optional<position_t> landing (const WorldGround& g,
                                       position_t water,
                                       direction_t out,
                                       meters_t run) {
      for (int i = 7; i <= 75; ++i) {
        const auto q = plan (shifted (water, along (out, run + i * 1.0f * m)));
        const auto h = g.elevation (q);
        const auto rise =
          terrain::surface_elevation_value (h) * m - y_of (water);
        if (rise > 2.5f * m || g.on_road (q, 2.0f * m, true))
          break;
        if (g.water_depth (q) < -0.65f * m && g.open (q, 1.4f * m, 1.0f * m)) {
          // Along low banks the planks stand above the ground. Put the
          // passenger on top of the deck rather than inside its collider.
          const auto deck =
            terrain::surface_elevation_point (y_of (water) + 1.0f * m);
          return terrain::at_elevation (q, std::max (deck, h));
        }
      }
      return {};
    }

    // Invert the actual timetable, including braking and station waits.
    // bus_at reports distance from the loop origin, unwrapped from stop 0.
    duration_t arrival (const BusLine& rail, meters_t s) {
      duration_t lo {}, hi = rail.round_trip ();
      for (int i = 0; i < 28; ++i) {
        const auto mid = (lo + hi) * 0.5;
        if (rail.bus_at (0, play_began + mid)->along < s)
          lo = mid;
        else
          hi = mid;
      }
      return hi;
    }

    constexpr DisplayColor oxide (0.69f, 0.18f, 0.10f);
    constexpr DisplayColor iron (0.16f, 0.21f, 0.24f);
    constexpr DisplayColor ochre (1.0f, 0.68f, 0.10f);
    constexpr DisplayColor cream (0.98f, 0.92f, 0.76f);
    constexpr DisplayColor pane (0.08f, 0.24f, 0.32f);
    constexpr DisplayColor silver (0.67f, 0.72f, 0.74f);

    void brace (render::DrawList& dl,
                displacement_t a,
                displacement_t b,
                meters_t r,
                DisplayColor paint) {
      dl.push ();
      dl.mult (model_mesh::body_frame (
        position (displacement_value (a)), direction_of (b - a), world_up));
      emit_box (
        dl, -r, -r, m0, r, r, length (displacement_value (b - a)) * m, paint);
      dl.pop ();
    }

    // Local +Z is into the span. The heavy outer blocks travel down
    // their guides as the inner shoes and the truss rise.
    void tower (render::DrawList& dl, meters_t base, bool weights) {
      if (!weights) {
        emit_box (dl,
                  -3.8f * m,
                  base,
                  -2.2f * m,
                  3.8f * m,
                  -1.5f * m,
                  2.2f * m,
                  DisplayColor (0.54f, 0.52f, 0.48f));
        emit_box (dl,
                  -3.6f * m,
                  15.6f * m,
                  -1.9f * m,
                  3.6f * m,
                  16.3f * m,
                  1.9f * m,
                  oxide);
        emit_box (dl,
                  -2.1f * m,
                  16.3f * m,
                  -1.4f * m,
                  2.1f * m,
                  18.1f * m,
                  1.4f * m,
                  cream);
        emit_box (dl,
                  -2.12f * m,
                  16.9f * m,
                  -1.42f * m,
                  2.12f * m,
                  17.8f * m,
                  1.42f * m,
                  pane);
        emit_box (dl,
                  -2.4f * m,
                  18.1f * m,
                  -1.7f * m,
                  2.4f * m,
                  18.35f * m,
                  1.7f * m,
                  iron);
      }
      for (int side : { -1, 1 }) {
        const auto x = side * 2.85f * m;
        if (weights) {
          emit_box (dl,
                    x - 0.52f * m,
                    11.2f * m,
                    -1.32f * m,
                    x + 0.52f * m,
                    14.8f * m,
                    -0.42f * m,
                    iron);
          for (int i : { 12, 13, 14 })
            emit_box (dl,
                      x - 0.54f * m,
                      i * 1.0f * m,
                      -1.34f * m,
                      x + 0.54f * m,
                      (i + 0.25f) * m,
                      -0.4f * m,
                      ochre);
          continue;
        }
        for (int j : { -1, 1 }) {
          const auto z = j * 1.7f * m;
          emit_box (dl,
                    x - 0.61f * m,
                    -1.5f * m,
                    z - 0.24f * m,
                    x + 0.61f * m,
                    16.6f * m,
                    z + 0.24f * m,
                    oxide);
          emit_cyl_y (dl,
                      x,
                      j * 0.87f * m,
                      -1.5f * m,
                      16.6f * m,
                      0.06f * m,
                      0.06f * m,
                      8,
                      iron);
        }
        for (int i = 0; i < 5; ++i) {
          const auto y = (-1.4f + 3.4f * i) * m;
          const auto z = (i % 2 ? -1.7f : 1.7f) * m;
          const auto edge = x + side * 0.72f * m;
          brace (dl,
                 panel_point (edge, y, z),
                 panel_point (edge, y + 3.4f * m, -z),
                 0.13f * m,
                 oxide);
          emit_box (dl,
                    edge - 0.15f * m,
                    y,
                    -1.95f * m,
                    edge + 0.15f * m,
                    y + 0.22f * m,
                    1.95f * m,
                    iron);
        }
        dl.push ();
        dl.mult (Mat4::rotation (tau / 4.0f, direction_value (world_up)));
        emit_cyl_z (dl,
                    m0,
                    16.7f * m,
                    x - 0.28f * m,
                    x + 0.28f * m,
                    0.97f * m,
                    0.97f * m,
                    20,
                    iron,
                    ochre);
        emit_cyl_z (dl,
                    m0,
                    16.7f * m,
                    x - 0.33f * m,
                    x + 0.33f * m,
                    0.33f * m,
                    0.33f * m,
                    12,
                    iron,
                    iron);
        dl.pop ();
      }
    }

    void bay (render::DrawList& dl, meters_t end, int index) {
      emit_box (dl, -2.1f * m, -1.5f * m, -end, 2.1f * m, -0.3f * m, end, iron);
      for (int j = -2; j <= 2; ++j) {
        const auto z = j * 0.8f * m;
        emit_box (dl,
                  -1.35f * m,
                  -0.3f * m,
                  z - 0.12f * m,
                  1.35f * m,
                  -0.16f * m,
                  z + 0.12f * m,
                  DisplayColor (0.35f, 0.28f, 0.22f));
      }
      for (int side : { -1, 1 }) {
        const auto rail = side * 0.75f * m;
        emit_box (dl,
                  rail - 0.07f * m,
                  -0.16f * m,
                  -end,
                  rail + 0.07f * m,
                  m0,
                  end,
                  silver);
        const auto x = side * 1.99f * m;
        const auto z = (index % 2 ? end : -end);
        brace (dl,
               panel_point (x, -1.24f * m, -z),
               panel_point (x, 2.1f * m, z),
               0.13f * m,
               oxide);
        for (auto y : { -1.3f * m, 2.1f * m })
          emit_box (dl,
                    x - 0.17f * m,
                    y - 0.16f * m,
                    -end,
                    x + 0.17f * m,
                    y + 0.16f * m,
                    end,
                    oxide);
        emit_box (dl,
                  x - 0.06f * m,
                  0.75f * m,
                  -end,
                  x + 0.06f * m,
                  0.86f * m,
                  end,
                  ochre);
        if (index == 0 || index == 7) {
          const auto shoe = (index == 0 ? -1.13f : 1.13f) * m;
          emit_box (dl,
                    x - 0.98f * m,
                    -1.1f * m,
                    shoe - 0.28f * m,
                    x + 0.98f * m,
                    -0.4f * m,
                    shoe + 0.28f * m,
                    ochre);
        }
      }
    }

    void packet (render::DrawList& dl, meters_t mast) {
      const auto hull = [] (meters_t x) {
        return std::array { panel_point (x, -0.66f * m, -3.3f * m),
                            panel_point (x, 0.92f * m, -5.0f * m),
                            panel_point (x, 0.92f * m, 5.0f * m),
                            panel_point (x, -0.66f * m, 3.3f * m) };
      };
      section_mesh (dl,
                    hull (-1.45f * m),
                    hull (1.45f * m),
                    DisplayColor (0.04f, 0.16f, 0.25f));
      emit_box (dl,
                -1.5f * m,
                0.8f * m,
                -5.0f * m,
                1.5f * m,
                1.04f * m,
                5.0f * m,
                oxide);
      emit_box (dl,
                -1.22f * m,
                1.04f * m,
                -3.3f * m,
                1.22f * m,
                3.0f * m,
                3.3f * m,
                cream);
      emit_box (dl,
                -1.23f * m,
                1.8f * m,
                -3.31f * m,
                1.23f * m,
                2.86f * m,
                3.31f * m,
                pane);
      for (int i = -3; i <= 3; ++i) {
        const auto z = i * 1.07f * m;
        emit_box (dl,
                  -1.25f * m,
                  1.72f * m,
                  z - 0.07f * m,
                  1.25f * m,
                  2.96f * m,
                  z + 0.07f * m,
                  cream);
      }
      emit_box (dl,
                -1.4f * m,
                3.0f * m,
                -3.5f * m,
                1.4f * m,
                3.23f * m,
                3.5f * m,
                ochre);
      emit_cyl_y (dl, m0, m0, 3.23f * m, mast, 0.15f * m, 0.06f * m, 10, cream);
      emit_box (dl,
                -1.5f * m,
                mast - 2.1f * m,
                -0.08f * m,
                1.5f * m,
                mast - 1.95f * m,
                0.08f * m,
                iron);
      emit_box (dl,
                -0.03f * m,
                mast - 1.0f * m,
                m0,
                0.03f * m,
                mast - 0.1f * m,
                1.7f * m,
                oxide);
      for (int side : { -1, 1 }) {
        const auto z = side * 2.0f * m;
        emit_cyl_y (
          dl, m0, z, 3.23f * m, 4.7f * m, 0.37f * m, 0.35f * m, 12, oxide);
        emit_cyl_y (
          dl, m0, z, 4.7f * m, 5.0f * m, 0.38f * m, 0.38f * m, 12, iron);
        brace (dl,
               panel_point (m0, 3.23f * m, side * 3.2f * m),
               panel_point (m0, mast - 2.0f * m, m0),
               0.025f * m,
               iron);
      }
    }
  }

  void LiftBridge::plan (const WorldGround& g, const BusLine& rail) {
    using namespace lift_parts;
    using mesh_primitives::world_up;
    *this = {};
    if (!rail.buses ())
      return;
    std::optional<position_t> a, b;
    meters_t best {};
    const auto first =
      rail.stops ().empty () ? m0 : rail.stops ().front ().along;
    for (auto s = 64.0f * m; s < rail.length () - 64.0f * m; s += 4.0f * m) {
      const auto p = rail.point (s);
      const auto at = moppe::plan (p);
      if (g.water_depth (at) < 0.8f * m ||
          std::ranges::any_of (rail.stops (), [&] (const BusStop& stop) {
            return abs (stop.along - s) < 64.0f * m;
          }))
        continue;
      const auto clearance =
        y_of (p) - terrain::surface_elevation_value (g.still_water (at)) * m;
      if (clearance < 8.0f * m)
        continue;
      const auto forward = rail.direction (s);
      const auto course = unit_direction (
        cross (direction_value (world_up), direction_value (forward)));
      bool straight = true;
      for (int i = -4; i <= 4; ++i) {
        const auto d = i * 4.0f * m;
        const auto q = rail.point (s + d);
        if (length (moppe::plan (q) - at - moppe::plan (along (forward, d))) >
              1.0f * m ||
            abs (y_of (p) - y_of (q)) > 1.5f * m)
          straight = false;
      }
      if (!straight)
        continue;
      const auto water = shifted (p, along (world_up, -clearance));
      const auto run = reach (g, p, course, forward);
      if (run < 14.0f * m)
        continue;
      const auto near = landing (g, water, -course, run);
      const auto far = near ? landing (g, water, course, run) : std::nullopt;
      // Prefer a passenger crossing to a scenic sailing in open water.
      auto score = run - clearance;
      if (far)
        score -= length (moppe::plan (*far) - moppe::plan (*near)) - 2 * run;
      if (active () &&
          (b.has_value () == far.has_value () ? score <= best : !far))
        continue;
      best = score;
      a = near;
      b = far;
      m_run = run;
      m_clearance = clearance;
      m_course = course;
      m_centre = s;
      m_eye = shifted (p,
                       along (course, 55.0f * m) + along (forward, 23.0f * m) +
                         along (world_up, 6.0f * m));
    }
    if (!active ())
      return;
    // The occupied interval includes both overhangs and a 5 m margin.
    // Centre that interval between sailings. An integral number of
    // sailings per train headway keeps the two in lockstep indefinitely.
    const auto s = m_centre < first ? m_centre + rail.length () : m_centre;
    const auto enter = arrival (rail, s - half_span () - 26.0f * m);
    const auto leave = arrival (rail, s + half_span () + 40.0f * m);
    const duration_t headway = rail.round_trip () / double (rail.buses ());
    const auto minimum = std::max (44.0 * u::s, leave - enter + 32.0 * u::s);
    if (headway < minimum) {
      *this = {};
      return;
    }
    m_interval =
      headway / std::floor ((headway / minimum).numerical_value_in (one));
    m_passage = play_began + (enter + leave + m_interval) * 0.5;
    for (int i = 0; i <= 8; ++i)
      m_track[i] = rail.point (m_centre + (i - 4) * 4.0f * m);
    if (b) {
      const auto mid = shifted (m_track[4], along (world_up, -m_clearance));
      const auto offset = along (m_course, m_run);
      m_line = BusLine::crossing (
        shifted (mid, -offset),
        shifted (mid, offset),
        { .name = "Sundvik ferry",
          .sign = a->point_for (terrain::torus_origin, rail.period ()),
          .forward = m_course },
        { .name = "Björkön ferry",
          .sign = b->point_for (terrain::torus_origin, rail.period ()),
          .forward = -m_course },
        rail.period (),
        m_passage,
        m_interval);
    }
    for (int i : { 0, 1 }) {
      const auto end = m_track[8 * i];
      const auto bed =
        terrain::surface_elevation_value (g.elevation (moppe::plan (end))) * m;
      m_foundations[i] = std::min (-2.0f * m, bed - y_of (end) - 3.0f * m);
    }
  }

  void LiftBridge::rebuild (render::Renderer& r) {
    using namespace lift_parts;
    using mesh_primitives::world_up;
    if (!active ())
      return;
    render::DrawList dl;
    const auto local = [&] (int i) {
      return position_value (m_track[i]) - position_value (m_track[4]);
    };
    for (bool weights : { false, true }) {
      if (!weights) {
        for (const auto& stop : m_line.stops ()) {
          const auto shore = stop.sign.point_for (
            terrain::world_origin, m_track[4], m_line.period ());
          dl.push ();
          dl.mult (model_mesh::body_frame (
            position (position_value (shore) - position_value (m_track[4])),
            stop.forward,
            world_up));
          emit_box (
            dl, 1.55f * m, -0.5f * m, m0, 1.68f * m, 2.9f * m, 0.13f * m, iron);
          emit_box (dl,
                    1.05f * m,
                    1.85f * m,
                    -0.08f * m,
                    2.18f * m,
                    2.87f * m,
                    m0,
                    ochre);
          emit_box (
            dl, 1.2f * m, 2.1f * m, -0.1f * m, 2.03f * m, 2.3f * m, m0, iron);
          emit_box (
            dl, 1.4f * m, 2.3f * m, -0.1f * m, 1.83f * m, 2.56f * m, m0, iron);
          dl.pop ();
        }
      }
      for (int i : { 0, 1 }) {
        const auto end = local (i * 8);
        auto inward = local (i ? 7 : 1) - end;
        inward[1] = 0;
        dl.push ();
        dl.mult (model_mesh::body_frame (
          position (end), unit_direction (normalized (inward)), world_up));
        tower (dl, m_foundations[i], weights);
        dl.pop ();
      }
      (weights ? m_weights : m_towers) = r.create_mesh (dl);
      dl.clear ();
    }
    for (int i = 0; i < 8; ++i) {
      const auto run = local (i + 1) - local (i);
      dl.push ();
      dl.mult (model_mesh::body_frame (position (local (i) + run * 0.5f),
                                       unit_direction (normalized (run)),
                                       world_up));
      bay (dl, length (run) * 0.5f * m + 0.01f * m, i);
      dl.pop ();
    }
    m_deck = r.create_mesh (dl);
    dl.clear ();
    packet (dl, m_clearance + 3.0f * m);
    m_ferry = r.create_mesh (dl);
  }

  void LiftBridge::draw (render::Renderer& r,
                         const BusLine& rail,
                         play_time_t now,
                         const position_t& camera) const {
    using namespace lift_parts;
    using mesh_primitives::tau;
    using mesh_primitives::world_up;
    if (!m_ferry)
      return;
    const auto p = terrain::nearest_image (m_track[4], camera, rail.period ());
    if (length (moppe::plan (p) - moppe::plan (camera)) > 2300.0f * m)
      return;
    // One out-and-back cycle. Folding it at the far berth reverses
    // the ferry without reversing the model or changing its position.
    const auto time = (now - m_passage).numerical_value_in (u::s);
    const auto interval = m_interval.numerical_value_in (u::s);
    const auto t =
      static_cast<float> (
        0.5 * interval -
        std::abs (std::remainder (time - 0.5 * interval, 2 * interval))) *
      u::s;
    const auto opening =
      std::clamp ((14.0f - seconds_value (abs (t))) / 9.0f, 0.0f, 1.0f);
    const auto rise = along (
      world_up, stroke * (0.5f - 0.5f * libm::cos (tau * 0.5f * opening)));
    r.draw_mesh (*m_towers, Mat4::translation (position_value (p)));
    r.draw_mesh (*m_deck,
                 Mat4::translation (position_value (shifted (p, rise))));
    r.draw_mesh (*m_weights,
                 Mat4::translation (position_value (shifted (p, -rise))));
    position_t boat;
    if (const auto pose = m_line.bus_at (0, now))
      boat = terrain::nearest_image (pose->position, camera, rail.period ());
    else {
      const auto phase = std::clamp (seconds_value (t) / 16.0f, -1.0f, 1.0f);
      const auto travel = m_run * libm::sin (tau * 0.25f * phase);
      boat =
        shifted (p, along (m_course, travel) - along (world_up, m_clearance));
    }
    r.draw_mesh (*m_ferry, model_mesh::body_frame (boat, m_course, world_up));
  }
}
