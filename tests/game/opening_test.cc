#include <moppe/game/opening.hh>

#include <tests/test.hh>

#include <fstream>
#include <sstream>

using namespace moppe;
using namespace moppe::game;

namespace {
  std::optional<OpeningReel> parse (const std::string& text,
                                    std::string& error) {
    std::istringstream input (text);
    return parse_opening_reel (input, error);
  }
}

MOPPE_TEST (opening_reel_parses_shots_captions_and_arrival) {
  std::string error;
  const std::optional<OpeningReel> reel =
    parse ("# a comment\n"
           "world seed 123 resolution 2048 profile play km 10\n"
           "shot lake eye 10 20 30 heading 90 pitch -2 fov 48 hold 8 "
           "push 3 pan -4 fade 2.5 clock 400  # trailing comment\n"
           "caption title \"moppe\" at 2 for 4\n"
           "shot meadow eye 1 2 3 heading 0 pitch 0 fov 60 sway 0\n"
           "caption credit \"a game by Mikael Brockman\"\n"
           "arrival hold 5 push 4 rise 1\n",
           error);
  MOPPE_CHECK (reel.has_value ());
  MOPPE_CHECK (reel->matches (123, 2048, "play", 10.f * u::km));
  MOPPE_CHECK (!reel->matches (124, 2048, "play", 10.f * u::km));
  MOPPE_CHECK (!reel->matches (123, 1024, "play", 10.f * u::km));
  MOPPE_CHECK (reel->km && *reel->km == 10.0f * u::km);
  MOPPE_CHECK (reel->shots.size () == 2);
  const OpeningShot& lake = reel->shots[0];
  MOPPE_CHECK (lake.name == "lake");
  MOPPE_CHECK_NEAR (position_value (lake.eye)[1], 20.0f, 1e-6f);
  MOPPE_CHECK_NEAR (lake.heading_deg.numerical_value_in (u::deg), 90.0f, 1e-6f);
  MOPPE_CHECK_NEAR (lake.fov_deg.numerical_value_in (u::deg), 48.0f, 1e-6f);
  MOPPE_CHECK_NEAR (meters_value (lake.push), 3.0f, 1e-6f);
  MOPPE_CHECK_NEAR (seconds_value (lake.fade), 2.5f, 1e-6f);
  MOPPE_CHECK (lake.clock && *lake.clock == 400.0f * u::s);
  MOPPE_CHECK (lake.captions.size () == 1);
  MOPPE_CHECK (lake.captions[0].text == "moppe");
  MOPPE_CHECK (reel->shots[1].captions[0].style ==
               OpeningCaption::Style::Credit);
  MOPPE_CHECK (reel->arrival.has_value ());
  MOPPE_CHECK_NEAR (meters_value (reel->arrival->push), 4.0f, 1e-6f);
}

MOPPE_TEST (opening_reel_reports_the_line_of_a_mistake) {
  std::string error;
  MOPPE_CHECK (!parse ("shot a eye 1 2 3\nshot b eye 1 2\n", error));
  MOPPE_CHECK (error.find ("line 2") != std::string::npos);
  MOPPE_CHECK (!parse ("caption title \"orphan\"\n", error));
  MOPPE_CHECK (!parse ("shot a eye 1 2 3 wobble 4\n", error));
  MOPPE_CHECK (!parse ("shot a heading 4\n", error));
}

// The line P prints is a shot the parser reads back to the same camera.
MOPPE_TEST (opening_pose_line_round_trips) {
  const position_t eye = position (Vec3 (4454.04f, 153.9f, 3617.93f));
  const direction_t forward =
    unit_direction (normalized (Vec3 (-0.9f, -0.05f, 0.2f)));
  const std::string line = format_opening_shot ("shot-004",
                                                eye,
                                                forward,
                                                70.0f * u::deg,
                                                412.0f * u::s,
                                                0.62f * proportion[one]);
  std::string error;
  const std::optional<OpeningReel> reel = parse (line + "\n", error);
  MOPPE_CHECK (reel.has_value ());
  const OpeningShot& shot = reel->shots.at (0);
  MOPPE_CHECK (shot.name == "shot-004");
  MOPPE_CHECK_NEAR (
    position_value (shot.eye)[0], position_value (eye)[0], 0.01f);
  MOPPE_CHECK_NEAR (shot.fov_deg.numerical_value_in (u::deg), 70.0f, 0.05f);
  const direction_t back = forward_from (shot.heading_deg, shot.pitch_deg);
  MOPPE_CHECK (length (direction_value (back) - direction_value (forward)) <
               0.003f);
}

MOPPE_TEST (opening_player_cuts_fades_and_lands_in_the_arrival) {
  OpeningShot first;
  first.name = "first";
  first.eye = position (Vec3 (0, 10, 0));
  first.hold = 4.0f * u::s;
  first.fade = 2.0f * u::s;
  first.sway = 0.0f * scale_factor[one];
  first.push = 2.0f * u::m;
  first.captions.push_back (
    { OpeningCaption::Style::Title, "moppe", 1.0f * u::s, 2.0f * u::s });
  OpeningArrival arrival;
  arrival.hold = 3.0f * u::s;
  arrival.fade = 1.0f * u::s;
  const position_t eye = position (Vec3 (5, 2, 5));
  const OpeningShot last = arrival_shot (
    arrival, eye, unit_direction (Vec3 (1, 0, 0)), 70.0f * u::deg);

  OpeningPlayer player;
  player.start ({ first, last });
  MOPPE_CHECK (player.active ());
  MOPPE_CHECK_NEAR (seconds_value (player.duration ()), 7.0f, 1e-5f);
  // Rising out of black.
  MOPPE_CHECK_NEAR (player.veil ().numerical_value_in (one), 1.0f, 1e-5f);
  MOPPE_CHECK (player.captions ().empty ());

  player.tick (seconds (2.0f));
  MOPPE_CHECK_NEAR (player.veil ().numerical_value_in (one), 0.0f, 1e-5f);
  // Halfway pushed.
  MOPPE_CHECK_NEAR (position_value (player.position ())[2], 1.0f, 1e-4f);
  MOPPE_CHECK (player.captions ().size () == 1);
  MOPPE_CHECK_NEAR (
    player.captions ()[0].alpha.numerical_value_in (one), 1.0f, 0.05f);

  player.tick (seconds (1.8f)); // just before the dip's middle
  MOPPE_CHECK (player.veil () > 0.5f * proportion[one]);
  MOPPE_CHECK (player.shot_index () == 0);

  player.tick (seconds (0.3f));
  MOPPE_CHECK (player.shot_index () == 1);
  MOPPE_CHECK (player.veil () > 0.5f * proportion[one]);

  player.tick (seconds (2.84f));
  MOPPE_CHECK (player.active ());
  MOPPE_CHECK (length (position_value (player.position ()) -
                       position_value (eye)) < 0.01f);
  player.tick (seconds (0.1f));
  MOPPE_CHECK (!player.active ());
  MOPPE_CHECK (length (position_value (player.position ()) -
                       position_value (eye)) < 1e-4f);
  MOPPE_CHECK (length (direction_value (player.forward ()) - Vec3 (1, 0, 0)) <
               1e-4f);
}

// The shot list shipped in data/ parses and names the five-kilometre world.
MOPPE_TEST (shipped_opening_reel_parses) {
  std::ifstream input (MOPPE_TEST_SOURCE_DIR "/data/opening.txt");
  MOPPE_CHECK (input.good ());
  std::string error;
  const std::optional<OpeningReel> reel = parse_opening_reel (input, error);
  if (!reel)
    throw std::runtime_error (error);
  MOPPE_CHECK (reel->matches (123, 2048, "play", 5.f * u::km));
  MOPPE_CHECK (!reel->matches (123, 2048, "play", 10.f * u::km));
  MOPPE_CHECK (reel->shots.size () >= 3);
  MOPPE_CHECK (reel->arrival.has_value ());
}

MOPPE_TEST (opening_player_guards_zero_hold_negative_dt_and_zoom_fov) {
  OpeningShot zero_hold;
  zero_hold.name = "zero";
  zero_hold.hold = 0.0f * u::s;
  OpeningShot extreme_zoom;
  extreme_zoom.name = "zoom";
  extreme_zoom.hold = 2.0f * u::s;
  extreme_zoom.fov_deg = 40.0f * u::deg;
  extreme_zoom.zoom_deg = 120.0f * u::deg;

  OpeningPlayer player;
  player.start ({ zero_hold, extreme_zoom });
  // Negative or zero interval must be a no-op.
  player.tick (seconds (-1.0f));
  MOPPE_CHECK (player.active ());
  MOPPE_CHECK (player.shot_index () == 0);
  // Stepping past a zero-hold shot must advance without looping infinitely.
  player.tick (seconds (1.0f));
  MOPPE_CHECK (player.active ());
  MOPPE_CHECK (player.shot_index () == 1);
  // Extreme zoom must clamp FOV to a valid positive angle.
  player.tick (seconds (0.9f));
  MOPPE_CHECK (player.field_of_view () >= 5.0f * u::deg);
  MOPPE_CHECK (player.field_of_view () <= 170.0f * u::deg);
}

MOPPE_TEST (a_following_shot_turns_with_its_road) {
  std::string error;
  const std::optional<OpeningReel> reel = parse (
    "shot bend eye 0 9 0 heading 90 pitch 0 fov 60 hold 4 follow 40 sway 0 "
    "above 2\n",
    error);
  MOPPE_CHECK (reel.has_value ());
  OpeningShot shot = reel->shots[0];
  MOPPE_CHECK (shot.follow == 40.0f * u::m);
  // Twenty metres east, then north.
  for (int i = 0; i <= 60; ++i)
    shot.line.push_back (plan_position (float (std::min (i, 20)) * u::m,
                                        float (std::max (0, i - 20)) * u::m));
  shot.track = { 5.0f * u::m, 5.0f * u::m };
  OpeningPlayer player;
  player.start ({ shot });
  const auto facing = [&] {
    return heading_degrees (player.forward ()).numerical_value_in (u::deg);
  };
  MOPPE_CHECK_NEAR (facing (), 90.0f, 1e-2f);
  player.tick (3.0f * u::s);
  MOPPE_CHECK_NEAR (facing (), 0.0f, 1e-2f);
  const Vec3 at = position_value (player.position ());
  MOPPE_CHECK_NEAR (at[0], 20.0f, 1e-2f);
  MOPPE_CHECK_NEAR (at[1], 7.0f, 1e-2f);
  MOPPE_CHECK_NEAR (at[2], 10.0f, 1e-2f);
}

MOPPE_TEST (a_shot_with_a_height_to_keep_follows_the_ground) {
  std::string error;
  const std::optional<OpeningReel> reel =
    parse ("shot road eye 0 500 0 heading 90 pitch 0 fov 60 hold 4 "
           "push 40 above 2 sway 0\n",
           error);
  MOPPE_CHECK (reel.has_value ());
  OpeningShot shot = reel->shots[0];
  MOPPE_CHECK (shot.above && *shot.above == 2.0f * u::m);
  // Up a rise and down the other side.
  shot.track = { 100.0f * u::m, 110.0f * u::m, 104.0f * u::m };
  OpeningPlayer player;
  player.start ({ shot });
  const auto height = [&] { return position_value (player.position ())[1]; };
  MOPPE_CHECK_NEAR (height (), 102.0f, 1e-3f);
  player.tick (1.0f * u::s);
  MOPPE_CHECK_NEAR (height (), 107.0f, 1e-2f);
  player.tick (1.0f * u::s);
  MOPPE_CHECK_NEAR (height (), 112.0f, 1e-2f);
  MOPPE_CHECK_NEAR (position_value (player.position ())[0], 20.0f, 1e-2f);
}
