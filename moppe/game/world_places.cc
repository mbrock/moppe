// The places at the ends of the roads and what lives there: farms and their
// barns, the animals and poultry, eggs in the nest boxes, and the
// sanctuaries' beacons (world_places.hh).

#include <moppe/carpentry/brygga.hh>
#include <moppe/environment.hh>
#include <moppe/game/boatyard.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/guest_book.hh>
#include <moppe/game/lake_route.hh>
#include <moppe/game/market.hh>
#include <moppe/game/rail_route.hh>
#include <moppe/game/scene_lights.hh>
#include <moppe/game/school.hh>
#include <moppe/game/shore_plan.hh>
#include <moppe/game/structure_shading.hh>
#include <moppe/game/world_places.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/ground_contact.hh>
#include <moppe/parallel.hh>
#include <moppe/profile.hh>
#include <moppe/shared/farm_model.hh>
#include <moppe/shared/site_frame.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/readings.hh>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace moppe::game {
  namespace {
    proportion_t pier_care (const ShoreVisit& shore) {
      const auto* setting = environment ("MOPPE_SHORE_CARE");
      if (!setting || !*setting)
        return shore_care (shore.delivery);
      const std::string_view view = setting;
      if (view == "tended")
        return .9f * proportion[one];
      if (view == "remote")
        return .1f * proportion[one];
      throw std::runtime_error ("MOPPE_SHORE_CARE expects tended or remote");
    }

    using PierBed = std::shared_ptr<const terrain::FineTerrainSnapshot>;
    // Get the same bearings even if we start a kilometre inland.
    // These samples do not move the player's fine terrain window.
    market::Levels levels (const WorldGround& site,
                           plan_position_t root,
                           meters_t reach,
                           PierBed* previous = nullptr) {
      const auto& land = site.surface ();
      const auto& roads = site.generated.road_surface ();
      const auto* cache = mov::attached_refinement (land);
      PierBed fine;
      if (cache && cache->active ()) {
        const auto& domain = cache->coarse_domain ();
        const auto step = std::max (domain.spacing_x (), domain.spacing_z ());
        const auto radius = reach + step / 4;
        // Neighbouring proposals often share a whole refinement tile.
        const auto corner = plan_displacement (radius, radius);
        if (previous && *previous &&
            (*previous)->sample_height (root - corner) &&
            (*previous)->sample_height (root + corner))
          fine = *previous;
        else {
          fine = cache->snapshot_around (root, radius);
          if (previous)
            *previous = fine;
        }
      }
      return [&land, &roads, fine = std::move (fine)] (plan_position_t at) {
        const auto top = mov::mesh_triangle (land, at, fine.get (), &roads);
        auto h = fine ? fine->sample_height (at) : std::nullopt;
        if (!h)
          h = spatial::sample<terrain::surface_elevation> (
            land, at_height (at, meters_t {}));
        return carpentry::Sounding {
          top.height, meters_t (roads.ground (at, *h).delta_from_zero ())
        };
      };
    }

    bool fit_bearings (Jetty& pier,
                       const WorldGround& site,
                       proportion_t care,
                       Boatyard* yard = nullptr,
                       Harbor* port = nullptr,
                       PierBed* previous = nullptr) {
      using namespace carpentry;
      const auto reach =
        std::max (pier.length, yard ? 12.f * u::m : meters_t {});
      const auto reading =
        levels (site, plan (pier.root), reach + pier.half_width, previous);
      const auto lake = pier.deck - shore_freeboard;
      const auto side = spatial::left_of (pier.out);
      const auto bed = [&] (meters_t station, meters_t offset) {
        const auto at = terrain::wrap (
          plan (spatial::moved (
            spatial::moved (pier.root, pier.out, station), side, offset)),
          site.period ());
        const auto h = reading (at);
        const auto level = meters_t (lake.delta_from_zero ());
        return Sounding { h.surface - level, h.floor - level };
      };
      auto stage = port ? fit_wharf (*port, bed, site.period ())
                        : fit_brygga (pier.length, pier.half_width, care, bed);
      if (!stage)
        return false;
      if (yard) {
        const SiteFrame bay { pier.root, pier.out };
        auto& path = yard->path.points;
        // Look back beyond the straight run to the water. Keep the
        // inside of that turn open to somebody shouldering a board.
        meters_t approach {};
        for (auto it = path.rbegin (); it != path.rend (); ++it) {
          const auto offset =
            bay.local (at_height (*it, meters_t {}), site.period ());
          if (length (plan (offset)) > 12.f * u::m) {
            approach = x_of (offset);
            break;
          }
        }
        yard->workshop = fit_work_bay (bed, approach);
        if (const auto& roof = yard->workshop)
          std::cerr << "moppe: workshop " << roof->bents.size () - 1
                    << " bays, bench at " << meters_value (roof->bench.x)
                    << " m, tie " << meters_value (roof->tie)
                    << " m above the lake\n";
      }
      pier.deck = lake + stage->deck;
      pier.root = terrain::at_elevation (plan (pier.root), pier.deck);
      pier.fitted = std::make_shared<const Brygga> (std::move (*stage));
      return true;
    }

    // Start at the wet lip of the outlet. Follow its connected sheet,
    // including across a world seam, rather than the nearest bank of
    // any water at roughly the right height.
    struct LakePier {
      std::optional<WorldLayout::LakeLanding> landing;
      Jetty jetty;
      std::string report;
    };

    // Reads the plan without changing it, so that all lakes can be
    // sounded at once.
    LakePier fit_lake_landing (const WorldLayout& places,
                               const WorldGround& ground,
                               const WorldPlaces::TrunkGatherer& gather,
                               terrain::RiverReachId outlet) {
      std::ostringstream report;
      // Keep piers at their year-round sites. Seasonal ice closes a
      // berth without forcing a new search along the whole shoreline.
      auto permanent = ground;
      permanent.winter = false;
      const auto& world = ground.generated;
      const auto id = world.rivers ().reaches[outlet].upstream_body;
      const auto& lake = world.water_bodies ()[id];
      const auto& grid = ground.surface ().domain ();
      const auto point = [&] (terrain::TerrainIndex i) {
        return plan_position (grid.spacing_x () * float (i.column),
                              grid.spacing_z () * float (i.row));
      };
      const auto start = grid.index (lake.outlet_cell.value);
      const auto mouth = point (start);
      const auto site = ground.place_ground ();
      const auto water = world.water_view ();
      // Backwater can raise the entire sheet above its flood spill.
      const auto level = water.sample<terrain::surface_elevation> (
        at_height (mouth, meters_t {}));
      std::vector<terrain::TerrainIndex> queue { start };
      std::unordered_set<std::size_t> seen { lake.outlet_cell.value };
      std::vector<std::pair<plan_position_t, plan_position_t>> banks;
      for (std::size_t i = 0; i < queue.size (); ++i) {
        const auto wet = point (queue[i]);
        for (int z = -1; z <= 1; ++z)
          for (int x = -1; x <= 1; ++x) {
            const auto cell = grid.shifted (queue[i], x, z);
            if (seen.contains (grid.offset (cell)))
              continue;
            const auto p = point (cell);
            if (site.ground (p) < level) {
              seen.insert (grid.offset (cell));
              const auto h = water.sample<terrain::surface_elevation> (
                at_height (p, meters_t {}));
              if (abs (h - level) < .005f * u::m)
                queue.push_back (cell);
              continue;
            }
            // Leave the turn into the river open for a passing boat.
            if (length (terrain::torus_offset (mouth, wet, site.period)) <
                60.f * u::m)
              continue;
            banks.emplace_back (p, wet);
          }
      }

      PierBed bed;
      // Prefer a long run in. In a tight cove try a shorter approach
      // and bearings between the eight grid directions before giving up.
      const auto step = grid.spacing_x ();
      // Some lakes are barely 30 cm deep even in the middle. Reserve
      // those lanes for a shallow craft (the unloaded ski draws 15 cm).
      for (auto [run, clearance] : { std::pair { 60.f * u::m, .30f * u::m },
                                     std::pair { 30.f * u::m, .30f * u::m },
                                     std::pair { 30.f * u::m, .20f * u::m } })
        for (const auto& [dry, wet] : banks) {
          const auto across = spatial::left_of (
            direction_of (terrain::torus_offset (wet, dry, site.period)));
          for (auto offset :
               { meters_t {}, -step / 2, step / 2, -step / 4, step / 4 }) {
            if (run == 60.f * u::m && offset != meters_t {})
              break;
            const auto p =
              terrain::wrap (dry + along (across, offset), site.period);
            auto pier = shore_pier_between (p, wet, level, site, clearance);
            if (!pier || ground.on_road (plan (pier->root), 3.f * u::m, true) ||
                cleared (places.layout, pier->root))
              continue;
            const auto reach = pier->length + 4.f * u::m;
            const auto trees = gather
                                 ? gather (pier->root, reach)
                                 : ground.trunks.gather (pier->root, reach);
            pier = fit_shore_trees (*pier, site, trees, {});
            if (!pier)
              continue;
            const auto berth = shore_skiff_berth (*pier, site, clearance);
            if (!berth ||
                abs (y_of (*berth) - level.delta_from_zero ()) > .05f * u::m)
              continue;
            // Keep the original preference for an inlet on high lakes.
            // The submerged current still identifies the inlet when
            // ice covers it. It does not certify a navigable surface.
            bool ice = ground.frozen_water (plan (*berth));
            if (run == 60.f * u::m && ice &&
                permanent.frozen_water (plan (*berth))) {
              const auto flow = water.sample<terrain::water_velocity> (*berth);
              const speed_t speed =
                length (plan (flow.numerical_value_in (u::m / u::s))) * u::m /
                u::s;
              if (speed < terrain::WaterView::ice_threshold)
                continue;
            }
            const auto approach =
              lake_approach (*berth, pier->out, site, run, clearance);
            if (!approach ||
                !fit_bearings (
                  *pier, ground, .9f * proportion[one], nullptr, nullptr, &bed))
              continue;
            // Ice at either the berth or its approach closes it to boats.
            const auto entry = approach->entry, turn = approach->turn;
            for (int j = 0; j <= 30 && !ice; ++j) {
              const auto t = float (j) / 30;
              ice = ground.frozen_water (turn + (entry - turn) * t) ||
                    ground.frozen_water (turn + (plan (*berth) - turn) * t);
            }
            report << "moppe: lake " << id.value << " pier "
                   << meters_value (x_of (pier->root)) << ' '
                   << meters_value (y_of (pier->root)) << ' '
                   << meters_value (z_of (pier->root)) << " facing "
                   << direction_value (pier->out)[0] << ' '
                   << direction_value (pier->out)[2] << " length "
                   << meters_value (pier->length) << " berth "
                   << meters_value (x_of (*berth)) << ' '
                   << meters_value (z_of (*berth)) << " approach "
                   << meters_value (x_of (entry)) << ' '
                   << meters_value (z_of (entry)) << (ice ? " ice" : " open")
                   << " clearance " << meters_value (clearance) << '\n';
            return { WorldLayout::LakeLanding { .lake = id,
                                                .outlet = outlet,
                                                .stage = {},
                                                .berth = *berth,
                                                .approach = *approach,
                                                .ice_on_approach = ice,
                                                .sheet = std::move (queue) },
                     *pier,
                     report.str () };
          }
        }
      report << "moppe: lake " << id.value << " no berth, " << queue.size ()
             << " cells at " << terrain::surface_elevation_value (level)
             << " m, maximum depth " << meters_value (lake.maximum_depth)
             << " m\n";
      return { {}, {}, report.str () };
    }
  }

  namespace {
    void open_yard_paths (PlacesPlan& places,
                          const WorldGround& ground,
                          const Boatyard& yard) {
      for (const auto* trail : { &yard.path, &yard.woodlot })
        trail->clear_way (places, ground.place_ground (), 1.6f * u::m);
      const auto& pier = yard.jetty;
      places.clearings.push_back (
        { ground.on_ground (yard.path.post), 1.5f * u::m });
      for (auto d = -9.f * u::m; d <= pier.length; d += 2.f * u::m) {
        const auto p = spatial::moved (pier.root, pier.out, d);
        places.clearings.push_back (
          { p, d < meters_t {} ? 4.7f * u::m : 2.f * u::m });
      }
    }

    void fit_working_berth (PlacesPlan& places,
                            const WorldGround& ground,
                            const std::optional<Jetty>& client) {
      if (!places.boatyard)
        return;
      auto yard = std::make_shared<Boatyard> (*places.boatyard);
      places.boatyard.reset ();
      if (!client ||
          !fit_bearings (
            yard->jetty, ground, .9f * proportion[one], yard.get ())) {
        std::cerr << "moppe: no service between these banks\n";
        return;
      }
      auto route =
        sound_crossing (yard->jetty, *client, ground.place_ground ());
      if (!route) {
        std::cerr << "moppe: the adjusted berth closed the route\n";
        return;
      }
      yard->crossing = std::move (*route);
      const auto& jetty = yard->jetty;
      std::cerr << "moppe: boatyard " << yard->name << " at "
                << meters_value (x_of (jetty.root)) << ' '
                << meters_value (y_of (jetty.root)) << ' '
                << meters_value (z_of (jetty.root)) << ", "
                << meters_value (yard->woodlot.distance) << " m to wood, "
                << meters_value (yard->path.distance) << " m to stage, "
                << meters_value (yard->crossing.distance) << " m by skiff, "
                << meters_value (yard->crossing.least_depth)
                << " m minimum depth"
                << ", " << seconds_value (yard->travel_time ()) << " s\n";
      places.stages.push_back (jetty);
      places.boatyard = std::move (yard);
    }
  }

  WorldLayout::WorldLayout (const WorldGround& ground,
                            std::uint32_t world_seed,
                            std::span<const std::string> names,
                            const position_t& spawn,
                            std::span<const std::string> route_names) {
    MOPPE_PROFILE_ZONE ("startup.plan_places");
    m_seed = world_seed;
    layout = plan_places (ground.generated.roads (),
                          ground.place_ground (),
                          static_cast<std::uint32_t> (world_seed) ^ 0x91ace5u,
                          &ground.generated.route_graph ());
    const terrain::WaterView sheet = ground.generated.water_view ();
    base = plan_trailhead_base (
      ground.place_ground (),
      spawn,
      ground.trail_heading (),
      [sheet, &ground] (plan_position_t at) {
        return sheet ? sheet.sample<terrain::surface_elevation> (
                         at_height (at, 0.0f * u::m))
                     : ground.still_water (at);
      },
      &layout,
      &ground.generated.route_graph ());
    append_base_clearings (base, layout);
    // Convivial nested centers and wayside terraces along the route graph.
    convivial = plan_convivial_places (ground.generated.route_graph (),
                                       ground.place_ground (),
                                       world_seed ^ 0xc0115u,
                                       &layout,
                                       &base.earthworks,
                                       route_names);
    if (const char* file = environment ("MOPPE_SHORE_PLAN"); file && *file) {
      std::ifstream in (file);
      if (!in)
        throw std::runtime_error ("cannot open MOPPE_SHORE_PLAN");
      shore = read_shore_plan (in,
                               ground.place_ground (),
                               world_seed,
                               ground.world.resolution,
                               convivial,
                               &ground.generated.route_graph ());
      const auto& shore_trail = shore->trail;
      layout.clearings.push_back (
        { ground.on_ground (shore_trail.post), 1.6f * u::m });
      std::cerr << "moppe: shore plan: post "
                << meters_value (x_of (shore_trail.post)) << ' '
                << meters_value (z_of (shore_trail.post)) << ", "
                << meters_value (shore_trail.distance) << " m to the waterside";
      std::cerr << '\n';
      std::cerr << "moppe: shore supply by land, ";
      if (const auto& trip = shore->delivery)
        std::cerr << "from " << meters_value (x_of (trip->from)) << ' '
                  << meters_value (z_of (trip->from)) << ", "
                  << meters_value (trip->distance) << " m, "
                  << seconds_value (trip->time) << " s";
      else
        std::cerr << "no connected workshop";
      std::cerr << ", care " << pier_care (*shore).numerical_value_in (one)
                << '\n';
    }
    append_convivial_centers (convivial, layout);
    append_convivial_clearings (convivial, layout);
    earthworks = terrain::SiteEarthworks (ground.period ());
    for (const terrain::GradingPad& pad : base.earthworks.pads ())
      earthworks.add (pad);
    for (const terrain::GradingPad& pad : convivial.earthworks.pads ())
      earthworks.add (pad);
    // The bus's stops, kept clear of trees and rocks.
    bus = plan_bus_line (ground.generated.roads (),
                         names,
                         layout,
                         ground.place_ground (),
                         world_seed ^ 0xb05u,
                         ground.generated.route_graph ().places,
                         route_names);
    for (const BusStop& stop : bus.stops ())
      layout.clearings.push_back ({ position (terrain::torus_position_value (
                                      stop.shelter.value_or (stop.sign))),
                                    stop.shelter ? 4.0f * u::m : 2.0f * u::m });
    rail = plan_rail_route (ground, layout, bus);
    lift.plan (ground, rail);
    for (const auto& stop : lift.ferry ().stops ()) {
      const auto p = position (terrain::torus_position_value (stop.sign));
      const auto deck = terrain::surface_elevation_point (
        y_of (lift.ferry ().point (stop.along)) + 1.0f * u::m);
      layout.stages.push_back (
        { .root = terrain::at_elevation (moppe::plan (p), deck),
          .out = stop.forward,
          .length = stop.jetty,
          .deck = deck,
          .half_width = 1.1f * u::m });
      layout.clearings.push_back ({ p, 6.0f * u::m });
      std::cerr << "moppe: " << stop.name << " at " << meters_value (x_of (p))
                << ", " << meters_value (z_of (p)) << '\n';
    }
    // Leave the streets and existing buildings free. The same farm pads,
    // clearings and retained trees as natural settlements own collisions.
    for (const auto& [site, center] : ground.world.landscape.pins) {
      const bool town = site == Landscape::town;
      if (!town && site != Landscape::grove)
        continue;
      Farm village { .homestead = true };
      const int n = town ? 2 : 6;
      const auto step = (town ? 23.f : 8.f) * u::m;
      const auto room = (town ? 10.f : 2.5f) * u::m;
      for (int j = -n; j <= n; ++j)
        for (int i = -n; i <= n; ++i) {
          if (town ? (j == 0 || (i == 0 && abs (j) == 1))
                   : (i * i + j * j > n * n))
            continue;
          const auto at = terrain::wrap (
            center + plan_displacement ((float (i) + .35f * (j % 2)) * step,
                                        float (j) * step),
            ground.period ());
          const auto foot = ground.on_ground (at);
          if (cleared (layout, foot) || ground.on_road (at, room, true) ||
              !ground.open (at, room, 3.f * u::m))
            continue;
          layout.clearings.push_back ({ foot, room });
          if (town)
            village.buildings.push_back (
              { i == 0 ? Building::Kind::barn : Building::Kind::house,
                foot,
                unit_direction (Vec3 (0, 0, j < 0 ? 1.f : -1.f)) });
          else
            layout.plantings.push_back (
              { at, (13.f + float ((i * i + j * j) % 7)) * u::m, 3.f * u::m });
        }
      if (!village.buildings.empty ())
        layout.farms.push_back (std::move (village));
    }
    add_farm_pads (earthworks, layout.farms);
    city.plan (ground, rail, layout, earthworks);
    for (const terrain::GradingPad& pad : city.earthworks ().pads ())
      earthworks.add (pad);
    Railway::plan (rail, layout);
    sauna = plan_sauna (
      ground.place_ground (), layout, earthworks, spawn, sauna_trail);
    if (sauna) {
      // Leave the view along the trail clear. The vehicle bays can
      // now be on a different hill, far beyond the first bend.
      const auto from = sauna_trail.points.front ();
      const auto yard = terrain::torus_offset (
        from, plan (base.vehicle_garage.at), ground.period ());
      const auto ahead =
        base.vehicle_garage.valid && base.vehicle_garage.driveway.empty () &&
            length (yard) > 1.f * u::m
          ? direction_of (yard)
          : plan_unit_direction (
              plan (direction_value (ground.trail_heading ())));
      sauna_trail.place_post (ground.place_ground (), ahead);
      sauna_trail.post = terrain::wrap (sauna_trail.post, ground.period ());
      layout.clearings.push_back (
        { ground.on_ground (sauna_trail.post), 1.6f * u::m });
      const auto& f = direction_value (sauna->forward);
      std::cerr << "moppe: sauna at " << meters_value (x_of (sauna->at)) << " "
                << meters_value (y_of (sauna->at)) << " "
                << meters_value (z_of (sauna->at)) << " facing " << f[0] << " "
                << f[2] << " pier " << meters_value (sauna->landing) << " m, "
                << meters_value (sauna_trail.distance) << " m on foot\n";
    }
    riga = plan_riga_sites (ground, layout, earthworks, spawn, world_seed);
    if (shore && shore->jetty) {
      auto yard = plan_boatyard (layout, ground.place_ground (), *shore->jetty);
      if (yard &&
          (!shore->delivery || yard->travel_time () < shore->delivery->time) &&
          !ground.frozen_water (yard->crossing.points.front ())) {
        const auto& farm = layout.farms[yard->farm];
        yard->name = !farm.homestead && farm.place < names.size ()
                       ? names[farm.place]
                       : "Båtbygget";
        open_yard_paths (layout, ground, *yard);
        layout.boatyard = std::make_shared<const Boatyard> (std::move (*yard));
      }
    }
    if (const auto* setting = environment ("MOPPE_MARKETS");
        !setting || *setting != '0') {
      MOPPE_PROFILE_ZONE ("startup.sound_harbors");
      sound_harbors (layout,
                     ground.generated.route_graph (),
                     ground.place_ground (),
                     route_names);
    }
    layout.index_footprints ();
    std::cerr << "moppe: railway: " << meters_value (rail.length ()) << " m, "
              << rail.buses () << " trains, " << rail.stops ().size ()
              << " stations" << (lift.active () ? ", lift bridge" : "") << '\n';
    for (const auto& stop : rail.stops ()) {
      const auto p = terrain::torus_position_value (stop.sign);
      std::cerr << "moppe: " << stop.name << " at " << p[0] << ", " << p[1]
                << ", " << p[2] << '\n';
    }
  }

  void WorldPlaces::install (WorldLayout&& draft, GameSession& session) {
    static_cast<WorldLayout&> (*this) = std::move (draft);
    m_site_revision = 0;
    session.logic ().m_beacons.assign (layout.sanctuaries.size (), Beacon {});
    // Each barn lived in has its row of nest boxes, with the eggs laid
    // in them before the walker came.
    nests.clear ();
    for (const Building* barn : kept_barns ()) {
      const Mat4 frame = building_frame (*barn);
      const direction_t out =
        unit_direction (frame.transform_vector (Vec3 (1, 0, 0)));
      for (const displacement_t& nest :
           { displacement (farm_model::barn_nest_0),
             displacement (farm_model::barn_nest_1),
             displacement (farm_model::barn_nest_2),
             displacement (farm_model::barn_nest_3) })
        nests.push_back ({ .at = moppe::position (frame.transform_point (
                             displacement_value (nest) + Vec3 (0, 0.03f, 0))),
                           .out = out });
    }
    session.logic ().m_nests =
      first_eggs (nests.size (), session.logic ().m_day_hours, egg_seed ());
    // The farmhouses and the barns can be walked into; the camera
    // keeps inside.
    std::vector<IndoorRoom> rooms;
    for (const Farm& farm : layout.farms)
      for (const Building& b : farm.buildings) {
        if (farm.ruined || b.kind == Building::Kind::mill)
          continue;
        const Vec3& fv = direction_value (b.forward);
        const direction_t f =
          unit_direction (normalized (Vec3 (fv[0], 0.0f, fv[2])));
        const bool barn = b.kind == Building::Kind::barn;
        const meters_t half_x =
          barn ? barn_inside_half_x - 0.1f * u::m : 3.38f * u::m;
        const meters_t half_z =
          barn ? barn_inside_half_z - 0.1f * u::m : 2.38f * u::m;
        const meters_t floor = barn ? 0.3f * u::m : 0.6f * u::m;
        const meters_t ceiling = barn ? 3.4f * u::m : 2.96f * u::m;
        rooms.push_back (
          { .centre = b.at,
            .x = unit_direction (
              Vec3 (direction_value (f)[2], 0.0f, -direction_value (f)[0])),
            .half_x = half_x,
            .half_z = half_z,
            .floor = floor,
            .ceiling = ceiling });
      }
    const std::vector<IndoorRoom> compound_rooms = base_rooms (base);
    rooms.insert (rooms.end (), compound_rooms.begin (), compound_rooms.end ());
    if (sauna) {
      using namespace sauna_layout;
      const auto& f = direction_value (sauna->forward);
      rooms.push_back ({
        .centre = sauna->world (displacement (vestibule_width / 2, {}, {})),
        .x = unit_direction (Vec3 (f[2], 0, -f[0])),
        .half_x = half_width + vestibule_width / 2,
        .half_z = half_depth,
        .ceiling = peak,
        .cutaway = true,
      });
    }
    add_riga_rooms (riga, rooms);
    session.set_rooms (std::move (rooms), layout.period);
    session.logic ().m_their_beacons.assign (session.logic ().m_beacons.size (),
                                             Beacon {});
    session.logic ().m_beacon_burn.assign (session.logic ().m_beacons.size (),
                                           0.0f * proportion[one]);
  }

  void fit_markets (WorldLayout& world,
                    const WorldGround& ground,
                    const market::GuestBook* book) {
    auto& layout = world.layout;
    if (layout.market && !layout.market->fitted) {
      MOPPE_PROFILE_ZONE ("startup.fit_harbors");
      auto day = std::make_shared<MarketDay> (*layout.market);
      auto& ports = day->ports;
      // Each wharf reads only its own bed. Fit them side by side, then
      // name and keep them in their planned order.
      std::vector<std::uint8_t> berths (ports.size ());
      parallel_chunks (
        ports.size (), 1, [&] (std::size_t begin, std::size_t end) {
          for (auto i = begin; i < end; ++i)
            berths[i] = fit_bearings (ports[i].jetty,
                                      ground,
                                      .78f * proportion[one],
                                      nullptr,
                                      &ports[i]);
        });
      auto berth = berths.begin ();
      std::erase_if (ports, [&] (const Harbor& h) {
        if (!*berth++) {
          std::cerr << "moppe: " << h.name
                    << " has a shore path but no safe berth\n";
          return true;
        }
        layout.stages.push_back (h.jetty);
        const auto& j = h.jetty;
        std::cerr << "moppe: wharf " << h.name << " at "
                  << meters_value (x_of (j.root)) << ' '
                  << meters_value (y_of (j.root)) << ' '
                  << meters_value (z_of (j.root)) << " facing "
                  << direction_value (j.out)[0] << ' '
                  << direction_value (j.out)[2] << ", walk "
                  << meters_value (h.walk.distance) << " m, pier "
                  << meters_value (j.length) << " m, depth "
                  << meters_value (h.depth) << " m\n";
        return false;
      });
      day->dispatch (layout, world.convivial, ground.generated.route_graph ());
      const auto& graph = ground.generated.route_graph ();
      const auto land = ground.place_ground ();
      // Reading the fine ground takes far longer than raising a hall on it.
      // Halls go up in turn, since each keeps clear of those before it.
      const auto stops = market::stops (*day);
      std::vector<market::Levels> squares (stops.size ());
      parallel_chunks (
        stops.size (), 1, [&] (std::size_t begin, std::size_t end) {
          for (auto i = begin; i < end; ++i)
            squares[i] =
              levels (ground, graph.nodes[stops[i].node].at, 40.f * u::m);
        });
      for (std::size_t i = 0; i < stops.size (); ++i) {
        auto hall =
          market::raise_hall (stops[i], *day, graph, layout, land, squares[i]);
        if (!hall)
          continue;
        for (const auto& b : hall->bay.bents) {
          const auto centre =
            hall->frame.world (displacement ({}, {}, b.station));
          layout.clearings.push_back ({ centre, 4.f * u::m });
        }
        day->halls.push_back (std::move (*hall));
      }
      day->errands =
        market::errands (*day, graph, world.convivial, layout, land);
      for (const auto& e : day->errands)
        e.walk.clear_way (layout, land, 1.18f * u::m, e.fork);
      day->hauls = market::freight (
        *day, graph, world.convivial, layout, land, [&] (plan_position_t q) {
          return levels (ground, q, 40.f * u::m);
        });
      for (const auto& job : day->hauls)
        for (const auto* stop : { &job.load, &job.unload }) {
          stop->passenger.clear_way (layout, land, 1.15f * u::m);
          for (const auto& section : stop->legs)
            section.walk.clear_way (layout, land, 1.12f * u::m);
          for (int i = -2; i <= 2; ++i) {
            const auto p = terrain::wrap (
              stop->parking.frame.world ({}, i * 1.28f * u::m), land.period);
            layout.clearings.push_back (
              { terrain::at_elevation (p, land.ground (p)), 2.22f * u::m });
          }
        }
      day->suppers =
        market::provisions (*day, graph, world.convivial, layout, land);
      for (auto& meal : day->suppers) {
        meal.walk.clear_way (layout, land, 1.02f * u::m);
        if (!book)
          continue;
        const auto note = book->recall (meal);
        if (!note)
          continue;
        meal.remembered = true;
        if (!note->bend)
          continue;
        const auto at = *note->bend;
        meal.cupboard = market::fit_cupboard (
          meal, at, layout, land, levels (ground, at, 21.f * u::m));
        if (meal.cupboard)
          layout.clearings.push_back (
            { meal.cupboard->shelf.at, 1.32f * u::m });
      }
      day->neighbours =
        market::neighbours (*day, world.convivial, layout, land);
      for (auto& pair : day->neighbours) {
        if (book) {
          const auto memory = book->traces (pair);
          market::GroundLevel surface;
          if (memory.worn.pause)
            surface = [read =
                         levels (ground, *memory.worn.pause, 19.f * u::m)] (
                        plan_position_t q) { return read (q).surface; };
          market::follow (
            pair, memory.worn, *day, world.convivial, layout, land, surface);
          if (book->wet_seat (pair)) {
            pair.roof = market::shelter (pair, land.period, surface);
            if (market::share_roof (
                  pair, *day, world.convivial, layout, land, surface))
              pair.roof->through.clear_way (layout, land, 1.09f * u::m);
          }
        }
        pair.walk.clear_way (layout, land, 1.09f * u::m);
        if (const auto& seat = pair.bench) {
          world.convivial.props.push_back (
            { .kind = ConvivialPropKind::ViewBench,
              .at = seat->at,
              .forward = seat->forward,
              .clearing_radius = 2.67f * u::m,
              .has_footboard = true });
          layout.clearings.push_back ({ seat->at, 2.67f * u::m });
        }
      }
      for (auto& job : day->hauls) {
        job.homeward = market::plan_return (
          job,
          *day,
          graph,
          world.convivial,
          layout,
          land,
          [&] (plan_position_t q) { return levels (ground, q, 21.f * u::m); });
        if (const auto& home = job.homeward) {
          job.unload.ticket = "Pickup to " + day->halls[job.load.hall].name;
          for (const auto* turn : { &home->leaving, &home->parking })
            for (seconds_t t {}; t < turn->duration (); t += .65f * u::s) {
              const auto q =
                terrain::wrap (turn->drive (t).frame.at, land.period);
              layout.clearings.push_back (
                { terrain::at_elevation (q, land.ground (q)), 2.92f * u::m });
            }
        }
      }
      for (std::size_t i = 0; i < day->halls.size (); ++i) {
        auto& hall = day->halls[i];
        // Take the fine survey only for streets with two walks.
        market::Levels read;
        const auto level = [&] (plan_position_t q) {
          if (!read)
            read = levels (ground, plan (hall.table ()), 83.f * u::m);
          return read (q);
        };
        hall.arcade =
          market::arcade_for (i, *day, world.convivial, layout, land, level);
        if (hall.arcade)
          for (const auto& b : hall.arcade->bents)
            layout.clearings.push_back (
              { b.frame.at, b.half_span + 1.48f * u::m });
      }
      layout.index_footprints ();
      day->index_visits (layout);
      day->fitted = true;
      day->report ();
      layout.market = std::move (day);
    }
  }

  BuildSteps WorldPlaces::begin_build (render::Renderer* renderer,
                                       WorldGround ground,
                                       TrunkGatherer gather_trunks,
                                       StructureShading* shading,
                                       WorkCache* work) {
    const PlaceGround placed = ground.place_ground ();
    if (shore && shore->glade && shore->glade->radius <= 250.f * u::m) {
      const auto& glade = *shore->glade;
      const auto at = ground.on_ground (glade.center);
      const auto reach = glade.radius + 36.f * u::m;
      const auto stand = gather_trunks ? gather_trunks (at, reach)
                                       : ground.trunks.gather (at, reach);
      layout.tree_bench =
        fit_tree_bench (glade, shore->trail.points, stand, placed);
      if (const auto& b = layout.tree_bench) {
        const auto gaze = direction_value (b->at (b->outlook));
        std::cerr << "moppe: tree bench " << meters_value (x_of (b->root))
                  << ' ' << meters_value (y_of (b->root)) << ' '
                  << meters_value (z_of (b->root)) << ", bark "
                  << meters_value (b->bark) << " m, arc "
                  << (b->last - b->first) * 10 << " deg, facing " << gaze[0]
                  << ' ' << gaze[2] << '\n';
      }
    }
    if (shore && shore->jetty) {
      const auto root = shore->jetty->root;
      const auto trees = gather_trunks
                           ? gather_trunks (root, 40.f * u::m)
                           : ground.trunks.gather (root, 40.f * u::m);
      const auto& path = shore->trail.points;
      shore->jetty =
        fit_shore_trees (*shore->jetty,
                         placed,
                         trees,
                         length (path.back () - path[path.size () - 2]));
      if (shore->jetty &&
          !fit_bearings (*shore->jetty, ground, pier_care (*shore))) {
        std::cerr << "moppe: bank needs stairs, leaving the shore bare\n";
        shore->jetty.reset ();
      } else if (const auto& pier = shore->jetty) {
        layout.stages.push_back (*pier);
        std::cerr << "moppe: shore jetty " << meters_value (pier->length)
                  << " m from " << meters_value (x_of (pier->root)) << ' '
                  << meters_value (z_of (pier->root)) << " facing "
                  << direction_value (pier->out)[0] << ' '
                  << direction_value (pier->out)[2] << ", deck "
                  << meters_value (pier->fitted->deck) << " m, step "
                  << meters_value (pier->fitted->step) << " m\n";
      } else {
        std::cerr << "moppe: no room for a jetty among the trees\n";
      }
    }
    if (shore)
      fit_working_berth (layout, ground, shore->jetty);
    fit_markets (*this, ground);
    {
      MOPPE_PROFILE_ZONE ("startup.fit_lakes");
      const auto outlets = river_lake_outlets (ground.generated.water_bodies (),
                                               ground.generated.rivers ());
      std::vector<LakePier> piers (outlets.size ());
      parallel_chunks (
        outlets.size (), 1, [&] (std::size_t begin, std::size_t end) {
          for (auto i = begin; i < end; ++i)
            piers[i] =
              fit_lake_landing (*this, ground, gather_trunks, outlets[i]);
        });
      for (auto& [landing, jetty, report] : piers) {
        std::cerr << report;
        if (!landing)
          continue;
        landing->stage = layout.stages.size ();
        lake_landings.push_back (std::move (*landing));
        layout.stages.push_back (std::move (jetty));
      }
    }
    {
      MOPPE_PROFILE_ZONE ("startup.build_camps");
      place_camps (
        layout,
        ground.generated.roads (),
        placed,
        [&ground,
         &gather_trunks] (const position_t& near) -> std::optional<position_t> {
          const std::vector<mov::Trunk> trunks =
            gather_trunks ? gather_trunks (near, 90.0f * u::m)
                          : ground.trunks.gather (near, 90.0f * u::m);
          const std::optional<HammockSite> site = nearest_hammock_site (
            trunks, near, ground.elevation_field (), 0.6f * u::m);
          if (!site)
            return std::nullopt;
          const position_t middle = hammock_middle (*site);
          const plan_displacement_t gap = terrain::torus_offset (
            moppe::plan (near), moppe::plan (middle), ground.period ());
          constexpr meters_t reach = 80.0f * u::m;
          if (dot (gap, gap) > reach * reach)
            return std::nullopt;
          return middle;
        });
    }
    co_await std::suspend_always {};
    append_convivial_hearths (convivial, layout);
    const auto riga_ground = fit_riga_sites (ground, riga);
    // The camera tour needs the final fitted heights and enough
    // precision for a close shot, even near the edge of an 80 km map.
    const auto report = [&] (const char* name, const RigaFrame& site) {
      const auto& facing = direction_value (site.forward);
      std::ostringstream line;
      line.precision (9);
      line << "moppe: " << name << " at " << meters_value (x_of (site.at))
           << ' ' << meters_value (y_of (site.at)) << ' '
           << meters_value (z_of (site.at)) << " facing " << facing[0] << ' '
           << facing[2] << '\n';
      std::cerr << line.str ();
    };
    if (const auto& bank = riga.fukusima) {
      report ("Fukušima", bank->sauna);
      if (bank->waterfront)
        report (bank->river ? "river pier" : "shore pier", bank->pier);
      report ("treehouse", bank->treehouse);
    }
    if (const auto& plot = riga.kalna) {
      report ("Kalna", plot->plot);
      report ("garden gate", plot->gate);
    }
    if (const auto& spa = riga.hola) {
      report ("Hola Sauna", spa->plot);
      if (const auto& t = spa->terraces) {
        if (t->common)
          report ("Hola common", *t->common);
        for (const auto& room : t->rooms)
          report ("Hola yurt", room);
        if (!t->pier.empty ())
          report ("Hola pier", { t->pier.back (), spa->facing });
      }
    }
    {
      MOPPE_PROFILE_ZONE ("startup.build_riga_walk");
      riga_walk.build (riga, riga_ground);
    }
    if (!renderer)
      co_return;
    co_await std::suspend_always {};
    const auto fitted = ground.structure_ground ();
    fit_sanctuaries (layout, fitted);
    co_await std::suspend_always {};
    {
      MOPPE_PROFILE_ZONE ("startup.build_structures");
      landscape.rebuild (*renderer, layout, fitted, shading, work);
    }
    co_await std::suspend_always {};
    {
      MOPPE_PROFILE_ZONE ("startup.build_base");
      if (base.house.valid)
        landscape.light_cottage (base.house.building);
      base_landscape.rebuild (*renderer, base, fitted, shading);
    }
    if (sauna)
      sauna_model.rebuild (*renderer, shading);
    if (shading)
      shading->start ();
    co_await std::suspend_always {};
    {
      MOPPE_PROFILE_ZONE ("startup.build_convivial");
      convivial_landscape.rebuild (
        *renderer, convivial, ground.generated.route_graph (), fitted);
    }
    co_await std::suspend_always {};
    {
      auto work =
        riga_landscape.begin_rebuild (*renderer, riga, riga_walk, riga_ground);
      while (!work.step ())
        co_await std::suspend_always {};
    }
    co_await std::suspend_always {};
    bus_view.rebuild (*renderer, bus, layout.period);
    co_await std::suspend_always {};
    {
      auto work = railway.begin_rebuild (*renderer, ground, rail, lift);
      while (!work.step ())
        co_await std::suspend_always {};
    }
    co_await std::suspend_always {};
    lift.rebuild (*renderer);
    {
      MOPPE_PROFILE_ZONE ("startup.build_city");
      city.rebuild (*renderer);
    }
  }

  void WorldPlaces::finish_sites (render::Renderer& renderer,
                                  mov::TrunkField& obstacles) {
    if (landscape.finish_summits (renderer, layout))
      obstacles.set_tile_trunks (landscape_trunks, landscape.colliders ());
  }

  void
  WorldPlaces::settle_sites (render::Renderer& renderer,
                             const WorldGround& ground,
                             mov::TrunkField& obstacles,
                             Camp& camp,
                             std::uint64_t revision,
                             std::optional<PlacesLandscape::Stream> stream) {
    MOPPE_PROFILE_ZONE ("stream.settle_sites");
    {
      MOPPE_PROFILE_ZONE ("stream.summit_shading");
      landscape.poll_shading (renderer);
    }
    if (revision == m_site_revision)
      return;
    m_site_revision = revision;
    const auto placed = ground.structure_ground ();
    {
      MOPPE_PROFILE_ZONE ("stream.summits");
      if (landscape.settle_summits (renderer, layout, placed, stream))
        obstacles.set_tile_trunks (landscape_trunks, landscape.colliders ());
    }
    {
      MOPPE_PROFILE_ZONE ("stream.props");
      if (convivial_landscape.settle (placed, &renderer)) {
        MOPPE_PROFILE_ZONE ("stream.prop_colliders");
        convivial_landscape.publish_colliders (obstacles, site_trunks);
      }
    }

    // The sheltered rings are appended after the free-standing camps.
    if (layout.hearths.size () < convivial.campsite_hearths.size ())
      return;
    const std::size_t first =
      layout.hearths.size () - convivial.campsite_hearths.size ();
    for (std::size_t i = 0; i < convivial.campsite_hearths.size (); ++i) {
      auto& ring = layout.hearths[first + i];
      const auto at = moppe::plan (ring);
      const auto h =
        ground.generated.road_surface ().ground (at, placed.ground (at));
      const auto lifted = terrain::at_elevation (at, h);
      if (ring == lifted)
        continue;
      if (hearth_laid (camp)) {
        const auto old =
          terrain::nearest_image (ring, camp.hearth, layout.period);
        if (dot (old - camp.hearth, old - camp.hearth) < 0.04f * u::m * u::m) {
          if (camp.pan.on)
            camp.pan.place += lifted - ring;
          camp.hearth = terrain::at_elevation (moppe::plan (camp.hearth), h);
        }
      }
      ring = lifted;
    }
  }

  std::vector<const Building*> WorldPlaces::kept_barns () const {
    std::vector<const Building*> out;
    for (const Farm& farm : layout.farms)
      if (farm.kept && !farm.ruined)
        for (const Building& b : farm.buildings)
          if (b.kind == Building::Kind::barn && &b != school_at (layout))
            out.push_back (&b);
    return out;
  }

  std::vector<Stall> WorldPlaces::barn_stalls () const {
    std::vector<Stall> stalls;
    std::uint32_t n = 0;
    for (const Building* barn : kept_barns ()) {
      const Mat4 frame = building_frame (*barn);
      const direction_t back =
        unit_direction (frame.transform_vector (Vec3 (0, 0, -1)));
      const direction_t side =
        unit_direction (frame.transform_vector (Vec3 (1, 0, 0)));
      const radians_t to_manger =
        std::atan2 (direction_value (back)[0], direction_value (back)[2]) *
        u::rad;
      const radians_t along_x =
        std::atan2 (direction_value (side)[0], direction_value (side)[2]) *
        u::rad;
      const auto at = [&] (const displacement_t& point, meters_t z) {
        const Vec3& p = displacement_value (point);
        return moppe::position (
          frame.transform_point (Vec3 (p[0], p[1], meters_value (z))));
      };
      const std::array<displacement_t, 4> stall_points {
        displacement (farm_model::barn_stall_0),
        displacement (farm_model::barn_stall_1),
        displacement (farm_model::barn_stall_2),
        displacement (farm_model::barn_stall_3),
      };
      for (int k = 0; k < 4; ++k)
        stalls.push_back (
          { .species = k < 2 ? Species::horse : Species::cow,
            .at = at (stall_points[k], (k < 2 ? -1.95f : -2.1f) * u::m),
            .heading = to_manger });
      const displacement_t lo = displacement (farm_model::barn_pen_low);
      const displacement_t hi = displacement (farm_model::barn_pen_high);
      const displacement_t middle = (lo + hi) * 0.5f;
      stalls.push_back (
        { .species = Species::pig,
          .at = at (middle, displacement_value (middle)[2] * u::m),
          .heading = along_x,
          .half_along =
            0.5f *
            std::abs (displacement_value (hi)[0] - displacement_value (lo)[0]) *
            u::m,
          .half_across =
            0.5f *
            std::abs (displacement_value (hi)[2] - displacement_value (lo)[2]) *
            u::m,
          .count = 2 + static_cast<int> (++n % 2) });
    }
    return stalls;
  }

  terrain::ElevationField
  WorldPlaces::animal_floor (const WorldGround& ground) const {
    return [this, &ground] (plan_position_t at) {
      auto height = ground.elevation (at);
      if (const auto floor = floor_at (layout, at))
        height = std::max (*floor, height);
      if (const auto floor = base_floor_at (base, at))
        height = std::max (*floor, height);
      return height;
    };
  }

  AnimalGround WorldPlaces::animal_ground (const WorldGround& ground) const {
    return {
      .ground = animal_floor (ground),
      .dry =
        [&ground] (plan_position_t p) {
          return ground.still_water (p) < ground.elevation (p) + 0.05f * u::m;
        },
      .pasture =
        [&ground] (plan_position_t p) {
          const position_t where = at_height (p, 0.0f * u::m);
          const auto read = [&] (auto quantity) {
            return ground.generated.reading<quantity> (where)
                     .numerical_value_in (one) *
                   proportion[one];
          };
          proportion_t road_near = 0.0f * proportion[one];
          const terrain::RoadSample sample =
            ground.generated.road_surface ().nearest (p);
          if (sample.found && sample.kind == terrain::Road::Kind::Road)
            road_near = 1.0f * proportion[one] -
                        quantity_cast<proportion> (band (
                          5.5f * u::m, 10.0f * u::m, abs (sample.across)));
          const proportion_t dwarf_birch = read (map::dwarf_birch_abundance);
          const proportion_t lichen_heath = quantity_cast<proportion> (band (
            0.05f * proportion[one], 0.2f * proportion[one], dwarf_birch));
          return Pasture {
            .grazed = read (map::grazing_pressure),
            .forest = read (map::forest_cover),
            // The fjäll's dwarf birch and fell birch, and its lichen
            // heath, but not the lichen of the dry pine forest below.
            .fell = std::min (1.0f * proportion[one],
                              1.5f * dwarf_birch +
                                read (map::mountain_birch_abundance) +
                                read (map::lichen_abundance) *
                                  lichen_heath.numerical_value_in (one)),
            .bog = read (map::sphagnum_abundance),
            .road = road_near,
          };
        },
      .clear =
        [&ground] (const position_t& at_q, meters_t radius_q) {
          const position_t low =
            at_q + quantity_cast<isq::position_vector> (displacement (
                     0.0f * u::m, radius_q + 0.2f * u::m, 0.0f * u::m));
          const position_t high =
            at_q + quantity_cast<isq::position_vector> (displacement (
                     0.0f * u::m, radius_q + 0.8f * u::m, 0.0f * u::m));
          const mov::TrunkContact contact =
            ground.trunks.collide (low, high, radius_q);
          position_t out = at_q;
          if (contact.hit) {
            position_value (out)[0] += displacement_value (contact.push)[0];
            position_value (out)[2] += displacement_value (contact.push)[2];
          }
          return out;
        },
      .period = ground.period (),
    };
  }

  void WorldPlaces::let_out_animals (const WorldGround& ground,
                                     GameSession& session,
                                     const position_t& home_base,
                                     const position_t& spawn) const {
    MOPPE_PROFILE_ZONE ("startup.let_out_animals");
    session.logic ().m_last_subject.reset ();
    const terrain::RoadNetwork& roads = ground.generated.roads ();
    const auto lived_in = [&roads] (std::size_t place) {
      return place < roads.places.size () &&
             roads.places[place].abandoned <= age_t::zero ();
    };
    std::vector<Fold> folds;
    for (const Farm& farm : layout.farms)
      if (farm.kept)
        for (const Building& b : farm.buildings)
          if (b.kind == Building::Kind::house)
            folds.push_back ({ .kind = Fold::Kind::farm, .at = b.at });
    if (layout.landing && lived_in (layout.landing->place))
      folds.push_back (
        { .kind = Fold::Kind::landing, .at = layout.landing->jetty.root });
    for (const Sanctuary& s : layout.sanctuaries)
      if (s.kept)
        folds.push_back ({ .kind = Fold::Kind::sanctuary, .at = s.centre });
    folds.push_back ({ .kind = Fold::Kind::trailhead, .at = home_base });
    const AnimalGround animals = animal_ground (ground);
    session.animals ().rebuild (plan_animals (animals,
                                              folds,
                                              home_base,
                                              animals.period,
                                              m_seed ^ 0xa417a15u,
                                              barn_stalls ()));
    std::vector<Coop> coops;
    for (const Building* barn : kept_barns ())
      coops.push_back ({ .frame = building_frame (*barn) });
    std::vector<Bird> birds = plan_birds (coops, egg_seed ());
    for (Bird& b : birds)
      b.position = terrain::at_elevation (
        moppe::plan (b.position), animals.ground (moppe::plan (b.position)));
    std::cerr << "moppe: animals: " << birds.size () << " hens, roosters,"
              << " and chicks in " << coops.size () << " barns, "
              << nests.size () << " nest boxes" << std::endl;
    session.hens ().rebuild (std::move (coops), std::move (birds));
    // And where the barn nearest the spawn keeps them, to aim at.
    const Building* barn = nullptr;
    square_meters_t best_barn2 = 0.0f * u::m2;
    for (const Building* b : kept_barns ()) {
      const position_t copy =
        terrain::nearest_image (b->at, spawn, layout.period);
      const displacement_t to_b = copy - spawn;
      const square_meters_t d2 = dot (to_b, to_b);
      if (!barn || d2 < best_barn2) {
        barn = b;
        best_barn2 = d2;
      }
    }
    if (barn) {
      const Mat4 frame = building_frame (*barn);
      const position_t nest =
        moppe::position (frame.transform_point (farm_model::barn_nest_1));
      const position_t door =
        moppe::position (frame.transform_point (farm_model::barn_doorway));
      std::cerr << "moppe: animals: the nearest barn's nest boxes at "
                << position_value (nest)[0] << ' ' << position_value (nest)[1]
                << ' ' << position_value (nest)[2] << ", its doors at "
                << position_value (door)[0] << ' ' << position_value (door)[1]
                << ' ' << position_value (door)[2] << " facing "
                << direction_value (barn->forward)[0] << ' '
                << direction_value (barn->forward)[2] << std::endl;
    }
    // Say where the nearest herd of each kind is.
    for (int s = 0; s < species_count; ++s) {
      const Animal* nearest = nullptr;
      meters_t best = 1e9f * u::m;
      for (const Animal& a : session.animals ().animals ()) {
        if (static_cast<int> (a.species) != s)
          continue;
        const meters_t d = length (terrain::torus_offset (
          moppe::plan (spawn), moppe::plan (a.position), layout.period));
        if (d < best) {
          best = d;
          nearest = &a;
        }
      }
      if (nearest)
        std::cerr << "moppe: animals: the nearest "
                  << traits (nearest->species).plural << ' '
                  << std::lround (meters_value (best))
                  << " m from the spawn, at "
                  << std::lround (position_value (nearest->position)[0]) << ' '
                  << std::lround (position_value (nearest->position)[2])
                  << std::endl;
    }
  }

  void WorldPlaces::draw (render::Renderer& r,
                          render::DrawList& dl,
                          const FrameView& frame,
                          const GameLogicState& logic) {
    const position_t& camera = frame.camera.position;
    landscape.draw (r, camera, frame.environment.time, 0x10000);
    base_landscape.draw (r, camera, 0x18000);
    convivial_landscape.draw (
      r, camera, 0x240000000ULL, frame.environment.time);
    riga_landscape.draw (r, frame, false, riga, logic.m_riga.yard);
    landscape.draw_beacons (dl, camera, logic.m_beacon_burn);
    const Camp& camp = logic.m_camp;
    constexpr meters_t near = 200.0f * u::m;
    constexpr square_meters_t same2 = 0.04f * u::m * u::m;
    for (const position_t& site : layout.hearths) {
      const auto ring = terrain::nearest_image (site, camera, layout.period);
      const displacement_t from_eye = ring - camera;
      if (dot (from_eye, from_eye) > near * near)
        continue;
      const displacement_t from_camp = camp.hearth - ring;
      if (hearth_laid (camp) && dot (from_camp, from_camp) < same2)
        continue;
      draw_hearth (dl, ring, 0.0f * proportion[one]);
    }
  }

  // Squared distances, as length2 measures them.
  namespace {
    square_meters_t world_places_far2 (const position_t& a,
                                       const position_t& b) {
      const displacement_t d = a - b;
      return dot (d, d);
    }
  }

  void WorldPlaces::light_beacons (const FrameView& frame,
                                   std::span<const proportion_t> burn,
                                   SceneLights& lights) const {
    const position_t& camera = frame.camera.position;
    for (std::size_t i = 0; i < layout.sanctuaries.size () && i < burn.size ();
         ++i) {
      if (burn[i] <= 0.01f * proportion[one])
        continue;
      const position_t hearth = terrain::nearest_image (
        layout.sanctuaries[i].hearth, camera, layout.period);
      lights.add_fire (frame, hearth, burn[i], 1.8f * scale_factor[one]);
    }
  }

  void WorldPlaces::light_farms (FrameView& frame, SceneLights& lights) const {
    FrameLighting& lighting = frame.lighting;
    const proportion_t daylight = lighting.daylight;
    const seconds_t time = frame.environment.time;
    const proportion_t dark =
      1.0f * proportion[one] -
      quantity_cast<proportion> (
        band (0.15f * proportion[one], 0.55f * proportion[one], daylight));
    const position_t& eye = frame.camera.position;
    constexpr meters_t near = 30.0f * u::m;
    // Use the world position recorded when hanging each light. A
    // pendant must not also light the same bay as the nearest fire.
    for (const auto& bulb : landscape.pendants ()) {
      const auto at = terrain::nearest_image (bulb, eye, layout.period);
      if (world_places_far2 (at, eye) < near * near) {
        const auto power = .54f + .6f * dark.numerical_value_in (one);
        lights.add ({ at,
                      unit_direction (Vec3 (0, -1, 0)),
                      5.3f * u::m,
                      { 2.12f, 1.67f, 1.07f },
                      render::LocalLight::Shape::pendant,
                      power * scale_factor[one],
                      {},
                      false });
      }
    }
    const auto light_hearth = [&] (const Building& b, position_t copy) {
      if (b.kind == Building::Kind::house &&
          world_places_far2 (copy, eye) < near * near) {
        // Just outside the grate, with a short reach inside the room.
        const auto mouth = position (
          building_frame (b).transform_point (Vec3 (.60f, 1.05f, .29f)) +
          displacement_value (copy - b.at));
        lights.add ({ mouth,
                      b.forward,
                      3.6f * u::m,
                      fire_light_color (.52f * proportion[one], time),
                      render::LocalLight::Shape::fire,
                      .67f * scale_factor[one],
                      {},
                      false });
      }
    };
    if (base.house.valid)
      light_hearth (
        base.house.building,
        terrain::nearest_image (base.house.building.at, eye, layout.period));
    const Building* nearest = nullptr;
    position_t nearest_at {};
    for (const Farm& farm : layout.farms) {
      if (farm.ruined)
        continue;
      for (const Building& b : farm.buildings) {
        const position_t copy =
          terrain::nearest_image (b.at, eye, layout.period);
        light_hearth (b, copy);
        if (!farm.kept || b.kind != Building::Kind::barn)
          continue;
        if (world_places_far2 (copy, eye) < near * near &&
            (!nearest || world_places_far2 (copy, eye) <
                           world_places_far2 (nearest_at, eye))) {
          nearest = &b;
          nearest_at = copy;
        }
      }
    }
    if (nearest) {
      const Mat4 barn = building_frame (*nearest);
      const bool lantern = dark > 0.5f * proportion[one];
      // The barn's frame and the model's points are floats (farm_model).
      const position_t at = position (
        barn.transform_point (
          lantern ? farm_model::barn_lantern - Vec3 (0.0f, 0.2f, 0.0f)
                  : Vec3 (0.0f, 2.4f, meters_value (barn_front) - 0.9f)) +
        displacement_value (nearest_at - nearest->at));
      if (lighting.lamp_reach <= 0.0f * u::m ||
          world_places_far2 (at, eye) <
            world_places_far2 (lighting.lamp_position, eye)) {
        lighting.lamp_position = at;
        if (lantern) {
          const scale_factor_t flicker =
            (1.0f + 0.03f * std::sin (seconds_value (time) * 7.3f) +
             0.02f * std::sin (seconds_value (time) * 12.9f + 1.7f)) *
            scale_factor[one];
          lighting.lamp_reach = 11.0f * u::m;
          lighting.lamp_color = scale_display (
            DisplayColor (1.30f, 0.95f, 0.55f),
            dark.numerical_value_in (one) * flicker.numerical_value_in (one) *
              scale_factor[one]);
        } else {
          // The day's light, warmed by the boards it comes in over.
          lighting.lamp_reach = 13.0f * u::m;
          lighting.lamp_color = scale_display (
            DisplayColor (1.0f, 0.93f, 0.80f),
            0.9f * (1.0f - dark.numerical_value_in (one)) *
              daylight.numerical_value_in (one) * scale_factor[one]);
        }
      }
    }

    // The control room runs all day. Represent the bank of pendants by
    // its centre, so the light stays still as we walk between desks.
    if (base.vehicle_garage.valid) {
      const auto& garage = base.vehicle_garage;
      const position_t at = position (
        structure_frame (terrain::nearest_image (garage.at, eye, base.period),
                         garage.forward)
          .transform_point (
            Vec3 (0, meters_value (programming_house_roof_y) - 0.4f, 0.6f)));
      const auto d2 = world_places_far2 (at, eye);
      if (d2 < near * near &&
          (lighting.lamp_reach <= 0.0f * u::m ||
           d2 < world_places_far2 (lighting.lamp_position, eye))) {
        lighting.lamp_position = at;
        lighting.lamp_reach = 12.0f * u::m;
        lighting.lamp_color = DisplayColor (2.1f, 1.82f, 1.48f);
      }
    }

    // Warm village square, trailhead kiosk, campsite, harbor jetty, and bus
    // shelter lanterns during dusk and night.
    if (dark > 0.20f * proportion[one] &&
        (!convivial_landscape.lantern_bulbs ().empty () ||
         !landscape.harbor_lanterns ().empty () ||
         !bus_view.shelter_lanterns ().empty ())) {
      constexpr meters_t lantern_near = 48.0f * u::m;
      const square_meters_t near2 = lantern_near * lantern_near;
      std::optional<position_t> best_bulb;
      square_meters_t best_d2 = near2;
      const auto consider_bulb = [&] (const position_t& bulb) {
        const position_t copy =
          terrain::nearest_image (bulb, eye, layout.period);
        const square_meters_t d2 = world_places_far2 (copy, eye);
        if (d2 < best_d2) {
          best_d2 = d2;
          best_bulb = copy;
        }
      };
      for (const position_t& bulb : convivial_landscape.lantern_bulbs ())
        consider_bulb (bulb);
      for (const position_t& bulb : landscape.harbor_lanterns ())
        consider_bulb (bulb);
      for (const position_t& bulb : bus_view.shelter_lanterns ())
        consider_bulb (bulb);
      if (best_bulb &&
          (lighting.lamp_reach <= 0.0f * u::m ||
           best_d2 < world_places_far2 (lighting.lamp_position, eye))) {
        const scale_factor_t flicker =
          (1.0f + 0.03f * std::sin (seconds_value (time) * 6.8f) +
           0.02f * std::sin (seconds_value (time) * 11.3f + 1.2f)) *
          scale_factor[one];
        lighting.lamp_position = *best_bulb;
        lighting.lamp_reach = 16.0f * u::m;
        lighting.lamp_color = scale_display (
          DisplayColor (1.45f, 0.96f, 0.48f),
          dark.numerical_value_in (one) * flicker.numerical_value_in (one) *
            scale_factor[one]);
      }
    }
  }
}
