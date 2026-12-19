#pragma once

#include "plan.hh"

namespace moppe::garden {
  // A row or a connected run is one gesture. Keep only the control
  // points until commit. The resulting pieces are ordinary plan items.
  class Arrangement {
  public:
    explicit Arrangement (Kind kind)
        : connected (tool (kind).form == Form::run) {}

    bool connected;
    static constexpr int max_count = 32;
    int count = 4;
    std::optional<meters_t> spacing; // centre to centre, or fit both ends

    bool ready () const {
      return m_points.size () >= 2;
    }
    bool closed () const {
      return connected && m_points.size () > 2 &&
             m_points.front () == m_points.back ();
    }
    const auto& points () const {
      return m_points;
    }
    std::optional<plan_position_t> cursor () const {
      return m_cursor;
    }

    // Refresh on hover, rotation or a settings change. A missing cursor
    // displays just the pinned part while the user is over controls.
    void preview (const Survey&,
                  const Plan&,
                  const Proposal&,
                  std::optional<plan_position_t> at = {},
                  bool snap = false,
                  meters_t magnet = {});
    bool pin ();
    void back ();
    bool apply (const Survey&, Plan&, const Proposal&, History&);

    struct Piece {
      Proposal item;
      bool blocked;
    };
    const auto& pieces () const {
      return m_pieces;
    }
    std::string_view conflict () const {
      return m_problem;
    }
    meters_t length () const {
      return m_span;
    }
    meters_t interval () const {
      return m_step;
    }

  private:
    std::vector<plan_position_t> m_points;
    std::optional<plan_position_t> m_cursor;
    std::vector<Piece> m_pieces;
    std::string_view m_problem;
    meters_t m_span {}, m_step {};

    void row (const Proposal&, plan_position_t end);
    void segment (const Proposal&, plan_position_t a, plan_position_t b);
    plan_position_t endpoint (const Survey&,
                              const Plan&,
                              const Proposal&,
                              plan_position_t at,
                              bool snap,
                              meters_t magnet) const;
  };
}
