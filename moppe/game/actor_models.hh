// One large assembly per model seen at the trailhead or on a flyover.
// Its bundle supplies all the smaller parts as well. This is a preload
// hint only. Newly exported parts work unchanged without an entry here.
#ifndef MOPPE_GAME_ACTOR_MODELS_HH
#define MOPPE_GAME_ACTOR_MODELS_HH

#include <moppe/game/bike_model.hh>
#include <moppe/game/boat_model.hh>
#include <moppe/game/chick_model.hh>
#include <moppe/game/cow_model.hh>
#include <moppe/game/crane_truck_model.hh>
#include <moppe/game/fire_truck_model.hh>
#include <moppe/game/garbage_truck_model.hh>
#include <moppe/game/harvester_model.hh>
#include <moppe/game/helicopter_model.hh>
#include <moppe/game/hen_model.hh>
#include <moppe/game/horse_model.hh>
#include <moppe/game/ice_cream_truck_model.hh>
#include <moppe/game/jeep_model.hh>
#include <moppe/game/jet_ski_model.hh>
#include <moppe/game/long_john_model.hh>
#include <moppe/game/monster_truck_model.hh>
#include <moppe/game/moose_model.hh>
#include <moppe/game/mountain_bike_model.hh>
#include <moppe/game/nasa_shuttle_model.hh>
#include <moppe/game/pickup_model.hh>
#include <moppe/game/pig_model.hh>
#include <moppe/game/plane_model.hh>
#include <moppe/game/police_car_model.hh>
#include <moppe/game/rally_car_model.hh>
#include <moppe/game/reindeer_model.hh>
#include <moppe/game/roe_deer_model.hh>
#include <moppe/game/rooster_model.hh>
#include <moppe/game/school_bus_model.hh>
#include <moppe/game/sheep_model.hh>
#include <moppe/game/snowmobile_model.hh>
#include <moppe/game/spaceship_model.hh>
#include <moppe/game/timber_truck_model.hh>
#include <moppe/game/tractor_model.hh>
#include <moppe/game/trailer_model.hh>
#include <moppe/shared/caddy_model.hh>

namespace moppe::game::model_mesh {
  inline constexpr Mesh actor_models[] {
    bike_model::front_wheel,   mountain_bike_model::wheel,
    long_john_model::frame,    jeep_model::body,
    helicopter_model::body,    tractor_model::body,
    trailer_model::body,       caddy_model::body,
    boat_model::hull,          jet_ski_model::hull,
    snowmobile_model::body,    fire_truck_model::body,
    pickup_model::body,        harvester_model::body,
    rally_car_model::body,     garbage_truck_model::body,
    timber_truck_model::body,  plane_model::body,
    monster_truck_model::body, ice_cream_truck_model::body,
    spaceship_model::body,     nasa_shuttle_model::body,
    police_car_model::body,    horse_model::head,
    cow_model::body,           sheep_model::body,
    reindeer_model::body,      moose_model::body,
    roe_deer_model::body,      pig_model::body,
    hen_model::body,           rooster_model::body,
    chick_model::head,         school_bus_model::body,
    crane_truck_model::body,
  };
}

#endif
