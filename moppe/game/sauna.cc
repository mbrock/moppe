#include <moppe/game/sauna.hh>

#include <algorithm>

namespace moppe::game {
  namespace sauna_heat {
    // One game second per tick. The same fire runs during a visit, a long
    // absence or a time skip. Each heat transfer below is for one tick.
    constexpr seconds_t tick = 1.f * u::s;
    constexpr auto capacity = 36500.f * u::J / u::K;
    constexpr auto latent = 2260000.f * u::J / u::kg;
    constexpr kilograms_t ladle = 0.25f * u::kg;

    constexpr proportion_t fraction (magnitude_t x) {
      return quantity_cast<proportion> (std::clamp (x, 0.f * one, 1.f * one));
    }
  }

  bool Sauna::ready () const {
    return stones >= sauna_celsius (190.f) && bench >= sauna_celsius (55.f);
  }

  bool Sauna::burning () const {
    return flame > 0.f * proportion[one];
  }

  int Sauna::logs () const {
    // A part-burned split still occupies its place in the stove.
    int n = 0;
    while (n < log_capacity && m_wood + m_kindling > n * split_mass)
      ++n;
    return n;
  }

  proportion_t Sauna::water_fill () const {
    return m_ladles * (1.f * proportion[one]) / bucket_capacity;
  }

  bool Sauna::can (SaunaAction a) const {
    switch (a) {
    case SaunaAction::split:
      return stack > 0 && splits + 2 <= split_capacity;
    case SaunaAction::feed:
      return splits > 0 && logs () < log_capacity;
    case SaunaAction::light:
      return !burning () && m_wood > 0.f * u::kg;
    case SaunaAction::toggle_draft:
    case SaunaAction::toggle_door:
    case SaunaAction::toggle_entry:
      return true;
    case SaunaAction::pour:
      return m_ladles > 0;
    case SaunaAction::refill:
      return m_ladles < bucket_capacity;
    }
    return false;
  }

  bool Sauna::apply (SaunaAction a) {
    using namespace sauna_heat;
    if (!can (a))
      return false;
    switch (a) {
    case SaunaAction::split:
      --stack;
      splits += 2;
      break;
    case SaunaAction::feed:
      --splits;
      m_wood += split_mass;
      // A deep bed of coals catches a fresh split without a match.
      if (!burning () && m_coals >= 0.015f * u::kg)
        flame = 0.05f * proportion[one];
      break;
    case SaunaAction::light:
      // Shavings come from the laid charge.
      m_kindling = std::min (m_wood, 0.075f * u::kg);
      m_wood -= m_kindling;
      flame = 0.07f * proportion[one];
      break;
    case SaunaAction::toggle_draft:
      draft_open = !draft_open;
      break;
    case SaunaAction::toggle_entry:
      entry_open = !entry_open;
      break;
    case SaunaAction::toggle_door:
      door_open = !door_open;
      break;
    case SaunaAction::pour: {
      --m_ladles;
      // A cold splash runs through. Near boiling only some of the stone
      // faces can flash a drop. The rest of the water still draws heat.
      const magnitude_t f = std::clamp<magnitude_t> (
        (stones - sauna_celsius (100.f)) / delta<u::K> (110.f),
        0.f * one,
        1.f * one);
      hiss = fraction (f * f * (3.f * one - 2.f * f));
      const auto warmed = std::clamp ((stones - sauna_celsius (10.f)).in (u::K),
                                      delta<u::K> (0.f),
                                      delta<u::K> (90.f));
      const auto sensible = ladle * warmed * (4200.f * u::J / u::kg / u::K);
      const kilograms_t flash (ladle * hiss);
      stones -= (sensible + flash * latent) / capacity;
      m_plume += flash;
      steam = fraction (m_plume / ladle);
      break;
    }
    case SaunaAction::refill:
      m_ladles = bucket_capacity;
      break;
    }
    return true;
  }

  void Sauna::step (sauna_temperature_t outside) {
    using namespace sauna_heat;
    // The draught changes how fast wood burns. Nearly a fifth of the
    // energy stays in the coal bed for a slower burn.
    const proportion_t draw = (draft_open ? 1.f : 0.42f) * proportion[one];
    const kilograms_t starter = std::min (
      m_kindling, kilograms_t (draw * (0.0007f * u::kg / u::s) * tick));
    m_kindling -= starter;
    if (burning ()) {
      const auto fuel = m_wood > 0.f * u::kg
                          ? std::max (0.25f * proportion[one],
                                      fraction (m_wood / (0.22f * u::kg)))
                          : 0.f * proportion[one];
      const auto target = quantity_cast<proportion> (draw * fuel);
      flame +=
        (target - flame) * tick / (target > flame ? 75.f * u::s : 30.f * u::s);
      if (flame < 0.01f * proportion[one])
        flame = {};
    }
    const kilograms_t burnt =
      std::min (m_wood, kilograms_t (flame * (0.00105f * u::kg / u::s) * tick));
    m_wood -= burnt;
    const auto glowing = m_coals * tick / (1200.f * u::s);
    const auto charred = 0.18f * burnt;
    m_coals += charred - glowing;
    if (!burning () && m_coals < 0.001f * u::kg)
      m_coals = {};
    embers = fraction (m_coals / (0.20f * u::kg));
    const auto heat =
      (starter + burnt - charred + glowing) * (12000000.f * u::J / u::kg);

    // Steam rising off the stones is visible for about four play seconds.
    // The upper layer peaks later. Condensation returns heat to the boards,
    // the rest escapes through the vents and open door.
    const auto rising = m_plume * tick / (72.f * u::s);
    const auto settling = m_vapour * tick / (500.f * u::s);
    const auto escaping =
      m_vapour * tick /
      (door_open ? (entry_open ? 25.f : 39.f) * u::s : 750.f * u::s);
    m_plume -= rising;
    m_vapour += rising - settling - escaping;
    hiss -= hiss * tick / (19.f * u::s);
    // Let renderers and voices retire on exact zero.
    if (hiss < 0.001f * proportion[one])
      hiss = {};
    if (m_plume < 1e-6f * u::kg)
      m_plume = {};
    if (m_vapour < 1e-6f * u::kg)
      m_vapour = {};
    steam = fraction (m_plume / ladle);
    humidity = fraction (m_vapour / ladle);

    // Four connected thermal masses. Compute fluxes at the start of the
    // tick so internal transfers debit and credit the very same energy.
    const auto warm = (stones - bench) * (26.f * u::W / u::K) * tick;
    const auto mix = (bench - air) * (90.f * u::W / u::K) * tick;
    const auto upper = (bench - m_lining) * (70.f * u::W / u::K) * tick;
    const auto lower = (air - m_lining) * (35.f * u::W / u::K) * tick;
    // Buoyancy draws air through the high vent faster as the room heats.
    const auto excess =
      std::max (bench, sauna_celsius (85.f)) - sauna_celsius (85.f);
    const auto vent =
      ((door_open ? (entry_open ? 413.f : 305.f) : 45.f) * u::W / u::K) +
      excess * (2.f * u::W / u::K / u::K);
    const auto high_loss = (bench - outside) * vent * tick;
    const auto low_loss =
      (air - outside) * ((door_open ? 338.f : 38.f) * u::W / u::K) * tick;
    const auto shell = (m_lining - outside) * (37.f * u::W / u::K) * tick;
    const auto to_stove = 0.62f * heat;
    stones += (to_stove - warm) / capacity;
    bench += (heat - to_stove + warm - mix - upper - high_loss) /
             (35000.f * u::J / u::K);
    air += (mix - lower - low_loss) / (25000.f * u::J / u::K);
    m_lining +=
      (upper + lower - shell + latent * settling) / (160000.f * u::J / u::K);
  }

  void Sauna::advance (seconds_t dt, sauna_temperature_t outside) {
    if (!(dt > 0.f * u::s) || !mp_units::isfinite (dt) ||
        !mp_units::isfinite (outside))
      return;
    if (!m_awake) {
      if (stones != outside)
        stones = air = bench = m_lining = outside;
      if (!burning ())
        return;
      m_awake = true;
    }
    // Even a full stove burns out and cools within a game day.
    constexpr auto game_day = 24.f * 120.f * u::s;
    m_remainder += 30.0 * std::min (dt, game_day);
    const auto steps = static_cast<int> (
      (m_remainder / sauna_heat::tick).numerical_value_in (one));
    m_remainder -= steps * sauna_heat::tick;
    for (int i = 0; i < steps; ++i)
      step (outside);
    if (!burning () && m_coals == 0.f * u::kg &&
        abs (stones - outside) < delta<u::K> (0.08f) &&
        abs (m_lining - outside) < delta<u::K> (0.08f) &&
        abs (bench - outside) < delta<u::K> (0.08f) &&
        abs (air - outside) < delta<u::K> (0.08f)) {
      stones = air = bench = m_lining = outside;
      m_awake = false;
      m_remainder = {};
    }
  }
}
