#include <moppe/game/interaction.hh>
#include <moppe/game/sauna_dolly.hh>
#include <moppe/game/sauna_model.hh>
#include <moppe/game/sauna_room.hh>
#include <moppe/game/sauna_site.hh>

#include <tests/test.hh>

using namespace moppe;
using namespace moppe::game;

MOPPE_TEST (sauna_controls_address_the_object_the_visitor_chose) {
  using A = SaunaIntent;
  Sauna s;
  const auto outside =
    sauna_offer (SaunaOffer::sill, s, SaunaArea::outside, false);
  MOPPE_CHECK (outside.offers (A::enter) && outside.offers (A::open));
  MOPPE_CHECK (!outside.offers (A::close));
  MOPPE_CHECK (
    !sauna_offer (SaunaOffer::stove, s, SaunaArea::outside, false).count);
  MOPPE_CHECK (
    !sauna_offer (SaunaOffer::block, s, SaunaArea::hot, false).count);
  Interaction play;
  play.show (outside);
  auto door = play.current ();
  MOPPE_CHECK (door && door->options.size () == 3);
  MOPPE_CHECK (door->options.front ().icon.kind == WheelAction::sauna);
  MOPPE_CHECK (door->options.back ().icon.kind == WheelAction::back);
  MOPPE_CHECK (play.answer (door, 1));
  MOPPE_CHECK (!play.current () && !play.answer (door, 1));
  MOPPE_CHECK (play.outcome ()->kind == Decision::sauna);
  MOPPE_CHECK (play.outcome ()->intent == A::open);
  // A second visitor opened it during our approach.
  s.apply (SaunaAction::toggle_entry);
  MOPPE_CHECK (!sauna_action (play.outcome ()->intent, s));
  const auto inside =
    sauna_offer (SaunaOffer::sill, s, SaunaArea::lobby, false);
  MOPPE_CHECK (inside.offers (A::close) && inside.offers (A::leave));

  play.show (inside);
  MOPPE_CHECK (!play.answer (door, 1));
  const auto fresh = play.current ();
  play.withdraw ();
  MOPPE_CHECK (!play.current () && !play.answer (fresh, 0));
  MOPPE_CHECK (play.outcome ()->kind == Decision::cancel);
}

MOPPE_TEST (a_stick_reaches_each_room_without_an_aimed_cursor) {
  using A = SaunaIntent;
  SaunaRoom room;
  const auto choices = [&] (SaunaArea where) {
    room.area = where;
    const auto use = room.use (sauna_layout::inner_sill, {}, true);
    MOPPE_CHECK (use.label && use.intent == A::none);
    return sauna_offer (use.fixture, room.heat, where, false);
  };
  const auto foyer = choices (SaunaArea::lobby);
  MOPPE_CHECK (foyer.offers (A::bathe) && foyer.offers (A::leave) &&
               foyer.offers (A::climb_up));
  const auto cold = choices (SaunaArea::hot);
  MOPPE_CHECK (cold.offers (A::sit) && cold.offers (A::light) &&
               cold.offers (A::cool) && cold.offers (A::pour) &&
               cold.offers (A::bank) && cold.offers (A::feed));
  MOPPE_CHECK (room.heat.apply (SaunaAction::light));
  const auto hot = choices (SaunaArea::hot);
  MOPPE_CHECK (!hot.offers (A::light) && hot.offers (A::pour));
  for (int i = 0; i < Sauna::bucket_capacity; ++i)
    MOPPE_CHECK (room.heat.apply (SaunaAction::pour));
  const auto empty = choices (SaunaArea::hot);
  MOPPE_CHECK (empty.offers (A::refill) && !empty.offers (A::pour));
  const auto loft = choices (SaunaArea::loft);
  MOPPE_CHECK (loft.offers (A::sleep_left) && loft.offers (A::sleep_right) &&
               loft.offers (A::climb_down));
  Interaction play;
  play.show (loft);
  const auto beds = play.current ();
  MOPPE_CHECK (beds && beds->options[0].icon.kind == WheelAction::blanket);
  MOPPE_CHECK (beds->options[1].icon.kind == WheelAction::quilt);
  MOPPE_CHECK (play.answer (beds, 1));
  MOPPE_CHECK (play.outcome ()->intent == A::sleep_right);
  for (const auto& actions : { cold, hot, empty, foyer, loft }) {
    play.show (actions);
    const auto sheet = play.current ();
    MOPPE_CHECK (sheet && sheet->options.size () == actions.count + 1);
    ActionWheel wheel;
    wheel.offer (sheet, true);
    for (int i = 0; i < wheel.count (); ++i) {
      wheel.stick ({}, {});
      wheel.stick (libm::cos (wheel.angle (i)) * control_signal[one],
                   libm::sin (wheel.angle (i)) * control_signal[one]);
      MOPPE_CHECK (wheel.index () == i);
    }
    play.withdraw ();
  }
}

MOPPE_TEST (sauna_heat_and_fuel_determine_the_wedges_on_the_dial) {
  using A = SaunaIntent;
  Sauna heat;
  auto stove = [&] {
    return sauna_offer (SaunaOffer::stove, heat, SaunaArea::hot, false);
  };
  MOPPE_CHECK (stove ().offers (A::light));
  MOPPE_CHECK (stove ().offers (A::feed) && stove ().offers (A::bank));
  MOPPE_CHECK (heat.apply (SaunaAction::light));
  MOPPE_CHECK (heat.apply (SaunaAction::feed));
  MOPPE_CHECK (heat.apply (SaunaAction::feed));
  MOPPE_CHECK (heat.apply (SaunaAction::toggle_draft));
  MOPPE_CHECK (stove ().offers (A::pour) && stove ().offers (A::draw));
  MOPPE_CHECK (!stove ().offers (A::feed));
  MOPPE_CHECK (!sauna_action (A::bank, heat));
  for (int i = 0; i < Sauna::bucket_capacity; ++i)
    MOPPE_CHECK (heat.apply (SaunaAction::pour));
  MOPPE_CHECK (!stove ().offers (A::pour));
  MOPPE_CHECK (sauna_offer (SaunaOffer::pail, heat, SaunaArea::hot, false)
                 .offers (A::refill));
  MOPPE_CHECK (
    !sauna_offer (SaunaOffer::stove, heat, SaunaArea::hot, true).count);
  MOPPE_CHECK (sauna_offer (SaunaOffer::bench, heat, SaunaArea::hot, true)
                 .offers (A::rise));
}

MOPPE_TEST (sauna_water_commits_once_at_contact_even_across_a_long_frame) {
  for (auto tick : { 1.f / 120, 1.f / 60, .12f, .9f, 9.5f }) {
    SaunaRoom room;
    MOPPE_CHECK (room.lift ());
    MOPPE_CHECK (!room.lift ());
    int hits = 0;
    for (auto t = seconds_t {}; t < 12.f * u::s; t += tick * u::s) {
      const auto dt = tick * u::s;
      if (room.advance (dt, dt, sauna_celsius (5), true, true)) {
        MOPPE_CHECK (t < SaunaRoom::contact);
        MOPPE_CHECK (t + dt >= SaunaRoom::contact);
        MOPPE_CHECK (room.heat.apply (SaunaAction::pour));
        ++hits;
      }
    }
    MOPPE_CHECK (hits == 1 &&
                 room.heat.ladles () == Sauna::bucket_capacity - 1);
    MOPPE_CHECK (room.lift ());
  }
}

MOPPE_TEST (sauna_lens_and_hinge_follow_their_own_clocks) {
  SaunaRoom room;
  const auto dt = .23f * u::s;
  room.heat.apply (SaunaAction::toggle_door);
  room.advance (dt, 18.f * u::s, sauna_celsius (5), false, true);
  MOPPE_CHECK (room.view > proportion_t {} && !room.revealed ());
  MOPPE_CHECK (room.door < .5f * proportion[one]);
  room.advance (dt, dt, sauna_celsius (5), true, true);
  MOPPE_CHECK (room.door > .5f * proportion[one] && room.revealed ());
  room.heat.apply (SaunaAction::toggle_door);
  const auto before = room.inside;
  room.advance (dt, dt, sauna_celsius (5), true, true);
  MOPPE_CHECK (room.inside > before);
  room.advance (1.3f * u::s, dt, sauna_celsius (5), false, false);
  MOPPE_CHECK (room.view == proportion_t {} && !room.revealed ());
  MOPPE_CHECK (room.door == proportion_t {});
}

MOPPE_TEST (sauna_lens_recedes_without_a_zoom_bump_at_the_door) {
  const auto full = 1.f * proportion[one];
  SaunaShot shot { .approach = full };
  const auto height = [] (SaunaLens frame) {
    const radians_t angle = frame.lens * .5f;
    return (frame.focus - frame.eye).magnitude () *
           (libm::sin (angle) / libm::cos (angle));
  };
  const auto outside = sauna_lens (shot);
  shot.inside = full;
  const auto open = sauna_lens (shot);
  MOPPE_CHECK (open.lens < 16.f * u::deg);
  MOPPE_CHECK (open.lens < outside.lens * .45f);
  MOPPE_CHECK (y_of (open.eye) > 15.f * u::m);
  MOPPE_CHECK ((open.eye - open.focus).magnitude () > 24.f * u::m);
  for (int i = 0; i <= 60; ++i) {
    const auto f = i / 60.f;
    shot.inside = f * full;
    const auto camera = sauna_lens (shot);
    const auto expected = height (outside) * (1.f - f) + height (open) * f;
    MOPPE_CHECK (abs (height (camera) - expected) < .001f * u::m);
    MOPPE_CHECK (camera.lens > 0.f * u::deg);
    MOPPE_CHECK (x_of (camera.eye) < x_of (camera.focus));
  }
  shot.aspect = .6f * aspect_ratio[one];
  const auto tall = sauna_lens (shot);
  MOPPE_CHECK (height (tall) * .6f >= height (open));
}

MOPPE_TEST (the_porch_keeps_both_chairs_and_the_door_in_reach) {
  namespace at = sauna_layout;
  for (const auto aspect : { .47f, 1.f, 1.33f, 1.6f, 16.f / 9, 2.4f }) {
    for (int i = 0; i <= 20; ++i) {
      const auto lens = sauna_lens ({ .approach = (.05f * i) * proportion[one],
                                      .aspect = aspect * aspect_ratio[one] });
      const auto aim = direction_value (direction_of (lens.focus - lens.eye));
      const auto right = normalized (cross (aim, Vec3 (0, 1, 0)));
      const auto above = cross (right, aim);
      const auto half = lens.lens * .5f;
      const auto slope = libm::sin (half) / libm::cos (half);
      for (auto target : { sauna_chairs ()[0].cushion,
                           sauna_chairs ()[1].cushion,
                           at::handle,
                           at::block }) {
        const auto d = displacement_value (target - lens.eye);
        const auto height = dot (d, aim) * slope;
        MOPPE_CHECK (std::abs (dot (d, right)) < height * aspect * .82f);
        MOPPE_CHECK (std::abs (dot (d, above)) < height * .82f);
      }
    }
  }
}

MOPPE_TEST (sauna_each_salvaged_seat_has_a_distinct_action) {
  Sauna heat;
  using F = SaunaOffer;
  using I = SaunaIntent;
  for (const auto side : { F::left, F::right }) {
    const auto take = sauna_offer (side, heat, SaunaArea::outside, false);
    MOPPE_CHECK (take.count == 1);
    MOPPE_CHECK (take.offers (side == F::left ? I::left_seat : I::right_seat));
    MOPPE_CHECK (!sauna_offer (side, heat, SaunaArea::hot, false).count);
    MOPPE_CHECK (
      sauna_offer (side, heat, SaunaArea::outside, true).offers (I::rise));
    MOPPE_CHECK (!sauna_offer (F::bench, heat, SaunaArea::outside, true).count);
  }
  SaunaRoom room;
  room.intent = I::left_seat;
  room.frame (4.f * u::s);
  MOPPE_CHECK (room.veranda == 1.f * proportion[one]);
  room.seated = room.on_porch = true;
  room.intent = I::none;
  room.frame (4.f * u::s);
  MOPPE_CHECK (room.veranda == 1.f * proportion[one]);
  MOPPE_CHECK (!room.revealed ());
  room.seated = room.on_porch = false;
  room.frame (4.f * u::s);
  MOPPE_CHECK (room.veranda == proportion_t {});
}

MOPPE_TEST (sauna_dolly_respects_marks_and_avoids_vertical_singularities) {
  const auto dolly =
    SaunaDolly::parse ("1,-3,1,7,-2,1,2,30,5,-2,2,5,-3,1,2,34");
  MOPPE_CHECK (dolly.has_value ());
  MOPPE_CHECK (dolly->at (0.f * u::s).eye == dolly->from.camera.eye);
  MOPPE_CHECK (dolly->at (9.f * u::s).focus == dolly->to.camera.focus);
  const auto mid = dolly->at (3.f * u::s);
  MOPPE_CHECK_NEAR (meters_value (z_of (mid.eye)), 6.f, .001f);
  MOPPE_CHECK (mid.lens == 32.f * u::deg);
  MOPPE_CHECK (!SaunaDolly::parse (nullptr));
  MOPPE_CHECK (!SaunaDolly::parse ("1,-3"));
  MOPPE_CHECK (!SaunaDolly::parse ("0,0,1,3,0,0,0,30,1,0,1,-3,0,0,0,30"));
  MOPPE_CHECK (!SaunaDolly::parse ("2,0,1,3,0,0,0,30,2,0,1,2,0,0,0,30"));
}

MOPPE_TEST (sauna_interior_cameras_keep_the_ceiling) {
  namespace at = sauna_layout;
  MOPPE_CHECK (at::indoors (displacement (1.f * u::m, 1.6f * u::m, {})));
  const auto loft = displacement (at::ridge, 4.f * u::m, {});
  MOPPE_CHECK (at::indoors (loft));
  MOPPE_CHECK (!at::indoors (displacement (-2.f * u::m, 4.f * u::m, {})));
  MOPPE_CHECK (!at::indoors (displacement (at::ridge, 6.f * u::m, {})));
  MOPPE_CHECK (!at::indoors (displacement ({}, 1.5f * u::m, 3.f * u::m)));
}

MOPPE_TEST (sauna_insert_returns_to_play_between_shots) {
  const SaunaInserts cuts ("1,-3,1,7,-2,1,2,30,5,-2,2,5,-3,1,2,34;"
                           "5,-1,1,7,-2,1,2,35,8,-2,2,5,-3,1,2,30;"
                           "10,1,1,7,-2,1,2,40,12,2,2,5,-3,1,2,32");
  MOPPE_CHECK (cuts.camera (0.f * u::s) == 0);
  MOPPE_CHECK (cuts.camera (1.f * u::s) == 1);
  MOPPE_CHECK (cuts.camera (5.f * u::s) == 2);
  MOPPE_CHECK (cuts.camera (8.f * u::s) == 0);
  MOPPE_CHECK (cuts.camera (11.f * u::s) == 3);
  MOPPE_CHECK (cuts.camera (12.f * u::s) == 0);
  MOPPE_CHECK (SaunaInserts (nullptr).camera (1.f * u::s) == 0);
  bool rejected = false;
  try {
    SaunaInserts bad ("1,-3,1,7,-2,1,2,30,5,-2,2,5,-3,1,2,34;"
                      "4,-1,1,7,-2,1,2,35,8,-2,2,5,-3,1,2,30");
  } catch (const std::runtime_error&) {
    rejected = true;
  }
  MOPPE_CHECK (rejected);
}
