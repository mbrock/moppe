#include <moppe/environment.hh>
#include <moppe/game/cable_cradle_model.hh>
#include <moppe/game/companion.hh>
#include <moppe/game/companion_codec.hh>
#include <moppe/game/companion_link.hh>
#include <moppe/game/companion_transport.hh>
#include <moppe/game/companionship.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/hud.hh>
#include <moppe/game/input_frame.hh>
#include <moppe/game/mushrooms.hh>
#include <moppe/game/sand_controls.hh>
#include <moppe/map/surface.hh>

#include <moppe/platform/voice.hh>

#include <tests/game/road_fixture.hh>
#include <tests/test.hh>

#include <algorithm>
#include <chrono>
#include <limits>
#include <map>
#include <thread>
#include <vector>

using namespace moppe;
using namespace moppe::game;

namespace {
  CompanionSnapshot companion_test_walker (float x, double sent) {
    CompanionSnapshot snapshot;
    snapshot.player = 7;
    snapshot.sent = link_time (sent);
    snapshot.world = world_tag ("play-2048-123");
    snapshot.day_hours = clock_time (9.25);
    snapshot.mode = Doing::on_foot ();
    snapshot.fleet.bike.position = position (Vec3 (10, 20, 30));
    WalkerPose walker;
    walker.position = position (Vec3 (x, 20, 30));
    walker.stride_phase = 0.9f * proportion[one];
    snapshot.walker = walker;
    return snapshot;
  }
}

static CableCar test_cable_span () {
  CableCar car;
  car.top = position (Vec3 (0, 120, 0));
  car.bottom = position (Vec3 (0, 80, 1000));
  car.span = 1000.f * u::m;
  car.rise = 35.f * u::m;
  car.right = unit_direction (Vec3 (1, 0, 0));
  car.forward = unit_direction (Vec3 (0, 0, 1));
  return car;
}

MOPPE_TEST (the_cradle_stops_on_the_wire_before_each_brake_catches) {
  auto car = test_cable_span ();
  auto& line = car.line;
  line.outing = 1;
  constexpr auto frame = 1.f * u::s / 60;
  for (int i = 1; i <= 3; ++i) {
    line.trims = line.pulls = i;
    car.advance_swing (line.pull);
    car.swing = .14f * u::s; // In the green but off centre.
    MOPPE_CHECK (abs (car.tilt ()) < CableCar::centre);
    line.travel = i * line.pull - frame;
    const auto approach = car.trolley ();
    line.travel = i * line.pull;
    const auto stop = car.trolley ();
    MOPPE_CHECK ((stop - approach).magnitude () < .001f * u::m);
    MOPPE_CHECK_NEAR (meters_value (z_of (stop)), 476.f + 12.f * i, .001f);

    auto peer = line;
    ++peer.catches;
    line.hear (peer);
    MOPPE_CHECK (car.trolley () == stop);
    const auto axis = Mat4::rotation (car.cradle_tilt (), Vec3 (0, 0, 1));
    const auto grip = stop + as_move (displacement (axis.transform_vector (
                               cable_cradle_model::pivot)));
    const auto wire = car.cable (car.carriage (true), true) +
                      as_move (along (car.right, 3.2f * u::m));
    MOPPE_CHECK ((grip - wire).magnitude () < .001f * u::m);
    car.advance_swing (1.f * u::s);
    MOPPE_CHECK (abs (car.cradle_tilt () - car.tilt ()) < .001f * u::rad);
  }
}

MOPPE_TEST (the_cabin_load_follows_it_across_the_fixed_pylon) {
  auto car = test_cable_span ();
  const auto quarter = .25f * proportion[one];
  const auto midpoint = .5f * proportion[one];
  const auto first = car.cable (quarter);
  const auto second = car.cable (3.f * quarter);
  const auto support = car.cable (midpoint);
  car.line.crossing = 60.f * u::s;
  MOPPE_CHECK (y_of (car.cable (quarter)) < y_of (first));
  MOPPE_CHECK (abs (x_of (car.cable (quarter))) > .001f * u::m);
  MOPPE_CHECK (car.cable (3.f * quarter) == second);
  MOPPE_CHECK (car.cable (midpoint) == support);
  // Both roll and pitch move the floor, but never pull the grip off the wire.
  car.line.crossing = 90.75f * u::s;
  const auto grip =
    car.cabin () + as_move (displacement (
                     car.cabin_axes ().transform_vector (Vec3 (0, 3.4f, 0))));
  const auto on_wire =
    car.cable ((meters_value (z_of (grip)) / 1000.f) * proportion[one]);
  MOPPE_CHECK ((grip - on_wire).magnitude () < .001f * u::m);
  MOPPE_CHECK (abs (z_of (grip) - z_of (car.cabin ())) > .05f * u::m);
  car.line.crossing = 120.f * u::s;
  MOPPE_CHECK (car.cable (quarter) == first);
  MOPPE_CHECK (y_of (car.cable (3.f * quarter)) < y_of (second));
  MOPPE_CHECK (car.cable (midpoint) == support);
  MOPPE_CHECK (abs (x_of (car.cabin ())) > .01f * u::m);
  car.line.crossing = CableSignal::duration;
  MOPPE_CHECK (abs (x_of (car.cabin ())) < .001f * u::m);
}

MOPPE_TEST (cable_stations_latch_across_late_packets_but_not_replays) {
  auto lower = companion_test_walker (2.f, 1.);
  lower.cable = { .outing = 8,
                  .latched = CableSignal::power | CableSignal::tension };
  CableSignal upper { .outing = 8,
                      .latched = CableSignal::met | CableSignal::drive };
  const auto heard = decode (encode (lower));
  MOPPE_CHECK (heard.has_value ());
  upper.hear (heard->cable);
  MOPPE_CHECK (upper.running ());
  lower.cable = upper;
  lower.cable.cradle = true;
  lower.cable.travel = CableSignal::approach;
  lower.cable.catches = 2;
  const auto pylon = decode (encode (lower));
  MOPPE_CHECK (pylon && pylon->cable.cradle);
  upper.hear (pylon->cable);
  upper.hear (heard->cable);
  MOPPE_CHECK (!upper.cradle && upper.catches == 2 && !upper.repaired ());
  lower.cable.cradle = false;
  lower.cable.boarded = true;
  lower.cable.catches = 3;
  lower.cable.crossing = CableSignal::duration;
  const auto dinner = decode (encode (lower));
  MOPPE_CHECK (dinner && dinner->cable.boarded);
  upper.hear (dinner->cable);
  MOPPE_CHECK (upper.repaired () && !upper.arrived ());
  upper.boarded = true;
  upper.hear (dinner->cable);
  MOPPE_CHECK (upper.arrived () && upper.repaired ());
  CableSignal replay { .outing = 9 };
  replay.hear (upper);
  MOPPE_CHECK (!replay.running () && !replay.arrived ());
  lower.cable.catches = 4;
  MOPPE_CHECK (!decode (encode (lower)));
}

MOPPE_TEST (nearby_companions_meet_open_palms_only_when_both_wave) {
  auto sent = companion_test_walker (12.5f, 4.0);
  sent.walker->heading = unit_direction (Vec3 (0, 0, -1));
  sent.walker->point_hand[1] = 1.f * proportion[one];
  sent.walker->waving[1] = true;
  const auto got = decode (encode (sent));
  MOPPE_CHECK (got && got->walker);
  if (!got || !got->walker)
    return;
  const auto& friend_pose = *got->walker;
  auto b = pose_avatar (local_walker (friend_pose, friend_pose.position), {});
  WalkerPose local;
  local.point_hand[1] = 1.f * proportion[one];
  auto a = pose_avatar (local, {});
  const auto normal = 1.f * scale_factor[one];
  const auto taller = 1.05f * scale_factor[one];
  const auto near = displacement (Vec3 (0, .03f, .8f));
  const auto waving = b.wrist[1];
  MOPPE_CHECK (!high_five (a, normal, b, taller, near)); // pointing
  local.waving[1] = true;
  local.holding_phone = true;
  a = pose_avatar (local, {});
  MOPPE_CHECK (!high_five (a, normal, b, taller, near)); // occupied
  local.holding_phone = false;
  a = pose_avatar (local, {});
  MOPPE_CHECK (!high_five (a, normal, b, taller, near * 2.f));
  MOPPE_CHECK ((b.wrist[1] - waving).magnitude () == meters_t {});
  MOPPE_CHECK (high_five (a, normal, b, taller, near));
  const auto pad = [] (const AvatarSkeleton& k) {
    return k.wrist[1] - position_t {} +
           along (k.hand[1]->fingers, .050f * u::m) -
           along (k.hand[1]->knuckles, .024f * u::m);
  };
  const auto gap = pad (a) - near - pad (b) * 1.05f;
  MOPPE_CHECK (gap.magnitude () < .0001f * u::m);
  for (const auto* k : { &a, &b }) {
    MOPPE_CHECK (k->relax[1] == 1.f * blend_weight[one]);
    MOPPE_CHECK (y_of (k->wrist[1]) > y_of (k->shoulder[1]));
    const auto upper = (k->elbow[1] - k->shoulder[1]).magnitude ();
    const auto lower = (k->wrist[1] - k->elbow[1]).magnitude ();
    MOPPE_CHECK (abs (upper - avatar_size::upper_arm) < .0001f * u::m);
    MOPPE_CHECK (abs (lower - avatar_size::forearm) < .0001f * u::m);
  }
}

MOPPE_TEST (companion_cameras_follow_players_and_cycle_back_home) {
  auto a = companion_test_walker (1.f, 1.);
  a.camera = { a.walker->position,
               unit_direction (Vec3 (1, 0, 0)),
               unit_direction (Vec3 (0, 0, 1)),
               52.f * u::deg,
               true };
  const auto decoded = decode (encode (a));
  MOPPE_CHECK (decoded && decoded->camera.helmet);
  MOPPE_CHECK (decoded->camera.lens == a.camera.lens);
  MOPPE_CHECK (direction_value (decoded->camera.up)[2] > .99f);
  MOPPE_CHECK (direction_value (decoded->camera.forward)[0] > .99f);
  auto b = a;
  b.sent = link_time (1.04);
  b.camera.eye = position (Vec3 (3, 20, 30));
  const auto middle = blend (*decoded, b, .5f * blend_weight[one]);
  MOPPE_CHECK_NEAR (position_value (middle.camera.eye)[0], 2.f, .01f);
  Companionship party;
  party.cycle_camera ();
  MOPPE_CHECK (!party.watched ());
  b.player = 8;
  party.active = { a, CompanionSnapshot {}, b };
  party.cycle_camera ();
  MOPPE_CHECK (party.watched () && party.watched ()->player == 7);
  party.cycle_camera ();
  MOPPE_CHECK (party.watched () && party.watched ()->player == 8);
  party.cycle_camera ();
  MOPPE_CHECK (!party.watched ());
  party.cycle_camera ();
  party.active.erase (party.active.begin ());
  MOPPE_CHECK (!party.watched ());
  party.forget ();
  MOPPE_CHECK (!party.watching);
}

MOPPE_TEST (a_companion_snapshot_survives_the_wire) {
  CompanionSnapshot sent = companion_test_walker (12.5f, 4.0);
  sent.sequence = 99;
  sent.walker->heading = unit_direction (Vec3 (1, 0, 0));
  sent.walker->grounded = false;
  sent.walker->swimming = true;
  sent.walker->look_pitch = -0.3f * inclination[u::rad];
  sent.fleet.bike.wheel_spin = 123.0f * u::rad;
  sent.hung = true;
  sent.hammock.strap[0] = position (Vec3 (1, 2, 3));
  sent.hammock.strap[1] = position (Vec3 (5, 2, 3));
  sent.hammock.girth[1] = 0.2f * u::m;
  sent.hammock_load = 0.75f * proportion[one];
  sent.hearth_laid = true;
  sent.hearth = position (Vec3 (3, 2, 5));
  sent.fire_burn = 0.5f * proportion[one];
  sent.beacons = 0b101;
  sent.pan_on = true;
  sent.pan_place = position (Vec3 (3.3f, 2.2f, 5));
  sent.pan_cooked = 0.8f * proportion[one];
  sent.pan_count = 2;
  sent.pan_mushrooms[1] = 77;
  sent.pick_used = 4;
  sent.pick_count = 40;
  sent.picks_from = 38;
  sent.picks = { 1001, 1002 };
  sent.fleet.boat.position = position (Vec3 (40, 0, 9));
  sent.fleet.boat.velocity = velocity (Vec3 (0, 0, 6.5f));
  sent.bus_clock = play_time (4321.25);
  sent.bus = 1;
  sent.bus_seat = 1;
  sent.fleet.jet_ski.position = position (Vec3 (60, 0.1f, -14));
  sent.fleet.jet_ski.steer = -0.3f * u::rad;
  sent.fleet.jet_ski.lean = 0.25f * u::rad;
  sent.fleet.jet_ski.velocity = velocity (Vec3 (-15, 0, 2));
  sent.fleet.tractor.trailer_position = position (Vec3 (-20, 3, 8));
  sent.fleet.tractor.trailer_forward = unit_direction (Vec3 (0.6f, 0, 0.8f));
  sent.fleet.tractor.trailer_wheel_drop = { 0.02f * u::m, -0.04f * u::m };
  sent.fleet.tractor.trailer_spin = 1.5f * u::rad;
  sent.play_time = play_time (123.5);
  sent.world_info = {
    .tag = sent.world,
    .seed = 4321,
    .resolution = 2048,
    .extent_hm = 100,
    .land_version = 14,
    .cache_version = 43,
    .profile = 3,
    .backend = 1,
  };
  sent.ride_target = 0x1122334455667788ULL;
  sent.sling_hooked = true;
  sent.sling_load = Machine::jeep;
  sent.sling_taut = true;
  sent.helm_rod = RodPose {
    .raise = 0.7f * inclination[u::rad],
    .bend = 0.65f * proportion[one],
    .water = position (Vec3 (55, 0, 12)),
    .out = 0.9f * proportion[one],
    .arc = 1.2f * u::m,
    .tight = 0.8f * proportion[one],
    .fish_on = true,
    .fish = { .kind = FishKind::perch, .length = 0.34f * u::m },
    .wriggle = 0.4f * game::wriggle[one],
  };
  sent.walker->rope_end = position (Vec3 (14.5f, 20.5f, 30.2f));
  sent.walker->rod = RodPose {
    .raise = 0.6f * inclination[u::rad],
    .bend = 0.35f * proportion[one],
    .water = position (Vec3 (22.0f, 19.5f, 31.0f)),
    .out = 1.0f * proportion[one],
    .arc = 0.5f * u::m,
    .tight = 0.5f * proportion[one],
  };
  sent.pan_has_fish = true;
  sent.pan_fish = { .kind = FishKind::pike, .length = 0.62f * u::m };
  sent.pan_eggs = 2;
  sent.bus_seat = 7;

  const std::vector<std::uint8_t> full_bytes = encode (sent);
  // Even an unsplit full-fleet snapshot stays compact (live full syncs split
  // into three <1200 B datagrams below).
  MOPPE_CHECK (full_bytes.size () < 1800);
  const std::optional<CompanionSnapshot> got = decode (full_bytes);
  MOPPE_CHECK (got.has_value ());
  if (!got)
    return;
  MOPPE_CHECK (got->player == 7 && got->sequence == 99);
  MOPPE_CHECK (got->world == sent.world && got->day_hours == clock_time (9.25));
  MOPPE_CHECK (got->play_time == play_time (123.5));
  MOPPE_CHECK (
    got->world_info.seed == 4321 && got->world_info.resolution == 2048 &&
    got->world_info.extent_hm == 100 && got->world_info.land_version == 14 &&
    got->world_info.cache_version == 43 && got->world_info.profile == 3 &&
    got->world_info.backend == 1);
  MOPPE_CHECK (got->ride_target == 0x1122334455667788ULL);
  MOPPE_CHECK (got->sling_hooked && got->sling_load == Machine::jeep &&
               got->sling_taut);
  MOPPE_CHECK (got->helm_rod.has_value () && got->helm_rod->fish_on);
  MOPPE_CHECK_NEAR (got->helm_rod->bend.numerical_value_in (one), 0.65f, 1e-6f);
  MOPPE_CHECK_NEAR (position_value (got->helm_rod->water)[0], 55.0f, 1e-6f);
  MOPPE_CHECK (got->helm_rod->fish.kind == FishKind::perch);
  MOPPE_CHECK (got->mode == Doing::on_foot () && !got->glider && got->walker);
  MOPPE_CHECK (got->walker->rope_end.has_value ());
  MOPPE_CHECK_NEAR (position_value (*got->walker->rope_end)[0], 14.5f, 1e-6f);
  MOPPE_CHECK (got->walker->rod.has_value ());
  MOPPE_CHECK_NEAR (
    got->walker->rod->bend.numerical_value_in (one), 0.35f, 1e-6f);
  MOPPE_CHECK (got->pan_has_fish && got->pan_fish.kind == FishKind::pike);
  MOPPE_CHECK_NEAR (meters_value (got->pan_fish.length), 0.62f, 1e-6f);
  MOPPE_CHECK (got->pan_eggs == 2);
  MOPPE_CHECK_NEAR (position_value (got->walker->position)[0], 12.5f, 1e-6f);
  MOPPE_CHECK_NEAR (direction_value (got->walker->heading)[0], 1.0f, 1e-6f);
  MOPPE_CHECK (!got->walker->grounded);
  MOPPE_CHECK (got->walker->swimming);
  MOPPE_CHECK_NEAR (
    got->walker->look_pitch.numerical_value_in (u::rad), -0.3f, 1e-6f);
  MOPPE_CHECK_NEAR (radians_value (got->fleet.bike.wheel_spin), 123.0f, 1e-6f);
  MOPPE_CHECK (got->hung && got->lying_down ());
  MOPPE_CHECK_NEAR (position_value (got->hammock.strap[1])[0], 5.0f, 1e-6f);
  MOPPE_CHECK_NEAR (meters_value (got->hammock.girth[1]), 0.2f, 1e-6f);
  MOPPE_CHECK (got->hearth_laid);
  MOPPE_CHECK_NEAR (got->fire_burn.numerical_value_in (one), 0.5f, 1e-6f);
  MOPPE_CHECK (got->beacons == 0b101);
  MOPPE_CHECK (got->pan_on && got->pan_count == 2);
  MOPPE_CHECK (got->pan_mushrooms[1] == 77 && got->pick_used == 4);
  MOPPE_CHECK_NEAR (got->pan_cooked.numerical_value_in (one), 0.8f, 1e-6f);
  MOPPE_CHECK_NEAR (position_value (got->pan_place)[0], 3.3f, 1e-6f);
  MOPPE_CHECK (got->pick_count == 40 && got->picks_from == 38);
  MOPPE_CHECK (got->picks == sent.picks);
  MOPPE_CHECK_NEAR (position_value (got->fleet.boat.position)[0], 40.0f, 1e-6f);
  MOPPE_CHECK_NEAR (velocity_value (got->fleet.boat.velocity)[2], 6.5f, 1e-6f);
  MOPPE_CHECK (got->bus_clock == play_time (4321.25) && got->bus == 1 &&
               got->bus_seat == 7);
  MOPPE_CHECK_NEAR (
    position_value (got->fleet.jet_ski.position)[2], -14.0f, 1e-6f);
  MOPPE_CHECK_NEAR (radians_value (got->fleet.jet_ski.steer), -0.3f, 1e-6f);
  MOPPE_CHECK_NEAR (radians_value (got->fleet.jet_ski.lean), 0.25f, 1e-6f);
  MOPPE_CHECK_NEAR (
    velocity_value (got->fleet.jet_ski.velocity)[0], -15.0f, 1e-6f);
  MOPPE_CHECK_NEAR (
    position_value (got->fleet.tractor.trailer_position)[0], -20.0f, 1e-6f);
  MOPPE_CHECK_NEAR (
    direction_value (got->fleet.tractor.trailer_forward)[0], 0.6f, 1e-6f);
  MOPPE_CHECK_NEAR (
    meters_value (got->fleet.tractor.trailer_wheel_drop[1]), -0.04f, 1e-6f);
  MOPPE_CHECK_NEAR (
    radians_value (got->fleet.tractor.trailer_spin), 1.5f, 1e-6f);

  // Partial fleet delta stays compact and merges cleanly into cached poses.
  CompanionSnapshot delta = sent;
  delta.fleet_mask = (1u << static_cast<unsigned> (Machine::boat));
  delta.fleet.boat.position = position (Vec3 (88, 0, -4));
  const std::vector<std::uint8_t> delta_bytes = encode (delta);
  MOPPE_CHECK (delta_bytes.size () < 600);
  const std::optional<CompanionSnapshot> decoded_delta = decode (delta_bytes);
  MOPPE_CHECK (decoded_delta.has_value ());
  if (decoded_delta) {
    FleetPoses merged = got->fleet;
    merge_fleet_poses (merged, decoded_delta->fleet, decoded_delta->fleet_mask);
    MOPPE_CHECK_NEAR (position_value (merged.boat.position)[0], 88.0f, 1e-6f);
    MOPPE_CHECK_NEAR (position_value (merged.bike.position)[0], 10.0f, 1e-6f);
  }

  // Bus seat out of 0..7 range is rejected.
  CompanionSnapshot bad_seat = sent;
  bad_seat.bus_seat = bus_passenger_seats;
  MOPPE_CHECK (!decode (encode (bad_seat)));

  // Riding along, in which of the other player's machines.
  sent.mode = Doing::riding_along (Machine::helicopter);
  sent.walker.reset ();
  sent.hung = false;
  const std::optional<CompanionSnapshot> riding = decode (encode (sent));
  MOPPE_CHECK (riding &&
               riding->mode == Doing::riding_along (Machine::helicopter));
}

MOPPE_TEST (a_damaged_companion_snapshot_is_refused) {
  const std::vector<std::uint8_t> bytes =
    encode (companion_test_walker (1.0f, 1.0));
  // Cut short anywhere, or with something after it.
  for (std::size_t size = 0; size < bytes.size (); ++size)
    MOPPE_CHECK (!decode (std::span (bytes.data (), size)));
  std::vector<std::uint8_t> longer = bytes;
  longer.push_back (0);
  MOPPE_CHECK (!decode (longer));
  // Another version of the wire.
  std::vector<std::uint8_t> other = bytes;
  other[4] ^= 0xff;
  MOPPE_CHECK (!decode (other));
  // A position that is not a number.
  CompanionSnapshot broken = companion_test_walker (1.0f, 1.0);
  broken.fleet.bike.position = position (Vec3 (std::nanf (""), 0, 0));
  MOPPE_CHECK (!decode (encode (broken)));
}

MOPPE_TEST (outing_invites_share_the_wire_with_existing_outings) {
  auto sent = companion_test_walker (1.f, 1.0);
  const auto plain = encode (sent);
  sent.invite.serial = 0xfedcba98u;
  MOPPE_CHECK (encode (sent) == plain);
  for (auto outing : { OutingId::country,
                       OutingId::cable,
                       OutingId::summer,
                       OutingId::leaves,
                       OutingId::sun,
                       OutingId::echoes }) {
    sent.invite.outing = outing;
    const auto bytes = encode (sent);
    MOPPE_CHECK (bytes.size () ==
                 plain.size () + (outing == OutingId::sun ? 8 : 5));
    MOPPE_CHECK (!foreign_wire_version (bytes));
    const auto got = decode (bytes);
    MOPPE_CHECK (got && got->invite.outing == outing &&
                 got->invite.serial == sent.invite.serial);
  }
  auto bytes = encode (sent);
  bytes[plain.size ()] = 0;
  MOPPE_CHECK (!decode (bytes));
  bytes[plain.size ()] = 7;
  MOPPE_CHECK (!decode (bytes));
  sent.invite.serial = 0;
  MOPPE_CHECK (!decode (encode (sent)));

  sent.invite = { OutingId::sun, 1, { 1, 5, 0 } };
  const auto sun = decode (encode (sent));
  MOPPE_CHECK (sun && sun->invite.notes == sent.invite.notes);
  sent.invite.notes.back () = 6;
  MOPPE_CHECK (!decode (encode (sent)));

  sent.invite = { OutingId::country, 1 };
  sent.country.active = sent.country.driving = true;
  sent.cable.outing = 8;
  sent.pitch.partner = 9;
  const auto pitch = decode (encode (sent));
  MOPPE_CHECK (pitch && pitch->pitch.partner == 9 && pitch->country.active &&
               pitch->cable.outing == 8 && pitch->invite.serial == 1);
  sent.pitch = {};
  sent.run.emplace ();
  const auto hill = decode (encode (sent));
  MOPPE_CHECK (hill && hill->run && hill->invite.serial == 1);
  sent.run.reset ();
  sent.echo = EchoLap { 3, { 5.f * u::s, 17.f * u::s, 30.f * u::s } };
  const auto lap = decode (encode (sent));
  MOPPE_CHECK (lap && lap->echo && lap->invite.serial == 1);
  bytes = encode (sent);
  for (int i = 0; i < 5; ++i) {
    bytes.pop_back ();
    MOPPE_CHECK (!decode (bytes));
  }
}

MOPPE_TEST (every_pick_is_told_in_the_end) {
  const std::size_t picked = 300;
  std::vector<bool> told (picked, false);
  for (std::uint32_t sequence = 0; sequence < 64; ++sequence) {
    const std::uint32_t from = companion_pick_window_start (picked, sequence);
    MOPPE_CHECK (from + companion_pick_window <= picked);
    // Every other snapshot carries the newest.
    if (sequence % 2 == 0)
      MOPPE_CHECK (from + companion_pick_window == picked);
    for (std::size_t i = 0; i < companion_pick_window; ++i)
      told[from + i] = true;
  }
  for (const bool each : told)
    MOPPE_CHECK (each);
  MOPPE_CHECK (companion_pick_window_start (5, 3) == 0);
}

namespace {
  // A companion walking ten metres a second along x, heard from every
  // thirtieth of a second except in `silence`, and drawn sixty times a
  // second for `seconds`. Returns where they were drawn each frame.
  struct CompanionPlayback {
    CompanionTrack track;
    std::vector<float> drawn;
    double now = 100.0;
    int told = 0;

    void play (double seconds, double silent_from = 1e9, double until = 0) {
      const int frames = static_cast<int> (seconds * 60.0 + 0.5);
      for (int frame = 0; frame < frames; ++frame) {
        now += 1.0 / 60.0;
        const double theirs = now - 100.0;
        // Late word comes all at once.
        const bool silent = theirs >= silent_from && theirs < until;
        while (!silent && told / 30.0 <= theirs) {
          track.push (companion_test_walker (static_cast<float> (told / 3.0),
                                             told / 30.0),
                      link_time (now));
          ++told;
        }
        const std::optional<CompanionSnapshot> seen =
          track.advance (link_time (now), 1.0 / 60.0 * si::second);
        MOPPE_CHECK (seen && seen->walker);
        if (seen && seen->walker)
          drawn.push_back (position_value (seen->walker->position)[0]);
      }
    }
  };
}

MOPPE_TEST (a_companion_is_drawn_evenly_a_moment_behind) {
  CompanionPlayback playback;
  playback.play (4.0);
  // A steady link is followed closely.
  const double delay = playback.track.delay ().numerical_value_in (si::second);
  MOPPE_CHECK (delay >= 0.05 && delay < 0.09);
  MOPPE_CHECK_NEAR (
    playback.drawn.back (), static_cast<float> ((4.0 - delay) * 10.0), 0.25f);
  // Once settled every frame moves them as far as the last, though
  // snapshots come only with every other one.
  const float pace = 10.0f / 60.0f;
  for (std::size_t i = 180; i < playback.drawn.size (); ++i)
    MOPPE_CHECK_NEAR (
      playback.drawn[i] - playback.drawn[i - 1], pace, 0.02f * pace);
}

MOPPE_TEST (a_companion_does_not_jump_when_late_word_comes) {
  CompanionPlayback playback;
  playback.play (3.0, 2.0, 2.3);
  // Through the silence they are carried on, slowing; when word comes
  // they make up the ground without going back or leaping ahead.
  const float pace = 10.0f / 60.0f;
  for (std::size_t i = 120; i < playback.drawn.size (); ++i) {
    const float step = playback.drawn[i] - playback.drawn[i - 1];
    MOPPE_CHECK (step > -1e-4f && step < 2.5f * pace);
  }
  // An uneven link is followed from farther back.
  MOPPE_CHECK (playback.track.delay () > 0.2 * si::second);
}

MOPPE_TEST (a_silent_companion_stands_and_then_is_gone) {
  CompanionPlayback playback;
  playback.play (1.0);
  const float last = static_cast<float> ((playback.told - 1) / 3.0);
  CompanionTrack& track = playback.track;
  double now = playback.now;
  float before = playback.drawn.back ();
  for (int frame = 0; frame < 120; ++frame) {
    now += 1.0 / 60.0;
    const std::optional<CompanionSnapshot> seen =
      track.advance (link_time (now), 1.0 / 60.0 * si::second);
    MOPPE_CHECK (seen && seen->walker);
    if (!seen || !seen->walker)
      return;
    MOPPE_CHECK (position_value (seen->walker->position)[0] >= before - 1e-4f);
    before = position_value (seen->walker->position)[0];
  }
  // Carried on a little past the last word, and no farther.
  MOPPE_CHECK (before > last + 1.0f && before < last + 2.1f);
  MOPPE_CHECK (track.present (link_time (now)));
  MOPPE_CHECK (!track.present (link_time (now + 3.0)));
  MOPPE_CHECK (!track.advance (link_time (now + 3.0), 1.0 / 60.0 * si::second));
}

MOPPE_TEST (a_companion_rounds_the_corners_between_snapshots) {
  // Gathering speed: x = t * t, told at t = 0, 1, 2, 3.
  CompanionSnapshot told[4];
  for (int i = 0; i < 4; ++i)
    told[i] = companion_test_walker (static_cast<float> (i * i), 0.1 * i);
  // Straight between the middle two is 2.5; the truth is 2.25.
  MOPPE_CHECK_NEAR (
    position_value (
      blend (told[1], told[2], 0.5f * blend_weight[one]).walker->position)[0],
    2.5f,
    1e-4f);
  MOPPE_CHECK_NEAR (
    position_value (
      blend (&told[0], told[1], told[2], &told[3], 0.5f * blend_weight[one])
        .walker->position)[0],
    2.25f,
    1e-4f);
}

MOPPE_TEST (companion_blends_the_run_and_jump_in_progress) {
  CompanionSnapshot a = companion_test_walker (0.0f, 0.0);
  CompanionSnapshot b = companion_test_walker (0.5f, 0.1);
  a.walker->velocity = velocity (Vec3 (0, 0.5f, 4));
  b.walker->velocity = velocity (Vec3 (1, -0.5f, 5));
  a.walker->stride_speed = 4.0f * u::m / u::s;
  b.walker->stride_speed = 5.0f * u::m / u::s;
  a.walker->cloth_pitch = -.4f * u::rad;
  b.walker->cloth_pitch = .6f * u::rad;
  b.walker->cloth_sway = -.4f * u::rad;
  b.walker->adjusting_pack = .8f * proportion[one];
  b.walker->tension = .8f * proportion[one];
  a.walker->airborne = 0.45f * u::s;
  b.walker->airborne = 0.55f * u::s;
  a.walker->vertical_speed = 0.5f * u::m / u::s;
  b.walker->vertical_speed = -0.5f * u::m / u::s;
  a.walker->grounded = b.walker->grounded = false;
  a.walker->canteen = CanteenPose { .mode = CanteenPose::Mode::drinking,
                                    .progress = .1f * proportion[one] };
  b.walker->canteen = CanteenPose { .mode = CanteenPose::Mode::drinking,
                                    .progress = .2f * proportion[one] };
  const auto seen = blend (a, b, 0.5f * blend_weight[one]);
  const WalkerPose& pose = *seen.walker;
  MOPPE_CHECK_NEAR (speed_value (pose.stride_speed), 4.5f, 1e-5f);
  MOPPE_CHECK_NEAR (radians_value (pose.cloth_pitch), .1f, 1e-5f);
  MOPPE_CHECK_NEAR (radians_value (pose.cloth_sway), -.2f, 1e-5f);
  MOPPE_CHECK_NEAR (pose.adjusting_pack.numerical_value_in (one), .4f, 1e-5f);
  MOPPE_CHECK_NEAR (pose.tension.numerical_value_in (one), .4f, 1e-5f);
  const auto read = decode (encode (b));
  MOPPE_CHECK (read && read->walker);
  MOPPE_CHECK_NEAR (read->walker->tension.numerical_value_in (one), .8f, 1e-5f);
  MOPPE_CHECK_NEAR (
    pose.canteen->progress.numerical_value_in (one), .15f, 1e-5f);
  MOPPE_CHECK_NEAR (velocity_value (pose.velocity)[0], .5f, 1e-5f);
  MOPPE_CHECK_NEAR (seconds_value (pose.airborne), .5f, 1e-5f);
  MOPPE_CHECK_NEAR (speed_value (pose.vertical_speed), 0.0f, 1e-5f);
}

MOPPE_TEST (
  companion_wire_preserves_all_styles_with_no_extra_customization_bytes) {
  CompanionSnapshot sent = companion_test_walker (12.5f, 4.0);
  sent.fleet_mask = 0;
  const auto bare_size = encode (sent).size ();
  sent.customization.emplace ();
  auto& a = sent.customization->avatar;
  a.skin = customization_palettes::skins ().size () - 1;
  a.hair = customization_palettes::hairs ().size () - 1;
  a.cap = customization_palettes::caps ().size () - 1;
  a.jacket = customization_palettes::jackets ().size () - 1;
  a.trousers = customization_palettes::trousers ().size () - 1;
  a.pack = customization_palettes::packs ().size () - 1;
  for (auto size : { AvatarSize::Tiny,
                     AvatarSize::Small,
                     AvatarSize::Big,
                     AvatarSize::Giant,
                     AvatarSize::Colossal }) {
    a.size = size;
    const auto got = decode (encode (sent));
    MOPPE_CHECK (got && got->customization && got->customization->avatar == a);
  }
  a.size = AvatarSize::Normal;
  sent.walker->cloth_pitch = -.311f * u::rad;
  sent.walker->cloth_sway = .512f * u::rad;
  sent.walker->adjusting_pack = .85f * proportion[one];
  for (int i = 0; i < 32768; ++i) {
    a.neckerchief = static_cast<Neckerchief> ((i >> 8) & 3);
    a.physique = static_cast<Physique> (i & 3);
    a.hairstyle = static_cast<HairStyle> (((i >> 2) & 3) | ((i >> 8) & 4));
    a.cloak = static_cast<Cloak> ((i >> 11) & 3);
    a.facial_hair = static_cast<FacialHair> ((i >> 4) & 3);
    a.eyewear = static_cast<Eyewear> ((i >> 6) & 3);
    a.kind = static_cast<AvatarKind> (i >> 13);
    if (a.eyewear >= Eyewear::Count || a.hairstyle >= HairStyle::Count)
      continue;
    const auto packet = encode (sent);
    // Four avatar bytes and the packed count of vehicle overrides.
    MOPPE_CHECK (packet.size () == bare_size + 5);
    const auto got = decode (packet);
    MOPPE_CHECK (got && got->customization && got->customization->avatar == a);
    MOPPE_CHECK (got->walker &&
                 abs (got->walker->adjusting_pack -
                      sent.walker->adjusting_pack) < .002f * proportion[one] &&
                 abs (got->walker->cloth_pitch - sent.walker->cloth_pitch) <
                   .0026f * u::rad &&
                 abs (got->walker->cloth_sway - sent.walker->cloth_sway) <
                   .0026f * u::rad);
  }
}

MOPPE_TEST (a_companion_does_not_slide_across_a_leap) {
  const CompanionSnapshot here = companion_test_walker (0.0f, 0.0);
  CompanionSnapshot there = companion_test_walker (500.0f, 0.1);
  const CompanionSnapshot seen = blend (here, there, 0.5f * blend_weight[one]);
  MOPPE_CHECK_NEAR (position_value (seen.walker->position)[0], 500.0f, 1e-3f);
  // The stride turns the short way round its cycle.
  CompanionSnapshot stepped = companion_test_walker (0.5f, 0.1);
  stepped.walker->stride_phase = 0.1f * proportion[one];
  MOPPE_CHECK_NEAR (blend (here, stepped, 0.5f * blend_weight[one])
                      .walker->stride_phase.numerical_value_in (one),
                    0.0f,
                    1e-4f);
}

MOPPE_TEST (two_links_on_one_machine_find_each_other) {
  std::string error;
  const std::unique_ptr<CompanionLink> first =
    CompanionLink::open ({ .port = 47960 }, error);
  if (!first)
    return; // no sockets here
  const std::unique_ptr<CompanionLink> second = CompanionLink::open (
    { .address = "127.0.0.1:" + std::to_string (first->port ()),
      .port = 47961 },
    error);
  MOPPE_CHECK (second != nullptr);
  if (!second)
    return;
  MOPPE_CHECK (first->player () != second->player ());
  const std::uint32_t world = companion_test_walker (0.0f, 0.0).world;
  first->set_world (world);
  second->set_world (world);

  // Someone in another world calling first is heard of but not taken
  // for the companion.
  std::vector<CompanionSnapshot> at_first, at_second;
  {
    const std::unique_ptr<CompanionLink> stranger = CompanionLink::open (
      { .address = "127.0.0.1:" + std::to_string (first->port ()),
        .port = 47962 },
      error);
    MOPPE_CHECK (stranger != nullptr);
    CompanionSnapshot elsewhere = companion_test_walker (3.0f, 0.0);
    elsewhere.world = world + 1;
    bool heard = false;
    for (int round = 0; round < 100 && !heard; ++round) {
      stranger->send (elsewhere, stranger->now ());
      std::this_thread::sleep_for (std::chrono::milliseconds (5));
      first->receive (at_first);
      heard = first->heard_elsewhere ();
    }
    MOPPE_CHECK (heard && at_first.empty ());
  }
  for (int round = 0; round < 100 && (at_first.empty () || at_second.empty ());
       ++round) {
    second->send (companion_test_walker (2.0f, 0.0), second->now ());
    // The first answers whoever called.
    first->receive (at_first);
    if (!at_first.empty ())
      first->send (companion_test_walker (1.0f, 0.0), first->now ());
    second->receive (at_second);
    std::this_thread::sleep_for (std::chrono::milliseconds (5));
  }
  MOPPE_CHECK (!at_first.empty () && !at_second.empty ());
  if (at_first.empty () || at_second.empty ())
    return;
  MOPPE_CHECK (at_first.front ().player == second->player ());
  MOPPE_CHECK (at_second.front ().player == first->player ());
  MOPPE_CHECK_NEAR (
    position_value (at_first.front ().walker->position)[0], 2.0f, 1e-6f);
  MOPPE_CHECK (!first->companion_address ().empty ());
}

MOPPE_TEST (companion_blend_isolates_leaps_and_smooths_all_machines) {
  // When the bike teleports 500 m, the jeep and walker still blend smoothly.
  CompanionSnapshot a = companion_test_walker (10.0f, 0.0);
  a.fleet.bike.position = position (Vec3 (0, 20, 0));
  a.fleet.jeep.position = position (Vec3 (10, 20, 0));
  a.walker->rope_end = position (Vec3 (12, 20, 0));
  a.walker->rod = RodPose {
    .bend = 0.2f * proportion[one],
    .water = position (Vec3 (20, 19, 0)),
  };

  CompanionSnapshot b = a;
  b.sent = link_time (0.1);
  b.fleet.bike.position = position (Vec3 (500, 20, 0));
  b.fleet.jeep.position = position (Vec3 (20, 20, 0));
  b.walker->position = position (Vec3 (14, 20, 30));
  b.walker->rope_end = position (Vec3 (16, 20, 0));
  b.walker->rod->bend = 0.6f * proportion[one];
  b.walker->rod->water = position (Vec3 (24, 19, 0));

  const CompanionSnapshot mid = blend (a, b, 0.5f * blend_weight[one]);
  MOPPE_CHECK_NEAR (position_value (mid.fleet.bike.position)[0], 500.0f, 1e-3f);
  MOPPE_CHECK_NEAR (position_value (mid.fleet.jeep.position)[0], 15.0f, 1e-3f);
  MOPPE_CHECK_NEAR (position_value (mid.walker->position)[0], 12.0f, 1e-3f);
  MOPPE_CHECK_NEAR (position_value (*mid.walker->rope_end)[0], 14.0f, 1e-3f);
  MOPPE_CHECK (mid.walker->rod.has_value ());
  MOPPE_CHECK_NEAR (
    mid.walker->rod->bend.numerical_value_in (one), 0.4f, 1e-3f);
  MOPPE_CHECK_NEAR (position_value (mid.walker->rod->water)[0], 22.0f, 1e-3f);

  // Slip smoothing covers jeep and snowmobile (not just the first 4 actors).
  CompanionTrack track;
  link_time_t now = link_time (50.0);
  const link_time_t origin = now;
  const duration_t frame_dt = (1.0 / 60.0) * si::second;
  int told = 0;
  std::vector<meters_t> jeep_x;
  for (int frame = 0; frame < 180; ++frame) {
    now += frame_dt;
    const duration_t t = now - origin;
    const bool silent = t >= 1.5 * si::second && t < 1.8 * si::second;
    while (!silent && (told / 30.0) * si::second <= t) {
      CompanionSnapshot s = companion_test_walker (0.0f, told / 30.0);
      s.mode = Doing::driving (Machine::jeep);
      s.walker.reset ();
      s.fleet.jeep.position =
        position (Vec3 (static_cast<float> (told / 3.0), 10, 0));
      track.push (std::move (s), now);
      ++told;
    }
    const std::optional<CompanionSnapshot> seen = track.advance (now, frame_dt);
    MOPPE_CHECK (seen.has_value ());
    if (seen)
      jeep_x.push_back (
        static_cast<float> (position_value (seen->fleet.jeep.position)[0]) *
        u::m);
  }
  const meters_t pace = (10.0f / 60.0f) * u::m;
  for (std::size_t i = 90; i < jeep_x.size (); ++i) {
    const meters_t step = jeep_x[i] - jeep_x[i - 1];
    MOPPE_CHECK (step > -1e-4f * u::m && step < 2.5f * pace);
  }
}

MOPPE_TEST (companion_rebase_preserves_coupled_parts_across_torus_seams) {
  const plan_extent_t period =
    Vec2 (1000.0f, 1000.0f) * spatial_extent[si::metre];
  CompanionSnapshot snap = companion_test_walker (4.0f, 1.0);
  snap.fleet.tractor.position = position (Vec3 (5.0f, 10.0f, 5.0f));
  snap.fleet.tractor.trailer_position = position (Vec3 (1.0f, 10.0f, 5.0f));
  snap.hung = true;
  snap.hammock.strap[0] = position (Vec3 (998.0f, 12.0f, 5.0f));
  snap.hammock.strap[1] = position (Vec3 (2.0f, 12.0f, 5.0f));
  snap.walker->position = position (Vec3 (4.0f, 10.0f, 5.0f));
  snap.walker->rope_end = position (Vec3 (1.0f, 10.0f, 5.0f));
  snap.walker->rod = RodPose { .water = position (Vec3 (997.0f, 10.0f, 5.0f)) };

  rebase_snapshot (snap, position (Vec3 (995.0f, 10.0f, 5.0f)), period);
  MOPPE_CHECK_NEAR (
    position_value (snap.fleet.tractor.position)[0], 1005.0f, 1e-3f);
  MOPPE_CHECK_NEAR (
    position_value (snap.fleet.tractor.trailer_position)[0], 1001.0f, 1e-3f);
  MOPPE_CHECK_NEAR (position_value (snap.hammock.strap[0])[0], 998.0f, 1e-3f);
  MOPPE_CHECK_NEAR (position_value (snap.hammock.strap[1])[0], 1002.0f, 1e-3f);
  MOPPE_CHECK_NEAR (position_value (snap.walker->position)[0], 1004.0f, 1e-3f);
  MOPPE_CHECK_NEAR (position_value (*snap.walker->rope_end)[0], 1001.0f, 1e-3f);
  MOPPE_CHECK_NEAR (position_value (snap.walker->rod->water)[0], 997.0f, 1e-3f);
}

MOPPE_TEST (world_mismatch_explains_the_difference) {
  const WorldSummary ours {
    .tag = 0x11111111U,
    .seed = 123,
    .resolution = 4096,
    .extent_hm = 100,
    .land_version = 14,
    .cache_version = 43,
    .profile = 3, // Play
    .backend = 1, // Cpu
  };
  WorldSummary diff_seed = ours;
  diff_seed.tag = 222;
  diff_seed.seed = 999;
  const std::string seed_msg = describe_world_mismatch (ours, diff_seed);
  MOPPE_CHECK (seed_msg.find ("999") != std::string::npos);
  MOPPE_CHECK (seed_msg.find ("123") != std::string::npos);

  WorldSummary diff_profile = ours;
  diff_profile.tag = 250;
  diff_profile.profile = 2; // Fast
  const std::string profile_msg = describe_world_mismatch (ours, diff_profile);
  MOPPE_CHECK (profile_msg.find ("fast") != std::string::npos);
  MOPPE_CHECK (profile_msg.find ("play") != std::string::npos);

  WorldSummary diff_res = ours;
  diff_res.tag = 333;
  diff_res.resolution = 2048;
  MOPPE_CHECK (describe_world_mismatch (ours, diff_res).find ("2048") !=
               std::string::npos);

  WorldSummary diff_ext = ours;
  diff_ext.tag = 444;
  diff_ext.extent_hm = 50;
  MOPPE_CHECK (describe_world_mismatch (ours, diff_ext).find ("5.0 km") !=
               std::string::npos);

  WorldSummary diff_ver = ours;
  diff_ver.tag = 450;
  diff_ver.land_version = 13;
  const std::string ver_msg = describe_world_mismatch (ours, diff_ver);
  MOPPE_CHECK (ver_msg.find ("v13") != std::string::npos);
  MOPPE_CHECK (ver_msg.find ("v14") != std::string::npos);

  WorldSummary theirs_gpu = ours;
  theirs_gpu.tag = 460;
  theirs_gpu.backend = 2; // GPU
  const std::string cpu_vs_gpu = describe_world_mismatch (ours, theirs_gpu);
  MOPPE_CHECK (cpu_vs_gpu.find ("gpu") != std::string::npos);
  MOPPE_CHECK (cpu_vs_gpu.find ("cpu") != std::string::npos);

  const std::string gpu_vs_cpu = describe_world_mismatch (theirs_gpu, ours);
  MOPPE_CHECK (gpu_vs_cpu.find ("canonical cpu") != std::string::npos);
  MOPPE_CHECK (gpu_vs_cpu.find ("gpu") != std::string::npos);

  WorldSummary both_gpu = theirs_gpu;
  both_gpu.tag = 470;
  const std::string gpu_drift = describe_world_mismatch (theirs_gpu, both_gpu);
  MOPPE_CHECK (gpu_drift.find ("Both sides") != std::string::npos);
  MOPPE_CHECK (gpu_drift.find ("builds differ") != std::string::npos);

  WorldSummary foreign_proto {};
  foreign_proto.protocol_version = 20;
  const std::string proto_msg = describe_world_mismatch (ours, foreign_proto);
  MOPPE_CHECK (proto_msg.find ("protocol v20") != std::string::npos);

  WorldSummary diff_build = ours;
  diff_build.tag = 0x55555555U;
  const std::string hash_msg = describe_world_mismatch (ours, diff_build);
  MOPPE_CHECK (hash_msg.find ("0x55555555") != std::string::npos);
  MOPPE_CHECK (hash_msg.find ("0x11111111") != std::string::npos);

  std::vector<std::uint8_t> old_packet = encode (companion_test_walker (0, 0));
  MOPPE_CHECK (!foreign_wire_version (old_packet).has_value ());
  old_packet[4] = static_cast<std::uint8_t> (companion_wire_version () - 1);
  MOPPE_CHECK (!decode (old_packet).has_value ());
  const std::optional<std::uint8_t> seen = foreign_wire_version (old_packet);
  MOPPE_CHECK (seen.has_value () && *seen == static_cast<std::uint8_t> (
                                               companion_wire_version () - 1));
}

MOPPE_TEST (relay_url_parsing_and_room_shorthand) {
  std::string err;
  const std::optional<RelayUrl> plain =
    parse_relay_url ("ws://127.0.0.1:27960/room/birch", err);
  MOPPE_CHECK (plain.has_value ());
  if (plain) {
    MOPPE_CHECK (!plain->secure);
    MOPPE_CHECK (plain->host == "127.0.0.1");
    MOPPE_CHECK (plain->port == 27960);
    MOPPE_CHECK (plain->path == "/room/birch");
  }
  const std::optional<RelayUrl> tls =
    parse_relay_url ("wss://relay.moppe.example/room/fjord-42", err);
  MOPPE_CHECK (tls.has_value ());
  if (tls) {
    MOPPE_CHECK (tls->secure);
    MOPPE_CHECK (tls->port == 443);
    MOPPE_CHECK (tls->path == "/room/fjord-42");
  }
  MOPPE_CHECK (!parse_relay_url ("http://example.com/room/x", err));
  MOPPE_CHECK (!parse_relay_url ("127.0.0.1:27960", err));

  moppe::set_environment ("MOPPE_RELAY_URL", "wss://play.example/moppe");
  MOPPE_CHECK (expand_multiplayer_target ("room:pine-12") ==
               "wss://play.example/moppe/room/pine-12");
  moppe::set_environment ("MOPPE_RELAY_URL", nullptr);
  MOPPE_CHECK (expand_multiplayer_target ("room:pine-12") ==
               "ws://127.0.0.1:27960/room/pine-12");

  std::uint32_t ip = 0;
  std::uint16_t port = 0;
  MOPPE_CHECK (parse_ipv4_endpoint ({ "192.168.1.42:27965" }, ip, port));
  MOPPE_CHECK (port == 27965);
  MOPPE_CHECK (format_ipv4_endpoint (ip, port).key == "192.168.1.42:27965");
}

MOPPE_TEST (one_digs_one_catches_and_either_can_build) {
  test::RoadFixture yard ([] (float, float) { return 10.f * u::m; },
                          256.f * u::m,
                          17,
                          1.f * u::m,
                          20.f * u::m);
  const WorldSummary world {
    .tag = world_tag ("kalna"), .seed = 123, .resolution = 17, .extent_hm = 3
  };
  MemoryHub hub;
  MushroomPatch mushrooms;
  std::array<Companionship, 2> friends;
  std::array<std::unique_ptr<GameSession>, 2> sessions;
  for (int i = 0; i < 2; ++i) {
    sessions[i] =
      std::make_unique<GameSession> (yard.params, yard.generated.surface ());
    sessions[i]->start_on_foot ();
    sand::mount (sessions[i]->logic ().m_sand);
    friends[i].link = CompanionLink::attach (
      hub.join ("peer-" + std::to_string (i)),
      [&] { return hub.now (); },
      100 + i);
    friends[i].link->set_world (world);
  }
  const auto play = [&] (int ticks) {
    while (ticks-- > 0) {
      hub.advance (1.0 / 60 * si::second);
      for (int i = 0; i < 2; ++i) {
        auto& session = *sessions[i];
        friends[i].hear (mushrooms, world);
        sand::step (session.logic ().m_sand, 1.f / 60 * u::s);
        friends[i].follow (
          session, world, yard.ground (), false, 1.f / 60 * u::s);
      }
    }
  };
  auto& dig = sessions[0]->logic ().m_sand;
  auto& catch_sand = sessions[1]->logic ().m_sand;
  play (90);
  MOPPE_CHECK (dig.digger.riding && catch_sand.crew.catching);
  const auto before = dig.depth;
  sand::drive (dig, SandLever::scoop, true);
  sand::drive (dig, SandLever::scoop, false);
  sand::drive (catch_sand, SandLever::left, true);
  play (31);
  sand::drive (catch_sand, SandLever::left, false);
  play (130);
  MOPPE_CHECK (catch_sand.digger.load == dig.digger.load &&
               dig.digger.load >= SandCastle::mould);
  MOPPE_CHECK (dig.depth != before && dig.bucket.at == catch_sand.bucket.at);
  sand::drive (dig, SandLever::scoop, true);
  play (180);
  MOPPE_CHECK (dig.bucket.load >= SandCastle::mould &&
               catch_sand.bucket.load == dig.bucket.load);
  sand::drive (catch_sand, SandLever::scoop, true);
  play (120);
  MOPPE_CHECK (dig.castle.towers == 1 && catch_sand.castle.towers == 1);
  for (std::size_t i = 0; i < before.size (); ++i)
    MOPPE_CHECK (abs (dig.depth[i] - catch_sand.depth[i]) <= .00101f * u::m);
  sand::change_tool (dig);
  play (30);
  MOPPE_CHECK (dig.crew.catching && catch_sand.digger.riding &&
               catch_sand.castle.towers == 1);
  for (std::size_t i = 0; i < before.size (); ++i)
    MOPPE_CHECK (abs (dig.depth[i] - catch_sand.depth[i]) <= .00101f * u::m);
  sand::end (dig);
  play (60);
  MOPPE_CHECK (!catch_sand.crew.paired && catch_sand.digger.riding);

  sand::end (catch_sand);
  country::enter (dig);
  country::enter (catch_sand);
  play (60);
  auto& operator_seat = dig.country;
  auto& rider = catch_sand.country;
  country::action (rider, country::ride_on, true);
  play (38);
  country::action (rider, country::ride_on, false);
  play (60);
  const auto reached = rider.bike.x;
  MOPPE_CHECK (reached > 2 * country::pitch);
  country::action (operator_seat, country::swap, true);
  play (60);
  MOPPE_CHECK (operator_seat.visitor && rider.driving);
  MOPPE_CHECK (operator_seat.bike.x == reached);
}

MOPPE_TEST (little_country_friends_trade_the_digger_without_losing_sand) {
  test::RoadFixture yard ([] (float, float) { return 10.f * u::m; },
                          256.f * u::m,
                          17,
                          1.f * u::m,
                          20.f * u::m);
  const WorldSummary world {
    .tag = world_tag ("kalna"), .seed = 123, .resolution = 17, .extent_hm = 3
  };
  MemoryHub hub;
  MushroomPatch mushrooms;
  std::array<Companionship, 4> friends;
  std::array<std::unique_ptr<GameSession>, 4> sessions;
  for (int i = 0; i < 4; ++i) {
    sessions[i] =
      std::make_unique<GameSession> (yard.params, yard.generated.surface ());
    sessions[i]->start_on_foot ();
    country::enter (sessions[i]->logic ().m_sand);
    friends[i].link = CompanionLink::attach (
      hub.join ("peer-" + std::to_string (i)),
      [&] { return hub.now (); },
      100 + i);
    friends[i].link->set_world (world);
  }
  const auto play = [&] {
    for (int tick = 0; tick < 90; ++tick) {
      hub.advance (1.0 / 60 * si::second);
      for (int i = 0; i < 4; ++i) {
        auto& session = *sessions[i];
        friends[i].hear (mushrooms, world);
        sand::step (session.logic ().m_sand, 1.f / 60 * u::s);
        friends[i].follow (
          session, world, yard.ground (), false, 1.f / 60 * u::s);
      }
    }
  };
  play ();
  auto& first = sessions[0]->logic ().m_sand.country;
  auto& second = sessions[1]->logic ().m_sand.country;
  MOPPE_CHECK (first.driving && first.count == 3 && second.visitor);
  country::action (first, country::scoop, true);
  country::action (second, country::ride_on, true);
  play ();
  country::action (second, country::ride_on, false);
  MOPPE_CHECK (first.course.bed[9] == 46 &&
               second.course.bed == first.course.bed);
  MOPPE_CHECK (std::any_of (
    first.friends.begin (), first.friends.end (), [] (const auto& b) {
      return b.x > 4 * country::pitch;
    }));
  country::action (first, country::swap, true);
  play ();
  MOPPE_CHECK (first.visitor && second.driving && second.count == 3);
  MOPPE_CHECK (second.course.bed[9] == 46);
}

MOPPE_TEST (memory_hub_n_peers_with_loss_jitter_and_world_switch) {
  MemoryHub::Profile profile;
  profile.latency = 0.035 * si::second;
  profile.jitter = 0.012 * si::second;
  profile.loss = 0.15f * proportion[one];
  profile.seed = 42;
  MemoryHub hub (profile);

  const WorldSummary world { .tag = world_tag ("hub-test-123"),
                             .seed = 123,
                             .resolution = 2048,
                             .extent_hm = 100 };
  std::vector<std::unique_ptr<CompanionLink>> links;
  for (int i = 0; i < 4; ++i) {
    auto link = CompanionLink::attach (
      hub.join ("peer-" + std::to_string (i)),
      [&hub] () { return hub.now (); },
      static_cast<std::uint64_t> (100 + i));
    link->set_world (world);
    links.push_back (std::move (link));
  }

  std::vector<std::map<std::uint64_t, CompanionSnapshot>> latest (4);
  for (int step = 0; step < 180; ++step) {
    hub.advance (1.0 / 60.0 * si::second);
    for (int i = 0; i < 4; ++i) {
      if (links[i]->due ()) {
        CompanionSnapshot s =
          companion_test_walker (static_cast<float> (i * 10 + step * 0.1f), 0);
        s.fleet.boat.position =
          position (Vec3 (static_cast<float> (200 + i * 25), 0, 10));
        links[i]->send (std::move (s), hub.now ());
      }
      std::vector<CompanionSnapshot> got;
      links[i]->receive (got);
      for (const CompanionSnapshot& s : got)
        latest[i][s.player] = s;
    }
  }

  for (int i = 0; i < 4; ++i) {
    MOPPE_CHECK (links[i]->peer_count () == 3);
    MOPPE_CHECK (latest[i].size () == 3);
    for (int j = 0; j < 4; ++j) {
      if (i == j)
        continue;
      const auto it = latest[i].find (static_cast<std::uint64_t> (100 + j));
      MOPPE_CHECK (it != latest[i].end ());
      if (it != latest[i].end ())
        MOPPE_CHECK_NEAR (position_value (it->second.fleet.boat.position)[0],
                          static_cast<float> (200 + j * 25),
                          1e-3f);
    }
  }

  // Fast reconnect: peer 3 restarts from the same endpoint with a new ID;
  // peers immediately evict old ID 103 instead of duplicating it.
  links[3].reset ();
  links[3] = CompanionLink::attach (
    hub.join ("peer-3"), [&hub] () { return hub.now (); }, 203);
  links[3]->set_world (world);
  for (int step = 0; step < 90; ++step) {
    hub.advance ((1.0 / 60.0) * si::second);
    for (int i = 0; i < 4; ++i) {
      if (links[i]->due ())
        links[i]->send (companion_test_walker (static_cast<float> (i), 0),
                        hub.now ());
      std::vector<CompanionSnapshot> got;
      links[i]->receive (got);
    }
  }
  MOPPE_CHECK (links[0]->peer_count () == 3);
  MOPPE_CHECK (!links[0]->address_of (203).empty ());
  MOPPE_CHECK (links[0]->address_of (103).empty ());

  // Switching world clears peers and reports the others as elsewhere.
  WorldSummary other_world = world;
  other_world.tag = world_tag ("hub-test-999");
  other_world.seed = 999;
  links[0]->set_world (other_world);
  MOPPE_CHECK (links[0]->peer_count () == 0);
  bool heard_elsewhere = false;
  for (int step = 0; step < 60 && !heard_elsewhere; ++step) {
    hub.advance (1.0 / 60.0 * si::second);
    for (int i = 1; i < 4; ++i)
      if (links[i]->due ())
        links[i]->send (companion_test_walker (5.0f, 0), hub.now ());
    std::vector<CompanionSnapshot> got;
    links[0]->receive (got);
    MOPPE_CHECK (got.empty ());
    heard_elsewhere = links[0]->heard_elsewhere ();
  }
  MOPPE_CHECK (heard_elsewhere);
  const std::optional<WorldSummary> other = links[0]->elsewhere_world ();
  MOPPE_CHECK (other && other->seed == 123);
}

MOPPE_TEST (udp_three_peers_form_a_direct_mesh) {
  std::string error;
  const std::unique_ptr<CompanionLink> a =
    CompanionLink::open ({ .port = 47970 }, error);
  if (!a)
    return;
  const std::string addr_a = "127.0.0.1:" + std::to_string (a->port ());
  const std::unique_ptr<CompanionLink> b =
    CompanionLink::open ({ .address = addr_a, .port = 47971 }, error);
  const std::unique_ptr<CompanionLink> c =
    CompanionLink::open ({ .address = addr_a, .port = 47972 }, error);
  MOPPE_CHECK (b != nullptr && c != nullptr);
  if (!b || !c)
    return;

  const WorldSummary world { .tag = world_tag ("mesh-test-123"),
                             .seed = 123,
                             .resolution = 2048,
                             .extent_hm = 100 };
  a->set_world (world);
  b->set_world (world);
  c->set_world (world);

  bool b_saw_c = false;
  bool c_saw_b = false;
  for (int round = 0; round < 160 && !(b_saw_c && c_saw_b); ++round) {
    a->send (companion_test_walker (1.0f, 0.0), a->now ());
    b->send (companion_test_walker (2.0f, 0.0), b->now ());
    c->send (companion_test_walker (3.0f, 0.0), c->now ());
    std::vector<CompanionSnapshot> got_a, got_b, got_c;
    a->receive (got_a);
    b->receive (got_b);
    c->receive (got_c);
    for (const CompanionSnapshot& s : got_b)
      if (s.player == c->player ())
        b_saw_c = true;
    for (const CompanionSnapshot& s : got_c)
      if (s.player == b->player ())
        c_saw_b = true;
    std::this_thread::sleep_for (std::chrono::milliseconds (5));
  }
  MOPPE_CHECK (b_saw_c);
  MOPPE_CHECK (c_saw_b);
  MOPPE_CHECK (a->peer_count () == 2);
}

MOPPE_TEST (v27_equipment_tools_customization_felled_and_chunked_sync) {
  CompanionSnapshot sent = companion_test_walker (15.0f, 12.0);
  sent.jeep_in_pickup = true;
  sent.fleet.pickup.position = position (Vec3 (40, 12, 60));
  sent.fleet.jeep = jeep_in_pickup_pose (sent.fleet.pickup);
  sent.equip.fire_truck = FireTruckEquip {
    .cannon_yaw = -0.65f * u::rad,
    .cannon_pitch = 0.28f * inclination[u::rad],
    .spraying = true,
    .lights_on = true,
  };
  sent.equip.harvester.crane_yaw = 0.45f * u::rad;
  sent.equip.harvester.boom_pitch = -0.18f * u::rad;
  sent.equip.harvester.stick_pitch = 0.12f * u::rad;
  sent.equip.harvester.head_spin = -0.05f * u::rad;
  sent.equip.harvester.cutting = true;
  sent.equip.harvester.lights_on = true;
  sent.equip.harvester.held_tree = CarriedTree {
    .length = 5.2f * u::m,
    .radius = 0.22f * u::m,
    .species = 2,
  };
  sent.equip.harvester.bunk_logs = {
    { .length = 4.6f * u::m, .radius = 0.18f * u::m, .species = 1 },
    { .length = 4.8f * u::m, .radius = 0.20f * u::m, .species = 0 },
  };
  sent.equip.rally_car = RallyCarEquip { .lights_on = true, .turbo = true };
  sent.walker->hose = HosePose {
    .aim = unit_direction (normalized (Vec3 (0.6f, 0.2f, 0.77f))),
    .spraying = true,
  };
  sent.walker->canteen = CanteenPose {
    .mode = CanteenPose::Mode::filtering,
    .filtered = false,
    .progress = 0.6f * proportion[one],
  };
  sent.heli_bucket = HeliBucketSnapshot {
    .dumping = true,
    .scooping = false,
    .fill = 0.85f * proportion[one],
    .bucket_position = position (Vec3 (120, 45, 220)),
    .hang = 6.2f * u::m,
  };
  sent.felled_count = 1;
  sent.felled_from = 0;
  sent.felled = { FelledTree {
    .tree_index = 9001u,
    .stump = { .root = position (Vec3 (88, 14, 92)),
               .radius = 0.24f * u::m,
               .species = 2 },
  } };
  PlayerCustomization custom;
  custom.avatar.skin = 2;
  custom.avatar.hair = 3;
  custom.avatar.jacket = 4;
  custom.avatar.physique = Physique::Stocky;
  custom.avatar.hairstyle = HairStyle::Tied;
  custom.avatar.facial_hair = FacialHair::Goatee;
  custom.avatar.eyewear = Eyewear::Shades;
  custom.vehicle.paints[static_cast<std::size_t> (Machine::pickup)].paint = 3;
  custom.vehicle.paints[static_cast<std::size_t> (Machine::pickup)].finish =
    PaintFinish::Metallic;
  custom.vehicle.paints[static_cast<std::size_t> (Machine::pickup)].rims =
    RimStyle::RallyGold;
  sent.customization = custom;

  const std::vector<std::uint8_t> bytes = encode (sent);
  MOPPE_CHECK (bytes.size () < 1800);
  const std::optional<CompanionSnapshot> got = decode (bytes);
  MOPPE_CHECK (got.has_value ());
  if (!got)
    return;
  MOPPE_CHECK (got->jeep_in_pickup);
  MOPPE_CHECK_NEAR (got->fleet.jeep.scale.numerical_value_in (one),
                    pickup_bed_jeep_scale.numerical_value_in (one),
                    1e-5f);
  MOPPE_CHECK (got->equip.fire_truck.spraying &&
               got->equip.fire_truck.lights_on);
  MOPPE_CHECK_NEAR (
    radians_value (got->equip.fire_truck.cannon_yaw), -0.65f, 1e-3f);
  MOPPE_CHECK_NEAR (
    got->equip.fire_truck.cannon_pitch.numerical_value_in (u::rad),
    0.28f,
    1e-3f);
  MOPPE_CHECK (got->equip.harvester.cutting &&
               got->equip.harvester.held_tree.has_value () &&
               got->equip.harvester.bunk_logs.size () == 2);
  MOPPE_CHECK (got->equip.rally_car.lights_on && got->equip.rally_car.turbo);
  MOPPE_CHECK (got->walker && got->walker->hose && got->walker->hose->spraying);
  MOPPE_CHECK (got->walker && got->walker->canteen &&
               got->walker->canteen->mode == CanteenPose::Mode::filtering);
  MOPPE_CHECK (got->heli_bucket && got->heli_bucket->dumping);
  MOPPE_CHECK_NEAR (
    got->heli_bucket->fill.numerical_value_in (one), 0.85f, 0.01f);
  MOPPE_CHECK (got->felled.size () == 1 && got->felled[0].tree_index == 9001u);
  MOPPE_CHECK (got->customization.has_value ());
  MOPPE_CHECK (got->customization->avatar == custom.avatar);
  MOPPE_CHECK (got->customization->vehicle.of (Machine::pickup).paint == 3 &&
               got->customization->vehicle.of (Machine::pickup).finish ==
                 PaintFinish::Metallic &&
               got->customization->vehicle.of (Machine::pickup).rims ==
                 RimStyle::RallyGold);

  // Verify chunked full-fleet sync + customization caching across MemoryHub.
  MemoryHub hub;
  const WorldSummary world { .tag = world_tag ("v27-sync"),
                             .seed = 123,
                             .resolution = 2048,
                             .extent_hm = 100 };
  auto sender = CompanionLink::attach (
    hub.join ("10.0.0.1:27960"), [&hub] () { return hub.now (); }, 101);
  auto receiver = CompanionLink::attach (
    hub.join ("10.0.0.2:27960"), [&hub] () { return hub.now (); }, 202);
  sender->set_world (world);
  receiver->set_world (world);

  sender->send (sent, hub.now ());
  std::vector<CompanionSnapshot> arrived;
  receiver->receive (arrived);
  MOPPE_CHECK (arrived.size () == 1);
  if (!arrived.empty ()) {
    MOPPE_CHECK (arrived[0].fleet_mask == all_machines_mask);
    MOPPE_CHECK (arrived[0].equip.fire_truck.spraying);
    MOPPE_CHECK (arrived[0].equip.harvester.bunk_logs.size () == 2);
    MOPPE_CHECK (arrived[0].equip.rally_car.turbo);
    MOPPE_CHECK (arrived[0].customization.has_value () &&
                 arrived[0].customization->avatar == custom.avatar);
    MOPPE_CHECK (arrived[0].felled.size () == 1 &&
                 arrived[0].felled[0].tree_index == 9001u);
  }
}

MOPPE_TEST (wildfire_sync_wire_round_trip_mtu_and_rolling_gossip) {
  CompanionSnapshot sent = companion_test_walker (25.0f, 5.0);
  sent.wildfires.clear ();
  for (std::size_t i = 0; i < companion_wildfire_window; ++i) {
    sent.wildfires.push_back (WildfireTreeSnapshot {
      .root = position (Vec3 (120.0f + static_cast<float> (i) * 5.0f,
                              42.0f,
                              240.0f - static_cast<float> (i) * 3.0f)),
      .height = (12.0f + static_cast<float> (i) * 0.6f) * u::m,
      .intensity = (i % 3 == 0 ? 0.0f : 0.72f) * proportion[one],
      .fuel = 0.64f * proportion[one],
      .wetness = (i % 2 == 0 ? 0.45f : 0.05f) * proportion[one],
      .char_mark = 0.80f * proportion[one],
      .extinguished = (i % 3 == 0),
    });
  }

  // Even with a full wildfire window alongside steady-state pose data, wire
  // bytes remain comfortably below the 1,200-byte UDP MTU.
  sent.fleet_mask = 0x0007u;
  const std::vector<std::uint8_t> bytes = encode (sent);
  MOPPE_CHECK (bytes.size () < 1800);

  const std::optional<CompanionSnapshot> got = decode (bytes);
  MOPPE_CHECK (got.has_value ());
  if (!got)
    return;
  MOPPE_CHECK (got->wildfires.size () == companion_wildfire_window);
  for (std::size_t i = 0; i < companion_wildfire_window; ++i) {
    const WildfireTreeSnapshot& a = sent.wildfires[i];
    const WildfireTreeSnapshot& b = got->wildfires[i];
    MOPPE_CHECK_NEAR (
      position_value (a.root)[0], position_value (b.root)[0], 1e-4f);
    MOPPE_CHECK_NEAR (
      position_value (a.root)[2], position_value (b.root)[2], 1e-4f);
    MOPPE_CHECK_NEAR (meters_value (a.height), meters_value (b.height), 0.25f);
    MOPPE_CHECK_NEAR (a.intensity.numerical_value_in (one),
                      b.intensity.numerical_value_in (one),
                      0.01f);
    MOPPE_CHECK_NEAR (
      a.fuel.numerical_value_in (one), b.fuel.numerical_value_in (one), 0.01f);
    MOPPE_CHECK_NEAR (a.wetness.numerical_value_in (one),
                      b.wetness.numerical_value_in (one),
                      0.01f);
    MOPPE_CHECK_NEAR (a.char_mark.numerical_value_in (one),
                      b.char_mark.numerical_value_in (one),
                      0.01f);
    MOPPE_CHECK (a.extinguished == b.extinguished);
  }

  // Rolling window + immediate extinguish gossip over CompanionLink.
  MemoryHub hub;
  const WorldSummary world { .tag = world_tag ("wf-gossip"),
                             .seed = 42,
                             .resolution = 2048,
                             .extent_hm = 100 };
  auto sender = CompanionLink::attach (
    hub.join ("10.0.0.1:27960"), [&hub] () { return hub.now (); }, 1001);
  auto receiver = CompanionLink::attach (
    hub.join ("10.0.0.2:27960"), [&hub] () { return hub.now (); }, 2002);
  sender->set_world (world);
  receiver->set_world (world);

  // Build 20 active trees (> companion_wildfire_window = 12).
  CompanionSnapshot gossip = companion_test_walker (10.0f, 1.0);
  gossip.wildfires.clear ();
  for (int i = 0; i < 20; ++i) {
    gossip.wildfires.push_back (WildfireTreeSnapshot {
      .root =
        position (Vec3 (50.0f + static_cast<float> (i) * 4.0f, 10.0f, 50.0f)),
      .height = 14.0f * u::m,
      .intensity = 0.80f * proportion[one],
      .fuel = 0.90f * proportion[one],
      .wetness = 0.0f * proportion[one],
      .char_mark = 0.50f * proportion[one],
      .extinguished = false,
    });
  }

  std::vector<WildfireTreeSnapshot> seen;
  const auto collect = [&] () {
    std::vector<CompanionSnapshot> arrived;
    receiver->receive (arrived);
    for (const CompanionSnapshot& snap : arrived)
      for (const WildfireTreeSnapshot& wf : snap.wildfires)
        seen.push_back (wf);
  };

  // First send triggers full-fleet split and carries first window; receiver
  // replies once so both peers enter active speaking mode, then drain the two
  // newcomer greeting full-syncs.
  sender->send (gossip, hub.now ());
  collect ();
  MOPPE_CHECK (seen.size () == companion_wildfire_window);
  receiver->send (companion_test_walker (20.0f, 1.0), hub.now ());
  std::vector<CompanionSnapshot> sender_rx;
  sender->receive (sender_rx);
  MOPPE_CHECK (sender->peer_count () == 1);
  for (int greet = 0; greet < 2; ++greet) {
    hub.advance (0.04 * si::second);
    sender->send (gossip, hub.now ());
    seen.clear ();
    collect ();
  }

  // Steady-state tick immediately after (dt = 0.05 s) without changes sends a
  // pose update but omits the wildfire payload to save bandwidth.
  hub.advance (0.05 * si::second);
  seen.clear ();
  sender->send (gossip, hub.now ());
  {
    std::vector<CompanionSnapshot> arrived;
    receiver->receive (arrived);
    MOPPE_CHECK (arrived.size () == 1);
    for (const CompanionSnapshot& snap : arrived)
      for (const WildfireTreeSnapshot& wf : snap.wildfires)
        seen.push_back (wf);
  }
  MOPPE_CHECK (seen.empty ());

  // Extinguishing tree #19 triggers immediate gossip prioritizing it even
  // before the 0.5 s cadence elapses.
  hub.advance (0.05 * si::second);
  gossip.wildfires[19].intensity = 0.0f * proportion[one];
  gossip.wildfires[19].extinguished = true;
  gossip.wildfires[19].wetness = 0.90f * proportion[one];
  sender->send (gossip, hub.now ());
  collect ();
  MOPPE_CHECK (!seen.empty ());
  const bool saw_ext_19 = std::ranges::any_of (seen, [] (const auto& wf) {
    return wf.extinguished && std::abs (position_value (wf.root)[0] -
                                        (50.0f + 19.0f * 4.0f)) < 0.5f;
  });
  MOPPE_CHECK (saw_ext_19);

  // Advancing >= 0.5 s triggers periodic ~2 Hz gossip covering remaining trees.
  hub.advance (0.55 * si::second);
  seen.clear ();
  sender->send (gossip, hub.now ());
  collect ();
  MOPPE_CHECK (seen.size () == companion_wildfire_window);
}

MOPPE_TEST (declarative_codec_primitives_and_bounds_validation) {
  enum class SampleKind : std::uint8_t { alpha = 0, beta = 1, gamma = 2 };
  struct SampleRecord {
    std::uint16_t tag = 0;
    std::int16_t delta = 0;
    bool active = false;
    bool flag_a = false;
    bool flag_b = false;
    bool flag_c = false;
    SampleKind kind = SampleKind::alpha;
    std::size_t palette = 0;
    meters_t length = 0.0f * u::m;
    degrees_t fov = 70.0f * u::deg;
    radians_t spin = 0.0f * u::rad;
    proportion_t ratio = 0.0f * proportion[one];
    link_time_t stamp = link_time (0.0);
    position_t pos {};
    velocity_t vel {};
    direction_t dir = unit_direction (Vec3 (0, 0, 1));
    direction_t dir_q = unit_direction (Vec3 (0, 1, 0));
    std::optional<meters_t> opt_height;
    std::array<std::uint32_t, 3> fixed_ids {};
    std::vector<std::uint16_t> items;
  };

  constexpr wire::FixedScale cm_q {
    100.0f * scale_factor[one],
    0.01f * scale_factor[one],
  };
  const direction_t fallback_z = unit_direction (Vec3 (0, 0, 1));
  const direction_t fallback_y = unit_direction (Vec3 (0, 1, 0));

  const auto visit = [&] (auto& io, auto& r) {
    io.fields (r.tag, r.delta, r.active);
    io.bit_flags (r.flag_a, r.flag_b, r.flag_c);
    io.enum_byte (r.kind, 3);
    io.clamped_byte (r.palette, 5);
    io.clamped (r.length, -1.0f * u::m, 10.0f * u::m);
    io.field (r.fov);
    io.wrapped_angle_i16 (r.spin);
    io.unit_u8 (r.ratio);
    io.fields (r.stamp, r.pos);
    io.vel_i16 (r.vel, cm_q);
    io.direction (r.dir, fallback_z);
    io.dir_i16 (r.dir_q, fallback_y);
    bool has_height = false;
    if constexpr (io.is_writer)
      has_height = r.opt_height.has_value ();
    io.field (has_height);
    io.optional_if (has_height, r.opt_height, [&] (auto& sub, auto& h) {
      sub.template fixed<std::uint16_t> (h, cm_q);
    });
    io.fixed_array (r.fixed_ids);
    io.bounded_vector (r.items, 4);
  };

  SampleRecord src {
    .tag = 0xBEEFu,
    .delta = -1234,
    .active = true,
    .flag_a = true,
    .flag_b = false,
    .flag_c = true,
    .kind = SampleKind::gamma,
    .palette = 3,
    .length = 4.25f * u::m,
    .fov = 82.5f * u::deg,
    .spin = 1.25f * u::rad,
    .ratio = 0.6f * proportion[one],
    .stamp = link_time (987.625),
    .pos = position (Vec3 (12.5f, -3.5f, 44.0f)),
    .vel = velocity (Vec3 (-4.5f, 1.25f, 8.75f)),
    .dir = unit_direction (normalized (Vec3 (0.3f, 0.4f, 0.866f))),
    .dir_q = unit_direction (normalized (Vec3 (-0.6f, 0.8f, 0.0f))),
    .opt_height = 7.35f * u::m,
    .fixed_ids = { 11u, 22u, 33u },
    .items = { 100u, 200u, 300u },
  };

  const std::vector<std::uint8_t> encoded = wire::encode_with (src, visit);
  const std::optional<SampleRecord> decoded =
    wire::decode_with<SampleRecord> (encoded, visit);
  MOPPE_CHECK (decoded.has_value ());
  if (decoded) {
    MOPPE_CHECK (decoded->tag == src.tag && decoded->delta == src.delta);
    MOPPE_CHECK (decoded->active && decoded->flag_a && !decoded->flag_b &&
                 decoded->flag_c);
    MOPPE_CHECK (decoded->kind == SampleKind::gamma);
    MOPPE_CHECK (decoded->palette == 3);
    MOPPE_CHECK_NEAR (meters_value (decoded->length), 4.25f, 1e-6f);
    MOPPE_CHECK_NEAR (decoded->fov.numerical_value_in (u::deg), 82.5f, 1e-6f);
    MOPPE_CHECK_NEAR (radians_value (decoded->spin), 1.25f, 2e-4f);
    MOPPE_CHECK_NEAR (decoded->ratio.numerical_value_in (one), 0.6f, 0.01f);
    MOPPE_CHECK (decoded->stamp == src.stamp);
    MOPPE_CHECK_NEAR (position_value (decoded->pos)[2], 44.0f, 1e-6f);
    MOPPE_CHECK_NEAR (velocity_value (decoded->vel)[0], -4.5f, 0.02f);
    MOPPE_CHECK_NEAR (
      direction_value (decoded->dir)[0], direction_value (src.dir)[0], 1e-5f);
    MOPPE_CHECK_NEAR (direction_value (decoded->dir_q)[1], 0.8f, 1e-3f);
    MOPPE_CHECK (decoded->opt_height.has_value ());
    MOPPE_CHECK_NEAR (meters_value (*decoded->opt_height), 7.35f, 0.02f);
    MOPPE_CHECK (decoded->fixed_ids == src.fixed_ids);
    MOPPE_CHECK (decoded->items == src.items);
  }

  // Every truncated prefix and any trailing byte is rejected.
  for (std::size_t n = 0; n < encoded.size (); ++n)
    MOPPE_CHECK (
      !wire::decode_with<SampleRecord> (std::span (encoded.data (), n), visit));
  std::vector<std::uint8_t> extra = encoded;
  extra.push_back (0x42u);
  MOPPE_CHECK (!wire::decode_with<SampleRecord> (extra, visit));

  // Absent optional round-trips cleanly to std::nullopt.
  SampleRecord no_opt = src;
  no_opt.opt_height.reset ();
  const auto no_opt_got =
    wire::decode_with<SampleRecord> (wire::encode_with (no_opt, visit), visit);
  MOPPE_CHECK (no_opt_got.has_value () && !no_opt_got->opt_height.has_value ());

  // Oversized bounded_vector count is rejected on decode.
  std::vector<std::uint8_t> bad_count = encoded;
  const std::size_t count_offset =
    encoded.size () - 1 - src.items.size () * sizeof (std::uint16_t);
  bad_count[count_offset] = 5u; // max_count is 4
  MOPPE_CHECK (!wire::decode_with<SampleRecord> (bad_count, visit));

  // Out-of-range enum byte is rejected.
  std::vector<std::uint8_t> bad_enum = encoded;
  bad_enum[6] = 3u; // tag(2) + delta(2) + active(1) + flags(1) -> kind at [6]
  MOPPE_CHECK (!wire::decode_with<SampleRecord> (bad_enum, visit));

  // Out-of-range clamped_byte clamps to palette size - 1 without spoiling.
  std::vector<std::uint8_t> big_palette = encoded;
  big_palette[7] = 99u;
  const auto clamped_got = wire::decode_with<SampleRecord> (big_palette, visit);
  MOPPE_CHECK (clamped_got.has_value () && clamped_got->palette == 4);

  // Degenerate directions fall back to their declared default vectors.
  SampleRecord zero_dir = src;
  zero_dir.dir = unit_direction (Vec3 (0, 0, 0));
  zero_dir.dir_q = unit_direction (Vec3 (0, 0, 0));
  const auto fallback_got = wire::decode_with<SampleRecord> (
    wire::encode_with (zero_dir, visit), visit);
  MOPPE_CHECK (fallback_got.has_value ());
  if (fallback_got) {
    MOPPE_CHECK_NEAR (direction_value (fallback_got->dir)[2], 1.0f, 1e-6f);
    MOPPE_CHECK_NEAR (direction_value (fallback_got->dir_q)[1], 1.0f, 1e-6f);
  }

  // Non-finite floats (NaN and +/-Inf) spoil decoding.
  SampleRecord nan_pos = src;
  nan_pos.pos =
    position (Vec3 (std::numeric_limits<float>::quiet_NaN (), 0, 0));
  MOPPE_CHECK (!wire::decode_with<SampleRecord> (
    wire::encode_with (nan_pos, visit), visit));

  SampleRecord inf_fov = src;
  inf_fov.fov = std::numeric_limits<float>::infinity () * u::deg;
  MOPPE_CHECK (!wire::decode_with<SampleRecord> (
    wire::encode_with (inf_fov, visit), visit));

  SampleRecord inf_stamp = src;
  inf_stamp.stamp = link_time (-std::numeric_limits<double>::infinity ());
  MOPPE_CHECK (!wire::decode_with<SampleRecord> (
    wire::encode_with (inf_stamp, visit), visit));
}

MOPPE_TEST (all_synced_payloads_round_trip_and_mtu_budget) {
  CompanionSnapshot full = companion_test_walker (42.0f, 19.5);
  full.sequence = 777;
  full.play_time = play_time (512.25);
  full.bus_clock = play_time (1234.5);
  full.bus = 2;
  full.bus_seat = 5;
  full.ride_target = 0x0102030405060708ULL;
  full.jeep_in_pickup = true;
  full.sling_hooked = true;
  full.sling_load = Machine::caddy;
  full.sling_taut = true;

  // Populate every machine in FleetPoses (motorized, pedalled, cars, aircraft,
  // tractor+trailer, watercraft, snowmobile).
  full.fleet.bike.position = position (Vec3 (11, 22, 33));
  full.fleet.bike.lean = 0.2f * u::rad;
  full.fleet.bike.thrust = 0.7f * control_signal[one];
  full.fleet.bike.boost_level = 0.55f * proportion[one];
  full.fleet.bike.boost_drive = -0.3f * control_signal[one];
  full.fleet.bike.rider_lean = 0.4f * control_signal[one];

  full.fleet.mountain_bike.position = position (Vec3 (14, 21, 35));
  full.fleet.mountain_bike.rear_wheel_drop = 0.12f * u::m;
  full.fleet.mountain_bike.front_wheel_drop = -0.08f * u::m;
  full.fleet.mountain_bike.crank = 2.4f * u::rad;

  full.fleet.long_john.position = position (Vec3 (17, 20, 39));
  full.fleet.long_john.crank = -1.1f * u::rad;

  full.fleet.snowmobile.position = position (Vec3 (-80, 120, 90));
  full.fleet.snowmobile.steer = -0.22f * u::rad;
  full.fleet.snowmobile.velocity = velocity (Vec3 (0, 0, 14.0f));

  full.fleet.pickup.position = position (Vec3 (50, 10, 60));
  full.fleet.pickup.wheel_drop = {
    0.05f * u::m, -0.04f * u::m, 0.03f * u::m, -0.02f * u::m
  };
  full.fleet.pickup.steer = 0.35f * u::rad;
  full.fleet.pickup.wheel_spin = 2.1f * u::rad;
  full.fleet.pickup.velocity = velocity (Vec3 (6.0f, -0.5f, 12.0f));
  full.fleet.jeep = jeep_in_pickup_pose (full.fleet.pickup);
  full.fleet.caddy.position = position (Vec3 (75, 11, 80));
  full.fleet.fire_truck.position = position (Vec3 (95, 12, 100));
  full.fleet.harvester.position = position (Vec3 (115, 13, 120));
  full.fleet.rally_car.position = position (Vec3 (135, 14, 140));

  full.fleet.helicopter.position = position (Vec3 (200, 85, -40));
  full.fleet.helicopter.rotor = 1.8f * u::rad;
  full.fleet.helicopter.tail = 3.2f * u::rad;

  full.fleet.tractor.position = position (Vec3 (-30, 8, 45));
  full.fleet.tractor.wheel_drop = {
    0.04f * u::m, -0.03f * u::m, 0.02f * u::m, -0.01f * u::m
  };
  full.fleet.tractor.front_spin = 4.1f * u::rad;
  full.fleet.tractor.rear_spin = 2.2f * u::rad;
  full.fleet.tractor.trailer_position = position (Vec3 (-34, 8, 42));
  full.fleet.tractor.trailer_spin = 3.3f * u::rad;

  full.fleet.boat.position = position (Vec3 (310, 0.2f, -20));
  full.fleet.boat.swing = 0.25f * u::rad;
  full.fleet.boat.tilt = -0.15f * u::rad;
  full.fleet.boat.propeller = 5.0f * u::rad;
  full.fleet.boat.rpm = 0.8f * proportion[one];
  full.fleet.boat.velocity = velocity (Vec3 (2, 0, 9));

  full.fleet.jet_ski.position = position (Vec3 (340, 0.3f, -25));
  full.fleet.jet_ski.steer = -0.4f * u::rad;
  full.fleet.jet_ski.lean = 0.3f * u::rad;
  full.fleet.jet_ski.rpm = 0.9f * proportion[one];

  // Equipment, helicopter bucket, glider, pogo+hose, parachute, walker+tools.
  full.equip.fire_truck = {
    .cannon_yaw = 0.52f * u::rad,
    .cannon_pitch = 0.21f * inclination[u::rad],
    .spraying = true,
    .lights_on = true,
  };
  full.equip.harvester.crane_yaw = -0.33f * u::rad;
  full.equip.harvester.boom_pitch = 0.22f * u::rad;
  full.equip.harvester.stick_pitch = -0.19f * u::rad;
  full.equip.harvester.head_spin = 0.44f * u::rad;
  full.equip.harvester.cutting = true;
  full.equip.harvester.lights_on = true;
  full.equip.harvester.held_tree = {
    .length = 6.0f * u::m,
    .radius = 0.26f * u::m,
    .species = 1,
  };
  full.equip.harvester.bunk_logs.clear ();
  for (std::size_t i = 0; i < HarvesterEquip::max_bunk_logs; ++i)
    full.equip.harvester.bunk_logs.push_back ({
      .length = (4.0f + static_cast<float> (i) * 0.3f) * u::m,
      .radius = 0.18f * u::m,
      .species = static_cast<std::uint8_t> (i % 3),
    });
  full.equip.rally_car = { .lights_on = true, .turbo = true };

  full.heli_bucket = HeliBucketSnapshot {
    .dumping = false,
    .scooping = true,
    .fill = 0.7f * proportion[one],
    .bucket_position = position (Vec3 (200, 79, -40)),
    .hang = 5.5f * u::m,
  };
  full.helm_rod = RodPose {
    .raise = 0.8f * inclination[u::rad],
    .bend = 0.4f * proportion[one],
    .water = position (Vec3 (318, 0, -20)),
    .out = 0.95f * proportion[one],
    .arc = 1.5f * u::m,
    .tight = 0.6f * proportion[one],
    .fish_on = true,
    .fish = { .kind = FishKind::grayling, .length = 0.42f * u::m, .seed = 77u },
    .wriggle = 0.5f * game::wriggle[one],
  };
  full.glider = GliderPose {
    .position = position (Vec3 (180, 95, 110)),
    .heading = unit_direction (normalized (Vec3 (0.8f, 0, 0.6f))),
    .bank = -0.35f * u::rad,
    .bike_attached = true,
  };
  full.pogo = PogoPose {
    .position = position (Vec3 (45, 22, 31)),
    .heading = unit_direction (Vec3 (0, 0, -1)),
    .compression = 0.5f * proportion[one],
    .charge = 0.8f * proportion[one],
    .pitch = 0.1f * u::rad,
    .roll = -0.1f * u::rad,
    .look_pitch = 0.25f * inclination[u::rad],
    .hose =
      HosePose { .aim = unit_direction (normalized (Vec3 (0, 0.3f, -0.95f))),
                 .spraying = true },
  };
  full.parachute = ParachutePose {
    .position = position (Vec3 (160, 70, 90)),
    .heading = unit_direction (Vec3 (1, 0, 0)),
    .opening = 0.92f * proportion[one],
    .sway_roll = 0.14f * u::rad,
    .sway_pitch = -0.09f * u::rad,
    .turn = -0.6f * control_signal[one],
    .flare = true,
  };
  full.walker->rope_end = position (Vec3 (44, 21, 30));
  full.walker->rod = full.helm_rod;
  full.walker->hose = HosePose {
    .aim = unit_direction (normalized (Vec3 (0.7f, 0.1f, 0.7f))),
    .spraying = true,
  };
  full.walker->canteen = CanteenPose {
    .mode = CanteenPose::Mode::drinking,
    .filtered = true,
    .progress = 0.4f * proportion[one],
  };

  full.hung = true;
  full.hammock.strap[0] = position (Vec3 (10, 12, 10));
  full.hammock.strap[1] = position (Vec3 (14, 12, 10));
  full.hammock.girth[0] = 0.22f * u::m;
  full.hammock.girth[1] = 0.19f * u::m;
  full.hammock_load = 0.9f * proportion[one];
  full.hearth_laid = true;
  full.hearth = position (Vec3 (12, 11, 13));
  full.fire_burn = 0.65f * proportion[one];
  full.beacons = 0x5Au;
  full.pan_on = true;
  full.pan_place = position (Vec3 (12.2f, 11.3f, 13.1f));
  full.pan_yaw = 1.1f * heading[si::radian];
  full.pan_cooked = 1.25f * proportion[one];
  full.pan_count = 3;
  full.pan_eggs = 1;
  full.pan_mushrooms[0] = 11u;
  full.pan_mushrooms[2] = 33u;
  full.pan_has_fish = true;
  full.pan_fish = { .kind = FishKind::cod, .length = 0.58f * u::m, .seed = 9u };

  full.pick_used = 12;
  full.pick_count = 64;
  full.picks_from = 32;
  full.picks.resize (companion_pick_window);
  for (std::size_t i = 0; i < companion_pick_window; ++i)
    full.picks[i] = static_cast<std::uint32_t> (500 + i);

  full.felled_count = 9;
  full.felled_from = 5;
  full.felled.clear ();
  for (std::size_t i = 0; i < companion_felled_window; ++i)
    full.felled.push_back (FelledTree {
      .tree_index = static_cast<std::uint32_t> (2000 + i),
      .stump = { .root = position (Vec3 (90 + static_cast<float> (i), 12, 80)),
                 .radius = 0.25f * u::m,
                 .species = static_cast<std::uint8_t> (i % 3) },
    });

  PlayerCustomization custom;
  custom.avatar.skin = 1;
  custom.avatar.cap = 2;
  custom.avatar.pack = 1;
  custom.vehicle.paints[static_cast<std::size_t> (Machine::rally_car)].paint =
    2;
  custom.vehicle.paints[static_cast<std::size_t> (Machine::rally_car)].finish =
    PaintFinish::Matte;
  custom.vehicle.paints[static_cast<std::size_t> (Machine::rally_car)].rims =
    RimStyle::ArcticWhite;
  full.customization = custom;

  full.wildfires.clear ();
  for (std::size_t i = 0; i < companion_wildfire_window; ++i)
    full.wildfires.push_back (WildfireTreeSnapshot {
      .root = position (Vec3 (250 + static_cast<float> (i) * 3, 18, 180)),
      .height = 15.0f * u::m,
      .intensity = 0.6f * proportion[one],
      .fuel = 0.7f * proportion[one],
      .wetness = 0.2f * proportion[one],
      .char_mark = 0.4f * proportion[one],
      .extinguished = (i % 2 == 0),
    });

  const std::vector<std::uint8_t> all_bytes = encode (full);
  const std::optional<CompanionSnapshot> got = decode (all_bytes);
  MOPPE_CHECK (got.has_value ());
  if (got) {
    MOPPE_CHECK_NEAR (
      radians_value (got->fleet.mountain_bike.crank), 2.4f, 1e-6f);
    MOPPE_CHECK_NEAR (radians_value (got->fleet.long_john.crank), -1.1f, 1e-6f);
    MOPPE_CHECK_NEAR (
      position_value (got->fleet.snowmobile.position)[0], -80.0f, 1e-6f);
    MOPPE_CHECK_NEAR (radians_value (got->fleet.helicopter.rotor), 1.8f, 1e-6f);
    MOPPE_CHECK_NEAR (radians_value (got->fleet.pickup.steer), 0.35f, 1e-3f);
    MOPPE_CHECK (got->equip.harvester.bunk_logs.size () ==
                 HarvesterEquip::max_bunk_logs);
    MOPPE_CHECK (got->glider && got->glider->bike_attached);
    MOPPE_CHECK (got->pogo && got->pogo->hose && got->pogo->hose->spraying);
    MOPPE_CHECK (got->parachute && got->parachute->flare);
    MOPPE_CHECK (got->walker && got->walker->canteen &&
                 got->walker->canteen->filtered &&
                 got->walker->canteen->mode == CanteenPose::Mode::drinking);
    MOPPE_CHECK (got->heli_bucket && got->heli_bucket->scooping &&
                 !got->heli_bucket->dumping);
    MOPPE_CHECK (got->picks.size () == companion_pick_window);
    MOPPE_CHECK (got->felled.size () == companion_felled_window);
    MOPPE_CHECK (got->wildfires.size () == companion_wildfire_window);
    MOPPE_CHECK (got->customization &&
                 got->customization->vehicle.of (Machine::rally_car).rims ==
                   RimStyle::ArcticWhite);
  }

  // Verify MTU budget (< 1,200 bytes) for CompanionLink's two half-fleet sync
  // chunks under realistic gameplay (mutually exclusive modes/tools cleared,
  // full rolling picks/felled/wildfire windows + equipment + customization).
  constexpr std::uint32_t part_a = 0x007Fu;
  constexpr std::uint32_t part_b = 0xFF80u;
  constexpr std::uint32_t part_c = all_machines_mask & ~(part_a | part_b);
  CompanionSnapshot playable = full;
  playable.glider.reset ();
  playable.pogo.reset ();
  playable.parachute.reset ();
  playable.helm_rod.reset ();
  playable.heli_bucket.reset ();
  playable.walker->rope_end.reset ();
  playable.walker->rod.reset ();
  playable.walker->canteen.reset ();

  CompanionSnapshot chunk_a = playable;
  chunk_a.fleet_mask = part_a;
  chunk_a.picks.clear ();
  chunk_a.felled.clear ();
  chunk_a.wildfires.clear ();
  const std::vector<std::uint8_t> chunk_a_bytes = encode (chunk_a);
  MOPPE_CHECK (chunk_a_bytes.size () < 1200);
  MOPPE_CHECK (decode (chunk_a_bytes).has_value ());

  CompanionSnapshot chunk_b = playable;
  chunk_b.fleet_mask = part_b;
  chunk_b.customization.reset ();
  chunk_b.picks.clear ();
  chunk_b.felled.clear ();
  chunk_b.wildfires.clear ();
  const std::vector<std::uint8_t> chunk_b_bytes = encode (chunk_b);
  MOPPE_CHECK (chunk_b_bytes.size () < 1200);
  MOPPE_CHECK (decode (chunk_b_bytes).has_value ());

  CompanionSnapshot chunk_c = playable;
  chunk_c.fleet_mask = part_c;
  chunk_c.customization.reset ();
  const std::vector<std::uint8_t> chunk_c_bytes = encode (chunk_c);
  MOPPE_CHECK (chunk_c_bytes.size () < 1200);
  MOPPE_CHECK (decode (chunk_c_bytes).has_value ());

  chunk_b.picks = std::move (chunk_c.picks);
  chunk_c.picks.clear ();
  std::swap (chunk_a.felled, chunk_c.felled);
  for (auto* chunk : { &chunk_a, &chunk_b, &chunk_c }) {
    chunk->invite = { OutingId::sun, 17, { 1, 3, 5 } };
    auto& hill = chunk->run.emplace ();
    hill.host = true;
    hill.undo = hill.works;
    hill.visitors.resize (8, { 7, false });
    hill.receipts.resize (max_companions);
    MOPPE_CHECK (encode (*chunk).size () < 1200);
    chunk->run.reset ();
    auto& box = chunk->sand.emplace ();
    box.driving = true;
    box.castle.trip = .5f * u::s;
    box.castle.towers = 1;
    MOPPE_CHECK (encode (*chunk).size () < 1200);
    MOPPE_CHECK (decode (encode (*chunk)).has_value ());
    box.strip = 29;
    MOPPE_CHECK (!decode (encode (*chunk)));
    chunk->sand.reset ();
    chunk->echo = EchoLap { 3, { 5.f * u::s, 17.f * u::s, 30.f * u::s } };
    const auto lap = decode (encode (*chunk));
    MOPPE_CHECK (lap && lap->echo && lap->echo->course == 3 &&
                 lap->echo->marks == chunk->echo->marks);
    chunk->echo->marks[2] = 17.f * u::s;
    MOPPE_CHECK (!decode (encode (*chunk)));
    chunk->echo.reset ();
  }
  std::swap (chunk_a.felled, chunk_c.felled);
  for (auto* chunk : { &chunk_a, &chunk_b, &chunk_c }) {
    chunk->country.active = chunk->country.driving = true;
    chunk->cable.outing = 8;
    auto packet = encode (*chunk);
    MOPPE_CHECK (packet.size () < 1200);
    const auto both = decode (packet);
    MOPPE_CHECK (both && both->country.driving && both->cable.outing == 8);
    packet.pop_back ();
    MOPPE_CHECK (!decode (packet));
  }

  // Every Doing mode (on_foot, gliding, bus, pogo, parachute, driving &
  // passenger for every machine) round-trips through the wire.
  const std::vector<Doing> modes = {
    Doing::on_foot (), Doing::gliding (),     Doing::on_the_bus (),
    Doing::pogoing (), Doing::parachuting (),
  };
  for (const Doing& m : modes) {
    CompanionSnapshot s = companion_test_walker (0.0f, 1.0);
    s.mode = m;
    const auto d = decode (encode (s));
    MOPPE_CHECK (d.has_value () && d->mode == m);
  }
  for (int i = 0; i < machine_count; ++i) {
    const Machine m = static_cast<Machine> (i);
    for (const Doing d_mode : { Doing::driving (m), Doing::riding_along (m) }) {
      CompanionSnapshot s = companion_test_walker (0.0f, 1.0);
      s.mode = d_mode;
      const auto d = decode (encode (s));
      MOPPE_CHECK (d.has_value () && d->mode == d_mode);
    }
  }
}

MOPPE_TEST (braking_into_reverse_keeps_the_turn_signal_on_the_wire) {
  CompanionSnapshot s;
  s.mode = Doing::driving (Machine::jeep);
  const Controls back { .turn = -1.f * control_signal[one],
                        .go = -1.f * control_signal[one] };
  for (auto speed : { 2.f * u::m / u::s, .5f * u::m / u::s }) {
    s.signals = road_signals (s.mode.machine, back, speed);
    const auto d = decode (encode (s));
    MOPPE_CHECK (d && d->signals.left && !d->signals.right);
    MOPPE_CHECK (d && d->signals.brake == (speed > 1.5f * u::m / u::s));
    MOPPE_CHECK (d && d->signals.reverse != d->signals.brake);
  }
}

MOPPE_TEST (corrupt_snapshot_fields_and_oversized_counts_are_refused) {
  // Non-finite doubles and floats in clocks and poses are refused.
  {
    CompanionSnapshot bad = companion_test_walker (1.0f, 1.0);
    bad.sent = link_time (std::numeric_limits<double>::quiet_NaN ());
    MOPPE_CHECK (!decode (encode (bad)));
  }
  {
    CompanionSnapshot bad = companion_test_walker (1.0f, 1.0);
    bad.day_hours = clock_time (std::numeric_limits<double>::infinity ());
    MOPPE_CHECK (!decode (encode (bad)));
  }
  {
    CompanionSnapshot bad = companion_test_walker (1.0f, 1.0);
    bad.fleet.boat.velocity =
      velocity (Vec3 (0, -std::numeric_limits<float>::infinity (), 0));
    MOPPE_CHECK (!decode (encode (bad)));
  }

  // Degenerate hammock straps (coincident anchors) are refused.
  {
    CompanionSnapshot bad = companion_test_walker (1.0f, 1.0);
    bad.hung = true;
    bad.hammock.strap[0] = position (Vec3 (5, 2, 5));
    bad.hammock.strap[1] = position (Vec3 (5, 2, 5));
    MOPPE_CHECK (!decode (encode (bad)));
  }

  // Pan counts exceeding Pan::room are refused.
  {
    CompanionSnapshot bad = companion_test_walker (1.0f, 1.0);
    bad.pan_on = true;
    bad.pan_count = Pan::room + 1;
    MOPPE_CHECK (!decode (encode (bad)));
  }

  // Oversized picks count in wire bytes is refused.
  {
    CompanionSnapshot base = companion_test_walker (1.0f, 1.0);
    base.fleet_mask = 0;
    base.walker.reset ();
    std::vector<std::uint8_t> bytes = encode (base);
    // Last byte of a pickless, flagless snapshot is the 0 picks count.
    MOPPE_CHECK (!bytes.empty () && bytes.back () == 0);
    bytes.back () = static_cast<std::uint8_t> (companion_pick_window + 1);
    MOPPE_CHECK (!decode (bytes));
  }

  // Oversized wildfire count in wire bytes is refused.
  {
    CompanionSnapshot base = companion_test_walker (1.0f, 1.0);
    base.fleet_mask = 0;
    base.walker.reset ();
    base.wildfires = { WildfireTreeSnapshot {} };
    std::vector<std::uint8_t> bytes = encode (base);
    const std::size_t wf_entry_bytes = 12 + 1 + 4 + 1;
    const std::size_t wf_count_pos = bytes.size () - wf_entry_bytes - 1;
    MOPPE_CHECK (bytes[wf_count_pos] == 1);
    bytes[wf_count_pos] =
      static_cast<std::uint8_t> (companion_wildfire_window + 1);
    MOPPE_CHECK (!decode (bytes));
  }

  // Oversized felled count in wire bytes is refused.
  {
    CompanionSnapshot base = companion_test_walker (1.0f, 1.0);
    base.fleet_mask = 0;
    base.walker.reset ();
    base.felled_count = 1;
    base.felled = { FelledTree {} };
    std::vector<std::uint8_t> bytes = encode (base);
    const std::size_t felled_entry_bytes = 4 + 12 + 2 + 1;
    const std::size_t count_pos = bytes.size () - felled_entry_bytes - 1;
    MOPPE_CHECK (bytes[count_pos] == 1);
    bytes[count_pos] = static_cast<std::uint8_t> (companion_felled_window + 1);
    MOPPE_CHECK (!decode (bytes));
  }

  // Invalid fleet_mask high bits and invalid Doing byte are refused.
  {
    CompanionSnapshot base = companion_test_walker (1.0f, 1.0);
    base.fleet_mask = 0;
    base.walker.reset ();
    const std::vector<std::uint8_t> good_bytes = encode (base);
    MOPPE_CHECK (decode (good_bytes).has_value ());
    // Layout before flags/mask: magic(4)+ver(1)+player(8)+seq(4)+sent(8)+
    // play(8)+world(4)+world_info(14)+day(8)+bus_clock(8) = 67 -> mode at 67,
    // bus at 68, bus_seat at 69, flags at 70..73, fleet_mask at 74..75.
    std::vector<std::uint8_t> bad_mode = good_bytes;
    bad_mode[67] = 250u;
    MOPPE_CHECK (!decode (bad_mode));

    std::vector<std::uint8_t> bad_mask = good_bytes;
    bad_mask[77] |= 0x80u;
    MOPPE_CHECK (!decode (bad_mask));
  }

  // Oversized harvester bunk count nibble is refused.
  {
    CompanionSnapshot base = companion_test_walker (1.0f, 1.0);
    base.fleet_mask = static_cast<std::uint16_t> (
      1u << static_cast<unsigned> (Machine::harvester));
    base.walker.reset ();
    std::vector<std::uint8_t> bytes = encode (base);
    // Harvester equip sits right after CarPose; its bits byte is 17 bytes
    // before the trailing beacons(4) + pick_used/count/from/len(13) = 17 bytes.
    const std::size_t hv_bits_pos = bytes.size () - 17 - 1;
    bytes[hv_bits_pos] =
      static_cast<std::uint8_t> ((bytes[hv_bits_pos] & 0x0Fu) |
                                 ((HarvesterEquip::max_bunk_logs + 1) << 4));
    MOPPE_CHECK (!decode (bytes));
  }

  // Invalid canteen mode nibble is refused.
  {
    CompanionSnapshot base = companion_test_walker (1.0f, 1.0);
    base.fleet_mask = 0;
    base.walker->canteen = CanteenPose { .mode = CanteenPose::Mode::carrying };
    std::vector<std::uint8_t> bytes = encode (base);
    // Canteen (2 bytes) sits directly before beacons(4)+picks_hdr(13) = 17 B.
    const std::size_t canteen_bits_pos = bytes.size () - 17 - 2;
    bytes[canteen_bits_pos] = 0x07u; // > Mode::drinking (2)
    MOPPE_CHECK (!decode (bytes));
  }

  // Invalid customization finish/rim nibbles and oversized override count fail.
  {
    CompanionSnapshot base = companion_test_walker (1.0f, 1.0);
    base.fleet_mask = 0;
    base.walker.reset ();
    PlayerCustomization custom;
    custom.vehicle.paints[0].paint = 1;
    base.customization = custom;
    std::vector<std::uint8_t> bytes = encode (base);
    // Four avatar bytes, the override count, then one three-byte paint.
    auto bad_style = bytes;
    bad_style[bytes.size () - 5] |= 0xc0u; // eyewear 3 is reserved
    MOPPE_CHECK (!decode (bad_style));
    auto bad_swatch = bytes;
    bad_swatch[bytes.size () - 8] |= 7u;
    MOPPE_CHECK (!decode (bad_swatch));
    std::vector<std::uint8_t> bad_fin = bytes;
    bad_fin.back () = 0xF0u; // finish = 15 >= paint_finish_count
    MOPPE_CHECK (!decode (bad_fin));

    std::vector<std::uint8_t> bad_cnt = bytes;
    bad_cnt[bytes.size () - 4] = static_cast<std::uint8_t> (machine_count + 1);
    MOPPE_CHECK (!decode (bad_cnt));
  }
}

MOPPE_TEST (companion_wire_roundtrips_all_special_vehicle_equipment) {
  CompanionSnapshot src = companion_test_walker (12.0f, 3.0);
  src.walker.reset ();
  const std::uint32_t special_mask =
    (1u << static_cast<unsigned> (Machine::school_bus)) |
    (1u << static_cast<unsigned> (Machine::crane_truck)) |
    (1u << static_cast<unsigned> (Machine::garbage_truck)) |
    (1u << static_cast<unsigned> (Machine::timber_truck)) |
    (1u << static_cast<unsigned> (Machine::plane)) |
    (1u << static_cast<unsigned> (Machine::monster_truck)) |
    (1u << static_cast<unsigned> (Machine::ice_cream_truck)) |
    (1u << static_cast<unsigned> (Machine::nasa_shuttle));
  src.fleet_mask = special_mask;

  src.equip.school_bus_lights = false;
  src.equip.crane_truck = {
    .lights_on = false,
    .rigged = true,
    .raised = 0.75f * proportion[one],
    .slew = -2.4f * u::rad,
    .reach = 0.4f * proportion[one],
    .line = 6.5f * u::m,
    .load = Machine::jeep,
  };
  src.equip.water_cargo = { true, true };
  src.equip.garbage_truck = {
    .lights_on = false,
    .compacting = true,
    .compactor_phase = 0.65f * proportion[one],
  };
  src.equip.timber_truck = {
    .lights_on = true,
    .crane_active = true,
    .crane_yaw = 0.42f * u::rad,
    .boom_pitch = -0.31f * u::rad,
    .log_count = 9,
  };
  src.equip.plane.lights_on = false;
  src.equip.plane.smoke_on = true;
  src.equip.plane.prop_angle = 2.3f * u::rad;
  src.equip.plane.prop_blur = 0.77f * proportion[one];
  src.equip.monster_truck = { .lights_on = false, .nitro = true };
  src.equip.ice_cream_truck.lights_on = true;
  src.equip.ice_cream_truck.party_on = true;
  src.equip.ice_cream_truck.cone_spin = 1.9f * u::rad;
  src.equip.nasa_shuttle.bay_doors_open = true;
  src.equip.nasa_shuttle.main_burn = true;
  src.equip.nasa_shuttle.lights_on = false;
  src.equip.nasa_shuttle.bay_doors = 0.78f * proportion[one];
  src.equip.nasa_shuttle.gear_down = 0.12f * proportion[one];
  src.equip.nasa_shuttle.throttle = 0.95f * proportion[one];
  src.equip.nasa_shuttle.speedbrake = 0.44f * proportion[one];

  const std::vector<std::uint8_t> bytes = encode (src);
  const std::optional<CompanionSnapshot> decoded = decode (bytes);
  MOPPE_CHECK (decoded.has_value ());
  if (!decoded)
    return;

  FleetEquip merged {};
  merge_fleet_equip (merged, decoded->equip, decoded->fleet_mask);

  MOPPE_CHECK (!merged.school_bus_lights);
  MOPPE_CHECK (!merged.crane_truck.lights_on);
  MOPPE_CHECK (merged.crane_truck.rigged);
  MOPPE_CHECK_NEAR (
    merged.crane_truck.raised.numerical_value_in (one), 0.75f, 1e-3f);
  MOPPE_CHECK_NEAR (radians_value (merged.crane_truck.slew), -2.4f, 1e-3f);
  MOPPE_CHECK_NEAR (
    merged.crane_truck.reach.numerical_value_in (one), 0.4f, 1e-3f);
  MOPPE_CHECK_NEAR (meters_value (merged.crane_truck.line), 6.5f, 1e-3f);
  MOPPE_CHECK (merged.crane_truck.load == Machine::jeep);
  MOPPE_CHECK (merged.water_cargo == src.equip.water_cargo);
  MOPPE_CHECK (!merged.garbage_truck.lights_on);
  MOPPE_CHECK (merged.garbage_truck.compacting);
  MOPPE_CHECK_NEAR (
    merged.garbage_truck.compactor_phase.numerical_value_in (one),
    0.65f,
    1e-4f);

  MOPPE_CHECK (merged.timber_truck.lights_on);
  MOPPE_CHECK (merged.timber_truck.crane_active);
  MOPPE_CHECK_NEAR (
    radians_value (merged.timber_truck.crane_yaw), 0.42f, 1e-3f);
  MOPPE_CHECK_NEAR (
    radians_value (merged.timber_truck.boom_pitch), -0.31f, 1e-3f);
  MOPPE_CHECK (merged.timber_truck.log_count == 9u);

  MOPPE_CHECK (!merged.plane.lights_on);
  MOPPE_CHECK (merged.plane.smoke_on);
  MOPPE_CHECK_NEAR (radians_value (merged.plane.prop_angle), 2.3f, 1e-4f);
  MOPPE_CHECK_NEAR (
    merged.plane.prop_blur.numerical_value_in (one), 0.77f, 1e-4f);

  MOPPE_CHECK (!merged.monster_truck.lights_on);
  MOPPE_CHECK (merged.monster_truck.nitro);

  MOPPE_CHECK (merged.ice_cream_truck.lights_on);
  MOPPE_CHECK (merged.ice_cream_truck.party_on);
  MOPPE_CHECK_NEAR (
    radians_value (merged.ice_cream_truck.cone_spin), 1.9f, 1e-4f);

  MOPPE_CHECK (merged.nasa_shuttle.bay_doors_open);
  MOPPE_CHECK (merged.nasa_shuttle.main_burn);
  MOPPE_CHECK (!merged.nasa_shuttle.lights_on);
  MOPPE_CHECK_NEAR (
    merged.nasa_shuttle.bay_doors.numerical_value_in (one), 0.78f, 1e-4f);
  MOPPE_CHECK_NEAR (
    merged.nasa_shuttle.gear_down.numerical_value_in (one), 0.12f, 1e-4f);
  MOPPE_CHECK_NEAR (
    merged.nasa_shuttle.throttle.numerical_value_in (one), 0.95f, 1e-4f);
  MOPPE_CHECK_NEAR (
    merged.nasa_shuttle.speedbrake.numerical_value_in (one), 0.44f, 1e-4f);

  // Oversized timber truck log count is refused on decode.
  CompanionSnapshot timber_only = companion_test_walker (1.0f, 1.0);
  timber_only.walker.reset ();
  timber_only.fleet_mask = 1u << static_cast<unsigned> (Machine::timber_truck);
  timber_only.equip.timber_truck.log_count = 5;
  std::vector<std::uint8_t> bad_logs = encode (timber_only);
  // log_count sits right before beacons(4) + picks_hdr(13) = 17 bytes.
  const std::size_t log_pos = bad_logs.size () - 17 - 1;
  MOPPE_CHECK (bad_logs[log_pos] == 5u);
  bad_logs[log_pos] =
    static_cast<std::uint8_t> (TimberTruckEquip::max_logs + 1);
  MOPPE_CHECK (!decode (bad_logs).has_value ());
}

MOPPE_TEST (companion_phone_chat_and_handheld_roundtrip) {
  CompanionSnapshot snap = companion_test_walker (12.0f, 3.5);
  snap.walker->holding_phone = true;
  snap.chat_seq = 42;
  snap.chat_text = "Hey! Meet me at LC-39A!";

  const std::vector<std::uint8_t> bytes = encode (snap);
  const std::optional<CompanionSnapshot> decoded = decode (bytes);
  MOPPE_CHECK (decoded.has_value ());
  MOPPE_CHECK (decoded->walker.has_value ());
  MOPPE_CHECK (decoded->walker->holding_phone);
  MOPPE_CHECK (decoded->chat_seq == 42u);
  MOPPE_CHECK (decoded->chat_text == "Hey! Meet me at LC-39A!");

  // Zero-length chat payload with has_chat set is rejected on decode.
  std::vector<std::uint8_t> bad_chat = bytes;
  const std::size_t len_pos = bad_chat.size () - snap.chat_text.size () - 1;
  MOPPE_CHECK (bad_chat[len_pos] == snap.chat_text.size ());
  bad_chat[len_pos] = 0u;
  MOPPE_CHECK (!decode (bad_chat).has_value ());
}

MOPPE_TEST (changed_equip_mask_detects_all_special_vehicles) {
  const FleetEquip base {};
  MOPPE_CHECK (changed_equip_mask (base, base) == 0u);

  const auto check_bit = [&] (Machine m, auto mutate) {
    FleetEquip next = base;
    mutate (next);
    const std::uint32_t expected = 1u << static_cast<unsigned> (m);
    MOPPE_CHECK (changed_equip_mask (next, base) == expected);
  };

  check_bit (Machine::fire_truck,
             [] (FleetEquip& e) { e.fire_truck.spraying = true; });
  check_bit (Machine::harvester,
             [] (FleetEquip& e) { e.harvester.cutting = true; });
  check_bit (Machine::rally_car,
             [] (FleetEquip& e) { e.rally_car.turbo = true; });
  check_bit (Machine::police_car,
             [] (FleetEquip& e) { e.police_car.beacons = true; });
  check_bit (Machine::school_bus,
             [] (FleetEquip& e) { e.school_bus_lights = false; });
  check_bit (Machine::crane_truck,
             [] (FleetEquip& e) { e.crane_truck.load = Machine::jeep; });
  check_bit (Machine::garbage_truck,
             [] (FleetEquip& e) { e.garbage_truck.compacting = true; });
  check_bit (Machine::timber_truck,
             [] (FleetEquip& e) { e.timber_truck.log_count = 3; });
  check_bit (Machine::plane, [] (FleetEquip& e) { e.plane.smoke_on = true; });
  check_bit (Machine::monster_truck,
             [] (FleetEquip& e) { e.monster_truck.nitro = true; });
  check_bit (Machine::ice_cream_truck,
             [] (FleetEquip& e) { e.ice_cream_truck.party_on = true; });
  check_bit (Machine::nasa_shuttle,
             [] (FleetEquip& e) { e.nasa_shuttle.bay_doors_open = true; });
}

MOPPE_TEST (blend_interpolates_all_special_vehicle_equipment) {
  CompanionSnapshot a = companion_test_walker (0.0f, 1.0);
  CompanionSnapshot b = companion_test_walker (2.0f, 2.0);
  a.equip.garbage_truck.compactor_phase = 0.2f * proportion[one];
  b.equip.garbage_truck.compactor_phase = 0.8f * proportion[one];
  a.equip.timber_truck.crane_yaw = -0.4f * u::rad;
  b.equip.timber_truck.crane_yaw = 0.6f * u::rad;
  a.equip.plane.prop_angle = (PI2 - 0.2f) * u::rad;
  b.equip.plane.prop_angle = 0.2f * u::rad;
  a.equip.ice_cream_truck.cone_spin = 1.0f * u::rad;
  b.equip.ice_cream_truck.cone_spin = 2.0f * u::rad;
  a.equip.nasa_shuttle.bay_doors = 0.0f * proportion[one];
  b.equip.nasa_shuttle.bay_doors = 1.0f * proportion[one];
  a.equip.nasa_shuttle.elevon_pitch = -0.2f * u::rad;
  b.equip.nasa_shuttle.elevon_pitch = 0.4f * u::rad;

  const CompanionSnapshot mid = blend (a, b, 0.5f * blend_weight[one]);
  MOPPE_CHECK_NEAR (
    mid.equip.garbage_truck.compactor_phase.numerical_value_in (one),
    0.5f,
    1e-4f);
  MOPPE_CHECK_NEAR (
    radians_value (mid.equip.timber_truck.crane_yaw), 0.1f, 1e-4f);
  // Prop angle wraps across 0 rather than swinging backward through PI.
  MOPPE_CHECK_NEAR (
    std::remainder (radians_value (mid.equip.plane.prop_angle), PI2),
    0.0f,
    1e-4f);
  MOPPE_CHECK_NEAR (
    radians_value (mid.equip.ice_cream_truck.cone_spin), 1.5f, 1e-4f);
  MOPPE_CHECK_NEAR (
    mid.equip.nasa_shuttle.bay_doors.numerical_value_in (one), 0.5f, 1e-4f);
  MOPPE_CHECK_NEAR (
    radians_value (mid.equip.nasa_shuttle.elevon_pitch), 0.1f, 1e-4f);
}

MOPPE_TEST (full_fleet_split_sync_preserves_chat_for_newcomer) {
  MemoryHub hub;
  constexpr std::uint32_t world = 0x55443322u;
  auto sender = CompanionLink::attach (
    hub.join ("10.0.0.1:27960"), [&hub] () { return hub.now (); }, 101);
  auto receiver = CompanionLink::attach (
    hub.join ("10.0.0.2:27960"), [&hub] () { return hub.now (); }, 202);
  sender->set_world (world);
  receiver->set_world (world);

  CompanionSnapshot sent = companion_test_walker (12.0f, 1.0);
  sent.chat_seq = 7;
  sent.chat_text = "hej fran berget";
  sender->send (sent, hub.now ());

  std::vector<CompanionSnapshot> arrived;
  receiver->receive (arrived);
  MOPPE_CHECK (arrived.size () == 1);
  MOPPE_CHECK (arrived[0].chat_seq == 7);
  MOPPE_CHECK (arrived[0].chat_text == "hej fran berget");
}

MOPPE_TEST (companion_wire_and_seat_guards_handle_degenerate_inputs) {
  // pack_scaled must clamp huge, infinite, and NaN inputs cleanly without UB.
  MOPPE_CHECK (
    wire::pack_scaled<std::int16_t> (std::numeric_limits<float>::quiet_NaN () *
                                     scale_factor[one]) == 0);
  MOPPE_CHECK (wire::pack_scaled<std::int16_t> (
                 std::numeric_limits<float>::infinity () * scale_factor[one]) ==
               0);
  MOPPE_CHECK (wire::pack_scaled<std::int16_t> (1e12f * scale_factor[one]) ==
               32767);
  MOPPE_CHECK (wire::pack_scaled<std::int16_t> (-1e12f * scale_factor[one]) ==
               -32767);
  MOPPE_CHECK (wire::pack_scaled<std::uint8_t> (1e6f * scale_factor[one]) ==
               255);

  // Collinear vehicle forward and up must not produce a NaN passenger seat.
  CompanionSnapshot vertical = companion_test_walker (0.0f, 1.0);
  vertical.fleet.jeep.position = position (Vec3 (10, 20, 30));
  vertical.fleet.jeep.forward = unit_direction (Vec3 (0, 1, 0));
  vertical.fleet.jeep.up = unit_direction (Vec3 (0, 1, 0));
  const position_t seat = passenger_seat (vertical, Machine::jeep);
  MOPPE_CHECK (std::isfinite (meters_value (x_of (seat))) &&
               std::isfinite (meters_value (y_of (seat))) &&
               std::isfinite (meters_value (z_of (seat))));

  // Microsecond burst between snapshots must not extrapolate to infinity.
  CompanionTrack track;
  track.push (companion_test_walker (0.0f, 1.000000), link_time (10.0));
  track.push (companion_test_walker (0.5f, 1.000001), link_time (10.001));
  const std::optional<CompanionSnapshot> ext =
    track.advance (link_time (10.2), 0.016 * si::second);
  MOPPE_CHECK (ext && ext->walker);
  if (ext && ext->walker) {
    const meters_t x = x_of (ext->walker->position);
    MOPPE_CHECK (std::isfinite (meters_value (x)) && abs (x) < 100.0f * u::m);
  }

  // Relay URL parser must reject CR/LF and whitespace injection in host/path.
  std::string err;
  MOPPE_CHECK (
    !parse_relay_url ("ws://example.com/room\r\nX-Injected: 1", err));
  MOPPE_CHECK (!parse_relay_url ("ws://bad host/room", err));
  MOPPE_CHECK (
    parse_relay_url ("ws://example.com:8080/room/nord", err).has_value ());

  // Non-finite timestamps or elapsed dt must never poison CompanionTrack or
  // local bus clock synchronization.
  CompanionSnapshot bad_snap = companion_test_walker (1.0f, 1.0);
  bad_snap.sent = link_time (std::numeric_limits<double>::quiet_NaN ());
  track.push (bad_snap, link_time (10.3));
  const std::optional<CompanionSnapshot> after_nan = track.advance (
    link_time (10.3), std::numeric_limits<double>::quiet_NaN () * si::second);
  MOPPE_CHECK (after_nan && after_nan->walker);
  if (after_nan && after_nan->walker)
    MOPPE_CHECK (
      std::isfinite (meters_value (x_of (after_nan->walker->position))));

  GameLogicState bus_state;
  bad_snap.bus_clock = play_time (std::numeric_limits<double>::quiet_NaN ());
  keep_bus_time (bus_state, bad_snap, 0.1 * si::second, 1);
  MOPPE_CHECK (
    std::isfinite (bus_state.m_bus_lead.numerical_value_in (si::second)));
}

MOPPE_TEST (companion_skating_fits_the_foot_packet_and_blends_drives) {
  CompanionSnapshot a = companion_test_walker (12.5f, 4.0);
  a.fleet_mask = 0;
  const auto bytes = encode (a).size ();
  a.walker->runners = { Walker::Runners::skates,
                        .88f * proportion[one],
                        .12f * proportion[one],
                        true };
  a.walker->stride_speed = 11.6f * u::m / u::s;
  a.walker->stride_phase = .94f * proportion[one];
  a.walker->turn_speed = -.8f * u::rad / u::s;
  const auto wire = encode (a);
  MOPPE_CHECK (wire.size () == bytes);
  const auto got = decode (wire);
  MOPPE_CHECK (got && got->walker && got->walker->runners.equipped ());
  const auto& pose = *got->walker;
  MOPPE_CHECK (pose.runners.stop_left);
  MOPPE_CHECK_NEAR (pose.runners.push.numerical_value_in (one), .88f, .035f);
  MOPPE_CHECK_NEAR (pose.runners.brake.numerical_value_in (one), .12f, .035f);
  MOPPE_CHECK_NEAR (speed_value (pose.stride_speed), 11.6f, .03f);
  MOPPE_CHECK (pose.adjusting_pack == proportion_t {});
  auto b = a;
  b.walker->runners = { Walker::Runners::skates,
                        .12f * proportion[one],
                        .88f * proportion[one],
                        true };
  b.walker->stride_phase = .06f * proportion[one];
  const auto middle = blend (a, b, .5f * blend_weight[one]);
  MOPPE_CHECK (middle.walker->runners.equipped ());
  MOPPE_CHECK_NEAR (
    middle.walker->runners.push.numerical_value_in (one), .5f, .001f);
  MOPPE_CHECK_NEAR (
    middle.walker->runners.brake.numerical_value_in (one), .5f, .001f);
  MOPPE_CHECK (middle.walker->runners.stop_left);
  b.walker->runners = a.walker->runners;
  b.walker->runners.stop_left = false;
  const auto across = blend (a, b, .5f * blend_weight[one]);
  MOPPE_CHECK (across.walker->runners.brake == proportion_t {});
  MOPPE_CHECK (middle.walker->stride_phase < .02f * proportion[one] ||
               middle.walker->stride_phase > .98f * proportion[one]);
}

MOPPE_TEST (trail_actions_play_on_the_same_clock_as_the_companion) {
  CompanionSnapshot a = companion_test_walker (1.f, 1.);
  a.fleet_mask = 0;
  a.pick_count = 1;
  a.picks = { 63 };
  const auto idle = encode (a).size ();
  a.walker->pick_age = .24f * u::s;
  auto bytes = encode (a);
  MOPPE_CHECK (bytes.size () == idle + 2);
  auto b = decode (bytes);
  MOPPE_CHECK (b && b->walker);
  if (!b || !b->walker)
    return;
  MOPPE_CHECK_NEAR (seconds_value (b->walker->pick_age), .24f, .002f);
  b->walker->pick_age = .34f * u::s;
  const auto half = .5f * blend_weight[one];
  MOPPE_CHECK_NEAR (
    seconds_value (blend (a, *b, half).walker->pick_age), .29f, .002f);
  b->pick_count++;
  b->walker->pick_age = .03f * u::s;
  MOPPE_CHECK_NEAR (
    seconds_value (blend (a, *b, half).walker->pick_age), .03f, .002f);

  a.walker->pick_age = WalkerPose::pick_time;
  a.pan_on = true;
  a.pan_cooked = .4f * proportion[one];
  a.pan_turn = 3.18f * u::s;
  b = decode (encode (a));
  MOPPE_CHECK (b && b->pan_on);
  if (!b)
    return;
  MOPPE_CHECK_NEAR (seconds_value (b->pan_turn), 3.18f, .013f);
  b->pan_cooked = .41f * proportion[one];
  MOPPE_CHECK_NEAR (
    blend (a, *b, half).pan_cooked.numerical_value_in (one), .405f, .0001f);
  // A new pan goes on even if the old one was just eaten in a gap.
  b->pan_cooked = {};
  MOPPE_CHECK (blend (a, *b, half).pan_cooked == proportion_t {});
  a.pan_on = false;
  a.walker->bite = .76f * proportion[one];
  b = decode (encode (a));
  MOPPE_CHECK (b && b->walker && b->walker->bite > .75f * proportion[one]);
}

MOPPE_TEST (visiting_the_bench_does_not_move_a_hammock_left_elsewhere) {
  CompanionSnapshot a = companion_test_walker (1.f, 1.);
  a.fleet_mask = 0;
  a.place_rest.seat = position (Vec3 (1, 20, 30));
  a.place_rest.forward = unit_direction (Vec3 (1, 0, 0));
  a.place_rest_load = .84f * proportion[one];
  a.gaze_yaw = .72f * u::rad;
  for (const auto kind : { PlaceRest::Kind::bench, PlaceRest::Kind::shelter }) {
    a.place_rest.kind = kind;
    for (bool hung : { false, true }) {
      a.hung = hung;
      a.hammock.strap[0] = position (Vec3 (100, 12, 4));
      a.hammock.strap[1] = position (Vec3 (103, 12, 4));
      auto b = decode (encode (a));
      MOPPE_CHECK (b && b->place_rest.kind == kind);
      if (!b)
        continue;
      rebase_snapshot (*b,
                       position (Vec3 (998, 20, 30)),
                       plan_extent (1000.f * u::m, 1000.f * u::m));
      MOPPE_CHECK_NEAR (position_value (b->place_rest.seat)[0], 1001.f, .001f);
      MOPPE_CHECK_NEAR (direction_value (b->place_rest.forward)[0], 1.f, .001f);
      MOPPE_CHECK_NEAR (radians_value (b->gaze_yaw), .72f, .001f);
      MOPPE_CHECK (b->place_rest_load > .83f * proportion[one]);
      MOPPE_CHECK (!b->lying_down ());
    }
  }
}

MOPPE_TEST (simultaneous_passengers_take_separate_seats) {
  CompanionSnapshot host;
  host.player = 15;
  host.mode = Doing::driving (Machine::pickup);
  CompanionSnapshot other;
  other.player = 7;
  other.ride_target = host.player;
  other.mode = Doing::riding_along (Machine::pickup);
  GameLogicState mine;
  mine.m_ride_peer = host.player;
  mine.m_doing = other.mode;
  const std::array peers { host, other };
  MOPPE_CHECK (!seat_available (host, Machine::pickup, peers));
  MOPPE_CHECK (resolve_seats (mine, 4, peers));
  MOPPE_CHECK (!resolve_seats (mine, 11, peers));
  MOPPE_CHECK (seat_available (host, Machine::jeep, peers));
  host.jeep_in_pickup = true;
  MOPPE_CHECK (!seat_available (host, Machine::jeep, peers));
  host.sling_hooked = true;
  host.sling_load = Machine::caddy;
  MOPPE_CHECK (!seat_available (host, Machine::caddy, peers));
  MOPPE_CHECK (!seat_available (host, Machine::boat, peers));
  host.mode = Doing::driving (Machine::boat);
  MOPPE_CHECK (seat_available (host, Machine::boat, peers));

  mine.m_doing = other.mode = host.mode = Doing::on_the_bus ();
  mine.m_bus = other.bus = host.bus = 3;
  mine.m_bus_seat = other.bus_seat = 0;
  host.bus_seat = 1;
  const std::array boarded { other, host };
  MOPPE_CHECK (resolve_seats (mine, 4, boarded));
  MOPPE_CHECK (mine.m_bus_seat == 0);
  MOPPE_CHECK (resolve_seats (mine, 11, boarded));
  MOPPE_CHECK (mine.m_bus_seat == 2);
  MOPPE_CHECK (resolve_seats (mine, 11, boarded));
  MOPPE_CHECK (mine.m_bus_seat == 2);
}

MOPPE_TEST (a_busload_of_simultaneous_claims_settles_in_one_round) {
  using Seats = std::array<std::uint8_t, bus_passenger_seats>;
  // In ascending player order. Every rider sees the original claims,
  // never an earlier rider's answer from the same round.
  const auto check = [] (Seats claims, Seats expected) {
    for (std::size_t i = 0; i < claims.size (); ++i) {
      std::vector<CompanionSnapshot> peers;
      for (std::size_t j = 0; j < claims.size (); ++j) {
        if (i == j)
          continue;
        auto& peer = peers.emplace_back ();
        peer.player = 10 + j;
        peer.mode = Doing::on_the_bus ();
        peer.bus = 3;
        peer.bus_seat = claims[j];
      }
      GameLogicState mine;
      mine.m_doing = Doing::on_the_bus ();
      mine.m_bus = 3;
      for (std::size_t order = 0; order < peers.size (); ++order) {
        mine.m_bus_seat = claims[i];
        MOPPE_CHECK (resolve_seats (mine, 10 + i, peers));
        MOPPE_CHECK (mine.m_bus_seat == expected[i]);
        MOPPE_CHECK (resolve_seats (mine, 10 + i, peers));
        MOPPE_CHECK (mine.m_bus_seat == expected[i]);
        std::rotate (peers.begin (), peers.begin () + 1, peers.end ());
      }
    }
  };
  check ({}, { 0, 1, 2, 3, 4, 5, 6, 7 });
  // Keep the uncontested seats 0 and 7, even for later players.
  check ({ 4, 1, 4, 4, 1, 0, 7, 1 }, { 4, 1, 2, 3, 5, 0, 7, 6 });
}

MOPPE_TEST (passenger_departure_beats_a_fresh_ride_and_replays) {
  struct RestoreSwitch {
    std::optional<std::string> previous;
    ~RestoreSwitch () {
      set_environment ("MOPPE_RIDE_ALONG",
                       previous ? previous->c_str () : nullptr);
    }
  } restore;
  if (const char* value = environment ("MOPPE_RIDE_ALONG"))
    restore.previous = value;
  set_environment ("MOPPE_RIDE_ALONG", "1");

  map::SurfaceGeometry surface (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (1000, 0, 1000))));
  map::rebuild_geometry (surface);
  WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (1000, 60, 1000));
  world.resolution = 17;
  GameSession session (world, surface);
  session.start_on_foot ();
  auto host = Companionship::snapshot_of (session, {}, false);
  host.player = 15;
  take_seat (session, host, Machine::jeep);
  const auto aboard = session.state ();
  host.fleet.jeep.position = position (Vec3 (120, 4, 12));

  MemoryHub hub;
  Companionship company;
  company.link = CompanionLink::attach (
    hub.join ("local"), [&hub] () { return hub.now (); }, 11);
  auto& state = session.logic ();
  for (bool present : { false, true })
    for (bool outclaimed : { false, true })
      for (bool manual : { false, true }) {
        session.restore (aboard);
        company.last_notice.clear ();
        company.active.clear ();
        auto& other = company.active.emplace_back ();
        other.player = outclaimed ? 7 : 12;
        other.mode = Doing::riding_along (Machine::jeep);
        other.ride_target = host.player;
        if (present)
          company.active.push_back (host);
        InputFrame input { .toggle_mount = manual };
        company.ride_along (session, input);
        MOPPE_CHECK (!input.toggle_mount && !company.rode_along);
        MOPPE_CHECK (
          company.last_notice ==
          (outclaimed && !manual ? "That seat is no longer free" : ""));
        if (present && !outclaimed && !manual) {
          MOPPE_CHECK (state.m_ride_peer == host.player);
          MOPPE_CHECK (state.m_seat_position ==
                       passenger_seat (host, Machine::jeep));
          // Same eligibility, new pose. Reuse the decision, not the seat.
          auto& moving = company.active.back ();
          moving.fleet.jeep.position = position (Vec3 (128, 4, 13));
          company.ride_along (session, input);
          MOPPE_CHECK (state.m_seat_position ==
                       passenger_seat (moving, Machine::jeep));
        } else {
          MOPPE_CHECK (state.m_doing == Doing::on_foot ());
          MOPPE_CHECK (state.m_ride_peer == 0);
          const auto aside =
            (session.walker ().position () - aboard.logic.m_seat_position)
              .magnitude ();
          MOPPE_CHECK_NEAR (meters_value (aside), 1.4f, .001f);
        }
      }

  // Replay a host loss with a capture pending on a fresh deck. No old
  // mount press or seat claim can survive the decision boundary.
  InputFrame input;
  auto departure = [&] (Companionship& peers) {
    session.restore (aboard);
    peers.active.clear ();
    auto& driver = peers.active.emplace_back ();
    driver.player = 7;
    driver.mode = Doing::driving (Machine::pickup);
    peers.ride_along (session, input);
    MOPPE_CHECK (!peers.rode_along && state.m_doing == Doing::on_foot ());
    return session.walker ().position ();
  };
  const auto original = departure (company);
  Companionship replay;
  MOPPE_CHECK (departure (replay) == original);

  // On the following tick a fresh board is possible, exactly once.
  company.ride_along (session, input);
  MOPPE_CHECK (company.rode_along && state.m_ride_peer == 7);
  MOPPE_CHECK (state.m_doing == Doing::riding_along (Machine::pickup));
  input.toggle_mount = true;
  company.ride_along (session, input);
  input.toggle_mount = true;
  company.ride_along (session, input);
  MOPPE_CHECK (input.toggle_mount && state.m_doing == Doing::on_foot ());

  company.forget ();
  company.ride_along (session, input);
  MOPPE_CHECK (!company.rode_along);
  host.mode = Doing::driving (Machine::bike);
  company.active.push_back (host);
  company.ride_along (session, input);
  MOPPE_CHECK (input.toggle_mount && company.rode_along);
  MOPPE_CHECK (state.m_doing == Doing::riding_along (Machine::jeep));
  company.active.front ().jeep_in_pickup = true;
  input.toggle_mount = false;
  company.ride_along (session, input);
  MOPPE_CHECK (state.m_doing == Doing::on_foot ());
  MOPPE_CHECK (company.last_notice == "That seat is no longer free");
}

MOPPE_TEST (parking_is_not_driving_across_the_garage) {
  auto a = companion_test_walker (0, 0);
  a.fleet.jeep.position = position (Vec3 (0, 1, 0));
  auto b = a;
  b.sent = link_time (.033);
  b.fleet.jeep.position = position (Vec3 (21, 1, 0));
  b.fleet.bike.position = position (Vec3 (11, 20, 30));
  b.parking_marks = 1u << static_cast<unsigned> (Machine::jeep);
  const auto wire = decode (encode (b));
  MOPPE_CHECK (wire && wire->parking_marks == b.parking_marks);
  for (float part : { .1f, .5f, 1.7f }) {
    const auto mid = blend (a, b, part * blend_weight[one]);
    MOPPE_CHECK (mid.fleet.jeep.position == b.fleet.jeep.position);
    MOPPE_CHECK_NEAR (
      position_value (mid.fleet.bike.position)[0], 10.f + part, .001f);
  }
  auto c = b;
  c.sent = link_time (.066);
  // Even an adjacent tangent cannot pull the Jeep out of its bay.
  const auto seen = blend (&a, b, c, nullptr, .5f * blend_weight[one]);
  MOPPE_CHECK (seen.fleet.jeep.position == c.fleet.jeep.position);

  CompanionTrack track;
  b.sequence = 4;
  track.push (b, link_time (1.0));
  c.sent = b.sent;
  c.sequence = 5;
  c.fleet.jeep.position = position (Vec3 (48, 1, 0));
  track.push (c, link_time (1.0));
  track.push (b, link_time (1.0));
  const auto last = track.advance (link_time (1.), .016 * si::second);
  MOPPE_CHECK (last && last->fleet.jeep.position == c.fleet.jeep.position);
}

MOPPE_TEST (shared_spawn_bays_clear_once_and_visitors_follow_their_driver) {
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (1000, 0, 1000))));
  map::rebuild_geometry (surface);
  WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (1000, 60, 1000));
  world.resolution = 17;
  GameSession session (world, surface);
  session.start_on_foot ();
  Companionship company;
  auto& peer = company.peers.emplace_back ();
  peer.snapshot = Companionship::snapshot_of (session, {}, false);
  auto& host = *peer.snapshot;
  const auto before = host.fleet.jeep.position;
  auto meets = [&] (Machine m) {
    company.meet_strangers (session, .016f * u::s);
    return std::ranges::find (company.strangers, m, &MachineBody::machine) !=
           company.strangers.end ();
  };
  MOPPE_CHECK (!meets (Machine::jeep));
  MOPPE_CHECK (!meets (Machine::boat));
  MOPPE_CHECK (!meets (Machine::jet_ski));
  host.mode = Doing::driving (Machine::bike);
  const auto grid = host.fleet.bike.position;
  host.fleet.bike.position = position (position_value (grid) + Vec3 (15, 0, 0));
  MOPPE_CHECK (meets (Machine::bike));
  company.timing_echo = true;
  MOPPE_CHECK (!meets (Machine::bike));
  host.fleet.bike.position = grid;
  company.timing_echo = false;
  MOPPE_CHECK (!meets (Machine::bike));
  host.fleet.jeep.position =
    position (position_value (before) + Vec3 (12, 0, 0));
  MOPPE_CHECK (meets (Machine::jeep));
  host.fleet.jeep.position = before;
  MOPPE_CHECK (meets (Machine::jeep));

  host.player = 39;
  host.walker.reset ();
  host.fleet.jeep.position = position (Vec3 (222, 10, 128));
  host.mode = Doing::driving (Machine::jeep);
  CompanionSnapshot rider;
  rider.ride_target = host.player;
  rider.mode = Doing::riding_along (Machine::jeep);
  MOPPE_CHECK (!company.locate (session, rider));
  company.active.push_back (host);
  const auto mark = company.locate (session, rider);
  const auto seat = passenger_seat (host, Machine::jeep);
  MOPPE_CHECK (mark && mark->position == seat);
  take_seat (session, host, Machine::jeep);
  Companionship::leave_ride (session);
  MOPPE_CHECK (session.logic ().m_doing == Doing::on_foot ());
  MOPPE_CHECK (session.logic ().m_ride_peer == 0);
  const auto aside = (session.walker ().position () - seat).magnitude ();
  MOPPE_CHECK_NEAR (meters_value (aside), 1.4f, .001f);
}

MOPPE_TEST (friends_keep_their_own_style_and_focus_through_roster_changes) {
  MemoryHub hub;
  Companionship company;
  company.link = CompanionLink::attach (
    hub.join ("local"), [&hub] () { return hub.now (); }, 100);
  auto add = [&] (std::uint64_t id, Outfit colour) {
    auto& p = company.peers.emplace_back ();
    p.player = id;
    p.customization.emplace ();
    p.customization->avatar = AvatarCustomization::from_outfit (colour);
    p.customization->avatar.eyewear = Eyewear::Shades;
    company.active.emplace_back ().player = id;
    company.recompute_outfits ();
  };
  add (300, Outfit::blue_jacket);
  add (400, Outfit::green_jacket);
  // Green was reserved before resolving the two blue jackets.
  MOPPE_CHECK (company.outfit == Outfit::blue_jacket);
  MOPPE_CHECK (company.peers[0].outfit == Outfit::rust_jacket);
  MOPPE_CHECK (company.peers[0].avatar ()->nearest_outfit () ==
               Outfit::rust_jacket);
  MOPPE_CHECK (company.peers[0].avatar ()->eyewear == Eyewear::Shades);
  MOPPE_CHECK (company.peers[0].customization->avatar.jacket == 0);
  std::ranges::reverse (company.peers);
  company.recompute_outfits ();
  MOPPE_CHECK (company.peers[1].outfit == Outfit::rust_jacket);
  company.prefer (Outfit::berry_jacket);
  MOPPE_CHECK (company.peers[1].avatar ()->nearest_outfit () ==
               Outfit::blue_jacket);
  add (50, Outfit::berry_jacket);
  const auto saved = AvatarCustomization::from_outfit (Outfit::berry_jacket);
  MOPPE_CHECK (company.dressed (saved).nearest_outfit () == company.outfit);
  MOPPE_CHECK (company.outfit == Outfit::rust_jacket);

  Hud::MultiplayerView::Selection selection;
  const int first = Hud::MultiplayerView::connections;
  selection.select (company.snapshots (), first + 1);
  company.active.erase (company.active.begin ());
  MOPPE_CHECK (selection.row (company.snapshots ()) == first);
  company.active.erase (company.active.begin ());
  MOPPE_CHECK (selection.row (company.snapshots ()) == -1);
  company.disconnect ();
  MOPPE_CHECK (company.dressed (saved) == saved);
}

MOPPE_TEST (companions_see_the_same_ski_carve_and_tuck) {
  auto a = companion_test_walker (1.f, 0.);
  a.walker->runners = { .kind = Walker::Runners::skis,
                        .push = .4f * proportion[one],
                        .brake = .2f * proportion[one],
                        .tuck = .8f * proportion[one] };
  auto b = decode (encode (a));
  MOPPE_CHECK (b && b->walker && b->walker->runners.skiing ());
  if (!b || !b->walker)
    return;
  a.walker->runners.tuck = {};
  const auto mid = blend (a, *b, .5f * blend_weight[one]);
  MOPPE_CHECK (mid.walker->runners.skiing ());
  MOPPE_CHECK_NEAR (
    mid.walker->runners.tuck.numerical_value_in (one), .4f, .003f);
  MOPPE_CHECK_NEAR (
    mid.walker->runners.brake.numerical_value_in (one), .2f, .01f);
}

MOPPE_TEST (two_friends_reaching_together_settle_on_one_carrier) {
  test::RoadFixture yard ([] (float, float) { return 10.f * u::m; },
                          256.f * u::m,
                          17,
                          1.f * u::m,
                          20.f * u::m);
  const WorldSummary world {
    .tag = world_tag ("lift"), .seed = 123, .resolution = 17, .extent_hm = 3
  };
  MemoryHub hub ({ .latency = .035 * si::second });
  MushroomPatch mushrooms;
  mov::TrunkField trunks;
  std::array<Companionship, 2> friends;
  std::array<std::unique_ptr<GameSession>, 2> sessions;
  for (int i = 0; i < 2; ++i) {
    sessions[i] =
      std::make_unique<GameSession> (yard.params, yard.generated.surface ());
    sessions[i]->start_on_foot ();
    friends[i].link = CompanionLink::attach (
      hub.join ("peer-" + std::to_string (i)),
      [&] { return hub.now (); },
      12 - i);
    friends[i].link->set_world (world);
  }
  const auto play = [&] {
    constexpr auto dt = 1.f / 60 * u::s;
    for (int tick = 0; tick < 36; ++tick) {
      hub.advance (1.0 / 60 * si::second);
      for (int i = 0; i < 2; ++i) {
        auto& s = *sessions[i];
        friends[i].hear (mushrooms, world);
        friends[i].carry_along (s, {}, dt, trunks);
        friends[i].follow (s, world, yard.ground (), false, dt);
      }
    }
  };
  play ();
  auto& a = sessions[0]->carry;
  auto& b = sessions[1]->carry;
  a = { Load::log, 0, displacement (Vec3 (.2f, 1.f, .4f)) };
  b = { Load::pail, 0, displacement (Vec3 (0, .8f, .6f)) };
  play ();
  for (int i = 0; i < 2; ++i) {
    const auto remote = friends[i].snapshots ();
    MOPPE_CHECK (remote.size () == 1 && remote.front ().walker);
    const auto& held = remote.front ().walker->carry;
    const auto& sent = sessions[1 - i]->carry;
    MOPPE_CHECK (held.load == sent.load);
    MOPPE_CHECK ((held.centre - sent.centre).magnitude () < .001f * u::m);
  }
  a = b = {};
  play ();
  MOPPE_CHECK (friends[1].snapshots ().front ().walker->carry.load ==
               Load::none);
  a = { Load::companion, 11 };
  b = { Load::companion, 12 };
  play ();
  MOPPE_CHECK (a.load == Load::none && a.carried_by == 11);
  MOPPE_CHECK (b.peer == 12 && !b.carried_by);
  MOPPE_CHECK (friends[1].snapshots ().front ().walker->carry.carried_by == 11);
  b = {};
  play ();
  MOPPE_CHECK (!a.carried_by);
  a = { Load::companion, 11 };
  play ();
  MOPPE_CHECK (b.carried_by == 12);
}

MOPPE_TEST (held_gear_moves_with_the_interpolated_hands) {
  auto a = companion_test_walker (1.f, 0.);
  a.walker->carry = { Load::log, 0, displacement (Vec3 (0, .2f, .6f)) };
  auto b = a;
  b.walker->carry.centre = displacement (Vec3 (.4f, 1.f, .2f));
  const auto sample = [&] {
    return blend (a, decode (encode (b)).value (), .25f * blend_weight[one])
      .walker->carry;
  };
  MOPPE_CHECK_NEAR (meters_value (y_of (sample ().centre)), .4f, .001f);
  b.walker->carry.load = Load::pail;
  MOPPE_CHECK_NEAR (meters_value (y_of (sample ().centre)), 1.f, .001f);
  b.walker->carry = {};
  MOPPE_CHECK (sample ().load == Load::none);
}

MOPPE_TEST (wriggling_free_vetoes_the_same_held_grab) {
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (1000, 0, 1000))));
  map::rebuild_geometry (surface);
  GameSession s (WorldParams {}, surface);
  s.start_on_foot ();
  MemoryHub hub;
  Companionship company;
  company.link = CompanionLink::attach (
    hub.join ("local"), [&hub] () { return hub.now (); }, 11);
  auto host = Companionship::snapshot_of (s, {}, false);
  host.player = 15;
  host.customization->avatar.size = AvatarSize::Colossal;
  host.walker->position += as_move (displacement (5.f * u::m, {}, {}));
  host.walker->carry = { Load::companion, 11 };
  host.walker->carry.centre = displacement ({}, 11.6f * u::m, 4.6f * u::m);
  auto motion = host;
  motion.customization.reset ();
  MOPPE_CHECK (decode (encode (motion)).has_value ());
  company.active.push_back (decode (encode (host)).value ());
  mov::TrunkField trunks;
  const auto tick = [&] (InputFrame input = {}) {
    company.carry_along (s, input, .016f * u::s, trunks);
    return decode (encode (Companionship::snapshot_of (s, {}, false)))
      .value ()
      .walker->carry.carried_by;
  };
  MOPPE_CHECK (tick () == 15);
  MOPPE_CHECK (tick ({ .boost = 1.f * proportion[one] }) == 0);
  MOPPE_CHECK (tick () == 0);
  // Don't miss the carrier letting go while our hands are full.
  s.carry = { Load::pail };
  company.active.clear ();
  tick ();
  MOPPE_CHECK (s.carry.load == Load::pail);
  s.carry = {};
  company.active.push_back (host);
  MOPPE_CHECK (tick () == 15);
  s.logic ().m_holding_phone = true;
  MOPPE_CHECK (tick () == 0);
  s.logic ().m_holding_phone = false;
  MOPPE_CHECK (tick () == 0);
  company.active.clear ();
  tick ();
  company.active.push_back (host);
  MOPPE_CHECK (tick () == 15);
  s.logic ().m_point_hand[1] = 1.f * proportion[one];
  s.set_mode (Doing::riding_along (Machine::boat));
  MOPPE_CHECK (!s.carry.carried_by &&
               s.logic ().m_point_hand[1] == proportion_t {});
}

MOPPE_TEST (companions_see_left_and_right_hand_pointing) {
  auto a = companion_test_walker (1.f, 0.);
  a.walker->point_hand = { .8f * proportion[one], .4f * proportion[one] };
  a.walker->waving[1] = true;
  a.walker->sitting = .74f * proportion[one];
  a.walker->flashlight = true;
  a.walker->point_dir[0] = unit_direction (normalized (Vec3 (-.5f, .2f, .8f)));
  auto b = decode (encode (a));
  MOPPE_CHECK (b && b->walker);
  if (!b || !b->walker)
    return;
  MOPPE_CHECK_NEAR (
    b->walker->point_hand[0].numerical_value_in (one), .8f, .005f);
  MOPPE_CHECK_NEAR (
    b->walker->point_hand[1].numerical_value_in (one), .4f, .005f);
  MOPPE_CHECK (b->walker->point_dir[0].has_value ());
  MOPPE_CHECK (!b->walker->point_dir[1].has_value ());
  MOPPE_CHECK (b->walker->waving[1] && !b->walker->waving[0]);
  MOPPE_CHECK (b->walker->flashlight);
  MOPPE_CHECK_NEAR (b->walker->sitting.numerical_value_in (one), .74f, .017f);
  MOPPE_CHECK (dot (direction_value (*b->walker->point_dir[0]),
                    direction_value (*a.walker->point_dir[0])) > .999f);
  b->walker->point_hand = { 0.f * proportion[one], 1.f * proportion[one] };
  const auto mid = blend (a, *b, .5f * blend_weight[one]);
  MOPPE_CHECK_NEAR (
    mid.walker->point_hand[0].numerical_value_in (one), .4f, .005f);
  MOPPE_CHECK_NEAR (
    mid.walker->point_hand[1].numerical_value_in (one), .7f, .005f);
}

MOPPE_TEST (voice_only_reaches_established_players_and_stops_on_release) {
  struct Headset final : platform::Voice {
    int pending = 0;
    int heard = 0;
    bool capture (platform::VoiceFrame& frame) override {
      if (!pending)
        return false;
      --pending;
      frame.fill (0x57);
      return true;
    }
    void play (std::uint64_t player,
               const platform::VoiceFrame& frame) override {
      MOPPE_CHECK (player == 101);
      for (const auto byte : frame)
        MOPPE_CHECK (byte == 0x57);
      ++heard;
    }
    const char* status () const override {
      return nullptr;
    }
    ~Headset () override {
      platform::voice = nullptr;
    }
  } headset;
  for (bool shared : { false, true }) {
    MemoryHub hub ({ .shared_channel = shared });
    auto a = CompanionLink::attach (
      hub.join ("alice"), [&hub] () { return hub.now (); }, 101);
    auto b = CompanionLink::attach (
      hub.join ("bob"), [&hub] () { return hub.now (); }, 202);
    a->set_world (7);
    b->set_world (7);
    platform::voice = &headset;
    headset.heard = 0;
    headset.pending = 1;
    std::vector<CompanionSnapshot> arrived;
    a->receive (arrived);
    MOPPE_CHECK (headset.pending == 1);
    a->send (companion_test_walker (12.f, 1.), hub.now ());
    b->send (companion_test_walker (14.f, 1.), hub.now ());
    a->receive (arrived);
    headset.pending = 0;
    b->receive (arrived);
    MOPPE_CHECK (a->peer_count () == 1 && b->peer_count () == 1);
    headset.pending = 1;
    a->receive (arrived);
    std::vector<ReceivedDatagram> packets;
    hub.drain ("bob", packets, 64);
    MOPPE_CHECK (packets.size () == 1);
    auto bytes = packets.front ().bytes;
    MOPPE_CHECK (bytes.size () == 660);
    hub.enqueue ("stranger", "bob", bytes);
    hub.enqueue ("alice", "bob", std::span (bytes).first (659));
    bytes[4] ^= 1;
    hub.enqueue ("alice", "bob", bytes);
    b->receive (arrived);
    MOPPE_CHECK (headset.heard == 0);
    bytes[4] ^= 1;
    hub.enqueue ("alice", "bob", bytes);
    hub.enqueue ("alice", "bob", bytes);
    b->receive (arrived);
    MOPPE_CHECK (headset.heard == 1);
    a->receive (arrived);
    b->receive (arrived);
    MOPPE_CHECK (headset.heard == 1);
  }
}

MOPPE_TEST (tags_are_addressed_and_rate_limited) {
  for (bool shared : { false, true }) {
    MemoryHub hub ({ .shared_channel = shared });
    const auto join = [&] (const char* name, std::uint64_t id) {
      auto link = CompanionLink::attach (
        hub.join (name), [&hub] () { return hub.now (); }, id);
      link->set_world (7);
      return link;
    };
    auto a = join ("a", 1), b = join ("b", 2), c = join ("c", 3);
    std::vector<CompanionSnapshot> arrived;
    MOPPE_CHECK (!a->tag_player (2));
    for (auto* p : { a.get (), b.get (), c.get () })
      p->send (companion_test_walker (12.f, 1.), hub.now ());
    for (auto* p : { a.get (), b.get (), c.get () })
      p->receive (arrived);
    MOPPE_CHECK (a->tag_player (2) && !a->tag_player (2));
    b->receive (arrived);
    c->receive (arrived);
    MOPPE_CHECK (b->tagged () && !c->tagged ());
    hub.advance (1.6 * u::s);
    MOPPE_CHECK (!b->tagged ());
  }
}
