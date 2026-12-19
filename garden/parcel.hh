#pragma once

#include <moppe/gfx/math.hh>

#include <vector>

namespace moppe::garden {
  struct Segment {
    plan_position_t a, b;
    plan_position_t closest (plan_position_t) const;
    bool touches (plan_position_t, meters_t radius) const;
  };

  struct ParcelBounds {
    plan_position_t lo, hi;
    meters_t width () const {
      return x_of (hi - lo);
    }
    meters_t depth () const {
      return z_of (hi - lo);
    }
    plan_position_t centre () const {
      return lo + (hi - lo) / 2;
    }
  };

  // Keep the legal outline intact for area, printing and siting. The
  // physical boundary follows the same edges with a gap at the gate.
  class Parcel {
  public:
    Parcel () = default;
    Parcel (std::vector<plan_position_t> corners, plan_position_t gate);

    const auto& corners () const {
      return m_corners;
    }
    const auto& edges () const {
      return m_edges;
    }
    const auto& boundary () const {
      return m_boundary;
    }
    plan_position_t gate () const {
      return m_gate;
    }
    ParcelBounds bounds () const;
    square_meters_t area () const;
    bool contains (plan_position_t) const;
    bool empty () const {
      return m_corners.empty ();
    }

  private:
    std::vector<plan_position_t> m_corners;
    plan_position_t m_gate {};
    std::vector<Segment> m_edges, m_boundary;
    ParcelBounds m_bounds {};
  };
}
