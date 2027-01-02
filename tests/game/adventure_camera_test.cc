#include <moppe/game/adventure_camera.hh>
#include <moppe/game/chase_camera.hh>

#include <tests/test.hh>

namespace {
  using namespace moppe;

  struct Clearing {
    game::AdventureCamera director;
    game::AdventureFrame actor { .pivot = position (Vec3 (100, 11.35f, 100)),
                                 .period =
                                   plan_extent (80000.f * u::m, 80000.f * u::m),
                                 .distance = 6.2f * u::m,
                                 .elevation = 33.f * u::deg };
    game::AdventureIntent intent;
    game::ChaseCamera rig { 33.f * u::deg, actor.distance };

    game::AdventureView tick (int count = 1) {
      game::AdventureView view;
      for (int i = 0; i < count; ++i) {
        const auto dt = seconds (1.f / 60.f);
        view = director.update (actor, intent, dt);
        if (intent.pan != plan_displacement_t {})
          rig.pan_to (view.pivot);
        intent.pan = {};
        rig.frame (33.f * u::deg - view.lower,
                   actor.distance * view.width.numerical_value_in (one),
                   .9f * u::m);
        rig.update (view.pivot, actor.ahead, view.velocity, dt);
      }
      return view;
    }
  };
}

MOPPE_TEST (adventure_camera_short_walk_keeps_the_entire_shot_still) {
  Clearing c;
  c.intent.landscape = game::Outlook { .room = 1.f * proportion[one] };
  const auto start = c.tick ();
  const auto eye = c.rig.position ();
  const auto aim = c.rig.forward ();
  c.intent.destination = position (Vec3 (102, 10.1f, 101));
  c.actor.velocity = velocity (Vec3 (2.1f, .1f, 1));
  for (int i = 1; i <= 60; ++i) {
    const auto t = i / 60.f;
    c.actor.pivot = position (Vec3 (100 + 2 * t, 11.35f + .1f * t, 100 + t));
    const auto shot = c.tick ();
    MOPPE_CHECK (shot.pivot == start.pivot);
    MOPPE_CHECK (shot.width == start.width);
    MOPPE_CHECK (c.rig.position () == eye);
    MOPPE_CHECK (c.rig.forward () == aim);
  }
  c.intent.destination.reset ();
  c.actor.velocity = {};
  MOPPE_CHECK (c.tick (180).pivot == start.pivot);
  MOPPE_CHECK (c.rig.position () == eye);
}

MOPPE_TEST (adventure_camera_distinguishes_a_giant_stride_from_a_teleport) {
  Clearing c;
  c.actor.distance = 62.f * u::m;
  const auto start = c.tick ().pivot;
  c.actor.velocity = velocity (Vec3 (0, 0, 18));
  for (int i = 1; i <= 100; ++i) {
    c.actor.pivot = position (Vec3 (100, 11.35f, 100 + .3f * i));
    MOPPE_CHECK (c.tick ().pivot == start);
  }
  c.actor.pivot = position (Vec3 (100, 11.35f, 200));
  MOPPE_CHECK (c.tick ().pivot == c.actor.pivot);
}

MOPPE_TEST (adventure_camera_holds_a_clearing_then_opens_for_a_longer_click) {
  Clearing c;
  const auto held = c.tick ();
  const auto eye = c.rig.position ();
  c.intent.destination = position (Vec3 (103.3f, 10, 100));
  c.actor.velocity = velocity (Vec3 (2.2f, 0, 0));
  for (int i = 1; i <= 90; ++i) {
    c.actor.pivot = position (Vec3 (100 + 3.3f * i / 90, 11.35f, 100));
    MOPPE_CHECK (c.tick ().pivot == held.pivot);
    MOPPE_CHECK (c.rig.position () == eye);
  }
  // A click one boom away opens the view before the next stride.
  c.actor.velocity = {};
  c.intent.destination = position (Vec3 (109.5f, 10, 100));
  const auto open = c.tick (120);
  MOPPE_CHECK (open.width > 1.14f * scale_factor[one]);
  MOPPE_CHECK (x_of (open.pivot - c.actor.pivot) > 1.5f * u::m);
}

MOPPE_TEST (adventure_camera_steady_stride_leads_instead_of_trailing) {
  const auto lead = [] (speed_t speed) {
    Clearing c;
    auto view = c.tick ();
    c.actor.velocity = velocity (speed, {}, {});
    for (int i = 1; i <= 240; ++i) {
      const auto x = 100.f * u::m + speed * seconds (i / 60.f);
      c.actor.pivot =
        at_height (plan_position (x, 100.f * u::m), 11.35f * u::m);
      view = c.tick ();
    }
    return x_of (view.pivot - c.actor.pivot);
  };
  const auto walk = lead (2.5f * u::m / u::s);
  const auto run = lead (5.7f * u::m / u::s);
  MOPPE_CHECK (walk > .2f * u::m && walk < .4f * u::m);
  MOPPE_CHECK (run > walk + .45f * u::m && run < 1.1f * u::m);
}

MOPPE_TEST (adventure_camera_zoom_holds_through_a_change_of_pace) {
  Clearing c;
  c.tick ();
  c.intent.destination = position (Vec3 (125, 10, 100));
  c.actor.velocity = velocity (Vec3 (5.7f, 0, 0));
  game::AdventureView moving;
  for (int i = 1; i <= 60; ++i) {
    c.actor.pivot = position (Vec3 (100 + .095f * i, 11.35f, 100));
    moving = c.tick ();
  }
  c.intent.zoom = 1.2f * scale_factor[one];
  c.actor.pivot = position (Vec3 (105.795f, 11.35f, 100));
  MOPPE_CHECK (c.tick ().pivot == moving.pivot);
  c.actor.velocity = {};
  const auto held = c.tick (90);
  MOPPE_CHECK (held.pivot == moving.pivot);
  MOPPE_CHECK (held.width == moving.width);
}

MOPPE_TEST (adventure_camera_committed_walk_looks_to_the_far_pin) {
  Clearing c;
  const auto start = c.tick ();
  c.intent.destination = position (Vec3 (116, 10, 112));
  c.intent.busy = true;
  MOPPE_CHECK (c.tick (60).pivot == start.pivot);
  c.intent.busy = false;
  const auto early = c.tick ();
  MOPPE_CHECK (x_of (early.pivot - start.pivot) > meters_t {});
  MOPPE_CHECK (x_of (early.pivot - start.pivot) < .24f * u::m);
  const auto travel = c.tick (80);
  MOPPE_CHECK (x_of (travel.pivot - start.pivot) > 1.f * u::m);
  MOPPE_CHECK (z_of (travel.pivot - start.pivot) > .7f * u::m);
  MOPPE_CHECK (travel.width > 1.12f * scale_factor[one]);
  MOPPE_CHECK (travel.width <= 1.25f * scale_factor[one]);

  // A new zoom, even part way through a journey, holds the composition.
  c.intent.zoom = 1.3f * scale_factor[one];
  const auto manual = c.tick (45);
  MOPPE_CHECK (manual.pivot == travel.pivot);
  MOPPE_CHECK (manual.width == travel.width);
  c.intent.destination = position (Vec3 (84, 10, 104));
  const auto next = c.tick (40);
  MOPPE_CHECK (x_of (next.pivot) < x_of (start.pivot));
}

MOPPE_TEST (adventure_camera_panning_is_tethered_and_held_until_needed) {
  Clearing c;
  const auto start = c.tick ();
  const auto eye = c.rig.position ();
  c.intent.framing = true;
  c.intent.pan = plan_displacement (40.f * u::m, 30.f * u::m);
  const auto pan = c.tick ();
  const auto step = length (plan (pan.pivot) - plan (start.pivot));
  MOPPE_CHECK (step > 1.f * u::m && step < 7.f * u::m);
  MOPPE_CHECK (length ((plan (pan.pivot) - plan (start.pivot)) -
                       (plan (c.rig.position ()) - plan (eye))) < .001f * u::m);
  c.intent.framing = false;
  MOPPE_CHECK (c.tick (120).pivot == pan.pivot);
  c.actor.pivot = position (Vec3 (97, 11.35f, 97));
  const auto safe = c.tick (120);
  MOPPE_CHECK (length (plan (safe.pivot) - plan (c.actor.pivot)) < step);
  c.actor.pivot = position (Vec3 (500, 60.f, 540));
  MOPPE_CHECK (c.tick ().pivot == c.actor.pivot);
}

MOPPE_TEST (adventure_camera_takes_the_near_image_of_a_far_pin) {
  Clearing c;
  c.actor.pivot = position (Vec3 (79994, 11.35f, 40000));
  c.tick ();
  c.intent.destination = position (Vec3 (12, 10, 40000));
  const auto shot = c.tick (50);
  MOPPE_CHECK (x_of (shot.pivot) > x_of (c.actor.pivot));
  c.actor.pivot = position (Vec3 (1, 11.35f, 40000));
  const auto across = c.tick ();
  MOPPE_CHECK (abs (x_of (across.pivot)) < 6.f * u::m);
}

MOPPE_TEST (adventure_camera_manual_look_cannot_break_a_running_stride) {
  for (const auto aspect : { .54f, 1.78f }) {
    Clearing c;
    c.intent.aspect = aspect * aspect_ratio[one];
    c.tick ();
    c.actor.velocity = velocity (Vec3 (5.7f, 0, 0));
    for (int i = 1; i <= 180; ++i) {
      c.actor.pivot = position (Vec3 (100 + i * .095f, 11.35f, 100));
      c.intent.looking = i > 40 && i < 53;
      const auto shot = c.tick ();
      if (i > 75)
        MOPPE_CHECK (shot.velocity == c.actor.velocity);
      const auto offset =
        position_value (c.actor.pivot) - position_value (c.rig.position ());
      const auto depth = dot (offset, direction_value (c.rig.forward ()));
      const auto half = depth * .625f * aspect;
      MOPPE_CHECK (std::abs (offset[0]) < .85f * half);
    }
  }
}

MOPPE_TEST (adventure_camera_eases_out_of_the_still_frame) {
  Clearing c;
  const auto held = c.tick ();
  c.actor.velocity = velocity (Vec3 (5.7f, 0, 0));
  int first = 0;
  for (int i = 1; i <= 120; ++i) {
    c.actor.pivot = position (Vec3 (100 + i * .095f, 11.35f, 100));
    const auto shot = c.tick ();
    if (!first && shot.pivot != held.pivot) {
      first = i;
      MOPPE_CHECK (magnitude (shot.velocity) < 1.f * u::m / u::s);
      MOPPE_CHECK (abs (x_of (shot.pivot - held.pivot)) < .025f * u::m);
    }
    if (first && i > first + 24)
      MOPPE_CHECK (shot.velocity == c.actor.velocity);
  }
  MOPPE_CHECK (first > 10 && first < 70);
}

MOPPE_TEST (adventure_camera_keeps_pace_then_stays_put_at_the_new_scene) {
  for (bool walking : { true, false }) {
    Clearing c;
    c.actor.walking = walking;
    c.actor.distance = (walking ? 6.2f : 8.5f) * u::m;
    const auto still = c.tick ();
    c.actor.velocity = velocity (Vec3 (0, 0, 12));
    auto moving = still;
    for (int i = 1; i <= 180; ++i) {
      c.actor.pivot = position (Vec3 (100, 11.35f, 100 + i * .2f));
      moving = c.tick ();
      MOPPE_CHECK (abs (z_of (moving.pivot - c.actor.pivot)) < 6.f * u::m);
    }
    MOPPE_CHECK (moving.width > 1.09f * scale_factor[one]);
    if (!walking)
      MOPPE_CHECK (z_of (moving.pivot - c.actor.pivot) > .3f * u::m);
    c.actor.velocity = {};
    const auto rested = c.tick (300);
    MOPPE_CHECK (rested.width < 1.002f * scale_factor[one]);
    MOPPE_CHECK (c.tick (60).pivot == rested.pivot);
  }
}

MOPPE_TEST (adventure_camera_opens_over_seconds_and_yields_to_the_player) {
  for (bool film : { false, true }) {
    Clearing c;
    c.intent.cinematic = film;
    c.intent.landscape = game::Outlook {};
    c.intent.destination = position (Vec3 (100, 10, 155));
    auto last = c.tick (180);
    MOPPE_CHECK (last.width < .9f * scale_factor[one]);
    const meters_t low = y_of (c.rig.position ());
    c.intent.landscape->room = 1.f * proportion[one];
    for (int i = 0; i < 240; ++i) {
      const auto next = c.tick ();
      MOPPE_CHECK (abs (next.width - last.width) < .025f * scale_factor[one]);
      MOPPE_CHECK (abs (next.lower - last.lower) < .2f * u::deg);
      MOPPE_CHECK (abs (next.sweep - last.sweep) < .012f * u::rad);
      if (i == 15)
        MOPPE_CHECK (next.width < 1.f * scale_factor[one]);
      last = next;
    }
    MOPPE_CHECK (last.width > 1.4f * scale_factor[one]);
    MOPPE_CHECK (last.lower > 7.f * u::deg);
    MOPPE_CHECK (y_of (c.rig.position ()) > low + 1.f * u::m);
    c.intent.landscape->vista = 1.f * proportion[one];
    const auto view = c.tick (180);
    MOPPE_CHECK (view.width > last.width + .15f * scale_factor[one]);
    MOPPE_CHECK (view.lower > last.lower);
    MOPPE_CHECK (film ? abs (view.sweep) > .6f * u::rad
                      : view.sweep == radians_t {});
    c.intent.looking = true;
    c.tick ();
    c.intent.looking = false;
    c.intent.landscape = game::Outlook {};
    const auto held = c.tick (180);
    MOPPE_CHECK (held.width == view.width && held.lower == view.lower);
    MOPPE_CHECK (held.sweep == view.sweep);
  }
}

MOPPE_TEST (adventure_camera_off_centre_pull_settles_without_steering) {
  Clearing c;
  c.actor.walking = false;
  auto view = c.tick ();
  // On level ground, sliding the pivot shifts a fixed cursor's hit by
  // the same amount. Feed that shift back into the next course.
  const auto pin = plan_displacement (4.f * u::m, -2.f * u::m);
  for (int i = 0; i < 300; ++i) {
    c.intent.course = pin + (plan (view.pivot) - plan (c.actor.pivot));
    view = c.tick ();
  }
  const displacement_t offset = view.pivot - c.actor.pivot;
  MOPPE_CHECK (x_of (offset) > .4f * u::m && x_of (offset) < .8f * u::m);
  MOPPE_CHECK (z_of (offset) < -.2f * u::m);
  MOPPE_CHECK (view.sweep == radians_t {});
  MOPPE_CHECK (c.tick (60).pivot == view.pivot);
}
