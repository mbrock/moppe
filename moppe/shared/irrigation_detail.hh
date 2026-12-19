#pragma once

#include <moppe/gfx/signal.hh>
#include <moppe/shared/irrigation.hh>
#include <moppe/spatial/geometry.hh>

#include <cmath>

namespace moppe::game::irrigation::detail {
  constexpr auto m = u::m;
  constexpr auto full = 1.f * proportion[one];
  constexpr auto litre = .001f * m * m * m;
  constexpr auto rinse = 1.5f * litre;
  constexpr auto packet = .0125f * u::s;
  constexpr auto dry_time = 84.f * u::s;
  constexpr auto fade_time = .34f * u::s;
  constexpr auto lever = .095f * m;
  constexpr auto nozzle_length = .273f * m;
  constexpr auto coil_radius = .26f * m;
  constexpr auto tube_radius = .011f * m;
  constexpr auto lip = .067f * m;
  constexpr auto blade = .127f * m;

  using spatial::moved;

  inline displacement_t delta (position_t a, position_t b) {
    return quantity_cast<isq::displacement> (a - b);
  }

  inline position_t height (position_t p, meters_t h) {
    return at_height (plan (p), h);
  }

  inline position_t offset (RigaFrame f, meters_t x, meters_t y, meters_t z) {
    return f.world (displacement (x, y, z));
  }

  inline position_t at (const Drop& d, seconds_t age) {
    const auto t = seconds_value (age);
    const auto v = velocity_value (d.velocity);
    return moved (d.from,
                  displacement (v * t) -
                    displacement ({}, .5f * standard_gravity * age * age, {}));
  }

  inline seconds_t duration (Action a) {
    switch (a) {
    case Action::supply_on:
    case Action::supply_off:
      return 1.45f * u::s;
    case Action::raise_lid:
    case Action::lower_lid:
    case Action::drain:
    case Action::plug:
    case Action::put_down:
    case Action::pick_up:
      return 1.13f * u::s;
    case Action::wash:
      return 2.45f * u::s;
    default:
      return .87f * u::s;
    }
  }

  inline proportion_t wave (std::uint32_t serial) {
    auto x = serial * 2654435761u;
    x = (x ^ (x >> 16)) * 0x7feb352du;
    x = (x ^ (x >> 15)) * 0x846ca68bu;
    return (((x ^ (x >> 16)) & 65535u) / 65535.f) * proportion[one];
  }

  // About one packet in six breaks free of the column. The physics
  // and painter agree on which one even after earlier drops land.
  inline bool mist (std::uint32_t serial) {
    return wave (serial + 19873u) < .166f * full;
  }

  inline meters_t surface (const Irrigation& p, const Waterworks& w) {
    const auto floor = Waterworks::basin_height - .013f * m;
    const auto fill = scalar_value (p.water_in_tub / Irrigation::capacity);
    return y_of (w.basin.at) - floor + (floor - lip) * fill;
  }

  inline position_t drain_outlet (const Waterworks& w) {
    return offset (w.basin, .174f * m, -.179f * m, .282f * m);
  }

  inline position_t mouth (const Irrigation& p) {
    return moved (p.grip.at, along (p.aim, nozzle_length));
  }

  inline position_t tail (const Irrigation& p) {
    return offset (p.grip, {}, -.14f * m, -.052f * m);
  }

  inline position_t coupling (const WaterTap& tap) {
    return moved (tap.spout, displacement ({}, -.08f * m, {}));
  }

  // The hose drops from a coupling to a small reserve of loops lying
  // on the ground. As the last loop straightens the supply end lifts.
  inline proportion_t unwound (const Irrigation& p, const Waterworks& w) {
    const auto left = w.service.hose_length - p.paid_out;
    return smoothstep (-4.f, -.3f, -meters_value (left)) * full;
  }

  inline position_t anchor (const Irrigation& p, const Waterworks& w) {
    const auto on_ground = offset (p.coil, .245f * m, {}, {});
    const auto outlet = coupling (w.taps ()[*p.fitting]);
    return moved (on_ground,
                  delta (outlet, on_ground) *
                    unwound (p, w).numerical_value_in (one));
  }
}
