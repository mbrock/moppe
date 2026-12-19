#ifndef MOPPE_GAME_PHYSIOLOGY_HH
#define MOPPE_GAME_PHYSIOLOGY_HH

#include <moppe/gfx/math.hh>

#include <cstdint>

namespace moppe::game {
  // Demand on the actor, sampled once per simulation tick. Proportions
  // span 0..1. Impact is an impulse, other drives can be held indefinitely.
  struct BodyDrive {
    proportion_t effort {}, load {}, threat {}, turning {}, impact {};
    proportion_t wetness {}, cold {}, warmth {}, rest {};
    bool submerged = false;
    bool sleeping = false;
    bool sauna = false;
    // Positive on the right. The last firmly loaded foot remains a
    // support when motion ends. Notice is the bearing of a close pass.
    bool moving = false;
    control_signal_t planted {}, downhill {};
    radians_t notice {};
  };

  // The actor's resting support and orientation, relative to their
  // deliberate motion. Positive is right, forward and up respectively.
  struct Posture {
    control_signal_t support {}, fore {};
    blend_weight_t adjustment {}, readiness {};
    radians_t attention {}, head_turn {}, head_pitch {}, chest_turn {};
  };

  // Animation signals. Phase runs from 0 to 1, starting at inspiration
  // or systole. Rates are cycles per play second. Breath is the current
  // excursion (0..depth), inhale and exhale are separate flow envelopes.
  struct BodyPose {
    bool active = false;
    bool held = false;
    proportion_t breath_phase {}, heart_phase {};
    per_second_t breath_rate {}, heart_rate {};
    blend_weight_t breath {}, depth {}, inhale {}, exhale {}, gasp {};
    blend_weight_t pulse {}, tension {}, arousal {}, ease {};
    blend_weight_t stamina {}, fatigue {}, hunger {}, sauna_need {};
    Posture posture {};
  };

  // A checkpoint is a value copy including both oscillators and their
  // histories. Sampling can be repeated freely across draw passes.
  class Physiology {
  public:
    Physiology ();
    void step (seconds_t dt, const BodyDrive& drive);
    BodyPose pose () const {
      return m_pose;
    }

    // One full portion is a meal. Sleep takes the duration of a skipped
    // night in world seconds. Ordinary ticks always use play seconds.
    void eat (proportion_t portion);
    void sleep (seconds_t skipped);
    // A catch, a welcome discovery, or the end of a little ordeal.
    // The expression develops on the next ticks and lingers for seconds.
    void relieve (proportion_t reward);

  private:
    BodyPose m_pose {};
    proportion_t m_work {}, m_demand {}, m_alarm {}, m_air_debt {};
    proportion_t m_chill {}, m_tired {}, m_spent {};
    proportion_t m_relief {}, m_rested {};
    bool m_in_sauna = false;
    proportion_t m_inhale_end {}, m_exhale_end {};
    proportion_t m_first_fraction {};
    std::uint32_t m_breath_seed = 0x80007e31;
    per_second_t m_heart {}, m_respiration {};

    // Demand on the loaded side, the intended redistribution and
    // its actual, delayed effect. Independent of draw and breath RNG.
    std::uint32_t m_balance_seed = 0x72657374;
    seconds_t m_pressure {}, m_tolerance {};
    control_signal_t m_support_goal {}, m_force {}, m_lean_goal {}, m_lean {};
    seconds_t m_dwell {};
    radians_t m_fixation {}, m_pitch {}, m_orient {}, m_nod {};

    void advance (seconds_t dt, const BodyDrive& drive);
    void breathe (seconds_t dt, bool held, proportion_t rest);
    void heartbeat (seconds_t dt, bool sauna, proportion_t rest);
    void rebalance (seconds_t dt, const BodyDrive& drive);
    void reserves ();
  };
}

#endif
