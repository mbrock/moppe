// Activating a generated world: its water, surface, stars, spawn, forest,
// boulders and mushrooms, and the terrain upload.

#include <moppe/environment.hh>
#include <moppe/game/boatyard.hh>
#include <moppe/game/cairn.hh>
#include <moppe/game/game.hh>
#include <moppe/game/market.hh>
#include <moppe/game/outing_obstacles.hh>
#include <moppe/game/place_names.hh>
#include <moppe/game/river_stones.hh>
#include <moppe/game/world_rasters.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/profile.hh>
#include <moppe/terrain/readings.hh>

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <utility>

namespace moppe {
  namespace game {
    WorldGround MoppeGame::world_ground () const {
      WorldGround ground { world (),
                           generated_world (),
                           m_trunk_field,
                           m_land_relief,
                           play_season () == Season::Winter };
      // The ground is also queried before the player enters a world.
      if (!m_session)
        return ground;
      auto& melt = ground.snow_melt;
      static_assert (max_companions + 1 <= SnowMelt {}.patches.size ());
      const auto& camp = logic ().m_camp;
      melt.add (camp.hearth, hearth_thaw (camp, logic ().m_total_time));
      for (const auto& peer : m_company.peers)
        if (peer.snapshot && peer.snapshot->hearth_laid)
          melt.add (peer.snapshot->hearth, peer.thaw);
      return ground;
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
      if (const auto& yard = m_places.layout.boatyard)
        ground.under_cover = yard->covered (at, m_places.layout.period);
      if (const auto& day = m_places.layout.market) {
        for (const auto& h : day->halls)
          if (h.covered (at, m_places.layout.period)) {
            ground.under_cover = true;
            break;
          }
        if (!ground.under_cover)
          for (const auto& n : day->neighbours)
            if (n.covered (at, m_places.layout.period)) {
              ground.under_cover = true;
              break;
            }
      }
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
      if (play_season () == Season::Winter) {
        const auto ground = world_ground ();
        const auto forward = ground.trail_heading ();
        const auto side =
          unit_direction (cross (Vec3 (0, 1, 0), direction_value (forward)));
        for (int sign : { -1, 1 }) {
          const auto site =
            plan (m_home_base_position + quantity_cast<isq::position_vector> (
                                           along (side, 2.8f * sign * u::m) -
                                           along (forward, 3.f * u::m)));
          if (ground.water_depth (site) > terrain::ElevationChange {})
            continue;
          draw_snowman (
            m_home_base_marker,
            ground.on_ground (site),
            unit_direction (normalized (-direction_value (forward) -
                                        direction_value (side) * (.4f * sign))),
            (sign > 0 ? 1.f : .76f) * scale_factor[one],
            sign > 0 ? DisplayColor (.24f, .42f, .72f)
                     : DisplayColor (.88f, .68f, .20f));
        }
      }
    }

    void MoppeGame::refresh_ice () {
      const GeneratedWorld* gen = m_generated_world.get ();
      const map::SurfaceGeometry* surf = &surface ();
      const auto ground = world_ground ();
      const auto freeze_y = ground.freeze_line ();
      const terrain::SurfaceElevation no_ice =
        terrain::surface_elevation_point (-1e30f * u::m);
      mov::attach_ice (
        *surf,
        [gen, surf, freeze_y, no_ice, winter = ground.winter] (
          plan_position_t pt) -> terrain::SurfaceElevation {
          const position_t where = at_height (pt, 0.0f * u::m);
          const terrain::SurfaceElevation field =
            spatial::sample<terrain::surface_elevation> (*surf, where);
          if (!winter && field < freeze_y - 30.0f * u::m)
            return no_ice;
          const terrain::WaterView water = gen->water_view ();
          if (!water)
            return no_ice;
          const terrain::SurfaceElevation level =
            water.sample<terrain::surface_elevation> (where);
          // The ground patch checks ice against the local
          // bed. A fine bank can recede past the coarse one.
          if (level < freeze_y ||
              (level <= field &&
               !water.wet_support (
                 spatial::get<terrain::surface_elevation> (*surf), where)))
            return no_ice;
          if (!water.holds_ice (pt))
            return no_ice;
          return level;
        });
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
      m_studio_checkpoint.reset ();
      std::unique_ptr<GeneratedWorld> retired_world =
        std::move (m_generated_world);
      std::unique_ptr<GameSession> retired_session = std::move (m_session);
      m_generated_world = std::move (completed);
      m_params = m_generated_world->params ();
      m_land_relief =
        world ().landscape.snow_relief (terrain::measure_climatic_relief (
          surface (), terrain::surface_elevation_point (world ().water_level)));
      m_snow_revision = 0;
      m_recipe = m_generated_world->recipe ();
      // Before the session places anything: its bodies stand on the refined
      // surface (when active), on roads, and on lake ice.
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
          m_generated_world->coarse_drainage_log2 (),
          terrain::RockShelves (m_generated_world->readings (),
                                surface (),
                                m_generated_world->water_surface (),
                                m_recipe.seed ().value),
          terrain::ChannelBeds (
            m_generated_world->rivers (),
            m_generated_world->water_surface (),
            spatial::get<terrain::surface_elevation> (surface ())));
        if (m_fine_terrain->active ())
          mov::attach_refinement (surface (), m_fine_terrain.get ());
        else
          m_fine_terrain.reset ();
      }
      mov::attach_roads (surface (), &m_generated_world->road_surface ());
      refresh_ice ();
      m_letters.reset ();
      m_walk = {};
      {
        MOPPE_PROFILE_ZONE ("startup.session");
        m_session = std::make_unique<GameSession> (world (), surface ());
        if (retired_session)
          logic ().m_customization = retired_session->logic ().m_customization;
        else
          logic ().m_customization.avatar =
            AvatarCustomization::for_season (play_season ());
        auto& goals = m_phone.goals ();
        const bool live = m_capture.keeping_pace () &&
                          (!environment ("MOPPE_WALK") ||
                           environment ("MOPPE_WALK_START_ONLY")) &&
                          !environment ("MOPPE_DEMO");
        if (!goals.started ())
          goals.start (live ? platform::cache_path ("trail-goals.txt") : "");
        if (live) {
          session ().set_badges (int (goals.total ()));
          if (!retired_session ||
              !session ().unlocked (
                logic ().m_customization.vehicle.starting_vehicle))
            logic ().m_customization.vehicle.starting_vehicle = Machine::bike;
        }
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
        for (const auto& run : generated_world ().trails ().downhills) {
          const auto post = [&] (std::span<const plan_position_t> path) {
            const auto d = direction_of (path[1] - path[0]);
            const auto side = plan_unit_direction (
              Vec2 (-plan_value (d).z (), plan_value (d).x ()));
            const auto at = path.front () + along (d, 5.f * u::m) +
                            along (side, run.half_width + .7f * u::m);
            m_signs.add_path (at, m_sign_names.size (), run.name, path, true);
          };
          // Post the fork too. Keep the full approach last so a map
          // click gets the itinerary starting on the public road.
          if (run.approach.size () > run.start + 1)
            post (std::span (run.points).first (run.start + 1));
          post (run.approach);
          m_sign_names.push_back (run.name);
        }
      }
    }

    BuildSteps
    MoppeGame::prepare_world_water (std::vector<TrailBlaze>& blazes) {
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
      {
        MOPPE_PROFILE_ZONE ("startup.tunnels");
        m_tunnels.rebuild (
          r, surface (), generated_world ().roads (), m_heads_up.hud.font ());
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
        },
        generated_world ().trails ().downhills,
        &blazes);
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
      const std::string_view demo = m_demo.options ().name;
      if (demo == "forest")
        move_spawn_to_forest ();
      // It is a walking game first: the rider stands beside the parked
      // bike. The demo autopilot still starts riding, unless a scripted
      // walk (MOPPE_WALK) asks for the feet.
      if (demo.empty () || moppe::environment ("MOPPE_WALK")) {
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
              name == "cast" || name == "trio")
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
      if (!demo.empty () &&
          logic ().m_doing == Doing::driving (Machine::bike)) {
        if (demo == "jeep")
          session ().set_mode (Doing::driving (Machine::jeep));
        else if (demo == "tractor")
          session ().set_mode (Doing::driving (Machine::tractor));
        else if (demo == "caddy")
          session ().set_mode (Doing::driving (Machine::caddy));
        else if (demo == "mountain_bike")
          session ().set_mode (Doing::driving (Machine::mountain_bike));
        else if (demo == "long_john")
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
      const auto trees = world ().landscape.levels[Landscape::forests];
      const ForestStreamContext ctx {
        .generated = m_generated_world.get (),
        .places = &m_places.layout,
        .fine_terrain = m_fine_terrain.get (),
        .seed = recipe ().seed ().value ^ 0xa34c91e5U,
        .spacing = (trees == Landscape::high  ? 3.8f
                    : trees == Landscape::low ? 9.f
                                              : 5.f) *
                   u::m,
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
                                world_raster_files ("stand.bin"),
                                m_graphics.contact_view);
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
        const plan_displacement_t apart = plan (at) - plan (spawn);
        std::cerr << "moppe: nearest mushrooms ("
                  << mushroom_plural (m_mushrooms.site (*first).kind) << ") "
                  << meters_value (hypot (x_of (apart), z_of (apart)))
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

    void MoppeGame::settle_signposts () {
      m_signs.settle_shafts (
        m_trunk_field,
        WorldPlaces::sign_obstacles,
        [this] (const plan_position_t& at) {
          return generated_world ().road_surface ().ground (
            at, world_ground ().elevation (at));
        },
        m_fine_terrain ? m_fine_terrain->revision () : 0);
    }

    void MoppeGame::sync_yard_obstacles () {
      if (const auto& plot = m_places.riga.kalna) {
        m_places.riga_walk.sync (m_trunk_field,
                                 WorldPlaces::garden_obstacles,
                                 m_places.riga,
                                 logic ().m_riga.yard,
                                 places_period ());
        const auto& play = logic ().m_sand;
        const auto state = sand::obstacle_state (play);
        if (m_places.published_sand != state) {
          sand::obstacles (m_trunk_field, WorldPlaces::sand_site, *plot, play);
          m_places.published_sand = state;
        }
      }
    }

    void MoppeGame::settle_obstacles (bool with_places) {
      if (with_places) {
        settle_signposts ();
        m_trunk_field.set_tile_trunks (WorldPlaces::landscape_trunks,
                                       m_places.landscape.colliders ());
        m_trunk_field.append_boxes (m_places.landscape.floors ());
        m_trunk_field.append_boxes (m_places.orchard.terraces);
        m_trunk_field.append_trunks (m_places.orchard.trees);
        m_places.published_plank.reset ();
        m_trunk_field.append_trunks (m_places.base_landscape.colliders ());
        m_trunk_field.append_boxes (m_places.base_landscape.box_colliders ());
        m_places.published_door.reset ();
        m_places.market_obstacles = {};
        if (const auto& day = m_places.layout.market)
          m_places.market_obstacles.sync (m_trunk_field,
                                          WorldPlaces::market_site,
                                          *day,
                                          world_ground (),
                                          bus_time (logic ()));
        m_places.convivial_landscape.publish_colliders (
          m_trunk_field, WorldPlaces::site_trunks);
        m_trunk_field.append_boxes (bus_stop_colliders (m_places.bus));
        m_bridges.append_obstacles (m_trunk_field);
        outing_obstacles (m_trunk_field, world_ground ());
        m_trunk_field.append_trunks (m_places.city.colliders ());
        m_trunk_field.append_boxes (m_places.city.rooms ());
        m_trunk_field.append_trunks (m_places.railway.piers ());
        m_trunk_field.append_boxes (m_places.railway.platforms ());
        m_trunk_field.append_boxes (m_places.riga_walk.boxes);
        m_places.published_sand.reset ();
        sync_yard_obstacles ();
        m_places.sauna_obstacles (m_trunk_field);
        m_places.sauna_doors (m_trunk_field, true, true);
        return;
      }
      m_built_run.reset ();
      m_cable_site.reset ();
      std::vector<mov::Trunk> obstacles;
      obstacles.reserve (m_boulders.colliders ().size ());
      obstacles.insert (obstacles.end (),
                        m_boulders.colliders ().begin (),
                        m_boulders.colliders ().end ());
      const terrain::TerrainDomain& domain = surface ().domain ();
      m_places.cliffs = {};
      m_trunk_field.set_trunks (
        std::move (obstacles),
        plan_extent (domain.period_x (), domain.period_z ()));
      if (m_trunk_field.trunk_count ())
        std::cerr << "moppe: obstacle colliders: "
                  << m_trunk_field.trunk_count ()
                  << " (Box3D, streamed around the rider)" << std::endl;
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
