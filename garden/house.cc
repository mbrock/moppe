#include "house.hh"
#include "person.hh"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace moppe::garden {
  using u::m;
  std::optional<meters_t> hit_box (const game::SiteFrame& f,
                                   position_t eye,
                                   direction_t ray,
                                   meters_t half_width,
                                   meters_t back,
                                   meters_t front,
                                   meters_t height) {
    const auto p = f.local (eye, {});
    const auto dx = dot (direction_value (ray), direction_value (f.across ()));
    const auto dz = dot (direction_value (ray), direction_value (f.forward));
    auto near = .025f * m;
    auto far = 32.f * m;
    auto slab = [&] (meters_t a, float step, meters_t lo, meters_t hi) {
      if (std::abs (step) < 1e-5f)
        return a >= lo && a <= hi;
      const auto first = (lo - a) / step, last = (hi - a) / step;
      near = std::max (near, std::min (first, last));
      far = std::min (far, std::max (first, last));
      return near <= far;
    };
    if (!slab (x_of (p), dx, -half_width, half_width) ||
        !slab (z_of (p), dz, back, front) ||
        !slab (y_of (p), direction_value (ray)[1], {}, height))
      return {};
    return near;
  }
  namespace {
    // Leave room to tap a narrow end-on panel.
    std::optional<meters_t> hit_panel (const game::SiteFrame& f,
                                       const Doorway& door,
                                       position_t eye,
                                       direction_t ray) {
      return hit_box (f,
                      eye,
                      ray,
                      .121f * m,
                      -.094f * m,
                      door.width () + .094f * m,
                      door.height);
    }
  }

  position_t Gardener::walking_point (plan_position_t p) const {
    return at_height (p, m_ground.height (p));
  }

  bool Gardener::indoors () const {
    const auto& home = m_site.interior;
    return m_upstairs || (home.floor && game::indoor::contains (
                                          room_for (*home.floor), {}, feet ()));
  }

  bool Gardener::cutaway () const {
    if (indoors ())
      return true;
    for (int i = 0; i < int (m_doors.size ()); ++i)
      if (m_doors[i].open &&
          m_site.interior.doors[i].sill.touches (plan (feet ()), 1.7f * m))
        return true;
    return false;
  }

  game::SiteFrame Gardener::leaf (int i, int j) const {
    const auto& door = m_site.interior.doors.at (i);
    return m_doors.at (i).swing (door.hinge (j), j ? -door.turn : door.turn);
  }

  void Gardener::update_doors () {
    std::vector<mov::SolidBox> barriers;
    for (int i = 0; i < int (m_doors.size ()); ++i) {
      const auto& door = m_site.interior.doors[i];
      for (int j = 0; j < door.count; ++j) {
        const auto f = leaf (i, j);
        barriers.push_back ({ .center = f.world (displacement (
                                {}, door.height / 2, door.width () / 2)),
                              .x_axis = f.across (),
                              .z_axis = f.forward,
                              .half_extents = spatial_extent_in_metres (
                                Vec3 (.032f,
                                      meters_value (door.height) / 2,
                                      meters_value (door.width ()) / 2)) });
      }
    }
    m_obstacles.set_tile_boxes (3, barriers);
    m_spray_obstacles.set_tile_boxes (3, barriers);
  }

  std::optional<int> Gardener::door_hit (position_t eye,
                                         direction_t ray) const {
    if (m_upstairs)
      return {};
    std::optional<int> best;
    auto distance = 32.f * m;
    for (int i = 0; i < int (m_doors.size ()); ++i) {
      const auto& door = m_site.interior.doors[i];
      const auto& floor = m_site.interior.floor;
      if (floor && !floor->area.contains (plan (eye)) && !cutaway ()) {
        // Reject the back of a building, even through a matching front window.
        const auto frame = door.threshold ();
        auto step = plan (along (frame.forward, .56f * m));
        if (z_of (frame.local (eye, {})) < meters_t {})
          step = -step;
        if (floor->area.contains (plan (frame.at) + step))
          continue;
      }
      for (int j = 0; j < door.count; ++j)
        if (auto t = hit_panel (leaf (i, j), door, eye, ray);
            t && *t < distance) {
          distance = *t;
          best = i;
        }
    }
    return best;
  }

  bool Gardener::enter (int i, bool through) {
    if (m_upstairs || i < 0 || i >= int (m_doors.size ()) || m_water.gesture ||
        m_doors[i].moving ())
      return false;
    const auto& door = m_site.interior.doors[i];
    const auto frame = door.threshold ();
    const auto here = frame.local (feet (), {});
    auto side = z_of (here) < meters_t {} ? -1 : 1;
    // From across the site the gardener can be on the indoor side of
    // a distant threshold while still standing outdoors.
    if (const auto& floor = m_site.interior.floor) {
      const auto step = plan (along (frame.forward, .56f * m));
      const bool positive = floor->area.contains (plan (frame.at) + step);
      if (positive != floor->area.contains (plan (frame.at) - step))
        side = positive == indoors () ? 1 : -1;
    }
    const auto opens = door.turn < radians_t {} ? -1 : 1;
    const auto stand = std::max (1.36f * m, door.width () + .52f * m);
    const auto near = side * (side == opens ? stand : .86f * m);
    const auto far = -side * (side == opens ? .89f * m : stand);
    const auto dest = plan (frame.world (displacement ({}, {}, far)));
    const auto approach = plan (frame.world (displacement ({}, {}, near)));
    if (through && (m_water.carrying () || !free_at (dest)))
      return false;
    if (!walk (approach))
      return false;
    m_passage = Passage { i, through, through || !m_doors[i].open, dest };
    return true;
  }

  void Gardener::operate_door (Arrival& result) {
    auto& pass = *m_passage;
    const auto& door = m_site.interior.doors[pass.door];
    auto& state = m_doors[pass.door];
    if (!pass.started) {
      for (int j = 0; j < door.count; ++j)
        if (game::yard::in_swing (door.hinge (j),
                                  door.width (),
                                  j ? -door.turn : door.turn,
                                  feet (),
                                  .34f * m,
                                  {})) {
          cancel ();
          result.blocked = true;
          return;
        }
      state.open = pass.opening;
      pass.started = true;
    }
    if (!state.moving ()) {
      const auto task = *m_passage;
      m_passage.reset ();
      if (task.through && !walk (task.beyond))
        result.blocked = true;
    }
  }

  bool Gardener::stair_hit (position_t eye, direction_t ray) const {
    const auto& home = m_site.interior;
    if (!home.stairs || !cutaway ())
      return false;
    const auto& flight = home.stairs->flight;
    const auto dy = direction_value (ray)[1];
    if (std::abs (dy) < .001f)
      return false;
    const auto level = m_upstairs ? flight.top : flight.bottom + .55f * m;
    const auto t = (level - y_of (eye)) / dy;
    return t > meters_t {} && t < 24.f * m &&
           flight.contains (plan (moved (eye, along (ray, t))));
  }

  bool Gardener::stairs () {
    const auto& flight = m_site.interior.stairs;
    if (!flight || m_water.carrying () ||
        !walk (m_upstairs ? flight->top : flight->bottom))
      return false;
    m_climb = true;
    return true;
  }

  namespace {
    // The survey stores an oriented run and the two landing points.
    // On a return stair the landings are side by side. Keep the walker
    // on the correct side of the handrail and turn over the last treads.
    struct StairPath {
      const Stairs& stair;
      spatial::Footprint run = stair.flight.footprint ();
      plan_displacement_t a = run.frame.local (stair.bottom);
      plan_displacement_t b = run.frame.local (stair.top);
      int sign = z_of (a) < meters_t {} ? 1 : -1;
      bool turn = sign * z_of (b) < meters_t {};
      meters_t rise = stair.flight.top - stair.flight.bottom;
      int count =
        2 * std::clamp (
              int (std::lround (scalar_value (rise / (.36f * m)))), 2, 20);

      position_t at (proportion_t phase) const {
        const auto t = phase.numerical_value_in (one);
        const auto half = run.depth / 2;
        const auto middle = (x_of (a) + x_of (b)) / 2;
        const auto corner = (x_of (a) - x_of (b)) / 2;
        // Allow one pace to enter and one to step off the staircase.
        const auto f = std::clamp ((t - .12f) / .76f, 0.f, 1.f);
        auto x = x_of (a) + (x_of (b) - x_of (a)) * f;
        auto z = half * (2 * f - 1);
        auto y = f;
        if (turn) {
          const auto arc = std::clamp ((f - .42f) / .16f, 0.f, 1.f) *
                           std::numbers::pi_v<float>;
          x = middle + corner * std::cos (arc);
          const auto leg = std::min (f, 1.f - f);
          z = half * (std::min (leg / .42f, 1.f) * 1.77f - 1.f +
                      .15f * std::sin (arc));
          const auto climbed = std::min (.5f, leg / .88f);
          y = f < .5f ? climbed : 1.f - climbed;
        }
        if (t < .12f)
          z += (z_of (a) * sign + half) * (1.f - t / .12f);
        if (t > .88f)
          z += (z_of (b) * sign - (turn ? -half : half)) * ((t - .88f) / .12f);
        return at_height (run.frame.world (x, z * sign),
                          stair.flight.bottom + rise * y);
      }
    };
  }

  bool Gardener::show_loft () const {
    if (!m_stair)
      return m_upstairs;
    const auto& box = m_site.interior.stairs->flight;
    return y_of (feet ()) > (box.bottom + box.top) / 2;
  }

  bool Gardener::begin_stair () {
    const auto& stairs = *m_site.interior.stairs;
    m_upstairs = !m_upstairs;
    const bool clear = free_at (m_upstairs ? stairs.top : stairs.bottom);
    m_upstairs = !m_upstairs;
    if (!clear)
      return false;
    m_stair_time = {};
    m_stair = walker_pose (m_body);
    return true;
  }

  meters_t Gardener::tread (plan_position_t p) const {
    const StairPath path { *m_site.interior.stairs };
    const auto local = path.run.frame.local (p);
    const auto along = std::clamp (
      .5f + path.sign * scalar_value (z_of (local) / path.run.depth), 0.f, 1.f);
    auto level = std::ceil (path.count * along);
    if (path.turn) {
      level = std::ceil (path.count / 2 * along);
      const auto x = x_of (local);
      if (abs (x - x_of (path.b)) < abs (x - x_of (path.a)))
        level = path.count - std::max (0.f, level - 1);
    }
    return path.stair.flight.bottom + (path.rise / path.count) * level;
  }

  void Gardener::climb (seconds_t dt) {
    const StairPath path { *m_site.interior.stairs };
    const auto duration = (path.count + 4) * .23f * u::s;
    m_stair_time = std::min (duration, m_stair_time + dt);
    auto& pose = *m_stair;
    const auto progress = scalar_value (m_stair_time / duration);
    const auto sample = [&] (float t) {
      return path.at (std::clamp (m_upstairs ? 1.f - t : t, 0.f, 1.f) *
                      proportion[one]);
    };
    pose.position = sample (progress);
    const auto before = sample (progress - .025f);
    const auto after = sample (progress + .025f);
    const auto delta =
      at_height (plan (after), {}) - at_height (plan (before), {});
    if (delta.magnitude () > .001f * m)
      pose.heading = direction_of (delta);
    pose.stride_phase =
      std::fmod (progress * (path.count + 4) * .5f, 1.f) * proportion[one];
    pose.stride_speed = delta.magnitude () / (.05f * duration);
    pose.look_aside = {};
    if (m_stair_time == duration) {
      m_body.spawn (pose.position, pose.heading);
      m_stair.reset ();
      m_upstairs = !m_upstairs;
      m_obstacles.focus (feet ());
    }
  }
}
