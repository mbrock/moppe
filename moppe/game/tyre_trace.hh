#pragma once

#include <moppe/render/ground_contact.hh>
#include <moppe/shared/machine_id.hh>
#include <moppe/terrain/roadbed.hh>

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace moppe::game {
  // How far the top course of an unsealed way gives under a very heavy
  // wheel.
  meters_t top_course_yield (meters_t half_width,
                             const terrain::BedGround& ground);

  // The normal load measured by the wheel joint's ground contacts.
  struct TyreLoad {
    meters_t half_width {}, radius {};
    newtons_t force {};
    proportion_t skid {};
    meters_t yield {};
    proportion_t wear {};

    pascals_t pressure () const;
    render::RutSection imprint () const;
    rolling_resistance_t resistance () const;
  };

  // Bulk soil under the rolling band. Individual rubber blocks move
  // fines within a pitch, without changing this section's mean volume.
  struct TyreSoil {
    static constexpr meters_t layer = .060f * u::m;
    static constexpr kilograms_per_cubic_metre_t loose =
      1400.f * u::kg / pow<3> (u::m);
    meters_t offset {};
    grade_t crossfall {};
    kilograms_per_cubic_metre_t density = loose;
  };

  // Sample a straight section in its local frame, from the mark's entry
  // and to the left of the wheel, before any screen-space filtering.
  TyreSoil sample_tyre_mark (const render::TyreMark& mark,
                             meters_t along,
                             meters_t side);

  // A short strip of disturbed soil carried with the session. Leaving
  // the ground ends the stroke but leaves the marks where they fell.
  class TyreTrace {
  public:
    static constexpr unsigned limit = 64;
    void roll (Machine machine, plan_position_t at, const TyreLoad& tyre);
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
    render::RutSection m_section {};
    Machine m_machine = Machine::bike;
    bool m_open = false;
  };
}
