#ifndef MOPPE_GAME_DOING_HH
#define MOPPE_GAME_DOING_HH

#include <moppe/game/machine.hh>

#include <cstdint>
#include <optional>

namespace moppe::game {
  // What the player is doing to get about: walking, gliding, driving
  // one of their machines (game/fleet.hh), riding along in the other
  // player's (game/companion.hh), riding the bus (game/bus.hh), bouncing on
  // the pogo stick (mov/pogo.hh), or floating under the parachute
  // (mov/parachute.hh).
  struct Doing {
    enum class Way : std::uint8_t {
      foot,
      glider,
      driving,
      passenger,
      bus,
      pogo,
      parachute,
      train,
      ferry,
      market
    };
    Way way = Way::driving;
    // Driving or riding along, which machine; the bike otherwise.
    Machine machine = Machine::bike;

    static constexpr Doing on_foot () {
      return { Way::foot };
    }
    static constexpr Doing gliding () {
      return { Way::glider };
    }
    static constexpr Doing pogoing () {
      return { Way::pogo };
    }
    static constexpr Doing parachuting () {
      return { Way::parachute };
    }
    static constexpr Doing riding_along (Machine machine) {
      return { Way::passenger, machine };
    }
    static constexpr Doing on_the_bus () {
      return { Way::bus };
    }
    static constexpr Doing on_the_train () {
      return { Way::train };
    }
    static constexpr Doing on_the_ferry () {
      return { Way::ferry };
    }
    static constexpr Doing on_market_run () {
      return { Way::market, Machine::pickup };
    }
    constexpr bool on_transit () const {
      return way == Way::bus || way == Way::train || way == Way::ferry ||
             way == Way::market;
    }
    static constexpr Doing driving (Machine machine) {
      return { Way::driving, machine };
    }
    friend constexpr bool operator== (const Doing&, const Doing&) = default;
  };
  // The machine being driven, if any.
  constexpr std::optional<Machine> driven_machine (Doing doing) {
    if (doing.way != Doing::Way::driving)
      return std::nullopt;
    return doing.machine;
  }
  // The other player's machine ridden along in, if any.
  constexpr std::optional<Machine> passenger_in (Doing doing) {
    if (doing.way != Doing::Way::passenger)
      return std::nullopt;
    return doing.machine;
  }
  // Which vehicles shelter the wearer from wind and precipitation.
  constexpr bool enclosed_cab (Machine m) {
    return m != Machine::bike && m != Machine::long_john &&
           m != Machine::mountain_bike && m != Machine::snowmobile &&
           m != Machine::jet_ski && m != Machine::boat;
  }
  // The bikes ridden by pedalling, which have no jets.
  inline bool pedalled (Doing doing) {
    return doing.way == Doing::Way::driving &&
           machine_kind (doing.machine).pedalled;
  }
}

#endif
