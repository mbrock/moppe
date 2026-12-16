#include <moppe/game/interaction.hh>
#include <moppe/game/sauna_room.hh>

#include <tests/test.hh>

using namespace moppe;
using namespace moppe::game;

MOPPE_TEST (sauna_controls_address_the_object_the_visitor_chose) {
  using A = SaunaIntent;
  Sauna s;
  const auto outside = sauna_offer (SaunaOffer::sill, s, false, false);
  MOPPE_CHECK (outside.offers (A::enter) && outside.offers (A::open));
  MOPPE_CHECK (!outside.offers (A::close));
  MOPPE_CHECK (!sauna_offer (SaunaOffer::stove, s, false, false).count);
  MOPPE_CHECK (!sauna_offer (SaunaOffer::block, s, true, false).count);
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
  s.apply (SaunaAction::toggle_door);
  MOPPE_CHECK (!sauna_action (play.outcome ()->intent, s));
  const auto inside = sauna_offer (SaunaOffer::sill, s, true, false);
  MOPPE_CHECK (inside.offers (A::close) && inside.offers (A::leave));

  play.show (inside);
  MOPPE_CHECK (!play.answer (door, 1));
  const auto fresh = play.current ();
  play.withdraw ();
  MOPPE_CHECK (!play.current () && !play.answer (fresh, 0));
  MOPPE_CHECK (play.outcome ()->kind == Decision::cancel);
}

MOPPE_TEST (sauna_heat_and_fuel_determine_the_wedges_on_the_dial) {
  using A = SaunaIntent;
  Sauna heat;
  auto stove = [&] {
    return sauna_offer (SaunaOffer::stove, heat, true, false);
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
  MOPPE_CHECK (
    sauna_offer (SaunaOffer::pail, heat, true, false).offers (A::refill));
  MOPPE_CHECK (!sauna_offer (SaunaOffer::stove, heat, true, true).count);
  MOPPE_CHECK (
    sauna_offer (SaunaOffer::bench, heat, true, true).offers (A::rise));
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

MOPPE_TEST (sauna_each_salvaged_seat_has_a_distinct_action) {
  Sauna heat;
  using F = SaunaOffer;
  using I = SaunaIntent;
  for (const auto side : { F::left, F::right }) {
    const auto take = sauna_offer (side, heat, false, false);
    MOPPE_CHECK (take.count == 1);
    MOPPE_CHECK (take.offers (side == F::left ? I::left_seat : I::right_seat));
    MOPPE_CHECK (!sauna_offer (side, heat, true, false).count);
    MOPPE_CHECK (sauna_offer (side, heat, false, true).offers (I::rise));
    MOPPE_CHECK (!sauna_offer (F::bench, heat, false, true).count);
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
