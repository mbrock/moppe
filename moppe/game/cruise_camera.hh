#ifndef MOPPE_GAME_CRUISE_CAMERA_HH
#define MOPPE_GAME_CRUISE_CAMERA_HH

#include <moppe/gfx/math.hh>

#include <memory>

namespace moppe::game {
  struct RoadLead;
  struct RoadRide;
  struct WorldGround;

  // Both route pointers are borrowed for this update only. All arbitration
  // is over values, so replacing a route cannot leave a dangling camera.
  struct CruiseFrame {
    position_t at {};
    direction_t heading = unit_direction (Vec3 (0, 0, 1));
    speed_t speed {};
    scale_factor_t zoom = 1.f * scale_factor[one];
    const RoadRide* road = nullptr;
    const RoadLead* lead = nullptr;
    bool enabled = false;
    bool manual = false;
    bool busy = false;
    control_signal_t turn {};
  };

  // Offsets on the existing damped chase rig. A zero view is the ordinary
  // road camera. Yaw has the same sign as yaw_between.
  struct CruiseView {
    radians_t yaw {};
    degrees_t lower {};
    proportion_t reveal {};
  };

  class CruiseCamera {
  public:
    CruiseCamera ();
    ~CruiseCamera ();
    CruiseCamera (CruiseCamera&&) noexcept;
    CruiseCamera& operator= (CruiseCamera&&) noexcept;

    CruiseView update (const WorldGround&, const CruiseFrame&, seconds_t dt);

  private:
    struct Rules;
    std::unique_ptr<Rules> m_rules;
  };
}

#endif
