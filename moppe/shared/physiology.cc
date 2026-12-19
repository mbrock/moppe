#include <moppe/shared/physiology.hh>

#include <moppe/mov/box3d_vec.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace physiology_detail {
    constexpr auto whole = 1.f * proportion[one];
    constexpr auto side = 1.f * control_signal[one];
    constexpr auto minute = 60.f * u::s;
    constexpr auto hour = 60.f * minute;

    proportion_t share (blend_weight_t w) {
      return quantity_cast<proportion> (quantity_cast<dimensionless> (w));
    }

    blend_weight_t weight (proportion_t p) {
      return quantity_cast<blend_weight> (quantity_cast<dimensionless> (p));
    }

    template <Quantity Q>
    Q scaled (Q x, proportion_t p) {
      return x * p.numerical_value_in (one);
    }

    template <Quantity Q>
    Q approach (Q from, Q to, seconds_t dt, seconds_t tau) {
      // expm1 retains small increments even for an hours-long reservoir.
      return from + (to - from) * -std::expm1 (-scalar_value (dt / tau));
    }

    void advance_seed (std::uint32_t& seed) {
      seed ^= seed << 13;
      seed ^= seed >> 17;
      seed ^= seed << 5;
    }

    // Sample at a decision, independent of how often the actor is drawn.
    template <Quantity Q>
    Q between (std::uint32_t& seed, Q a, Q b) {
      advance_seed (seed);
      return a + (b - a) * ((seed >> 16) * 0x1p-16f);
    }

    // Integrate gain * (1 - x) - loss * x over one sample.
    proportion_t balance (proportion_t x,
                          seconds_t dt,
                          per_second_t gain,
                          per_second_t loss) {
      const auto rate = gain + loss;
      if (rate == per_second_t {})
        return x;
      const auto target = quantity_cast<proportion> (gain / rate);
      return approach (x, target, dt, 1.f / rate);
    }

    bool cycle (proportion_t& phase, per_second_t rate, seconds_t dt) {
      phase += quantity_cast<proportion> (rate * dt);
      if (phase < whole)
        return false;
      phase -= whole;
      return true;
    }

    proportion_t smooth (proportion_t t) {
      return scaled (scaled (3.f * whole - 2.f * t, t), t);
    }

    proportion_t pulse_wave (proportion_t t) {
      // Fast upstroke, slower return and a small reflected wave.
      if (t < .145f * whole)
        return smooth (t / .145f);
      if (t < .45f * whole)
        return smooth ((.45f * whole - t) / .305f);
      if (t < .54f * whole)
        return .18f * smooth ((t - .45f * whole) / .09f);
      if (t < .78f * whole)
        return .18f * smooth ((.78f * whole - t) / .24f);
      return {};
    }
  }

  Physiology::Physiology () {
    using namespace physiology_detail;
    m_pose.active = true;
    m_pose.stamina = weight (whole);
    m_pose.depth = weight (.24f * whole);
    m_pose.ease = weight (.10f * whole);
    m_inhale_end = .36f * whole;
    m_exhale_end = .84f * whole;
    m_pose.breath_rate = m_respiration = 14.f / minute;
    m_pose.heart_rate = m_heart = 66.f / minute;
    m_pose.posture.support = m_force = m_support_goal = .56f * side;
    m_tolerance = 2.6f * u::s;
    m_dwell = 1.21f * u::s;
  }

  void Physiology::step (seconds_t dt, const BodyDrive& drive) {
    using mov::clamp_proportion;
    auto d = drive;
    d.effort = clamp_proportion (d.effort);
    d.load = clamp_proportion (d.load);
    d.threat = clamp_proportion (d.threat);
    d.turning = clamp_proportion (d.turning);
    d.impact = clamp_proportion (d.impact);
    d.wetness = clamp_proportion (d.wetness);
    d.cold = clamp_proportion (d.cold);
    d.warmth = clamp_proportion (d.warmth);
    d.rest = clamp_proportion (d.rest);
    d.planted = mov::clamp_control (d.planted);
    d.downhill = mov::clamp_control (d.downhill);
    if (!std::isfinite (radians_value (d.notice)))
      d.notice = {};
    mov::in_substeps (dt, [&] (seconds_t h) {
      advance (h, d);
      d.impact = {};
    });
  }

  void Physiology::advance (seconds_t dt, const BodyDrive& d) {
    using namespace physiology_detail;
    using mov::clamp_proportion;
    const auto rest = d.sleeping ? whole : d.rest;
    const auto warmth = d.sauna ? whole : d.warmth;
    const auto effort =
      d.sleeping
        ? proportion_t {}
        : clamp_proportion (d.effort +
                            scaled (.26f * d.effort + .035f * whole, d.load));
    const auto exposure = scaled (.51f * d.cold + .16f * d.wetness +
                                    scaled (.33f * d.cold, d.wetness),
                                  whole - warmth);
    m_chill = approach (m_chill,
                        exposure,
                        dt,
                        d.sauna ? 3.f * u::s
                        : exposure > m_chill
                          ? 16.f * u::s
                          : 41.f * u::s - scaled (33.f * u::s, warmth));
    m_alarm =
      approach (std::max (m_alarm, d.impact), proportion_t {}, dt, .52f * u::s);
    m_work =
      approach (m_work, effort, dt, (effort > m_work ? .45f : 1.65f) * u::s);
    m_demand =
      approach (m_demand, effort, dt, (effort > m_demand ? 6.2f : 16.f) * u::s);
    m_air_debt = approach (
      m_air_debt,
      d.submerged ? whole : proportion_t {},
      dt,
      d.submerged ? 13.f * u::s - scaled (6.f * u::s, m_work) : 5.f * u::s);

    // Short reserves return on a breather. A long day still calls for
    // food and sleep. These paces compress a day into a play session.
    const auto hard = scaled (m_work, m_work);
    m_spent = balance (m_spent,
                       dt,
                       scaled (.024f / u::s, hard),
                       scaled (.019f / u::s, whole - m_work) +
                         scaled (.035f / u::s, rest));
    if (!d.sleeping) {
      m_pose.hunger =
        weight (balance (share (m_pose.hunger),
                         dt,
                         (.00038f / u::s) + scaled (.0013f / u::s, m_work) +
                           scaled (.00034f / u::s, m_chill),
                         {}));
    }
    const auto wear = d.sleeping
                        ? per_second_t {}
                        : (.00025f / u::s) + scaled (.0012f / u::s, m_work) +
                            scaled (.0014f / u::s, m_spent) +
                            scaled (.0008f / u::s, share (m_pose.hunger));
    m_tired = balance (m_tired, dt, wear, scaled (.0025f / u::s, rest));
    // Longing for a sauna is an expressive game cue. A fire and a
    // sit-down take the edge off. Hot steam clears it in a few breaths.
    const auto need =
      scaled (.006f / u::s, m_work) + scaled (.004f / u::s, d.wetness) +
      scaled (.014f / u::s, m_chill) + scaled (.003f / u::s, m_spent);
    m_pose.sauna_need = weight (balance (share (m_pose.sauna_need),
                                         dt,
                                         scaled (need, whole - warmth),
                                         (d.sauna ? .125f : .001f) / u::s +
                                           scaled (.008f / u::s, rest) +
                                           scaled (.023f / u::s, warmth)));
    reserves ();

    // Slow needs colour the same response as a sharp event. Carry
    // hunger and a longing for warmth as a low background brace.
    // A seat supports part of the load. Heat relieves the cold
    // component without satisfying hunger. At rest tiredness lets the
    // body sag. Under load it takes more effort to stay upright.
    // Short reserves are already reflected in the sprint response.
    // Slow the release only for the accumulated wear of a long day.
    const auto weariness = smooth (m_tired);
    const auto discomfort =
      d.sleeping ? proportion_t {}
                 : scaled (.12f * smooth (share (m_pose.hunger)) +
                             scaled (.095f * smooth (share (m_pose.sauna_need)),
                                     whole - warmth),
                           whole - .63f * rest);
    const auto strain = scaled (weariness, .11f * m_work + .13f * d.load);

    // The muscles brace before the heart catches up. The jolt of an
    // impact leaves the shoulders sooner than the sense of alarm.
    const auto alert =
      clamp_proportion (.44f * m_work + .22f * m_demand + .89f * d.threat +
                        .33f * d.turning + .95f * m_alarm + .56f * m_air_debt +
                        .11f * m_chill + .54f * discomfort + strain);
    m_pose.arousal =
      approach (m_pose.arousal,
                weight (alert),
                dt,
                (weight (alert) > m_pose.arousal ? .43f : 5.3f) * u::s);
    const auto brace = clamp_proportion (
      .16f * m_work + .19f * d.load + .75f * d.threat + .57f * d.turning +
      .91f * m_alarm + .25f * m_chill + .18f * m_air_debt +
      .16f * share (m_pose.arousal) + discomfort + strain);
    const auto release =
      .79f * u::s + scaled (.58f * u::s, scaled (weariness, whole - rest));
    m_pose.tension =
      approach (m_pose.tension,
                weight (brace),
                dt,
                weight (brace) > m_pose.tension ? .084f * u::s : release);
    // A welcome gust of steam or waking well rested gives a transient
    // smile. Firelight and lingering warmth have a gentler sustained
    // effect. Under threat both the smile and its afterglow fade quickly.
    if (d.sauna && !m_in_sauna)
      relieve (.53f * whole + .4f * share (m_pose.sauna_need));
    m_in_sauna = d.sauna;
    if (!d.sleeping && m_rested > proportion_t {}) {
      relieve (.74f * m_rested);
      m_rested = {};
    }
    const auto calm = whole - share (m_pose.tension);
    m_relief = approach (
      m_relief, proportion_t {}, dt, .6f * u::s + scaled (4.4f * u::s, calm));
    const auto comfort = clamp_proportion (
      .10f * whole + .21f * warmth + .06f * rest +
      (d.sauna ? .14f * whole : proportion_t {}) + .86f * m_relief);
    m_pose.ease = approach (m_pose.ease,
                            weight (scaled (comfort, calm)),
                            dt,
                            .16f * u::s + scaled (.23f * u::s, calm));
    breathe (dt, d.submerged, rest);
    heartbeat (dt, d.sauna, rest);
    rebalance (dt, d);
  }

  void Physiology::rebalance (seconds_t dt, const BodyDrive& d) {
    using namespace physiology_detail;
    using mov::clamp_proportion;
    auto& p = m_pose.posture;
    const auto wear = share (m_pose.fatigue);
    const auto comfort = share (m_pose.ease);
    const auto tone = clamp_proportion (share (m_pose.tension) + .27f * d.load +
                                        .26f * d.threat + .19f * d.turning +
                                        .15f * m_work - .11f * comfort);
    p.readiness =
      approach (p.readiness,
                weight (tone),
                dt,
                (weight (tone) > p.readiness ? .097f : .52f) * u::s);
    const auto ready = share (p.readiness);
    const bool busy = d.moving || d.sleeping || d.submerged;

    // Relaxed stance need not be symmetrical (PMID 31088256). Count
    // the time under *actual* one-sided load. Relief follows earlier
    // when tired. Prefer the release of an exhalation to start moving,
    // without forcing every shift to happen on a breath boundary.
    if (busy) {
      m_pressure = {};
      if (abs (d.planted) > .28f * side)
        m_support_goal =
          d.planted > control_signal_t {} ? .56f * side : -.56f * side;
    } else {
      const auto load = abs (p.support).numerical_value_in (one);
      m_pressure =
        std::min (m_tolerance + 1.f * u::s,
                  m_pressure + scaled (dt * (.35f + 1.16f * load),
                                       whole + .40f * wear - .16f * comfort));
      if (m_pressure >= m_tolerance && ready < .49f * whole &&
          (m_pose.breath_phase >= m_inhale_end ||
           m_pressure > m_tolerance + .68f * u::s)) {
        const auto sign = m_support_goal > control_signal_t {} ? -1 : 1;
        m_support_goal =
          sign * between (m_balance_seed, .46f * side, .76f * side);
        m_lean_goal = between (m_balance_seed, -.48f * side, .49f * side);
        m_tolerance = between (m_balance_seed, 3.8f * u::s, 7.3f * u::s);
        m_pressure = {};
      }
    }

    // Two damped stages from a change of pressure underfoot to the
    // shift of the pelvis. The error between them measures the motion
    // that frees the unloaded hand or shoulder. A steeper crossfall
    // or a threat brings the mass back towards the middle of the base.
    const auto slope = abs (d.downhill).numerical_value_in (one);
    const auto relief =
      clamp_proportion (quantity_cast<proportion> (m_pressure / m_tolerance));
    const auto bias =
      busy ? control_signal_t {}
           : scaled (m_support_goal * (1.f - slope) + .20f * d.downhill,
                     whole - .89f * ready - .10f * relief);
    const auto tau =
      .336f * u::s - scaled (.134f * u::s, ready) + scaled (.048f * u::s, wear);
    m_force = approach (m_force, bias, dt, tau);
    p.support = approach (p.support, m_force, dt, tau);
    const auto unloading = abs (m_force - p.support).numerical_value_in (one);
    p.adjustment =
      approach (p.adjustment,
                weight (clamp_proportion (2.79f * unloading * whole)),
                dt,
                .167f * u::s);

    // Small counter-motion at the lower joints accommodates expansion
    // of the ribs (Hodges et al., PMID 12021811). Let the trunk yield
    // rather than rigidly following the pelvis (PMCID PMC3074502).
    const auto ribs = share (m_pose.breath) - .41f * share (m_pose.depth);
    // Let a new resting point build up before the trunk follows.
    // The breathing cycle already has a continuous onset.
    m_lean = approach (m_lean, m_lean_goal, dt, .113f * u::s);
    const auto lean = scaled (m_lean, whole - ready) +
                      scaled (.37f * side, ready) - scaled (.62f * side, ribs) +
                      scaled (.19f * side, share (p.adjustment));
    p.fore = approach (p.fore, mov::clamp_control (lean), dt, .41f * u::s);

    // Fixations last through the head turn. The eye residual is the
    // difference between the orientation sought and the one reached.
    // A close pass interrupts a quiet look across the landscape.
    if (busy || d.threat > .04f * whole || ready > .47f * whole) {
      m_fixation = m_pitch = {};
      m_dwell = 1.47f * u::s;
    } else if ((m_dwell -= dt) <= seconds_t {}) {
      if (m_fixation == radians_t {}) {
        const auto sign =
          between (m_balance_seed, -side, side) > .24f * p.support ? 1 : -1;
        m_fixation =
          sign * between (m_balance_seed, .14f * u::rad, .34f * u::rad);
        m_pitch = between (m_balance_seed, -.139f * u::rad, .082f * u::rad);
        m_dwell = between (m_balance_seed, 1.04f * u::s, 2.8f * u::s);
      } else {
        m_fixation = m_pitch = {};
        m_dwell = between (m_balance_seed, 1.97f * u::s, 5.45f * u::s);
      }
    }
    const auto target =
      !busy && d.threat > .04f * whole
        ? std::clamp<radians_t> (d.notice, -.46f * u::rad, .46f * u::rad)
        : m_fixation;
    p.attention = approach (p.attention, target, dt, .029f * u::s);
    m_orient = approach (m_orient, p.attention, dt, .094f * u::s);
    p.head_turn = approach (p.head_turn, .80f * m_orient, dt, .115f * u::s);
    // The vertical turn needs the same ease-in as the horizontal one.
    // A single pole lets the chin start at maximum speed on a new look.
    m_nod = approach (m_nod, m_pitch, dt, .086f * u::s);
    p.head_pitch = approach (p.head_pitch, m_nod, dt, .139f * u::s);
    p.chest_turn =
      approach (p.chest_turn, .32f * p.head_turn, dt, .286f * u::s);
  }

  void Physiology::breathe (seconds_t dt, bool held, proportion_t rest) {
    using namespace physiology_detail;
    using mov::clamp_proportion;
    auto& p = m_pose;
    const auto gasping =
      held ? proportion_t {}
           : clamp_proportion (1.24f * m_air_debt + .41f * m_alarm +
                               .75f * scaled (m_work, m_spent));
    p.gasp = approach (p.gasp,
                       weight (gasping),
                       dt,
                       (weight (gasping) > p.gasp ? .13f : 1.2f) * u::s);
    const auto gasp = share (p.gasp);
    // Separate quick changes in cadence from the slower change in
    // excursion. Nicolò et al., doi:10.14814/phy2.13908. Gains and
    // timings throughout are tuned to read in a gameplay shot.
    // Small differences between successive breaths. Choose at a cycle
    // boundary, not per tick, so cadence, ribs and sound vary together.
    const auto colour = (m_breath_seed >> 16) * 0x1p-16f * whole;
    const auto rate = 14.f / minute - scaled (3.f / minute, rest) +
                      scaled (15.f / minute, m_work) +
                      scaled (9.f / minute, m_demand) +
                      scaled (8.f / minute, share (p.arousal)) +
                      scaled (4.f / minute, m_spent + gasp) +
                      scaled (17.f / minute, m_air_debt);
    const auto tempo = scaled (rate, .92f * whole + .16f * colour);
    m_respiration = approach (
      m_respiration, tempo, dt, (tempo > m_respiration ? .65f : 2.7f) * u::s);
    p.breath_rate = held ? per_second_t {} : m_respiration;
    p.inhale = p.exhale = {};
    if (held) {
      // Seal the airway at the current volume, without a sudden last
      // breath or advancing a hidden oscillator while submerged.
      p.held = true;
      return;
    }
    if (p.held) {
      p.breath_phase = {};
      m_first_fraction = quantity_cast<proportion> (p.breath / p.depth);
    }
    if (cycle (p.breath_phase, p.breath_rate, dt) || p.held) {
      // Choose the envelope once per breath. Changing its boundaries
      // mid-stroke would pull air out of a chest that was still filling.
      if (!p.held)
        m_first_fraction = {};
      advance_seed (m_breath_seed);
      const auto stretch = (m_breath_seed & 65535) * 0x1p-16f * whole;
      m_inhale_end =
        .315f * whole + .09f * stretch + .073f * m_work - .11f * gasping;
      m_exhale_end =
        .815f * whole + .034f * colour +
        .14f * clamp_proportion (m_work + .62f * m_demand + gasping);
    }
    const auto depth = clamp_proportion (
      .26f * whole - .04f * colour - .034f * rest + .11f * m_work +
      .46f * m_demand + .10f * share (p.arousal) + .17f * gasp +
      .56f * m_air_debt);
    // Ease into the first intake after a hold. Preserve both the absolute
    // volume and its fraction of the chest excursion at the join. Otherwise
    // the normalized shoulder lift drops just as the gasp starts.
    const auto filling = p.breath_phase < m_inhale_end;
    const auto first = filling && m_first_fraction > proportion_t {};
    if (!p.held && !(first && weight (depth) < p.depth))
      p.depth = approach (
        p.depth,
        weight (depth),
        first ? scaled (dt, std::min (whole, 12.f * p.breath_phase)) : dt,
        weight (depth) < p.depth
          ? 4.1f * u::s
          : .18f * u::s + scaled (1.7f * u::s, whole - gasping));
    p.held = false;
    if (filling) {
      const auto t = quantity_cast<proportion> (p.breath_phase / m_inhale_end);
      p.inhale = weight (scaled (4.f * t, whole - t));
      p.breath = scaled (p.depth,
                         m_first_fraction +
                           scaled (whole - m_first_fraction, smooth (t)));
    } else if (p.breath_phase < m_exhale_end) {
      // Passive recoil moves more air early in expiration. The last
      // fraction of each quiet cycle is a still, empty pause.
      const auto t = quantity_cast<proportion> (
        (p.breath_phase - m_inhale_end) / (m_exhale_end - m_inhale_end));
      const auto left = whole - t;
      const auto square = scaled (left, left);
      p.exhale = weight (scaled (6.75f * t, square));
      p.breath =
        scaled (p.depth, scaled (scaled (square, left), whole + 3.f * t));
    } else {
      p.breath = {};
    }
  }

  void Physiology::heartbeat (seconds_t dt, bool sauna, proportion_t rest) {
    using namespace physiology_detail;
    auto& p = m_pose;
    auto rate = (sauna ? 73.f : 66.f) / minute - scaled (9.f / minute, rest) +
                scaled (57.f / minute, m_work) +
                scaled (31.f / minute, m_demand) +
                scaled (27.f / minute, share (p.arousal)) +
                scaled (7.f / minute, m_spent) + scaled (4.f / minute, m_chill);
    // Facial immersion slows the pulse later in the hold (PMID 24368150).
    if (p.held) {
      const auto dive = mov::clamp_proportion (2.f * m_air_debt - .36f * whole);
      rate -= scaled (.24f * rate + 6.f / minute, dive);
    }
    m_heart = approach (m_heart,
                        rate,
                        dt,
                        (rate > m_heart ? 4.8f
                         : p.held       ? 3.f
                                        : 12.f) *
                          u::s);
    // A little inspiratory acceleration, fading with effort (PMID 10901389).
    const auto respiratory = scaled (3.f / minute, share (p.inhale)) -
                             scaled (2.25f / minute, share (p.exhale));
    p.heart_rate = m_heart + scaled (respiratory, whole - m_work);
    cycle (p.heart_phase, p.heart_rate, dt);
    p.pulse = weight (pulse_wave (p.heart_phase));
  }

  void Physiology::reserves () {
    using namespace physiology_detail;
    m_pose.stamina = weight (whole - m_spent);
    m_pose.fatigue =
      weight (.59f * m_tired + .31f * m_spent + .10f * share (m_pose.hunger));
  }

  void Physiology::eat (proportion_t portion) {
    using namespace physiology_detail;
    const auto meal = mov::clamp_proportion (portion);
    m_pose.hunger =
      std::max (blend_weight_t {}, m_pose.hunger - weight (.62f * meal));
    m_spent -= scaled (.17f * m_spent, meal);
    relieve (.81f * meal);
    reserves ();
  }

  void Physiology::relieve (proportion_t reward) {
    m_relief = std::max (m_relief, mov::clamp_proportion (reward));
  }

  void Physiology::sleep (seconds_t skipped) {
    using namespace physiology_detail;
    if (!(skipped > seconds_t {}))
      return;
    // Advance only the long reservoirs on the world clock. This exact
    // decay works for a single skip and a continuously accelerated night.
    m_spent = approach (m_spent, proportion_t {}, skipped, .35f * hour);
    m_tired = approach (m_tired, proportion_t {}, skipped, 3.f * hour);
    m_rested = approach (m_rested, whole, skipped, 2.7f * hour);
    m_pose.sauna_need =
      approach (m_pose.sauna_need, blend_weight_t {}, skipped, 6.f * hour);
    m_pose.hunger =
      approach (m_pose.hunger, weight (whole), skipped, 34.f * hour);
    reserves ();
  }
}
