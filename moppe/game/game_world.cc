// Activating a generated world: its water, surface, stars, spawn, forest,
// boulders, and mushrooms, uploading it to the renderer once loaded, and the
// sky and weather over it as the day turns.

#include <moppe/environment.hh>
#include <moppe/game/cairn.hh>
#include <moppe/game/game.hh>
#include <moppe/game/memory_report.hh>
#include <moppe/game/place_names.hh>
#include <moppe/game/seed_memory.hh>
#include <moppe/game/surface_presentation.hh>
#include <moppe/game/water_presentation.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/profile.hh>
#include <moppe/terrain/readings.hh>

#include <iomanip>

#ifdef __APPLE__
#include <malloc/malloc.h>
#endif

namespace moppe {
  namespace game {
    namespace {
      // How far apart two places stand on the map, as std::hypot measures.
      meters_t plan_distance (const position_t& from, const position_t& to) {
        const plan_displacement_t apart = plan (from) - plan (to);
        return hypot (x_of (apart), z_of (apart));
      }
    }

    GroundCover MoppeGame::ground_cover (const position_t& at) const {
      const auto read = [&] (auto quantity) {
        return generated_world ().reading<quantity> (at);
      };
      constexpr auto part = proportion[one];
      const proportion_t tread =
        band (0.80f * part, 0.88f * part, read (map::trail_influence));
      const proportion_t bare =
        band (0.50f * part, 0.70f * part, read (map::erosion_exposure));
      const proportion_t wet =
        band (0.45f * part, 0.80f * part, read (map::surface_moisture));
      GroundCover ground;
      ground.snow = world_ground ().snow_cover (plan (at));
      ground.leaves = m_forest.litter_at (plan (at));
      const proportion_t loose = std::max (tread, bare);
      const proportion_t whole = 1.0f * part;
      ground.dust =
        ((0.2f * part + 0.8f * loose) * (whole - 0.6f * wet) *
         (whole - 0.7f * ground.leaves) * (whole - 0.92f * ground.snow))
          .numerical_value_in (one) *
        part;
      ground.dust_color =
        mix_display (DisplayColor (0.56f, 0.53f, 0.43f),
                     DisplayColor (0.60f, 0.52f, 0.40f),
                     loose.numerical_value_in (one) * blend_weight[one]);
      ground.clod_color =
        mix_display (DisplayColor (0.27f, 0.32f, 0.16f),
                     DisplayColor (0.42f, 0.34f, 0.24f),
                     loose.numerical_value_in (one) * blend_weight[one]);
      // Under fallen leaves the wheel digs up dark forest soil.
      ground.clod_color = mix_display (ground.clod_color,
                                       DisplayColor (0.34f, 0.26f, 0.17f),
                                       ground.leaves.numerical_value_in (one) *
                                         blend_weight[one]);
      ground.dust_color =
        mix_display (ground.dust_color,
                     DisplayColor (0.86f, 0.91f, 0.99f),
                     ground.snow.numerical_value_in (one) * blend_weight[one]);
      ground.clod_color =
        mix_display (ground.clod_color,
                     DisplayColor (0.76f, 0.84f, 0.95f),
                     ground.snow.numerical_value_in (one) * blend_weight[one]);
      return ground;
    }

    void MoppeGame::build_home_base_marker () {
      m_home_base_marker.clear ();
      build_cairn (m_home_base_marker,
                   m_home_base_position,
                   world_ground ().trail_heading (),
                   static_cast<std::uint32_t> (recipe ().seed ().value),
                   world_ground ().elevation_field ());
    }

    void MoppeGame::activate_completed_world (
      std::unique_ptr<GeneratedWorld> completed) {
      MOPPE_PROFILE_ZONE ("MoppeGame::activate_completed_world");
      if (!completed)
        throw std::logic_error ("no completed world to activate");

      // Keep the outgoing session and world alive until the new session has
      // bound to the completed world. The session owns every direct
      // terrain/surface borrower, so it must retire before its old world.
      std::unique_ptr<GeneratedWorld> retired_world =
        std::move (m_generated_world);
      std::unique_ptr<GameSession> retired_session = std::move (m_session);
      m_generated_world = std::move (completed);
      m_params = m_generated_world->params ();
      m_land_relief = terrain::measure_climatic_relief (
        surface (), terrain::surface_elevation_point (world ().water_level));
      m_snow_revision = 0;
      m_recipe = m_generated_world->recipe ();
      // Before the session places anything: its bodies stand on the
      // roads and on frozen high-elevation lake ice.
      mov::attach_roads (surface (), &m_generated_world->road_surface ());
      {
        const GeneratedWorld* gen = m_generated_world.get ();
        const map::SurfaceGeometry* surf = &surface ();
        const terrain::SurfaceElevation freeze_y =
          terrain::surface_elevation_point (world ().water_level +
                                            0.62f * m_land_relief);
        const terrain::SurfaceElevation no_ice =
          terrain::surface_elevation_point (-1e30f * u::m);
        mov::attach_ice (
          *surf,
          [gen, surf, freeze_y, no_ice] (
            plan_position_t pt) -> terrain::SurfaceElevation {
            const position_t where = at_height (pt, 0.0f * u::m);
            const terrain::SurfaceElevation field =
              spatial::sample<terrain::surface_elevation> (*surf, where);
            if (field < freeze_y - 30.0f * u::m)
              return no_ice;
            const terrain::WaterView water = gen->water_view ();
            if (!water)
              return no_ice;
            const terrain::SurfaceElevation level =
              water.sample<terrain::surface_elevation> (where);
            if (level <= field || level < freeze_y)
              return no_ice;
            const speed_t flow_speed =
              length (plan (water.sample<terrain::water_velocity> (where)
                              .numerical_value_in (u::m / u::s))) *
              u::m / u::s;
            if (flow_speed >= 0.15f * u::m / u::s)
              return no_ice;
            return level;
          });
      }
      m_session = std::make_unique<GameSession> (world (), surface ());
      retired_session.reset ();
      retired_world.reset ();
      m_heads_up.map.forget ();
      m_place_names =
        name_places (m_generated_world->roads (),
                     static_cast<std::uint32_t> (m_recipe.seed ().value));
      const terrain::TerrainDomain& domain = surface ().domain ();
      m_signs.plan (m_generated_world->roads (),
                    plan_extent (domain.period_x (), domain.period_z ()));
    }

    void MoppeGame::prepare_world_water () {
      MOPPE_PROFILE_ZONE ("startup.prepare_world_water");
      render::Renderer& r = *m_renderer;
      // Horizontal water was prepared with the world on the loading worker.
      // The render handoff builds only the few vertical nickpoint curtains,
      // never a dense mesh along every river reach.
      m_waterfall_surface.rebuild (r, surface (), generated_world ().rivers ());
      m_bridges.rebuild (r,
                         surface (),
                         generated_world ().roads (),
                         generated_world ().road_surface ());
    }

    void MoppeGame::prepare_world_surface () {
      MOPPE_PROFILE_ZONE ("startup.prepare_world_surface");
      session ().bike ().set_water_level (world ().water_level);
    }

    void MoppeGame::place_stars_and_player () {
      MOPPE_PROFILE_ZONE ("startup.place_stars_and_player");
      session ().stars ().generate (surface (), world (), 80);
      m_sky.begin (logic (),
                   static_cast<std::uint32_t> (recipe ().seed ().value));
      m_company.forget ();
      const position_t home = world_ground ().trail_cell (
        generated_world ().trails ().plan.home_base);
      m_home_base_position = home;
      build_home_base_marker ();
      // Eight metres back down the trail, a little above its ground.
      const direction_t heading = world_ground ().trail_heading ();
      const plan_position_t spawn =
        plan (home - quantity_cast<isq::position_vector> (
                       along (heading, 8.0f * u::m)));
      m_spawn_position = terrain::at_elevation (
        spawn, world_ground ().elevation (spawn) + 1.2f * u::m);
      m_initial_spawn = m_spawn_position;
      session ().bike ().reset (position_value (m_spawn_position));
      session ().bike ().set_heading (direction_value (heading));
      const char* demo = moppe::environment ("MOPPE_DEMO");
      if (demo && std::string_view (demo) == "forest")
        move_spawn_to_forest ();
      // It is a walking game first: the rider stands beside the parked
      // bike. The demo autopilot still starts riding, unless a scripted
      // walk (MOPPE_WALK) asks for the feet.
      if (!demo || moppe::environment ("MOPPE_WALK")) {
        session ().start_on_foot ();
        // Scripted walks can watch from behind or in front of the figure.
        if (const char* view = moppe::environment ("MOPPE_WALK_CAMERA")) {
          const std::string_view name (view);
          if (name == "chase" || name == "side")
            logic ().m_cam_mode = CAM_CHASE;
          else if (name == "front")
            logic ().m_cam_mode = CAM_FRONT;
          else if (name == "eyes")
            logic ().m_cam_mode = CAM_HELMET;
          // And riding too, after getting on (the bus-ride script's).
          logic ().m_ride_cam = logic ().m_cam_mode;
        }
      }
      // MOPPE_DEMO=jeep, tractor, caddy, mountain_bike, or long_john: the
      // autopilot drives that instead.
      if (demo && logic ().m_doing == Doing::driving (Machine::bike)) {
        if (std::string_view (demo) == "jeep")
          session ().set_mode (Doing::driving (Machine::jeep));
        else if (std::string_view (demo) == "tractor")
          session ().set_mode (Doing::driving (Machine::tractor));
        else if (std::string_view (demo) == "caddy")
          session ().set_mode (Doing::driving (Machine::caddy));
        else if (std::string_view (demo) == "mountain_bike")
          session ().set_mode (Doing::driving (Machine::mountain_bike));
        else if (std::string_view (demo) == "long_john")
          session ().set_mode (Doing::driving (Machine::long_john));
      }
    }

    void MoppeGame::move_spawn_to_forest () {
      // The fullest 40-metre cell of the forest plan's conifers.
      const ForestPlan& plan = generated_world ().forest ();
      constexpr meters_t cell = 40.0f * u::m;
      // Whole cells along a span.
      const auto cells = [&] (meters_t span) {
        return static_cast<int> ((span / cell).numerical_value_in (one));
      };
      const int nx = std::max (1, cells (extent_value (plan.period)[0] * u::m));
      const int nz = std::max (1, cells (extent_value (plan.period)[2] * u::m));
      std::vector<int> conifers (static_cast<std::size_t> (nx) * nz, 0);
      for (const ForestSite& site : plan.sites) {
        if (site.form != ForestForm::Conifer)
          continue;
        const plan_position_t at = moppe::plan (site.position);
        const int x = std::clamp (cells (x_of (at)), 0, nx - 1);
        const int z = std::clamp (cells (z_of (at)), 0, nz - 1);
        ++conifers[static_cast<std::size_t> (z) * nx + x];
      }
      const auto densest =
        std::max_element (conifers.begin (), conifers.end ()) -
        conifers.begin ();
      const plan_position_t spot =
        plan_position ((static_cast<float> (densest % nx) + 0.5f) * cell,
                       (static_cast<float> (densest / nx) + 0.5f) * cell);
      m_spawn_position = terrain::at_elevation (
        spot, world_ground ().elevation (spot) + 1.2f * u::m);
      session ().bike ().reset (position_value (m_spawn_position));
      std::cerr << "forest demo: densest conifer stand at "
                << position_value (m_spawn_position) << " ("
                << conifers[densest] << " spruce in 40 m)\n";
    }

    void MoppeGame::grow_global_forest () {
      MOPPE_PROFILE_ZONE ("startup.build_global_forest");
      // Nothing grows where the places stand, nor on a road.
      ForestPlan plan = m_generated_world->take_forest_plan ();
      std::erase_if (plan.sites, [this] (const ForestSite& site) {
        return cleared (m_places.layout, site.position) ||
               world_ground ().on_road (
                 moppe::plan (site.position), 0.6f * u::m, true);
      });
      m_forest.rebuild (*m_renderer, plan);
      std::cerr << "global forest: " << m_forest.tree_count ()
                << " canopy representatives, "
                << m_forest.resident_bytes () / (1024 * 1024)
                << " MB resident\n";
    }

    void MoppeGame::scatter_boulders () {
      MOPPE_PROFILE_ZONE ("startup.scatter_boulders");
      const meters_t sea_level = world ().water_level;
      // The land's own relief over the sea, never under a metre.
      const meters_t relief = terrain::measure_climatic_relief (
        surface (), terrain::surface_elevation_point (sea_level));
      const auto start = std::chrono::steady_clock::now ();
      BoulderPlan plan =
        plan_boulders (surface (),
                       generated_world ().readings (),
                       generated_world ().water_surface (),
                       generated_world ().rivers (),
                       recipe ().seed ().value ^ 0x6b0d1e55U,
                       terrain::surface_elevation_point (sea_level),
                       relief);
      std::cerr << "moppe: boulder plan: "
                << std::chrono::duration_cast<std::chrono::milliseconds> (
                     std::chrono::steady_clock::now () - start)
                     .count ()
                << " ms" << std::endl;
      // Loose rock is cleared from where the places stand and off the
      // roads; the stones laid across running water stay, under the
      // bridges too.
      std::erase_if (plan.sites, [this] (const BoulderSite& site) {
        return !site.solid &&
               (cleared (m_places.layout, site.centre) ||
                world_ground ().on_road (
                  moppe::plan (site.centre), site.radius, false));
      });
      m_boulders.rebuild (*m_renderer, plan);
      // Where to cross a river dry-shod, for whoever wants to find one.
      const position_t spawn = m_spawn_position;
      const auto nearest = std::ranges::min_element (
        plan.crossings, {}, [&] (const StoneCrossing& crossing) {
          return plan_distance (crossing.from, spawn);
        });
      if (nearest != plan.crossings.end ()) {
        const plan_position_t at = moppe::plan (nearest->from);
        std::cerr << "moppe: stepping stones: " << plan.crossings.size ()
                  << " crossings, the nearest "
                  << meters_value (plan_distance (nearest->from, spawn))
                  << " m from the spawn, at " << meters_value (x_of (at)) << ' '
                  << meters_value (z_of (at)) << std::endl;
      }
    }

    void MoppeGame::grow_mushrooms () {
      MOPPE_PROFILE_ZONE ("startup.grow_mushrooms");
      m_mushrooms.rebuild (
        plan_mushrooms (generated_world ().forest (),
                        surface (),
                        generated_world ().readings (),
                        generated_world ().water_surface (),
                        recipe ().seed ().value ^ 0x3c5f00d5U,
                        world ().water_level,
                        m_home_base_position));
      if (const auto first =
            m_mushrooms.nearest (m_spawn_position, 400.0f * u::m)) {
        const position_t at = m_mushrooms.base_near (*first, m_spawn_position);
        const position_t spawn = m_spawn_position;
        std::cerr << "moppe: nearest mushrooms ("
                  << mushroom_plural (m_mushrooms.site (*first).kind) << ") "
                  << meters_value (plan_distance (at, spawn))
                  << " m from the spawn" << std::endl;
        // The foraging script starts a few steps from them.
        const char* walk = moppe::environment ("MOPPE_WALK");
        if (walk &&
            (std::string_view (walk) == "forage" ||
             std::string_view (walk) == "supper") &&
            logic ().m_doing == Doing::on_foot ()) {
          // Levelled, then normalized as a vector of the world.
          Vec3 level = displacement_value (spawn - at);
          level[1] = 0.0f;
          const direction_t away = unit_direction (
            length2 (level) > 1e-4f ? normalized (level) : Vec3 (1, 0, 0));
          const plan_position_t stand =
            moppe::plan (at + quantity_cast<isq::position_vector> (
                                along (away, 4.0f * u::m)));
          session ().walker ().spawn (
            terrain::at_elevation (
              stand, world_ground ().elevation (stand) + 0.1f * u::m),
            -away);
          logic ().m_fp_eye = session ().walker ().eye_position ();
        }
      }
    }

    void MoppeGame::settle_obstacles (bool with_places) {
      if (with_places) {
        m_trunk_field.append_trunks (m_places.landscape.colliders ());
        m_trunk_field.append_trunks (bus_stop_colliders (m_places.bus));
        return;
      }
      std::vector<mov::Trunk> obstacles;
      obstacles.reserve (m_forest.tree_count () +
                         m_boulders.colliders ().size ());
      obstacles.insert (obstacles.end (),
                        m_forest.trunks ().begin (),
                        m_forest.trunks ().end ());
      obstacles.insert (obstacles.end (),
                        m_boulders.colliders ().begin (),
                        m_boulders.colliders ().end ());
      const spatial_extent_t& period = generated_world ().forest ().period;
      m_trunk_field.set_trunks (std::move (obstacles),
                                plan_extent (extent_value (period)[0] * u::m,
                                             extent_value (period)[2] * u::m));
      if (m_trunk_field.trunk_count ())
        std::cerr << "moppe: obstacle colliders: "
                  << m_trunk_field.trunk_count ()
                  << " (Box3D, streamed around the rider)" << std::endl;
    }

    void MoppeGame::finish_loading (render::Renderer& r,
                                    std::unique_ptr<GeneratedWorld> completed) {
      MOPPE_PROFILE_ZONE ("MoppeGame::finish_loading");
      activate_completed_world (std::move (completed));
      m_company_world_tag = generated_world ().world_tag ();
      const WorldSummary summary = this_world_summary ();
      std::cerr << "moppe: world: seed=" << summary.seed << ' '
                << terrain::profile_id (recipe ().generation_profile ()) << ' '
                << summary.resolution << ' ' << (summary.extent_hm / 10) << '.'
                << (summary.extent_hm % 10) << "km backend="
                << terrain::backend_name (
                     generated_world ().evolution_backend ())
                << " land=v" << summary.land_version << " cache=v"
                << summary.cache_version << " tag=0x" << std::hex
                << std::setw (8) << std::setfill ('0') << summary.tag
                << std::dec << '\n';
      if (m_company.link)
        m_company.link->set_world (summary);
      log_memory_phase ("activate.start");
      prepare_world_water ();
      prepare_world_surface ();
      place_stars_and_player ();
      m_places.plan (world_ground (),
                     session (),
                     static_cast<std::uint32_t> (recipe ().seed ().value),
                     m_place_names);
      log_memory_phase ("activate.places_plan");
      // Finish every reader of the full build-time fields (readings, water
      // sheets, normals, hydrology) before entering play fields so we do not
      // overlap multi-GiB build columns with the GPU forest and obstacles.
      scatter_boulders ();
      log_memory_phase ("activate.boulders");
      grow_mushrooms ();
      log_memory_phase ("activate.mushrooms");
      const char* opening_choice = moppe::environment ("MOPPE_OPENING");
      const bool flight_opening =
        opening_choice && (std::string_view (opening_choice) == "flight" ||
                           std::string_view (opening_choice) == "river");
      if (flight_opening)
        m_opening.plan (generated_world (),
                        world_ground (),
                        m_sky.sky (),
                        session (),
                        m_home_base_position,
                        m_spawn_position);
      // The chart in the HUD's corner wants the map from the first frame of
      // play. Paint it before terrain upload so its temporary ink layers do
      // not overlap with Metal terrain texture staging.
      m_heads_up.paint_map (r, generated_world ());
      log_memory_phase ("activate.after_paint_map");
      log_memory_phase ("activate.before_upload_terrain");
      upload_world_terrain (r);
      log_memory_phase ("activate.after_upload_terrain");
      m_generated_world->enter_play_fields ();
      log_memory_phase ("activate.after_enter_play_fields");
      grow_global_forest ();
      log_memory_phase ("activate.forest");
      settle_obstacles (false);
      m_forest.release_trunks ();
      m_boulders.release_colliders ();
      log_memory_phase ("activate.obstacles_1");
      m_places.build (m_renderer, world_ground ());
      if (m_renderer)
        settle_obstacles (true);
      log_memory_phase ("activate.places_and_obstacles");
      m_places.let_out_animals (
        world_ground (), session (), m_home_base_position, m_spawn_position);
      m_parking.park_jeep (parking_lot ());
      m_parking.park_tractor (parking_lot ());
      m_parking.park_mountain_bike (parking_lot ());
      m_parking.park_long_john (parking_lot ());
      m_parking.park_helicopter (parking_lot ());
      // MOPPE_DEMO=boat: the autopilot takes the boat out instead, and
      // MOPPE_WALK=boat-fish takes it out to fish.
      const char* demo_name = moppe::environment ("MOPPE_DEMO");
      const char* walk_name = moppe::environment ("MOPPE_WALK");
      const bool boat_demo =
        (demo_name && std::string_view (demo_name) == "boat") ||
        (walk_name && std::string_view (walk_name) == "boat-fish");
      m_parking.park_boat (parking_lot (), boat_demo);
      // MOPPE_DEMO=jet_ski: the autopilot rides the jet ski out instead.
      const bool jet_ski_demo =
        demo_name && std::string_view (demo_name) == "jet_ski";
      m_parking.park_jet_ski (parking_lot (), jet_ski_demo);
      m_parking.park_caddy (parking_lot ());
      m_parking.park_snowmobile (parking_lot ());
      m_parking.park_fire_truck (parking_lot ());
      m_parking.park_pickup (parking_lot ());
      m_parking.park_harvester (parking_lot ());
      m_parking.park_rally_car (parking_lot ());
      m_water_cannon.clear ();
      m_fire_hose.clear ();
      m_heli_bucket.clear ();
      m_hose_spray_armed = true;
      m_fire_truck_equip = FireTruckEquip {};
      m_harvester_equip = HarvesterEquip {};
      m_rally_car_equip = RallyCarEquip {};
      m_wildfire.seed_outbreaks (
        world_ground (),
        m_trunk_field,
        m_spawn_position,
        static_cast<std::uint32_t> (recipe ().seed ().value));
      if (demo_name && std::string_view (demo_name) == "fire_truck") {
        // Stage a dramatic live firefighting scene right ahead of the truck.
        const mov::Car& truck = session ().fire_truck ();
        const position_t ahead =
          truck.position () + quantity_cast<isq::position_vector> (
                                along (truck.forward (), 28.0f * u::m));
        m_wildfire.clear ();
        m_wildfire.ignite_near (
          world_ground (), m_trunk_field, ahead, 24.0f * u::m, 6);
        m_fire_truck_equip.lights_on = true;
        m_fire_truck_equip.spraying = true;
        m_fire_truck_equip.cannon_yaw = 0.0f * u::rad;
        m_fire_truck_equip.cannon_pitch = 0.16f * inclination[u::rad];
        if (!m_wildfire.trees ().empty ()) {
          const displacement_t to = quantity_cast<isq::displacement> (
            m_wildfire.trees ().front ().root - truck.position ());
          const direction_t fwd = truck.forward ();
          const direction_t left = truck.left ();
          const meters_t along_f =
            (static_cast<float> (displacement_value (to)[0]) *
               static_cast<float> (direction_value (fwd)[0]) +
             static_cast<float> (displacement_value (to)[2]) *
               static_cast<float> (direction_value (fwd)[2])) *
            u::m;
          const meters_t along_l =
            (static_cast<float> (displacement_value (to)[0]) *
               static_cast<float> (direction_value (left)[0]) +
             static_cast<float> (displacement_value (to)[2]) *
               static_cast<float> (direction_value (left)[2])) *
            u::m;
          const meters_t horiz =
            std::max (4.0f * u::m, libm::hypot (along_f, along_l));
          const meters_t dy =
            (static_cast<float> (displacement_value (to)[1]) + 2.8f - 2.95f) *
            u::m;
          const seconds_t flight = horiz / (33.0f * (u::m / u::s));
          const meters_t drop = 0.5f * 9.81f * seconds_value (flight) *
                                seconds_value (flight) * u::m;
          m_fire_truck_equip.cannon_yaw =
            -libm::atan2 (along_l, std::max (1.0f * u::m, along_f));
          m_fire_truck_equip.cannon_pitch =
            radians_value (libm::atan2 (dy + drop, horiz)) *
            inclination[u::rad];
        }
        session ().set_mode (Doing::driving (Machine::fire_truck));
        logic ().m_cam_mode = CAM_CHASE;
      }
      if (demo_name && (std::string_view (demo_name) == "fire_hose" ||
                        std::string_view (demo_name) == "pogo_hose")) {
        const bool on_pogo = std::string_view (demo_name) == "pogo_hose";
        const mov::Car& truck = session ().fire_truck ();
        const position_t reel = session ().fire_hose_reel ();
        const direction_t back = -truck.forward ();
        const direction_t left = truck.left ();
        const position_t stand_raw =
          reel + quantity_cast<isq::position_vector> (
                   along (back, 7.5f * u::m) + along (left, 3.0f * u::m));
        const plan_position_t stand_plan = plan (stand_raw);
        const position_t stand = terrain::at_elevation (
          stand_plan, world_ground ().elevation (stand_plan) + 0.08f * u::m);
        const position_t fire_spot =
          stand + quantity_cast<isq::position_vector> (
                    along (back, 16.0f * u::m) + along (left, 4.0f * u::m));
        m_wildfire.clear ();
        m_wildfire.ignite_near (
          world_ground (), m_trunk_field, fire_spot, 28.0f * u::m, 6);
        direction_t face = back;
        if (!m_wildfire.trees ().empty ()) {
          const displacement_t to = quantity_cast<isq::displacement> (
            m_wildfire.trees ().front ().root - stand);
          const displacement_t level = displacement (Vec3 (
            displacement_value (to)[0], 0.0f, displacement_value (to)[2]));
          if (level.magnitude () > 0.01f * u::m)
            face = direction_of (level);
        }
        session ().set_mode (Doing::on_foot ());
        session ().walker ().spawn (stand, face);
        if (on_pogo) {
          mount_pogo (session ());
          session ().pogo ().add_velocity (velocity (Vec3 (0.0f, 8.5f, 0.0f)));
        }
        logic ().m_fire_hose = true;
        logic ().m_fire_hose_spraying = true;
        logic ().m_fire_hose_aim = face;
        m_fire_truck_equip.lights_on = true;
        logic ().m_cam_mode = CAM_CHASE;
        session ().settle_camera (surface ());
      }
      if (demo_name && std::string_view (demo_name) == "snowmobile") {
        session ().set_mode (Doing::driving (Machine::snowmobile));
        logic ().m_cam_mode = CAM_CHASE;
      }
      if (demo_name && (std::string_view (demo_name) == "pickup" ||
                        std::string_view (demo_name) == "pickup_jeep")) {
        session ().set_mode (Doing::driving (Machine::pickup));
        if (std::string_view (demo_name) == "pickup_jeep") {
          const position_t behind = session ().pickup ().point (
            displacement (Vec3 (0.0f, 0.0f, -4.5f)));
          session ().jeep ().place (behind, session ().pickup ().forward ());
          load_jeep_in_pickup (session ());
        }
        logic ().m_cam_mode = CAM_CHASE;
      }
      if (demo_name && std::string_view (demo_name) == "harvester") {
        session ().set_mode (Doing::driving (Machine::harvester));
        const mov::Car& h = session ().harvester ();
        m_harvester_equip.lights_on = true;
        m_harvester_equip.cutting = false;
        m_harvester_equip.crane_yaw = 0.22f * u::rad;
        m_harvester_equip.boom_pitch = 0.16f * u::rad;
        m_harvester_equip.stick_pitch = 0.10f * u::rad;
        // Stage a freshly felled tree held in the grapple claws, 3 stacked cut
        // logs cradled on the rear timber bunk, and a fresh cut stump ahead!
        m_harvester_equip.held_tree = CarriedTree {
          .length = 5.2f * u::m,
          .radius = 0.22f * u::m,
          .species = 2,
        };
        m_harvester_equip.bunk_logs = {
          { .length = 4.6f * u::m, .radius = 0.18f * u::m, .species = 2 },
          { .length = 4.6f * u::m, .radius = 0.18f * u::m, .species = 1 },
          { .length = 4.6f * u::m, .radius = 0.17f * u::m, .species = 0 },
        };
        const position_t stump_spot =
          h.point (displacement (Vec3 (1.2f, 0.0f, 5.4f)));
        const plan_position_t sp = plan (stump_spot);
        m_harvester_equip.stumps.push_back (CutStump {
          .root = at_height (
            sp,
            terrain::surface_elevation_value (world_ground ().elevation (sp)) *
              u::m),
          .radius = 0.24f * u::m,
          .species = 2,
        });
        logic ().m_cam_mode = CAM_CHASE;
      }
      if (demo_name && std::string_view (demo_name) == "rally_car") {
        session ().set_mode (Doing::driving (Machine::rally_car));
        m_rally_car_equip.lights_on = true;
        m_rally_car_equip.turbo = true;
        logic ().m_cam_mode = CAM_CHASE;
      }
      if (demo_name && std::string_view (demo_name) == "water_filter") {
        session ().start_on_foot ();
        const plan_position_t spot = world_ground ().open_near (
          plan (m_spawn_position), 2.0f * u::m, 1.0f * u::m, 12.0f * u::m);
        const meters_t gy =
          terrain::surface_elevation_value (world_ground ().elevation (spot)) *
          u::m;
        session ().walker ().spawn (at_height (spot, gy + 0.05f * u::m),
                                    world_ground ().trail_heading ());
        Canteen& c = logic ().m_canteen;
        c.state = Canteen::State::filtering;
        c.filter_started = logic ().m_total_time - 1.6 * si::second;
        c.filter_progress = 0.58f * proportion[one];
        c.note = Canteen::Note::filtering_started;
        c.note_time = logic ().m_total_time;
        logic ().m_cam_mode = CAM_FRONT;
        session ().settle_camera (surface ());
      }
      if (demo_name && std::string_view (demo_name) == "f5_foot") {
        session ().start_on_foot ();
        logic ().m_cam_mode = CAM_HELMET;
        logic ().m_look_pitch = -0.95f * inclination[u::rad];
        session ().settle_camera (surface ());
      }
      if (demo_name && std::string_view (demo_name) == "f5_pickup") {
        session ().set_mode (Doing::driving (Machine::pickup));
        logic ().m_cam_mode = CAM_HELMET;
        logic ().m_look_pitch = -0.55f * inclination[u::rad];
        session ().settle_camera (surface ());
      }
      // A demo already at the wheel of a machine just parked follows it.
      if (logic ().m_doing != Doing::on_foot () &&
          logic ().m_doing != Doing::driving (Machine::bike))
        session ().settle_camera (surface ());
      if (boat_demo || jet_ski_demo) {
        session ().set_mode (boat_demo ? Doing::driving (Machine::boat)
                                       : Doing::driving (Machine::jet_ski));
        logic ().m_cam_mode = CAM_CHASE;
        session ().settle_camera (surface ());
      }
      game::stage_rescue (session (), world_ground ());
      // MOPPE_DEMO=helicopter: the autopilot takes it up instead, hooks
      // the jeep, parked beside it, on its line, and flies it off.
      if (const char* demo = moppe::environment ("MOPPE_DEMO");
          demo && std::string_view (demo) == "helicopter") {
        const mov::Helicopter& heli = session ().helicopter ();
        session ().jeep ().place (
          heli.point (displacement (Vec3 (6.0f, 0.0f, 0.0f))), heli.forward ());
        session ().set_mode (Doing::driving (Machine::helicopter));
        logic ().m_cam_mode = CAM_CHASE;
      }
      if (const char* demo = moppe::environment ("MOPPE_DEMO");
          demo && (std::string_view (demo) == "heli_scoop" ||
                   std::string_view (demo) == "heli_water")) {
        const bool scooping = std::string_view (demo) == "heli_scoop";
        mov::Helicopter& heli = session ().helicopter ();
        const WorldGround wg = world_ground ();
        position_t hover_at = heli.position ();
        direction_t heading = heli.forward ();
        if (scooping) {
          // Find deep open water near the boat's mooring so the slung Bambi
          // bucket dips directly into the lake/fjord and kicks up spray.
          const mov::Boat& boat = session ().boat ();
          plan_position_t best_wp = plan (boat.position ());
          meters_t best_depth =
            wg.water_depth (best_wp).numerical_value_in (u::m) * u::m;
          for (int k = 0; k < 16; ++k) {
            const radians_t ang =
              (static_cast<float> (k) / 16.0f * PI2) * u::rad;
            const plan_position_t cand =
              plan_position (meters_value (x_of (plan (boat.position ()))) +
                               35.0f * libm::cos (ang),
                             meters_value (z_of (plan (boat.position ()))) +
                               35.0f * libm::sin (ang));
            const meters_t d =
              wg.water_depth (cand).numerical_value_in (u::m) * u::m;
            if (d > best_depth && !wg.frozen_water (cand)) {
              best_depth = d;
              best_wp = cand;
            }
          }
          const meters_t water_y =
            terrain::surface_elevation_value (wg.still_water (best_wp)) * u::m;
          hover_at = position (Vec3 (meters_value (x_of (best_wp)),
                                     meters_value (water_y + 7.45f * u::m),
                                     meters_value (z_of (best_wp))));
          heading = boat.forward ();
        } else {
          // Fly straight over the blazing forest stand near the trailhead,
          // dropping a torrential curtain of water directly onto the flames.
          position_t fire_center =
            heli.position () + quantity_cast<isq::position_vector> (
                                 along (heli.forward (), 34.0f * u::m));
          if (!m_wildfire.trees ().empty ()) {
            fire_center = m_wildfire.trees ().front ().root;
          } else {
            m_wildfire.ignite_near (
              wg, m_trunk_field, fire_center, 40.0f * u::m, 8);
            if (!m_wildfire.trees ().empty ())
              fire_center = m_wildfire.trees ().front ().root;
          }
          const plan_position_t fp = plan (fire_center);
          const meters_t ground_y =
            terrain::surface_elevation_value (wg.elevation (fp)) * u::m;
          const position_t approach =
            position (Vec3 (meters_value (x_of (fp)),
                            meters_value (ground_y + 21.0f * u::m),
                            meters_value (z_of (fp)))) -
            quantity_cast<isq::position_vector> (along (heading, 5.0f * u::m));
          hover_at = approach;
        }
        heli.place (hover_at, heading);
        mov::Helicopter::State hs = heli.state ();
        hs.body.position = position_value (hover_at);
        hs.body.linear_velocity = scooping ? direction_value (heading) * 3.5f
                                           : direction_value (heading) * 6.0f;
        hs.rotor = 1.0f * proportion[one];
        hs.parked = false;
        hs.grounded = false;
        hs.asleep = false;
        heli.restore (hs);
        const position_t hook = heli.point (sling_hook ());
        const proportion_t init_fill =
          (scooping ? 0.35f : 1.0f) * proportion[one];
        m_heli_bucket.place (hook, heli.velocity (), init_fill, !scooping);
        logic ().m_heli_bucket = true;
        logic ().m_heli_bucket_fill = init_fill;
        logic ().m_heli_bucket_dumping = !scooping;
        logic ().m_heli_bucket_scooping = scooping;
        logic ().m_heli_bucket_pos = m_heli_bucket.position_of_bucket ();
        session ().set_mode (Doing::driving (Machine::helicopter));
        logic ().m_cam_mode = CAM_CHASE;
        session ().settle_camera (surface ());
      }
      m_walk.stage (script_stage ());
      // MOPPE_MAP=whole|near: the map unfolded from the start, for a
      // capture of it.
      if (const char* map = moppe::environment ("MOPPE_MAP"))
        m_heads_up.map.show (std::string_view (map) == "near"
                               ? MapSheet::View::Near
                               : MapSheet::View::Whole);
      // The mouse looks around during play; M unfolds the map and frees it.
      sync_pointer_capture ();
      if (!flight_opening)
        m_opening.plan (generated_world (),
                        world_ground (),
                        m_sky.sky (),
                        session (),
                        m_home_base_position,
                        m_spawn_position);
      remember_seed (world (),
                     recipe ().generation_profile (),
                     static_cast<int> (recipe ().seed ().value));
      m_generated_world->enter_play ();
      log_memory_phase ("activate.after_enter_play");
#ifdef __APPLE__
      // The allocator can cache several GiB of empty generation buffers.
      // Request reclamation at the transition from loading to play.
      malloc_zone_pressure_relief (nullptr, 0);
      log_memory_phase ("activate.after_pressure_relief");
#endif
      m_ready = true;
      if (m_pending_multiplayer) {
        connect_multiplayer (*m_pending_multiplayer);
        m_pending_multiplayer.reset ();
      }
      // Play's first frame is a cut from the loading screen's sky: its
      // history must not smear in.
      r.reset_temporal_state ();
      MOPPE_PROFILE_PLOT ("startup.ready", 1);
      std::cerr << "moppe: world ready "
                << seconds_value (m_loading.status ().elapsed)
                << " s after loading began" << std::endl;

      // A screenshot plays a shot list it names (MOPPE_OPENING=file),
      // so that a still can be taken from any pose the grammar writes.
      const char* list = moppe::environment ("MOPPE_OPENING");
      const bool posed = list && std::filesystem::is_regular_file (list) &&
                         m_capture.taking_still ();
      const bool automated = (m_capture.taking_still () && !posed) ||
                             moppe::environment ("MOPPE_DEMO") ||
                             moppe::environment ("MOPPE_WALK");
      const char* customizer_env = moppe::environment ("MOPPE_CUSTOMIZER");
      const bool forced_customizer =
        customizer_env && std::string_view (customizer_env) != "0" &&
        std::string_view (customizer_env) != "off" &&
        std::string_view (customizer_env) != "none";
      const bool disabled_customizer =
        customizer_env && (std::string_view (customizer_env) == "0" ||
                           std::string_view (customizer_env) == "off" ||
                           std::string_view (customizer_env) == "none");
      const bool opening_none = list && std::string_view (list) == "none";

      if (moppe::environment ("MOPPE_CUSTOMIZER_DEMO")) {
        // Stage a distinctive custom look (custom jacket/cap/hair + customized
        // racing-red metallic pickup with gold rims) for visual verification.
        m_customization.avatar.skin = 2;
        m_customization.avatar.hair = 2;
        m_customization.avatar.cap = 2;
        m_customization.avatar.jacket = 7;
        m_customization.avatar.trousers = 1;
        m_customization.avatar.pack = 3;
        m_customization.vehicle.starting_vehicle = Machine::pickup;
        VehiclePaint& vp = m_customization.vehicle.active ();
        vp.paint = 2; // Racing Red
        vp.finish = PaintFinish::Metallic;
        vp.rims = RimStyle::RallyGold;
        vp.touch ();
        m_company.outfit = m_customization.avatar.nearest_outfit ();
      }

      if (forced_customizer ||
          (!posed && !automated && !opening_none && !disabled_customizer)) {
        const CustomizerScreen::Tab initial_tab =
          (customizer_env && std::string_view (customizer_env) == "vehicle")
            ? CustomizerScreen::Tab::Vehicle
            : CustomizerScreen::Tab::Avatar;
        open_customizer (true, initial_tab);
      } else if (posed || (!automated && !m_skip_cinematic_requested)) {
        m_opening.start (session (), surface (), m_sky);
        m_live_input.clear ();
      }
    }

    void MoppeGame::upload_world_terrain (render::Renderer& r) {
      MOPPE_PROFILE_ZONE ("startup.upload_world_terrain");
      m_terrain.setup (r,
                       surface (),
                       world (),
                       m_graphics,
                       &generated_world ().water_surface ());
      const terrain::RoadSurface& roads = generated_world ().road_surface ();
      r.set_roads (
        { .segment_rows = roads.segment_rows (),
          .index = roads.index (),
          .buckets_x = roads.buckets_x (),
          .buckets_z = roads.buckets_z (),
          .half_width = meters_value (roads.formation ().half_width),
          .shoulder = meters_value (roads.formation ().shoulder),
          .crown = roads.formation ().crown.numerical_value_in (one),
          .blend = meters_value (terrain::RoadSurface::blend),
          .cut_slope = roads.formation ().cut_slope.numerical_value_in (one),
          .fill_slope =
            roads.formation ().fill_slope.numerical_value_in (one) });
      // The typed water and ground presentations can upload only after
      // set_terrain has established the texture dimensions.
      upload_water (r,
                    generated_world ().water_surface (),
                    spatial::get<terrain::surface_elevation> (surface ()),
                    world ().water_level,
                    world ().map_size);
      upload_surface_readings (r,
                               surface (),
                               generated_world ().readings (),
                               generated_world ().water_surface ());
    }
  }
}
