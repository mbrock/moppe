#include <moppe/nhal/presentation.hh>
#include <moppe/render/dynamic_resolution.hh>

#include <tests/test.hh>

#include <set>

namespace {
  using namespace moppe;
  using render::DynamicResolution;

  // A frame whose GPU time is partly fixed and partly the scene's pixels.
  struct GpuLoad {
    float fixed_ms, scene_ms;

    seconds_t frame (const DynamicResolution& dynamic) const {
      const float share = dynamic.share ().numerical_value_in (one);
      return seconds ((fixed_ms + scene_ms * share * share) * 0.001f);
    }
  };

  const seconds_t sixtieth = seconds (1.0f / 60.0f);

  // Runs `frames` frames and returns every share the last hundred drew at.
  std::set<float>
  play (DynamicResolution& dynamic, const GpuLoad& machine, int frames) {
    std::set<float> late;
    for (int frame = 0; frame < frames; ++frame) {
      dynamic.observe (machine.frame (dynamic), sixtieth);
      if (frame >= frames - 100)
        late.insert (dynamic.share ().numerical_value_in (one));
    }
    return late;
  }
}

MOPPE_TEST (dynamic_resolution_leaves_a_frame_within_its_budget_alone) {
  DynamicResolution dynamic;
  const std::set<float> late = play (dynamic, { 4.0f, 8.0f }, 600);
  MOPPE_CHECK (late == std::set<float> { 1.0f });
}

MOPPE_TEST (dynamic_resolution_sheds_pixels_until_the_frame_fits) {
  // The second view costs 17.75 ms even at half size: stopping there
  // cannot hold 60 fps, though a smaller scene still fits comfortably.
  for (const GpuLoad machine :
       { GpuLoad { 7.0f, 13.0f }, GpuLoad { 8.0f, 39.0f } }) {
    DynamicResolution dynamic;
    const std::set<float> late = play (dynamic, machine, 600);
    // It settles on one step, inside the budget, without hunting.
    MOPPE_CHECK (late.size () == 1);
    MOPPE_CHECK (*late.begin () < 1.0f);
    const float budget_ms =
      1000.0f / 60.0f * DynamicResolution::headroom.numerical_value_in (one);
    const float settled_ms = seconds_value (machine.frame (dynamic)) * 1000.0f;
    MOPPE_CHECK (settled_ms <= budget_ms);
    MOPPE_CHECK (settled_ms >= budget_ms * 0.80f);
  }
}

MOPPE_TEST (dynamic_resolution_stops_at_three_eighths_size) {
  DynamicResolution dynamic;
  const std::set<float> late = play (dynamic, { 30.0f, 30.0f }, 600);
  MOPPE_CHECK (late == std::set<float> { 0.375f });
}

MOPPE_TEST (dynamic_resolution_respects_a_raised_floor) {
  DynamicResolution dynamic;
  const proportion_t floor = (2.0f / 3.0f) * proportion[one];
  const float expected = 22.0f / 32.0f;
  for (int frame = 0; frame < 400; ++frame)
    dynamic.observe (seconds (0.040f), sixtieth, floor);
  MOPPE_CHECK_NEAR (dynamic.share ().numerical_value_in (one), expected, 1e-6f);

  // Raising the floor lifts a share that was already below it.
  DynamicResolution low;
  play (low, { 30.0f, 30.0f }, 400);
  MOPPE_CHECK (low.share () < floor);
  low.observe (seconds (0.0f), sixtieth, floor);
  MOPPE_CHECK_NEAR (low.share ().numerical_value_in (one), expected, 1e-6f);
}

MOPPE_TEST (dynamic_resolution_spends_steady_headroom_without_hunting) {
  const auto floor = 22.f / 32.f * proportion[one];
  const auto next = 23.f / 32.f * proportion[one];
  for (const auto cost : { seconds (.0145f), seconds (.017f) }) {
    DynamicResolution dynamic;
    const auto feed = [&] (seconds_t time, int frames) {
      for (int i = 0; i < frames; ++i)
        dynamic.observe (time, sixtieth, floor);
    };
    feed (seconds (.025f), 200);
    MOPPE_CHECK (dynamic.share () == floor);
    // 14 ms sits in the band but cannot buy another step at this size.
    feed (seconds (.014f), 120);
    MOPPE_CHECK (dynamic.share () == floor);
    dynamic.pause ();
    feed (seconds (.0135f),
          DynamicResolution::in_flight + 3 * DynamicResolution::window);
    MOPPE_CHECK (dynamic.share () == floor);
    feed (seconds (.0135f), DynamicResolution::window);
    MOPPE_CHECK (dynamic.share () == next);
    // A detail threshold may make this step more expensive than its
    // extra pixels predicted. The controller must not keep retrying.
    const auto expected = cost > seconds (.015f) ? floor : next;
    for (int i = 0; i < 400; ++i) {
      feed (dynamic.share () == floor ? seconds (.0135f) : cost, 1);
      if (i > 40)
        MOPPE_CHECK (dynamic.share () == expected);
    }
    dynamic.pause ();
    feed (seconds (.0135f),
          DynamicResolution::in_flight + 4 * DynamicResolution::window);
    MOPPE_CHECK (dynamic.share () >= next);
  }
}

MOPPE_TEST (resolution_pressure_needs_sustained_load_at_the_floor) {
  DynamicResolution dynamic;
  const auto full = 1.f * proportion[one];
  const auto window = [&] (float ms) {
    for (int i = 0; i < DynamicResolution::window; ++i)
      dynamic.observe (seconds (ms * .001f), sixtieth, full);
  };
  window (19);
  MOPPE_CHECK (!dynamic.under_pressure ());
  window (13);
  window (19);
  MOPPE_CHECK (!dynamic.under_pressure ());
  window (19);
  MOPPE_CHECK (dynamic.under_pressure ());
  for (int i = 0; i < 12; ++i)
    window (13);
  MOPPE_CHECK (dynamic.under_pressure ());
  for (int i = 0; i < 7; ++i)
    window (9);
  MOPPE_CHECK (dynamic.under_pressure ());
  dynamic.pause ();
  window (9);
  MOPPE_CHECK (dynamic.under_pressure ());
  for (int i = 0; i < 8; ++i)
    window (9);
  MOPPE_CHECK (!dynamic.under_pressure ());
}

MOPPE_TEST (resolution_pressure_preserves_the_hardware_input_floor) {
  DynamicResolution dynamic;
  const auto floor = 0.68f * proportion[one];
  for (int i = 0; i < 400; ++i)
    dynamic.observe (seconds (.027f), sixtieth, floor);
  MOPPE_CHECK (dynamic.under_pressure ());
  MOPPE_CHECK (dynamic.share () >= floor);
  play (dynamic, { 3.0f, 4.0f }, 400);
  MOPPE_CHECK (!dynamic.under_pressure ());
}

MOPPE_TEST (a_costly_scaler_yields_before_a_second_resolution_drop) {
  DynamicResolution dynamic;
  const auto floor = 0.6875f * proportion[one];
  const auto busy = [&] (int frames) {
    while (frames-- > 0)
      dynamic.observe (seconds (.018f), sixtieth, floor, seconds (.0025f));
  };
  busy (DynamicResolution::window);
  const auto first = dynamic.share ();
  MOPPE_CHECK (first < 1.f * proportion[one]);
  MOPPE_CHECK (first > floor);
  MOPPE_CHECK (!dynamic.under_pressure ());
  busy (DynamicResolution::in_flight + DynamicResolution::window - 1);
  MOPPE_CHECK (!dynamic.under_pressure ());
  busy (1);
  MOPPE_CHECK (dynamic.under_pressure ());
  MOPPE_CHECK (dynamic.share () == first);

  // Frames submitted before the change cannot cause another step.
  busy (DynamicResolution::in_flight);
  MOPPE_CHECK (dynamic.share () == first);
  // A genuinely expensive scene can still shed pixels on the shader path.
  busy (DynamicResolution::window);
  MOPPE_CHECK (dynamic.share () < first);
  play (dynamic, { 3.0f, 4.0f }, 400);
  MOPPE_CHECK (!dynamic.under_pressure ());
}

MOPPE_TEST (a_scaler_only_yields_for_sustained_measured_cost) {
  const auto floor = 0.6875f * proportion[one];
  const auto costly = seconds (.0025f);
  const auto cheap = seconds (.001f);
  const auto run = [&] (DynamicResolution& dynamic,
                        seconds_t gpu,
                        seconds_t scaler,
                        int frames) {
    for (int i = 0; i < frames; ++i)
      dynamic.observe (gpu, sixtieth, floor, scaler);
  };
  constexpr int window = DynamicResolution::window;
  constexpr int pending = DynamicResolution::in_flight;
  const auto busy = seconds (.016f);
  DynamicResolution dynamic;
  run (dynamic, seconds (.014f), costly, window * 4);
  MOPPE_CHECK (!dynamic.under_pressure ());
  run (dynamic, busy, costly, window);
  run (dynamic, busy, cheap, pending + window);
  MOPPE_CHECK (!dynamic.under_pressure ());
  run (dynamic, busy, costly, pending + window);
  MOPPE_CHECK (!dynamic.under_pressure ());
  dynamic.pause ();
  run (dynamic, busy, costly, pending + window);
  MOPPE_CHECK (dynamic.share () > floor);
  MOPPE_CHECK (!dynamic.under_pressure ());

  // A 30 Hz device can easily afford the same upscale on a busy frame.
  DynamicResolution slower;
  for (int i = 0; i < 2 * window + pending; ++i)
    slower.observe (seconds (.032f), seconds (1.f / 30.f), floor, costly);
  MOPPE_CHECK (!slower.under_pressure ());
}

MOPPE_TEST (dynamic_resolution_returns_when_the_load_lifts) {
  DynamicResolution dynamic;
  play (dynamic, { 7.0f, 13.0f }, 600);
  MOPPE_CHECK (dynamic.share () < 1.0f * proportion[one]);
  const std::set<float> late = play (dynamic, { 3.0f, 6.0f }, 600);
  MOPPE_CHECK (late == std::set<float> { 1.0f });
}

MOPPE_TEST (dynamic_resolution_ignores_frames_without_a_time) {
  DynamicResolution dynamic;
  for (int frame = 0; frame < 100; ++frame)
    dynamic.observe (seconds (0.0f), sixtieth);
  MOPPE_CHECK (dynamic.share () == 1.0f * proportion[one]);
}

MOPPE_TEST (dynamic_resolution_does_not_take_slow_frames_for_a_slow_display) {
  // Metal can report presentations without knowing the display's refresh.
  // A missed budget must not become the next frame's more generous budget.
  nhal::PresentationClock clock;
  for (std::uint64_t frame = 1; frame <= 32; ++frame)
    clock.presented (frame, double (frame) / 30.0);
  const nhal::FrameTiming timing = clock.predict (33, 32.0 / 30.0);
  MOPPE_CHECK (timing.predicted);

  DynamicResolution dynamic;
  const GpuLoad machine { 7.0f, 13.0f };
  const seconds_t period =
    seconds (float (std::max (1.0 / 60.0, timing.refresh_seconds)));
  for (int frame = 0; frame < 600; ++frame)
    dynamic.observe (machine.frame (dynamic), period);
  MOPPE_CHECK (dynamic.share () < 1.0f * proportion[one]);
  MOPPE_CHECK (machine.frame (dynamic) <=
               sixtieth * DynamicResolution::headroom);

  // A display that really is 30 Hz still gives the GPU its full period.
  clock.set_refresh (1.0 / 30.0);
  MOPPE_CHECK_NEAR (
    clock.predict (33, 32.0 / 30.0).refresh_seconds, 1.0 / 30.0, 1e-7);
}

MOPPE_TEST (adaptive_play_reduces_the_drawable_before_pacing_at_thirty) {
  DynamicResolution dynamic;
  constexpr auto full = 1.f * proportion[one];
  const auto feed = [&] (float ms, int frames) {
    for (int i = 0; i < frames; ++i)
      dynamic.observe (seconds (ms * .001f), sixtieth, full, {}, true);
  };
  constexpr auto window = DynamicResolution::window;
  constexpr auto flight = DynamicResolution::in_flight;
  feed (25, 2 * window);
  MOPPE_CHECK (dynamic.under_pressure ());
  MOPPE_CHECK (!dynamic.overloaded ());
  feed (25, flight + 2 * window);
  MOPPE_CHECK (!dynamic.overloaded ());
  feed (25, window);
  MOPPE_CHECK (dynamic.overloaded ());
  MOPPE_CHECK (!dynamic.half_rate ());

  // The host shrank the drawable. Ignore the old timings and don't
  // lock play to 30 for a single expensive frame or a near miss.
  dynamic.pause ();
  feed (25, flight);
  feed (100, 1);
  feed (15, 20 * window - 1);
  MOPPE_CHECK (!dynamic.overloaded ());
  feed (18, 20 * window);
  MOPPE_CHECK (!dynamic.half_rate ());
  feed (25, 7 * window);
  MOPPE_CHECK (!dynamic.half_rate ());
  feed (25, window);
  MOPPE_CHECK (dynamic.half_rate ());
  feed (18, flight + 3 * window);
  MOPPE_CHECK (dynamic.half_rate ());
  feed (20, 10 * window);
  MOPPE_CHECK (dynamic.half_rate ());
  feed (15, 4 * window);
  MOPPE_CHECK (!dynamic.half_rate ());
  MOPPE_CHECK (!dynamic.overloaded ());
}

MOPPE_TEST (adaptive_play_returns_to_sixty_when_the_scene_gets_cheaper) {
  DynamicResolution dynamic;
  const auto floor = .5f * proportion[one];
  const auto feed = [&] (GpuLoad load, int frames) {
    while (frames-- > 0)
      dynamic.observe (load.frame (dynamic), sixtieth, floor, {}, true);
  };
  feed ({ 5.f, 68.f }, 300);
  MOPPE_CHECK (dynamic.half_rate ());
  MOPPE_CHECK (dynamic.share () == .5625f * proportion[one]);
  // Costs 15 ms at the floor, just under 19 ms at the raised share.
  feed ({ 0.f, 60.f }, 200);
  MOPPE_CHECK (!dynamic.half_rate ());
  MOPPE_CHECK (dynamic.share () == floor);
  feed ({ 3.f, 7.f }, 600);
  MOPPE_CHECK (dynamic.share () == 1.f * proportion[one]);
  MOPPE_CHECK (!dynamic.under_pressure ());

  // Ordinary resolution control alone never asks a host to pace.
  DynamicResolution fixed;
  play (fixed, { 40.f, 10.f }, 400);
  MOPPE_CHECK (!fixed.half_rate ());
}

MOPPE_TEST (adaptive_play_recovers_pixels_after_a_heavy_start) {
  DynamicResolution dynamic;
  const auto feed = [&] (GpuLoad load, int frames, int minimum) {
    while (frames-- > 0)
      dynamic.observe (load.frame (dynamic),
                       sixtieth,
                       float (minimum) / DynamicResolution::steps *
                         proportion[one],
                       {},
                       true);
  };
  // Two refreshes late even at the scaler's limit. The first step
  // reaches that limit, but does not change the resolve or cadence.
  feed ({ 29, 22 }, DynamicResolution::window, 22);
  MOPPE_CHECK (dynamic.share () == 22.f / 32.f * proportion[one]);
  MOPPE_CHECK (!dynamic.under_pressure ());
  feed ({ 29, 22 }, 50, 22);
  MOPPE_CHECK (dynamic.overloaded () && !dynamic.half_rate ());
  dynamic.pause ();
  feed ({ 18, 8 }, 60, 14);
  MOPPE_CHECK (dynamic.share () == 14.f / 32.f * proportion[one]);
  // With 8 ms of fixed costs, a 960x540 scene fits in 15 ms. Keep
  // that step through brief variations that still fit under 16 ms.
  feed ({ 8, 28 }, 250, 14);
  MOPPE_CHECK (dynamic.share () == 16.f / 32.f * proportion[one]);
  feed ({ 8.7f, 28 }, 80, 14);
  MOPPE_CHECK (dynamic.share () == 16.f / 32.f * proportion[one]);
  // More expensive pixels need the step back. Don't immediately
  // probe again just because the lower step costs less.
  feed ({ 1, 61 }, 180, 14);
  MOPPE_CHECK (dynamic.share () == 15.f / 32.f * proportion[one]);
  MOPPE_CHECK (!dynamic.half_rate ());
}

MOPPE_TEST (adaptive_play_reduces_crown_detail_only_at_the_floor) {
  DynamicResolution dynamic;
  const auto floor = 14.f / 32.f * proportion[one];
  const auto feed = [&] (float ms, int frames) {
    while (frames-- > 0)
      dynamic.observe (seconds (ms * .001f), sixtieth, floor, {}, true);
  };
  const auto detail = [&] {
    return dynamic.vegetation_limit ().numerical_value_in (one);
  };
  feed (18, 30);
  MOPPE_CHECK_NEAR (detail (), .60f, 1e-5f);
  feed (18, 250);
  MOPPE_CHECK (dynamic.share () == floor);
  MOPPE_CHECK (!dynamic.half_rate ());
  MOPPE_CHECK_NEAR (detail (), .45f, 1e-5f);
  feed (15.5f, 80);
  MOPPE_CHECK_NEAR (detail (), .45f, 1e-5f);
  feed (14, 32);
  MOPPE_CHECK_NEAR (detail (), .60f, 1e-5f);
}

MOPPE_TEST (adaptive_play_gives_small_misses_time_to_recover) {
  DynamicResolution dynamic;
  const auto full = 1.f * proportion[one];
  const auto feed = [&] (float ms, int frames) {
    while (frames-- > 0)
      dynamic.observe (seconds (ms * .001f), sixtieth, full, {}, true);
  };
  constexpr auto window = DynamicResolution::window;
  feed (17, 2 * window + DynamicResolution::in_flight);
  MOPPE_CHECK (dynamic.under_pressure ());
  feed (17, 5 * window);
  MOPPE_CHECK (!dynamic.overloaded ());
  feed (16, window);
  MOPPE_CHECK (!dynamic.overloaded ());
  feed (17, 3 * window);
  MOPPE_CHECK (dynamic.overloaded ());
  MOPPE_CHECK (!dynamic.half_rate ());
}

MOPPE_TEST (adaptive_play_remembers_a_failed_two_step_drop) {
  DynamicResolution dynamic;
  const auto floor = 22.f / 32.f * proportion[one];
  const auto feed = [&] (float ms) {
    dynamic.observe (seconds (ms * .001f), sixtieth, floor, {}, true);
  };
  for (int i = 0; i < 150; ++i)
    feed (18);
  MOPPE_CHECK (dynamic.under_pressure ());
  // Step 27 costs too much. Drop two steps, recover one and hold
  // there, even though 26 could look cheap enough to try 27 again.
  int attempts = 0;
  for (int i = 0; i < 1200; ++i) {
    const auto step = dynamic.share ().numerical_value_in (one) * 32;
    if (i > 400)
      MOPPE_CHECK (step == 26);
    if (step == 27)
      ++attempts;
    feed (step == 27 ? 16.4f : step == 26 ? 15.1f : 14.f);
  }
  MOPPE_CHECK (attempts ==
               DynamicResolution::in_flight + DynamicResolution::window);
}

MOPPE_TEST (adaptive_play_accelerates_only_consistent_severe_misses) {
  DynamicResolution dynamic;
  const auto floor = .6875f * proportion[one];
  const auto feed = [&] (float ms, int frames) {
    for (int i = 0; i < frames; ++i)
      dynamic.observe (seconds (ms * .001f), sixtieth, floor, {}, true);
  };
  constexpr auto window = DynamicResolution::window;
  constexpr auto flight = DynamicResolution::in_flight;
  feed (38, window / 2);
  MOPPE_CHECK (dynamic.share () == floor);
  feed (32, flight + window);
  MOPPE_CHECK (dynamic.under_pressure ());
  feed (32, flight);
  feed (14, 1);
  feed (32, window - 1);
  MOPPE_CHECK (!dynamic.overloaded ());
  feed (32, window);
  MOPPE_CHECK (dynamic.overloaded ());
  MOPPE_CHECK (!dynamic.half_rate ());
  // An isolated cold frame cannot shorten the observation window.
  dynamic = {};
  feed (150, 1);
  feed (14, window / 2 - 1);
  MOPPE_CHECK (dynamic.share () == 1.f * proportion[one]);
}
