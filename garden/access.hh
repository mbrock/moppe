#pragma once

#include "plumbing.hh"

#include <moppe/spatial/search.hh>

#include <cstdint>
#include <utility>

namespace moppe::garden {
  struct Start {
    Station from = Station::gate;
    plan_position_t pin {};
    plan_position_t point (const Survey&, const game::Waterworks&) const;
    bool hose (const game::Waterworks& w) const {
      return tap_index (from) < w.taps ().size () &&
             tap_index (from) != w.service.sink;
    }
  };

  struct Trip {
    std::vector<plan_position_t> line;
    meters_t distance {}, climb {};
    bool edge = false;
    std::optional<unsigned> tap;
  };

  struct BedReach {
    position_t soil;
    std::optional<meters_t> route;
  };

  struct HoseStudy {
    std::vector<BedReach> beds;
    std::size_t covered = 0, blocked = 0;
    meters_t furthest {};
    void assess (game::WaterService);
    // Shortest available whole-metre hose covering every bed. No length
    // can supply an isolated bed or replace a missing tap.
    std::optional<meters_t> fitting_length () const;
  };

  // A local walking study over the fixed site. All distances are to
  // accessible standing points. Changing a start reuses the clearances.
  class Access {
  public:
    static constexpr meters_t pitch = .25f * u::m;
    struct Step {
      position_t point;
      bool inside = false, blocked = false;
      std::uint16_t ways = 0xffff;
      meters_t distance {};
      int previous = -1;
    };

    void layout (const Survey&, const Plan&);
    bool measure (plan_position_t);
    // One search from all connectable taps. Include the run from the
    // spout to the first standing point. A sink cannot feed a hose.
    bool measure_taps (const Survey&, const game::Waterworks&);
    HoseStudy beds (const Survey&, std::span<const Bed>, const Plan&) const;
    std::optional<Trip>
    to (plan_position_t, const Survey&, const Plan&, const Shade& world) const;
    std::optional<meters_t> distance (const Proposal&) const;
    std::optional<Trip> to (plan_position_t,
                            const Proposal* item = nullptr) const;
    const auto& cells () const {
      return m_steps;
    }
    std::optional<plan_position_t> start () const;

  private:
    void
    visit (plan_position_t, plan_position_t, meters_t, const auto& apply) const;
    int nearest (plan_position_t, meters_t radius, const Proposal*) const;
    struct Origin {
      plan_position_t at;
      std::optional<unsigned> tap;
      plan_position_t spout {};
    };
    bool measure_from (std::span<const Origin>);
    std::array<int, game::Waterworks::max_taps> m_taps {};
    int m_nx = 0, m_nz = 0;
    plan_position_t m_first {};
    std::vector<Step> m_steps;
    spatial::MinHeap<std::pair<meters_t, int>> m_open;
    int m_root = -1;
  };
}
