#include <moppe/game/lift_bridge.hh>

#include <moppe/game/bus.hh>
#include <moppe/game/car_render.hh>
#include <moppe/game/ferry_model.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/mesh_primitives.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/parallel.hh>
#include <moppe/shared/model_mesh.hh>

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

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

    void enamel (render::DrawList& dl) {
      dl.material (p0,
                   .53f * proportion[one],
                   .16f * proportion[one],
                   p0,
                   .29f * proportion[one]);
    }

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
      enamel (dl);
      if (!weights) {
        // A battered pier under a projecting, dry bearing ledge.
        dl.material (p0, .87f * proportion[one], p0, p0);
        const auto pier = [&] (meters_t x) {
          return std::array { panel_point (x, base, 2.2f * m),
                              panel_point (x, base, -2.2f * m),
                              panel_point (x, -1.88f * m, -2.02f * m),
                              panel_point (x, -1.88f * m, 2.02f * m) };
        };
        section_mesh (dl,
                      pier (-3.68f * m),
                      pier (3.68f * m),
                      DisplayColor (.43f, .42f, .38f));
        emit_box (dl,
                  -3.8f * m,
                  -1.88f * m,
                  -2.2f * m,
                  3.8f * m,
                  -1.5f * m,
                  2.2f * m,
                  DisplayColor (0.64f, 0.62f, 0.57f));
        enamel (dl);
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
        dl.material (p0, .16f * proportion[one], p1, p0);
        emit_box (dl,
                  -2.12f * m,
                  16.9f * m,
                  -1.42f * m,
                  2.12f * m,
                  17.8f * m,
                  1.42f * m,
                  pane);
        enamel (dl);
        // Frame the wraparound windows so the roof bears on corner posts.
        for (int j : { -1, 1 }) {
          const auto z = j * 1.4f * m;
          for (int i : { -3, -1, 1, 3 }) {
            const auto x = i * .7f * m;
            emit_box (dl,
                      x - .065f * m,
                      16.86f * m,
                      z - .07f * m,
                      x + .065f * m,
                      18.1f * m,
                      z + .07f * m,
                      cream);
          }
        }
        emit_box (dl,
                  -2.23f * m,
                  16.78f * m,
                  -1.53f * m,
                  2.23f * m,
                  16.91f * m,
                  1.53f * m,
                  oxide);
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
          // Recess the web between two bright flange edges. Keep the
          // inside face clear of the travelling shoe and counterweight.
          emit_box (dl,
                    x - .75f * m,
                    -1.5f * m,
                    z - .38f * m,
                    x + .75f * m,
                    -1.22f * m,
                    z + .38f * m,
                    iron);
          emit_box (dl,
                    x - 0.39f * m,
                    -1.5f * m,
                    z - 0.18f * m,
                    x + 0.39f * m,
                    16.6f * m,
                    z + 0.18f * m,
                    DisplayColor (.48f, .105f, .065f));
          for (int face : { -1, 1 }) {
            const auto centre = z + face * .21f * m;
            emit_box (dl,
                      x - .62f * m,
                      -1.27f * m,
                      centre - .055f * m,
                      x + .62f * m,
                      16.64f * m,
                      centre + .055f * m,
                      oxide);
          }
          dl.material (.72f * proportion[one], .41f * proportion[one], p0, p0);
          emit_cyl_y (dl,
                      x,
                      j * 0.87f * m,
                      -1.5f * m,
                      16.6f * m,
                      0.06f * m,
                      0.06f * m,
                      8,
                      iron);
          enamel (dl);
        }
        for (int i = 0; i < 5; ++i) {
          const auto y = (-1.4f + 3.4f * i) * m;
          const auto z = (i % 2 ? -1.7f : 1.7f) * m;
          const auto edge = x + side * 0.72f * m;
          // The diagonal and cross tie meet on a common gusset.
          const auto plate = edge + side * .15f * m;
          emit_box (dl,
                    plate - .04f * m,
                    y - .08f * m,
                    z - .39f * m,
                    plate + .04f * m,
                    y + .48f * m,
                    z + .39f * m,
                    oxide);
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
        dl.material (.74f * proportion[one], .36f * proportion[one], p0, p0);
        emit_cyl_z (dl,
                    m0,
                    16.7f * m,
                    x - 0.33f * m,
                    x + 0.33f * m,
                    0.33f * m,
                    0.33f * m,
                    12,
                    iron,
                    silver);
        dl.pop ();
        enamel (dl);
      }
    }

    void bay (render::DrawList& dl, meters_t end, int index) {
      enamel (dl);
      emit_box (dl, -2.1f * m, -1.5f * m, -end, 2.1f * m, -0.3f * m, end, iron);
      dl.material (p0, .86f * proportion[one], p0, p0);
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
        dl.material (.82f * proportion[one], .32f * proportion[one], p0, p0);
        emit_box (dl,
                  rail - 0.07f * m,
                  -0.16f * m,
                  -end,
                  rail + 0.07f * m,
                  m0,
                  end,
                  silver);
        enamel (dl);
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

    // The ferry beyond a few hundred metres: her hull, saloon,
    // wheelhouse, funnel, and mast (its top `mast` over the water) in
    // their colours, a dozen boxes in all.
    void silhouette (render::DrawList& dl, meters_t mast) {
      const auto hull = [] (meters_t x) {
        return std::array { panel_point (x, -0.6f * m, -3.6f * m),
                            panel_point (x, 1.1f * m, -5.0f * m),
                            panel_point (x, 1.1f * m, 5.0f * m),
                            panel_point (x, -0.6f * m, 3.6f * m) };
      };
      section_mesh (dl,
                    hull (-1.5f * m),
                    hull (1.5f * m),
                    DisplayColor (0.93f, 0.92f, 0.88f));
      emit_box (dl,
                -1.53f * m,
                -0.45f * m,
                -4.3f * m,
                1.53f * m,
                -0.02f * m,
                4.3f * m,
                DisplayColor (0.52f, 0.15f, 0.09f));
      emit_box (dl,
                -1.54f * m,
                0.80f * m,
                -4.8f * m,
                1.54f * m,
                1.02f * m,
                4.8f * m,
                DisplayColor (0.07f, 0.17f, 0.30f));
      emit_box (dl,
                -1.08f * m,
                1.0f * m,
                -2.5f * m,
                1.08f * m,
                1.62f * m,
                2.5f * m,
                DisplayColor (0.44f, 0.22f, 0.10f));
      emit_box (dl,
                -1.08f * m,
                1.62f * m,
                -2.5f * m,
                1.08f * m,
                2.82f * m,
                2.5f * m,
                DisplayColor (0.96f, 0.92f, 0.80f));
      emit_box (dl,
                -1.09f * m,
                1.86f * m,
                -1.8f * m,
                1.09f * m,
                2.46f * m,
                1.8f * m,
                DisplayColor (0.10f, 0.15f, 0.18f));
      emit_box (dl,
                -0.78f * m,
                2.82f * m,
                -0.8f * m,
                0.78f * m,
                4.40f * m,
                0.8f * m,
                DisplayColor (0.96f, 0.92f, 0.80f));
      emit_cyl_y (dl,
                  m0,
                  -1.5f * m,
                  2.82f * m,
                  4.0f * m,
                  0.36f * m,
                  0.33f * m,
                  10,
                  ochre);
      emit_cyl_y (
        dl, m0, 0.2f * m, 4.4f * m, mast, 0.08f * m, 0.06f * m, 6, cream);
    }

    // A bench seat (or the skipper's stool) as a car's passenger seat,
    // the deck under it for the feet.
    CarModel ferry_seat (const displacement_t& at) {
      const auto foot = [&] (meters_t x) {
        return at + displacement (Vec3 (meters_value (x), -0.46f, 0.45f));
      };
      return {
        .steering_ratio = 1.0f * scale_factor[one],
        .steering_hub = at,
        .steering_column = at,
        .grip_left = at,
        .grip_right = at,
        .seat_driver = at,
        .seat_passenger = at,
        .pedal_left = foot (0.12f * m),
        .pedal_right = foot (-0.12f * m),
        .footrest_left = foot (0.12f * m),
        .footrest_right = foot (-0.12f * m),
        .wheels = { at, at, at, at },
        .lean = -0.12f * u::rad,
        .sole_tilt = 0.0f * grade[one],
        .knee_ahead = 0.5f * scale_factor[one],
        .knee_out = 0.12f * scale_factor[one],
      };
    }

    // Where she is drawn near enough to see the model, and where her
    // company is shown.
    constexpr meters_t model_reach = 450.0f * m;
    constexpr meters_t company_reach = 160.0f * m;

    // The swell under her and her squat under way, as a turn of her
    // frame about her own middle, and a rise.
    Mat4 riding (play_time_t now, const BoatPose& pose, direction_t course) {
      // A clock turning a radian a second, for the swell's phases.
      const radians_t clock =
        static_cast<float> (
          std::fmod ((now - play_began).numerical_value_in (u::s), 3600.0)) *
        u::rad;
      const scale_factor_t ahead =
        (dot (direction_value (pose.forward), direction_value (course)) > 0
           ? 1.0f
           : -1.0f) *
        scale_factor[one];
      const speed_t speed =
        length (velocity_value (pose.velocity)) * (u::m / u::s);
      const proportion_t under_way =
        std::clamp (proportion_t (speed / (1.6f * u::m / u::s)),
                    0.0f * proportion[one],
                    1.0f * proportion[one]);
      const auto squat = (ahead * under_way).numerical_value_in (one);
      const radians_t pitch =
        (0.008f * libm::sin (1.13f * clock + 0.5f * u::rad) - 0.018f * squat) *
        u::rad;
      const radians_t roll =
        (0.014f * libm::sin (0.87f * clock) +
         0.006f * libm::sin (1.9f * clock + 1.3f * u::rad)) *
        u::rad;
      const meters_t heave =
        (0.025f * libm::sin (1.31f * clock) +
         0.012f * libm::sin (2.2f * clock + 0.7f * u::rad) -
         0.04f * under_way.numerical_value_in (one)) *
        u::m;
      return Mat4::translation (Vec3 (0, meters_value (heave), 0)) *
             Mat4::rotation (pitch, Vec3 (1, 0, 0)) *
             Mat4::rotation (roll, Vec3 (0, 0, 1));
    }
  }

  void LiftBridge::plan (const WorldGround& g, const BusLine& rail) {
    using namespace lift_parts;
    using mesh_primitives::world_up;
    *this = {};
    if (!rail.buses ())
      return;
    const auto first =
      rail.stops ().empty () ? m0 : rail.stops ().front ().along;
    struct Crossing {
      position_t p;
      direction_t forward, course;
      meters_t run, clearance, score;
      std::optional<position_t> near, far;
    };
    const auto survey = [&] (meters_t s) -> std::optional<Crossing> {
      const auto p = rail.point (s);
      const auto at = moppe::plan (p);
      if (g.water_depth (at) < 0.8f * m ||
          std::ranges::any_of (rail.stops (), [&] (const BusStop& stop) {
            return abs (stop.along - s) < 64.0f * m;
          }))
        return {};
      const auto clearance =
        y_of (p) - terrain::surface_elevation_value (g.still_water (at)) * m;
      if (clearance < 8.0f * m)
        return {};
      const auto forward = rail.direction (s);
      const auto course = unit_direction (
        cross (direction_value (world_up), direction_value (forward)));
      for (int i = -4; i <= 4; ++i) {
        const auto d = i * 4.0f * m;
        const auto q = rail.point (s + d);
        if (length (moppe::plan (q) - at - moppe::plan (along (forward, d))) >
              1.0f * m ||
            abs (y_of (p) - y_of (q)) > 1.5f * m)
          return {};
      }
      const auto water = shifted (p, along (world_up, -clearance));
      const auto run = reach (g, p, course, forward);
      if (run < 14.0f * m)
        return {};
      const auto near = landing (g, water, -course, run);
      const auto far = near ? landing (g, water, course, run) : std::nullopt;
      // Prefer a passenger crossing to a scenic sailing in open water.
      auto score = run - clearance;
      if (far)
        score -= length (moppe::plan (*far) - moppe::plan (*near)) - 2 * run;
      return Crossing { p, forward, course, run, clearance, score, near, far };
    };
    std::vector<meters_t> stations;
    for (auto s = 64.0f * m; s < rail.length () - 64.0f * m; s += 4.0f * m)
      stations.push_back (s);
    std::vector<std::optional<Crossing>> crossings (stations.size ());
    parallel_chunks (
      stations.size (), 64, [&] (std::size_t begin, std::size_t end) {
        for (auto i = begin; i < end; ++i)
          crossings[i] = survey (stations[i]);
      });
    std::optional<position_t> a, b;
    meters_t best {};
    for (std::size_t i = 0; i < stations.size (); ++i) {
      if (!crossings[i])
        continue;
      const auto& [p, forward, course, run, clearance, score, near, far] =
        *crossings[i];
      if (active () &&
          (b.has_value () == far.has_value () ? score <= best : !far))
        continue;
      best = score;
      a = near;
      b = far;
      m_run = run;
      m_clearance = clearance;
      m_course = course;
      m_centre = stations[i];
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
    if (m_line.empty ())
      return;
    namespace f = ferry_model;
    m_hull = model_mesh::bake (r, f::hull);
    m_mast = model_mesh::bake (r, f::mast);
    m_masthead = model_mesh::bake (r, f::masthead);
    // The panes seen from the benches and the wheel as well as from
    // outside.
    model_mesh::record (dl, f::glass);
    model_mesh::record (dl, f::glass, true);
    m_glass = r.create_mesh (dl);
    dl.clear ();
    silhouette (dl, mast_top ());
    m_far = r.create_mesh (dl);
  }

  meters_t LiftBridge::mast_top () const {
    // Far enough above the closed span's girders that the bridge must
    // lift for her, and at least a metre above her wheelhouse.
    return std::max (ferry_model::mast_foot[1] * u::m + 1.08f * u::m,
                     m_clearance + 1.5f * u::m);
  }

  std::optional<BoatPose> LiftBridge::boat (const BusLine& rail,
                                            play_time_t now,
                                            const position_t& camera) const {
    const auto pose = m_line.bus_at (0, now);
    if (!pose)
      return std::nullopt;
    const auto at =
      terrain::nearest_image (pose->position, camera, rail.period ());
    if (length (moppe::plan (at) - moppe::plan (camera)) > 2300.0f * u::m)
      return std::nullopt;
    return BoatPose {
      .position = at,
      .forward = pose->forward,
      .velocity =
        velocity (direction_value (pose->forward) * speed_value (pose->speed)),
    };
  }

  meters_t LiftBridge::rise (play_time_t now) const {
    using namespace lift_parts;
    using mesh_primitives::tau;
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
    return stroke * (0.5f - 0.5f * libm::cos (tau * 0.5f * opening));
  }

  void LiftBridge::sync (GameSession& session,
                         plan_extent_t period,
                         seconds_t dt) const {
    using namespace lift_parts;
    if (!active ())
      return;
    const auto p =
      terrain::nearest_image (m_track[4], session.subject_position (), period);
    // The play clock has already advanced. Start a step behind and
    // arrive at the drawn height, even on the first step after a seek.
    const auto now = bus_time (session.logic ());
    const auto start = rise (now - dt);
    const auto speed =
      dt > seconds_t {} ? (rise (now) - start) / dt : speed_t {};
    for (bool weights : { false, true }) {
      auto& body = weights ? session.lift_weights : session.lift_deck;
      const auto at = mov::world_point (
        shifted (p, along (world_up, weights ? -start : start)));
      const b3Vec3 v { 0, speed_value (weights ? -speed : speed), 0 };
      if (B3_IS_NON_NULL (body)) {
        b3Body_SetTransform (body, at, b3Quat_identity);
        b3Body_SetLinearVelocity (body, v);
        continue;
      }
      auto def = b3DefaultBodyDef ();
      def.type = b3_kinematicBody;
      def.position = at;
      def.linearVelocity = v;
      body = b3CreateBody (session.physics ().id (), &def);
      auto shape = b3DefaultShapeDef ();
      shape.filter.categoryBits = 8;
      shape.filter.maskBits = 4 | 8 | mov::loose_bit;
      // Same local frames as bay and tower. Bake the whole assembly
      // once, never into a machine's streamed ground patch.
      const auto box = [&] (displacement_t origin,
                            displacement_t run,
                            b3Vec3 offset,
                            b3Vec3 half) {
        const auto z = b3Normalize (mov::to_b3 (run));
        const auto x = b3Normalize (b3Cross ({ 0, 1, 0 }, z));
        const b3Matrix3 axes { x, b3Cross (z, x), z };
        const auto centre = b3Add (mov::to_b3 (origin), b3MulMV (axes, offset));
        const auto hull = b3MakeTransformedBoxHull (
          half.x, half.y, half.z, { centre, b3MakeQuatFromMatrix (&axes) });
        b3CreateHullShape (body, &shape, &hull.base);
      };
      const auto local = [&] (int i) -> displacement_t {
        return m_track[i] - m_track[4];
      };
      if (weights) {
        for (int end : { 0, 8 }) {
          const auto run = local (end ? 7 : 1) - local (end);
          const auto inward = displacement (x_of (run), m0, z_of (run));
          for (int side : { -1, 1 })
            box (local (end),
                 inward,
                 { side * 2.85f, 13, -.87f },
                 { .52f, 1.8f, .45f });
        }
      } else {
        for (int i = 0; i < 8; ++i) {
          const auto run = local (i + 1) - local (i);
          const auto mid = local (i) + run * .5f;
          const auto end = meters_value (run.magnitude () / 2 + .01f * m);
          box (mid, run, { 0, -.75f, 0 }, { 2.1f, .75f, end });
          for (int side : { -1, 1 })
            box (mid, run, { side * 1.99f, 1.13f, 0 }, { .17f, 1.13f, end });
        }
      }
    }
  }

  void LiftBridge::draw (render::Renderer& r,
                         const BusLine& rail,
                         play_time_t now,
                         const position_t& camera) const {
    using namespace lift_parts;
    using mesh_primitives::world_up;
    if (!m_towers)
      return;
    const auto p = terrain::nearest_image (m_track[4], camera, rail.period ());
    if (length (moppe::plan (p) - moppe::plan (camera)) > 2300.0f * m)
      return;
    const auto rise = along (world_up, this->rise (now));
    r.draw_mesh (*m_towers, Mat4::translation (position_value (p)));
    r.draw_mesh (*m_deck,
                 Mat4::translation (position_value (shifted (p, rise))));
    r.draw_mesh (*m_weights,
                 Mat4::translation (position_value (shifted (p, -rise))));
    const auto pose = boat (rail, now, camera);
    if (!pose || !m_hull)
      return;
    const Mat4 frame =
      model_mesh::body_frame (pose->position, m_course, world_up) *
      riding (now, *pose, m_course);
    if (length (moppe::plan (pose->position) - moppe::plan (camera)) >
        model_reach) {
      r.draw_mesh (*m_far, frame);
      return;
    }
    namespace f = ferry_model;
    // The mast's metre stretched to bring its masthead to mast_top.
    const meters_t mast = mast_top () - (f::mast_foot[1] + 0.08f) * u::m;
    r.draw_mesh (*m_hull, frame, 0xfe7700);
    r.draw_mesh (*m_mast,
                 frame * Mat4::translation (f::mast_foot) *
                   Mat4::scaling (Vec3 (1, meters_value (mast), 1)),
                 0xfe7701);
    r.draw_mesh (*m_masthead,
                 frame * Mat4::translation (f::mast_foot +
                                            Vec3 (0, meters_value (mast), 0)),
                 0xfe7702);
    r.draw_mesh (*m_glass, frame, 0xfe7703);
  }

  void LiftBridge::draw_company (render::DrawList& dl,
                                 const BusLine& rail,
                                 play_time_t now,
                                 const position_t& camera,
                                 std::optional<Outfit> rider,
                                 direction_t rider_facing,
                                 const AvatarCustomization* avatar,
                                 bool headless) const {
    using namespace lift_parts;
    const auto pose = boat (rail, now, camera);
    if (!pose || length (moppe::plan (pose->position) - moppe::plan (camera)) >
                   company_reach)
      return;
    // Seated in her frame turned to face the way she goes, which the
    // double-ended hull allows: the bench at that end faces out over it.
    const auto lift = riding (now, *pose, m_course);
    const CarPose car { .position = shifted (
                          pose->position,
                          displacement (lift.transform_point (Vec3 ()))),
                        .forward = pose->forward,
                        .velocity = pose->velocity };
    if (rider) {
      CarPose seated = car;
      seated.forward = rider_facing;
      seat_car_passenger (
        dl, seated, ferry_seat (ferry_rider_seat ()), *rider, avatar, headless);
    }
    // A local takes the bench when the player does not: each seated
    // figure is some 50 000 vertices, and three in one run of the list
    // hang RADV's queue.
    if (!rider) {
      CarPose back = car;
      back.forward = -pose->forward;
      seat_car_passenger (dl,
                          back,
                          ferry_seat (displacement (ferry_model::seat_01)),
                          Outfit::plum_jacket,
                          nullptr,
                          false,
                          m_line.ferry_wave (now, rider.has_value ()));
    }
    seat_car_passenger (
      dl,
      car,
      ferry_seat (displacement (ferry_model::wheel_eye - Vec3 (0, 0.5f, 0))),
      Outfit::pine_jacket);
  }
}
