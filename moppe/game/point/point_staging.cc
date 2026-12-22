#include <moppe/environment.hh>
#include <moppe/game/game.hh>
#include <moppe/game/pointing.hh>
#include <moppe/game/sauna_site.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/shared/hola.hh>
#include <moppe/shared/riga_sites.hh>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>

namespace moppe::game {
  // Pick a real patch with a clear approach and a clearing beyond it.
  // Only the starting positions are staged. Every cue goes through the
  // same screen coordinates, wheel hit test and route planner as play.
  void MoppeGame::stage_point_reel () {
    using namespace pointing_detail;
    const auto ground = world_ground ();
    auto& s = session ();
    if (const auto* count = environment ("MOPPE_REEL_CUES")) {
      const auto end = count + std::string_view (count).size ();
      const auto [pos, error] = std::from_chars (count, end, m_point.cue_limit);
      if (pos != end || error != std::errc {} || m_point.cue_limit < 0)
        throw std::runtime_error ("Expected MOPPE_REEL_CUES=number");
    }
    const auto stage_bike =
      [&] (position_t start, position_t park, direction_t way) {
        s.walker ().spawn (start, way);
        s.orbit = way;
        auto& bike = s.bike ();
        bike.reset (position_value (
          ground.on_ground (plan (park), WorldGround::bike_spawn_height)));
        bike.set_heading (direction_value (way));
        s.settle_bike ();
        s.settle_camera (surface ());
      };
    const auto* walk = environment ("MOPPE_WALK");
    if (m_point.grab_reel) {
      s.orbit = s.walker ().heading ();
      s.orbit_zoom = m_point.zoom = .62f * scale_factor[one];
      s.settle_camera (surface ());
      m_point.start = s.walker ().position ();
      m_point.shoulder = along (*s.orbit, 1.f * u::m);
      return;
    }
    if (walk && std::string_view (walk) == "grill") {
      if (!m_places.sauna)
        throw std::runtime_error ("No sauna for the grill reel");
      auto& basket = logic ().m_basket;
      for (auto i : m_mushrooms.within (script_origin (), 300.f * u::m)) {
        const auto kind = m_mushrooms.site (i).kind;
        if (kind != MushroomKind::chanterelle)
          continue;
        basket.picked.push_back (i);
        if (++basket.count[int (kind)] == 3)
          break;
      }
      if (!basket.total ())
        basket.eggs = 2;
      const auto& hut = *m_places.sauna;
      m_point.grill_reel = true;
      m_point.cap = hut.world (sauna_layout::grill +
                               displacement (0 * u::m, grate_height, 0 * u::m));
      const auto start =
        hut.world (sauna_layout::grill +
                   displacement (-.64f * u::m, 0 * u::m, 1.22f * u::m));
      m_trunk_field.focus (start);
      s.set_mode (Doing::on_foot ());
      s.walker ().spawn (ground.on_ground (plan (start)), -hut.forward);
      s.orbit = -hut.forward;
      s.orbit_zoom = m_point.zoom = .64f * scale_factor[one];
      s.settle_camera (surface ());
      return;
    }
    if (walk && std::string_view (walk) == "hola-play") {
      if (!m_places.riga.hola)
        throw std::runtime_error ("No Hola Sauna for the point reel");
      // The tour's staging already stands the walker at the showers.
      m_point.hola_reel = true;
      s.orbit_zoom = m_point.zoom = .9f * scale_factor[one];
      s.settle_camera (surface ());
      return;
    }
    if (walk && std::string_view (walk) == "sauna") {
      if (!m_places.sauna || logic ().m_sauna.visit < seconds_t {} ||
          logic ().m_sauna.film)
        throw std::runtime_error (
          "Start the sauna reel on the jetty with MOPPE_WALK_START_ONLY=1");
      m_point.sauna_reel = true;
      if (const auto* approach = environment ("MOPPE_SAUNA_RIDE")) {
        std::string text (approach);
        std::replace (text.begin (), text.end (), ',', ' ');
        std::istringstream input (text);
        const auto place = [&] {
          meters_t x {}, z {};
          input >> x.numerical_value_ref_in (u::m) >>
            z.numerical_value_ref_in (u::m);
          if (!input || !(abs (x) <= 100.f * u::m) ||
              !(abs (z) <= 100.f * u::m))
            throw std::runtime_error ("Expected MOPPE_SAUNA_RIDE=x,z,x,z");
          return m_places.sauna->world (displacement (x, meters_t {}, z));
        };
        const auto park = place ();
        const auto stop = place ();
        if (!(input >> std::ws).eof () || gap (park, stop) < 6.f * u::m)
          throw std::runtime_error ("Invalid sauna ride marks");
        m_point.sauna_stop = ground.on_ground (plan (stop));
        const auto way = direction_of (stop - park);
        const auto side =
          unit_direction (yawed (direction_value (way), 1.5708f * u::rad));
        const auto start =
          offset (park, along (way, -3.4f * u::m) + along (side, 1.67f * u::m));
        m_trunk_field.focus (park);
        s.orbit_zoom = m_point.zoom = .78f * scale_factor[one];
        logic ().m_sauna.view = {};
        stage_bike (ground.on_ground (plan (start)), park, way);
      }
      return;
    }
    const auto origin = script_origin ();
    auto caps = m_mushrooms.within (origin, 180.f * u::m);
    std::sort (caps.begin (), caps.end (), [&] (auto a, auto b) {
      return gap (origin, m_mushrooms.base_near (a, origin)) <
             gap (origin, m_mushrooms.base_near (b, origin));
    });
    for (auto i : caps) {
      if (!mushroom_edible (m_mushrooms.site (i).kind))
        continue;
      const auto cap = m_mushrooms.base_near (i, origin);
      m_trunk_field.focus (cap);
      for (int k = 0; k < 16; ++k) {
        const auto way =
          unit_direction (yawed (Vec3 (0, 0, 1), k * .392699f * u::rad));
        const auto side =
          unit_direction (yawed (direction_value (way), 1.5708f * u::rad));
        const auto place = [&] (meters_t forward, meters_t across) {
          return ground.on_ground (
            plan (offset (cap, along (way, forward) + along (side, across))));
        };
        const auto start = place (-7.f * u::m, 2.f * u::m);
        const auto park = place (6.f * u::m, 3.f * u::m);
        if (!clear (ground, start, cap, .45f * u::m) ||
            !clear (ground, cap, park, .45f * u::m) ||
            !clear (ground, park, place (24.f * u::m, 3.f * u::m), 1.f * u::m))
          continue;
        m_point.start = start;
        m_point.cap = offset (cap, displacement (Vec3 (0, .14f, 0)));
        stage_bike (start, park, way);
        return;
      }
    }
    throw std::runtime_error (
      "No clearing near an edible mushroom for point reel");
  }

  // A real journey on a road. Only the starting pose is staged.
  // Once the click lands the normal rider controls own every tick.
  void MoppeGame::stage_cruise () {
    auto& p = m_point;
    auto& s = session ();
    if (environment ("MOPPE_CRUISE_UPSTREAM")) {
      const auto ground = world_ground ();
      const auto mouth = plan_position (11777.34375f, 42558.59375f);
      const auto lake = plan_position (12334.9f, 47411.8f);
      const auto trip = plan_water (ground, mouth, lake, "Lake landing");
      if (!trip.route)
        throw std::runtime_error (trip.explanation ());
      const auto at = terrain::at_elevation (mouth, ground.still_water (mouth));
      const auto way = plan_value (trip.route->bearing);
      const auto heading = unit_direction (Vec3 (way.x (), 0, way.z ()));
      s.orbit = heading;
      s.jet_ski ().place (at, heading, y_of (at));
      s.jet_ski ().set_parked (false);
      s.bike ().set_parked (true);
      s.set_mode (Doing::driving (Machine::jet_ski));
      ++p.cue;
      if (!ride_to (trip.route))
        throw std::runtime_error ("Unable to start upstream ride");
      if (environment ("MOPPE_DEMO_LAKE_ARRIVAL")) {
        if (!p.finish || !p.finish->pier)
          throw std::runtime_error ("No open passage to the lake pier");
        const auto& path = *p.road->route;
        const auto run = environment ("MOPPE_DEMO_REVEAL") ? 145.f : 45.f;
        const auto begin = p.finish->station - p.finish->reach - run * u::m;
        const auto i = std::ranges::lower_bound (
                         path.sections, begin, {}, &PostedRoute::Section::end) -
                       path.sections.begin ();
        p.road->first = i;
        p.road->offset = {};
        const auto start = path.line.points[i];
        const auto pose =
          terrain::at_elevation (start, ground.still_water (start));
        s.orbit = unit_direction (
          lift (plan_value (direction_of (path.line.points[i + 1] - start))));
        s.jet_ski ().place (pose, *s.orbit, y_of (pose));
        s.jet_ski ().set_parked (false);
      }
      s.orbit_zoom = p.zoom = 1.36f * scale_factor[one];
      s.settle_camera (surface ());
      return;
    }
    if (const auto* intro = environment ("MOPPE_CRUISE_INTRO")) {
      char* end;
      const auto seconds = std::strtof (intro, &end);
      if (*end || !std::isfinite (seconds) || seconds <= 0.f)
        throw std::runtime_error ("Expected MOPPE_CRUISE_INTRO in seconds");
      p.intro = seconds * u::s;
    }
    const auto* post = environment ("MOPPE_DEMO_POST");
    const auto board = [&] () -> const Fingerpost* {
      if (!post)
        return nullptr;
      std::size_t i {};
      const auto end = post + std::string_view (post).size ();
      const auto [pos, error] = std::from_chars (post, end, i);
      const auto signs = m_signs.posts ();
      if (pos != end || error != std::errc {} || i >= signs.size ())
        throw std::runtime_error ("Unknown fingerpost for cruise");
      return &signs[i];
    }();
    auto heading = unit_direction (Vec3 (0, 0, -1));
    position_t at;
    Directions::Way trip;
    std::size_t section = 0;
    if (const auto* take = environment ("MOPPE_DEMO_GUIDANCE")) {
      const auto& roads = generated_world ().roads ();
      const auto& graph = m_signs.graph ();
      const auto trailhead =
        std::ranges::find (roads.places,
                           terrain::RoadPlace::Kind::Trailhead,
                           &terrain::RoadPlace::kind);
      if (trailhead == roads.places.end ())
        throw std::runtime_error ("No trailhead for guidance");
      const auto turns = [] (const auto& j) {
        return j.turn != PostedRoute::Turn::straight;
      };
      const auto& places = generated_world ().route_graph ().places;
      const auto* scene = environment ("MOPPE_DEMO_CHOICE");
      const bool bench = scene && std::string_view (scene) == "bench";
      std::optional<PostedRoute::Turnoff> pull_over;
      for (std::size_t i = 0; i < places.size (); ++i) {
        if (places[i].kind != terrain::PlaceKind::Village)
          continue;
        const auto route = plan_drive (graph,
                                       roads,
                                       world_ground ().period (),
                                       trailhead->at,
                                       places[i].at,
                                       m_route_place_names[i])
                             .route;
        if (!route || route->finishes_on_foot () ||
            (trip && trip->distance <= route->distance))
          continue;
        if (bench) {
          const auto stops = survey_stops (*route, Machine::bike);
          const auto stop = std::ranges::find_if (stops, [&] (const auto& s) {
            return places[s.turnoff.place].kind ==
                     terrain::PlaceKind::ViewBench &&
                   s.turnoff.miss < 15.f * u::m &&
                   s.turnoff.station > 150.f * u::m &&
                   std::ranges::none_of (route->junctions, [&] (const auto& j) {
                     return abs (s.turnoff.station - j.distance) < 150.f * u::m;
                   });
          });
          if (stop == stops.end ())
            continue;
          pull_over = stop->turnoff;
        } else if (std::ranges::count_if (route->junctions, turns) < 3)
          continue;
        trip = route;
      }
      if (!trip)
        throw std::runtime_error ("No suitable journey from the trailhead");
      // Zero starts at the trailhead. Other takes start on the very
      // same itinerary, just before the requested turn.
      unsigned turn = 0;
      const auto end = take + std::string_view (take).size ();
      const auto [pos, error] = std::from_chars (take, end, turn);
      if (pos != end || error != std::errc {} || turn > 3)
        throw std::runtime_error ("Expected MOPPE_DEMO_GUIDANCE=0..3");
      for (const auto& j : trip->junctions) {
        if (!turn)
          break;
        if (!turns (j) || --turn)
          continue;
        section = std::ranges::lower_bound (trip->sections,
                                            j.distance - 75.f * u::m,
                                            {},
                                            &PostedRoute::Section::end) -
                  trip->sections.begin ();
        break;
      }
      if (environment ("MOPPE_DEMO_ARRIVAL")) {
        section = std::ranges::lower_bound (trip->sections,
                                            trip->distance - 102.f * u::m,
                                            {},
                                            &PostedRoute::Section::end) -
                  trip->sections.begin ();
      } else if (pull_over) {
        std::cerr << "pull-over " << m_route_place_names[pull_over->place]
                  << '\n';
        section = std::ranges::lower_bound (trip->sections,
                                            pull_over->station - 112.f * u::m,
                                            {},
                                            &PostedRoute::Section::end) -
                  trip->sections.begin ();
      }
      const auto start = trip->line.points[section];
      at = destination_ground (start).on_ground (start);
      heading = unit_direction (lift (
        plan_value (direction_of (trip->line.points[section + 1] - start))));
      ++p.cue;
    } else if (board) {
      const auto feet =
        board->at + plan_displacement (-1.8f * u::m, 10.5f * u::m);
      const auto ground = destination_ground (feet);
      at = ground.on_ground (feet);
      p.start = anchor_of (ground.on_ground (board->at), Signpost {});
    } else if (const auto* mark = environment ("MOPPE_DEMO_SEGMENT")) {
      // A repeatable approach to a particular bend or bridge. Indices
      // address the current world's RoadNetwork, like RoadSurface::link.
      const auto& lines = generated_world ().roads ().roads;
      const auto end = mark + std::string_view (mark).size ();
      std::size_t road {}, first {};
      const auto [colon, a] = std::from_chars (mark, end, road);
      if (a != std::errc {} || colon == end || *colon != ':' ||
          road >= lines.size ())
        throw std::runtime_error ("Expected MOPPE_DEMO_SEGMENT=road:point");
      const auto& line = lines[road];
      const auto [pos, b] = std::from_chars (colon + 1, end, first);
      if (b != std::errc {} || pos != end ||
          line.kind != terrain::Road::Kind::Road || line.points.size () < 2 ||
          first >= line.points.size () - 1)
        throw std::runtime_error ("Unknown road segment for cruise");
      const auto start = line.points[first];
      const auto delta = line.points[first + 1] - start;
      const auto length = hypot (delta);
      if (length < .1f * u::m)
        throw std::runtime_error ("Empty road segment for cruise");
      const auto ground = destination_ground (start);
      heading = unit_direction (normalized (
        Vec3 (meters_value (x_of (delta)), 0.f, meters_value (z_of (delta)))));
      at = ground.on_ground (start);
      const auto pull =
        std::min (.78f, (14.f * u::m / length).numerical_value_in (one));
      p.start = ground.on_ground (start + delta * pull);
    } else {
      const auto& road = m_places.bus;
      if (road.length () <= meters_t {})
        throw std::runtime_error ("No road loop for cruise");
      const auto from = fmod (
        m_demo.options ().road_mark.value_or (850.f * u::m), road.length ());
      const auto centre = road.point (from);
      heading = road.direction (from);
      const auto side =
        unit_direction (cross (direction_value (heading), Vec3 (0, 1, 0)));
      const auto verge =
        pointing_detail::offset (centre, along (side, 7.5f * u::m));
      at = destination_ground (plan (verge)).on_ground (plan (verge));
      p.start = road.point (from + 13.f * u::m);
    }
    const auto* vehicle = environment ("MOPPE_CRUISE_MACHINE");
    const auto foot = vehicle && std::string_view (vehicle) == "foot";
    const auto machine = [&] () {
      if (!vehicle || foot)
        return Machine::bike;
      constexpr std::string_view names[] = {
#define MOPPE_MACHINE(name, ...) #name,
#include <moppe/shared/machines.inc>
#undef MOPPE_MACHINE
      };
      for (int i = 0; i < machine_count; ++i) {
        const auto m = static_cast<Machine> (i);
        if (names[i] == vehicle && machine_kind (m).medium == Medium::land)
          return m;
      }
      throw std::runtime_error ("Expected a land machine for cruise");
    }();
    s.set_mode (foot ? Doing::on_foot () : Doing::driving (machine));
    s.bike ().set_parked (foot || machine != Machine::bike);
    logic ().m_cam_mode = CAM_CHASE;
    set_down (s, { .machine = at, .feet = at, .heading = heading });
    s.orbit = heading;
    s.orbit_zoom = p.zoom = 1.36f * scale_factor[one];
    s.settle_camera (surface ());
    if (trip) {
      p.pace = RidePace::brisk;
      if (!ride_to (trip))
        throw std::runtime_error ("Unable to start guidance ride");
      if (section) {
        p.road->first = section;
        p.road->offset = {};
        p.target = PointTarget { at, {} };
      }
    }
  }

  // Track the real car from the road up to the normal pointer camera.
  // Leave the initial road click and acceleration four seconds of pre-roll.
  void MoppeGame::frame_cruise (FrameViewInput& input) const {
    const auto elapsed = m_point.age - 4.f * u::s;
    if (elapsed < seconds_t {} || elapsed >= m_point.intro)
      return;
    static const std::string_view detail = [] {
      const auto* name = environment ("MOPPE_CRUISE_DETAIL");
      return std::string_view (name ? name : "");
    }();
    const bool cloth = (detail == "cloak" || detail == "reverse") &&
                       logic ().m_doing == Doing::driving (Machine::bike);
    const auto t = scalar_value (elapsed / m_point.intro);
    const auto rise = smoothstep (0.f, .205f, t);
    const auto swing = smoothstep (.14f, .93f, t);
    const auto handoff = smoothstep (cloth ? .82f : .7f, 1.f, t);
    const auto tall = input.aspect < 1.f * aspect_ratio[one];

    // Use the damped orbit heading so the dolly rides through small
    // steering corrections. Keep the shot clear of crests on the verge.
    const auto& s = session ();
    const auto car = s.subject_position ();
    const auto ahead = s.orbit.value_or (s.subject_heading ());
    const auto axis = direction_value (ahead);
    const auto side = unit_direction (Vec3 (axis[2], 0, -axis[0]));
    // Let the hem and the hair beneath the helmet fill the picture.
    // Cross the profile slowly, then settle behind the near shoulder.
    const auto around = smoothstep (0.f, .91f, t);
    const auto angle =
      cloth ? (detail == "reverse" ? -1.f : 1.f) * (1.09f + 1.13f * around)
            : .19f + (PI - .19f) * swing;
    // At 9:16 leave a wheel's width ahead of the rider and enough
    // room for the hem behind him through the broadside view.
    const auto radius = cloth ? ((tall ? 4.93f : 2.8f) + .4f * around) * u::m
                              : ((tall ? 8.95f : 6.35f) +
                                 5.2f * (1.f - smoothstep (.1f, .46f, t)) +
                                 2.6f * smoothstep (.56f, .9f, t)) *
                                  u::m;
    // Keep the dolly and its target in the vehicle frame. Rounding them
    // to separate positions at 70 km makes the helmet skip a few pixels.
    const auto sweep = along (ahead, radius * std::cos (angle)) +
                       along (side, radius * std::sin (angle));
    const auto track = pointing_detail::offset (car, sweep);
    const auto height =
      cloth ? (1.10f + .60f * around) * u::m
            : (.69f + .55f * rise + 2.1f * smoothstep (.54f, .9f, t)) * u::m;
    const auto floor = world_ground ().on_ground (plan (track));
    const auto ground = y_of (floor) - y_of (car);
    const auto level =
      cloth ? meters_t {} : ground * (1.f - smoothstep (.22f, .47f, t));
    const auto eye =
      displacement (x_of (sweep),
                    std::max (ground + .5f * u::m, level + height),
                    z_of (sweep));
    const auto up = unit_direction (Vec3 (0, 1, 0));
    const auto behind = cloth ? (tall ? .09f : .30f) * u::m : meters_t {};
    const auto look = direction_value (direction_of (
      along (up, (cloth ? .985f : .93f) * u::m) - along (ahead, behind) - eye));
    const auto tilted =
      cloth ? look : normalized (look + Vec3 (0, -.273f * (1.f - rise), 0));

    auto& camera = input.selected_camera;
    const auto play = gameplay_field_of_view (input);
    const auto lens =
      (cloth ? (tall ? 50.f : 33.f) : (tall ? 59.f : 34.f)) * u::deg;
    const auto ray = normalized (tilted * (1.f - handoff) +
                                 direction_value (camera.forward) * handoff);
    const auto chase =
      quantity_cast<isq::displacement> (camera.position - car) +
      camera.eye_residual;
    const auto offset = eye + (chase - eye) * handoff;
    camera.position = pointing_detail::offset (car, offset);
    camera.eye_residual = eye_residual (car, offset, camera.position);
    camera.forward = unit_direction (ray);
    camera.view = Mat4::look_at (Vec3 (), ray, Vec3 (0, 1, 0)) *
                  Mat4::translation (-position_value (camera.position));
    camera.field_of_view = lens + (play - lens) * handoff;
    input.capture_field_of_view = camera.field_of_view;
    input.hide_hud = true;
    input.reveal_player = true;
  }

  void MoppeGame::cruise_reel (seconds_t dt) {
    auto& p = m_point;
    if (!p.view)
      return;
    const pointing_detail::Lens lens (*p.view, *m_renderer);
    if (!p.cue) {
      if (const auto pt = lens.project (p.start)) {
        const auto [x, y] = *pt;
        pointer_move (x, y, {}, {});
        if (p.age >= 1.3f * u::s) {
          using platform::PointerButton;
          pointer_button (PointerButton::Primary, true, x, y);
          pointer_button (PointerButton::Primary, false, x, y);
          ++p.cue;
        }
      }
    }
    if (const auto* scene = environment ("MOPPE_DEMO_CHOICE")) {
      for (const auto& choice : p.choices) {
        const bool fork = std::string_view (scene) == "junction";
        const bool resume = p.paused && p.braking;
        if (fork != bool (choice.exit) || choice.planned != resume ||
            p.cue != (resume ? 2 : 1))
          continue;
        const auto x = choice.label.x (), y = choice.label.y ();
        pointer_move (x, y, {}, {});
        if (resume ? p.age > 18.f * u::s
                   : choice.station - p.road->readout ()->station <
                       (fork ? 38.f : 70.f) * u::m) {
          using platform::PointerButton;
          pointer_button (PointerButton::Primary, true, x, y);
          pointer_button (PointerButton::Primary, false, x, y);
          ++p.cue;
          std::cerr << "choice " << p.cue << ' '
                    << m_heads_up.map.route ()->name << '\n';
        }
        break;
      }
    }
    if (environment ("MOPPE_CRUISE_PEDALS"))
      std::cerr << "pedals " << seconds_value (p.age) << ' '
                << input_value (logic ().m_controls.go) << ' '
                << logic ().signals ().brake << ' '
                << speed_value (session ().subject_speed_kmh ()) << '\n';
    const auto tick = [] (seconds_t t) {
      return int (4.f * seconds_value (t));
    };
    if (tick (p.age) == tick (p.age - dt))
      return;
    const auto here = session ().subject_position ();
    const auto sample =
      generated_world ().road_surface ().nearest (plan (here));
    std::cerr << "cruise " << seconds_value (p.age) << " "
              << (p.waiting          ? "yield"
                  : p.stopping       ? "stopping"
                  : p.braking        ? "brake"
                  : p.lead           ? "lane"
                  : p.road           ? "join"
                  : p.pull.dragging  ? "drag"
                  : !p.path.empty () ? "spot"
                                     : "free")
              << " " << speed_value (session ().subject_speed_kmh ()) << " "
              << (sample.found ? meters_value (sample.across) : 99.f) << " "
              << input_value (logic ().m_controls.turn) << " " << p.path.size ()
              << " " << points_value (p.x) << " " << points_value (p.y);
    if (p.road && p.lead) {
      const auto& style = ride_style (p.pace);
      std::cerr << ' ' << style.name << ' ' << speed_value (style.road) << ' '
                << p.road->road << ':' << p.road->first;
      if (session ().adventure)
        std::cerr << " reveal "
                  << session ().adventure->reveal.numerical_value_in (one);
    }
    if (p.finish)
      std::cerr << (p.finish->crossed ? " arrived " : " approaching ")
                << p.finish->name << ' '
                << meters_value (length (terrain::torus_offset (
                     plan (here), plan (p.finish->mark), places_period ())))
                << (p.ski_line || p.boat_line ? " tied" : "");
    std::cerr << '\n';
  }

  void MoppeGame::point_reel (seconds_t dt) {
    using namespace pointing_detail;
    auto& p = m_point;
    if (!p.view)
      return;
    const Lens lens (*p.view, *m_renderer);
    // A control track can take over at any mark, including the first.
    if (p.cue == p.cue_limit) {
      p.reel = false;
      return;
    }
    if (p.grab_reel) {
      using B = platform::PointerButton;
      const auto i = p.cue / 2;
      if (i >= 3)
        return;
      const auto age = p.age - i * 3.f * u::s;
      const auto& item = session ().gear[i];
      const auto side = unit_direction (
        cross (Vec3 (0, 1, 0), displacement_value (p.shoulder)));
      const auto goal = offset (p.start,
                                p.shoulder * .65f + along (side,
                                                           (i == 0   ? -.95f
                                                            : i == 1 ? .7f
                                                                     : 1.7f) *
                                                             u::m));
      const auto pt = lens.project (p.cue % 2 ? goal : item.centre ());
      if (!pt)
        return;
      const auto t =
        p.cue % 2
          ? band (.92f * u::s, 1.52f * u::s, age).numerical_value_in (one)
          : 1.f;
      move_pointer (p.tap_x + (pt->first - p.tap_x) * t,
                    p.tap_y + (pt->second - p.tap_y) * t,
                    {},
                    {});
      if (p.cue % 2 == 0 && age >= .55f * u::s) {
        pointer_button (i == 1 ? B::Secondary : B::Primary, true, p.x, p.y);
        pointer_button (i == 1 ? B::Primary : B::Secondary, true, p.x, p.y);
        if (session ().carry.load != item.kind)
          throw std::runtime_error ("Missed grab " + std::to_string (i));
        ++p.cue;
      } else if (p.cue % 2 && age >= 2.25f * u::s) {
        if (session ().carry.load != item.kind ||
            y_of (item.centre ()) <
              y_of (session ().walker ().position ()) + .75f * u::m)
          throw std::runtime_error ("Lost grip " + std::to_string (i));
        pointer_button (i == 1 ? B::Primary : B::Secondary, false, p.x, p.y);
        pointer_button (i == 1 ? B::Secondary : B::Primary, false, p.x, p.y);
        ++p.cue;
      }
      return;
    }
    // The bathhouse take uses the live pointer. Locate each fixture through
    // this frame's lens, let the click open its sheet and wait for the real
    // walk and the actor's hands to finish before looking for the next one.
    auto& bath = logic ().m_sauna;
    if (p.sauna_reel && m_places.sauna) {
      using enum SaunaIntent;
      namespace at = sauna_layout;
      constexpr auto mm = .001f * u::m;
      struct Stop {
        SaunaIntent want;
        displacement_t at;
        seconds_t linger {};
      };
      const auto door =
        at::inner_sill + displacement (0 * mm, 490 * mm, 0 * mm);
      const auto blue = displacement (-170 * mm, 2710 * mm, -222 * mm);
      const auto bench = displacement (-830 * mm, 975 * mm, -1360 * mm);
      const auto steps = displacement (2830 * mm, 1500 * mm, -405 * mm);
      const auto heat = displacement (1690 * mm, 674 * mm, -1120 * mm);
      const Stop route[] = {
        { split, at::block },
        { enter, at::handle, .32f * u::s },
        { bathe, door, .42f * u::s },
        { light, heat, .62f * u::s },
        { feed, heat, .42f * u::s },
        { sit, bench, .62f * u::s },
        { rise, bench, 3.2f * u::s },
        { pour,
          at::bucket + displacement (0 * mm, 212 * mm, 0 * mm),
          1.65f * u::s },
        { cool, door, 1.26f * u::s },
        { climb_up, steps, .36f * u::s },
        { sleep_right, blue, .46f * u::s },
        { rise, blue, 5.3f * u::s },
        { climb_down,
          displacement (2300 * mm, 2860 * mm, -405 * mm),
          2.8f * u::s },
        { leave, at::threshold, .52f * u::s },
        { left_seat, sauna_chairs ()[0].cushion, .7f * u::s }
      };
      // The optional ride leads into exactly the same deck actions.
      // Let the walker, brakes and camera finish at their own pace.
      enum class Arrival { bike, mount, ride, dismount, walk, porch };
      const auto lead = p.sauna_stop ? int (Arrival::porch) : 0;
      const auto step = p.cue < lead ? Arrival (p.cue) : Arrival::porch;
      const auto action = std::max (0, p.cue - lead);
      const auto cue = action / 2;
      if (cue >= int (std::size (route)))
        return;
      const auto [want, here, linger] = route[cue];
      const auto& dial = m_heads_up.wheel;
      const bool choosing = action % 2;
      auto elapsed = bath.visit - bath.mark;
      if (p.sauna_stop && !action) {
        const auto mode = logic ().m_doing;
        const auto riding = mode == Doing::driving (Machine::bike);
        if (bath.visit > 45.f * u::s)
          throw std::runtime_error ("Sauna ride did not reach the deck");
        if ((step == Arrival::ride && !riding) ||
            (step == Arrival::dismount &&
             (p.en_route (mode) || p.stopping ||
              session ().subject_speed_kmh () > 1.f * u::km / u::h)) ||
            (step == Arrival::walk && riding) ||
            (step == Arrival::porch &&
             (p.en_route (mode) || bath.view < .99f * proportion[one]))) {
          bath.mark = bath.visit;
          return;
        }
      }
      if (bath.intent != none || bath.busy ()) {
        bath.mark = bath.visit;
        return;
      }
      if (!choosing && want == rise && bath.bed < 0 && !bath.heat.ready ()) {
        if (elapsed > 1.86f * u::s && !bath.quicken) {
          handle_key (platform::Key::W, true, false);
          bath.quicken = true;
        }
        return;
      }
      if (bath.quicken) {
        handle_key (platform::Key::W, false, false);
        bath.quicken = false;
      }
      if (p.cue == 0 && !p.hovering)
        pointer_move (1.38f * lens.cx, 1.46f * lens.cy, {}, {});
      auto x = p.x, y = p.y;
      if (step == Arrival::mount) {
        const auto* vehicle = dial.open () && p.target && p.target->item
                                ? std::get_if<Machine> (&*p.target->item)
                                : nullptr;
        if (!vehicle || *vehicle != Machine::bike)
          throw std::runtime_error ("Sauna ride did not find the bike");
        const auto wheel = dial.layout (2 * lens.cx, 2 * lens.cy);
        std::tie (x, y) = wheel.project (dial.angle (0), .71f * wheel.radius);
      } else if (step != Arrival::porch) {
        const auto& bike = session ().bike ();
        auto aim = bike.point (machine_kind (Machine::bike).reach_from);
        if (step == Arrival::ride) {
          aim = *p.sauna_stop;
          elapsed -= 1.2f * u::s;
        } else if (step == Arrival::dismount) {
          aim = bike.point (machine_kind (Machine::bike).view.eye * .56f);
        } else if (step == Arrival::walk) {
          aim =
            m_places.sauna->world (displacement (3350 * mm, 0 * mm, 2820 * mm));
          elapsed -= 1.f * u::s;
        }
        if (elapsed < seconds_t {})
          return;
        const auto on_screen = lens.project (aim);
        if (!on_screen)
          throw std::runtime_error ("Sauna ride lost its subject");
        std::tie (x, y) = *on_screen;
      } else if (choosing) {
        const auto* offer = dial.open () && p.target && p.target->item
                              ? std::get_if<SaunaOffer> (&*p.target->item)
                              : nullptr;
        if (!offer || !offer->offers (want))
          throw std::runtime_error (
            "Sauna reel did not open the expected sheet");
        unsigned slice = 0;
        while (offer->options[slice] != want)
          ++slice;
        const auto wheel = dial.layout (2 * lens.cx, 2 * lens.cy);
        // Leave the pictogram visible just beside the pointer.
        const auto angle = dial.angle (slice);
        const auto edge =
          (libm::cos (angle) + .58f * libm::sin (angle)) > 0.f ? -.25f : .25f;
        std::tie (x, y) =
          wheel.paired ()
            ? wheel.project (angle - (1.9f * edge) * u::rad, .8f * wheel.radius)
            : wheel.project (angle + edge * u::rad, .714f * wheel.radius);
      } else {
        const auto target = terrain::nearest_image (
          m_places.sauna->world (here), lens.camera.position, places_period ());
        const auto aim = lens.project (target);
        if (!aim)
          throw std::runtime_error ("Sauna reel lost its subject");
        std::tie (x, y) = *aim;
        elapsed -= linger;
      }
      if (elapsed < seconds_t {})
        return;
      if (!(x >= points_t {} && x < 2 * lens.cx && y >= points_t {} &&
            y < 2 * lens.cy))
        throw std::runtime_error ("Sauna reel target outside the viewport");
      const auto duration = (choosing ? 1.31f : 1.27f) * u::s;
      const auto left = duration - elapsed;
      const auto hold = (choosing ? .51f : .52f) * u::s;
      const auto start = duration - .13f * u::s;
      const auto previous = band (hold, start, left + dt);
      const auto fraction = left > hold ? band (hold, start, left) / previous
                                        : 0.f * dimensionless[one];
      pointer_move (lerp (x, p.x, fraction), lerp (y, p.y, fraction), {}, {});
      if (left <= seconds_t {}) {
        std::cerr << "sauna cursor " << seconds_value (bath.visit) << "s cue "
                  << p.cue << " at " << points_value (x) << " "
                  << points_value (y) << " stones "
                  << sauna_degrees (bath.heat.stones) << " bench "
                  << sauna_degrees (bath.heat.bench) << " ladles "
                  << bath.heat.ladles () << '\n';
        pointer_button (platform::PointerButton::Primary, true, x, y);
        pointer_button (platform::PointerButton::Primary, false, x, y);
        // Pull back on the way down to frame the sill and the far chair.
        if (choosing && want == climb_down)
          p.zoom = 1.6f * scale_factor[one];
        bath.mark = bath.visit;
        ++p.cue;
      }
      return;
    }
    // At Hola, click the next shower along, then the icy use on its dial.
    // The walker crosses over and turns that shower on.
    if (p.hola_reel) {
      const auto& wheel = m_heads_up.wheel;
      const auto left = (p.cue ? 3.f : 1.2f) * u::s - p.age;
      if (p.cue >= 2 || left > 1.f * u::s)
        return;
      const auto& plot = m_places.riga.hola->plot;
      auto x = p.x, y = p.y;
      if (p.cue == 0) {
        const auto rose = terrain::nearest_image (
          plot.world (displacement (
            hola::showers[1] * hola::mm, 1700 * hola::mm, -820 * hola::mm)),
          lens.camera.position,
          places_period ());
        const auto aim = lens.project (rose);
        if (!aim)
          throw std::runtime_error ("Hola reel lost the shower");
        std::tie (x, y) = *aim;
      } else {
        const auto* fixture = wheel.open () && p.target && p.target->item
                                ? std::get_if<FixtureChoice> (&*p.target->item)
                                : nullptr;
        if (!fixture)
          throw std::runtime_error ("Hola reel did not open the shower dial");
        unsigned slice = 0;
        while (slice < fixture->options.size () &&
               fixture->options[slice].activity != RigaAction::cold_shower)
          ++slice;
        if (slice == fixture->options.size ())
          throw std::runtime_error ("The shower dial has no icy use");
        const auto layout = wheel.layout (2 * lens.cx, 2 * lens.cy);
        std::tie (x, y) =
          layout.project (wheel.angle (slice), .714f * layout.radius);
      }
      const auto hold = .45f * u::s;
      const auto fraction = left > hold ? band (hold, 1.f * u::s, left) /
                                            band (hold, 1.f * u::s, left + dt)
                                        : 0.f * dimensionless[one];
      pointer_move (lerp (x, p.x, fraction), lerp (y, p.y, fraction), {}, {});
      if (left > seconds_t {})
        return;
      std::cerr << "hola cursor " << seconds_value (p.age) << "s cue " << p.cue
                << " at " << points_value (x) << " " << points_value (y)
                << '\n';
      pointer_button (platform::PointerButton::Primary, true, x, y);
      pointer_button (platform::PointerButton::Primary, false, x, y);
      ++p.cue;
      return;
    }
    const auto& bike = session ().bike ();
    const auto& wheel = m_heads_up.wheel;
    constexpr seconds_t grill[] = {
      .85f * u::s, 2.f * u::s, 4.4f * u::s, 5.6f * u::s
    };
    constexpr seconds_t ride[] = { 1.f * u::s,    2.8f * u::s,  3.8f * u::s,
                                   7.2f * u::s,   7.38f * u::s, 8.8f * u::s,
                                   9.9f * u::s,   13.f * u::s,  15.5f * u::s,
                                   15.68f * u::s, 18.f * u::s,  18.18f * u::s };
    const std::span<const seconds_t> cues =
      p.grill_reel ? std::span<const seconds_t> (grill)
                   : std::span<const seconds_t> (ride);
    if (p.cue >= int (std::size (cues)))
      return;
    auto x = lens.cx, y = lens.cy;
    if (p.grill_reel ? p.cue % 2 == 1 : p.cue == 2 || p.cue == 6) {
      const auto layout = wheel.layout (2 * lens.cx, 2 * lens.cy);
      std::tie (x, y) = layout.project (wheel.angle (0), .59f * layout.radius);
    } else if (p.cue == 4 || p.cue == 9 || p.cue == 11) {
      // Keep the mouse still between taps while the camera travels.
      x = p.x;
      y = p.y;
    } else {
      auto at = p.grill_reel ? p.cap
                : p.cue == 0 ? offset (p.start, (p.cap - p.start) * .42f)
                : p.cue == 1 ? p.cap
                : p.cue <= 4
                  ? offset (p.cap, (bike.position () - p.cap) * .55f)
                  : bike.point (machine_kind (Machine::bike).reach_from);
      if (p.cue >= 7) {
        const auto angle = p.cue == 7   ? 0.f * u::rad
                           : p.cue <= 9 ? -.16f * u::rad
                                        : .29f * u::rad;
        const auto ahead =
          unit_direction (yawed (direction_value (bike.forward ()), angle));
        const auto aim = offset (bike.position (), along (ahead, 15.f * u::m));
        at = world_ground ().on_ground (plan (aim));
      }
      if (const auto pt = lens.project (at)) {
        x = pt->first;
        y = pt->second;
      }
    }
    const auto left = cues[p.cue] - p.age;
    constexpr auto aim = .68f * u::s;
    constexpr auto settle = .12f * u::s;
    if (!p.cue && !p.hovering)
      pointer_move (.76f * lens.cx, 1.24f * lens.cy, {}, {});
    if (left > aim)
      return;
    // Ease out of rest and arrive before pressing. Take a share of the
    // remaining gap so a moving subject can still be tracked to the tip.
    const auto before = band (settle, aim, left + dt);
    const auto remaining = left > settle ? band (settle, aim, left) / before
                                         : 0.f * dimensionless[one];
    pointer_move (lerp (x, p.x, remaining), lerp (y, p.y, remaining), {}, {});
    if (left <= seconds_t {}) {
      pointer_button (platform::PointerButton::Primary, true, x, y);
      pointer_button (platform::PointerButton::Primary, false, x, y);
      std::cerr << "point cue " << p.cue << " basket "
                << logic ().m_basket.total () << " riding "
                << (logic ().m_doing == Doing::driving (Machine::bike))
                << " speed "
                << session ().subject_speed_kmh ().numerical_value_in (u::km /
                                                                       u::h)
                << " wheel " << m_heads_up.wheel.open () << " bends "
                << p.path.size () << " fast " << p.fast << '\n';
      ++p.cue;
    }
  }

}
