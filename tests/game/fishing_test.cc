#include <moppe/game/field_guide.hh>
#include <moppe/shared/fishing.hh>

#include <cmath>

#include <tests/recording_renderer.hh>
#include <tests/test.hh>

using namespace moppe;
using namespace moppe::game;

MOPPE_TEST (
  the_field_guide_prints_every_fish_and_mushroom_clear_of_its_neighbours) {
  struct Proof : test::RecordingRenderer {
    int printed = 0;
    render::TexturePtr create_texture (const render::TextureDesc& d,
                                       const void* data) override {
      using Book = FieldGuide;
      MOPPE_CHECK (d.width == Book::cols * Book::width);
      MOPPE_CHECK (d.height == Book::rows * Book::height);
      const auto* pixels = static_cast<const render::PackedRgba8*> (data);
      for (int i = 0; i < fish_kind_count + mushroom_kind_count; ++i) {
        const auto* image = pixels + i % Book::cols * Book::width +
                            i / Book::cols * d.width * Book::height;
        int filled = 0;
        bool touching = false;
        for (int y = 0; y < Book::height; ++y)
          for (int x = 0; x < Book::width; ++x) {
            if (image[y * d.width + x].a == 0)
              continue;
            ++filled;
            if (x == 0 || y == 0 || x == Book::width - 1 ||
                y == Book::height - 1)
              touching = true;
          }
        MOPPE_CHECK (!touching);
        MOPPE_CHECK (filled > 3500);
        ++printed;
      }
      return {};
    }
  } proof;
  FieldGuide::print (proof);
  MOPPE_CHECK (proof.printed == fish_kind_count + mushroom_kind_count);
}

MOPPE_TEST (fish_keep_their_shape_far_from_the_origin) {
  for (int i = 0; i < fish_kind_count; ++i) {
    const auto at = position (Vec3 (63102, 15, 78945));
    render::DrawList dl;
    dl.clear (at);
    dl.begin (render::Prim::Triangles);
    draw_fish (
      dl,
      Fish { .kind = static_cast<FishKind> (i), .length = .20f * u::m },
      at,
      unit_direction (Vec3 (1, 0, 0)),
      unit_direction (Vec3 (0, 1, 0)),
      1.f * scale_factor[one],
      .9f * wriggle[one]);
    dl.end ();
    MOPPE_CHECK (dl.vertices ().size () > 1000u);
    MOPPE_CHECK (dl.vertices ().size () < 9000u);
    for (const auto& v : dl.vertices ()) {
      MOPPE_CHECK (v.px >= 0.f && v.px < .36f);
      MOPPE_CHECK (std::abs (v.py) < .10f && std::abs (v.pz) < .10f);
      MOPPE_CHECK (std::isfinite (v.nx + v.ny + v.nz));
    }
  }
}

MOPPE_TEST (the_water_decides_what_bites) {
  bool running_trout = false, sea_cod = false;
  for (std::uint32_t seed = 0; seed < 400; ++seed) {
    const Fish river = fish_for (Waters::running, false, seed);
    MOPPE_CHECK (river.kind == FishKind::brown_trout ||
                 river.kind == FishKind::grayling ||
                 river.kind == FishKind::perch);
    running_trout |= river.kind == FishKind::brown_trout;
    const Fish lake = fish_for (Waters::still, false, seed);
    MOPPE_CHECK (lake.kind != FishKind::cod && lake.kind != FishKind::grayling);
    MOPPE_CHECK (lake.length > 0.1f * u::m && lake.length < 1.0f * u::m);
    sea_cod |= fish_for (Waters::sea, false, seed).kind == FishKind::cod;
    const float wait = seconds_value (bite_wait (seed));
    MOPPE_CHECK (wait >= 4.0f && wait <= 16.0f);
  }
  MOPPE_CHECK (running_trout && sea_cod);
  MOPPE_CHECK (fish_for (Waters::still, true, 9).kind != FishKind::roach &&
               fish_for (Waters::still, true, 9).kind != FishKind::pike);
}

MOPPE_TEST (a_struck_fish_is_landed_into_the_creel) {
  Fishing fishing;
  cast_line (fishing.line,
             position (Vec3 (0, 1, 0)),
             position (Vec3 (0, 0, 8)),
             Waters::still,
             false,
             play_time (10.0));
  MOPPE_CHECK (line_out (fishing.line));
  MOPPE_CHECK (
    rod_pose (fishing.line, play_time (10.2), 0.0f * u::s).has_value ());
  // The float lands, and lies there until the take.
  tend_line (
    fishing, play_time (10.0 + seconds_value (cast_seconds) + 0.01), false);
  MOPPE_CHECK (fishing.line.phase == Line::Phase::waiting);
  const double take = seconds_into_play (fishing.line.bite_at);
  MOPPE_CHECK (take > 10.0 + seconds_value (cast_seconds) + 3.9);
  tend_line (fishing, play_time (take + 0.01), false);
  MOPPE_CHECK (fishing.line.phase == Line::Phase::biting);
  // Struck, it is fought in, and then it is in the creel.
  MOPPE_CHECK (tend_line (fishing, play_time (take + 0.3), true));
  MOPPE_CHECK (fishing.line.phase == Line::Phase::playing);
  const double fought =
    take + 0.3 + seconds_value (play_seconds (fishing.line.fish)) + 0.1;
  tend_line (fishing, play_time (fought), false);
  MOPPE_CHECK (fishing.line.phase == Line::Phase::landed);
  MOPPE_CHECK (fishing.creel.kept () == 1 && !fishing.creel.last_lost);
  tend_line (
    fishing, play_time (fought + seconds_value (landed_seconds) + 0.1), false);
  MOPPE_CHECK (!line_out (fishing.line));
  MOPPE_CHECK (!rod_pose (fishing.line, play_time (fought + 5.0), 0.0f * u::s)
                  .has_value ());
}

MOPPE_TEST (a_fish_not_struck_gets_away) {
  Fishing fishing;
  cast_line (fishing.line,
             position (Vec3 (0, 1, 0)),
             position (Vec3 (0, 0, 8)),
             Waters::running,
             false,
             play_time (0.0));
  tend_line (fishing, play_time (seconds_value (cast_seconds) + 0.01), false);
  const double take = seconds_into_play (fishing.line.bite_at);
  tend_line (fishing, play_time (take + 0.01), false);
  tend_line (
    fishing, play_time (take + seconds_value (strike_seconds) + 0.1), false);
  MOPPE_CHECK (fishing.line.phase == Line::Phase::waiting);
  MOPPE_CHECK (fishing.creel.last_lost && fishing.creel.kept () == 0);
  MOPPE_CHECK (fishing.line.bite_at >
               play_time (take + seconds_value (strike_seconds)));
  // Winding in an empty line puts the rod away.
  MOPPE_CHECK (tend_line (fishing, play_time (take + 2.0), true));
  MOPPE_CHECK (fishing.line.phase == Line::Phase::empty);
  tend_line (fishing,
             play_time (take + 2.0 + seconds_value (wind_seconds) + 0.1),
             false);
  MOPPE_CHECK (!line_out (fishing.line));
}

MOPPE_TEST (hanging_vertical_fish_draws_finite_geometry) {
  const Fish fish = fish_for (Waters::running, false, 7);
  render::DrawList dl;
  dl.begin (render::Prim::Triangles);
  draw_fish (dl,
             fish,
             position (Vec3 (0, 2, 0)),
             unit_direction (Vec3 (0, -1, 0)),
             unit_direction (Vec3 (0, 1, 0)),
             1.0f * scale_factor[one],
             0.0f * wriggle[one]);
  dl.end ();
  MOPPE_CHECK (!dl.vertices ().empty ());
  for (const render::Vertex& v : dl.vertices ()) {
    MOPPE_CHECK (std::isfinite (v.px) && std::isfinite (v.py) &&
                 std::isfinite (v.pz));
    MOPPE_CHECK (std::isfinite (v.nx) && std::isfinite (v.ny) &&
                 std::isfinite (v.nz));
    MOPPE_CHECK (v.nx * v.nx + v.ny * v.ny + v.nz * v.nz > 0.5f);
  }
}

MOPPE_TEST (fishing_guards_nan_time_length_and_scale) {
  Fish bad = fish_for (Waters::running, false, 7);
  bad.length = std::numeric_limits<float>::quiet_NaN () * u::m;
  MOPPE_CHECK (std::isfinite (seconds_value (play_seconds (bad))));

  render::DrawList dl;
  dl.begin (render::Prim::Triangles);
  draw_fish (dl,
             bad,
             position (Vec3 (0, 2, 0)),
             unit_direction (Vec3 (0, -1, 0)),
             unit_direction (Vec3 (0, 1, 0)),
             1.0f * scale_factor[one],
             0.0f * wriggle[one]);
  dl.end ();
  MOPPE_CHECK (dl.vertices ().empty ());

  Fishing fishing;
  cast_line (fishing.line,
             position (Vec3 (0, 1, 0)),
             position (Vec3 (0, 1, 5)),
             Waters::still,
             false,
             play_time (0.0));
  const play_time_t nan_t =
    play_time (std::numeric_limits<double>::quiet_NaN ());
  MOPPE_CHECK (!tend_line (fishing, nan_t, true));
  MOPPE_CHECK (!rod_pose (fishing.line, nan_t, 0.0f * u::s).has_value ());
}

MOPPE_TEST (fishing_rings_follow_the_water_only_while_the_line_is_out) {
  render::DrawList dl;
  RodPose rod;
  const auto level = 178.f * u::m;
  rod.water = position (Vec3 (25122, 178, 40450));
  const auto draw = [&] {
    dl.clear (rod.water);
    draw_fishing_rings (dl, rod, level, 31.7f * u::s);
    return !dl.vertices ().empty ();
  };
  MOPPE_CHECK (draw ());
  for (const auto& v : dl.vertices ()) {
    MOPPE_CHECK (std::isfinite (v.px) && std::isfinite (v.py) &&
                 std::isfinite (v.pz));
  }
  rod.arc = .45f * u::m;
  MOPPE_CHECK (!draw ());
  rod.arc = {};
  rod.fish_on = true;
  MOPPE_CHECK (draw ());
  rod.out = {};
  MOPPE_CHECK (!draw ());
  rod.out = 1.f * proportion[one];
  rod.water = position (Vec3 (25122, 178.6f, 40450));
  MOPPE_CHECK (!draw ());
}

MOPPE_TEST (a_cast_starts_at_the_relaxed_hand_and_keeps_both_boots_down) {
  WalkerPose w;
  Line line;
  line.phase = Line::Phase::casting;
  line.since = play_time (0);
  line.aim = position (Vec3 (0, 0, 8));
  const auto idle = pose_avatar (w, {});
  auto last = idle;
  bool raised = false, followed = false;
  for (int tick = 0; tick <= 216; ++tick) {
    const auto t = (tick / 240.f) * u::s;
    w.rod = rod_pose (line, play_time (seconds_value (t)), t);
    const auto k = pose_avatar (w, t);
    for (int i = 0; i != 2; ++i) {
      MOPPE_CHECK ((k.wrist[i] - last.wrist[i]).magnitude () < .045f * u::m);
      MOPPE_CHECK ((k.elbow[i] - last.elbow[i]).magnitude () < .045f * u::m);
      MOPPE_CHECK ((k.ankle[i] - idle.ankle[i]).magnitude () < .002f * u::m);
    }
    MOPPE_CHECK ((k.pelvis - last.pelvis).magnitude () < .012f * u::m);
    if (y_of (k.wrist[1] - k.shoulder[1]) > .08f * u::m)
      raised = true;
    if (raised && z_of (k.wrist[1] - k.shoulder[1]) > .38f * u::m)
      followed = true;
    last = k;
  }
  MOPPE_CHECK (raised && followed);
  MOPPE_CHECK (w.rod->out == 1.f * proportion[one]);
  // The cast and waiting states describe the same pose at touchdown.
  line.phase = Line::Phase::waiting;
  line.bobber = line.aim;
  line.bite_at = play_time (11);
  w.rod =
    rod_pose (line, play_time (seconds_value (cast_seconds)), cast_seconds);
  const auto hold = pose_avatar (w, cast_seconds);
  for (int i = 0; i != 2; ++i)
    MOPPE_CHECK ((hold.wrist[i] - last.wrist[i]).magnitude () < .002f * u::m);
}

MOPPE_TEST (an_angler_watches_the_float_and_winds_in_with_the_free_hand) {
  WalkerPose walker;
  Line line;
  line.phase = Line::Phase::waiting;
  line.since = play_time (0);
  line.bite_at = play_time (10);
  line.bobber = position (Vec3 (0, 0, 8));
  const auto pose = [&] (seconds_t age) {
    walker.rod = rod_pose (line, play_time (seconds_value (age)), age);
    const auto angler = pose_avatar (walker, age);
    const auto knob = reel_handle (angler, *walker.rod, age);
    MOPPE_CHECK ((hand_grip (angler, 0) - knob).magnitude () < .02f * u::m);
    MOPPE_CHECK (direction_value (angler.head_forward)[1] < -.09f);
    return angler;
  };
  const auto waiting = pose (0.f * u::s);
  const auto shifted = pose (8.f * u::s);
  MOPPE_CHECK ((waiting.pelvis - shifted.pelvis).magnitude () > .04f * u::m);
  const auto basket = pose_avatar (walker, 8.f * u::s, true);
  MOPPE_CHECK (!basket.hand[0]);
  MOPPE_CHECK (y_of (basket.wrist[0]) < y_of (shifted.wrist[0]) - .09f * u::m);
  // Strike when a running crank would be at the top of its stroke.
  line.phase = Line::Phase::biting;
  line.since = play_time (0);
  const auto tucked = pose (.37f * u::s);
  line.phase = Line::Phase::playing;
  line.since = play_time (.37);
  const auto strike = pose (.37f * u::s);
  MOPPE_CHECK ((tucked.wrist[0] - strike.wrist[0]).magnitude () < .005f * u::m);
  const auto hooked = pose (.67f * u::s);
  MOPPE_CHECK (y_of (hooked.pelvis) < y_of (waiting.pelvis) - .025f * u::m);
  for (int i = 0; i < 2; ++i) {
    MOPPE_CHECK ((waiting.ankle[i] - shifted.ankle[i]).magnitude () <
                 .001f * u::m);
    MOPPE_CHECK ((waiting.ankle[i] - hooked.ankle[i]).magnitude () <
                 .001f * u::m);
  }
}

MOPPE_TEST (the_cork_and_the_winding_knob_fit_the_closed_hands) {
  Line line;
  line.phase = Line::Phase::playing;
  line.since = play_time (0);
  line.bobber = position (Vec3 (0, 0, 8));
  line.fish = fish_for (Waters::still, false, 28);
  WalkerPose walker;
  for (int tick = 0; tick <= 60; ++tick) {
    const auto t = play_seconds (line.fish) * (tick / 60.f);
    walker.rod = rod_pose (line, play_time (seconds_value (t)), t);
    const auto k = pose_avatar (walker, t);
    const auto knob = reel_handle (k, *walker.rod, t);
    MOPPE_CHECK ((hand_grip (k, 0) - knob).magnitude () < .001f * u::m);

    // Check cross sections of the actual rendered grips on either side
    // of the palm. A rod pointing through the fist can pass a test of
    // its centre alone. Each slice must give a roughly 32 mm circle.
    render::DrawList dl;
    draw_rod (dl, k, *walker.rod, t);
    const auto& mesh = dl.vertices ();
    MOPPE_CHECK (mesh.size () % 3 == 0);
    for (int i = 0; i < 2; ++i) {
      MOPPE_CHECK (k.hand[i].has_value ());
      const auto x = direction_value (k.hand[i]->fingers);
      const auto y = direction_value (k.hand[i]->knuckles);
      const auto axis = cross (x, y);
      const auto wrist = position_value (k.wrist[i]);
      const auto elbow = position_value (k.elbow[i]);
      MOPPE_CHECK (dot (normalized (wrist - elbow), x) > .25f);
      const auto grip = position_value (hand_grip (k, i));
      for (const auto offset : { -.008f, .008f }) {
        const auto centre = grip + axis * offset;
        const auto point = [&] (std::size_t j) {
          const auto& v = mesh[j];
          return Vec3 (v.px, v.py, v.pz) - centre;
        };
        int quadrants = 0;
        for (std::size_t j = 0; j < mesh.size (); ++j) {
          const auto a = point (j);
          const auto b = point (j % 3 == 2 ? j - 2 : j + 1);
          const auto da = dot (axis, a), db = dot (axis, b);
          if (da >= 0.f || db < 0.f)
            continue;
          const auto hit = a + (b - a) * (da / (da - db));
          if (length (hit) > .018f)
            continue;
          MOPPE_CHECK (length (hit) > .014f);
          quadrants |= 1 << ((dot (x, hit) > 0) + 2 * (dot (y, hit) > 0));
        }
        MOPPE_CHECK (quadrants == 15);
      }
    }
  }
}

MOPPE_TEST (a_landed_fish_and_the_lens_share_the_solved_line_end) {
  WalkerPose walker {};
  Line line;
  line.phase = Line::Phase::landed;
  line.bobber = position (Vec3 (2.1f, 0, .4f));
  line.since = play_time (0);
  for (const auto age : { 0.f, .31f, .8f, 1.4f, 2.5f }) {
    const auto clock = age * u::s;
    walker.rod = rod_pose (line, play_time (age), clock);
    const auto skeleton = pose_avatar (walker, clock);
    const auto hook = line_end (skeleton, *walker.rod);
    MOPPE_CHECK (std::isfinite (meters_value (y_of (hook))));
    if (age == 0.f)
      MOPPE_CHECK ((hook - line.bobber).magnitude () < .001f * u::m);
    if (age > 1.35f)
      MOPPE_CHECK (y_of (hook) > 1.f * u::m);
  }
}

MOPPE_TEST (a_fish_does_not_flip_as_it_hangs_straight_down) {
  RodPose rod;
  rod.fish = fish_for (Waters::running, false, 7);
  rod.fish_on = true;
  rod.water = position (Vec3 (0, 0, 3));
  WalkerPose walker;
  walker.rod = rod;
  const auto k = pose_avatar (walker, {});
  render::DrawList before, after;
  rod.out = .0005f * proportion[one];
  draw_rod (before, k, rod, {});
  rod.out = {};
  draw_rod (after, k, rod, {});
  MOPPE_CHECK (!before.vertices ().empty ());
  MOPPE_CHECK (before.vertices ().size () == after.vertices ().size ());
  if (before.vertices ().size () != after.vertices ().size ())
    return;
  for (std::size_t i = 0; i < before.vertices ().size (); ++i) {
    const auto& a = before.vertices ()[i];
    const auto& b = after.vertices ()[i];
    MOPPE_CHECK (length (Vec3 (a.px - b.px, a.py - b.py, a.pz - b.pz)) < .008f);
  }
}
