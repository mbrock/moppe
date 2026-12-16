#include <moppe/game/affordances.hh>
#include <moppe/game/focus.hh>
#include <moppe/game/game.hh>
#include <moppe/game/pointing.hh>
#include <moppe/profile.hh>

namespace moppe::game {
  namespace pointing_detail {
    constexpr auto focus_time = .395f * u::s;
    constexpr auto horizon = 55.f * u::m;
    constexpr auto far_cost = 1000.f * u::m;

    meters_t gap (position_t a, position_t b) {
      return length (plan (a) - plan (b));
    }

    position_t offset (position_t a, displacement_t d) {
      return a + quantity_cast<isq::position_vector> (d);
    }

    // Sweep the same resident colliders as the walker, following the
    // ground in short chords so a ridge can't hide a rock behind it.
    bool clear (const WorldGround& ground,
                position_t a,
                position_t b,
                meters_t radius) {
      constexpr auto chord = 1.f * u::m;
      constexpr auto grade_limit = .77f * grade[one];
      constexpr auto ford = .38f * u::m;
      const auto low =
        displacement (meters_t {}, radius + .12f * u::m, meters_t {});
      const auto high = displacement (
        meters_t {}, std::max (radius, 1.25f * u::m), meters_t {});
      const int n = std::max (
        1, int (std::ceil (meters_value (gap (a, b)) / meters_value (chord))));
      const auto from = plan (a);
      for (int i = 1; i <= n; ++i) {
        const auto p = from + (plan (b) - from) * (float (i) / n);
        const auto next = ground.on_ground (p);
        // Water depth is measured from the river bed. On a bridge
        // the wheels and the pick ray both use the deck above it.
        const auto deep = [&] {
          if (ground.water_depth (p) <= ford || ground.frozen_water (p))
            return false;
          const auto road = ground.generated.road_surface ().nearest (p);
          return !road.bridge || abs (road.across) > road.half_width;
        };
        if (abs (y_of (next) - y_of (a)) >
              gap (next, a) * grade_limit.numerical_value_in (one) +
                .05f * u::m ||
            deep () ||
            ground.trunks.cast_mover (a, low, high, radius, next - a) <
              1.f * proportion[one])
          return false;
        a = next;
      }
      return true;
    }

  }

  bool MoppeGame::can_point () const {
    if (!m_point.enabled || logic ().m_on_moon)
      return false;
    const auto doing = logic ().m_doing;
    return doing == Doing::on_foot () ||
           (doing.way == Doing::Way::driving &&
            machine_kind (doing.machine).medium == Medium::land);
  }

  bool MoppeGame::point_view () const {
    return m_pointer_free && can_point () && logic ().m_cam_mode == CAM_CHASE;
  }

  bool MoppeGame::pointer_free () const {
    if (!m_ready || !m_point.enabled)
      return m_pointer_free;
    return point_view () || m_point.released;
  }

  bool MoppeGame::pointing () const {
    return point_view () && !m_opening.active () && !logic ().m_game_over &&
           !m_letters.filming () && !m_rescue_cutscene.active () &&
           !m_air_mail && !m_way_back.active () && !m_heads_up.map.open () &&
           !m_heads_up.wheel.open () && !m_customizer.open () &&
           !m_heads_up.multiplayer_open && !m_phone.open () &&
           !m_terminal.open () && !m_studio.camera_active ();
  }

  std::optional<MoppeGame::PointTarget> MoppeGame::point_target () const {
    using namespace pointing_detail;
    if (!m_point.view)
      return {};
    if (logic ().m_doing == Doing::on_foot ()) {
      if (const auto* tag = m_scan.pick (m_point.x, m_point.y)) {
        const PointTarget target { tag->at, tag->item };
        return target_present (target) ? std::optional { target }
                                       : std::nullopt;
      }
    }
    const Lens lens (*m_point.view, *m_renderer);
    const auto eye = lens.camera.position;
    const auto ray = lens.ray (m_point.x, m_point.y);
    const auto ground = world_ground ();
    std::optional<PointTarget> hit;
    auto depth = horizon;
    constexpr auto stride = .4f * u::m;
    const auto probe = [&] (meters_t d) {
      return offset (eye, along (ray, d));
    };
    const auto below = [&] (meters_t d) {
      const auto p = probe (d);
      return y_of (p) <= y_of (ground.on_ground (plan (p)));
    };
    for (auto d = stride; d <= horizon; d += stride) {
      if (!below (d))
        continue;
      auto lo = d - stride;
      depth = d;
      for (int i = 0; i < 8; ++i) {
        const auto mid = (lo + depth) * .5f;
        (below (mid) ? depth : lo) = mid;
      }
      hit = PointTarget { probe (depth), {} };
      break;
    }
    if (logic ().m_doing != Doing::on_foot ()) {
      // Keep pulling toward the horizon if a crest takes the cursor off
      // the ground. A click in the sky does not start a journey.
      if (!hit && m_point.pull.dragging)
        hit = PointTarget { ground.on_ground (plan (probe (horizon))), {} };
      return hit;
    }
    // A small screen-space allowance makes even a single cap selectable.
    auto best = 1.f * proportion[one];
    const auto offer = [&] (PointTarget target,
                            meters_t radius,
                            std::optional<position_t> centre = {}) {
      const auto at = centre.value_or (target.at);
      const auto delta = position_value (at) - position_value (eye);
      const auto d = dot (delta, direction_value (ray)) * u::m;
      if (d <= meters_t {} || d > depth + radius)
        return;
      const auto allowance =
        std::max (radius, d * scalar_value (13.f * u::pt / lens.focal));
      const auto score =
        scalar_value ((at - probe (d)).magnitude () / allowance) *
        proportion[one];
      if (score < best) {
        best = score;
        hit = target;
      }
    };
    const auto self = offset (session ().walker ().position (),
                              displacement (Vec3 (0, 1.15f, 0)));
    offer ({ self, Backpack {} }, .37f * u::m);
    for_each_machine (
      session ().fleet (), [&] (Machine m, const Drivable auto& body) {
        if (m == Machine::jeep && logic ().m_jeep_in_pickup)
          return;
        const auto& kind = machine_kind (m);
        const auto near = [&] (position_t p) {
          return terrain::nearest_image (p, eye, ground.period ());
        };
        const PointTarget door { near (body.point (kind.reach_from)), m };
        offer (door, 1.f * u::m);
        for (const auto& bumper : kind.bumpers)
          offer (door, bumper.radius, near (body.point (bumper.centre)));
      });
    for (auto i : m_mushrooms.within (eye, horizon))
      offer ({ offset (m_mushrooms.base_near (i, eye),
                       displacement (Vec3 (0, .14f, 0))),
               Specimen { i, m_mushrooms.site (i).kind } },
             .25f * u::m);
    for (std::uint32_t i = 0;
         i < m_places.nests.size () && i < logic ().m_nests.size ();
         ++i)
      if (logic ().m_nests[i].eggs)
        offer ({ m_places.nests[i].at,
                 NestBox { i, int (logic ().m_nests[i].eggs) } },
               .33f * u::m);
    return hit;
  }

  void MoppeGame::point_focus (FrameViewInput& input) const {
    if (m_point.focusing <= seconds_t {})
      return;
    const auto t =
      scalar_value (m_point.focusing / pointing_detail::focus_time);
    auto& camera = input.selected_camera;
    camera.field_of_view = gameplay_field_of_view (input);
    const auto shot = close_up (camera,
                                m_point.subject,
                                input.aspect,
                                m_point.magnification,
                                (t * t * (3.f - 2.f * t)) * proportion[one]);
    camera = shot.camera;
    input.capture_field_of_view = camera.field_of_view;
    input.override_depth_of_field = shot.lens;
  }

  bool MoppeGame::target_present (const PointTarget& target) const {
    if (!target.item)
      return true;
    const auto& item = *target.item;
    if (const auto* cap = std::get_if<Specimen> (&item))
      return m_mushrooms.has_site (cap->site) &&
             !m_mushrooms.is_picked (cap->site) &&
             m_mushrooms.site (cap->site).kind == cap->kind;
    if (const auto* nest = std::get_if<NestBox> (&item))
      return nest->site < logic ().m_nests.size () &&
             logic ().m_nests[nest->site].eggs > 0;
    if (const auto* m = std::get_if<Machine> (&item)) {
      if (*m == Machine::jeep && logic ().m_jeep_in_pickup)
        return false;
      const auto here =
        terrain::nearest_image (session ().machine_body (*m).position,
                                target.at,
                                world_ground ().period ());
      return pointing_detail::gap (here, target.at) <
             machine_kind (*m).reach + 1.f * u::m;
    }
    return true;
  }

  void MoppeGame::open_pack (bool pad) {
    auto& p = m_point;
    p.cancel_route ();
    p.target.reset ();
    p.orbiting = false;
    m_live_input.clear ();
    p.hovering = false;
    m_letters.dismiss ();
    auto pack = pack_for (session (), world_ground (), surroundings ());
    pack.letters = m_letters.read ();
    m_interaction.show (Backpack {}, std::move (pack));
    m_heads_up.wheel.offer (m_interaction.current (), pad);
    sync_pointer_capture ();
  }

  void MoppeGame::finish_interaction (bool accept) {
    auto& wheel = m_heads_up.wheel;
    auto& p = m_point;
    const bool pad = wheel.controller ();
    if (logic ().m_doing != Doing::on_foot () ||
        (p.target && !target_present (*p.target)))
      m_interaction.withdraw ();
    else if (!m_interaction.answer (
               wheel.sheet (), accept ? wheel.index () : wheel.count () - 1))
      return;
    if (const auto sheet = m_interaction.current ()) {
      wheel.offer (sheet, pad);
      return;
    }
    wheel.close ();
    m_live_input.clear ();
    const auto choice = m_interaction.outcome ().value_or (Decision {});
    switch (choice.kind) {
    case Decision::walk:
    case Decision::use:
      if (p.target) {
        if (choice.kind == Decision::walk)
          p.target->item.reset ();
        point_route ();
      }
      break;
    case Decision::scan:
      start_scan (duration_t {});
      break;
    case Decision::equipment:
      if (const auto gear = winter_gear (session (), world_ground ()))
        wheel.equipment (*gear, pad);
      break;
    case Decision::camp: {
      // The world may have changed since the page was painted. The
      // offered button doesn't authorise an action in a different state.
      const auto around = surroundings ();
      const auto& offered = choice.act;
      for (const auto& a : affordances (session (), surface (), &around))
        if (a.verb == offered.verb && a.object == offered.object &&
            a.machine == offered.machine && !a.refused) {
          perform (session (), surface (), &around, a);
          break;
        }
      break;
    }
    case Decision::carry:
      m_letters.carry (choice.letter, choice.reading, logic ());
      break;
    case Decision::file:
      m_letters.put_back ();
      break;
    case Decision::cancel:
      break;
    }
    sync_pointer_capture ();
  }

  void MoppeGame::point_click () {
    auto& p = m_point;
    // A second tap changes the pace, even if the moving camera now
    // puts a different part of the world under the pointer.
    constexpr auto double_time = .42f * u::s;
    constexpr auto slop = 16.f * u::pt;
    const auto foot = logic ().m_doing == Doing::on_foot ();
    if ((!p.path.empty () || p.road || p.search.pending ()) && p.target &&
        !p.target->item && p.age - p.last_click <= double_time &&
        hypot (p.x - p.last_x, p.y - p.last_y) <= slop) {
      p.fast = true;
      if (!foot)
        p.pull.press (p.x, p.y);
      p.last_click = p.age;
      return;
    }
    auto hit = point_target ();
    if (!hit) {
      // The gesture can still sweep down from the horizon.
      if (!foot) {
        p.mode = logic ().m_doing;
        p.pull.press (p.x, p.y);
      }
      return;
    }
    p.cancel_route ();
    p.target = hit;
    p.fast = false;
    if (hit->item) {
      if (std::holds_alternative<Backpack> (*hit->item)) {
        open_pack (false);
        return;
      }
      m_live_input.clear ();
      p.subject = anchor_of (hit->at, *hit->item);
      const auto range = length (position_value (p.subject) -
                                 position_value (p.view->position)) *
                         u::m;
      const auto small = std::holds_alternative<Specimen> (*hit->item);
      p.magnification = std::clamp (scalar_value (range / (4.4f * u::m)),
                                    small ? 2.52f : 1.65f,
                                    small ? 3.25f : 2.4f) *
                        scale_factor[one];
      m_interaction.show (*hit->item);
      m_heads_up.wheel.offer (m_interaction.current ());
      return;
    }
    p.last_click = p.age;
    p.last_x = p.x;
    p.last_y = p.y;
    if (!foot) {
      p.pull.press (p.x, p.y);
      p.mode = logic ().m_doing;
      const auto& world = generated_world ();
      const auto ground = world_ground ();
      const auto here = plan (session ().subject_position ());
      p.road = RoadRide::choose (world.roads (),
                                 world.road_surface (),
                                 ground.period (),
                                 here,
                                 session ().subject_heading (),
                                 plan (hit->at));
      if (p.road) {
        const auto centre =
          p.road->entry (world.roads (), ground.period (), here);
        p.target->at = ground.on_ground (centre);
        p.lead = p.road->follow (world.roads (),
                                 ground.period (),
                                 here,
                                 session ().subject_speed_kmh (),
                                 p.fast);
        if (p.lead)
          return;
      }
    }
    point_route ();
  }

  void MoppeGame::point_route () {
    auto& p = m_point;
    p.mode = logic ().m_doing;
    const bool foot = p.mode == Doing::on_foot ();
    const auto radius = foot                              ? .43f * u::m
                        : p.mode.machine == Machine::bike ? .94f * u::m
                                                          : 1.55f * u::m;
    const auto& action = p.target->item;
    const auto reach = !action ? .24f * u::m
                       : std::holds_alternative<Machine> (*action)
                         ? 1.5f * u::m
                         : .65f * u::m;
    MOPPE_PROFILE_ZONE ("point.route");
    const auto ground = world_ground ();
    const auto start = ground.on_ground (plan (session ().subject_position ()));
    const auto end = ground.on_ground (plan (p.target->at));
    p.search.cancel ();
    p.braking = false;
    if (pointing_detail::gap (start, end) <= reach ||
        pointing_detail::clear (ground, start, end, radius)) {
      p.path.assign (1, end);
    } else {
      // Keep following the last viable chord during a short replan.
      // A sharp sweep must not keep pulling toward a stale destination.
      if (!p.path.empty () &&
          pointing_detail::gap (p.path.front (), end) > 8.f * u::m)
        p.path.clear ();
      p.search.begin (start, end, radius, reach);
    }
    p.best = pointing_detail::far_cost;
    p.stalled = {};
  }

  void MoppeGame::advance_route () {
    MOPPE_PROFILE_ZONE ("point.detour");
    auto& p = m_point;
    const auto ground = world_ground ();
    auto result = p.search.advance (
      [&] (plan_position_t q) { return ground.on_ground (q); },
      [&] (position_t a, position_t b, meters_t radius) {
        return pointing_detail::clear (ground, a, b, radius);
      });
    if (!result)
      return;
    p.path = std::move (*result);
    if (p.path.empty ())
      p.road.reset ();
    p.best = pointing_detail::far_cost;
    p.stalled = {};
  }

  void MoppeGame::follow_point (InputFrame& input,
                                seconds_t dt,
                                const Surroundings& around) {
    using namespace pointing_detail;
    auto& p = m_point;
    p.age += dt;
    if (p.reel)
      point_reel (dt);
    if (p.cruise)
      cruise_reel (dt);
    const auto& wheel = m_heads_up.wheel;
    const bool examining = wheel.sheet () && p.target.has_value ();
    p.focusing = std::clamp (
      p.focusing + (examining ? dt : -1.32f * dt), seconds_t {}, focus_time);
    if (p.reel && p.age > 19.f * u::s && p.age < 22.f * u::s)
      input.look_yaw = -.42f * u::rad / u::s * dt;
    auto& s = session ();
    const bool foot = logic ().m_doing == Doing::on_foot ();
    const auto here = s.subject_position ();
    const auto heading = s.subject_heading ();
    const bool manual =
      input.turn != control_signal_t {} || input.drive != control_signal_t {} ||
      input.toggle_mount || input.use ||
      (!foot && (input.run || input.boost > .1f * proportion[one]));
    if (manual || !pointing () || p.mode != logic ().m_doing ||
        input.cycle_camera)
      p.cancel_route ();
    const bool orbit = point_view ();
    if (orbit != s.orbit.has_value () || (p.released && can_point ())) {
      p.released = p.orbiting = false;
      sync_pointer_capture ();
    }
    if (!orbit) {
      s.orbit.reset ();
    } else {
      s.orbit_zoom +=
        (p.zoom - s.orbit_zoom) *
        smoothing_alpha (11.f / u::s, dt).numerical_value_in (one);
      if (!s.orbit)
        s.orbit = heading;
      p.idle += dt;
      auto pan = input.look_yaw;
      input.look_yaw = {};
      constexpr auto hold = 1.8f * u::s;
      if (pan != radians_t {})
        p.idle = {};
      else if (p.idle > hold && !foot &&
               s.subject_speed_kmh () > 3.f * u::km / u::h)
        pan = -yaw_between (*s.orbit, heading) *
              smoothing_alpha (1.6f / u::s, dt).numerical_value_in (one);
      *s.orbit =
        unit_direction (normalized (yawed (direction_value (*s.orbit), -pan)));
      if (manual && foot)
        s.walker ().turn_by (-yaw_between (heading, *s.orbit));
    }
    if (p.search.pending ())
      advance_route ();
    if (p.focusing > .24f * u::s)
      return;
    if (!foot) {
      if (p.pull.held || p.road || p.search.pending () || !p.path.empty ())
        steer_ride (input, dt);
      if (p.braking) {
        // Below walking pace S selects reverse. Hold the machine's
        // actual brake instead, until a fresh gesture or manual input.
        input.following_path = true;
        if (p.mode.machine == Machine::bike || pedalled (p.mode))
          input.run = true;
        else
          input.boost = 1.f * proportion[one];
      }
      return;
    }
    if (p.path.empty ())
      return;
    const auto dist = gap (here, p.path.back ());
    constexpr auto progress = .1f * u::m;
    constexpr auto timeout = 2.5f * u::s;
    p.stalled += dt;
    if (dist + progress < p.best) {
      p.best = dist;
      p.stalled = {};
    } else if (p.stalled > timeout) {
      p.path.clear ();
      return;
    }
    const bool last = p.path.size () == 1;
    const auto& action = p.target->item;
    const auto goal = last && action ? p.target->at : p.path.back ();
    const auto toward = goal - here;
    const auto angle = gap (goal, here) > .01f * u::m
                         ? -yaw_between (heading, direction_of (toward))
                         : radians_t {};
    constexpr auto turn_rate = 4.6f * u::rad / u::s;
    const radians_t limit = turn_rate * dt;
    s.walker ().turn_by (std::clamp (angle, -limit, limit));
    if (last && action && gap (goal, here) < 5.f * u::m) {
      if (!target_present (*p.target)) {
        p.path.clear ();
        return;
      }
      using V = Affordance::Verb;
      const auto* vehicle = std::get_if<Machine> (&*action);
      const auto* cap = std::get_if<Specimen> (&*action);
      const auto* box = std::get_if<NestBox> (&*action);
      const auto* trees = std::get_if<HammockSite> (&*action);
      const auto& site = logic ().m_hammock_at_hand;
      const auto same_pair = [&] {
        if (!trees || !site)
          return false;
        for (int i : { 0, 1 })
          if (gap (trees->strap[0], site->strap[i]) < .12f * u::m &&
              gap (trees->strap[1], site->strap[1 - i]) < .12f * u::m)
            return true;
        return false;
      };
      for (const auto& a : affordances (s, surface (), &around)) {
        if ((vehicle && a.verb == V::take && a.machine == *vehicle) ||
            (cap && a.verb == V::pick && a.object == cap->site) ||
            (box && a.verb == V::take_egg && a.object == box->site) ||
            (a.verb == V::hang_hammock && same_pair ())) {
          perform (s, surface (), &around, a);
          p.path.clear ();
          return;
        }
      }
    }
    constexpr auto arrive = .27f * u::m;
    if (dist <= arrive) {
      if (!last || !action) {
        p.path.pop_back ();
        p.best = far_cost;
      }
    } else if (abs (angle) < .65f * u::rad) {
      input.drive = 1.f * control_signal[one];
      input.run = p.fast;
    }
  }

  void MoppeGame::release_ride (points_t x, points_t y) {
    auto& p = m_point;
    if (!m_ready || !pointing () || p.mode != logic ().m_doing) {
      p.cancel_route ();
      return;
    }
    p.x = x;
    p.y = y;
    p.pull.update (x, y, p.road.has_value (), seconds_t {});
    // A drag leaves a finite destination even if a road happens to
    // cross the release point. Rejoining a road takes a deliberate tap.
    if (p.pull.dragging) {
      pull_target (true);
      p.last_click = -1.f * u::s;
    }
    p.pull.release ();
  }

  void MoppeGame::pull_target (bool final) {
    using namespace pointing_detail;
    auto& p = m_point;
    if (!final && (p.pull.until_plan > seconds_t {} ||
                   (p.search.pending () && p.pull.until_plan > -.07f * u::s)))
      return;
    p.road.reset ();
    p.lead.reset ();
    if (const auto hit = point_target ()) {
      p.target = hit;
      point_route ();
    }
    // A clear chord is inexpensive. Bound the more involved search
    // around trees, rocks, water and sharp changes of slope.
    p.pull.until_plan = (p.search.pending () ? .16f : .045f) * u::s;
  }

  void MoppeGame::steer_ride (InputFrame& input, seconds_t dt) {
    MOPPE_PROFILE_ZONE ("point.ride");
    using namespace pointing_detail;
    auto& p = m_point;
    auto& s = session ();
    const auto here = s.subject_position ();
    const speed_t speed = s.subject_speed_kmh ();
    p.pull.update (p.x, p.y, p.road.has_value (), dt);
    if (p.pull.dragging) {
      p.braking = false;
      pull_target (false);
    }
    const auto aim_at = [&] (position_t goal) {
      return gap (goal, here) > .05f * u::m
               ? -yaw_between (s.subject_heading (), direction_of (goal - here))
               : radians_t {};
    };
    if (p.road) {
      const auto ground = world_ground ();
      p.lead = p.road->follow (ground.generated.roads (),
                               ground.period (),
                               plan (here),
                               speed,
                               p.fast);
      if (p.lead) {
        if (p.search.pending ())
          p.search.cancel ();
        p.path.clear ();
        const auto& lane = *p.lead;
        const auto aim = at_height (lane.aim, y_of (here));
        const RideAim plan { .angle = aim_at (aim),
                             .range = lane.end,
                             .cruise = lane.cruise,
                             .stopping = true,
                             .road = true };
        p.blocked = speed < .42f * u::m / u::s ? p.blocked + dt : seconds_t {};
        // A collision or a jump far off the lane gives control back.
        if (lane.across > p.road->half_width + 7.f * u::m ||
            p.blocked > 2.8f * u::s)
          p.cancel_route ();
        else if (!p.steering.drive (input, plan, speed, dt)) {
          p.cancel_route ();
          p.braking = true;
        }
        return;
      }
    }
    const auto bend =
      std::clamp (speed * .32f * u::s, 1.3f * u::m, 3.2f * u::m);
    while (p.path.size () > 1 && gap (here, p.path.back ()) < bend) {
      p.path.pop_back ();
      p.best = far_cost;
    }
    if (p.path.empty ()) {
      if (p.pull.dragging || p.search.pending ()) {
        // No path to the moving target. Ease to a stop and try again
        // as the player sweeps the cursor back onto open ground.
        input.following_path = true;
        if (speed > 1.5f * u::m / u::s)
          input.drive = -.6f * control_signal[one];
      }
      return;
    }
    const auto distance = gap (here, p.path.back ());
    if (distance + .1f * u::m < p.best) {
      p.best = distance;
      p.stalled = {};
    } else if ((p.stalled += dt) > 2.5f * u::s) {
      p.cancel_route ();
      return;
    }
    // Give the rider a longer tether as the cursor moves farther away.
    // On release we brake into the last target, even on a long drag.
    const auto slack = smoothstep (1.2f, 19.f, meters_value (distance));
    const speed_t pace = (p.pull.dragging ? (p.fast ? 18.f : 14.f) * slack
                          : p.fast        ? 12.f
                                          : 7.4f) *
                         u::m / u::s;
    const auto last = p.path.size () == 1;
    const RideAim aim { .angle = aim_at (p.path.back ()),
                        .range = distance,
                        .cruise =
                          last ? pace : std::min (pace, 5.2f * u::m / u::s),
                        .stopping = last && !p.road && !p.pull.dragging };
    if (!p.steering.drive (input, aim, speed, dt)) {
      p.braking = !p.search.pending ();
      p.path.clear ();
      p.steering = {};
    }
  }

}
