#include <moppe/game/game.hh>
#include <moppe/game/lake_route.hh>
#include <moppe/game/place_names.hh>
#include <moppe/terrain/downhill.hh>

#include <algorithm>
#include <cmath>
#include <utility>

namespace moppe::game {
  void MoppeGame::mark_destination (plan_position_t at, std::string name) {
    auto& map = m_heads_up.map;
    const auto from = plan (session ().subject_position ());
    at = terrain::nearest_image (at, from, map.period ());
    auto path = name.empty () ? nullptr : m_signs.path_to (at, map.period ());
    if (path && path->club_trail) {
      const auto arc = terrain::circuit_to_start (
        generated_world ().trails (), from, at, map.period ());
      if (!arc.empty ())
        path = site_path (path->name, arc, true);
    }
    if (path && path->name == name)
      map.set_route (path);
    else
      map.set_waypoint (at, std::move (name));
    update_destination (true);
  }

  void MoppeGame::update_destination (bool refresh) {
    auto& nav = m_heads_up.navigator;
    auto& map = m_heads_up.map;
    if (m_point.completed && map.route () != m_point.completed)
      m_point.completed.reset ();
    if (m_point.completed && logic ().m_doing == Doing::on_foot ()) {
      const auto here = plan (session ().subject_position ());
      map.clear_waypoint ();
      auto best = 600.f * u::m;
      for (const auto& prop : m_places.convivial.props) {
        if (!prop.route_place)
          continue;
        const auto& name = m_route_place_names[*prop.route_place];
        const auto distance =
          length (terrain::torus_offset (here, plan (prop.at), map.period ()));
        if (distance > 12.f * u::m && distance < best && !name.empty () &&
            name != m_point.completed->name) {
          map.set_waypoint (plan (prop.at), name);
          best = distance;
        }
      }
      m_point.completed.reset ();
    }
    const auto& road = m_point.paused ? m_point.paused : m_point.road;
    if (m_point.completed || !map.waypoint () || !map.waypoint_name () ||
        (road && road->route && road->route == map.route ())) {
      m_trips.withdraw ();
      nav.draft.reset ();
      return;
    }
    const auto ground = world_ground ();
    m_trips.update (m_signs.graph (),
                    generated_world ().roads (),
                    map.period (),
                    plan (session ().subject_position ()),
                    logic ().m_doing,
                    map.waypoint (),
                    map.waypoint_name (),
                    refresh,
                    map.route (),
                    &ground);
    nav.draft = m_trips.current ();
  }

  std::optional<PointPlay::Finish>
  MoppeGame::lake_finish (Directions::Way& route, Machine machine) const {
    const auto ground = world_ground ();
    const auto& grid = ground.surface ().domain ();
    const auto& line = route->line.points;
    const auto on_sheet = [&] (const auto& lake, plan_position_t p) {
      bool found = false;
      grid.visit_interpolation_stencil (
        at_height (p, {}), [&] (terrain::TerrainIndex cell, auto weight) {
          if (weight > 0.f && std::ranges::contains (lake.sheet, cell))
            found = true;
        });
      return found;
    };
    for (std::size_t i = 0; i < m_places.lake_landings.size (); ++i) {
      const auto& lake = m_places.lake_landings[i];
      if (lake.ice_on_approach ||
          (machine == Machine::boat && lake.approach.clearance < .30f * u::m) ||
          !on_sheet (lake, line.back ()) || on_sheet (lake, line.front ()))
        continue;
      // Keep taps within a lake literal. Coming upriver, ask the same
      // pilot for a safe route to the outer end of the sounded lane.
      const auto entry = lake.approach.entry;
      const auto name = lake_name (recipe ().seed ().value, lake.lake.value);
      auto inbound = route;
      if (length (terrain::torus_offset (
            line.back (), entry, ground.period ())) > 1.f * u::m)
        inbound = plan_water (ground, line.front (), entry, name).route;
      if (!inbound ||
          length (terrain::torus_offset (inbound->line.points.back (),
                                         entry,
                                         ground.period ())) > 1.f * u::m)
        continue;
      const auto cell = lake.sheet.front ();
      const auto mouth = plan_position (float (cell.column) * grid.spacing_x (),
                                        float (cell.row) * grid.spacing_z ());
      auto points = inbound->line.points;
      points.push_back (lake.approach.turn);
      points.push_back (plan (lake.berth));
      auto full = std::make_shared<PostedRoute> (
        *water_path (points, name, ground.period ()));
      full->junctions = inbound->junctions;
      const auto opening =
        lake_opening (full->line.points, mouth, ground.place_ground ());
      if (!opening)
        continue;
      route = full;
      return PointPlay::Finish { terrain::PlaceKind::LakeOutlet,
                                 name,
                                 full->distance,
                                 full->distance - *opening,
                                 lake.berth,
                                 {},
                                 i };
    }
    return {};
  }

  bool MoppeGame::ride_to (Directions::Way route) {
    const auto mode = logic ().m_doing;
    if (!route || mode.way != Doing::Way::driving ||
        machine_kind (mode.machine).medium !=
          (route->water ? Medium::water : Medium::land))
      return false;
    const auto ground = world_ground ();
    auto finish =
      route->water ? lake_finish (route, mode.machine) : std::nullopt;
    auto ride = RoadRide::from_post (route, ground.period ());
    if (!ride)
      return false;
    // A drive requested in the atlas also works from mouse look. It
    // starts in the view where the player can take the bars or stop.
    auto& p = m_point;
    p.enabled = m_pointer_free = true;
    p.hovering = p.orbiting = p.released = false;
    p.cancel_route ();
    p.road = std::move (ride);
    p.stops = survey_stops (*route, mode.machine);
    if (route->water)
      p.finish = std::move (finish);
    else
      prepare_finish (*route, mode.machine);
    const auto first = route->line.points.front ();
    p.target = PointTarget { ground.on_ground (first), {} };
    p.last_click = -1.f * u::s;
    p.fast = false;
    logic ().m_cam_mode = CAM_CHASE;
    m_live_input.clear ();
    m_heads_up.map.set_route (route);
    update_destination ();
    m_heads_up.navigator.follow ();
    m_heads_up.map.show (MapSheet::View::Closed);
    m_heads_up.map_pointer.reset ();
    m_heads_up.map_dragging = false;
    m_letters.address (route);
    if (route->water)
      p.mode = mode;
    else
      point_route ();
    sync_pointer_capture ();
    return true;
  }

  void MoppeGame::accept_destination () {
    const auto seen = m_heads_up.navigator.shown ();
    update_destination ();
    if (seen && seen->walk) {
      if (!m_trips.reply (seen, TripPlanner::Answer::walk))
        return;
      m_heads_up.map.clear_waypoint ();
      update_destination ();
      m_heads_up.map.show (MapSheet::View::Closed);
      m_heads_up.navigator.follow ();
      m_heads_up.map_pointer.reset ();
      m_heads_up.map_dragging = false;
      walk_to (*seen->walk);
      sync_pointer_capture ();
      return;
    }
    if (!m_trips.reply (seen, TripPlanner::Answer::ride))
      return;
    auto route = seen->plan.route;
    const auto from = plan (session ().subject_position ());
    const auto period = world_ground ().period ();
    if (length (terrain::torus_offset (seen->from, from, period)) >
        3.f * u::m) {
      // A junction can pass while the player studies the map. Refresh
      // at the real position before replacing that driver.
      route = route->water
                ? plan_water (world_ground (), from, seen->at, seen->name).route
                : plan_drive (m_signs.graph (),
                              generated_world ().roads (),
                              period,
                              from,
                              seen->at,
                              seen->name,
                              false,
                              seen->vehicle == Machine::bike
                                ? m_heads_up.map.route ().get ()
                                : nullptr)
                    .route;
    }
    if (!route || !ride_to (std::move (route)))
      update_destination (true);
  }

  bool MoppeGame::map_button (platform::PointerButton button,
                              bool down,
                              points_t x,
                              points_t y) {
    using Button = platform::PointerButton;
    using Hit = Navigator::Hit;
    auto& ui = m_heads_up;
    auto& nav = ui.navigator;
    const auto& map = ui.map;
    const auto safe = platform::safe_insets ();
    const auto sx = x - safe.left, sy = y - safe.top;
    const auto hit = nav.hit (sx, sy);
    if (down && button == Button::Primary && hit == Hit::pace) {
      auto& pace = m_point.pace;
      pace = pace == RidePace::amble    ? RidePace::cruise
             : pace == RidePace::cruise ? RidePace::brisk
                                        : RidePace::amble;
      return true;
    }
    if (button != Button::Primary) {
      // A one-finger drag moves the paper inside the map and orbits
      // outside it. Never activate a route button on the way through.
      if (button != Button::Secondary || !platform::touch_controls () ||
          (!map.open () && !map.expanded ()))
        return false;
      if (down && hit != Hit::ground && hit != Hit::outside)
        return true;
    }
    if (down && hit != Hit::outside && (map.open () || map.expanded ())) {
      switch (hit) {
      case Hit::collapse:
        handle_key (platform::Key::M, true, false);
        return true;
      case Hit::maximize:
        handle_key (platform::Key::Enter, true, false);
        return true;
      case Hit::locate:
        if (map.waypoint ())
          nav.locate (*map.waypoint ());
        return true;
      case Hit::center:
        nav.follow ();
        return true;
      case Hit::dismiss:
        update_destination ();
        if (m_trips.reply (nav.shown (), TripPlanner::Answer::remove)) {
          ui.map.clear_waypoint ();
          nav.draft.reset ();
        }
        return true;
      case Hit::accept:
        accept_destination ();
        return true;
      case Hit::frame:
        return true;
      default:
        break;
      }
    }
    if (map.open () ||
        (map.expanded () && (hit == Hit::ground || ui.map_dragging))) {
      if (down) {
        ui.map_dragging = true;
        ui.map_drag_travel = {};
        ui.map_press = nav.pick (map, sx, sy);
        // A stroke on a large map covers real ground on either side
        // of a road. Snap within a few *visible* points, never a town
        // or a deliberate pin further into the woods.
        if (ui.map_press && ui.map_press->name.empty () &&
            !ui.map_press->remove &&
            logic ().m_doing.way == Doing::Way::driving &&
            machine_kind (logic ().m_doing.machine).medium == Medium::land) {
          const auto& view = nav.view ();
          const auto radius =
            std::clamp (12.f * u::pt / view.scale, 2.f * u::m, 600.f * u::m);
          const auto lane = snap_road (m_signs.graph (),
                                       generated_world ().roads (),
                                       map.period (),
                                       ui.map_press->at,
                                       radius);
          if (lane) {
            const auto ink = view.project (*lane);
            if (hypot (sx - ink.x, sy - ink.y) < 5.2f * u::pt)
              ui.map_press->at = *lane;
          }
        }
      } else {
        const auto click = ui.map_dragging && ui.map_drag_travel < 6.f * u::pt;
        ui.map_dragging = false;
        const auto place = std::exchange (ui.map_press, std::nullopt);
        if (click && place) {
          if (place->remove) {
            ui.map.clear_waypoint ();
            update_destination ();
          } else {
            mark_destination (place->at, place->name);
          }
        }
      }
      return true;
    }
    if (down && !map.open () && ui.on_chart (x, y)) {
      if (!map.expanded ())
        handle_key (platform::Key::M, true, false);
      return true;
    }
    return false;
  }
}
