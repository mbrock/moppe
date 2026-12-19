#pragma once

#include "plan.hh"

namespace moppe::garden {
  // A transient selection in one layout. Keep the plan's order, even
  // when the user picks a bench before the paving under it. A measured
  // bed's sowing belongs to that bed and cannot join a move or copy.
  class Selection {
  public:
    const auto& indices () const {
      return m_indices;
    }
    bool contains (int index) const;
    void toggle (const Plan&, int index);
    void all (const Plan&, int first = 0);
    void clear ();
    ParcelBounds bounds (const Plan&) const;
    Plan relative (const Plan&) const;
    void
    insert (const Survey&, const Plan&, Plan group, plan_position_t target);

    struct Motion {
      bool copying;
      plan_position_t pivot, target;
      degrees_t turn {};
      std::vector<Placement> pieces;
      // Only a group brought from another layout needs a separate source.
      std::vector<Proposal> source;
      std::string_view problem;
    };
    const auto& motion () const {
      return m_motion;
    }

    // Rebuild every preview from the committed poses. Snap only the
    // pivot, so a row keeps its intervals and a fence keeps its joints.
    void begin (const Survey&, const Plan&, bool copy);
    void preview (const Survey&,
                  const Plan&,
                  std::optional<plan_position_t> target = {},
                  degrees_t turn = {},
                  bool snap = false);
    enum class Line { row, column };
    void line_up (const Survey&, const Plan&, Line);
    void cancel ();
    bool apply (const Survey&, Plan&, History&);
    bool erase (Plan&, History&);

  private:
    void validate (const Survey&, const Plan&);
    std::vector<int> m_indices;
    std::optional<Motion> m_motion;
  };
}
