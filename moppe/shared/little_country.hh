#pragma once

#include <moppe/shared/camera_reading.hh>

#include <algorithm>
#include <array>
#include <cstdint>

namespace moppe::render {
  class DrawList;
  class Renderer;
}
namespace moppe::game {
  struct SandPlay;
  struct KalnaSite;
}

namespace moppe::game::country {
  constexpr auto mm = .001f * u::m;
  constexpr auto pump = .108f * u::s;
  constexpr auto axle = 20.5f * mm;
  constexpr auto pitch = 40 * mm;
  constexpr int last = 35;
  constexpr auto radius = 755 * mm;
  constexpr auto start = 1.21f * u::rad;
  constexpr auto floor = 92 * mm;
  constexpr auto road = 180 * mm;
  constexpr auto finish = 34 * pitch;
  constexpr int castle = 18;
  constexpr int dock = 12;
  constexpr int bank = 23;
  constexpr auto lip = (bank - 1.5f) * pitch;
  constexpr auto kick = 14 * mm;
  enum Crossing : std::uint8_t { gorge, mountain, keep, bridge, ferry, garden };
  enum Control {
    reverse,
    ride_on,
    jump,
    swing_left,
    swing_right,
    scoop,
    signal,
    tap,
    swap,
    replay,
    view,
    retry,
    leave
  };

  // A strip of packed sand follows the teeth of the real Kalna linkage.
  // One byte per cross section, in mm above the bottom of the cut. The
  // operator sends the entire strip so a missed pour never needs replay.
  struct Course {
    std::array<std::uint8_t, last + 1> bed {};
    std::uint8_t crossing = gorge, planks = 0, round = 0;
    meters_t bucket = 9 * pitch;
    bool loaded = true, hose = false, lifting = false;
    seconds_t stroke {}, celebration {};
    meters_t water = floor;
  };
  struct Bike {
    meters_t x = pitch, y = road;
    radians_t tilt {};
    bool waiting = false, aboard = false, done = false;
  };
  struct Postcard {
    bool active = false, driving = false, yielding = false;
    Course course;
    Bike bike;
  };
  struct Play : Postcard {
    std::array<Bike, 3> friends {};
    int count = 0;
    bool visitor = false, wide = false;
    bool back = false, go = false, left = false, right = false;
    speed_t speed {}, rise {};
    proportion_t impact {};
    bool held = false, sprung = false;
    seconds_t buffer {}, preload {}, air {}, landed = 1.f * u::s;
    meters_t launch = road, follow = road;
    seconds_t age {}, rescue {}, remainder {};
    meters_t checkpoint = pitch;
  };

  inline bool on_planks (const Play& p) {
    return p.course.planks && p.bike.x >= (dock + .5f) * pitch &&
           p.bike.x <= (dock + p.course.planks + .5f) * pitch;
  }

  inline bool springboard (const Course& c) {
    return c.crossing == bridge && c.planks == bank - dock - 2;
  }

  inline radians_t angle (meters_t x) {
    return start - scalar_value (x / radius) * u::rad;
  }
  inline int station (meters_t x) {
    return std::clamp (int (scalar_value (x / pitch) + .5f), 0, last);
  }
  void enter (SandPlay&);
  void lay (Play&, int crossing);
  bool available (const Play&, int button);
  void action (Play&, int button, bool down);
  void step (SandPlay&, seconds_t);
  meters_t height (const Course&, meters_t);
  // The two contact patches rotate with the axles. A single tyre can
  // still support the bike even with nothing under the crank.
  inline meters_t support (const Course& c, meters_t x, radians_t tilt) {
    const auto reach = axle * libm::cos (tilt);
    const auto lift = axle * libm::sin (tilt);
    return std::max (height (c, x - reach) + lift,
                     height (c, x + reach) - lift);
  }
  inline meters_t chassis (const Course& c, const Bike& b) {
    return b.aboard ? b.y : std::max (b.y, support (c, b.x, b.tilt));
  }
  FrameCameraReading camera (const Play&, const KalnaSite&, aspect_ratio_t);
  void draw (render::DrawList&, const Play&, bool casting, render::Renderer*);
}
