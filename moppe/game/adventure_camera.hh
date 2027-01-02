#ifndef MOPPE_GAME_ADVENTURE_CAMERA_HH
#define MOPPE_GAME_ADVENTURE_CAMERA_HH

#include <moppe/gfx/math.hh>

#include <memory>
#include <optional>

namespace moppe::game {
  inline constexpr auto max_orbit_zoom = 2.4f * scale_factor[one];

  struct WorldGround;
  struct Outlook {
    proportion_t room {};
    proportion_t vista {};
  };
  Outlook outlook (const WorldGround&, position_t feet, direction_t way);

  // Point play sends intent before the step. The camera reads the actor
  // after the step, so neither a route nor an input event has to outlive it.
  struct AdventureIntent {
    // Final ground pin, not the next turn of the route.
    std::optional<position_t> destination;
    // Pan is a one-step delta. Zoom is the requested setting; the
    // frame's distance already includes the rig's smoothed zoom.
    plan_displacement_t pan {};
    scale_factor_t zoom = 1.f * scale_factor[one];
    aspect_ratio_t aspect = 1.6f * aspect_ratio[one];
    degrees_t field_of_view = 64.f * u::deg;
    bool looking = false;
    bool framing = false;
    bool busy = false;
    bool vista = false;
    proportion_t reveal {};
    std::optional<Outlook> landscape;
    plan_displacement_t course {};
    bool cinematic = false;
  };

  struct AdventureFrame {
    position_t pivot {};
    velocity_t velocity {};
    direction_t ahead = unit_direction (Vec3 (0, 0, 1));
    plan_extent_t period = plan_extent (meters_t {}, meters_t {});
    meters_t distance {};
    radians_t elevation {};
    bool walking = true;
  };

  // A virtual pivot for the existing boom. Collision, rooms, look
  // controls, speed reach and camera cuts still belong to that rig.
  struct AdventureView {
    position_t pivot {};
    velocity_t velocity {};
    scale_factor_t width = 1.f * scale_factor[one];
    degrees_t lower {};
    radians_t sweep {};
  };

  class AdventureCamera {
  public:
    AdventureCamera ();
    ~AdventureCamera ();
    void reset ();
    AdventureView update (const AdventureFrame& actor,
                          const AdventureIntent& intent,
                          seconds_t dt);

  private:
    struct Rules;
    std::unique_ptr<Rules> m_rules;
  };
}

#endif
