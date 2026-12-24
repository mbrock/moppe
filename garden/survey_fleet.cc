#include "survey_fleet.hh"
#include "survey.hh"

#include <moppe/game/machine_controls.hh>
#include <moppe/mov/box3d_vec.hh>

namespace moppe::garden {
  namespace {
    mov::SampledGround ground (const Survey& site) {
      return { .25f * u::m, [&site] (plan_position_t at) {
                return site.walking_level (at);
              } };
    }

    position_t axle_midpoint (const Survey& site, game::SiteFrame start) {
      const auto at = plan (start.at);
      const auto offset =
        plan (along (start.forward, mov::trail90_rig.half_wheelbase));
      const auto high = std::max (site.walking_level (at + offset),
                                  site.walking_level (at - offset));
      return at_height (at, high + mov::RigidBike::ride_height);
    }
  }

  const mov::CarRig& estate_rig () {
    // Only the geometry differs from Moppe's road car.
    static const auto estate = [] {
      auto rig = mov::police_car_rig;
      rig.wheel_radius = .345f * u::m;
      rig.axle = 1.46f * u::m;
      rig.front_track = rig.rear_track = .8f * u::m;
      rig.boxes[0] = { spatial_extent_in_metres (Vec3 (.93f, .335f, 2.45f)),
                       displacement (Vec3 (0, .19f, 0)) };
      return rig;
    }();
    return estate;
  }

  SurveyFleet::SurveyFleet (const Survey& site,
                            const mov::TrunkField& field,
                            game::SiteFrame car,
                            game::SiteFrame bike)
      : m_car (ground (site), estate_rig (), field, car.at, car.forward),
        m_bike (
          ground (site), field, axle_midpoint (site, bike), bike.forward) {
    m_car.join (m_world.id (), int (game::Machine::police_car));
    m_bike.join (m_world.id (), int (game::Machine::bike));
    mount ({});
    advance (.5f * u::s, {});
  }

  void SurveyFleet::mount (std::optional<Ride> ride) {
    m_active = ride;
    game::drive (m_car, {});
    game::drive (m_bike, game::Machine::bike, {}, false);
    m_boost = false;
    m_car.set_parked (ride != Ride::car);
    m_bike.set_parked (ride != Ride::bike);
  }

  void SurveyFleet::advance (seconds_t dt, const game::InputFrame& input) {
    const game::Controls controls { .turn = input.turn,
                                    .go = input.drive,
                                    .boost = input.boost,
                                    .skid = input.run,
                                    .wheelie = input.lean_back };
    const bool boost = controls.boost > .1f * proportion[one];
    if (m_active == Ride::bike)
      game::drive (m_bike, game::Machine::bike, controls, boost && !m_boost);
    if (m_active == Ride::car)
      game::drive (m_car, controls);
    m_boost = boost;
    mov::in_substeps (dt, [&] (seconds_t h) {
      m_bike.prepare (h);
      m_car.prepare (h, -10000.f * u::m);
      m_world.step (h);
      m_bike.finish (h);
      m_car.finish (h);
    });
  }
}
