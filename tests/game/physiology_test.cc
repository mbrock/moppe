#include <moppe/shared/physiology.hh>

#include <tests/test.hh>

#include <algorithm>
#include <array>

namespace moppe::game::physiology_tests {
  constexpr auto full = 1.f * proportion[one];
  constexpr auto strong = 1.f * blend_weight[one];
  constexpr auto minute = 60.f * u::s;
  constexpr auto tick = (1.f / 120.f) * u::s;

  auto visible (const BodyPose& p) {
    return std::array { p.breath,
                        p.depth,
                        p.inhale,
                        p.exhale,
                        p.gasp,
                        p.pulse,
                        p.tension,
                        p.arousal,
                        p.stamina,
                        p.fatigue,
                        p.hunger,
                        p.sauna_need,
                        p.ease,
                        p.posture.adjustment,
                        p.posture.readiness };
  }

  MOPPE_TEST (the_loaded_leg_releases_after_quiet_intervals) {
    Physiology body;
    constexpr auto side = 1.f * control_signal[one];
    auto old = body.pose ().posture;
    int shifts = 0, quiet = 0;
    auto shortest = minute, longest = seconds_t {}, elapsed = seconds_t {};
    for (int i = 0; i < 60 * 120; ++i) {
      body.step (tick, {});
      const auto p = body.pose ().posture;
      elapsed += tick;
      quiet += p.adjustment < .08f * strong;
      MOPPE_CHECK (abs (p.support) < .8f * side);
      MOPPE_CHECK (abs (p.support - old.support) < .016f * side);
      if ((old.support < control_signal_t {}) !=
          (p.support < control_signal_t {})) {
        MOPPE_CHECK (p.adjustment > .65f * strong);
        if (shifts > 0) {
          shortest = std::min (shortest, elapsed);
          longest = std::max (longest, elapsed);
        }
        ++shifts;
        elapsed = {};
      }
      old = p;
    }
    MOPPE_CHECK (shifts >= 6 && shifts <= 14);
    MOPPE_CHECK (longest - shortest > 1.f * u::s);
    MOPPE_CHECK (quiet > 35 * 120);
  }

  MOPPE_TEST (new_fixations_and_lean_targets_start_without_a_kick) {
    Physiology body;
    auto old = body.pose ().posture;
    radians_t pitch_step {}, most {};
    control_signal_t lean_step {};
    for (int i = 0; i < 60 * 120; ++i) {
      body.step (tick, {});
      const auto p = body.pose ().posture;
      const auto pitch = p.head_pitch - old.head_pitch;
      const auto lean = p.fore - old.fore;
      MOPPE_CHECK (abs (pitch - pitch_step) < .001f * u::rad);
      MOPPE_CHECK (abs (lean - lean_step) < .0016f * control_signal[one]);
      most = std::max (most, abs (p.head_pitch));
      pitch_step = pitch;
      lean_step = lean;
      old = p;
    }
    MOPPE_CHECK (most > .05f * u::rad);
  }

  MOPPE_TEST (balance_reads_the_last_foot_the_breath_and_the_ground) {
    constexpr auto side = 1.f * control_signal[one];
    Physiology breathing;
    breathing.step (.4f * u::s, {});
    const auto early = breathing.pose ();
    breathing.step (1.2f * u::s, {});
    const auto late = breathing.pose ();
    MOPPE_CHECK (late.breath > early.breath);
    MOPPE_CHECK (late.posture.fore < early.posture.fore - .05f * side);
    for (int sign : { -1, 1 }) {
      Physiology body;
      body.step (3.f * u::s, { .moving = true, .planted = sign * side });
      auto steep = body;
      body.step (1.8f * u::s, {});
      steep.step (1.8f * u::s, { .downhill = sign * .50f * side });
      const auto support = sign * body.pose ().posture.support;
      MOPPE_CHECK (support > .41f * side);
      MOPPE_CHECK (abs (steep.pose ().posture.support) < support);
      body.step (1.8f * u::s, { .threat = full });
      MOPPE_CHECK (body.pose ().posture.readiness > .88f * strong);
      MOPPE_CHECK (abs (body.pose ().posture.support) < .11f * side);
    }
  }

  MOPPE_TEST (a_close_pass_orients_eyes_then_head_then_chest) {
    Physiology body;
    const BodyDrive passing { .threat = full, .notice = .37f * u::rad };
    body.step (.067f * u::s, passing);
    const auto first = body.pose ().posture;
    MOPPE_CHECK (first.attention > .30f * u::rad);
    MOPPE_CHECK (first.head_turn < .05f * u::rad);
    MOPPE_CHECK (first.chest_turn < .005f * u::rad);
    body.step (.44f * u::s, passing);
    const auto next = body.pose ().posture;
    MOPPE_CHECK (next.head_turn > .24f * u::rad);
    MOPPE_CHECK (next.chest_turn > .035f * u::rad);
    MOPPE_CHECK (next.chest_turn < .10f * u::rad);
    body.step (2.f * u::s, { .moving = true });
    const auto release = body.pose ().posture;
    MOPPE_CHECK (abs (release.attention) < .001f * u::rad);
    MOPPE_CHECK (abs (release.head_turn) < .001f * u::rad);
    MOPPE_CHECK (abs (release.chest_turn) < .001f * u::rad);
  }

  MOPPE_TEST (rest_has_distinct_inhale_recoil_pause_and_pulse) {
    Physiology body;
    MOPPE_CHECK (!BodyPose {}.active);
    auto old = body.pose ();
    MOPPE_CHECK (old.active && !old.held);
    MOPPE_CHECK (old.breath_rate == 14.f / minute);
    MOPPE_CHECK (old.heart_rate == 66.f / minute);
    int breaths = 0, beats = 0, pauses = 0, pulses = 0;
    for (int i = 0; i < 120 * 60; ++i) {
      body.step (tick, {});
      const auto p = body.pose ();
      breaths += p.breath_phase < old.breath_phase;
      beats += p.heart_phase < old.heart_phase;
      pulses += p.pulse > .8f * strong && old.pulse <= .8f * strong;
      MOPPE_CHECK (p.inhale == blend_weight_t {} ||
                   p.exhale == blend_weight_t {});
      if (p.inhale > .9f * strong)
        MOPPE_CHECK (p.heart_rate > 68.f / minute);
      if (p.exhale > .9f * strong)
        MOPPE_CHECK (p.heart_rate < 65.f / minute);
      if (p.breath_phase > .85f * full) {
        MOPPE_CHECK (p.breath == blend_weight_t {});
        ++pauses;
      }
      MOPPE_CHECK (abs (p.breath - old.breath) < .003f * strong);
      old = p;
    }
    // The final sample can land either side of the wrap.
    MOPPE_CHECK (breaths >= 13 && breaths <= 14);
    MOPPE_CHECK (beats >= 65 && beats <= 67);
    MOPPE_CHECK (pulses >= 65 && pulses <= 67);
    MOPPE_CHECK (pauses > 120 * 7);
  }

  MOPPE_TEST (effort_changes_tempo_before_depth_then_leaves_a_recovery_tail) {
    Physiology body;
    const BodyDrive run { .effort = .88f * full };
    body.step (2.f * u::s, run);
    const auto start = body.pose ();
    MOPPE_CHECK (start.breath_rate > 25.f / minute);
    MOPPE_CHECK (start.depth < .45f * strong);
    body.step (18.f * u::s, run);
    const auto peak = body.pose ();
    MOPPE_CHECK (peak.breath_rate > 36.f / minute);
    MOPPE_CHECK (peak.heart_rate > 140.f / minute);
    MOPPE_CHECK (peak.depth > .72f * strong);
    body.step (4.f * u::s, {});
    const auto recovery = body.pose ();
    MOPPE_CHECK (recovery.breath_rate < peak.breath_rate);
    MOPPE_CHECK (recovery.heart_rate > 120.f / minute);
    MOPPE_CHECK (recovery.depth > .58f * strong);
    body.step (80.f * u::s, {});
    const auto settled = body.pose ();
    MOPPE_CHECK (settled.heart_rate < 75.f / minute);
    MOPPE_CHECK (settled.stamina > peak.stamina);
    MOPPE_CHECK (settled.fatigue > blend_weight_t {});
  }

  MOPPE_TEST (a_landing_braces_then_releases_before_alarm_subsides) {
    Physiology body;
    body.step (.3f * u::s, { .impact = full });
    const auto jolt = body.pose ();
    MOPPE_CHECK (jolt.tension > .60f * strong);
    MOPPE_CHECK (jolt.tension > jolt.arousal);
    body.step (2.f * u::s, {});
    MOPPE_CHECK (body.pose ().tension < body.pose ().arousal);
    body.step (1.f * u::s, { .threat = full, .turning = full });
    MOPPE_CHECK (body.pose ().tension > .90f * strong);
    MOPPE_CHECK (body.pose ().arousal > .75f * strong);
  }

  MOPPE_TEST (a_dive_seals_the_chest_then_resumes_from_the_held_volume) {
    Physiology body;
    body.step (1.2f * u::s, {});
    const auto before = body.pose ();
    body.step (24.f * u::s, { .submerged = true });
    const auto held = body.pose ();
    MOPPE_CHECK (held.held && held.breath_rate == per_second_t {});
    MOPPE_CHECK (held.breath_phase == before.breath_phase);
    MOPPE_CHECK (held.breath == before.breath);
    MOPPE_CHECK (held.inhale == blend_weight_t {});
    MOPPE_CHECK (held.exhale == blend_weight_t {});
    MOPPE_CHECK (held.heart_rate < 60.f / minute);
    body.step (tick, {});
    MOPPE_CHECK (!body.pose ().held);
    MOPPE_CHECK (abs (body.pose ().breath - held.breath) < .002f * strong);
    MOPPE_CHECK (body.pose ().breath / body.pose ().depth >=
                 held.breath / held.depth);
    body.step (.4f * u::s, {});
    MOPPE_CHECK (body.pose ().gasp > .8f * strong);
    MOPPE_CHECK (body.pose ().breath > .6f * strong);
    body.step (20.f * u::s, {});
    MOPPE_CHECK (body.pose ().gasp < .08f * strong);
    MOPPE_CHECK (body.pose ().heart_rate > held.heart_rate);
  }

  MOPPE_TEST (comfort_arrives_over_time_lingers_then_yields_to_alarm) {
    Physiology body;
    const auto before = body.pose ().ease;
    body.relieve (full);
    MOPPE_CHECK (body.pose ().ease == before);
    body.step (1.f * u::s, {});
    MOPPE_CHECK (body.pose ().ease > .7f * strong);
    auto uneasy = body;
    body.step (4.f * u::s, {});
    MOPPE_CHECK (body.pose ().ease > .35f * strong);
    uneasy.step (1.f * u::s, { .threat = full, .impact = full });
    MOPPE_CHECK (uneasy.pose ().ease < .14f * strong);
    body.step (29.f * u::s, {});
    MOPPE_CHECK (abs (body.pose ().ease - before) < .003f * strong);

    auto dinner = body, fire = body, steam = body;
    dinner.eat (.5f * full);
    dinner.step (1.f * u::s, {});
    fire.step (1.f * u::s, { .warmth = full });
    steam.step (1.f * u::s, { .sauna = true });
    MOPPE_CHECK (dinner.pose ().ease > .32f * strong);
    MOPPE_CHECK (fire.pose ().ease > .24f * strong);
    MOPPE_CHECK (steam.pose ().ease > fire.pose ().ease);

    body.sleep (8.f * 60.f * minute);
    body.step (4.f * u::s, { .sleeping = true });
    MOPPE_CHECK (body.pose ().ease < .2f * strong);
    body.step (1.f * u::s, {});
    MOPPE_CHECK (body.pose ().ease > .55f * strong);
  }

  MOPPE_TEST (cold_wet_work_calls_for_steam_and_a_meal) {
    Physiology body;
    body.step (60.f * u::s,
               { .effort = .9f * full, .wetness = full, .cold = full });
    const auto cold = body.pose ();
    MOPPE_CHECK (cold.sauna_need > .6f * strong);
    MOPPE_CHECK (cold.hunger > .05f * strong);
    body.eat (.5f * full);
    MOPPE_CHECK (body.pose ().hunger < cold.hunger);
    MOPPE_CHECK (body.pose ().stamina > cold.stamina);
    auto fire = body, steam = body;
    body.step (20.f * u::s, { .rest = full });
    fire.step (20.f * u::s, { .warmth = full, .rest = full });
    steam.step (20.f * u::s, { .rest = full, .sauna = true });
    MOPPE_CHECK (fire.pose ().sauna_need < body.pose ().sauna_need);
    MOPPE_CHECK (steam.pose ().sauna_need < fire.pose ().sauna_need);
    MOPPE_CHECK (steam.pose ().sauna_need < .06f * strong);
    MOPPE_CHECK (steam.pose ().tension < fire.pose ().tension);
    MOPPE_CHECK (fire.pose ().tension < body.pose ().tension);
  }

  MOPPE_TEST (food_and_sleep_change_tone_at_the_same_load) {
    // Both wake from the same night. Eating changes the target, but
    // must not change the current pose or reset either rhythm.
    Physiology hungry;
    hungry.sleep (11.f * 60.f * minute);
    hungry.step (5.f * u::s, {});
    auto fed = hungry;
    fed.eat (full);
    MOPPE_CHECK (fed.pose ().tension == hungry.pose ().tension);
    MOPPE_CHECK (fed.pose ().heart_phase == hungry.pose ().heart_phase);
    MOPPE_CHECK (fed.pose ().breath_phase == hungry.pose ().breath_phase);
    fed.step (4.f * u::s, {});
    hungry.step (4.f * u::s, {});
    MOPPE_CHECK (fed.pose ().tension + .015f * strong < hungry.pose ().tension);

    // Two well-fed hikers, one after a long climb. Allow breathing,
    // alarm and the short reserves to recover before lifting a load.
    Physiology tired;
    tired.step (4.f * minute, { .effort = .94f * full });
    auto rested = tired;
    rested.sleep (10.f * 60.f * minute);
    for (auto* wearer : { &tired, &rested }) {
      wearer->step (90.f * u::s, { .warmth = full, .rest = full });
      wearer->eat (full);
      wearer->step (6.f * u::s, { .load = .84f * full });
    }
    MOPPE_CHECK (tired.pose ().fatigue > rested.pose ().fatigue);
    MOPPE_CHECK (tired.pose ().tension >
                 rested.pose ().tension + .012f * strong);
  }

  MOPPE_TEST (body_checkpoint_and_frame_rates_preserve_oscillators) {
    Physiology original;
    original.step (2.31f * u::s, { .effort = full, .load = .8f * full });
    auto restored = original;
    restored.step ({}, { .impact = full, .submerged = true });
    restored.sleep ({});
    MOPPE_CHECK (visible (original.pose ()) == visible (restored.pose ()));
    const auto replay = [] (Physiology body, int fps) {
      for (int i = 0; i < 6 * fps; ++i)
        body.step ((1.f / fps) * u::s,
                   { .turning = .23f * full,
                     .impact = i == 0 ? full : proportion_t {},
                     .submerged = i < fps });
      return body.pose ();
    };
    const auto live = replay (original, 120);
    for (int fps : { 24, 30, 60, 120 }) {
      const auto shot = replay (restored, fps);
      MOPPE_CHECK (shot.heart_phase == live.heart_phase);
      MOPPE_CHECK (shot.breath_phase == live.breath_phase);
      MOPPE_CHECK (visible (shot) == visible (live));
      MOPPE_CHECK (shot.posture.support == live.posture.support);
      MOPPE_CHECK (shot.posture.fore == live.posture.fore);
      MOPPE_CHECK (shot.posture.attention == live.posture.attention);
      MOPPE_CHECK (shot.posture.head_turn == live.posture.head_turn);
      MOPPE_CHECK (shot.posture.head_pitch == live.posture.head_pitch);
      MOPPE_CHECK (shot.posture.chest_turn == live.posture.chest_turn);
    }
  }

  MOPPE_TEST (a_fast_forward_night_keeps_breathing_on_the_play_clock) {
    Physiology tired;
    tired.step (4.f * minute, { .effort = .8f * full, .wetness = full });
    const auto night = [&] (int fps) {
      auto body = tired;
      for (int i = 0; i < 24 * fps; ++i) {
        body.step ((1.f / fps) * u::s, { .sleeping = true });
        body.sleep ((1200.f / fps) * u::s);
      }
      return body.pose ();
    };
    const auto a = night (30);
    const auto b = night (120);
    MOPPE_CHECK (a.fatigue < tired.pose ().fatigue * .25f);
    MOPPE_CHECK (a.hunger > tired.pose ().hunger);
    MOPPE_CHECK (abs (a.hunger - b.hunger) < .001f * strong);
    MOPPE_CHECK (abs (a.fatigue - b.fatigue) < .001f * strong);
    MOPPE_CHECK (abs (a.sauna_need - b.sauna_need) < .001f * strong);
    MOPPE_CHECK (abs (a.heart_phase - b.heart_phase) < .003f * full);
    MOPPE_CHECK (abs (a.breath_phase - b.breath_phase) < .003f * full);
  }
}
