#pragma once

#include "plumbing.hh"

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
  };

  // A local walking study over the fixed site. All distances are to
  // accessible standing points. Changing a start reuses the clearances.
  class Access {
  public:
    static constexpr meters_t pitch = .25f * u::m;
    struct Step {
      position_t point;
      bool inside = false, blocked = false;
      meters_t distance {};
      int previous = -1;
    };

    void layout (const Survey&, const Plan&);
    bool measure (plan_position_t);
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
    int m_nx = 0, m_nz = 0;
    plan_position_t m_first {};
    std::vector<Step> m_steps;
    int m_root = -1;
  };
}
