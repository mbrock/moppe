#ifndef MOPPE_GAME_SAUNA_HH
#define MOPPE_GAME_SAUNA_HH

#include <moppe/gfx/math.hh>

#include <cstdint>

namespace moppe::game {
  using sauna_temperature_t =
    quantity_point<si::degree_Celsius, si::ice_point, float>;

  constexpr sauna_temperature_t sauna_celsius (float degrees) {
    return point<si::degree_Celsius> (degrees);
  }
  constexpr auto sauna_degrees (sauna_temperature_t t) {
    return t.delta_from (si::ice_point).numerical_value_in (si::degree_Celsius);
  }

  enum class SaunaAction : std::uint8_t {
    split,
    feed,
    light,
    toggle_draft,
    toggle_door,
    pour,
    refill,
    toggle_entry
  };

  // State of one stove and its room, independent of anyone using it. The
  // caller decides who is in reach, and when their action takes effect.
  struct Sauna {
    static constexpr int stack_capacity = 12;
    static constexpr int split_capacity = 8;
    static constexpr int log_capacity = 4;
    static constexpr int bucket_capacity = 10;

    int stack = stack_capacity; // Unsplit rounds. Each yields two pieces.
    int splits = 2;
    bool draft_open = true;
    bool door_open = false;  // hot room to the dry vestibule
    bool entry_open = false; // vestibule to the jetty
    sauna_temperature_t stones = sauna_celsius (5.f);
    sauna_temperature_t bench = stones; // Air at the upper bench.
    sauna_temperature_t air = stones;   // Lower air by the door.
    proportion_t flame {};
    proportion_t embers {};
    proportion_t steam {};    // Visible at the stones.
    proportion_t hiss {};     // Immediate response to the last pour.
    proportion_t humidity {}; // Excess vapour reaching the upper bench.

    bool can (SaunaAction) const;
    bool apply (SaunaAction);
    // Elapsed play time. One game hour passes in 120 seconds.
    void advance (seconds_t dt,
                  sauna_temperature_t outside = sauna_celsius (5.f));
    bool ready () const;
    bool burning () const;
    int logs () const;
    int ladles () const {
      return m_ladles;
    }
    proportion_t water_fill () const;

  private:
    friend struct SaunaWire;

    // The first charge is laid, ready to light.
    static constexpr kilograms_t split_mass = 1.65f * u::kg;
    kilograms_t m_wood = 2.f * split_mass;
    kilograms_t m_kindling {};
    kilograms_t m_coals {};
    kilograms_t m_plume {};
    kilograms_t m_vapour {};
    sauna_temperature_t m_lining = stones;
    int m_ladles = bucket_capacity;
    bool m_awake = false;
    seconds_f64_t m_remainder {};

    void step (sauna_temperature_t outside);
  };
}
#endif
