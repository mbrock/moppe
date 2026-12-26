#pragma once

#include <moppe/game/game_session.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/spatial/geometry.hh>

namespace moppe::game::water_trailer {
  inline void notice (GameSession& s, std::string text) {
    auto& l = s.logic ();
    l.m_trailer_notice = std::move (text);
    l.m_trailer_until = l.m_total_time + 3. * si::second;
  }
  inline void stow (GameSession& s, Machine craft, bool bike) {
    auto& l = s.logic ();
    auto& rack = l.m_equip.water_cargo;
    if (craft == Machine::boat) {
      s.boat ().set_parked (true);
      s.boat ().set_enabled (false);
      rack.boat = true;
      l.m_boat_dispatched = true;
    } else {
      s.jet_ski ().set_parked (true);
      s.jet_ski ().set_enabled (false);
      rack.ski = true;
      rack.bike = bike;
      l.m_ski_dispatched = true;
    }
    l.m_trouble[static_cast<std::size_t> (craft)] = {};
  }
  inline bool busy (const GameLogicState& l, Machine m) {
    return (l.m_sling.hooked && l.m_sling.load == m) ||
           (l.m_haul.active && l.m_haul.machine == m);
  }
  // Leave direct visits to the original moorings available until the
  // player takes the pickup. Never recall a craft they already used.
  inline void collect (GameSession& s) {
    auto& l = s.logic ();
    if (!l.m_boat_dispatched && !l.m_jeep_in_pickup &&
        !busy (l, Machine::boat) && s.unlocked (Machine::boat))
      stow (s, Machine::boat, false);
    if (!l.m_ski_dispatched && !busy (l, Machine::jet_ski) &&
        s.unlocked (Machine::jet_ski))
      stow (s, Machine::jet_ski, false);
  }
  struct Berth {
    position_t at;
    direction_t facing;
  };
  inline std::optional<Berth> find_berth (const GameSession& s,
                                          const WorldGround& g,
                                          Machine craft,
                                          const MachineBody& carrier) {
    const auto back = -spatial::level_dir (carrier.forward);
    const auto side = spatial::left_of (back);
    const auto other =
      craft == Machine::boat ? Machine::jet_ski : Machine::boat;
    const auto& rack = s.logic ().m_equip.water_cargo;
    const auto depth = (craft == Machine::boat ? .95f : .65f) * u::m;
    // Prefer the slipway behind the hitch. Check the keel, bow and sides,
    // including the first few metres of the departure path.
    for (int r = 7; r <= 25; r += 2)
      for (int i = 0; i < 32; ++i) {
        const auto a = (i % 2 ? 1 : -1) * ((i + 1) / 2) * 11.25f * u::deg;
        const auto dir =
          unit_direction (direction_value (back) * libm::cos (a) +
                          direction_value (side) * libm::sin (a));
        const auto across = spatial::left_of (dir);
        const auto at = spatial::moved (carrier.position, dir, r * 1.f * u::m);
        const auto on = plan (at);
        if (g.water_depth (on) < depth || g.frozen_water (on))
          continue;
        if (!rack.carries (other) &&
            length (terrain::torus_offset (
              on, plan (s.machine_body (other).position), g.period ())) <
              5.f * u::m)
          continue;
        const auto level =
          terrain::surface_elevation_value (g.still_water (on)) * u::m;
        if (abs (level - y_of (carrier.position)) > 5.f * u::m)
          continue;
        bool open = true;
        for (int z : { -2, 0, 2, 5 })
          for (int x : { -1, 1 }) {
            const auto sample = plan (spatial::moved (
              at,
              along (dir, z * 1.f * u::m) + along (across, x * 1.f * u::m)));
            if (g.water_depth (sample) < depth || g.frozen_water (sample) ||
                abs (g.still_water (sample) - g.still_water (on)) > .5f * u::m)
              open = false;
          }
        if (!open)
          continue;
        const auto water = at_height (on, level);
        if (!g.trunks.gather (water, 2.6f * u::m).empty () ||
            !g.trunks.gather_boxes (water, 2.6f * u::m).empty ())
          continue;
        return Berth { water, dir };
      }
    return {};
  }
  inline bool toggle (GameSession& s, const WorldGround& g, Machine craft) {
    auto& l = s.logic ();
    const auto driving = driven_machine (l.m_doing);
    const bool bike = driving == Machine::bike;
    const bool boat = craft == Machine::boat;
    if ((!boat && craft != Machine::jet_ski) ||
        (!bike && driving != Machine::pickup) || (bike && boat) || l.m_on_moon)
      return false;
    auto& rack = l.m_equip.water_cargo;
    const auto carrier = s.machine_body (*driving);
    auto refuse = [&] (const char* reason) {
      notice (s, reason);
      return false;
    };
    if (!s.unlocked (craft))
      return refuse ("Earn two badges to use watercraft");
    if (carrier.velocity.magnitude () > .8f * u::m / u::s)
      return refuse ("Stop before using the trailer");
    if (busy (l, craft) || busy (l, *driving))
      return refuse ("Release the tow line first");
    if (boat && l.m_jeep_in_pickup)
      return refuse ("Unload the Jeep first");
    const auto near = [&] (Machine m, meters_t reach) {
      return (terrain::nearest_image (
                s.machine_body (m).position, carrier.position, g.period ()) -
              carrier.position)
               .magnitude () <= reach;
    };
    if (!boat && rack.ski && rack.bike != bike) {
      const auto from = bike ? Machine::pickup : Machine::bike;
      if (!near (from, 9.f * u::m))
        return refuse (bike
                         ? "Park beside the pickup to transfer the jet ski"
                         : "Park beside the motocross to transfer the jet ski");
      rack.bike = bike;
      notice (s, "Jet ski transferred");
      return true;
    }
    if (!rack.carries (craft)) {
      if ((boat ? l.m_boat_dispatched : l.m_ski_dispatched) &&
          !near (craft, 30.f * u::m))
        return refuse ("Move within 30 m of your watercraft");
      stow (s, craft, bike);
      notice (s,
              boat ? "Boat secured in pickup" : "Jet ski strapped to trailer");
      return true;
    }
    const auto berth = find_berth (s, g, craft, carrier);
    if (!berth)
      return refuse ("Find deep, unfrozen water within 25 m");
    if (boat) {
      s.boat ().set_enabled (true);
      s.boat ().place (berth->at, berth->facing, y_of (berth->at));
      rack.boat = false;
    } else {
      s.jet_ski ().set_enabled (true);
      s.jet_ski ().place (berth->at, berth->facing, y_of (berth->at));
      rack.ski = rack.bike = false;
    }
    notice (s,
            boat ? "Boat launched! Select Boat to drive"
                 : "Jet ski launched! Select Jet Ski to ride");
    return true;
  }
}
