#pragma once

#include <moppe/terrain/route_graph.hh>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace moppe::game::market {
  enum class Goods { herring, greens };
  enum class Carrier { foot, van };

  // A participant needs something on the ground, such as a potager,
  // a fishing stage or a lived-in house. approach covers the way from
  // its door or pier to the public road.
  struct Participant {
    std::size_t place {};
    seconds_t approach {};
  };

  struct Leg {
    std::size_t way {};
    std::uint32_t from {}, to {};
    Carrier by {};
    seconds_t start {}, finish {};
    bool operator== (const Leg&) const = default;
  };

  struct Delivery {
    Goods goods {};
    std::size_t origin {}, destination {};
    seconds_t time {};
    std::vector<Leg> legs;
    bool operator== (const Delivery&) const = default;
  };

  // A change of hands, expressed at the actual junction. Several
  // different customers can share one departure.
  struct Transfer {
    std::uint32_t node {};
    std::size_t delivery {};
    Carrier to {};
    seconds_t start {}, finish {};
    bool operator== (const Transfer&) const = default;
  };

  // [first, end) indexes the contiguous van legs of a delivery.
  // Leave the earlier load at the stop until its companion arrives.
  struct Freight {
    std::size_t delivery {}, first {}, end {};
    seconds_t wait {};
    bool operator== (const Freight&) const = default;
  };

  struct Run {
    std::vector<Freight> cargo;
    std::uint32_t from {}, to {};
    seconds_t depart {}, arrive {};
    bool operator== (const Run&) const = default;
  };

  struct Day {
    std::vector<Delivery> deliveries;
    std::vector<Transfer> transfers;
    std::vector<Run> runs;
    std::size_t unserved {};
    bool operator== (const Day&) const = default;
  };

  Day exchange (const terrain::RouteGraph& graph,
                std::span<const Participant> places);
}
