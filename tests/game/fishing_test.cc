#include <moppe/game/fishing.hh>

#include <cmath>

#include <tests/test.hh>

using namespace moppe;
using namespace moppe::game;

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
