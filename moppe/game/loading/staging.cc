// Stage scripted walks and captures before the first frame of play.
#include <moppe/environment.hh>
#include <moppe/game/boatyard.hh>
#include <moppe/game/directions.hh>
#include <moppe/game/game.hh>
#include <moppe/game/home_start.hh>
#include <moppe/game/keeper.hh>
#include <moppe/game/neighbours.hh>

#include <algorithm>
#include <filesystem>
#include <iostream>
#include <string_view>

namespace moppe {
  namespace game {
    namespace {
      // How far apart two places stand on the map, as std::hypot measures.
      meters_t plan_distance (const position_t& from, const position_t& to) {
        const plan_displacement_t apart = plan (from) - plan (to);
        return hypot (x_of (apart), z_of (apart));
      }
    }

    void MoppeGame::stage_arrival (render::Renderer& r,
                                   const char* walk_name,
                                   bool show_opening) {
      const std::string_view demo_name = m_demo.options ().name;
      auto summer = world_ground ();
      summer.winter = false;
      m_run = Toboggan::find (summer);
      m_heads_up.skating_lake = world_ground ().skating_lake ();
      m_heads_up.ski_run =
        world_ground ().ski_run (session ().snowmobile ().position ());
      // Keep the trailhead as the layout anchor for the workshop and
      // scripted walks. Move only the rider and bike to the family yard.
      m_rider_home.reset ();
      const char* home = environment ("MOPPE_HOME");
      const bool sports = home && std::string_view (home) == "sports";
      const bool hotel = home && std::string_view (home) == "hotel";
      const char* size = environment ("MOPPE_AVATAR_SIZE");
      const bool oversized = size && (std::string_view (size) == "10x" ||
                                      std::string_view (size) == "giant");
      if (const auto& yard = m_places.riga.fukusima;
          yard && !walk_name && demo_name.empty () && !show_opening &&
          !m_point.reel && !m_point.cruise && !environment ("MOPPE_TERMINAL") &&
          !oversized && !sports && !hotel &&
          !(home && (std::string_view (home) == "trailhead" ||
                     std::string_view (home) == "city"))) {
        const auto ground = world_ground ();
        m_rider_home = home_start (ground, yard->driveway);
        if (const auto& start = m_rider_home) {
          auto& bike = session ().bike ();
          bike.reset (position_value (
            ground.on_ground (start->bike, WorldGround::bike_spawn_height)));
          bike.set_heading (lift (plan_value (start->out)));
          session ().settle_bike ();
          session ().walker ().spawn (
            ground.on_ground (start->feet),
            unit_direction (lift (-plan_value (start->out))));
          session ().start_on_foot ();
          session ().settle_camera (surface ());
          std::cerr << "moppe: home on the Fukušima drive at "
                    << position_value (bike.position ()) << '\n';
        }
      }
      if (home && (sports || hotel || std::string_view (home) == "city") &&
          !walk_name && demo_name.empty () && !show_opening) {
        if (const auto door = hotel    ? m_places.city.hotel_entrance ()
                              : sports ? m_places.city.sports_entrance ()
                                       : m_places.city.arrival ()) {
          session ().walker ().spawn (
            world_ground ().on_ground (door->pavement), door->inward);
          session ().start_on_foot ();
          session ().settle_camera (surface ());
        } else
          visit_station (m_places.rail);
      }
      if (walk_name && std::string_view (walk_name).starts_with ("cable")) {
        session ().start_on_foot ();
        start_cable (std::string_view (walk_name).substr (5));
      }
      if (walk_name && std::string_view (walk_name) == "ski") {
        if (const auto& run = m_heads_up.ski_run) {
          session ().walker ().spawn (run->start, run->downhill);
          session ().start_on_foot ();
          session ().settle_camera (surface ());
          std::cerr << "moppe: ski run at " << meters_value (x_of (run->start))
                    << ' ' << meters_value (y_of (run->start)) << ' '
                    << meters_value (z_of (run->start)) << std::endl;
        } else {
          std::cerr << "moppe: no ski run in this world" << std::endl;
        }
      }
      if (walk_name && std::string_view (walk_name) == "ice") {
        if (auto lake = m_heads_up.skating_lake) {
          session ().walker ().spawn (*lake, unit_direction (Vec3 (0, 0, 1)));
          session ().start_on_foot ();
          session ().settle_camera (surface ());
          std::cerr << "moppe: ice skating lake at "
                    << meters_value (x_of (*lake)) << ' '
                    << meters_value (y_of (*lake)) << ' '
                    << meters_value (z_of (*lake)) << std::endl;
        } else {
          std::cerr << "moppe: no ice skating lake in this world" << std::endl;
        }
      }
      auto stage = script_stage ();
      stage.spawn = script_origin ();
      m_walk.stage (stage);
      if (const char* run = environment ("MOPPE_TOBOGGAN"); run && m_run) {
        visit_run ();
        std::cerr << "moppe: summer run " << position_value (m_run->site.at)
                  << " rise " << meters_value (m_run->rise) << '\n';
        const bool public_day = std::string_view (run) == "public";
        if (std::string_view (run) == "trailer") {
          dismiss_wheel ();
          m_run->trailer.emplace ();
          m_run->act (Toboggan::ride);
        }
        if (std::string_view (run) == "film" || public_day) {
          dismiss_wheel ();
          for (auto a : { Toboggan::bank,
                          Toboggan::ramp,
                          Toboggan::raft,
                          Toboggan::queue,
                          Toboggan::kiosk,
                          Toboggan::lift,
                          Toboggan::invite })
            m_run->act (a);
          if (public_day) {
            m_run->act (Toboggan::lever);
            for (int i = 0; i < 15 * 60; ++i)
              m_run->step (1.f * u::s / 60, {});
          } else
            m_run->act (Toboggan::ride);
        }
      }
      if (const char* walk = environment ("MOPPE_WALK");
          walk && std::string_view (walk) == "sauna")
        visit_sauna (!environment ("MOPPE_WALK_START_ONLY"));
      if (walk_name && std::string_view (walk_name) == "fukusima")
        visit_riga (WheelAction::fukusima);
      if (walk_name && std::string_view (walk_name) == "kalna")
        visit_riga (WheelAction::kalna);
      if (demo_name == "train" && m_places.rail.buses ()) {
        visit_station (m_places.rail);
        logic ().m_bus_lead =
          m_places.rail.round_trip () / double (m_places.rail.buses ()) -
          5.0 * si::second;
      }
      if ((demo_name == "train_tunnel" || demo_name == "rail_tunnel_portal" ||
           demo_name == "rail_tunnel_inside") &&
          !m_places.rail.tunnels ().empty ()) {
        // Pick the longest railway rock tunnel for dramatic staging.
        BusLine::Tunnel best = m_places.rail.tunnels ().front ();
        for (const BusLine::Tunnel& rt : m_places.rail.tunnels ())
          if (rt.end - rt.start > best.end - best.start)
            best = rt;
        const meters_t len = best.end - best.start;
        if (demo_name == "train_tunnel" && m_places.rail.buses ()) {
          // Place express train 0 ~130 m before the tunnel portal (~3.2 s at
          // 144 km/h) so the chase camera watches the train dive into the
          // mountain portal, streak through the amber-lit rock bore, and burst
          // back into daylight.
          const meters_t target =
            std::max (0.0f * u::m, best.start - 130.0f * u::m);
          const duration_t period_s = duration_t (m_places.rail.round_trip ());
          const meters_t loop_len = m_places.rail.length ();
          const auto wrap_err = [&] (meters_t a, meters_t b) -> meters_t {
            meters_t d =
              std::fmod (meters_value (a - b), meters_value (loop_len)) * u::m;
            if (d > 0.5f * loop_len)
              d -= loop_len;
            if (d < -0.5f * loop_len)
              d += loop_len;
            return abs (d);
          };
          // Coarse scan then local refine so stops and wraparounds never fool
          // the search.
          const play_time_t base_time = logic ().m_total_time;
          duration_t best_t = duration_t::zero ();
          meters_t best_d = 1e9f * u::m;
          constexpr int samples = 360;
          for (int i = 0; i < samples; ++i) {
            const duration_t ts =
              period_s * (static_cast<double> (i) / samples);
            if (const auto pose = m_places.rail.bus_at (0, base_time + ts)) {
              const meters_t err = wrap_err (pose->along, target);
              if (err < best_d) {
                best_d = err;
                best_t = ts;
              }
            }
          }
          duration_t lo = best_t - period_s / static_cast<double> (samples);
          duration_t hi = best_t + period_s / static_cast<double> (samples);
          for (int it = 0; it < 20; ++it) {
            const duration_t m1 = lo + (hi - lo) / 3.0;
            const duration_t m2 = hi - (hi - lo) / 3.0;
            const auto p1 = m_places.rail.bus_at (0, base_time + m1);
            const auto p2 = m_places.rail.bus_at (0, base_time + m2);
            const meters_t e1 = p1 ? wrap_err (p1->along, target) : 1e9f * u::m;
            const meters_t e2 = p2 ? wrap_err (p2->along, target) : 1e9f * u::m;
            if (e1 < e2)
              hi = m2;
            else
              lo = m1;
          }
          logic ().m_bus_lead = 0.5 * (lo + hi);
          if (const auto pose = m_places.rail.bus_at (0, bus_time (logic ()))) {
            const position_t wrapped = terrain::nearest_image (
              pose->position, m_spawn_position, m_places.layout.period);
            session ().walker ().spawn (wrapped, pose->forward);
            board_bus (session (), m_places.rail, 0, 0);
            logic ().m_cam_mode = CAM_CHASE;
            logic ().m_look_yaw = 0.0f * u::rad;
            logic ().m_look_pitch = -0.04f * inclination[u::rad];
            session ().settle_camera (surface ());
            std::cerr << "moppe: railway tunnel ride staged ("
                      << std::lround (meters_value (len)) << " m bore)"
                      << std::endl;
          }
        } else {
          const meters_t stand_along =
            demo_name == "rail_tunnel_portal"
              ? std::max (0.0f * u::m, best.start - 22.0f * u::m)
              : best.start + std::min (42.0f * u::m, 0.35f * len);
          const position_t pt =
            terrain::nearest_image (m_places.rail.point (stand_along),
                                    m_spawn_position,
                                    m_places.layout.period);
          const direction_t fwd = m_places.rail.direction (stand_along);
          const position_t feet =
            position (position_value (pt) + Vec3 (0.0f, 0.45f, 0.0f));
          session ().set_mode (Doing::on_foot ());
          session ().walker ().spawn (feet, fwd);
          logic ().m_cam_mode = CAM_HELMET;
          logic ().m_look_yaw = 0.0f * u::rad;
          logic ().m_look_pitch =
            (demo_name == "rail_tunnel_portal" ? 0.06f : 0.01f) *
            inclination[u::rad];
          logic ().m_fp_eye = session ().walker ().eye_position ();
          session ().settle_camera (surface ());
          std::cerr << "moppe: railway tunnel stage (" << demo_name << ", "
                    << std::lround (meters_value (len)) << " m bore) at "
                    << meters_value (x_of (feet)) << ' '
                    << meters_value (y_of (feet)) << ' '
                    << meters_value (z_of (feet)) << std::endl;
        }
      }
      if (demo_name == "ferry")
        visit_station (m_places.lift.ferry ());
      if (demo_name == "farewell" && !m_places.lift.ferry ().empty ()) {
        visit_station (m_places.lift.ferry ());
        logic ().m_bus_lead =
          m_places.lift.passage () - bus_time (logic ()) - 14.5 * si::second;
      }
      if (demo_name == "lift_bridge" && m_places.lift.active ()) {
        logic ().m_bus_lead =
          m_places.lift.passage () - bus_time (logic ()) - 16.0 * si::second;
      }
      if (demo_name == "moon" || demo_name == "moon_walk" ||
          demo_name == "moon_pogo" || demo_name == "lunar_approach") {
        const std::string_view d (demo_name);
        travel_to_moon (d != "lunar_approach");
        if (d == "moon") {
          logic ().m_equip.nasa_shuttle.bay_doors_open = true;
          logic ().m_equip.nasa_shuttle.bay_doors = 1.0f * proportion[one];
          logic ().m_look_yaw = -0.22f * u::rad;
          logic ().m_look_pitch = -0.02f * inclination[u::rad];
          session ().settle_camera (m_lunar_realm.surface ());
        } else if (d == "moon_walk" || d == "moon_pogo") {
          logic ().m_equip.nasa_shuttle.bay_doors_open = true;
          logic ().m_equip.nasa_shuttle.bay_doors = 1.0f * proportion[one];
          const plan_position_t stand =
            plan (m_lunar_realm.landing_pad ()) +
            plan_displacement (8.2f * u::m, 5.4f * u::m);
          const position_t feet =
            at_height (stand, m_lunar_realm.elevation_at (stand));
          const direction_t face =
            unit_direction (normalized (Vec3 (-0.30f, 0.0f, 0.954f)));
          session ().walker ().spawn (feet, face);
          session ().set_mode (Doing::on_foot ());
          if (d == "moon_pogo") {
            mount_pogo (session ());
            session ().pogo ().set_pump (true);
            session ().pogo ().set_drive (0.55f * control_signal[one]);
            for (int i = 0; i < 48; ++i)
              session ().pogo ().update ((1.0f / 60.0f) * u::s,
                                         m_lunar_realm.surface (),
                                         &m_lunar_realm.trunks (),
                                         LunarRealm::lunar_gravity_scale);
          }
          logic ().m_cam_mode = CAM_CHASE;
          logic ().m_look_pitch = -0.04f * inclination[u::rad];
          session ().settle_camera (m_lunar_realm.surface ());
        }
      } else if (demo_name == "shuttle_chute" ||
                 demo_name == "shuttle_drag_chute") {
        const bool runway = demo_name == "shuttle_drag_chute";
        mov::Helicopter& shuttle = session ().nasa_shuttle ();
        NasaShuttleEquip& eq = logic ().m_equip.nasa_shuttle;
        session ().set_mode (Doing::driving (Machine::nasa_shuttle));
        eq.lights_on = true;
        eq.gear_down = 1.0f * proportion[one];
        eq.chute_deployed = true;
        eq.chute_open = 1.0f * proportion[one];
        eq.chute_trail = (runway ? 1.0f : 0.0f) * proportion[one];
        shuttle.set_parachute (1.0f * proportion[one]);
        if (runway && m_places.base.runway.valid) {
          const RunwayPlan& rw = m_places.base.runway;
          const position_t on_rw =
            rw.start + quantity_cast<isq::position_vector> (
                         along (rw.forward, 55.0f * u::m));
          shuttle.place (on_rw, rw.forward);
          shuttle.place_in_flight (
            at_height (plan (on_rw), y_of (shuttle.position ()) + 0.12f * u::m),
            rw.forward,
            velocity (direction_value (rw.forward) * 42.0f));
          eq.speedbrake = 1.0f * proportion[one];
          logic ().m_look_yaw = -0.62f * u::rad;
          logic ().m_look_pitch = -0.04f * inclination[u::rad];
        } else {
          const plan_position_t drop = plan (m_spawn_position);
          const meters_t g = terrain::surface_elevation_value (
                               world_ground ().elevation (drop)) *
                             u::m;
          const direction_t fwd = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
          shuttle.place_in_flight (at_height (drop, g + 145.0f * u::m),
                                   fwd,
                                   velocity (Vec3 (0.0f, -4.6f, 11.0f)));
          logic ().m_look_yaw = -0.45f * u::rad;
          logic ().m_look_pitch = -0.06f * inclination[u::rad];
        }
        logic ().m_cam_mode = CAM_CHASE;
        session ().settle_camera (surface ());
      } else if ((demo_name == "programming_house" ||
                  demo_name == "programming_house_inside") &&
                 m_places.base.vehicle_garage.valid) {
        const VehicleGaragePlan& vg = m_places.base.vehicle_garage;
        const bool inside = demo_name == "programming_house_inside";
        const direction_t fwd =
          unit_direction (normalized (Vec3 (direction_value (vg.forward)[0],
                                            0.0f,
                                            direction_value (vg.forward)[2])));
        const direction_t left = unit_direction (
          Vec3 (direction_value (fwd)[2], 0.0f, -direction_value (fwd)[0]));
        const direction_t up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
        const auto local_pt = [&] (meters_t lx, meters_t ly, meters_t lz) {
          return vg.at + quantity_cast<isq::position_vector> (
                           along (left, lx) + along (up, ly) + along (fwd, lz));
        };
        const auto local_dir = [&] (scale_factor_t dx, scale_factor_t dz) {
          return unit_direction (
            normalized (direction_value (left) * dx.numerical_value_in (one) +
                        direction_value (fwd) * dz.numerical_value_in (one)));
        };
        if (inside) {
          session ().walker ().spawn (
            local_pt (8.1f * u::m, programming_house_floor_y, 2.35f * u::m),
            local_dir (-0.87f * scale_factor[one], -0.49f * scale_factor[one]));
          session ().set_mode (Doing::on_foot ());
          logic ().m_cam_mode = CAM_CHASE;
          logic ().m_look_pitch = -0.08f * inclination[u::rad];
        } else {
          const position_t yard =
            local_pt (2.4f * u::m, vg.floor_height, 26.5f * u::m);
          const meters_t gy = terrain::surface_elevation_value (
                                world_ground ().elevation (plan (yard))) *
                              u::m;
          session ().walker ().spawn (at_height (plan (yard), gy),
                                      local_dir (-0.09f * scale_factor[one],
                                                 -0.996f * scale_factor[one]));
          session ().set_mode (Doing::on_foot ());
          logic ().m_cam_mode = CAM_CHASE;
          logic ().m_look_pitch = 0.22f * inclination[u::rad];
        }
        session ().settle_camera (surface ());
      }
      if (demo_name == "downhill-approach") {
        const auto& run = generated_world ().trails ().downhills.at (
          m_demo.options ().downhill);
        const auto& trail = run.approach;
        const auto lane =
          generated_world ().road_surface ().nearest (trail.front ());
        const auto along_road = dot (plan_value (lane.direction),
                                     plan_value (trail[1] - trail[0])) > 0.f;
        const auto start =
          snap_road (
            m_signs.graph (),
            generated_world ().roads (),
            world_ground ().period (),
            trail.front () +
              along (lane.direction, (along_road ? -28.f : 28.f) * u::m),
            12.f * u::m)
            .value_or (trail.front ());
        session ().set_mode (Doing::driving (Machine::bike));
        auto& bike = session ().bike ();
        bike.reset (position_value (
          world_ground ().on_ground (start, WorldGround::bike_spawn_height)));
        bike.set_heading (lift (plan_value (direction_of (trail[1] - start))));
        session ().settle_bike ();
        const auto period = world_ground ().period ();
        const auto path = m_signs.path_to (trail.back (), period);
        const auto trip = plan_drive (m_signs.graph (),
                                      generated_world ().roads (),
                                      period,
                                      start,
                                      trail.back (),
                                      run.name,
                                      false,
                                      path.get ());
        if (!trip.route || !trip.route->club_trail || !ride_to (trip.route))
          throw std::runtime_error ("No approach to " + run.name);
        std::cerr << "moppe: riding to " << run.name << ", "
                  << meters_value (trip.route->distance) << " m\n";
      }
      if (m_point.reel)
        stage_point_reel ();
      else if (m_point.cruise)
        stage_cruise ();
      else if (point_view () && !show_opening) {
        session ().orbit = session ().subject_heading ();
        // Frame the river beyond the yard, with the bike still in reach.
        if (!walk_name && demo_name.empty () && !home &&
            logic ().m_doing == Doing::on_foot ())
          logic ().m_look_pitch = .29f * inclination[u::rad];
        session ().settle_camera (surface ());
      }
      // If a demo or walk staged the subject far from spawn (e.g. airfield or
      // LC-39A), prime & upload the fine terrain tiles around the subject so
      // its graded earthwork pad renders at full 4x precision from frame 1.
      if (m_fine_terrain && plan_distance (session ().subject_position (),
                                           m_spawn_position) > 80.0f * u::m) {
        m_fine_terrain->prime_around (plan (session ().subject_position ()), 1);
        upload_fine_terrain (r, true);
      }
      // MOPPE_MAP=whole|near|crossing|supper|lane|market starts with the map
      // open for a capture of it. find:TEXT pre-fills the atlas search.
      if (const char* mode = moppe::environment ("MOPPE_MAP")) {
        const auto& yard = m_places.layout.boatyard;
        auto& map = m_heads_up.map;
        const std::string_view which (mode);
        const auto* visit =
          which == "supper"
            ? market::invitation (m_places.layout.market.get (),
                                  logic ().m_hospitality,
                                  bus_time (logic ()),
                                  session ().subject_position (),
                                  m_places.layout.period)
            : nullptr;
        const auto* lane = which == "lane"
                             ? market::lane_by (m_places.layout.market.get (),
                                                session ().subject_position (),
                                                m_places.layout.period)
                             : nullptr;
        if (which.starts_with ("find:")) {
          map.show (MapSheet::View::Whole);
          map.search = MapSheet::Search {};
          map.search->append (which.substr (5));
        } else if (which == "rail_tunnel") {
          if (!m_places.rail.tunnels ().empty ()) {
            const BusLine::Tunnel& rt = m_places.rail.tunnels ().front ();
            const plan_position_t mid =
              plan (m_places.rail.point (0.5f * (rt.start + rt.end)));
            map.focus (mid, 1800.0f * u::m);
          } else {
            map.show (MapSheet::View::Whole);
          }
        } else if (which == "tunnel") {
          bool focused = false;
          for (const terrain::Road& road : generated_world ().roads ().roads) {
            if (road.tunnels.empty () || road.points.empty ())
              continue;
            const terrain::RoadTunnel& t = road.tunnels.front ();
            if (t.first >= t.last || t.last >= road.points.size ())
              continue;
            const plan_position_t mid = road.points[(t.first + t.last) / 2];
            map.focus (mid, 1400.0f * u::m);
            focused = true;
            break;
          }
          if (!focused)
            map.show (MapSheet::View::Whole);
        } else if (which == "market") {
          if (!m_heads_up.market_map (hud_world ()))
            map.show (MapSheet::View::Near);
        } else if ((which == "crossing" && yard &&
                    !yard->crossing.points.empty ()) ||
                   (visit && !visit->walk.points.empty ()) ||
                   (lane && !lane->walk.points.empty ())) {
          const auto& line = visit  ? visit->walk.points
                             : lane ? lane->walk.points
                                    : yard->crossing.points;
          const auto at = line.front ();
          PostedRoute::Bounds bounds {
            x_of (at), x_of (at), z_of (at), z_of (at)
          };
          for (auto p : line)
            bounds.include (p);
          if (!visit && !lane)
            for (auto p : yard->path.points)
              bounds.include (terrain::nearest_image (p, at, map.period ()));
          const auto width =
            std::max (bounds.right - bounds.left, bounds.bottom - bounds.top);
          const auto padding = visit ? 2.45f : 1.38f;
          map.focus (bounds.middle (),
                     std::max (padding * width, (lane ? 264.f : 500.f) * u::m));
        } else
          map.show (which == "near" ? MapSheet::View::Near
                                    : MapSheet::View::Whole);
      }
      // MOPPE_DEMO=phone or MOPPE_PHONE=open|chat|games|toast: stage the
      // in-game smartphone for inspection captures.
      const char* phone_env = moppe::environment ("MOPPE_PHONE");
      const bool phone_demo = demo_name == "phone";
      if (phone_demo || phone_env) {
        const std::string_view mode =
          phone_env ? std::string_view (phone_env) : std::string_view ("chat");
        const PhoneContext ctx = phone_context ();
        if (mode == "toast") {
          m_phone.receive_peer_message (
            "Freja",
            DisplayColor (0.20f, 0.76f, 0.48f),
            "Hey! I see the NASA Space Shuttle on LC-39A -- ready to launch?",
            ctx.clock);
          m_phone.tick (0.5f * u::s, ctx);
        } else {
          m_phone.set_open (true, ctx);
          logic ().m_holding_phone = true;
          if (mode == "games")
            m_phone.handle_key (platform::Key::Tab, true, ctx);
          if (mode == "chat") {
            m_phone.send_message ("Hey Freja! Ready for an adventure?", ctx);
            m_phone.tick (2.0f * u::s, ctx);
            m_phone.share_location (ctx);
            m_phone.tick (2.0f * u::s, ctx);
          }
        }
      }
      // MOPPE_TERMINAL=radar|ops|shell|snake|games|track: stage the Programming
      // House computer & radar console for inspection captures.
      if (const char* term_env = moppe::environment ("MOPPE_TERMINAL")) {
        const std::string_view mode (term_env);
        const TerminalContext ctx = terminal_context ();
        if (mode == "track") {
          for (const RadarContact& c : ctx.contacts) {
            if (c.category == RadarCategory::vehicles) {
              apply_terminal_action (m_terminal.lock_contact_by_id (c.id, ctx));
              break;
            }
          }
          m_terminal.tick (0.45f * u::s, ctx);
        } else {
          ProgrammingTerminal::Tab tab = ProgrammingTerminal::Tab::radar;
          if (mode == "ops" || mode == "control")
            tab = ProgrammingTerminal::Tab::ops;
          else if (mode == "shell")
            tab = ProgrammingTerminal::Tab::shell;
          else if (mode == "games")
            tab = ProgrammingTerminal::Tab::games;
          else if (mode == "snake")
            tab = ProgrammingTerminal::Tab::snake;
          m_terminal.open_view (tab, ctx);
          if (tab == ProgrammingTerminal::Tab::radar &&
              !ctx.contacts.empty ()) {
            apply_terminal_action (
              m_terminal.lock_contact_by_id (ctx.contacts.front ().id, ctx));
            m_terminal.tick (0.65f * u::s, ctx);
          } else if (tab == ProgrammingTerminal::Tab::shell) {
            apply_terminal_action (
              m_terminal.execute_shell_command ("status", ctx));
            apply_terminal_action (
              m_terminal.execute_shell_command ("scan", ctx));
          }
        }
      }
    }

    void MoppeGame::start_opening (const char* opening_choice,
                                   bool show_opening) {
      // A screenshot plays a shot list it names (MOPPE_OPENING=file),
      // so that a still can be taken from any pose the grammar writes.
      const char* list = opening_choice;
      std::error_code opening_ec;
      const bool posed = list &&
                         std::filesystem::is_regular_file (list, opening_ec) &&
                         !opening_ec && m_capture.taking_still ();
      const bool automated = (m_capture.taking_still () && !posed) ||
                             !m_demo.options ().name.empty () ||
                             moppe::environment ("MOPPE_WALK");
      const char* customizer_env = moppe::environment ("MOPPE_CUSTOMIZER");
      const bool forced_customizer =
        customizer_env && std::string_view (customizer_env) != "0" &&
        std::string_view (customizer_env) != "off" &&
        std::string_view (customizer_env) != "none";

      auto& customization = logic ().m_customization;
      if (moppe::environment ("MOPPE_CUSTOMIZER_DEMO")) {
        // A second hiker and a red metallic pickup for captures, including
        // companion sessions where we want to tell the two players apart.
        customization.avatar.physique = Physique::Broad;
        customization.avatar.hairstyle = HairStyle::Swept;
        customization.avatar.facial_hair = FacialHair::Moustache;
        customization.avatar.neckerchief = Neckerchief::Honey;
        customization.avatar.eyewear = Eyewear::Shades;
        customization.avatar.skin = 2;
        customization.avatar.hair = 2;
        customization.avatar.cap = 2;
        customization.avatar.jacket = 7;
        customization.avatar.trousers = 1;
        customization.avatar.pack = 3;
        customization.vehicle.starting_vehicle = Machine::pickup;
        VehiclePaint& vp = customization.vehicle.active ();
        vp.paint = 2; // Racing Red
        vp.finish = PaintFinish::Metallic;
        vp.rims = RimStyle::RallyGold;
        vp.touch ();
        m_company.prefer (customization.avatar.nearest_outfit ());
      }

      // Pinned wardrobe for a take, independent of the outfit palette.
      if (const char* cloak = moppe::environment ("MOPPE_CLOAK")) {
        const std::string_view dye = cloak;
        if (dye == "pine")
          customization.avatar.cloak = Cloak::Pine;
        else if (dye == "rust")
          customization.avatar.cloak = Cloak::Rust;
        else if (dye == "saffron")
          customization.avatar.cloak = Cloak::Saffron;
        else if (dye == "off")
          customization.avatar.cloak = Cloak::None;
      }
      if (const char* hair = moppe::environment ("MOPPE_HAIR")) {
        if (std::string_view (hair) == "long")
          customization.avatar.hairstyle = HairStyle::Long;
        else if (std::string_view (hair) == "yule")
          customization.avatar.hairstyle = HairStyle::Yule;
      }
      const char* size = moppe::environment ("MOPPE_AVATAR_SIZE");
      if (size) {
        if (std::string_view (size) == "tiny")
          customization.avatar.size = AvatarSize::Tiny;
        else if (std::string_view (size) == "giant")
          customization.avatar.size = AvatarSize::Giant;
        else if (std::string_view (size) == "10x")
          customization.avatar.size = AvatarSize::Colossal;
      }
      if (const char* who = moppe::environment ("MOPPE_AVATAR")) {
        if (std::string_view (who) == "gardener")
          customization.avatar.kind = AvatarKind::Gardener;
        else if (std::string_view (who) == "santa")
          customization.avatar.kind = AvatarKind::Santa;
        else if (std::string_view (who) == "elf")
          customization.avatar.kind = AvatarKind::Elf;
        else if (std::string_view (who) == "hiker")
          customization.avatar.kind = AvatarKind::Hiker;
      }

      make_room ({}, true);
      // Capture overrides arrive after the initial camera was settled.
      if (size)
        session ().settle_camera (surface ());
      const char* cutscene_env = moppe::environment ("MOPPE_CUTSCENE");
      const bool forced_cutscene =
        cutscene_env && (std::string_view (cutscene_env) == "fire" ||
                         std::string_view (cutscene_env) == "rescue" ||
                         std::string_view (cutscene_env) == "1");
      if (cutscene_env && std::string_view (cutscene_env) == "airmail") {
        start_air_mail ();
      } else if (forced_cutscene) {
        start_rescue_cutscene ();
      } else if (forced_customizer) {
        const CustomizerScreen::Tab initial_tab =
          (customizer_env && std::string_view (customizer_env) == "vehicle")
            ? CustomizerScreen::Tab::Vehicle
            : CustomizerScreen::Tab::Avatar;
        const bool snow = std::string_view (customizer_env) == "santa";
        if (snow)
          customization.avatar.kind = AvatarKind::Santa;
        open_customizer (true, initial_tab);
        if (snow)
          m_customizer.handle_key (platform::Key::C, true, customization);
      } else if (show_opening &&
                 (posed || (!automated && !m_skip_cinematic_requested))) {
        m_opening.start (session (), surface (), m_sky);
        m_live_input.clear ();
      }
    }
  }
}
