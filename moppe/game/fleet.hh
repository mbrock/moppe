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
  template <template <class> class Of>
  struct FleetOf {
#define MOPPE_MACHINE(name, body, ...) Of<mov::body> name;
#include <moppe/shared/machines.inc>
#undef MOPPE_MACHINE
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
#define MOPPE_MACHINE(name, ...)                                               \
  case Machine::name:                                                          \
    return fn (Machine::name, fleet.name);
#include <moppe/shared/machines.inc>
#undef MOPPE_MACHINE
    }
    std::unreachable ();
  }

  // Calls fn (machine, member of each fleet...) for each machine, in
  // the fleet's order: fleets worn alike or not, side by side.
  template <class F, class... Fleets>
  void for_each_machine_across (F&& fn, Fleets&... fleets) {
#define MOPPE_MACHINE(name, ...) fn (Machine::name, fleets.name...);
#include <moppe/shared/machines.inc>
#undef MOPPE_MACHINE
  }

  // Calls fn (machine, member) for each machine, in the fleet's order.
  template <class Fleetish, class F>
  void for_each_machine (Fleetish& fleet, F&& fn) {
    for_each_machine_across (fn, fleet);
  }

  // Step all machines that share one physics model.
  template <Drivable Body, class F>
  void for_each_body (Fleet& fleet, F&& fn) {
    for_each_machine (fleet, [&]<class T> (Machine m, T& body) {
      if constexpr (std::same_as<T, Body>)
        fn (m, body);
    });
  }
}

#endif
