#include "person.hh"
#include "yard.hh"

#include <moppe/shared/place_ground.hh>
#include <moppe/shared/riga_walk.hh>

#include <algorithm>
#include <cmath>

namespace moppe::garden {
  namespace {
    using namespace game;
    using namespace mov;
    using u::m;
    const auto foot = displacement (0.f * m, .68f * m, 0.f * m);
    const auto head = displacement (0.f * m, 1.41f * m, 0.f * m);
    constexpr meters_t clearance = Character::radius + .074f * m;

    GroundContact sample (const Survey& site, plan_position_t p, bool loft) {
      if (loft)
        return { site.interior.loft->top, unit_direction (Vec3 (0, 1, 0)) };
      constexpr auto d = .04f * m;
      const auto dx = plan_displacement (d, 0.f * m);
      const auto dz = plan_displacement (0.f * m, d);
      auto floor = [&] (auto at) { return site.walking_level (at); };
      const auto n = displacement (floor (p - dx) - floor (p + dx),
                                   2 * d,
                                   floor (p - dz) - floor (p + dz));
      return { floor (p), direction_of (n) };
    }

    // Solid boxes and trunks are shared by the route sweeps and the
    // kinematic mover. Span the ground variation under a wall segment.
    SolidBox box (position_t centre,
                  direction_t along,
                  meters_t w,
                  meters_t h,
                  meters_t depth) {
      const auto x = direction_value (along);
      return {
        .center = centre,
        .x_axis = along,
        .z_axis = unit_direction (Vec3 (-x[2], 0, x[0])),
        .half_extents = spatial_extent_in_metres (
          .5f * Vec3 (meters_value (w), meters_value (h), meters_value (depth)))
      };
    }
  }

  Gardener::Gardener (const Survey& s)
      : m_site (s),
        m_ground (
          [this] (auto p) {
            if (m_stair)
              return y_of (m_stair->position);
            return m_upstairs ? m_site.interior.loft->top
                              : m_site.walking_level (p);
          },
          [this] (auto p) {
            if (m_stair)
              return GroundContact { tread (p),
                                     unit_direction (Vec3 (0, 1, 0)) };
            return sample (m_site, p, m_upstairs);
          }) {}

  void
  Gardener::load (plan_position_t at, degrees_t heading, const Plan& design) {
    cancel ();
    m_water = {};
    m_yard = {};
    m_delivery = {};
    m_plantings.clear ();
    plantings (design);
    m_stair.reset ();
    m_upstairs = false;
    m_doors.assign (m_site.interior.doors.size (), {});
    std::vector<Trunk> stems;
    for (const auto& t : m_site.trees)
      if (!m_site.source.kalna ||
          length (plan (t.foot) - m_site.parcel.gate ()) < 160.f * m)
        stems.push_back ({ t.foot,
                           unit_direction (Vec3 (0, 1, 0)),
                           t.height,
                           t.trunk_radius });
    if (!m_site.source.kalna || m_site.yard.water.installed ()) {
      // Navigation uses tall columns so the walker routes around shallow
      // boxes. A spray must instead clear their real rims. Share the
      // physical yard solids with the game, including the raised beds.
      m_spray_obstacles.set_trunks (stems, {});
      if (m_site.source.kalna) {
        game::RigaWalkways fittings;
        fittings.build ({ .kalna = m_site.yard },
                        { .ground =
                            [&] (plan_position_t p) {
                              return terrain::surface_elevation_point (
                                m_site.level (p));
                            } },
                        bed_solids (m_site),
                        { .platforms = m_site.places.contains ("slabs"),
                          .kitchen = m_site.places.contains ("kitchen") });
        m_spray_obstacles.append_boxes (fittings.boxes);
      }
      std::vector<SolidBox> objects;
      for (const auto& [axis, depth, bottom, top] : m_site.fittings) {
        auto centre = axis.a + (axis.b - axis.a) / 2;
        auto along =
          direction_of (at_height (axis.b, {}) - at_height (axis.a, {}));
        objects.push_back (box (at_height (centre, (bottom + top) / 2),
                                along,
                                length (axis.b - axis.a),
                                top - bottom,
                                depth));
      }
      m_spray_obstacles.append_boxes (objects);
    }
    m_obstacles.set_trunks (std::move (stems), {});
    m_parked.clear ();
    std::vector<SolidBox> walls;
    auto fence = [&] (plan_position_t a, plan_position_t b) {
      const auto centre = a + (b - a) * .5f;
      if ((m_site.source.kalna &&
           length (centre - m_site.parcel.gate ()) > 160.f * m) ||
          length (b - a) < .01f * m)
        return;
      const auto along = direction_of (at_height (b, {}) - at_height (a, {}));
      const auto change = !m_site.source.kalna
                            ? abs (m_site.level (b) - m_site.level (a))
                            : meters_t {};
      walls.push_back (box (m_site.on_ground (centre, 1.f * m),
                            along,
                            length (b - a),
                            3.2f * m + change,
                            .056f * m));
    };
    for (const auto& wall : m_site.walls)
      fence (wall.a, wall.b);
    for (auto edge : m_site.parcel.boundary ())
      fence (edge.a, edge.b);
    if (!m_site.source.kalna) {
      // The gate leads out onto the surrounding land. Stop the capsule a
      // metre before the model ends so the mover always has ground.
      const auto& grid = m_site.ground.back ();
      const auto a = grid.limit (grid.first, 1.f * m);
      const auto b =
        grid.limit (grid.point (grid.width - 1, grid.height - 1), 1.f * m);
      for (auto v : { plan_position (x_of (a), z_of (b)),
                      plan_position (x_of (b), z_of (a)) }) {
        fence (a, v);
        fence (v, b);
      }
    }
    for (const auto& item : m_site.interior.upstairs) {
      const auto& axis = item.axis;
      const auto dir =
        direction_of (at_height (axis.b, {}) - at_height (axis.a, {}));
      walls.push_back (box (
        at_height (item.footprint ().frame.at, (item.bottom + item.top) / 2),
        dir,
        length (axis.b - axis.a),
        item.top - item.bottom,
        item.depth));
    }
    m_obstacles.append_boxes (walls);
    update_doors ();
    if (m_site.yard.water.installed ()) {
      m_yard.doors[game::yard::tunnel] = { .open = true,
                                           .travel = 1.f * proportion[one] };
      game::yard::obstacles (m_obstacles, 2, m_site.yard, m_yard, {});
      game::yard::obstacles (m_spray_obstacles, 2, m_site.yard, m_yard, {});
    }
    proposals (design);
    m_obstacles.focus (m_site.on_ground (at));
    if (!free_at (at)) {
      // An existing plan can occupy the previous spawn point.
      bool found = false;
      for (int ring = 1; ring < 100 && !found; ++ring)
        for (int i = 0; i < 32; ++i) {
          const auto candidate =
            at + plan (along (spatial::bearing (i * 11.25f * u::deg),
                              ring * .22f * m));
          if (m_site.parcel.contains (candidate) && free_at (candidate)) {
            at = candidate;
            found = true;
            break;
          }
        }
      if (!found)
        throw std::runtime_error ("No clear starting point in the garden");
    }
    m_body.spawn (at_height (at, m_site.walking_level (at)),
                  spatial::bearing (heading));
    m_obstacles.focus (feet ());
  }

  void Gardener::parked (const std::array<game::SiteFrame, 3>& rides,
                         std::optional<Ride> active) {
    m_parked.clear ();
    std::vector<SolidBox> boxes;
    auto solid = [&] (Ride ride, meters_t w, meters_t depth) {
      if (active == ride)
        return;
      const auto& frame = rides[int (ride)];
      const spatial::Footprint area { frame.ground (), w, depth };
      m_parked.push_back (area.expanded (clearance));
      // Keep the walking exclusion, but don't put a static box around
      // a machine that already collides in the driver's physics world.
      if (active && *active != Ride::horse && ride != Ride::horse)
        return;
      const auto centre =
        frame.world (displacement (0.f * m, .9f * m, 0.f * m));
      boxes.push_back (box (centre, frame.across (), w, 2.4f * m, depth));
    };
    solid (Ride::car, 1.86f * m, 4.9f * m);
    solid (Ride::bike, .78f * m, 2.14f * m);
    solid (Ride::horse, .86f * m, 2.3f * m);
    // Replace only parking, independently of proposals and moving doors.
    m_obstacles.set_tile_boxes (4, boxes);
  }

  bool Gardener::step_off (plan_position_t at, degrees_t heading) {
    if (!free_at (at))
      return false;
    cancel ();
    m_body.spawn (at_height (at, m_site.walking_level (at)),
                  spatial::bearing (heading));
    m_obstacles.focus (feet ());
    return true;
  }

  void Gardener::proposals (const Plan& design) {
    // Moving a bed must not put down a held nozzle. Moving its tap must
    // retire the old hose nodes, controls and in-flight drops together.
    auto next = installation (m_site, design);
    if (!same_installation (next, m_supply)) {
      if (m_task)
        cancel ();
      m_supply = std::move (next);
      m_water = {};
      m_aim.reset ();
      m_before_use = {};
    }
    std::vector<SolidBox> boxes;
    std::vector<SolidBox> spray;
    m_solids.clear ();
    visit_obstacles (m_site, design, [&] (const Proposal& plant) {
      auto footprint = plant.footprint ();
      const auto w = footprint.width, d = footprint.depth;
      m_solids.push_back (footprint.expanded (clearance));
      if (m_supply.installed ())
        spray.push_back (box (m_site.on_ground (plant.at, plant.height / 2),
                              spatial::bearing (plant.angle + 90.f * u::deg),
                              w,
                              plant.height,
                              d));
      boxes.push_back (box (m_site.on_ground (plant.at, .9f * m),
                            spatial::bearing (plant.angle + 90.f * u::deg),
                            w,
                            2.4f * m,
                            d));
    });
    m_obstacles.set_tile_boxes (1, boxes);
    m_spray_obstacles.set_tile_boxes (1, spray);
  }

  bool Gardener::free_at (plan_position_t p) const {
    if ((m_site.source.kalna &&
         length (p - m_site.parcel.gate ()) > 110.f * m) ||
        m_site.ground.back ().limit (p, 1.f * m + clearance) != p)
      return false;
    if (m_upstairs) {
      if (!m_site.interior.loft->area.expanded (-clearance).contains (p))
        return false;
      return std::ranges::none_of (
        m_site.interior.upstairs, [&] (const auto& f) {
          return f.footprint ().expanded (clearance).contains (p);
        });
    }
    for (int i = 0; i < int (m_doors.size ()); ++i) {
      const auto& door = m_site.interior.doors[i];
      for (int j = 0; j < door.count; ++j) {
        const auto f = leaf (i, j);
        const Segment panel {
          plan (f.at), plan (moved (f.at, along (f.forward, door.width ())))
        };
        if (panel.touches (p, clearance))
          return false;
      }
    }
    // A mover sweep intentionally ignores initial overlaps. A picked
    // destination can be inside a solid, so reject it geometrically.
    auto occupied = [p] (const auto& b) { return b.contains (p); };
    return m_site.clear (p, clearance + .03f * m) &&
           std::ranges::none_of (m_solids, occupied) &&
           std::ranges::none_of (m_parked, occupied);
  }

  bool Gardener::clear (position_t a, position_t b, meters_t radius) const {
    if (m_site.ground.back ().limit (plan (b), 1.f * m) != plan (b))
      return false;
    const auto run = length (plan (a) - plan (b));
    if (abs (y_of (a) - y_of (b)) > .38f * m + run * .75f)
      return false;
    const auto delta = b - a;
    // Follow undulating ground on long shortcuts, including the road.
    if (run > 3.f * m) {
      auto mid = walking_point (plan (a) + plan (delta) / 2);
      return clear (a, mid, radius) && clear (mid, b, radius);
    }
    return m_obstacles.cast_mover (a, foot, head, radius, delta) >=
           1.f * proportion[one];
  }

  void Gardener::cancel () {
    m_fast = false;
    m_search.cancel ();
    m_route.clear ();
    m_sides.clear ();
    m_goal.reset ();
    m_plant.reset ();
    m_care.reset ();
    m_task.reset ();
    m_passage.reset ();
    m_climb = false;
    m_aim.reset ();
    m_sowing = false;
    m_attempts = 0;
    m_still = {};
    m_gesture = WalkerPose::pick_time;
  }

  bool Gardener::follow (position_t target) {
    m_goal = target;
    m_still = {};
    m_best_gap.reset ();
    m_route.clear ();
    const auto start = walking_point (plan (feet ()));
    if (clear (start, target, clearance)) {
      m_route.push_back (target);
      return true;
    }
    m_search.begin (start, target, clearance, .11f * m, .35f * m);
    return true;
  }

  bool Gardener::walk (plan_position_t at) {
    cancel ();
    if (m_stair || !within_hose (at) || !free_at (at) || m_water.gesture)
      return false;
    return follow (walking_point (at));
  }

  bool Gardener::hurry () {
    if (!m_goal || m_plant || m_task || m_passage || m_climb)
      return false;
    m_fast = true;
    return true;
  }

  bool Gardener::place (Proposal item, bool sowing) {
    cancel ();
    if (m_upstairs || m_stair || m_water.carrying () || m_water.gesture)
      return false;
    if (sowing ? item.kind != Kind::bed || !item.fits (m_site)
               : !item.on_clear_ground (m_site) || !free_at (item.at))
      return false;
    if (!approach_side (item, sowing))
      return false;
    m_sowing = sowing;
    m_plant = std::move (item);
    return true;
  }

  const CropBed* Gardener::planting (plan_position_t at) const {
    auto it = std::ranges::find (m_plantings, at, &Planting::at);
    return it == m_plantings.end () ? nullptr : &it->bed;
  }

  void Gardener::plantings (const Plan& design) {
    std::vector<Planting> next;
    for (const auto& p : design.items) {
      if (p.kind != Kind::bed || p.crop == Crop::soil)
        continue;
      CropBed bed { p.crop };
      if (auto old = planting (p.at); old && old->crop == p.crop)
        bed = *old;
      bed.mulch = p.mulch.thickness;
      next.push_back ({ p.at, bed });
    }
    m_plantings = std::move (next);
  }

  bool Gardener::tend (const Proposal& p, Care care) {
    auto bed = planting (p.at);
    if (!bed || bed->crop != p.crop || bed->care () != care ||
        care == Care::growing || !place (p, true))
      return false;
    m_care = care;
    return true;
  }

  bool Gardener::approach (const Proposal& item) {
    cancel ();
    return !m_upstairs && !m_stair && !m_water.gesture &&
           approach_side (item, true);
  }

  bool Gardener::approach_side (const Proposal& item, bool edge) {
    // Bring a hand to an accessible side of the footprint. A new tree
    // occupies its trunk, not the mature crown projected on the ground.
    for (int j = 0; j < 16; ++j) {
      const auto d = spatial::bearing (item.angle + j * 22.5f * u::deg);
      const auto a = radians_in (radians_t (j * 22.5f * u::deg));
      auto radius = .72f * m;
      if (!item.woody ())
        radius =
          .58f * m +
          .5f *
            std::min (item.width / std::max (.001f, std::abs (std::sin (a))),
                      item.depth / std::max (.001f, std::abs (std::cos (a))));
      const auto p = item.at + plan (along (d, radius));
      const auto reach = edge ? p - plan (along (d, .22f * m)) : item.at;
      if (within_hose (p) && m_site.parcel.contains (p) && free_at (p) &&
          clear (m_site.on_ground (p), m_site.on_ground (reach), .12f * m))
        m_sides.push_back (p);
    }
    return try_next_side ();
  }

  bool Gardener::try_next_side () {
    // The nearest free spot can be cut off by a wall. Try the remaining
    // spots one at a time with the same bounded search used for a click.
    if (m_sides.empty ())
      return false;
    const auto here = plan (feet ());
    const auto next = std::ranges::min_element (
      m_sides, {}, [here] (auto p) { return length (p - here); });
    const auto target = walking_point (*next);
    m_sides.erase (next);
    m_attempts = 0;
    return follow (target);
  }

  Arrival Gardener::advance (seconds_t dt, Steering input) {
    Arrival result;
    dt = std::min (dt, .16f * u::s);
    m_time += dt;
    for (auto& p : m_plantings)
      p.bed.grow (dt);
    while (dt > 0.f * u::s) {
      auto slice = std::min (dt, (1.f / 90.f) * u::s);
      step (slice, input, result);
      dt -= slice;
    }
    return result;
  }

  void Gardener::step (seconds_t dt, Steering input, Arrival& result) {
    bool changed = false;
    for (auto& door : m_doors)
      changed |= door.advance (dt);
    if (changed)
      update_doors ();
    // Once on the flight, finish on solid ground before accepting
    // steering again. The approach remains cancellable like any route.
    if (m_stair)
      return climb (dt);
    m_obstacles.focus (feet ());
    const auto here = plan (feet ());
    auto turn = [&] (direction_t dir) {
      const auto angle = -yaw_between (m_body.heading (), dir);
      constexpr auto rate = 5.2f * u::rad / u::s;
      const auto limit = rate * dt;
      m_body.turn_by (std::clamp (angle, -limit, limit));
      return angle;
    };
    float pace = 0;
    auto stop = [&] {
      result.blocked = true;
      cancel ();
    };
    if (m_water.gesture) {
      // Finish the hand motion without walking away from the fixture.
    } else if (input.forward || input.right) {
      cancel ();
      const auto heading = spatial::bearing (input.heading);
      const auto side = -spatial::left_of (heading);
      const auto intent = direction_value (heading) * float (input.forward) +
                          direction_value (side) * float (input.right);
      const auto angle = turn (unit_direction (normalized (intent)));
      pace = std::max (0.f, std::cos (radians_in (angle)));
    } else if (m_search.pending ()) {
      // Share the incremental search budget with rendering.
      for (int i = 0; i < 5; ++i) {
        auto path = m_search.advance (
          [&] (auto p) { return at_height (p, m_ground.height (p)); },
          [&] (auto a, auto b, auto r) { return clear (a, b, r); });
        if (path) {
          m_route = std::move (*path);
          if (m_route.empty () && !try_next_side ())
            stop ();
          break;
        }
      }
    } else if (!m_route.empty ()) {
      auto target = plan (m_route.back ());
      auto delta = target - here;
      auto gap = length (delta);
      if (gap < (m_route.size () > 1 ? .13f : .087f) * m) {
        m_route.pop_back ();
        m_still = {};
        m_best_gap.reset ();
        if (m_route.empty () && m_goal) {
          if (length (plan (*m_goal) - here) > .27f * m)
            follow (*m_goal);
          else {
            m_goal.reset ();
            m_sides.clear ();
          }
        }
      } else {
        const auto angle =
          turn (direction_of (at_height (target, {}) - at_height (here, {})));
        const bool run = (input.run || m_fast) && gap > 1.4f * m;
        const auto speed = run ? Walker::run_speed : Walker::walk_speed;
        input.run = run;
        pace =
          std::clamp (scalar_value (gap / (.175f * u::s * speed)), .12f, 1.f) *
          std::max (0.f, std::cos (radians_in (angle) * 1.4f));
        // A body sliding back and forth on a steep bank can gain a little
        // on every other tick while never advancing along its route.
        if (!m_best_gap || gap + .04f * m < *m_best_gap) {
          m_best_gap = gap;
          m_still = {};
        } else
          m_still += dt;
        if (m_still > 1.1f * u::s) {
          if (m_goal && m_attempts++ < 2)
            follow (*m_goal);
          else if (!try_next_side ())
            stop ();
        }
      }
    } else if (m_passage) {
      const auto& door = m_site.interior.doors[m_passage->door];
      const auto goal = at_height (plan (door.threshold ().at), y_of (feet ()));
      if (m_passage->started || length (plan (goal) - here) < .02f * m ||
          abs (turn (direction_of (goal - feet ()))) < .07f * u::rad)
        operate_door (result);
    } else if (m_climb) {
      m_climb = false;
      if (begin_stair ())
        return;
      stop ();
    } else if (m_task) {
      const auto goal = at_height (plan (m_task->target.at), y_of (feet ()));
      if (length (plan (goal) - here) < .02f * m ||
          abs (turn (direction_of (goal - feet ()))) < .07f * u::rad) {
        if (!operate (*m_task))
          stop ();
        m_task.reset ();
      }
    } else if (m_aim && m_water.armed ()) {
      if (length (plan (*m_aim) - here) > .06f * m)
        turn (
          direction_of (at_height (plan (*m_aim), y_of (feet ())) - feet ()));
    } else if (m_plant) {
      auto goal = at_height (m_plant->at, y_of (feet ()));
      auto angle = turn (direction_of (goal - feet ()));
      if (abs (angle) < .07f * u::rad && m_gesture >= WalkerPose::pick_time)
        m_gesture = {};
      if (m_gesture >= .39f * u::s && m_gesture < WalkerPose::pick_time) {
        if (m_care) {
          auto it = std::ranges::find (m_plantings, m_plant->at, &Planting::at);
          if (it != m_plantings.end () && it->bed.crop == m_plant->crop &&
              it->bed.tend (*m_care, m_time))
            result.tended = m_care;
          m_plant.reset ();
          m_care.reset ();
          m_sowing = false;
        } else {
          result.placed = std::exchange (m_plant, std::nullopt);
          result.sowing = std::exchange (m_sowing, false);
        }
      }
    }
    m_gesture = std::min (WalkerPose::pick_time, m_gesture + dt);
    m_body.set_walk (pace * control_signal[one]);
    m_body.set_run (input.run);
    game::irrigation::tether (m_body, m_water, m_supply);
    m_body.advance (dt, m_ground, {}, &m_obstacles);
  }

  WalkerPose Gardener::pose () const {
    if (m_stair)
      return *m_stair;
    auto snapshot = walker_pose (m_body);
    snapshot.pick_age = m_gesture;
    return snapshot;
  }
}
