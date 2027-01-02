#pragma once

#include <moppe/gfx/math.hh>
#include <moppe/shared/camera_reading.hh>
#include <moppe/shared/little_country.hh>
#include <moppe/shared/site_frame.hh>

#include <array>
#include <cstdint>
#include <functional>
#include <string_view>
#include <vector>

namespace moppe::mov {
  class TrunkField;
}

namespace moppe::render {
  class DrawList;
}

namespace moppe::game {
  struct AvatarSkeleton;
  struct KalnaSite;
  struct Soundscape;
  struct Sound;

  enum class SandTool : std::uint8_t { none, spoon, bucket };
  enum class SandLever : std::uint8_t {
    left,
    right,
    raise,
    lower,
    scoop,
    dump
  };
  enum class DigStroke : std::uint8_t {
    idle,
    approach,
    lower,
    curl,
    lift,
    swing,
    tip,
    recover
  };

  // The foot cross stays put. The seat swivels about its centre while
  // two handles drive the long arm and the short bucket rocker.
  struct SandDigger {
    bool riding = false;
    radians_t yaw = .482f * u::rad;
    radians_t bearing = yaw;
    radians_t boom = -.14f * u::rad;
    radians_t curl {};
    radians_t lift = boom;
    radians_t cut = yaw;
    radians_t start = yaw;
    std::array<bool, 6> levers {};
    DigStroke stroke = DigStroke::idle;
    bool dump = false, dragged = false;
    seconds_t elapsed {}, held {}, idle {};
    cubic_meters_t load {};
    cubic_meters_t tipped {};
  };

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

  struct SandCastle {
    // One good catch from the first cut (about 0.7 litres).
    static constexpr auto mould = .0006f * u::m * u::m * u::m;
    std::uint8_t towers = 0;
    seconds_t trip {};
    seconds_t cheer {};
    plan_position_t dock {};
  };

  // One operator moves the sand. The catcher chooses where the pail
  // waits and when to take it across to the castle.
  struct SandCrew {
    bool paired = false, catching = false, passing = false;
    bool watching = false;
    radians_t aim = -.36f * u::rad;
    std::uint8_t deliveries = 0;
    bool left = false, right = false;
  };

  struct SandPlay {
    bool active = false;
    SandDigger digger;
    // The survey has a shallow patch worn into grass instead of a box.
    bool natural = false;
    std::vector<meters_t> turf;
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
    country::Play country;
    SandDigger parked;
    SandCastle castle;
    SandCrew crew;
  };

  namespace sand {
    RigaFrame frame (const KalnaSite&);
    // Publish once on load and when this state changes. An automatic stroke
    // can finish after dismount, changing the final position of the boom.
    enum class ObstacleState { playing, finishing, parked };
    ObstacleState obstacle_state (const SandPlay&);
    void obstacles (mov::TrunkField&,
                    std::uint64_t key,
                    const KalnaSite&,
                    const SandPlay&);
    FrameCameraReading
    camera (const KalnaSite&, aspect_ratio_t aspect, bool catching = false);
    void survey (SandPlay&,
                 const KalnaSite&,
                 const std::function<meters_t (plan_position_t)>& ground);
    meters_t height (const SandPlay&, const KalnaSite&, plan_position_t);
    FrameCameraReading
    digger_camera (const SandPlay&, const KalnaSite&, aspect_ratio_t aspect);
    RigaFrame seat (const SandPlay&, const KalnaSite&);
    // Pose in the world's axes relative to seat().at.
    AvatarSkeleton rider (const SandPlay&, const KalnaSite&);
    void mount (SandPlay&);
    void build_tower (SandPlay&);
    inline bool fill_pail (const SandPlay& p) {
      return !p.natural && !p.crew.paired && p.castle.towers < 3 &&
             abs (p.digger.bearing - p.digger.cut) < .12f * u::rad;
    }
    void drive (SandPlay&, SandLever, bool down);
    void aim (SandPlay&, position_t point, const KalnaSite&);
    void listen (Soundscape&, const SandPlay&, Sound source);
    inline constexpr cubic_meters_t shovel = .00162f * u::m * u::m * u::m;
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
               plan_extent_t period,
               bool casting = false,
               render::Renderer* renderer = nullptr);

    // Drive the same pointer and button events as a person in the close view.
    void demo (SandPlay&, seconds_t elapsed, points_t width, points_t height);
  }
}
