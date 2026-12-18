#pragma once

#include <moppe/gfx/math.hh>

#include <cstdint>
#include <string_view>
#include <vector>

namespace moppe::render {
  class DrawList;
}

namespace moppe::game {
  struct FrameCameraReading;
  struct KalnaSite;
  struct RigaFrame;

  enum class SandTool : std::uint8_t { none, spoon, bucket };

  // Positions, elevations and velocities here are local to the timber box.
  // The spoon turns about its bowl, the pail about the centre of its base.
  struct SandUtensil {
    plan_position_t at {};
    meters_t height {};
    radians_t tip {};
    cubic_meters_t load {};
    speed_t fall {};
  };

  struct SandGrains {
    plan_position_t at;
    meters_t height;
    speed_t vx, vy, vz;
    cubic_meters_t volume;
    bool from_spoon;
  };

  struct SandPlay {
    bool active = false;
    SandUtensil spoon { plan_position (-.39f, -.06f), .18f * u::m };
    SandUtensil bucket { plan_position (.43f, -.16f), .125f * u::m };
    // Empty until the first visit. The ground and everything in the pail
    // survive leaving the tray and coming back.
    std::vector<meters_t> depth;
    std::vector<SandGrains> falling;
    std::uint32_t serial = 0;
    seconds_t settling {};
    SandTool held = SandTool::none;
    bool primary = false;
    bool secondary = false;
    bool lifted = false;
    bool releasing = false;
    meters_t lift {};
    seconds_t still {};
    plan_position_t cursor {};
    plan_position_t target {};
    plan_displacement_t grip {};
    bool has_cursor = false;
    aspect_ratio_t aspect = 1.6f * aspect_ratio[one];
    seconds_t demo_time {};
  };

  namespace sand {
    RigaFrame frame (const KalnaSite&);
    FrameCameraReading camera (const KalnaSite&, aspect_ratio_t aspect);
    void begin (SandPlay&);
    void end (SandPlay&);
    void pointer (
      SandPlay&, points_t x, points_t y, points_t width, points_t height);
    void button (SandPlay&, bool primary, bool down);
    using WheelTravel = quantity<wheel_travel[one], float>;
    void scroll (SandPlay&, WheelTravel ticks);
    void step (SandPlay&, seconds_t dt);
    std::string_view hint (const SandPlay&);
    void draw (render::DrawList&,
               const SandPlay&,
               const KalnaSite&,
               plan_extent_t period);

    // Drive the same pointer and button events as a person in the close view.
    void demo (SandPlay&, seconds_t elapsed, points_t width, points_t height);
  }
}
