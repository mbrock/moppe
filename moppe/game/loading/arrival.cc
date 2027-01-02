// The owner thread presents each stage and joins outstanding survey work.

#include <moppe/environment.hh>
#include <moppe/game/actor_models.hh>
#include <moppe/game/boatyard.hh>
#include <moppe/game/demo_staging.hh>
#include <moppe/game/game.hh>
#include <moppe/game/garage_slab.hh>
#include <moppe/game/guest_book.hh>
#include <moppe/game/market.hh>
#include <moppe/game/memory_report.hh>
#include <moppe/game/pier_ledger.hh>
#include <moppe/game/range_obstacles.hh>
#include <moppe/game/river_stones.hh>
#include <moppe/game/sauna_model.hh>
#include <moppe/game/seed_memory.hh>
#include <moppe/game/structure_shading.hh>
#include <moppe/game/surface_presentation.hh>
#include <moppe/game/trailhead_start.hh>
#include <moppe/game/water_presentation.hh>
#include <moppe/game/world_rasters.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/platform/threads.hh>
#include <moppe/profile.hh>
#include <moppe/shared/model_mesh.hh>

#include <array>
#include <chrono>
#include <future>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <moppe/runtime/process.hh>
#include <nxtui/presentation.hpp>

#ifdef __APPLE__
#include <malloc/malloc.h>
#endif

namespace moppe {
  namespace game {
    namespace {
      // How long the loading screen waits on a job before it looks at the
      // clock again. A job that ends sooner is taken up at once.
      constexpr std::chrono::milliseconds job_wait { 2 };

      // While a CPU stage owns its inputs the host only presents the
      // survey. A cancelled arrival joins the job before the borrowed
      // world is released. Threadless hosts run the same work inline.
      template <class Work>
      class SurveyJob {
        Work work;
#if !MOPPE_THREADLESS
        std::future<std::invoke_result_t<Work>> result;
#endif

      public:
        SurveyJob (bool animate, Work fn) : work (std::move (fn)) {
#if !MOPPE_THREADLESS
          if (animate)
            result = std::async (std::launch::async, work);
#else
          (void)animate;
#endif
        }

        bool pending () const {
#if !MOPPE_THREADLESS
          return result.valid () &&
                 result.wait_for (job_wait) != std::future_status::ready;
#else
          return false;
#endif
        }

        auto finish () {
#if !MOPPE_THREADLESS
          if (result.valid ())
            return result.get ();
#endif
          return work ();
        }
      };
    }

    // This is a linear sequence of work on the owner thread. The same
    // presentation as in the menus lets a frame acknowledge a particular
    // stage. There is no choice between events here, so just await it.
    struct MoppeGame::Arrival {
      struct Stage {
        const char* title;
        const char* detail;
        std::optional<proportion_t> progress;
      };
      enum Reply { proceed };
      nxtui::presentation<Stage, Reply> caption;
      std::unique_ptr<GeneratedWorld> pending;
      // Arrival, one announcement, acceptance and its inbox reader.
      nxtrt::static_deck_task_storage<4> tasks;
      runtime::Process process;

      Arrival (MoppeGame& game,
               render::Renderer& renderer,
               std::unique_ptr<GeneratedWorld> world)
          : pending (std::move (world)), process (tasks.ref (), [&] {
              return game.finish_loading (renderer);
            }) {}

      nxtrt::task<void> announce (const char* title,
                                  const char* detail,
                                  std::optional<proportion_t> progress = {}) {
        auto offer = caption.present ({ title, detail, progress });
        co_await offer.accept ();
      }

      bool pump (MoppeGame& game) {
        if (!process.pump ()) {
          // A staged letter starts its own NXT process. Start it on the
          // host, after the arrival deck has returned, before play steps.
          game.stage_letter ();
          return false;
        }
        const auto stage = caption.current ();
        if (!stage)
          throw std::logic_error ("no pending world setup stage");
        game.m_loading.report (stage->title, stage->detail, stage->progress);
        return true;
      }
    };

    void MoppeGame::begin_arrival (render::Renderer& r,
                                   std::unique_ptr<GeneratedWorld> world) {
      m_arrival = std::make_shared<Arrival> (*this, r, std::move (world));
      if (!m_arrival->pump (*this))
        m_arrival.reset ();
    }

    void MoppeGame::advance_arrival () {
      // A missed drawable must not strand the world. Recording renderers
      // and the static sky path can do the whole setup in one turn. The
      // survey shares it out, and many stages take well under a
      // millisecond, so each frame of it does a good stretch of work.
      using Clock = std::chrono::steady_clock;
      const auto enough = Clock::now () + std::chrono::milliseconds (16);
      while (m_arrival) {
        MOPPE_PROFILE_ZONE ("startup.activate");
        auto& caption = m_arrival->caption;
        if (!caption.answer (caption.current (), Arrival::proceed))
          throw std::logic_error ("world setup already resumed");
        // Retiring the old walker, letters and trip can pump their own
        // decks. Swap worlds on the host after the first caption, before
        // resuming setup on the arrival deck.
        if (m_arrival->pending)
          activate_completed_world (std::move (m_arrival->pending));
        if (!m_arrival->pump (*this))
          m_arrival.reset ();
        if (MOPPE_THREADLESS ||
            (m_loading.surveying () && Clock::now () >= enough))
          break;
      }
    }

    nxtrt::task<void> MoppeGame::finish_loading (render::Renderer& r) {
      co_await m_arrival->announce ("Finding a trailhead",
                                    "Reading the water and the slopes");
      m_company_world_tag = generated_world ().world_tag ();
      {
        std::ostringstream file;
        file << "work-" << std::hex << std::setw (8) << std::setfill ('0')
             << m_company_world_tag << ".bin";
        m_work.open (platform::cache_path (file.str ()));
      }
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
      prepare_world_surface ();
      place_stars_and_player ();

      // The planner and the bridge builder see the same ungraded land.
      // Only the planner gets to write its new value, and it has no
      // access to the renderer or the session. On interruption the
      // async future joins before the borrowed world and names can go.
      const auto lay_out = [ground = world_ground (),
                            seed = recipe ().seed ().value,
                            names = std::span (m_place_names),
                            spawn = m_spawn_position,
                            routes = std::span (m_route_place_names),
                            hitch_ms = profile::hitch_ms] {
        // Report the planner's zones too, from whichever thread it runs on.
        profile::hitch_ms = hitch_ms;
        return WorldLayout (ground, seed, names, spawn, routes);
      };
      co_await m_arrival->announce ("Marking out the villages",
                                    "Farms, shelters and wayside stops");
#if !MOPPE_THREADLESS
      auto layout_job = std::async (std::launch::async, lay_out);
#endif
      std::vector<TrailBlaze> blazes;
      {
        auto bridges = prepare_world_water (blazes);
        while (!bridges.advance ())
          co_await m_arrival->announce ("Marking out the villages",
                                        "Crossing the rivers and bogs");
      }
#if MOPPE_THREADLESS
      m_places.install (lay_out (), session ());
#else
      while (m_loading.surveying () &&
             layout_job.wait_for (job_wait) != std::future_status::ready)
        co_await m_arrival->announce ("Marking out the villages",
                                      "Farms, shelters and wayside stops");
      m_places.install (layout_job.get (), session ());
#endif
      co_await m_arrival->announce ("Setting the foundations",
                                    "Grading paths and building sites");
      m_places.layout.footbridges = m_bridges.trail_bridges ();
      lay_boardwalks ();
      if (m_places.shore) {
        const auto& trail = m_places.shore->trail;
        m_generated_world->add_footpath (trail.points);
        m_signs.add_path (
          trail.post, m_sign_names.size (), "Viken", trail.points);
        m_sign_names.emplace_back ("Viken");
      }
      if (const auto& yard = m_places.layout.boatyard) {
        const auto& trail = yard->path;
        m_generated_world->add_footpath (trail.points);
        if (!yard->woodlot.points.empty ())
          m_generated_world->add_footpath (yard->woodlot.points);
        m_signs.add_path (
          trail.post, m_sign_names.size (), "Båtvarv", trail.points);
        m_sign_names.emplace_back ("Båtvarv");
      }
      if (m_places.sauna) {
        const auto& trail = m_places.sauna_trail;
        m_generated_world->add_footpath (trail.points);
        m_signs.add_path (
          trail.post, m_sign_names.size (), "Sauna", trail.points);
        m_sign_names.emplace_back ("Bastu");
      }
      const auto add_path = [&] (const std::vector<position_t>& route,
                                 const char* name,
                                 position_t post) {
        std::vector<plan_position_t> path;
        path.reserve (route.size ());
        for (const auto& point : route)
          path.push_back (plan (point));
        m_generated_world->add_footpath (path);
        if (name && path.size () > 1) {
          m_signs.add_path (plan (post), m_sign_names.size (), name, path);
          m_sign_names.emplace_back (name);
        }
      };
      // Survey the public edge before adding the private tread.
      // Keep the post on the right as seen from the road, clear of
      // both the turning rider and the passing lane.
      const auto driveway = [&] (const char* name,
                                 std::span<const plan_position_t> drive,
                                 std::span<const position_t> walk = {},
                                 std::optional<plan_position_t> apron = {}) {
        if (drive.size () < 2)
          return;
        const auto d = plan_value (direction_of (drive[1] - drive[0]));
        const auto side = plan_unit_direction (Vec2 (-d.z (), d.x ()));
        auto post = drive.back () + along (side, 2.85f * u::m);
        for (const auto p : drive) {
          const auto at = p + along (side, 2.85f * u::m);
          const auto lane = m_generated_world->road_surface ().nearest (at);
          if (!lane.found || abs (lane.across) >=
                               lane.half_width + lane.shoulder + .6f * u::m) {
            post = at;
            break;
          }
        }
        m_signs.add_driveway (post, m_sign_names.size (), name, drive, walk);
        m_sign_names.emplace_back (name);
        // Park short of the working bays. The gravel continues all
        // the way to the concrete, even where nobody should stop.
        if (apron) {
          std::vector tread (drive.begin (), drive.end ());
          tread.push_back (*apron);
          m_generated_world->add_driveway (tread);
        } else
          m_generated_world->add_driveway (drive);
        meters_t run {};
        for (std::size_t i = 1; i < drive.size (); ++i)
          run += length (drive[i] - drive[i - 1]);
        std::cerr << "moppe: " << name << " driveway " << meters_value (run)
                  << " m from " << plan_value (drive.front ()) << " to "
                  << plan_value (drive.back ()) << '\n';
      };
      driveway ("Fire station", m_places.base.garage.driveway);
      if (const auto& yard = m_places.base.vehicle_garage;
          !yard.driveway.empty ())
        driveway ("Radar",
                  yard.driveway,
                  {},
                  plan (yard.at) + along (direction_of (yard.driveway.back () -
                                                        plan (yard.at)),
                                          garage_slab::front));
      if (const auto& site = m_places.riga.fukusima) {
        driveway ("Fukušima", site->driveway, site->approach);
        const auto& house = site->sauna;
        add_path (site->approach,
                  site->driveway.empty () ? "Fukušima" : nullptr,
                  house.world (displacement (Vec3 (-8.15f, 0, -13.6f))));
        add_path (site->path,
                  "Treehouse",
                  house.world (displacement (Vec3 (10.37f, 0, 4.03f))));
      }
      if (const auto& site = m_places.riga.hola) {
        driveway ("Hola Sauna", site->driveway, site->approach);
        add_path (site->approach,
                  site->driveway.empty () ? "Hola Sauna" : nullptr,
                  site->plot.world (displacement (Vec3 (1.6f, 0, 21))));
      }
      if (const auto& site = m_places.riga.kalna) {
        driveway ("Kalna garden", site->driveway, site->door_walk);
        add_path (site->door_walk, nullptr, {});
        add_path (site->approach, nullptr, {});
        add_path (site->path,
                  "Kalna",
                  site->gate.world (displacement (Vec3 (2.12f, 0, 1.15f))));
      }
      // Grade engineered structure and convivial center pads into the terrain
      // surface, fine tile cache, and CPU physics before terrain upload,
      // forest/boulder streaming, and vehicle placement so every foundation
      // sits flush on level earth!
      if (!m_places.earthworks.empty ()) {
        m_generated_world->apply_earthworks (m_places.earthworks);
        if (m_fine_terrain)
          m_fine_terrain->set_earthworks (m_places.earthworks);
        mov::attach_earthworks (surface (), &m_places.earthworks);
      }
      const auto book = market::GuestBook::open (
        recipe (), world ().resolution, m_places.layout.period);
      fit_markets (m_places, world_ground (), &book);
      {
        auto paint =
          m_bridges.paint_trails (r, blazes, m_places.layout.market.get ());
        while (!paint.advance ())
          co_await m_arrival->announce ("Setting the foundations",
                                        "Painting the trails");
      }
      blazes.clear ();
      if (const auto& day = m_places.layout.market) {
        for (const auto& port : day->ports) {
          const auto& trail = port.walk;
          m_generated_world->add_footpath (port.tread ());
          const auto sign = port.name + "  ·  Hamn";
          m_signs.add_path (
            trail.post, m_sign_names.size (), sign, trail.points);
          m_sign_names.push_back (sign);
        }
        for (const auto& e : day->errands)
          m_generated_world->add_footpath (e.walk.tread (e.fork));
        for (const auto& pair : day->neighbours) {
          m_generated_world->add_footpath (pair.walk.tread (1));
          if (pair.roof)
            m_generated_world->add_footpath (pair.roof->through.tread ());
        }
        for (const auto& trip : day->suppers)
          for (const auto& detour : trip.detours)
            m_generated_world->add_footpath (detour.tread ());
      }
      m_places.orchard.build (r, *m_generated_world, m_places.layout);
      // Register railway rock tunnel bores in RoadSurface before uploading the
      // GPU road SSBO so terrain/foliage portal cutouts, Box3D holes, rain
      // shelter, and audio shelter all cover railway tunnels too.
      for (const BusLine::Tunnel& t : m_places.rail.tunnels ()) {
        const meters_t span = t.end - t.start;
        if (span < 16.0f * u::m)
          continue;
        const int steps = std::max (
          4, static_cast<int> (std::ceil (meters_value (span) / 14.0f)));
        std::vector<plan_position_t> pts;
        std::vector<terrain::SurfaceElevation> hs;
        pts.reserve (static_cast<std::size_t> (steps) + 1);
        hs.reserve (static_cast<std::size_t> (steps) + 1);
        for (int s = 0; s <= steps; ++s) {
          const blend_weight_t u_w =
            (static_cast<float> (s) / static_cast<float> (steps)) *
            blend_weight[one];
          const position_t p =
            m_places.rail.point (t.start + span * u_w.numerical_value_in (one));
          pts.push_back (plan (p));
          hs.push_back (
            terrain::surface_elevation_point (y_of (p) - 0.35f * u::m));
        }
        m_generated_world->add_tunnel_bore (pts, hs, 3.6f * u::m, 1.4f * u::m);
      }
      fit_trail_arches (m_places.convivial,
                        m_places.layout,
                        m_generated_world->route_graph (),
                        m_generated_world->roads (),
                        world_ground ().place_ground (),
                        m_signs.posts ());
      mov::attach_floors (
        surface (),
        [this] (
          plan_position_t pt) -> std::optional<terrain::SurfaceElevation> {
          std::optional<terrain::SurfaceElevation> h =
            floor_at (m_places.layout, pt);
          if (m_places.sauna)
            if (const auto sh = m_places.sauna->floor (pt, places_period ()))
              h = h ? std::max (*h, *sh) : *sh;
          if (const auto bh = base_floor_at (m_places.base, pt))
            h = h ? std::max (*h, *bh) : *bh;
          return h;
        });
      if (m_fine_terrain)
        m_fine_terrain->prime_around (plan (m_spawn_position), 1);
      log_memory_phase ("activate.places_plan");
      // Finish every reader of the full build-time fields (readings, water
      // sheets, normals, hydrology) before entering play fields so we do not
      // overlap multi-GiB build columns with the GPU forest and obstacles.
      co_await m_arrival->announce ("Drawing the chart",
                                    "Following roads from the trailhead");
      scatter_boulders ();
      log_memory_phase ("activate.boulders");
      const char* opening_choice = moppe::environment ("MOPPE_OPENING");
      const bool show_opening = opening_choice && *opening_choice &&
                                std::string_view (opening_choice) != "none";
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
      {
        BaseRelief chart (generated_world (),
                          world_raster_files ("relief.bin"));
        const int rows = MOPPE_THREADLESS ? 32 : chart.size ();
        for (;;) {
          SurveyJob ink (m_loading.surveying (),
                         [&chart, rows] { return chart.paint_rows (rows); });
          while (ink.pending ())
            co_await m_arrival->announce (
              "Drawing the chart", "Shading slopes and tracing contours");
          if (auto sheet = ink.finish ()) {
            co_await m_arrival->announce ("Drawing the chart",
                                          "Adding the names of places");
            m_heads_up.install_map (r,
                                    generated_world (),
                                    m_places,
                                    m_place_names,
                                    m_route_place_names,
                                    std::move (*sheet));
            break;
          }
          co_await m_arrival->announce ("Drawing the chart",
                                        "Shading slopes and tracing contours",
                                        chart.progress ());
        }
      }
      log_memory_phase ("activate.after_paint_map");
      const auto present_land = [this] {
        return m_arrival->announce ("Unfolding the land",
                                    "Rock, soil and water");
      };
      co_await present_land ();
      log_memory_phase ("activate.before_upload_terrain");
      upload_world_terrain (r);
      co_await present_land ();
      // The typed water and ground presentations can upload only after
      // set_terrain has established the texture dimensions.
      {
        const auto& water = generated_world ().water_surface ();
        const auto& land =
          spatial::get<terrain::surface_elevation> (surface ());
        SurveyJob shore (m_loading.surveying (), [&] {
          return prepare_water (
            water, land, world ().water_level, world ().map_size);
        });
        while (shore.pending ())
          co_await present_land ();
        auto sheet = shore.finish ();
        sheet.upload_levels (r, water);
        co_await present_land ();
        sheet.upload_flow (r, water);
      }
      {
        SurveyJob bed (m_loading.surveying (), [this] {
          return read_river_bed (surface (),
                                 generated_world ().water_surface ());
        });
        while (bed.pending ())
          co_await present_land ();
        const auto banks = bed.finish ();
        auto layers = begin_surface_upload (r,
                                            surface (),
                                            generated_world ().readings (),
                                            generated_world ().water_surface (),
                                            banks);
        while (!layers.advance ())
          co_await present_land ();
      }
      upload_fine_terrain (r, true);
      log_memory_phase ("activate.after_upload_terrain");
      co_await m_arrival->announce ("Growing the forest",
                                    "Birch, spruce and the moss below");
      {
        SurveyJob fields (m_loading.surveying (), [this] {
          MOPPE_PROFILE_ZONE ("startup.enter_fields");
#ifdef __EMSCRIPTEN__
          m_generated_world->enter_play_fields ();
#else
          // Key the native forest maps while the graded inputs still exist.
          m_generated_world->enter_play_fields (/*fingerprint=*/true);
#endif
        });
        while (fields.pending ())
          co_await m_arrival->announce ("Growing the forest",
                                        "Birch, spruce and the moss below");
        fields.finish ();
      }
      // The large build columns have been released. Decode the fleet and
      // wildlife while the landscape and structures are being built.
      model_mesh::preload_actors (model_mesh::actor_models);
      log_memory_phase ("activate.after_enter_play_fields");
      settle_obstacles (false);
      grow_global_forest ();
      log_memory_phase ("activate.forest");
      co_await m_arrival->announce ("Growing the forest",
                                    "Boulders, fireweed and mushrooms");
      {
        const meters_t sea_level = world ().water_level;
        const BoulderStreamContext boulder_ctx {
          .generated = m_generated_world.get (),
          .places = &m_places.layout,
          .fine_terrain = m_fine_terrain.get (),
          .seed = recipe ().seed ().value ^ 0x6b0d1e55U,
          .sea_level = terrain::surface_elevation_point (sea_level),
          .land_relief = std::max (m_land_relief, 1.0f * u::m),
        };
        m_boulders.begin_streaming (
          *m_renderer, boulder_ctx, script_origin (), m_trunk_field);
      }
      grow_mushrooms ();
      log_memory_phase ("activate.mushrooms");
      co_await m_arrival->announce ("Raising the roofs",
                                    "Setting houses on their foundations");
      // Only the recorded geometry goes to the lighting worker. The
      // colliders are already complete when the animals come out.
      StructureShading shading;
      {
        ForestLandscape::TrunkPlans plans;
        auto sites = m_places.begin_build (
          m_renderer,
          world_ground (),
          [this, &plans] (const position_t& near, meters_t reach) {
            return m_forest.gather_trunks (near, reach, &plans);
          },
          &shading,
          &m_work);
        while (!sites.advance ())
          co_await m_arrival->announce ("Raising the roofs",
                                        "Houses, bridges and railway stations");
      }
      if (m_renderer)
        settle_obstacles (true);
      log_memory_phase ("activate.places_and_obstacles");
      co_await m_arrival->announce (
        "At the trailhead", "Letting out the animals and parking the bikes");
      m_places.let_out_animals (
        world_ground (), session (), m_home_base_position, m_spawn_position);
      logic ().m_flocks = sky::settle (m_places,
                                       world_ground (),
                                       m_forest,
                                       m_home_base_position,
                                       recipe ().seed ().value);
      co_await m_arrival->announce ("At the trailhead",
                                    "Finding a place to moor the boat");
      // MOPPE_DEMO=boat: the autopilot takes the boat out instead, and
      // MOPPE_WALK=boat-fish takes it out to fish.
      const std::string_view demo_name = m_demo.options ().name;
      const char* walk_name = moppe::environment ("MOPPE_WALK");
      const bool boat_demo =
        demo_name == "boat" ||
        (walk_name && std::string_view (walk_name) == "boat-fish");
      {
        MOPPE_PROFILE_ZONE ("startup.park_boat");
        m_parking.park_boat (parking_lot (), boat_demo);
      }
      // MOPPE_DEMO=jet_ski: the autopilot rides the jet ski out instead.
      const bool jet_ski_demo = demo_name == "jet_ski";
      {
        MOPPE_PROFILE_ZONE ("startup.park_jet_ski");
        m_parking.park_jet_ski (parking_lot (), jet_ski_demo);
      }
      // A working landing has one boat, including when approached
      // along the ordinary trail. Keep explicit boat demos and other
      // vehicles at their own moorings.
      if (const auto& yard = m_places.layout.boatyard;
          yard && !boat_demo && !environment ("MOPPE_BOAT")) {
        auto& boat = session ().boat ();
        if (m_places.shore && m_places.shore->jetty &&
            (!walk_name || std::string_view (walk_name) != "shore:mend"))
          logic ().m_shore_repair.prepare (*yard, *m_places.shore->jetty);
        boat.set_trunks (&m_trunk_field);
        boat.place (
          at_height (yard->crossing.points.front (), yard->crossing.level),
          yard->jetty.out,
          yard->crossing.level);
      }
      if (const auto* path = environment ("MOPPE_SHORE_LEDGER");
          path && *path && m_places.shore && m_places.shore->jetty &&
          (!walk_name || std::string_view (walk_name) != "shore:mend")) {
        const PierLedger ledger { static_cast<std::uint32_t> (
                                    recipe ().seed ().value),
                                  world ().resolution,
                                  m_places.layout.period,
                                  *m_places.shore->jetty };
        auto& board = logic ().m_shore_repair;
        if (ledger.recall (path, board)) {
          repair::sync (m_trunk_field,
                        WorldPlaces::repair_obstacle,
                        ledger.pier,
                        board,
                        m_places.published_plank);
          std::cerr << "moppe: remembered the last board on this pier\n";
        }
      }
      m_parking.park_spaceship (parking_lot ());
      m_parking.park_nasa_shuttle (parking_lot ());
      // Re-seat the trailhead bike with the full obstacle & solid-box field
      // attached so it immediately collides with garage walls and roofs.
      {
        session ().bike ().set_trunks (&m_trunk_field);
        const plan_position_t anchor = plan (m_spawn_position);
        const auto arrive = !walk_name && demo_name.empty () && !show_opening;
        const plan_position_t bp =
          arrive ? trailhead_bike_spot (
                     world_ground (),
                     m_places.base,
                     anchor,
                     plan (session ().walker ().position ()) - anchor)
                 : anchor;
        const meters_t gy (world_ground ().elevation (bp).delta_from_zero ());
        m_spawn_position = at_height (bp, gy + WorldGround::bike_spawn_height);
        session ().bike ().reset (position_value (m_spawn_position));
        if (demo_name.empty () || walk_name) {
          // The first step_out chose the spot beside the bike. A bike
          // freshly reset above the trail still counts as airborne, so
          // discard its bail-out hop before showing the player.
          Walker& walker = session ().walker ();
          const plan_position_t spot =
            plan (walker.position ()) + (bp - anchor);
          direction_t heading = walker.heading ();
          if (arrive) {
            // The respawn height leaves the bike in midair, right
            // between the chase camera and the hiker. Let its wheels
            // settle before the first frame without advancing play.
            session ().settle_bike ();
            const auto& garage = m_places.base.vehicle_garage;
            if (garage.valid && garage.driveway.empty ()) {
              // Look out of the motor yard toward the country.
              const auto across = spot - plan (garage.at);
              if (length (across) > 1.f * u::m)
                heading =
                  unit_direction (lift (plan_value (direction_of (across))));
            }
          }
          walker.spawn (world_ground ().on_ground (spot), heading);
          session ().set_mode (Doing::on_foot ());
          session ().start_on_foot ();
          session ().settle_camera (surface ());
        }
      }
      co_await m_arrival->announce ("At the trailhead",
                                    "Parking the bikes and trucks");
      {
        MOPPE_PROFILE_ZONE ("startup.park_land");
        m_parking.park_land_and_air (parking_lot ());
      }
      m_wakes.clear ();
      const auto& hiker = session ().walker ();
      const auto side = unit_direction (
        cross (Vec3 (0, 1, 0), direction_value (hiker.heading ())));
      for (const auto kind : { Load::pail, Load::log, Load::stone }) {
        const auto place = plan (hiker.position ()) +
                           plan (along (hiker.heading (), 1.12f * u::m) +
                                 along (side, (int (kind) - 2) * .78f * u::m));
        session ().gear.emplace_back (
          kind,
          session ().physics ().id (),
          surface (),
          world_ground ().on_ground (place, .23f * u::m));
      }
      if (const auto& hut = m_places.sauna) {
        const auto pot = hut->world (sauna_layout::grill +
                                     displacement (1.13f * u::m,
                                                   grate_height + .125f * u::m,
                                                   -.176f * u::m));
        session ().gear.emplace_back (
          Load::pot, session ().physics ().id (), surface (), pot);
      }
      logic ().m_hose_spray_armed = true;
      logic ().m_equip = FleetEquip {};
      logic ().m_felled_trees.clear ();
      m_company.prefer (logic ().m_customization.avatar.nearest_outfit ());
      {
        MOPPE_PROFILE_ZONE ("startup.fires");
        session ().firefighting ().wildfire.seed_outbreaks (
          world_ground (),
          m_trunk_field,
          m_spawn_position,
          static_cast<std::uint32_t> (recipe ().seed ().value),
          logic ().m_day_hours,
          FireAccess { m_signs.graph (),
                       plan (session ().fire_truck ().position ()) });
      }
      stage_demo (
        {
          .session = session (),
          .ground = world_ground (),
          .trunks = m_trunk_field,
          .spawn_position = m_spawn_position,
          .boat_demo = boat_demo,
          .jet_ski_demo = jet_ski_demo,
          .road = &m_places.bus,
        },
        m_demo.options ());
      game::stage_rescue (parking_lot ());
      stage_arrival (r, walk_name, show_opening);
      if (show_opening && std::string_view (opening_choice) == "landings")
        m_opening.plan_landings (m_places);
      else if (show_opening && !flight_opening)
        m_opening.plan (generated_world (),
                        world_ground (),
                        m_sky.sky (),
                        session (),
                        m_home_base_position,
                        m_spawn_position);
      m_work.save ();
      if (m_renderer)
        while (!shading.poll (r, !m_loading.surveying ()))
          co_await m_arrival->announce ("Light and shadow",
                                        "Under the eaves and along the walls",
                                        shading.progress ());
      // A one-shot capture can borrow another landscape without changing
      // which world the player returns to on the next launch.
      if (m_capture.keeping_pace ())
        remember_seed (world (),
                       recipe ().generation_profile (),
                       static_cast<int> (recipe ().seed ().value));
      {
        MOPPE_PROFILE_ZONE ("startup.play");
        m_generated_world->enter_play ();
      }
      log_memory_phase ("activate.after_enter_play");
#ifdef __APPLE__
      // The allocator can cache several GiB of empty generation buffers.
      // Request reclamation at the transition from loading to play.
      {
        MOPPE_PROFILE_ZONE ("startup.pressure");
        malloc_zone_pressure_relief (nullptr, 0);
      }
      log_memory_phase ("activate.after_pressure_relief");
#endif
      m_loading.release_survey ();
      auto& range = m_heads_up.gallery;
      range = {};
      const auto field = world_ground ();
      // Look beyond the buildings first. Sample the full lane, not just
      // its corners, so neither the bench nor the targets land in water.
      const auto spawn = plan (field.trail_spawn ());
      const auto suitable = [&] (plan_position_t p) {
        if (m_places.sauna &&
            length (p - plan (m_places.sauna->at)) < 60.f * u::m)
          return false;
        if (field.on_road (p, 10.f * u::m, true))
          return false;
        const auto level = field.elevation (p);
        for (int z : { -7, 0, 7 })
          for (int x : { -6, 0, 6 }) {
            const auto pt = p + plan_displacement (x * u::m, z * u::m);
            if (field.still_water (pt) > field.elevation (pt) - .65f * u::m ||
                abs (field.elevation (pt) - level) > .85f * u::m)
              return false;
          }
        if (!field.open (p, 10.f * u::m, 2.1f * u::m))
          return false;
        // The trailhead service row is open ground too. Keep the full
        // lane (10 m to its corners) plus half a bus clear of parking.
        for (int i = 0; i < machine_count; ++i) {
          const auto at = session ().machine_body (Machine (i)).position;
          if (length (terrain::torus_offset (p, plan (at), field.period ())) <
              16.f * u::m)
            return false;
        }
        return true;
      };
      const auto choose = [&] {
        for (int ring = 9; ring <= 85; ++ring)
          for (int step = -ring; step < ring; ++step)
            for (int side : { -1, 1 })
              for (bool swap : { false, true }) {
                const auto dx = (swap ? side * ring : step) * 4.f * u::m;
                const auto dz = (swap ? step : side * ring) * 4.f * u::m;
                const auto site = spawn + plan_displacement (dx, dz);
                if (suitable (site))
                  return site;
              }
        return field.open_near (spawn, 8.f * u::m, 3.f * u::m, 90.f * u::m);
      };
      const auto site = choose ();
      range.line =
        field.on_ground (site + plan_displacement (0.f * u::m, -7.f * u::m));
      for (int i = 0; i < 8; ++i) {
        const auto x = (i < 5 ? (i - 2) * 2.65f : (i - 6) * 1.55f) * u::m;
        const auto z = (i < 5 ? 7.f : .5f) * u::m;
        const auto lift =
          i < 5 ? (i % 2 ? 2.45f : 1.94f) * u::m : TargetRange::crate;
        range.props[i] =
          field.on_ground (site + plan_displacement (x, z), lift);
      }
      range_obstacles (m_trunk_field, WorldPlaces::range_site, range);
      m_places.fallen_targets = range.down;
      std::cerr << "moppe: shooting range " << meters_value (x_of (site)) << " "
                << meters_value (z_of (site)) << '\n';
      m_ready = true;
      sync_pointer_capture ();
      if (m_pending_multiplayer) {
        connect_multiplayer (*m_pending_multiplayer);
        m_pending_multiplayer.reset ();
      }
      // Play's first frame is a cut from the loading screen. Its
      // history must not smear in.
      r.reset_temporal_state ();
      MOPPE_PROFILE_PLOT ("startup.ready", 1);
      std::cerr << "moppe: world ready "
                << seconds_value (m_loading.status ().elapsed)
                << " s after loading began" << std::endl;

      start_opening (opening_choice, show_opening);
    }
  }
}
