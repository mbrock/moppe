#include "person.hh"

#include <algorithm>
#include <cmath>

namespace moppe::garden {
  namespace {
    namespace hose = game::irrigation;
    namespace doors = game::yard;
    using Act = hose::Action;
    using u::m;
    constexpr auto full = 1.f * proportion[one];

    Station fixture (hose::Control c) {
      switch (c.action) {
      case Act::raise_lid:
      case Act::lower_lid:
      case Act::supply_on:
      case Act::supply_off:
        return Station::street;
      case Act::stow:
      case Act::take_coil:
        return Station::store;
      case Act::put_down:
      case Act::pick_up:
        return Station::nozzle;
      case Act::wash:
      case Act::drain:
      case Act::plug:
        return Station::kitchen;
      default:
        return c.tap == 2   ? Station::kitchen
               : c.tap == 1 ? Station::bench
                            : Station::beds;
      }
    }
  }

  std::string_view name (Station station) {
    switch (station) {
    case Station::street:
      return "Street main";
    case Station::store:
      return "Container";
    case Station::beds:
      return "Hammock beds";
    case Station::bench:
      return "Workbench";
    case Station::kitchen:
      return "Outdoor kitchen";
    case Station::nozzle:
      return "Garden hose";
    }
    return {};
  }

  int Chore::id () const {
    // IDs stay valid when another tap opens or a new action appears
    // between pointer down and pointer up.
    if (door)
      return opening ? 101 : 102;
    return int (target.control.id ());
  }

  std::string_view Chore::label () const {
    if (door)
      return opening ? "Open the doors" : "Close the doors";
    return hose::label (target.control,
                        station == Station::kitchen ? game::yard_service.sink
                                                    : std::nullopt);
  }

  void Watering::record (plan_position_t p, cubic_meters_t v, const Bed* bed) {
    const auto index = [] (meters_t x) {
      return int (std::floor (scalar_value (x / spacing)));
    };
    landed += v;
    ground[{ index (x_of (p)), index (z_of (p)) }] += v;
    if (!bed)
      return;
    in_beds += v;
    const auto key = plan (bed->soil);
    for (auto& [at, amount] : beds) {
      if (length (at - key) < .001f * m) {
        amount += v;
        return;
      }
    }
    beds.emplace_back (key, v);
  }

  cubic_meters_t Watering::on (const Bed& bed) const {
    for (auto& [at, volume] : beds)
      if (length (at - plan (bed.soil)) < .001f * m)
        return volume;
    return {};
  }

  plan_position_t Watering::centre (Cell k) {
    return plan_position ((k.first + .5f) * spacing,
                          (k.second + .5f) * spacing);
  }

  bool Gardener::door_moving () const {
    const auto& d = m_yard.doors[doors::store];
    return d.open ? d.travel < full : d.travel > proportion_t {};
  }

  bool Gardener::accessible () const {
    return m_yard.doors[doors::store].open && !door_moving ();
  }

  bool Gardener::at_store () const {
    if (!m_yard.doors[doors::store].open)
      return false;
    const auto inside =
      doors::room (m_site.yard, doors::store).local (feet (), {});
    return abs (x_of (inside)) < 4.7f * m && abs (z_of (inside)) < 1.91f * m;
  }

  bool Gardener::within_hose (plan_position_t p) const {
    if (!m_water.armed ())
      return true;
    const auto& tap = m_site.yard.water.taps ()[*m_water.fitting];
    return length (p - plan (tap.spout)) <= m_site.yard.water.service.reach ();
  }

  std::vector<Chore> Gardener::tasks () const {
    std::vector<Chore> result;
    const auto& k = m_site.yard;
    if (!k.water.installed () || m_water.gesture)
      return result;
    if (!door_moving ()) {
      const auto door = doors::threshold (k, doors::store);
      auto latch = door.world (displacement ({}, 1.04f * m, .052f * m));
      auto stand = door.world (displacement ({}, {}, 1.58f * m));
      result.push_back ({ Station::store,
                          { {}, latch, stand, .68f * m },
                          true,
                          !accessible () });
    }
    for (auto t : hose::targets (m_water, k.water, accessible ()))
      result.push_back ({ fixture (t.control), t });
    if (m_water.carrying ())
      result.push_back (
        { Station::nozzle, { { Act::put_down }, feet (), feet (), {} } });
    return result;
  }

  std::optional<Chore> Gardener::nearby () const {
    if (!m_site.yard.water.installed () || m_water.gesture || m_task)
      return {};
    auto control =
      hose::offer (m_water, m_site.yard.water, feet (), {}, accessible ());
    auto actions = tasks ();
    if (control && control->action != Act::put_down)
      for (const auto& t : actions)
        if (!t.door && t.target.control == *control)
          return t;
    for (const auto& t : actions)
      if (t.door && length (plan (feet ()) - plan (t.target.at)) < 2.2f * m)
        return t;
    return {};
  }

  bool Gardener::use (int id) {
    // A task is always walked to and checked at the fixture. The plan
    // and 3D views use the same list, and neither can act at a distance.
    for (const auto& t : tasks ()) {
      if (t.id () != id)
        continue;
      if (!t.door && t.target.control.action == Act::put_down)
        return put_down ();
      cancel ();
      const auto stand = plan (t.target.stand);
      if (!within_hose (stand))
        return false;
      std::optional<plan_position_t> approach;
      // Try the designed stance first. Allow a short adjustment along the
      // operator's side when a board or plant projects into that stance.
      for (int ring = 0; ring <= 4 && !approach; ++ring) {
        for (int i = 0; i < (ring ? 12 : 1); ++i) {
          const auto a = i * (3.14159265f / 6);
          const auto d = ring * .088f * m;
          auto at =
            stand + plan_displacement (d * std::cos (a), d * std::sin (a));
          if (free_at (at) && within_hose (at) &&
              (t.door || length (at - plan (t.target.at)) < 1.105f * m)) {
            approach = at;
            break;
          }
        }
      }
      if (!approach)
        return false;
      m_task = t;
      if (length (plan (feet ()) - *approach) > .095f * m)
        follow (m_site.on_ground (*approach));
      return true;
    }
    return false;
  }

  bool Gardener::put_down () {
    if (!m_water.carrying () || m_water.gesture)
      return false;
    cancel ();
    m_before_use = tasks ();
    return hose::perform (
      m_water, m_site.yard.water, { Act::put_down }, feet ());
  }

  bool Gardener::operate (const Chore& t) {
    m_before_use = tasks ();
    if (!t.door)
      return hose::perform (m_water,
                            m_site.yard.water,
                            t.target.control,
                            feet (),
                            {},
                            accessible ());
    auto& d = m_yard.doors[doors::store];
    if (door_moving () || d.open == t.opening ||
        length (plan (feet ()) - plan (t.target.stand)) > .52f * m ||
        !doors::clear (m_site.yard, m_yard, doors::store, feet (), {}))
      return false;
    d.open = t.opening;
    return true;
  }

  void Gardener::flow (seconds_t dt,
                       const hose::Input& input,
                       const Shade& world,
                       const Shade& proposed) {
    const auto& k = m_site.yard;
    if (!k.water.installed ())
      return;
    dt = std::clamp (dt, seconds_t {}, .16f * u::s);
    if (door_moving ()) {
      auto& d = m_yard.doors[doors::store];
      const auto change = scalar_value (dt / (.82f * u::s)) * full;
      d.travel = d.open ? std::min (full, d.travel + change)
                        : std::max (proportion_t {}, d.travel - change);
      doors::obstacles (m_obstacles, 2, k, m_yard, {});
      doors::obstacles (m_spray_obstacles, 2, k, m_yard, {});
    }
    m_aim = input.spray ? input.aim : std::nullopt;
    m_spray_obstacles.focus (feet ());
    auto soil = [&] (plan_position_t p) {
      return proposed.soil (p, world.soil (p, m_ground.height (p)));
    };
    auto wet = [&] (position_t p, cubic_meters_t volume) {
      const auto at = plan (p);
      auto bed = proposed.bed_at (at);
      m_delivery.record (at, volume, bed ? bed : world.bed_at (at));
    };
    hose::step (m_water,
                k.water,
                feet (),
                m_body.heading (),
                input,
                dt,
                soil,
                wet,
                {},
                &m_spray_obstacles);
  }
}
