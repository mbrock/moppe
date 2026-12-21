#pragma once

#include <moppe/render/ground_contact.hh>
#include <moppe/shared/machine_id.hh>

#include <optional>
#include <span>
#include <vector>

namespace moppe::game {
  // A short strip of disturbed soil carried with the session. Leaving
  // the ground ends the stroke but leaves the marks where they fell.
  class TyreTrace {
  public:
    static constexpr unsigned limit = 64;
    void roll (Machine machine,
               plan_position_t at,
               meters_t half_width,
               proportion_t skid);
    void lift () {
      m_last.reset ();
    }
    std::span<const render::TyreMark> marks () const {
      return m_marks;
    }
    friend bool operator== (const TyreTrace&, const TyreTrace&) = default;

  private:
    std::vector<render::TyreMark> m_marks;
    std::optional<plan_position_t> m_last;
    Machine m_machine = Machine::bike;
    bool m_open = false;
  };
}
