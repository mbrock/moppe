#include <moppe/game/affordances.hh>
#include <moppe/game/directions.hh>
#include <moppe/game/focus.hh>
#include <moppe/game/hud.hh>
#include <moppe/game/interaction.hh>

#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <algorithm>
#include <cmath>
#include <stdexcept>

using namespace moppe;

MOPPE_TEST (the_first_prompt_a_pressed_button_and_a_click_are_distinct) {
  using namespace game;
  using Verb = Affordance::Verb;
  using Moment = Affordance::Moment;
  Affordances here;
  MOPPE_CHECK (!here.prompt () && !here.for_button (Button::use));
  const Affordance hold { .verb = Verb::let_go_rope,
                          .button = Button::use,
                          .prompted = false };
  const Affordance egg { .verb = Verb::take_egg,
                         .button = Button::use,
                         .object = 5 };
  here.offer (hold);
  here.offer (egg);
  MOPPE_CHECK (here.prompt ()->same_offer (egg));
  MOPPE_CHECK (here.for_button (Button::use)->same_offer (hold));
  MOPPE_CHECK (here.for_button (Button::mount)->same_offer (egg));

  const Affordance ferry { .verb = Verb::board_ferry,
                           .button = Button::mount,
                           .object = 7 };
  here.prefer (ferry);
  MOPPE_CHECK (here.prompt ()->same_offer (ferry));
  MOPPE_CHECK (here.for_button (Button::mount)->same_offer (ferry));
  MOPPE_CHECK (here.matching (egg)->same_offer (egg));

  const Affordance bite { .verb = Verb::tend_line,
                          .button = Button::use,
                          .moment = Moment::strike };
  auto late = bite;
  late.moment = Moment::wind;
  here.offer (late);
  MOPPE_CHECK (!here.matching (bite));
  auto refused = egg;
  refused.refused = true;
  MOPPE_CHECK (!here.matching (refused));
}

MOPPE_TEST (a_full_reckoning_rejects_an_extra_offer_without_changing_priority) {
  using namespace game;
  Affordances all;
  for (std::size_t i = 0; i != Affordances::capacity; ++i)
    all.offer ({ .verb = Affordance::Verb::pick,
                 .object = static_cast<std::uint32_t> (i) });
  bool rejected = false;
  try {
    all.prefer ({ .verb = Affordance::Verb::board_ferry });
  } catch (const std::length_error&) {
    rejected = true;
  }
  MOPPE_CHECK (rejected);
  unsigned i = 0;
  for (const auto& item : all) {
    MOPPE_CHECK (item.object == i);
    ++i;
  }
  MOPPE_CHECK (i == Affordances::capacity);
}

MOPPE_TEST (the_world_can_withdraw_an_inspection_without_answering_it) {
  using namespace game;
  Interaction play;
  play.show (Specimen { 12, MushroomKind::porcini });
  const auto ring = play.current ();
  MOPPE_CHECK (ring && ring->form == ActionSheet::Form::dial);
  MOPPE_CHECK (ring->options[0].icon.kind == WheelAction::mushroom);
  MOPPE_CHECK (play.answer (ring, 1));
  const auto note = play.current ();
  MOPPE_CHECK (note && note->plate && note->title == ring->title);
  MOPPE_CHECK (!play.answer (ring, 0));
  MOPPE_CHECK (!play.answer (note, -1) && !play.answer (note, 99));
  play.withdraw ();
  MOPPE_CHECK (play.outcome ()->kind == Decision::cancel);
  MOPPE_CHECK (!play.current () && !play.answer (note, 0));
  play.show (Specimen { 15, MushroomKind::porcini });
  MOPPE_CHECK (!play.answer (ring, 0));
  MOPPE_CHECK (play.answer (play.current (), 0));
  MOPPE_CHECK (!play.current () && play.outcome ()->kind == Decision::use);
  play.withdraw ();
  MOPPE_CHECK (play.outcome ()->kind == Decision::use);

  play.show (Specimen { 12, MushroomKind::fly_agaric });
  const auto warning = play.current ();
  MOPPE_CHECK (warning && warning->form == ActionSheet::Form::notes);
  MOPPE_CHECK (warning->options.size () == 2);
  MOPPE_CHECK (play.answer (warning, 0));
  MOPPE_CHECK (play.outcome ()->kind == Decision::walk);
}

MOPPE_TEST (one_compass_for_projected_clicks_and_stick_directions) {
  using namespace game;
  Interaction play;
  play.show (Machine::bike);
  const auto offer = play.current ();
  ActionWheel wheel;
  wheel.offer (offer);
  MOPPE_CHECK (wheel.count () == 4);
  MOPPE_CHECK (wheel.selected ().machine == Machine::bike);
  for (int step = 0; step < 15; ++step) {
    for (bool portrait : { true, false }) {
      const auto pose = wheel.layout ((portrait ? 390.f : 1680.f) * u::pt,
                                      (portrait ? 844.f : 945.f) * u::pt);
      MOPPE_CHECK (!wheel.point (pose, pose.x, pose.y, true));
      for (int i = 0; i < wheel.count (); ++i) {
        const auto angle = wheel.angle (i);
        for (auto off : { -.58f, 0.f, .58f }) {
          const auto [x, y] =
            pose.project (angle + off * u::rad, .65f * pose.radius);
          MOPPE_CHECK (wheel.point (pose, x, y, true));
          MOPPE_CHECK (wheel.index () == i);
        }
        wheel.advance (1);
        wheel.stick ({}, {});
        wheel.stick (libm::cos (angle) * control_signal[one],
                     libm::sin (angle) * control_signal[one]);
        MOPPE_CHECK (wheel.index () == i);
      }
    }
    wheel.tick (.027f * u::s);
  }
  MOPPE_CHECK (play.answer (offer, 1));
  const auto notes = play.current ();
  MOPPE_CHECK (notes && notes->form == ActionSheet::Form::notes);
  MOPPE_CHECK (play.answer (notes, int (notes->options.size ()) - 1));
  MOPPE_CHECK (play.current () != offer);
  MOPPE_CHECK (play.answer (play.current (), 2));
  MOPPE_CHECK (play.outcome ()->kind == Decision::walk);

  play.show (Machine::jet_ski);
  wheel.offer (play.current ());
  wheel.advance (3);
  MOPPE_CHECK (wheel.selected ().kind == WheelAction::haul);
  MOPPE_CHECK (play.answer (play.current (), wheel.index ()));
  MOPPE_CHECK (play.outcome ()->kind == Decision::haul);
}

MOPPE_TEST (a_fixture_leaves_the_player_and_pointer_in_view) {
  using namespace game;
  Interaction play;
  play.show (Machine::bike);
  ActionWheel wheel;
  wheel.offer (play.current ());
  wheel.tick (1.f * u::s);
  for (const auto& [width, height] : { std::pair { 390, 844 },
                                       { 844, 390 },
                                       { 960, 540 },
                                       { 320, 320 },
                                       { 390, 410 },
                                       { 1440, 900 },
                                       { 2560, 1440 } }) {
    const auto w = float (width) * u::pt;
    const auto h = float (height) * u::pt;
    for (int i = 0; i <= 8; ++i)
      for (int j = 0; j <= 8; ++j) {
        const auto x = w * i / 8;
        const auto y = h * j / 8;
        wheel.beside (x, y);
        const auto l = wheel.layout (w, h);
        MOPPE_CHECK (l.radius <= 154.f * u::pt);
        MOPPE_CHECK (l.x >= l.radius && l.x + l.radius <= w);
        MOPPE_CHECK (l.y >= l.radius && l.y + l.radius <= h);
        MOPPE_CHECK (hypot (l.x - x, l.y - y) > 1.14f * l.radius);
        for (int k = 0; k < wheel.count (); ++k) {
          const auto [a, b] = l.project (wheel.angle (k), .71f * l.radius);
          const auto hit = wheel.hit (l, a, b);
          MOPPE_CHECK (hit.kind == ActionWheel::Hit::option && hit.index == k);
        }
      }
  }
  // Standing just left of the door. There is room beyond its hinges.
  wheel.beside (615.f * u::pt,
                307.f * u::pt,
                ActionWheel::Point { 390.f * u::pt, 337.f * u::pt });
  const auto far = wheel.layout (960.f * u::pt, 540.f * u::pt);
  MOPPE_CHECK (far.x > 615.f * u::pt);
  wheel.offer (play.current ());
  const auto next = wheel.layout (960.f * u::pt, 540.f * u::pt);
  MOPPE_CHECK (next.x < 615.f * u::pt);
}

MOPPE_TEST (two_actions_share_a_short_menu_with_two_legible_targets) {
  using namespace game;
  using W = WheelAction;
  auto sheet = std::make_shared<ActionSheet> ();
  sheet->options = { { W::ladder, "Climb down" }, { W::back, "Back" } };
  ActionWheel wheel;
  enum { nearby, kit, gear };
  for (const auto menu : { nearby, kit, gear }) {
    if (menu == gear)
      wheel.equipment (W::skis);
    else {
      sheet->form =
        menu == kit ? ActionSheet::Form::kit : ActionSheet::Form::dial;
      wheel.offer (sheet);
    }

    for (const auto& [width, height] : { std::pair { 320, 320 },
                                         { 390, 844 },
                                         { 844, 390 },
                                         { 1440, 900 },
                                         { 2560, 1440 } }) {
      const auto w = float (width) * u::pt;
      const auto h = float (height) * u::pt;
      for (int i = 0; i <= 6; ++i)
        for (int j = 0; j <= 6; ++j) {
          const auto x = w * i / 6;
          const auto y = h * j / 6;
          wheel.beside (x, y);
          const auto l = wheel.layout (w, h);
          const auto r = l.radius;
          const auto cap = r * l.ratio.numerical_value_in (one);
          MOPPE_CHECK (l.paired ());
          MOPPE_CHECK (l.x >= r && l.x + r <= w);
          MOPPE_CHECK (l.y >= cap && l.y + cap <= h);
          MOPPE_CHECK (cap >= 23.f * u::pt && 2.f * cap < .23f * h);
          if (menu != nearby)
            MOPPE_CHECK (l.y + cap + .31f * r < .416f * h);
          else
            MOPPE_CHECK (!wheel.hit (l, x, y));
          MOPPE_CHECK (!wheel.hit (l, l.x, l.y));
          for (int k = 0; k < 2; ++k) {
            const auto side = k ? 1.f : -1.f;
            const auto inside = [&] (points_t across, points_t down) {
              const auto tap = wheel.hit (l, l.x + across * side, l.y + down);
              return tap.kind == ActionWheel::Hit::option && tap.index == k;
            };
            // Both the icon and the far corners of its text take the tap.
            MOPPE_CHECK (inside (.47f * r, -.26f * cap));
            MOPPE_CHECK (inside (.07f * r, .4f * cap));
            MOPPE_CHECK (inside (.875f * r, .4f * cap));
            MOPPE_CHECK (inside (.985f * r, {}));
            MOPPE_CHECK (!inside (.985f * r, -.75f * cap));
            MOPPE_CHECK (!inside (.3f * r, 1.05f * cap));
          }
        }
      wheel.tick (.2f * u::s);
    }
  }

  wheel.main_menu (true);
  MOPPE_CHECK (wheel.navigate (W::quit));
  const auto confirm = wheel.layout (800.f * u::pt, 600.f * u::pt);
  MOPPE_CHECK (!confirm.paired () && wheel.selected ().kind == W::back);
  MOPPE_CHECK (!wheel.hit (confirm, confirm.x, confirm.y));
}

MOPPE_TEST (a_tap_on_any_letter_of_a_paired_verb_chooses_that_action) {
  using namespace game;
  test::TextRenderer renderer;
  Hud hud;
  hud.load (renderer);
  auto sheet = std::make_shared<ActionSheet> ();
  sheet->options = { { WheelAction::ladder, "Climb down" },
                     { WheelAction::back, "Back" } };

  for (auto scale : { 1.f, 1.5f, 2.f }) {
    hud.align_to (scale * render::px_per_pt);
    for (const auto& [w, h] :
         { std::pair { 390, 844 }, { 640, 360 }, { 1440, 900 } }) {
      ActionWheel wheel;
      wheel.offer (sheet);
      const auto width = float (w) * u::pt;
      const auto height = float (h) * u::pt;
      for (int selected : { 0, 1 }) {
        render::DrawList dl;
        render::TextList text;
        hud.draw_action_wheel (dl, text, width, height, wheel);
        const auto l = wheel.layout (width, height);
        int letters[2] {};
        // Slug retains the exact bounds, even at fractional density.
        for (const auto& q : text.quads ()) {
          if (q.origin[1] <= points_value (l.y))
            continue;
          const auto i = q.origin[0] < points_value (l.x) ? 0 : 1;
          ++letters[i];
          for (auto u : { q.bounds[0], q.bounds[2] })
            for (auto v : { q.bounds[1], q.bounds[3] }) {
              const auto at = [&] (int axis) {
                return (q.origin[axis] + q.axis_x[axis] * u +
                        q.axis_y[axis] * v) *
                       u::pt;
              };
              auto hit = wheel.hit (l, at (0), at (1));
              MOPPE_CHECK (hit.kind == ActionWheel::Hit::option &&
                           hit.index == i);
            }
        }
        MOPPE_CHECK (letters[0] >= 9 && letters[1] >= 4);
        MOPPE_CHECK (wheel.index () == selected);
        wheel.advance (1);
        wheel.tick (.2f * u::s);
      }
    }
  }
}

MOPPE_TEST (pack_pages_are_live_questions_with_one_terminal_action) {
  using namespace game;
  using V = Affordance::Verb;
  Interaction play;
  Pack held;
  held.items = { { "Porcini", Pack::mushroom, 1, 9 }, { "Egg", Pack::egg, 3 } };
  held.actions = { { .verb = V::cook }, { .verb = V::filter_water } };
  play.show (Backpack {}, held);
  MOPPE_CHECK (play.answer (play.current (), 0));
  MOPPE_CHECK (play.current ()->title == "Porcini");
  MOPPE_CHECK (play.answer (play.current (), 0));
  MOPPE_CHECK (play.current ()->title == "Egg");
  MOPPE_CHECK (play.answer (play.current (), 1));
  MOPPE_CHECK (play.current ()->title == "Backpack");
  MOPPE_CHECK (play.current ()->form == ActionSheet::Form::kit);
  MOPPE_CHECK (play.current ()->options[1].icon.kind == WheelAction::flame);
  MOPPE_CHECK (play.answer (play.current (), 1));
  MOPPE_CHECK (play.current ()->title == "Camp");
  MOPPE_CHECK (play.current ()->options[1].icon.kind == WheelAction::canteen);
  MOPPE_CHECK (play.answer (play.current (), 1));
  MOPPE_CHECK (!play.current ());
  MOPPE_CHECK (play.outcome ()->kind == Decision::camp);
  MOPPE_CHECK (play.outcome ()->act.verb == V::filter_water);
}

MOPPE_TEST (a_close_up_reframes_at_the_same_camera_position) {
  using namespace game;
  FrameCameraReading eye;
  eye.position = position (Vec3 (24000, 115, 48000));
  const auto at = position (Vec3 (24002.5f, 111.5f, 48007.5f));
  const auto delta = position_value (at) - position_value (eye.position);
  for (float aspect : { .47f, 1.f, 1.7778f }) {
    const auto shot = close_up (eye,
                                at,
                                aspect * aspect_ratio[one],
                                2.f * scale_factor[one],
                                1.f * proportion[one]);
    const auto& camera = shot.camera;
    MOPPE_CHECK (camera.position == eye.position);
    MOPPE_CHECK (camera.field_of_view < eye.field_of_view);
    const auto& m = camera.view;
    const auto depth = dot (delta, direction_value (camera.forward));
    const auto scale =
      std::tan (camera.field_of_view.numerical_value_in (u::rad) * .5f);
    const auto x = dot (delta, Vec3 (m.at (0, 0), m.at (1, 0), m.at (2, 0)));
    const auto y = dot (delta, Vec3 (m.at (0, 1), m.at (1, 1), m.at (2, 1)));
    MOPPE_CHECK_NEAR (
      x / (depth * scale * aspect), aspect < 1.f ? 0.f : -.334f, .001f);
    MOPPE_CHECK_NEAR (
      y / (depth * scale), aspect < 1.f ? -.345f : .052f, .001f);
    MOPPE_CHECK_NEAR (meters_value (shot.lens.focus_distance), depth, .001f);
  }
}

MOPPE_TEST (letters_can_be_read_pocketed_and_reopened_without_stale_answers) {
  using namespace game;
  Interaction play;
  Letters book;
  Pack held;
  held.letters = book.read ();
  play.show (Backpack {}, held);
  const auto answer = [&] (int option) {
    MOPPE_CHECK (play.answer (play.current (), option));
  };
  answer (1);
  const auto mail = play.current ();
  answer (2);
  const auto opened = play.current ();
  MOPPE_CHECK (opened->letter == Letter::dawn);
  MOPPE_CHECK (opened->reply.empty ());
  answer (2);
  MOPPE_CHECK (play.current () != mail);
  MOPPE_CHECK (!play.answer (opened, 0));
  answer (0);
  answer (1);
  MOPPE_CHECK (play.outcome ()->kind == Decision::carry);
  MOPPE_CHECK (play.outcome ()->letter == Letter::cork);
  MOPPE_CHECK (play.outcome ()->reading == Reading::quiet);

  play.show (Backpack { .letter = Letter::dawn }, held);
  MOPPE_CHECK (play.current ()->letter == Letter::dawn);
  answer (2);
  MOPPE_CHECK (!play.current ());
  MOPPE_CHECK (play.outcome ()->kind == Decision::return_to_pack);

  auto& page = held.letters->at (int (Letter::pan));
  page.reply = "Still warm.";
  page.carried = true;
  play.show (Backpack {}, held);
  answer (1);
  answer (1);
  MOPPE_CHECK (play.current ()->letter == Letter::pan);
  MOPPE_CHECK (play.current ()->reply == page.reply);
  answer (0);
  MOPPE_CHECK (play.outcome ()->kind == Decision::file);

  auto& fourth = held.letters->at (int (Letter::postcard));
  fourth.route = std::make_shared<PostedRoute> ();
  play.show (Backpack {}, held);
  answer (1);
  answer (3);
  MOPPE_CHECK (play.current ()->letter == Letter::postcard);
  MOPPE_CHECK (play.current ()->section.contains ("4 OF 4"));
  MOPPE_CHECK (play.current ()->route == fourth.route);
  // The navigator says "Mark on map" even when the highlighted row
  // in the letter says "Carry with close-ups".
  MOPPE_CHECK (play.depart (play.current (), 0));
  MOPPE_CHECK (play.outcome ()->kind == Decision::pin);
  MOPPE_CHECK (play.outcome ()->route == fourth.route);
  play.show (Backpack {}, held);
  answer (1);
  answer (3);
  answer (0);
  MOPPE_CHECK (play.outcome ()->letter == Letter::postcard);
  MOPPE_CHECK (play.outcome ()->reading == Reading::close_ups);
}

MOPPE_TEST (the_campsite_dial_depends_on_the_object_and_whats_in_the_pack) {
  using namespace game;
  Interaction play;
  play.show (Campfire { false });
  MOPPE_CHECK (play.current ()->form == ActionSheet::Form::notes);
  MOPPE_CHECK (play.current ()->options.front ().label == "Walk over");
  MOPPE_CHECK (play.answer (play.current (), 0));
  MOPPE_CHECK (play.outcome ()->kind == Decision::walk);

  play.show (Campfire { false, {}, Campfire::cold_grill });
  MOPPE_CHECK (play.current ()->options.front ().label == "Light grill");
  MOPPE_CHECK (play.answer (play.current (), 0));
  MOPPE_CHECK (play.outcome ()->kind == Decision::use);

  play.show (Campfire { true });
  const auto cook = play.current ();
  MOPPE_CHECK (cook->form == ActionSheet::Form::dial);
  MOPPE_CHECK (cook->options.front ().icon.kind == WheelAction::skillet);
  play.show (HungBed {});
  MOPPE_CHECK (!play.answer (cook, 0));
  MOPPE_CHECK (play.current ()->options.front ().icon.kind ==
               WheelAction::rest);
  MOPPE_CHECK (play.answer (play.current (), 0));
  MOPPE_CHECK (play.outcome ()->kind == Decision::use);

  play.show (FishingSpot { position (Vec3 (15, 2, 11)) });
  const auto cast = play.current ();
  MOPPE_CHECK (cast->options.front ().icon.kind == WheelAction::cast_line);
  MOPPE_CHECK (cast->options[2].label == "Walk to bank");
  MOPPE_CHECK (play.answer (cast, 1));
  MOPPE_CHECK (play.current ()->detail.find ("Strike") != std::string::npos);
  MOPPE_CHECK (play.answer (play.current (), 0));
  MOPPE_CHECK (play.outcome ()->kind == Decision::use);
}

MOPPE_TEST (the_pack_remembers_the_moment_it_was_opened) {
  using namespace game;
  using V = Affordance::Verb;
  using M = Affordance::Moment;
  Interaction play;
  Pack held;
  held.actions.push_back (
    { .verb = V::cook, .button = Button::use, .moment = M::turn });
  play.show (Backpack {}, held);
  MOPPE_CHECK (play.answer (play.current (), 0));
  MOPPE_CHECK (play.current ()->options.front ().label == "Turn the pan");
  MOPPE_CHECK (play.answer (play.current (), 0));
  const auto turn = play.outcome ()->act;
  MOPPE_CHECK (turn.same_offer (held.actions.front ()));
  auto next = turn;
  next.moment = M::eat;
  MOPPE_CHECK (!next.same_offer (turn));
  next.moment = M::burnt;
  MOPPE_CHECK (!next.same_offer (turn));
  next = turn;
  next.refused = true;
  MOPPE_CHECK (!next.same_offer (turn));
}

MOPPE_TEST (the_canteen_still_works_on_a_bank_too_shallow_to_cast) {
  using namespace game;
  const Scoop fill { position (Vec3 (0, 0, 2)), position (Vec3 (0, 0, 4)) };
  const FishingSpot lake { position (Vec3 (0, 0, 3)), fill };
  Interaction play;
  play.show (lake);
  const auto dial = play.current ();
  MOPPE_CHECK (dial->options[0].icon.kind == WheelAction::cast_line);
  MOPPE_CHECK (dial->options[1].icon.kind == WheelAction::canteen);
  MOPPE_CHECK (play.answer (dial, 2));
  const auto notes = play.current ();
  MOPPE_CHECK (notes->options[0].icon.kind == WheelAction::cast_line);
  MOPPE_CHECK (notes->options[1].icon.kind == WheelAction::canteen);
  MOPPE_CHECK (!play.answer (dial, 0));
  MOPPE_CHECK (play.answer (notes, 1));
  MOPPE_CHECK (play.outcome ()->kind == Decision::fill);
  play.show (lake);
  MOPPE_CHECK (play.answer (play.current (), 0));
  MOPPE_CHECK (play.outcome ()->kind == Decision::use);
  play.show (fill);
  MOPPE_CHECK (play.current ()->options[0].icon.kind == WheelAction::canteen);
  MOPPE_CHECK (play.answer (play.current (), 0));
  MOPPE_CHECK (play.outcome ()->kind == Decision::use);
}

MOPPE_TEST (a_pan_preserves_the_meal_and_the_moment_the_cook_chose) {
  using namespace game;
  using M = Affordance::Moment;
  const Pan pan { .on = true,
                  .since = play_time (10),
                  .count = 1,
                  .has_fish = true,
                  .fish = { .kind = FishKind::perch },
                  .eggs = 1 };
  const auto busy = inspect_pan (pan, play_time (11));
  const auto toss = inspect_pan (pan, play_time (13.38));
  const auto done = inspect_pan (pan, play_time (20));
  const auto burnt = inspect_pan (pan, play_time (90));
  MOPPE_CHECK (busy.action.moment == M::busy && busy.action.refused);
  MOPPE_CHECK (toss.action.moment == M::turn);
  MOPPE_CHECK (done.action.moment == M::eat);
  MOPPE_CHECK (burnt.action.moment == M::burnt);
  MOPPE_CHECK (!done.action.same_offer (toss.action));
  MOPPE_CHECK (!done.action.same_offer (burnt.action));
  Interaction play;
  play.show (Campfire { true, 0 });
  MOPPE_CHECK (play.current ()->title == "Beacon");
  MOPPE_CHECK (play.current ()->options.front ().icon.kind ==
               WheelAction::skillet);
  play.show (toss);
  const auto dial = play.current ();
  MOPPE_CHECK (dial->options.front ().label == "Turn the pan");
  MOPPE_CHECK (play.answer (dial, 1));
  const auto notes = play.current ();
  MOPPE_CHECK (notes->plate && notes->detail.contains ("Perch"));
  MOPPE_CHECK (notes->detail.contains ("1 egg"));
  MOPPE_CHECK (notes->detail.contains ("1 mushroom"));
  play.show (done);
  MOPPE_CHECK (!play.answer (notes, 0));
  MOPPE_CHECK (play.current ()->options.front ().label == "Eat supper");
}

MOPPE_TEST (the_second_tree_is_a_live_question_owned_by_the_first) {
  using namespace game;
  HammockTree birch { 17, render::ForestSpecies::Broadleaf, {} };
  Interaction play;
  play.show (birch);
  MOPPE_CHECK (play.current ()->form == ActionSheet::Form::notes);
  MOPPE_CHECK (!play.trees ());
  for (int i = 0; i != 2; ++i) {
    HammockTie tie;
    tie.tree.tree_index = 32 + i;
    tie.site.strap[0] = position (Vec3 (0, 1.5f, 20));
    tie.site.strap[1] = position (Vec3 (4, 1.5f, 20 + i));
    tie.site.girth[0] = tie.site.girth[1] = .12f * u::m;
    birch.partners.push_back (tie);
  }
  const auto& marked = birch.partners.front ().site;
  MOPPE_CHECK (hammock_span_label (marked) == "3.8 m");
  play.show (marked);
  MOPPE_CHECK (play.answer (play.current (), 1));
  MOPPE_CHECK (play.current ()->detail.contains ("3.8 m span"));
  play.show (birch);
  const auto dial = play.current ();
  MOPPE_CHECK (dial->title == "Birch");
  MOPPE_CHECK (dial->options.front ().icon.kind == WheelAction::hammock);
  MOPPE_CHECK (dial->options.front ().label == "Hang hammock");
  MOPPE_CHECK (play.answer (dial, 0));
  const auto first = play.trees ();
  MOPPE_CHECK (first && !play.current () && !play.outcome ());
  MOPPE_CHECK (first->id == 17 && first->partners.size () == 2);
  MOPPE_CHECK (!play.answer (dial, 0));
  MOPPE_CHECK (!play.tie (first, -1) && !play.tie (first, 2));
  MOPPE_CHECK (play.observe (first, { false }) ==
               Interaction::Status::withdrawn);
  MOPPE_CHECK (!play.trees () && play.outcome ()->kind == Decision::cancel);
  MOPPE_CHECK (!play.tie (first, 0));

  // Return via the field notes. Even the same choices at the same
  // location are a new offer, immune to an old click.
  play.show (birch);
  MOPPE_CHECK (play.answer (play.current (), 1));
  MOPPE_CHECK (play.answer (play.current (), 0));
  const auto next = play.trees ();
  MOPPE_CHECK (next && !play.tie (first, 1));
  MOPPE_CHECK (play.observe (first, { false }) == Interaction::Status::stale);
  MOPPE_CHECK (play.observe (next, { true }) == Interaction::Status::open);
  MOPPE_CHECK (play.tie (next, 1));
  MOPPE_CHECK (!play.trees () && !play.tie (next, 0));
  MOPPE_CHECK (play.outcome ()->kind == Decision::hang);
  MOPPE_CHECK (
    same_hammock_trees (play.outcome ()->hammock, birch.partners[1].site));
}

MOPPE_TEST (the_lens_only_leans_around_a_blocked_subject_with_a_clear_sweep) {
  const auto eye = position (Vec3 (31007, 15, 52000));
  const auto target = position (Vec3 (31007, 10.48f, 52007));
  const auto feet = position (Vec3 (31007, 10, 52005.7f));
  const auto clear = [] (auto, auto) { return true; };
  const auto move = game::see_past_walker (eye, target, feet, clear);
  MOPPE_CHECK (move.magnitude () > 1.f * u::m);
  const auto other =
    game::see_past_walker (eye, target, feet, [&] (position_t, position_t to) {
      return x_of (to) >= x_of (eye);
    });
  MOPPE_CHECK (x_of (move) * x_of (other) < 0.f * u::m2);
  const auto blocked =
    game::see_past_walker (eye, target, feet, [&] (position_t, position_t to) {
      return z_of (to) < z_of (target);
    });
  MOPPE_CHECK (blocked.magnitude () == meters_t {});
  const auto aside = position (Vec3 (31008, 10, 52005.7f));
  MOPPE_CHECK (game::see_past_walker (eye, target, aside, clear).magnitude () ==
               meters_t {});
}

MOPPE_TEST (portrait_mushroom_names_stay_inside_the_frame) {
  test::RecordingRenderer renderer;
  game::Hud hud;
  hud.load (renderer);
  for (const auto w : { 360.f, 390.f, 432.f }) {
    for (const auto fraction : { .47f, .5f, .53f }) {
      const auto x = w * fraction * u::pt;
      const auto y = 517.f * u::pt;
      const auto note = hud.callout (
        x, y, w * u::pt, 768.f * u::pt, "Funnel chanterelle", "", true);
      MOPPE_CHECK (note.x == x && note.y == y);
      MOPPE_CHECK (note.label.left > 4.f * u::pt);
      MOPPE_CHECK (note.label.right < (w - 4.f) * u::pt);
      MOPPE_CHECK (note.em >= 13.f * u::pt);
    }
  }
}

MOPPE_TEST (pin_the_clock_without_resting_or_enabling_wait) {
  using namespace game;
  test::TextRenderer renderer;
  Hud hud;
  hud.load (renderer);
  HudState state;
  state.frame_time = .1f * u::s;
  state.clock = 19.5f * u::h;
  state.on_foot = true;
  const auto glyphs = [&] {
    std::size_t count = 0;
    for (int i = 0; i < 10; ++i) {
      render::DrawList dl;
      render::TextList text;
      hud.draw (dl, text, state, 854.f * u::pt, 480.f * u::pt);
      count = text.quads ().size ();
    }
    return count;
  };
  const auto before = glyphs ();
  hud.toggle_clock ();
  MOPPE_CHECK (glyphs () >= before + 5);
  const auto hit = hud.prompt_hit (427.f * u::pt, 384.f * u::pt);
  MOPPE_CHECK (!hit || !hit->bench_clock);
  hud.toggle_clock ();
  MOPPE_CHECK (glyphs () == before);
}

MOPPE_TEST (a_bench_clock_only_accepts_holds_while_shown) {
  using namespace game;
  test::RecordingRenderer renderer;
  Hud hud;
  hud.load (renderer);
  for (const points_t w : { 360.f * u::pt, 854.f * u::pt }) {
    HudState state;
    state.frame_time = .1f * u::s;
    state.on_foot = state.resting = state.bench_clock = true;
    const auto draw = [&] {
      render::DrawList dl;
      render::TextList text;
      hud.draw (dl, text, state, w, 480.f * u::pt);
    };
    for (int i = 0; i < 10; ++i)
      draw ();
    const auto hit = [&] (points_t x) {
      auto h = hud.prompt_hit (w / 2 + x, 384.f * u::pt);
      return h && h->bench_clock;
    };
    MOPPE_CHECK (hit (-56.f * u::pt) && hit (60.f * u::pt) &&
                 !hit (126.f * u::pt));
    state.fast_clock = true;
    draw ();
    MOPPE_CHECK (hit (points_t {}));
    state.garden_seat = true;
    draw ();
    MOPPE_CHECK (!hit (points_t {}));
    const auto at_top = hud.prompt_hit (w / 2, 32.f * u::pt);
    MOPPE_CHECK (at_top && at_top->bench_clock);
    state.garden_seat = false;
    state.phone_open = true;
    draw ();
    MOPPE_CHECK (!hit (points_t {}));
    state.phone_open = state.resting = state.bench_clock = false;
    draw ();
    MOPPE_CHECK (!hit (-56.f * u::pt));
  }
}

MOPPE_TEST (shore_and_pan_controls_follow_the_live_offer) {
  using namespace game;
  using V = Affordance::Verb;
  using M = Affordance::Moment;
  test::RecordingRenderer renderer;
  Hud hud;
  hud.load (renderer);
  HudState state;
  state.on_foot = state.adventure = true;
  state.fish_total = 2;
  state.frame_time = .1f * u::s;
  const auto draw = [&] (Affordance a, const char* label) {
    state.prompt_act = a;
    state.prompt_key = a.button;
    state.prompt_keyed = state.prompt_unkeyed = label;
    render::DrawList dl;
    render::TextList text;
    hud.draw (dl, text, state, 912.f * u::pt, 420.f * u::pt);
  };
  const auto hit = [&] (int x) {
    return hud.prompt_hit (x * u::pt, 374.f * u::pt);
  };
  state.shore_cast = Affordance { .verb = V::cast, .button = Button::use };
  draw ({ .verb = V::take_water, .button = Button::hammock }, "Fill");
  MOPPE_CHECK (hit (380) && hit (380)->action &&
               hit (380)->action->same_offer (*state.shore_cast));
  MOPPE_CHECK (hit (530) && hit (530)->action &&
               hit (530)->action->verb == V::take_water);
  MOPPE_CHECK (hit (865) && hit (865)->basket);
  draw ({ .verb = V::filter_water, .moment = M::busy }, "Filtering");
  MOPPE_CHECK (hit (380) && hit (380)->action);
  MOPPE_CHECK (hit (530) && !hit (530)->action);
  state.shore_cast.reset ();
  state.fish_total = 0;
  draw ({ .verb = V::cook, .moment = M::busy }, "Frying");
  MOPPE_CHECK (!hit (330) && !hit (865));
  MOPPE_CHECK (hit (456) && !hit (456)->action);
  draw ({ .verb = V::cook, .button = Button::use, .moment = M::turn }, "Toss");
  MOPPE_CHECK (hit (456) && hit (456)->action &&
               hit (456)->action->moment == M::turn);
}

MOPPE_TEST (portrait_mushroom_prompt_clears_the_basket_and_chart) {
  using namespace game;
  test::RecordingRenderer renderer;
  Hud hud;
  hud.load (renderer);
  for (const auto w : { 360.f, 390.f, 432.f }) {
    const auto width = w * u::pt;
    const auto height = 768.f * u::pt;
    hud.reserve_chart (hud.chart_bounds (width, height));
    HudState state;
    state.frame_time = .1f * u::s;
    state.on_foot = true;
    state.basket_total = 1;
    state.prompt_key = Button::use;
    state.prompt_keyed = "Pick the funnel chanterelle";
    for (int i = 0; i < 3; ++i) {
      render::DrawList dl;
      render::TextList text;
      hud.draw (dl, text, state, width, height);
    }
    const auto hit = hud.prompt_hit ();
    MOPPE_CHECK (hit.has_value ());
    const auto box = hit->box;
    MOPPE_CHECK (box.left >= hud.chart_bounds (width, height).right);
    MOPPE_CHECK (box.right <= width && box.bottom <= height);
    MOPPE_CHECK (box.right < width - 90.f * u::pt ||
                 box.top > height - 36.f * u::pt);
    hud.reserve_chart (std::nullopt);
  }
}

MOPPE_TEST (portrait_directions_leave_the_fingerpost_in_view) {
  using namespace game;
  test::RecordingRenderer renderer;
  Hud hud;
  hud.load (renderer);
  auto guide = std::make_shared<Directions> ();
  auto road = std::make_shared<PostedRoute> ();
  road->name = "Aspkrog";
  road->line.points = { plan_position (0, 0), plan_position (360, 0) };
  road->sections.emplace_back (
    terrain::WayTier::Highway, false, false, false, true);
  guide->ways.assign (7, road); // A full page, including More and Back.
  guide->riding = true;
  Interaction play;
  play.show (Signpost { 7, guide });
  for (int page = 0; page < 2; ++page) {
    ActionWheel wheel;
    wheel.offer (play.current ());
    for (auto h : { 640.f, 768.f, 844.f }) {
      const auto w = h * 9.f / 16.f;
      render::DrawList dl;
      render::TextList text;
      render::CurveList curves;
      hud.draw_sheet (dl, text, curves, w * u::pt, h * u::pt, wheel);
      MOPPE_CHECK (!dl.vertices ().empty ());
      for (const auto& v : dl.vertices ())
        if (v.color.a > 127) // The soft shadow may extend past the page.
          MOPPE_CHECK (v.py >= 0.f && v.py < .61f * h);
      // Check the painted rows still own their taps after fitting.
      int rows = 0;
      for (int y = 0; y < h; ++y)
        if (wheel.point (hud.sheet_hit (wheel, .5f * w * u::pt, y * u::pt),
                         true) &&
            wheel.index () == rows)
          ++rows;
      MOPPE_CHECK (rows == int (play.current ()->options.size ()));
    }
    MOPPE_CHECK (play.answer (play.current (), 0));
  }
}

MOPPE_TEST (notebook_taps_belong_to_the_last_painted_page) {
  using namespace game;
  test::RecordingRenderer renderer;
  Hud hud;
  hud.load (renderer);
  auto page = std::make_shared<ActionSheet> ();
  page->form = ActionSheet::Form::pack;
  page->title = "In the pack";
  page->options = { { WheelAction::pack, "Open" },
                    { WheelAction::back, "Leave" } };
  ActionWheel wheel;
  wheel.offer (page);
  render::DrawList dl;
  render::TextList text;
  render::CurveList curves;
  const auto draw = [&] (points_t width, points_t height) {
    dl.clear ();
    text.clear ();
    curves.clear ();
    hud.draw_sheet (dl, text, curves, width, height, wheel);
  };
  const auto hit = [&] (points_t x, points_t y) {
    return hud.sheet_hit (wheel, x, y);
  };
  draw (960.f * u::pt, 540.f * u::pt);
  const auto x = 480.f * u::pt;
  auto y = points_t {};
  while (y < 540.f * u::pt && !hit (x, y))
    y += 1.f * u::pt;
  MOPPE_CHECK (hit (x, y) && hit (x, y).index == 0);
  // A new fit to the same typeset page moves the hit boxes too.
  draw (360.f * u::pt, 640.f * u::pt);
  MOPPE_CHECK (!hit (x, y));
  draw (960.f * u::pt, 540.f * u::pt);
  MOPPE_CHECK (hit (x, y) && hit (x, y).index == 0);
  // A new question with identical words must wait for its own paint.
  wheel.offer (std::make_shared<ActionSheet> (*page));
  MOPPE_CHECK (!hit (x, y));
  std::weak_ptr<const ActionSheet> question = wheel.sheet ();
  draw (960.f * u::pt, 540.f * u::pt);
  MOPPE_CHECK (hit (x, y) && hit (x, y).index == 0);
  wheel.close ();
  MOPPE_CHECK (question.expired () && !hit (x, y));
}

MOPPE_TEST (the_navigator_and_the_open_board_agree_until_interrupted) {
  using namespace game;
  Interaction play;
  for (bool riding : { false, true })
    for (bool trail : { false, true }) {
      auto way = std::make_shared<PostedRoute> ();
      way->name = "Ulvfors";
      way->trail = trail;
      way->line.points = { plan_position (0, 0), plan_position (10, 0) };
      way->sections.emplace_back (
        terrain::WayTier::Highway, false, false, false, true);
      auto guide = std::make_shared<Directions> ();
      guide->riding = riding;
      guide->ways = { way };
      const Signpost sign { 7, guide };
      const auto expected = riding && !trail ? Decision::ride : Decision::pin;

      play.show (sign);
      const auto board = play.current ();
      MOPPE_CHECK (play.depart (board, 0));
      play.withdraw ();
      MOPPE_CHECK (play.outcome ()->kind == expected);
      MOPPE_CHECK (play.outcome ()->route == way);
      MOPPE_CHECK (!play.depart (board, 0));

      play.show (sign);
      MOPPE_CHECK (play.answer (play.current (), 0));
      const auto detail = play.current ();
      MOPPE_CHECK (!play.depart (detail, -1));
      MOPPE_CHECK (!play.depart (detail, int (detail->options.size ())));
      play.withdraw ();
      MOPPE_CHECK (!play.depart (detail, 0));
      MOPPE_CHECK (play.outcome ()->kind == Decision::cancel);
      play.show (sign);
      MOPPE_CHECK (play.answer (play.current (), 0));
      MOPPE_CHECK (!play.depart (detail, 0));
      MOPPE_CHECK (play.answer (play.current (), 0));
      MOPPE_CHECK (play.outcome ()->kind == expected);
      MOPPE_CHECK (play.outcome ()->route == way);
    }
}

MOPPE_TEST (only_the_live_page_can_lose_its_subject_or_the_bars) {
  using namespace game;
  using Status = Interaction::Status;
  using Controls = Interaction::Controls;
  using Presence = Interaction::Presence;
  Interaction play;
  auto way = std::make_shared<PostedRoute> ();
  way->name = "Ulvfors";
  way->line.points = { plan_position (0, 0), plan_position (10, 0) };
  way->sections.emplace_back (
    terrain::WayTier::Highway, false, false, false, true);
  auto guide = std::make_shared<Directions> ();
  guide->riding = true;
  guide->ways = { way };
  const Signpost sign { 7, guide };
  const Controls drive { .riding = true, .manual = true };
  for (const Interaction::Observation lost :
       { Interaction::Observation (drive),
         Interaction::Observation (Presence { false }) }) {
    play.show (sign);
    const auto board = play.current ();
    MOPPE_CHECK (play.observe (board, Presence { true }) == Status::open);
    MOPPE_CHECK (play.observe (board, Controls { true, false }) ==
                 Status::open);
    MOPPE_CHECK (play.answer (board, 0));
    const auto page = play.current ();
    MOPPE_CHECK (play.observe (board, lost) == Status::stale);
    MOPPE_CHECK (play.current () == page && !play.outcome ());
    MOPPE_CHECK (play.observe (page, lost) == Status::withdrawn);
    MOPPE_CHECK (!play.current () && !play.depart (page, 0));
    MOPPE_CHECK (play.outcome ()->kind == Decision::cancel);

    // Reversing the callbacks leaves the committed ride alone.
    play.show (sign);
    const auto replacement = play.current ();
    MOPPE_CHECK (play.observe (page, lost) == Status::stale);
    MOPPE_CHECK (play.depart (replacement, 0));
    MOPPE_CHECK (play.observe (replacement, lost) == Status::stale);
    MOPPE_CHECK (play.outcome ()->kind == Decision::ride);
    MOPPE_CHECK (play.outcome ()->route == way);
  }

  // On foot the same keys browse. A new sighting can still end the page.
  guide->riding = false;
  play.show (sign);
  const auto page = play.current ();
  MOPPE_CHECK (play.observe (page, Controls { false, true }) == Status::open);
  MOPPE_CHECK (play.current () == page && !play.outcome ());
  MOPPE_CHECK (play.observe (page, Presence { false }) == Status::withdrawn);
  MOPPE_CHECK (!play.answer (page, 0));
}

MOPPE_TEST (fingerpost_offers_only_an_unbroken_road_to_the_rider) {
  using namespace game;
  Interaction play;
  play.show (Signpost { 7 });
  MOPPE_CHECK (!play.current ());
  MOPPE_CHECK (play.outcome ()->kind == Decision::cancel);

  auto book = std::make_shared<Directions> ();
  auto road = std::make_shared<PostedRoute> ();
  road->name = "Ulvfors";
  road->line.points = { plan_position (0, 0), plan_position (10, 0) };
  road->sections.emplace_back (
    terrain::WayTier::Highway, false, false, false, true);
  auto trail = std::make_shared<PostedRoute> (*road);
  trail->trail = true;
  trail->name = "Örntoppen";
  book->riding = true;
  book->ways = { trail, road };
  play.show (Signpost { 7, book });
  const auto opening = play.current ();
  MOPPE_CHECK (opening->focus == 1 && opening->options[0].board == trail);
  MOPPE_CHECK (play.depart (opening, opening->focus));
  MOPPE_CHECK (play.outcome ()->kind == Decision::ride);
  auto partial = std::make_shared<PostedRoute> (*road);
  partial->walk = 911.f * u::m;
  partial->name = "Aspfallet";
  book->ways = { trail, partial, road };
  play.show (Signpost { 7, book });
  MOPPE_CHECK (play.current ()->focus == 2);
  MOPPE_CHECK (play.answer (play.current (), 1));
  MOPPE_CHECK (play.current ()->options.front ().label ==
               "Ride near Aspfallet");
  MOPPE_CHECK (play.answer (play.current (), 2));
  MOPPE_CHECK (play.current ()->focus == 1);
  MOPPE_CHECK (play.depart (play.current (), 1));
  MOPPE_CHECK (play.outcome ()->route == partial);
  book->ways.assign (6, trail);
  book->ways.push_back (road);
  book->ways[1] = std::make_shared<PostedRoute> (*trail);
  play.show (Signpost { 7, book });
  const auto trail_map = play.current ();
  MOPPE_CHECK (!play.depart (trail_map, 6));
  MOPPE_CHECK (play.depart (trail_map, 1));
  MOPPE_CHECK (play.outcome ()->kind == Decision::pin);
  MOPPE_CHECK (play.outcome ()->route == book->ways[1]);
  play.show (Signpost { 7, book });
  MOPPE_CHECK (!play.depart (trail_map, 0));
  MOPPE_CHECK (play.answer (play.current (), 6));
  MOPPE_CHECK (play.depart (play.current (), 0));
  MOPPE_CHECK (play.outcome ()->kind == Decision::ride);
  MOPPE_CHECK (play.outcome ()->route == road);
  play.show (Signpost { 7, book });
  const auto boards = play.current ();
  MOPPE_CHECK (boards && boards->options.size () == 8);
  MOPPE_CHECK (boards->options.front ().board == trail);
  MOPPE_CHECK (play.answer (boards, 1));
  MOPPE_CHECK (play.current ()->options.front ().label == "Show on map");
  MOPPE_CHECK (play.current ()->route == book->ways[1]);
  MOPPE_CHECK (!play.answer (boards, 1));
  MOPPE_CHECK (play.answer (play.current (), 1));
  ActionWheel menu;
  menu.offer (play.current (), true);
  MOPPE_CHECK (menu.index () == 1);
  MOPPE_CHECK (play.answer (play.current (), 6));
  MOPPE_CHECK (play.current ()->options.front ().label == "Ulvfors");
  MOPPE_CHECK (play.answer (play.current (), 0));
  MOPPE_CHECK (play.current ()->options.front ().label == "Ride to Ulvfors");
  MOPPE_CHECK (play.answer (play.current (), 0));
  MOPPE_CHECK (play.outcome ()->kind == Decision::ride);
  MOPPE_CHECK (play.outcome ()->route == road);
  auto walking = std::make_shared<Directions> ();
  walking->ways.push_back (road);
  play.show (Signpost { 5, walking });
  MOPPE_CHECK (play.answer (play.current (), 0));
  MOPPE_CHECK (play.answer (play.current (), 0));
  MOPPE_CHECK (play.outcome ()->kind == Decision::pin);
  MOPPE_CHECK (play.outcome ()->route == road);
  play.show (Signpost { 7, book });
  MOPPE_CHECK (play.answer (play.current (), 6));
  MOPPE_CHECK (play.answer (play.current (), 0));
  const auto old = play.current ();
  play.withdraw ();
  MOPPE_CHECK (!play.answer (old, 0));
  MOPPE_CHECK (play.outcome ()->kind == Decision::cancel);
}

MOPPE_TEST (a_submillimetre_pan_survives_the_camera_relative_projection) {
  // At this X a float step is 7.8125 mm. Move through a rounding
  // boundary without losing the slow motion on either side of it.
  const auto pan = position (Vec3 (69015.f, 72.f, 17398.f));
  const auto rotation = Mat4::look_at (
    Vec3 (), normalized (Vec3 (-.4f, -.7f, -.5f)), Vec3 (0, 1, 0));
  for (int step = 0; step < 100; ++step) {
    const auto offset =
      displacement (Vec3 (.305f + step * .00035f, .47f, .33f));
    const auto eye = pan + quantity_cast<isq::position_vector> (offset);
    render::FrameParams params {};
    params.view = rotation * Mat4::translation (-position_value (eye));
    params.eye_residual = game::eye_residual (pan, offset, eye);
    const auto actual = params.relative_view ().transform_point (
      position_value (pan) - position_value (eye));
    const auto expected =
      rotation.transform_vector (-displacement_value (offset));
    MOPPE_CHECK (length (actual - expected) < 1.e-6f);
  }
}
