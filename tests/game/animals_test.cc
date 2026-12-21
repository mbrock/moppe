#include <moppe/game/animal_render.hh>
#include <moppe/game/animals.hh>
#include <moppe/game/flocks.hh>
#include <moppe/game/frame_view.hh>

#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <cmath>

using namespace moppe;
using namespace moppe::game;

namespace {
  // A made country 2 km square: a gentle slope rising east, grazed open
  // within 400 m of a farm at (1000, 1000), forest beyond it, and a lake
  // of radius 60 m at (1150, 1000) beside the pasture.
  constexpr float animals_test_size = 2000.0f;

  bool animals_test_in_lake (float x, float z) {
    return std::hypot (x - 1150.0f, z - 1000.0f) < 60.0f;
  }

  AnimalGround animals_test_country () {
    return {
      .ground =
        [] (plan_position_t p) {
          return terrain::surface_elevation_point (
            (100.0f + 0.03f * plan_value (p).x ()) * u::m);
        },
      .dry =
        [] (plan_position_t p) {
          return !animals_test_in_lake (plan_value (p).x (),
                                        plan_value (p).z ());
        },
      .pasture =
        [] (plan_position_t p) {
          const float x = plan_value (p).x (), z = plan_value (p).z ();
          const bool open = std::hypot (x - 1000.0f, z - 1000.0f) < 400.0f;
          return Pasture { .grazed = (open ? 0.85f : 0.0f) * proportion[one],
                           .forest = (open ? 0.0f : 0.5f) * proportion[one] };
        },
      .period =
        plan_extent (animals_test_size * u::m, animals_test_size * u::m),
    };
  }

  Animals animals_test_farm () {
    const AnimalGround country = animals_test_country ();
    const Fold folds[] = { { .kind = Fold::Kind::farm,
                             .at =
                               position (Vec3 (1000.0f, 130.0f, 1000.0f)) } };
    Animals animals;
    animals.rebuild (plan_animals (
      country,
      folds,
      position (Vec3 (1800.0f, 0.0f, 1800.0f)),
      plan_extent (animals_test_size * u::m, animals_test_size * u::m),
      7));
    return animals;
  }
}

MOPPE_TEST (a_machine_across_the_seam_flushes_the_same_birds_for_both_players) {
  const auto ground = animals_test_country ();
  const auto seat = position (Vec3 (2, 100, 50));
  sky::Flock flock { .seats = { seat }, .count = 1, .centre = seat };
  Presence people[] { { .position = position (Vec3 (1980, 100, 50)) },
                      { .position = position (Vec3 (900, 100, 50)) } };
  const auto advance = [&] (sky::Flock& f, int steps) {
    for (int i = 0; i < steps; ++i)
      sky::step ({ &f, 1 },
                 ground,
                 people,
                 play_time (40 + i / 30.),
                 clock_time (9),
                 (1.f / 30) * u::s);
  };
  advance (flock, 30);
  MOPPE_CHECK (flock.lift == seconds_t {});
  auto peer = flock;
  people[0].machine = true;
  advance (flock, 120);
  std::swap (people[0], people[1]);
  advance (peer, 115);
  const auto flying = sky::pose (flock, 0, play_time (44));
  MOPPE_CHECK (y_of (flying.feet) > 114.f * u::m);
  MOPPE_CHECK (flying.feet == sky::pose (peer, 0, play_time (44)).feet);
  people[1].machine = false;
  advance (flock, 330);
  MOPPE_CHECK (sky::pose (flock, 0, play_time (55)).feet == seat);
}

MOPPE_TEST (wagtail_waits_on_the_next_post_until_a_second_approach) {
  const auto ground = animals_test_country ();
  const auto gate = position (Vec3 (0, 101, 0));
  const auto post = position (Vec3 (2.6f, 101, 0));
  const auto stone = position (Vec3 (9, 100, 1));
  sky::Flock f { .kind = sky::Kind::wagtail,
                 .site = sky::Site::fence,
                 .seats = { gate, post, stone },
                 .count = 1,
                 .centre = gate };
  const auto approach = [&] (meters_t gap) {
    const Presence walker[] {
      { .position = gate + as_move (displacement ({}, {}, gap)) }
    };
    for (int i = 0; i < 60; ++i)
      sky::step ({ &f, 1 },
                 ground,
                 walker,
                 play_time (i / 30.),
                 clock_time (9),
                 (1.f / 30) * u::s);
    return sky::pose (f, 0, play_time (2)).feet;
  };
  MOPPE_CHECK (approach (8.f * u::m) == gate);
  MOPPE_CHECK (approach (6.8f * u::m) == post);
  MOPPE_CHECK (approach (5.f * u::m) == stone);
}

MOPPE_TEST (oystercatchers_warn_then_leave_in_file_toward_the_water) {
  const auto ground = animals_test_country ();
  const auto seat = position (Vec3 (100, 103, 50));
  sky::Flock pair { .kind = sky::Kind::oystercatcher,
                    .site = sky::Site::coast,
                    .seats = { seat, position (Vec3 (100, 103, 49)) },
                    .count = 2,
                    .centre = seat };
  const Presence walker { .position = position (Vec3 (66, 103, 50)) };
  const auto now = play_time (44);
  const auto tick = [&] (int n) {
    while (n--)
      sky::step (
        { &pair, 1 }, ground, { &walker, 1 }, now, clock_time (9), .02f * u::s);
  };
  tick (10);
  MOPPE_CHECK (pair.safe > seconds_t {} &&
               sky::pose (pair, 0, now).feet == seat);
  tick (10);
  MOPPE_CHECK (z_of (sky::pose (pair, 0, now).feet) > z_of (seat));
  MOPPE_CHECK (sky::pose (pair, 1, now).feet == pair.seats.back ());
  tick (100);
  MOPPE_CHECK (x_of (sky::pose (pair, 1, now).feet) > x_of (seat));
}

MOPPE_TEST (a_swallow_drops_before_opening_its_wings) {
  const auto seat = position (Vec3 (0, 103.25f, 0));
  sky::Flock f { .kind = sky::Kind::swallow,
                 .site = sky::Site::wire,
                 .seats = { seat },
                 .count = 1,
                 .centre = seat };
  const Presence walker { .position = position (Vec3 (0, 100, 4)) };
  const auto ground = animals_test_country ();
  for (int i = 1; i <= 4; ++i) {
    const auto now = play_time (100 + .1 * i);
    sky::step (
      { &f, 1 }, ground, { &walker, 1 }, now, clock_time (15), .1f * u::s);
    const auto p = sky::pose (f, 0, now);
    MOPPE_CHECK (y_of (p.feet) < y_of (seat));
    MOPPE_CHECK ((p.spread > proportion_t {}) == (i > 1));
  }
}

MOPPE_TEST (mallards_paddle_before_a_pursuing_skiff_flushes_them) {
  const auto ground = animals_test_country ();
  const auto at = position (Vec3 (1150, 140, 1000));
  sky::Flock pair { .kind = sky::Kind::mallard,
                    .site = sky::Site::afloat,
                    .seats = { at, position (Vec3 (1152, 140, 1000)) },
                    .count = 2,
                    .centre = at };
  const auto approach = [&] (meters_t distance, int ticks) {
    const Presence skiff { .position =
                             at - as_move (displacement ({}, {}, distance)),
                           .machine = true };
    for (int i = 0; i < ticks; ++i)
      sky::step ({ &pair, 1 },
                 ground,
                 { &skiff, 1 },
                 play_time (i / 30.),
                 clock_time (7),
                 (1.f / 30) * u::s);
  };
  approach (27.f * u::m, 60);
  const auto afloat = sky::pose (pair, 0, play_time (2));
  MOPPE_CHECK (z_of (afloat.feet) > z_of (at) + .8f * u::m);
  MOPPE_CHECK (y_of (afloat.feet) == y_of (at));
  approach (18.f * u::m, 15);
  MOPPE_CHECK (y_of (sky::pose (pair, 0, play_time (2.5)).feet) > 143.f * u::m);
  approach (45.f * u::m, 360);
  MOPPE_CHECK (y_of (sky::pose (pair, 0, play_time (14)).feet) == y_of (at));
}

MOPPE_TEST (an_eagle_drops_off_the_lip_then_soars_back_to_its_seat) {
  const auto ground = animals_test_country ();
  const auto seat = position (Vec3 (0, 100, 0));
  sky::Flock eagle { .kind = sky::Kind::eagle,
                     .site = sky::Site::crag,
                     .seats = { seat },
                     .count = 1,
                     .centre = seat };
  const auto tick = [&] (int i, meters_t range) {
    const Presence visitor { .position =
                               seat + as_move (displacement ({}, {}, range)) };
    const auto now = play_time (i * .25);
    sky::step (
      { &eagle, 1 }, ground, { &visitor, 1 }, now, clock_time (9), .25f * u::s);
    return sky::pose (eagle, 0, now);
  };
  MOPPE_CHECK (tick (0, 141.f * u::m).feet == seat);
  for (int i = 1; i < 8; ++i)
    tick (i, 139.f * u::m);
  const auto dive = tick (8, 139.f * u::m);
  MOPPE_CHECK (z_of (dive.feet) > 10.f * u::m &&
               y_of (dive.feet) < y_of (seat));
  for (int i = 9; i <= 360; ++i)
    tick (i, 200.f * u::m);
  MOPPE_CHECK (y_of (sky::pose (eagle, 0, play_time (90)).feet) > 140.f * u::m);
  for (int i = 361; i <= 432; ++i)
    tick (i, 200.f * u::m);
  MOPPE_CHECK (sky::pose (eagle, 0, play_time (108)).feet == seat);
}

MOPPE_TEST (great_tits_bound_to_a_higher_twig_when_approached) {
  const auto ground = animals_test_country ();
  const auto seat = position (Vec3 (2, 102, 50));
  sky::Flock pair { .kind = sky::Kind::tit,
                    .site = sky::Site::tree,
                    .seats = { seat, position (Vec3 (2.4f, 102, 50)) },
                    .count = 2,
                    .centre = seat,
                    .refuge = displacement (Vec3 (0, 2, -6)) };
  Presence walker { .position = position (Vec3 (2, 102, 55)) };
  const auto tick = [&] (int n) {
    for (int i = 0; i < n; ++i)
      sky::step ({ &pair, 1 },
                 ground,
                 { &walker, 1 },
                 play_time (1),
                 clock_time (9),
                 .03125f * u::s);
    return sky::pose (pair, 0, play_time (1));
  };
  MOPPE_CHECK (tick (1).feet == seat);
  walker.position = position (Vec3 (2, 102, 54));
  MOPPE_CHECK (tick (2).spread == 1.f * proportion[one]);
  MOPPE_CHECK (sky::pose (pair, 1, play_time (1)).spread == proportion_t {});
  MOPPE_CHECK (tick (8).spread == proportion_t {});
  MOPPE_CHECK (tick (26).feet == position (Vec3 (2, 104, 44)));
}

MOPPE_TEST (a_sandpiper_skims_to_the_other_bank_and_stays_there) {
  const auto ground = animals_test_country ();
  const auto a = position (Vec3 (0, 100, 0));
  const auto b = position (Vec3 (24, 100, 0));
  sky::Flock f { .kind = sky::Kind::sandpiper,
                 .site = sky::Site::bank,
                 .seats = { a, b },
                 .count = 1,
                 .centre = position (Vec3 (12, 99.9f, 5)) };
  Presence walker { .position = position (Vec3 (0, 100, -17)) };
  const auto tick = [&] {
    sky::step ({ &f, 1 },
               ground,
               { &walker, 1 },
               play_time (0),
               clock_time (6),
               .1f * u::s);
  };
  tick ();
  MOPPE_CHECK (f.lift == seconds_t {});
  walker.position = position (Vec3 (0, 100, -15));
  for (int i = 0; i < 12; ++i)
    tick ();
  const auto flight = sky::pose (f, 0, play_time (1.2));
  MOPPE_CHECK ((flight.feet - position (Vec3 (12, 100.08f, 5))).magnitude () <
               .01f * u::m);
  for (int i = 0; i < 30; ++i)
    tick ();
  MOPPE_CHECK (f.lift == seconds_t {} && f.seats.front () == b);
}

MOPPE_TEST (the_evening_flock_fits_in_one_distant_draw) {
  sky::Flock flock { .site = sky::Site::roost,
                     .centre = position (Vec3 (0, 0, 110)) };
  const auto ground = animals_test_country ();
  const auto now = play_time (24);
  render::DrawList dl;
  sky::step ({ &flock, 1 }, ground, {}, now, clock_time (17), .02f * u::s);
  sky::draw (dl, { &flock, 1 }, {}, ground.period, now);
  MOPPE_CHECK (flock.count >= 200 && dl.runs ().size () == 1);
  MOPPE_CHECK (dl.vertices ().size () <= 36u * flock.count);
  sky::step ({ &flock, 1 }, ground, {}, now, clock_time (12), .02f * u::s);
  MOPPE_CHECK (flock.count == 0);
}

MOPPE_TEST (the_stock_grazes_round_its_farm_and_keeps_out_of_the_water) {
  const AnimalGround country = animals_test_country ();
  Animals animals = animals_test_farm ();
  int stock = 0;
  for (const Animal& a : animals.animals ())
    stock += traits (a.species).stock;
  MOPPE_CHECK (stock >= 12);

  // Two minutes with nobody about: each of the stock spends time with
  // its head down in the grass, and some of them walk on to fresh grass,
  // all of them staying on the pasture and out of the lake.
  std::vector<float> cropping (animals.animals ().size (), 0.0f);
  std::vector<Vec3> start;
  for (const Animal& a : animals.animals ())
    start.push_back (position_value (a.position));
  const float dt = 1.0f / 30.0f;
  for (int step = 0; step < 120 * 30; ++step) {
    animals.step (country,
                  {},
                  position (Vec3 (1000, 0, 1000)),
                  5000.0f * u::m,
                  seconds (dt));
    for (std::size_t i = 0; i < animals.animals ().size (); ++i) {
      const Animal& a = animals.animals ()[i];
      const Vec3& p = position_value (a.position);
      MOPPE_CHECK (!animals_test_in_lake (p[0], p[2]));
      if (a.head > 0.9f * head_carriage[one])
        cropping[i] += dt;
    }
  }
  int walked = 0;
  for (std::size_t i = 0; i < animals.animals ().size (); ++i) {
    const Animal& a = animals.animals ()[i];
    if (!traits (a.species).stock)
      continue;
    MOPPE_CHECK (cropping[i] > 20.0f);
    const Vec3& p = position_value (a.position);
    MOPPE_CHECK (std::hypot (p[0] - 1000.0f, p[2] - 1000.0f) < 420.0f);
    walked += std::hypot (p[0] - start[i][0], p[2] - start[i][2]) > 5.0f;
  }
  MOPPE_CHECK (walked >= 3);
}

MOPPE_TEST (
  an_animal_moves_off_from_someone_coming_close_and_is_never_run_down) {
  const AnimalGround country = animals_test_country ();
  Animals animals = animals_test_farm ();
  // Pick a sheep, the warier of the stock, and walk straight at it.
  std::size_t sheep = 0;
  while (animals.animals ()[sheep].species != Species::sheep)
    ++sheep;
  const Vec3 at = position_value (animals.animals ()[sheep].position);
  Presence walker { .position = position (at + Vec3 (-15.0f, 0.0f, 0.0f)),
                    .velocity = velocity (Vec3 (1.4f, 0.0f, 0.0f)) };
  const float dt = 1.0f / 30.0f;
  bool fled = false;
  for (int step = 0; step < 8 * 30; ++step) {
    walker.position = position (position_value (walker.position) +
                                velocity_value (walker.velocity) * dt);
    const Presence presences[] = { walker };
    animals.step (
      country, presences, position (at), 5000.0f * u::m, seconds (dt));
    fled |= animals.animals ()[sheep].doing == Animal::Doing::fleeing;
  }
  MOPPE_CHECK (fled);
  // The walker has passed well beyond where the sheep stood; the sheep
  // is away to one side or ahead, out of reach.
  const Vec3 now = position_value (animals.animals ()[sheep].position);
  const Vec3& passed = position_value (walker.position);
  MOPPE_CHECK (std::hypot (now[0] - passed[0], now[2] - passed[2]) > 3.0f);

  // A machine driven straight through a herd at speed never overlaps an
  // animal: each is shoved aside and runs.
  Animals herd = animals_test_farm ();
  const position_t middle = herd.animals ()[0].position;
  Presence jeep { .position = position (position_value (middle) +
                                        Vec3 (-40.0f, 0.0f, 0.0f)),
                  .velocity = velocity (Vec3 (12.0f, 0.0f, 0.0f)),
                  .machine = true };
  for (int step = 0; step < 7 * 30; ++step) {
    jeep.position = position (position_value (jeep.position) +
                              velocity_value (jeep.velocity) * dt);
    const Presence presences[] = { jeep };
    herd.step (country, presences, middle, 5000.0f * u::m, seconds (dt));
    for (const Animal& a : herd.animals ())
      MOPPE_CHECK (
        std::hypot (
          position_value (a.position)[0] - position_value (jeep.position)[0],
          position_value (a.position)[2] - position_value (jeep.position)[2]) >
        0.4f * meters_value (traits (a.species).length) + 0.5f);
  }
}

MOPPE_TEST (a_grazing_animal_reaches_the_grass_with_its_muzzle) {
  const auto ground = [] (float x, float) { return 10.0f + 0.1f * x; };
  const terrain::ElevationField field = [&ground] (plan_position_t at) {
    return terrain::surface_elevation_point (
      ground (meters_value (x_of (at)), meters_value (z_of (at))) * u::m);
  };
  for (int s = 0; s < species_count; ++s) {
    Animal a;
    a.species = static_cast<Species> (s);
    a.position = position (Vec3 (3.0f, ground (3.0f, 0.0f), 0.0f));
    a.heading = 0.4f * u::rad;
    a.head = 1.0f * head_carriage[one];
    // The moose browses the shrubs rather than the grass.
    const Vec3 muzzle = position_value (animal_muzzle (a, field));
    const float above = a.species == Species::moose ? 0.55f : 0.0f;
    MOPPE_CHECK_NEAR (muzzle[1], ground (muzzle[0], muzzle[2]) + above, 0.12f);
    // Head up, it is well clear of the ground.
    a.head = 0.0f * head_carriage[one];
    const Vec3 up = position_value (animal_muzzle (a, field));
    MOPPE_CHECK (up[1] - ground (up[0], up[2]) > 0.35f);
  }
}

// In a barn the stock is kept: a cow tied in its stall stands there with
// its head to the manger however long it is watched, and the pigs root
// about their pen without leaving it.
MOPPE_TEST (the_barns_stock_stays_in_its_stalls_and_pen) {
  const AnimalGround country = animals_test_country ();
  const Vec3 stall (1000.0f, 130.0f, 1500.0f), pen (1004.0f, 130.0f, 1500.0f);
  const Stall stalls[] = {
    { .species = Species::cow,
      .at = position (stall),
      .heading = 1.2f * u::rad },
    { .species = Species::pig,
      .at = position (pen),
      .heading = 0.3f * u::rad,
      .half_along = 1.4f * u::m,
      .half_across = 1.0f * u::m,
      .count = 3 },
  };
  Animals animals;
  animals.rebuild (plan_animals (
    country,
    {},
    position (Vec3 (1800.0f, 0.0f, 1800.0f)),
    plan_extent (animals_test_size * u::m, animals_test_size * u::m),
    7,
    stalls));
  int cows = 0, pigs = 0;
  for (const Animal& a : animals.animals ())
    if (a.indoors)
      (a.species == Species::cow ? cows : pigs) += 1;
  MOPPE_CHECK (cows == 1 && pigs == 3);
  const float dt = 1.0f / 30.0f;
  bool moved = false;
  std::vector<Vec3> start;
  for (const Animal& a : animals.animals ())
    start.push_back (position_value (a.position));
  for (int step = 0; step < 180 * 30; ++step) {
    // Someone walks back and forth before them.
    const float x = 1002.0f + 4.0f * std::sin (step * dt * 0.3f);
    const Presence walker { .position = position (Vec3 (x, 130.0f, 1497.0f)) };
    const Presence presences[] = { walker };
    animals.step (
      country, presences, position (stall), 500.0f * u::m, seconds (dt));
    for (std::size_t i = 0; i < animals.animals ().size (); ++i) {
      const Animal& a = animals.animals ()[i];
      if (!a.indoors)
        continue;
      if (a.species == Species::cow) {
        MOPPE_CHECK (std::hypot (position_value (a.position)[0] - stall[0],
                                 position_value (a.position)[2] - stall[2]) <
                     1e-3f);
        MOPPE_CHECK_NEAR (radians_value (a.heading), 1.2f, 1e-4f);
        continue;
      }
      // Within the pen, in its own frame.
      const Vec3 along (std::sin (0.3f), 0.0f, std::cos (0.3f));
      const Vec3 across (along[2], 0.0f, -along[0]);
      const Vec3 d = position_value (a.position) - pen;
      MOPPE_CHECK (std::abs (dot (d, along)) <= 1.4f + 1e-3f);
      MOPPE_CHECK (std::abs (dot (d, across)) <= 1.0f + 1e-3f);
      if (length (position_value (a.position) - start[i]) > 0.3f)
        moved = true;
    }
  }
  MOPPE_CHECK (moved);
}

// Animals keep off built roads and their immediate verges: they never spawn
// on the carriageway, and even if one is pushed onto it they move off
// instead of lingering to graze there.
MOPPE_TEST (animals_do_not_spawn_or_linger_on_built_roads) {
  AnimalGround country = animals_test_country ();
  const auto base_pasture = country.pasture;
  country.pasture = [base_pasture] (plan_position_t p) {
    Pasture out = base_pasture (p);
    const meters_t across = abs (x_of (p) - 1000.0f * u::m);
    if (across < 10.0f * u::m) {
      const float t =
        std::clamp ((meters_value (across) - 5.5f) / 4.5f, 0.0f, 1.0f);
      out.road = (1.0f - t * t * (3.0f - 2.0f * t)) * proportion[one];
    }
    return out;
  };
  const Fold folds[] = {
    { .kind = Fold::Kind::trailhead,
      .at = position (Vec3 (1000.0f, 130.0f, 1000.0f)) },
    { .kind = Fold::Kind::farm,
      .at = position (Vec3 (1000.0f, 130.0f, 1120.0f)) },
  };
  Animals animals;
  animals.rebuild (plan_animals (
    country,
    folds,
    position (Vec3 (1000.0f, 130.0f, 1000.0f)),
    plan_extent (animals_test_size * u::m, animals_test_size * u::m),
    19));
  MOPPE_CHECK (!animals.animals ().empty ());
  for (const Animal& a : animals.animals ())
    MOPPE_CHECK (country.pasture (plan (a.position)).road <=
                 0.05f * proportion[one]);

  const seconds_t dt = seconds (1.0f / 30.0f);
  for (int step = 0; step < 90 * 30; ++step)
    animals.step (country,
                  {},
                  position (Vec3 (1000.0f, 0.0f, 1000.0f)),
                  5000.0f * u::m,
                  dt);
  for (const Animal& a : animals.animals ()) {
    if (a.doing == Animal::Doing::grazing || a.doing == Animal::Doing::standing)
      MOPPE_CHECK (country.pasture (plan (a.position)).road <=
                   0.25f * proportion[one]);
  }
}

MOPPE_TEST (animal_shadow_pass_keeps_casters_behind_camera) {
  Animal horse;
  horse.species = Species::horse;
  horse.position = position (Vec3 (1000.0f, 130.0f, 990.0f));
  const Animal list[] = { horse };
  const auto ground = [] (plan_position_t) {
    return terrain::surface_elevation_point (130.0f * u::m);
  };
  const position_t camera = position (Vec3 (1000.0f, 132.0f, 1000.0f));
  const direction_t forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
  const plan_extent_t period = plan_extent (2000.0f * u::m, 2000.0f * u::m);

  moppe::test::RecordingRenderer r;
  // Empty animal list must not bake GPU meshes.
  render_animals (r,
                  {},
                  ground,
                  camera,
                  forward,
                  0.0f * u::s,
                  70.0f * u::m,
                  period,
                  0,
                  false);
  MOPPE_CHECK (r.baked_vertex_counts.empty ());

  // Main scene pass culls the horse standing 10 m behind the camera.
  render_animals (r,
                  list,
                  ground,
                  camera,
                  forward,
                  0.0f * u::s,
                  70.0f * u::m,
                  period,
                  0,
                  false);
  MOPPE_CHECK (r.meshes_drawn == 0);

  // Shadow pass retains casters behind the camera so their shadows still reach
  // into the view.
  render_animals (r,
                  list,
                  ground,
                  camera,
                  forward,
                  0.0f * u::s,
                  70.0f * u::m,
                  period,
                  0,
                  true);
  MOPPE_CHECK (r.meshes_drawn == 12);
}
