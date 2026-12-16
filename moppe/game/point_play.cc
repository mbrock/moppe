#include <moppe/game/affordances.hh>
#include <moppe/game/game.hh>

#include <queue>

namespace moppe::game {
  namespace pointing_detail {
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
        if (abs (y_of (next) - y_of (a)) >
              gap (next, a) * grade_limit.numerical_value_in (one) +
                .05f * u::m ||
            (ground.water_depth (p) > ford && !ground.frozen_water (p)) ||
            ground.trunks.cast_mover (a, low, high, radius, next - a) <
              1.f * proportion[one])
          return false;
        a = next;
      }
      return true;
    }

    // Bounded local A*. Store the next bend last so the follower can pop
    // it. Pull the route taut with the same sweep used to admit edges.
    std::vector<position_t> route (const WorldGround& ground,
                                   position_t start,
                                   position_t goal,
                                   meters_t radius,
                                   meters_t reach) {
      constexpr int half = 80, width = 2 * half + 1;
      constexpr auto cell = .8f * u::m;
      constexpr int budget = 1800;
      const auto origin = ground.on_ground (plan (start));
      const auto end = ground.on_ground (plan (goal));
      if (gap (origin, end) <= reach || clear (ground, origin, end, radius))
        return { end };
      struct Node {
        meters_t cost = far_cost;
        int parent = -1;
        bool closed = false;
      };
      std::vector<Node> nodes (width * width);
      using Entry = std::pair<meters_t, int>;
      std::priority_queue<Entry, std::vector<Entry>, std::greater<>> open;
      const auto point = [&] (int id) {
        return ground.on_ground (
          plan (origin) + plan_displacement ((id % width - half) * cell,
                                             (id / width - half) * cell));
      };
      const int root = half * width + half;
      nodes[root].cost = meters_t {};
      open.emplace (meters_t {}, root);
      for (int steps = 0; steps < budget && !open.empty ();) {
        const int id = open.top ().second;
        open.pop ();
        if (nodes[id].closed)
          continue;
        ++steps;
        nodes[id].closed = true;
        const auto at = point (id);
        const auto remaining = gap (at, end);
        if (remaining <= reach ||
            (remaining <= cell && clear (ground, at, end, radius))) {
          std::vector<position_t> path { remaining <= reach ? at : end };
          int prev = id;
          for (int j = nodes[id].parent; j >= 0; j = nodes[j].parent) {
            if (!clear (ground, point (j), path.back (), radius))
              path.push_back (point (prev));
            prev = j;
          }
          return path;
        }
        if (id % width == 0 || id % width == width - 1 || id < width ||
            id >= width * (width - 1))
          continue;
        for (int dz = -1; dz <= 1; ++dz)
          for (int dx = -1; dx <= 1; ++dx) {
            const int j = id + dx + dz * width;
            auto& next = nodes[j];
            if (next.closed)
              continue;
            const auto to = point (j);
            const auto cost = nodes[id].cost + gap (at, to);
            if (cost >= next.cost || !clear (ground, at, to, radius))
              continue;
            next.cost = cost;
            next.parent = id;
            open.emplace (cost + gap (to, end), j);
          }
      }
      return {};
    }

    struct Lens {
      const FrameCamera& camera;
      points_t cx, cy, focal;
      direction_t right, up, ahead;
      Lens (const FrameCamera& c, render::Renderer& r)
          : camera (c), cx (.5f * r.width_pts () * u::pt),
            cy (.5f * r.height_pts () * u::pt),
            focal (cy / std::tan (.5f *
                                  c.field_of_view.numerical_value_in (u::rad))),
            right (unit_direction (
              Vec3 (c.view.at (0, 0), c.view.at (1, 0), c.view.at (2, 0)))),
            up (unit_direction (
              Vec3 (c.view.at (0, 1), c.view.at (1, 1), c.view.at (2, 1)))),
            ahead (c.frame_forward) {}

      direction_t ray (points_t x, points_t y) const {
        return unit_direction (normalized (
          direction_value (ahead) +
          direction_value (right) * scalar_value ((x - cx) / focal) +
          direction_value (up) * scalar_value ((cy - y) / focal)));
      }
      std::optional<std::pair<points_t, points_t>>
      project (position_t at) const {
        const auto d = position_value (at) - position_value (camera.position);
        const auto z = dot (d, direction_value (ahead));
        if (z <= .1f)
          return {};
        return std::pair { cx + focal * (dot (d, direction_value (right)) / z),
                           cy - focal * (dot (d, direction_value (up)) / z) };
      }
    };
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
           !m_rescue_cutscene.active () && !m_air_mail &&
           !m_way_back.active () && !m_heads_up.map.open () &&
           !m_heads_up.wheel.open () && !m_customizer.open () &&
           !m_heads_up.multiplayer_open && !m_phone.open () &&
           !m_terminal.open () && !m_studio.camera_active ();
  }

  std::optional<MoppeGame::PointTarget> MoppeGame::point_target () const {
    using namespace pointing_detail;
    if (!m_point.view)
      return {};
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
    if (logic ().m_doing != Doing::on_foot ())
      return hit;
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
    for_each_machine (
      session ().fleet (), [&] (Machine m, const Drivable auto& body) {
        if (m == Machine::jeep && logic ().m_jeep_in_pickup)
          return;
        const auto& kind = machine_kind (m);
        const PointTarget door { body.point (kind.reach_from),
                                 WheelAction (m) };
        offer (door, 1.f * u::m);
        for (const auto& bumper : kind.bumpers)
          offer (door, bumper.radius, body.point (bumper.centre));
      });
    for (auto i : m_mushrooms.within (eye, horizon))
      if (mushroom_edible (m_mushrooms.site (i).kind))
        offer ({ offset (m_mushrooms.base_near (i, eye),
                         displacement (Vec3 (0, .14f, 0))),
                 WheelAction::mushroom,
                 i },
               .27f * u::m);
    for (std::uint32_t i = 0;
         i < m_places.nests.size () && i < logic ().m_nests.size ();
         ++i)
      if (logic ().m_nests[i].eggs)
        offer ({ m_places.nests[i].at, WheelAction::egg, i }, .33f * u::m);
    return hit;
  }

  void MoppeGame::point_click () {
    auto& p = m_point;
    // A second tap changes the pace, even if the moving camera now
    // puts a different part of the world under the pointer.
    constexpr auto double_time = .42f * u::s;
    constexpr auto slop = 16.f * u::pt;
    if (!p.path.empty () && !p.target->action &&
        p.age - p.last_click <= double_time &&
        hypot (p.x - p.last_x, p.y - p.last_y) <= slop) {
      p.fast = true;
      p.last_click = p.age;
      return;
    }
    auto hit = point_target ();
    if (!hit)
      return;
    p.target = hit;
    p.path.clear ();
    p.fast = false;
    if (hit->action) {
      m_live_input.clear ();
      m_heads_up.wheel.offer (*hit->action);
      return;
    }
    p.last_click = p.age;
    p.last_x = p.x;
    p.last_y = p.y;
    point_route ();
  }

  void MoppeGame::point_route () {
    auto& p = m_point;
    p.mode = logic ().m_doing;
    const bool foot = p.mode == Doing::on_foot ();
    const auto radius = foot                              ? .43f * u::m
                        : p.mode.machine == Machine::bike ? .94f * u::m
                                                          : 1.55f * u::m;
    const auto action = p.target->action;
    const auto reach = !action                                ? .24f * u::m
                       : action->kind == WheelAction::vehicle ? 1.5f * u::m
                                                              : .65f * u::m;
    p.path = pointing_detail::route (world_ground (),
                                     session ().subject_position (),
                                     p.target->at,
                                     radius,
                                     reach);
    p.best = pointing_detail::far_cost;
    p.stalled = {};
  }

  // Pick a real patch with a clear approach and a clearing beyond it.
  // Only the starting positions are staged. Every cue goes through the
  // same screen coordinates, wheel hit test and route planner as play.
  void MoppeGame::stage_point_reel () {
    using namespace pointing_detail;
    const auto ground = world_ground ();
    auto& s = session ();
    auto caps = m_mushrooms.within (m_spawn_position, 180.f * u::m);
    std::sort (caps.begin (), caps.end (), [&] (auto a, auto b) {
      return gap (m_spawn_position,
                  m_mushrooms.base_near (a, m_spawn_position)) <
             gap (m_spawn_position,
                  m_mushrooms.base_near (b, m_spawn_position));
    });
    for (auto i : caps) {
      if (!mushroom_edible (m_mushrooms.site (i).kind))
        continue;
      const auto cap = m_mushrooms.base_near (i, m_spawn_position);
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
        s.walker ().spawn (start, way);
        s.orbit = way;
        auto& bike = s.bike ();
        bike.reset (position_value (
          ground.on_ground (plan (park), WorldGround::bike_spawn_height)));
        bike.set_heading (direction_value (way));
        bike.set_parked (true);
        bike.update (.9f * u::s);
        s.settle_camera (surface ());
        return;
      }
    }
    throw std::runtime_error (
      "No clearing near an edible mushroom for point reel");
  }

  void MoppeGame::point_reel (seconds_t dt) {
    using namespace pointing_detail;
    auto& p = m_point;
    if (!p.view)
      return;
    const Lens lens (*p.view, *m_renderer);
    const auto& bike = session ().bike ();
    const auto layout = ActionWheel::layout (2 * lens.cx, 2 * lens.cy);
    constexpr seconds_t cues[] = { 1.f * u::s,    2.8f * u::s,  3.8f * u::s,
                                   7.2f * u::s,   7.38f * u::s, 8.8f * u::s,
                                   9.9f * u::s,   13.f * u::s,  15.5f * u::s,
                                   15.68f * u::s, 18.f * u::s,  18.18f * u::s };
    if (p.cue >= int (std::size (cues)))
      return;
    auto x = lens.cx, y = lens.cy;
    if (p.cue == 2 || p.cue == 6) {
      x -= .72f * layout.radius;
    } else if (p.cue == 4 || p.cue == 9 || p.cue == 11) {
      // Keep the mouse still between taps while the camera travels.
      x = p.x;
      y = p.y;
    } else {
      auto at = p.cue == 0   ? offset (p.start, (p.cap - p.start) * .42f)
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
    if (left > .85f * u::s)
      return;
    const auto blend =
      smoothing_alpha (10.f / u::s, dt).numerical_value_in (one);
    pointer_move (p.x + (x - p.x) * blend, p.y + (y - p.y) * blend, {}, {});
    if (left <= seconds_t {}) {
      pointer_move (x, y, {}, {});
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

  void MoppeGame::follow_point (InputFrame& input,
                                seconds_t dt,
                                const Surroundings& around) {
    using namespace pointing_detail;
    auto& p = m_point;
    p.age += dt;
    if (p.reel)
      point_reel (dt);
    if (p.reel && p.age > 19.f * u::s && p.age < 22.f * u::s)
      input.look_yaw = -.42f * u::rad / u::s * dt;
    auto& s = session ();
    const bool foot = logic ().m_doing == Doing::on_foot ();
    const auto here = s.subject_position ();
    const auto heading = s.subject_heading ();
    const bool manual = input.turn != control_signal_t {} ||
                        input.drive != control_signal_t {} ||
                        input.toggle_mount || input.use;
    if (manual || !pointing () || p.mode != logic ().m_doing)
      p.path.clear ();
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
    const auto action = p.target->action;
    const auto goal = last && action ? p.target->at : p.path.back ();
    const auto toward = goal - here;
    const auto angle = gap (goal, here) > .01f * u::m
                         ? -yaw_between (heading, direction_of (toward))
                         : radians_t {};
    if (foot) {
      constexpr auto turn_rate = 4.6f * u::rad / u::s;
      const radians_t limit = turn_rate * dt;
      s.walker ().turn_by (std::clamp (angle, -limit, limit));
      if (last && action && gap (goal, here) < 5.f * u::m) {
        using V = Affordance::Verb;
        for (const auto& a : affordances (s, surface (), &around)) {
          if ((action->kind == WheelAction::vehicle && a.verb == V::take &&
               a.machine == action->machine) ||
              (action->kind == WheelAction::mushroom && a.verb == V::pick &&
               a.object == p.target->object) ||
              (action->kind == WheelAction::egg && a.verb == V::take_egg &&
               a.object == p.target->object)) {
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
      return;
    }
    constexpr auto bend = 1.25f * u::m;
    constexpr auto stop = 1.f * u::m;
    if (!last && dist <= bend) {
      p.path.pop_back ();
      p.best = far_cost;
      return;
    }
    const speed_t speed = s.subject_speed_kmh ();
    constexpr auto cruise = 5.f * u::m / u::s;
    constexpr auto fast = 9.f * u::m / u::s;
    constexpr auto corner = 2.6f * u::m / u::s;
    constexpr auto braking = 3.f * u::m / u::s / u::s;
    const speed_t approach =
      sqrt (2.f * braking * std::max (meters_t {}, dist - stop));
    const auto target =
      std::min (abs (angle) > .42f * u::rad ? corner
                : p.fast                    ? fast
                                            : cruise,
                last ? approach : std::max (corner, approach));
    // Below the bike's braking threshold S selects reverse instead.
    constexpr auto rolling = 1.5f * u::m / u::s;
    if (last && dist <= stop && speed < rolling) {
      p.path.clear ();
      return;
    }
    input.following_path = true;
    input.turn = std::clamp (1.9f * radians_value (angle), -1.f, 1.f) *
                 control_signal[one];
    input.drive = std::clamp (speed_value (target - speed) * .65f, -1.f, 1.f) *
                  control_signal[one];
  }

  void MoppeGame::draw_pointer (render::Renderer& r,
                                const FrameCamera& camera) {
    using namespace pointing_detail;
    auto& p = m_point;
    if (!pointing () && !(p.reel && m_heads_up.wheel.open ()))
      return;
    const Lens lens (camera, r);
    const auto hit =
      pointing () && p.hovering && !p.orbiting && !m_heads_up.using_gamepad
        ? point_target ()
        : std::nullopt;
    auto& dl = m_heads_up.dl;
    dl.clear ();
    render::DrawState state;
    state.blend = true;
    state.depth_test = state.depth_write = state.cull = false;
    dl.state (state);
    dl.lit (false);
    dl.fogged (false);
    // Project each arc separately: a ring on a hillside tilts with it.
    const auto ground = world_ground ();
    const auto ring = [&] (position_t at, meters_t radius, bool gold) {
      constexpr int sides = 40;
      auto prev = lens.project (at);
      for (int i = 0; i <= sides; ++i) {
        const auto a = 6.2831853f * i / sides;
        const auto pt = plan (at) + plan_displacement (radius * std::cos (a),
                                                       radius * std::sin (a));
        const auto next = lens.project (ground.on_ground (pt));
        if (prev && next && i && i % 10) {
          const auto line = [&] (points_t width) {
            dl.line (points_value (prev->first),
                     points_value (prev->second),
                     points_value (next->first),
                     points_value (next->second),
                     points_value (width));
          };
          dl.color (.04f, .12f, .14f, .6f);
          line (4.f * u::pt);
          dl.color (1.f, gold ? .74f : .99f, gold ? .19f : .9f, 1.f);
          line (2.f * u::pt);
        }
        prev = next;
      }
    };
    if (!p.path.empty ()) {
      ring (p.path.front (), p.fast ? .64f * u::m : .46f * u::m, true);
      constexpr auto pulse = .38f * u::s;
      const auto age = p.age - p.last_click;
      if (age < pulse)
        ring (p.path.front (), .2f * u::m + age * (2.8f * u::m / u::s), true);
    }
    if (hit) {
      ring (
        hit->at, hit->action ? .55f * u::m : .32f * u::m, bool (hit->action));
      if (hit->action) {
        render::TextStyle style;
        style.size = 17.f;
        style.red = 1.f;
        style.green = .86f;
        style.blue = .46f;
        m_heads_up.text.clear ();
        m_heads_up.hud.draw_shaded (m_heads_up.text,
                                    p.x + 14.f * u::pt,
                                    p.y - 15.f * u::pt,
                                    hit->action->name (),
                                    style);
        r.draw_hud_text (m_heads_up.text);
      }
    }
    if (p.reel || (hit && hit->action)) {
      const auto x = points_value (p.x), y = points_value (p.y);
      dl.color (.06f, .12f, .14f, 1.f);
      dl.line (x - 6, y, x + 6, y, 6);
      dl.line (x, y - 6, x, y + 6, 6);
      dl.color (1.f, .8f, .25f, 1.f);
      dl.line (x - 6, y, x + 6, y, 3);
      dl.line (x, y - 6, x, y + 6, 3);
    }
    r.draw_hud (dl);
  }
}
