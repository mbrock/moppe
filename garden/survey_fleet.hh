#pragma once

#include "ride_render.hh"

#include <moppe/game/input_frame.hh>
#include <moppe/mov/car.hh>
#include <moppe/mov/rig_world.hh>
#include <moppe/mov/vehicle.hh>

namespace moppe::garden {
  struct Survey;
  const mov::CarRig& estate_rig ();

  // Both machines stay in the same solver, even when the driver changes.
  class SurveyFleet {
  public:
    SurveyFleet (const Survey&,
                 const mov::TrunkField&,
                 game::SiteFrame car,
                 game::SiteFrame bike);
    void mount (std::optional<Ride> ride);
    void advance (seconds_t dt, const game::InputFrame& input);
    const mov::Car& car () const {
      return m_car;
    }
    const mov::Vehicle& bike () const {
      return m_bike;
    }

  private:
    mov::PhysicsWorld m_world;
    mov::Car m_car;
    mov::Vehicle m_bike;
    std::optional<Ride> m_active;
    bool m_boost = false;
  };
}
