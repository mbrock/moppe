// Activating a generated world: its water, surface, stars, spawn, forest,
// boulders, and mushrooms, uploading it to the renderer once loaded, and the
// sky and weather over it as the day turns.

#include <moppe/environment.hh>
#include <moppe/game/cairn.hh>
#include <moppe/game/demo_staging.hh>
#include <moppe/game/game.hh>
#include <moppe/game/memory_report.hh>
#include <moppe/game/model_mesh.hh>
#include <moppe/game/place_names.hh>
#include <moppe/game/river_stones.hh>
#include <moppe/game/seed_memory.hh>
#include <moppe/game/structure_shading.hh>
#include <moppe/game/surface_presentation.hh>
#include <moppe/game/trailhead_start.hh>
#include <moppe/game/water_presentation.hh>
#include <moppe/game/world_rasters.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/parallel.hh>
#include <moppe/platform/threads.hh>
#include <moppe/profile.hh>
#include <moppe/terrain/readings.hh>

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <future>
#include <iomanip>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include <moppe/runtime/process.hh>
#include <nxtui/presentation.hpp>

#ifdef __APPLE__
#include <malloc/malloc.h>
#endif

namespace moppe {
  namespace game {
    namespace {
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
                 result.wait_for (std::chrono::seconds::zero ()) !=
                   std::future_status::ready;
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

      close_map_search ();
      m_trips.withdraw ();
      m_heads_up.forget_map ();
      // Keep the outgoing session and world alive until the new session has
      // bound to the completed world. The session owns every direct
      // terrain/surface borrower, so it must retire before its old world.
      if (m_generated_world) {
        mov::attach_refinement (m_generated_world->surface (), nullptr);
        mov::attach_earthworks (m_generated_world->surface (), nullptr);
        mov::attach_floors (m_generated_world->surface (), {});
      }
      m_fine_terrain.reset ();
      std::unique_ptr<GeneratedWorld> retired_world =
        std::move (m_generated_world);
      std::unique_ptr<GameSession> retired_session = std::move (m_session);
      m_generated_world = std::move (completed);
      m_params = m_generated_world->params ();
      m_land_relief = terrain::measure_climatic_relief (
        surface (), terrain::surface_elevation_point (world ().water_level));
      m_snow_revision = 0;
      m_recipe = m_generated_world->recipe ();
      // Before the session places anything: its bodies stand on the refined
      // surface (when active), on roads, and on frozen high-elevation lake ice.
      {
        MOPPE_PROFILE_ZONE ("startup.drainage");
        m_generated_world->capture_coarse_drainage ();
      }
      if (terrain::wants_fine_terrain_refinement (surface ().domain ())) {
        MOPPE_PROFILE_ZONE ("startup.refinement");
        terrain::TileRefinementParameters refine_params;
        const auto& evo = m_recipe.evolution ();
        refine_params.reference_incision_rate = evo.reference_incision_rate;
        refine_params.reference_area = evo.reference_area;
        refine_params.area_exponent = evo.area_exponent;
        refine_params.sea_level =
          terrain::surface_elevation_point (m_recipe.water_datum ());
        refine_params.lithology = evo.lithology;
        m_fine_terrain = std::make_unique<terrain::FineTerrainCache> (
          surface ().domain (),
          spatial::get<terrain::surface_elevation> (surface ()),
          refine_params,
          m_generated_world->coarse_drainage_log2 ());
        if (m_fine_terrain->active ())
          mov::attach_refinement (surface (), m_fine_terrain.get ());
        else
          m_fine_terrain.reset ();
      }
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
      m_letters.reset ();
      m_walk = {};
      {
        MOPPE_PROFILE_ZONE ("startup.session");
        m_session = std::make_unique<GameSession> (world (), surface ());
        retired_session.reset ();
        retired_world.reset ();
      }
      {
        MOPPE_PROFILE_ZONE ("startup.signs");
        const auto seed = static_cast<std::uint32_t> (m_recipe.seed ().value);
        m_place_names = name_places (m_generated_world->roads (), seed);
        m_route_place_names =
          name_route_places (m_generated_world->route_graph (),
                             m_generated_world->roads (),
                             m_place_names,
                             seed);
        m_sign_names = m_place_names;
        m_sign_names.insert (m_sign_names.end (),
                             m_route_place_names.begin (),
                             m_route_place_names.end ());
        const terrain::TerrainDomain& domain = surface ().domain ();
        m_signs.plan (m_generated_world->roads (),
                      plan_extent (domain.period_x (), domain.period_z ()),
                      &m_generated_world->route_graph ());
      }
    }

    BuildSteps MoppeGame::prepare_world_water () {
      MOPPE_PROFILE_ZONE ("startup.prepare_world_water");
      render::Renderer& r = *m_renderer;
      // Horizontal water was prepared with the world on the loading worker.
      // The render handoff builds only the few vertical nickpoint curtains,
      // never a dense mesh along every river reach.
      {
        MOPPE_PROFILE_ZONE ("startup.waterfalls");
        m_waterfall_surface.rebuild (
          r, surface (), generated_world ().rivers ());
      }
      const terrain::WaterView water = generated_world ().water_view ();
      return m_bridges.begin_rebuild (
        r,
        surface (),
        generated_world ().roads (),
        generated_world ().road_surface (),
        [this, water] (plan_position_t pt) -> std::optional<meters_t> {
          if (!water)
            return std::nullopt;
          const position_t p = at_height (pt, 0.0f * u::m);
          const terrain::SurfaceElevation gh =
            spatial::sample<terrain::surface_elevation> (surface (), p);
          const terrain::SurfaceElevation wh =
            water.sample<terrain::surface_elevation> (p);
          const auto flow =
            water.sample<terrain::water_velocity> (p).numerical_value_in (u::m /
                                                                          u::s);
          if (wh > gh + 0.05f * u::m || length2 (flow) > 1e-4f)
            return terrain::surface_elevation_value (std::max (wh, gh)) * u::m;
          return std::nullopt;
        });
    }

    void MoppeGame::lay_boardwalks () {
      MOPPE_PROFILE_ZONE ("startup.lay_boardwalks");
      const auto water = generated_world ().water_view ();
      m_bridges.lay_boardwalks (
        *m_renderer,
        surface (),
        generated_world ().roads (),
        [this, water] (plan_position_t pt) {
          const position_t p = at_height (pt, 0.0f * u::m);
          const terrain::SurfaceElevation gh =
            spatial::sample<terrain::surface_elevation> (surface (), p);
          if (water &&
              water.sample<terrain::surface_elevation> (p) > gh - 0.05f * u::m)
            return false;
          const map::SphagnumAbundance mire =
            generated_world ().reading<map::sphagnum_abundance> (p);
          const map::SurfaceMoisture wet =
            generated_world ().reading<map::surface_moisture> (p);
          return mire >= 0.28f * map::sphagnum_abundance[one] ||
                 wet >= 0.78f * map::surface_moisture[one];
        },
        [this, spawn = plan (m_spawn_position)] (plan_position_t pt) {
          // The parked bike and the walker's first steps share the yard.
          const auto d =
            terrain::torus_offset (spawn, pt, m_places.layout.period);
          constexpr meters_t yard = 12.0f * u::m;
          return dot (d, d) < yard * yard ||
                 cleared (m_places.layout, at_height (pt, meters_t {}));
        });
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
      m_spawn_position = world_ground ().trail_spawn ();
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
          if (name == "chase" || name == "side" || name == "blades" ||
              name == "profile" || name == "quarter" || name == "face" ||
              name == "tripod" || name == "bust" || name == "portrait" ||
              name == "silhouette" || name == "head-on" ||
              name == "materials" || name == "pack" || name == "tailoring" ||
              name == "stance" || name == "pullback" || name == "strap" ||
              name == "cast")
            logic ().m_cam_mode = CAM_CHASE;
          else if (name == "front")
            logic ().m_cam_mode = CAM_FRONT;
          else if (name == "eyes")
            logic ().m_cam_mode = CAM_HELMET;
          // The bike is re-seated after parking and start_on_foot
          // restores the saved camera then. Keep it for bus rides too.
          logic ().m_foot_cam = logic ().m_cam_mode;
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
      // The fullest 40-metre cell of spruce cover across the world.
      const terrain::TerrainDomain& domain = surface ().domain ();
      constexpr meters_t cell = 40.0f * u::m;
      const auto cells = [&] (meters_t span) {
        return static_cast<int> ((span / cell).numerical_value_in (one));
      };
      const int nx = std::max (1, cells (domain.period_x ()));
      const int nz = std::max (1, cells (domain.period_z ()));
      const GeneratedWorld& gen = generated_world ();
      const terrain::WaterView water = gen.water_view ();
      const auto& elev_col =
        spatial::get<terrain::surface_elevation> (surface ());
      proportion_t best_score = -1.0f * proportion[one];
      int best_x = nx / 2;
      int best_z = nz / 2;
      for (int cz = 0; cz < nz; ++cz) {
        const meters_t z = (static_cast<float> (cz) + 0.5f) * cell;
        const std::size_t rz =
          static_cast<std::size_t> (
            (z / domain.spacing_z ()).numerical_value_in (one)) %
          domain.height ();
        for (int cx = 0; cx < nx; ++cx) {
          const meters_t x = (static_cast<float> (cx) + 0.5f) * cell;
          const std::size_t rx =
            static_cast<std::size_t> (
              (x / domain.spacing_x ()).numerical_value_in (one)) %
            domain.width ();
          const terrain::TerrainIndex site { rx, rz };
          const position_t pos =
            position (Vec3 (meters_value (x), 0.0f, meters_value (z)));
          const terrain::SurfaceElevation ground =
            elev_col[domain.offset (site)];
          if (water.sample<terrain::surface_elevation> (pos) >
              ground + 0.02f * terrain::surface_elevation[u::m])
            continue;
          const proportion_t score =
            gen.reading_at_cell<map::forest_cover> (site).numerical_value_in (
              one) *
            gen.reading_at_cell<map::spruce_abundance> (site)
              .numerical_value_in (one) *
            proportion[one];
          if (score > best_score) {
            best_score = score;
            best_x = cx;
            best_z = cz;
          }
        }
      }
      const plan_position_t spot =
        plan_position ((static_cast<float> (best_x) + 0.5f) * cell,
                       (static_cast<float> (best_z) + 0.5f) * cell);
      m_spawn_position = terrain::at_elevation (
        spot,
        world_ground ().elevation (spot) + WorldGround::bike_spawn_height);
      session ().bike ().reset (position_value (m_spawn_position));
      std::cerr << "forest demo: densest conifer stand at "
                << position_value (m_spawn_position) << " (score "
                << best_score.numerical_value_in (one) << ")\n";
    }

    void MoppeGame::grow_global_forest () {
      MOPPE_PROFILE_ZONE ("startup.build_global_forest");
      // Release any pre-baked global ForestPlan sites (only kept for
      // mushrooms until Stage B3 streams them too).
      (void)m_generated_world->take_forest_plan ();
      const ForestStreamContext ctx {
        .generated = m_generated_world.get (),
        .places = &m_places.layout,
        .fine_terrain = m_fine_terrain.get (),
        .seed = recipe ().seed ().value ^ 0xa34c91e5U,
        .spacing = 5.0f * u::m,
      };
      // Prime the grove that the script will actually search. Trees,
      // edible caps and camera ground all need the same fine terrain.
      m_script_origin.reset ();
      if (const auto* near = environment ("MOPPE_REEL_NEAR")) {
        char* comma;
        const auto x = std::strtof (near, &comma);
        char* end;
        const auto z = std::strtof (*comma == ',' ? comma + 1 : comma, &end);
        if (comma == near || *comma != ',' || end == comma + 1 || *end ||
            !std::isfinite (x) || !std::isfinite (z))
          throw std::runtime_error ("Expected MOPPE_REEL_NEAR=x,z in metres");
        const auto at = plan_position (x * u::m, z * u::m);
        m_script_origin = destination_ground (at).on_ground (at);
      }
      m_forest.begin_streaming (*m_renderer,
                                ctx,
                                script_origin (),
                                m_trunk_field,
                                world_raster_files ("stand.bin"));
      std::cerr << "streaming forest: " << m_forest.tree_count ()
                << " resident trees, "
                << m_forest.resident_bytes () / (1024 * 1024)
                << " MB resident\n";
    }

    void MoppeGame::scatter_boulders () {
      MOPPE_PROFILE_ZONE ("startup.scatter_boulders");
      // River stones now stream lazily per boulder tile from play-time river
      // reaches inside BoulderLandscape::begin_streaming, avoiding eager
      // multi-million-stone continental planning at startup.
      m_boulders.set_river_stones ({}, spatial_extent_in_metres (Vec3 ()));
    }

    void MoppeGame::grow_mushrooms () {
      MOPPE_PROFILE_ZONE ("startup.grow_mushrooms");
      const position_t spawn = script_origin ();
      m_mushrooms.begin_streaming (m_forest.stream_context (),
                                   recipe ().seed ().value ^ 0x3c5f00d5U,
                                   world ().water_level,
                                   m_home_base_position,
                                   spawn,
                                   &m_forest);
      if (const auto first = m_mushrooms.nearest (spawn, 400.0f * u::m)) {
        const position_t at = m_mushrooms.base_near (*first, spawn);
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
          const plan_displacement_t level =
            moppe::plan (spawn) - moppe::plan (at);
          const direction_t away =
            length2 (plan_value (level)) > 1e-4f
              ? unit_direction (normalized (Vec3 (meters_value (x_of (level)),
                                                  0.0f,
                                                  meters_value (z_of (level)))))
              : unit_direction (Vec3 (1, 0, 0));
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
        m_trunk_field.set_tile_trunks (WorldPlaces::landscape_trunks,
                                       m_places.landscape.colliders ());
        m_trunk_field.append_trunks (m_places.base_landscape.colliders ());
        m_trunk_field.append_boxes (m_places.base_landscape.box_colliders ());
        m_places.convivial_landscape.publish_colliders (
          m_trunk_field, WorldPlaces::site_trunks);
        m_trunk_field.append_trunks (bus_stop_colliders (m_places.bus));
        m_trunk_field.append_trunks (m_places.city.colliders ());
        m_trunk_field.append_trunks (m_places.railway.piers ());
        m_trunk_field.append_boxes (m_places.railway.platforms ());
        m_trunk_field.append_boxes (m_places.riga_walk.boxes);
        m_places.riga_walk.sync (m_trunk_field,
                                 WorldPlaces::garden_obstacles,
                                 m_places.riga,
                                 logic ().m_riga.yard,
                                 places_period ());
        m_places.sauna_obstacles (m_trunk_field);
        m_places.sauna_doors (m_trunk_field, true, true);
        return;
      }
      std::vector<mov::Trunk> obstacles;
      obstacles.reserve (m_boulders.colliders ().size ());
      obstacles.insert (obstacles.end (),
                        m_boulders.colliders ().begin (),
                        m_boulders.colliders ().end ());
      const terrain::TerrainDomain& domain = surface ().domain ();
      m_trunk_field.set_trunks (
        std::move (obstacles),
        plan_extent (domain.period_x (), domain.period_z ()));
      if (m_trunk_field.trunk_count ())
        std::cerr << "moppe: obstacle colliders: "
                  << m_trunk_field.trunk_count ()
                  << " (Box3D, streamed around the rider)" << std::endl;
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
      // and the static sky path can do the whole setup in one turn.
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
        if (MOPPE_THREADLESS || m_loading.surveying ())
          break;
      }
    }

    nxtrt::task<void> MoppeGame::finish_loading (render::Renderer& r) {
      co_await m_arrival->announce ("Finding a trailhead",
                                    "Reading the water and the slopes");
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
                            routes = std::span (m_route_place_names)] {
        return WorldLayout (ground, seed, names, spawn, routes);
      };
      co_await m_arrival->announce ("Marking out the villages",
                                    "Farms, shelters and wayside stops");
#if !MOPPE_THREADLESS
      auto layout_job = std::async (std::launch::async, lay_out);
#endif
      {
        auto bridges = prepare_world_water ();
        while (!bridges.advance ())
          co_await m_arrival->announce ("Marking out the villages",
                                        "Crossing the rivers and bogs");
      }
#if MOPPE_THREADLESS
      m_places.install (lay_out (), session ());
#else
      while (m_loading.surveying () &&
             layout_job.wait_for (std::chrono::seconds::zero ()) !=
               std::future_status::ready)
        co_await m_arrival->announce ("Marking out the villages",
                                      "Farms, shelters and wayside stops");
      m_places.install (layout_job.get (), session ());
#endif
      co_await m_arrival->announce ("Setting the foundations",
                                    "Grading paths and building sites");
      lay_boardwalks ();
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
      if (const auto& site = m_places.riga.fukusima) {
        const auto& house = site->sauna;
        add_path (site->approach,
                  "Fukušima",
                  house.world (displacement (Vec3 (-8.15f, 0, -13.6f))));
        add_path (site->path,
                  "Treehouse",
                  house.world (displacement (Vec3 (10.37f, 0, 4.03f))));
      }
      if (const auto& site = m_places.riga.kalna) {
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
      model_mesh::preload_actors ();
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
        auto sites = m_places.begin_build (
          m_renderer,
          world_ground (),
          [this] (const position_t& near, meters_t reach) {
            return m_forest.gather_trunks (near, reach);
          },
          &shading);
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
      co_await m_arrival->announce ("At the trailhead",
                                    "Finding a place to moor the boat");
      // MOPPE_DEMO=boat: the autopilot takes the boat out instead, and
      // MOPPE_WALK=boat-fish takes it out to fish.
      const char* demo_name = moppe::environment ("MOPPE_DEMO");
      const char* walk_name = moppe::environment ("MOPPE_WALK");
      const bool boat_demo =
        (demo_name && std::string_view (demo_name) == "boat") ||
        (walk_name && std::string_view (walk_name) == "boat-fish");
      {
        MOPPE_PROFILE_ZONE ("startup.park_boat");
        m_parking.park_boat (parking_lot (), boat_demo);
      }
      // MOPPE_DEMO=jet_ski: the autopilot rides the jet ski out instead.
      const bool jet_ski_demo =
        demo_name && std::string_view (demo_name) == "jet_ski";
      {
        MOPPE_PROFILE_ZONE ("startup.park_jet_ski");
        m_parking.park_jet_ski (parking_lot (), jet_ski_demo);
      }
      m_parking.park_spaceship (parking_lot ());
      m_parking.park_nasa_shuttle (parking_lot ());
      // Re-seat the trailhead bike with the full obstacle & solid-box field
      // attached so it immediately collides with garage walls and roofs.
      {
        session ().bike ().set_trunks (&m_trunk_field);
        const plan_position_t anchor = plan (m_spawn_position);
        const auto arrive = !walk_name && !demo_name && !show_opening;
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
        if (!demo_name || walk_name) {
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
            if (garage.valid) {
              const auto across = plan (garage.at) - spot;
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
      m_water_cannon.clear ();
      m_fire_hose.clear ();
      m_heli_bucket.clear ();
      logic ().m_hose_spray_armed = true;
      logic ().m_equip = FleetEquip {};
      logic ().m_felled_trees.clear ();
      logic ().m_customization = m_customization;
      m_company.prefer (m_customization.avatar.nearest_outfit ());
      {
        MOPPE_PROFILE_ZONE ("startup.fires");
        m_wildfire.seed_outbreaks (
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
          .wildfire = m_wildfire,
          .heli_bucket = m_heli_bucket,
          .spawn_position = m_spawn_position,
          .boat_demo = boat_demo,
          .jet_ski_demo = jet_ski_demo,
          .road = &m_places.bus,
          .road_mark = DemoPilot::road_mark (),
        },
        demo_name ? std::string_view (demo_name) : std::string_view {});
      game::stage_rescue (parking_lot ());
      m_heads_up.skating_lake = world_ground ().skating_lake ();
      m_heads_up.ski_run =
        world_ground ().ski_run (session ().snowmobile ().position ());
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
      if (const char* walk = environment ("MOPPE_WALK");
          walk && std::string_view (walk) == "sauna")
        visit_sauna (!environment ("MOPPE_WALK_START_ONLY"));
      if (walk_name && std::string_view (walk_name) == "fukusima")
        visit_riga (WheelAction::fukusima);
      if (walk_name && std::string_view (walk_name) == "kalna")
        visit_riga (WheelAction::kalna);
      if (demo_name && std::string_view (demo_name) == "train" &&
          m_places.rail.buses ()) {
        visit_station (m_places.rail);
        logic ().m_bus_lead =
          m_places.rail.round_trip () / double (m_places.rail.buses ()) -
          5.0 * si::second;
      }
      if (demo_name && std::string_view (demo_name) == "ferry")
        visit_station (m_places.lift.ferry ());
      if (demo_name && std::string_view (demo_name) == "farewell" &&
          !m_places.lift.ferry ().empty ()) {
        visit_station (m_places.lift.ferry ());
        logic ().m_bus_lead =
          m_places.lift.passage () - bus_time (logic ()) - 14.5 * si::second;
      }
      if (demo_name && std::string_view (demo_name) == "lift_bridge" &&
          m_places.lift.active ()) {
        logic ().m_bus_lead =
          m_places.lift.passage () - bus_time (logic ()) - 16.0 * si::second;
      }
      if (demo_name && (std::string_view (demo_name) == "moon" ||
                        std::string_view (demo_name) == "moon_walk" ||
                        std::string_view (demo_name) == "moon_pogo" ||
                        std::string_view (demo_name) == "lunar_approach")) {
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
      } else if (demo_name &&
                 (std::string_view (demo_name) == "shuttle_chute" ||
                  std::string_view (demo_name) == "shuttle_drag_chute")) {
        const bool runway =
          std::string_view (demo_name) == "shuttle_drag_chute";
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
      } else if (demo_name &&
                 (std::string_view (demo_name) == "programming_house" ||
                  std::string_view (demo_name) == "programming_house_inside") &&
                 m_places.base.vehicle_garage.valid) {
        const VehicleGaragePlan& vg = m_places.base.vehicle_garage;
        const bool inside =
          std::string_view (demo_name) == "programming_house_inside";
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
      if (m_point.reel)
        stage_point_reel ();
      else if (m_point.cruise)
        stage_cruise ();
      else if (point_view () && !show_opening) {
        session ().orbit = session ().subject_heading ();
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
      // MOPPE_MAP=whole|near: the map unfolded from the start, for a
      // capture of it.
      if (const char* map = moppe::environment ("MOPPE_MAP"))
        m_heads_up.map.show (std::string_view (map) == "near"
                               ? MapSheet::View::Near
                               : MapSheet::View::Whole);
      // MOPPE_DEMO=phone or MOPPE_PHONE=open|chat|games|toast: stage the
      // in-game smartphone for inspection captures.
      const char* phone_env = moppe::environment ("MOPPE_PHONE");
      const bool phone_demo =
        demo_name && std::string_view (demo_name) == "phone";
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
      if (show_opening && !flight_opening)
        m_opening.plan (generated_world (),
                        world_ground (),
                        m_sky.sky (),
                        session (),
                        m_home_base_position,
                        m_spawn_position);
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

      // A screenshot plays a shot list it names (MOPPE_OPENING=file),
      // so that a still can be taken from any pose the grammar writes.
      const char* list = opening_choice;
      std::error_code opening_ec;
      const bool posed = list &&
                         std::filesystem::is_regular_file (list, opening_ec) &&
                         !opening_ec && m_capture.taking_still ();
      const bool automated = (m_capture.taking_still () && !posed) ||
                             moppe::environment ("MOPPE_DEMO") ||
                             moppe::environment ("MOPPE_WALK");
      const char* customizer_env = moppe::environment ("MOPPE_CUSTOMIZER");
      const bool forced_customizer =
        customizer_env && std::string_view (customizer_env) != "0" &&
        std::string_view (customizer_env) != "off" &&
        std::string_view (customizer_env) != "none";

      if (moppe::environment ("MOPPE_CUSTOMIZER_DEMO")) {
        // A second hiker and a red metallic pickup for captures, including
        // companion sessions where we want to tell the two players apart.
        m_customization.avatar.physique = Physique::Broad;
        m_customization.avatar.hairstyle = HairStyle::Swept;
        m_customization.avatar.facial_hair = FacialHair::Moustache;
        m_customization.avatar.neckerchief = Neckerchief::Honey;
        m_customization.avatar.eyewear = Eyewear::Shades;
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
        logic ().m_customization = m_customization;
        m_company.prefer (m_customization.avatar.nearest_outfit ());
      }

      // Pinned wardrobe for a take, independent of the outfit palette.
      if (const char* cloak = moppe::environment ("MOPPE_CLOAK")) {
        const std::string_view dye = cloak;
        if (dye == "pine")
          m_customization.avatar.cloak = Cloak::Pine;
        else if (dye == "rust")
          m_customization.avatar.cloak = Cloak::Rust;
        else if (dye == "saffron")
          m_customization.avatar.cloak = Cloak::Saffron;
        else if (dye == "off")
          m_customization.avatar.cloak = Cloak::None;
        logic ().m_customization.avatar = m_customization.avatar;
      }
      if (const char* hair = moppe::environment ("MOPPE_HAIR")) {
        if (std::string_view (hair) == "long")
          m_customization.avatar.hairstyle = HairStyle::Long;
        else if (std::string_view (hair) == "yule")
          m_customization.avatar.hairstyle = HairStyle::Yule;
        logic ().m_customization.avatar = m_customization.avatar;
      }
      if (const char* who = moppe::environment ("MOPPE_AVATAR")) {
        if (std::string_view (who) == "gardener")
          m_customization.avatar.gardener = true;
        else if (std::string_view (who) == "hiker")
          m_customization.avatar.gardener = false;
        logic ().m_customization.avatar = m_customization.avatar;
      }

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
        open_customizer (true, initial_tab);
      } else if (show_opening &&
                 (posed || (!automated && !m_skip_cinematic_requested))) {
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
    }
  }
}
