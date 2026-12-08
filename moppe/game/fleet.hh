#ifndef MOPPE_GAME_FLEET_HH
#define MOPPE_GAME_FLEET_HH

#include <moppe/game/rescue.hh>
#include <moppe/mov/boat.hh>
#include <moppe/mov/car.hh>
#include <moppe/mov/helicopter.hh>
#include <moppe/mov/jet_ski.hh>
#include <moppe/mov/tractor.hh>
#include <moppe/mov/vehicle.hh>

#include <concepts>
#include <utility>

namespace moppe::game {
  // Every machine a player has, one of each kind, in the order the
  // session steps them; Machine names them. The list is written here
  // once and worn three ways: the bodies themselves (Fleet), what a
  // checkpoint keeps of them (FleetState), and what a frame shows of
  // them.
  template <template <class> class Of>
  struct FleetOf {
    Of<mov::Vehicle> bike;
    Of<mov::Vehicle> mountain_bike;
    Of<mov::Vehicle> long_john;
    Of<mov::Car> jeep;
    Of<mov::Helicopter> helicopter;
    Of<mov::Tractor> tractor;
    Of<mov::Car> caddy;
    Of<mov::Boat> boat;
    Of<mov::JetSki> jet_ski;
    Of<mov::Car> snowmobile;
    Of<mov::Car> fire_truck;
    Of<mov::Car> pickup;
    Of<mov::Car> harvester;
    Of<mov::Car> rally_car;
    Of<mov::Car> garbage_truck;
    Of<mov::Car> timber_truck;
    Of<mov::Helicopter> x_wing;
    Of<mov::Helicopter> plane;
    Of<mov::Car> monster_truck;
    Of<mov::Car> ice_cream_truck;
    Of<mov::Helicopter> ufo;
    Of<mov::Helicopter> spaceship;
    Of<mov::Helicopter> nasa_shuttle;
    Of<mov::Car> police_car;
  };

  // What every machine answers to, whatever it rolls, floats, or flies
  // on: where it is and how it lies, how fast it goes and how heavy it
  // is, a blow, being left parked, the trunks it may meet, and its
  // state for a checkpoint.
  template <class B>
  concept Drivable = requires (B& b,
                               const B& c,
                               position_t at,
                               displacement_t local,
                               plan_displacement_t offset,
                               impulse_t blow,
                               bool yes,
                               const mov::TrunkField* trunks) {
    { c.position () } -> std::same_as<position_t>;
    { c.forward () } -> std::same_as<direction_t>;
    { c.up () } -> std::same_as<direction_t>;
    { c.velocity () } -> std::same_as<velocity_t>;
    { c.point (local) } -> std::same_as<position_t>;
    { c.mass () } -> std::convertible_to<kilograms_t>;
    b.push (at, blow);
    b.shift (offset);
    b.set_parked (yes);
    b.set_trunks (trunks);
    b.restore (c.state ());
  };
  static_assert (Drivable<mov::Vehicle>);
  static_assert (Drivable<mov::Car>);
  static_assert (Drivable<mov::Helicopter>);
  static_assert (Drivable<mov::Tractor>);
  static_assert (Drivable<mov::Boat>);
  static_assert (Drivable<mov::JetSki>);

  template <class T>
  using Itself = T;
  template <class T>
  using StateOf = typename T::State;

  using Fleet = FleetOf<Itself>;
  using FleetState = FleetOf<StateOf>;

  // Calls fn (machine, member) with the fleet's member for `machine`:
  // the one switch on Machine.
  template <class Fleetish, class F>
  decltype (auto) visit (Fleetish& fleet, Machine machine, F&& fn) {
    switch (machine) {
    case Machine::bike:
      return fn (Machine::bike, fleet.bike);
    case Machine::jeep:
      return fn (Machine::jeep, fleet.jeep);
    case Machine::tractor:
      return fn (Machine::tractor, fleet.tractor);
    case Machine::caddy:
      return fn (Machine::caddy, fleet.caddy);
    case Machine::helicopter:
      return fn (Machine::helicopter, fleet.helicopter);
    case Machine::mountain_bike:
      return fn (Machine::mountain_bike, fleet.mountain_bike);
    case Machine::boat:
      return fn (Machine::boat, fleet.boat);
    case Machine::long_john:
      return fn (Machine::long_john, fleet.long_john);
    case Machine::jet_ski:
      return fn (Machine::jet_ski, fleet.jet_ski);
    case Machine::snowmobile:
      return fn (Machine::snowmobile, fleet.snowmobile);
    case Machine::fire_truck:
      return fn (Machine::fire_truck, fleet.fire_truck);
    case Machine::pickup:
      return fn (Machine::pickup, fleet.pickup);
    case Machine::harvester:
      return fn (Machine::harvester, fleet.harvester);
    case Machine::rally_car:
      return fn (Machine::rally_car, fleet.rally_car);
    case Machine::garbage_truck:
      return fn (Machine::garbage_truck, fleet.garbage_truck);
    case Machine::timber_truck:
      return fn (Machine::timber_truck, fleet.timber_truck);
    case Machine::x_wing:
      return fn (Machine::x_wing, fleet.x_wing);
    case Machine::plane:
      return fn (Machine::plane, fleet.plane);
    case Machine::monster_truck:
      return fn (Machine::monster_truck, fleet.monster_truck);
    case Machine::ice_cream_truck:
      return fn (Machine::ice_cream_truck, fleet.ice_cream_truck);
    case Machine::ufo:
      return fn (Machine::ufo, fleet.ufo);
    case Machine::spaceship:
      return fn (Machine::spaceship, fleet.spaceship);
    case Machine::nasa_shuttle:
      return fn (Machine::nasa_shuttle, fleet.nasa_shuttle);
    case Machine::police_car:
      return fn (Machine::police_car, fleet.police_car);
    }
    std::unreachable ();
  }

  // Calls fn (machine, member of each fleet...) for each machine, in
  // the fleet's order: fleets worn alike or not, side by side.
  template <class F, class... Fleets>
  void for_each_machine_across (F&& fn, Fleets&... fleets) {
    fn (Machine::bike, fleets.bike...);
    fn (Machine::mountain_bike, fleets.mountain_bike...);
    fn (Machine::long_john, fleets.long_john...);
    fn (Machine::jeep, fleets.jeep...);
    fn (Machine::helicopter, fleets.helicopter...);
    fn (Machine::tractor, fleets.tractor...);
    fn (Machine::caddy, fleets.caddy...);
    fn (Machine::boat, fleets.boat...);
    fn (Machine::jet_ski, fleets.jet_ski...);
    fn (Machine::snowmobile, fleets.snowmobile...);
    fn (Machine::fire_truck, fleets.fire_truck...);
    fn (Machine::pickup, fleets.pickup...);
    fn (Machine::harvester, fleets.harvester...);
    fn (Machine::rally_car, fleets.rally_car...);
    fn (Machine::garbage_truck, fleets.garbage_truck...);
    fn (Machine::timber_truck, fleets.timber_truck...);
    fn (Machine::x_wing, fleets.x_wing...);
    fn (Machine::plane, fleets.plane...);
    fn (Machine::monster_truck, fleets.monster_truck...);
    fn (Machine::ice_cream_truck, fleets.ice_cream_truck...);
    fn (Machine::ufo, fleets.ufo...);
    fn (Machine::spaceship, fleets.spaceship...);
    fn (Machine::nasa_shuttle, fleets.nasa_shuttle...);
    fn (Machine::police_car, fleets.police_car...);
  }

  // Calls fn (machine, member) for each machine, in the fleet's order.
  template <class Fleetish, class F>
  void for_each_machine (Fleetish& fleet, F&& fn) {
    for_each_machine_across (fn, fleet);
  }
}

#endif
