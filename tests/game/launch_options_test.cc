#include <moppe/environment.hh>
#include <moppe/game/land.hh>
#include <moppe/game/launch_options.hh>
#include <moppe/game/seed_memory.hh>
#include <moppe/platform/sdl/window_state.hh>

#include <tests/test.hh>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

using namespace moppe;

namespace {
  // The parser reads argv; a test spells its command line as strings and
  // lends their storage for the call.
  bool parse (std::vector<std::string> arguments,
              game::LaunchOptions& options,
              std::string& error) {
    arguments.insert (arguments.begin (), "moppe");
    std::vector<char*> argv;
    for (std::string& argument : arguments)
      argv.push_back (argument.data ());
    return game::parse_launch_options (
      static_cast<int> (argv.size ()), argv.data (), options, error);
  }

  game::LaunchOptions parsed (std::vector<std::string> arguments) {
    game::LaunchOptions options;
    std::string error;
    MOPPE_CHECK (parse (std::move (arguments), options, error));
    return options;
  }
}

MOPPE_TEST (first_launch_prefers_only_the_packaged_recipe) {
  constexpr int fresh = 8102;
  const auto options = parsed ({});
  const auto profile = options.generation_profile;
  const auto& world = options.world;
  MOPPE_CHECK (options.seed < 0);
  MOPPE_CHECK (extent_value (world.map_size)[0] == 80000.0f);
  MOPPE_CHECK (world.resolution == 4096);

  // The host may have its own assets. Never touch the player's cache.
  struct Assets {
    std::filesystem::path root;
    std::optional<std::string> previous;
    ~Assets () {
      set_environment ("MOPPE_ASSETS", previous ? previous->c_str () : nullptr);
      std::error_code error;
      std::filesystem::remove_all (root, error);
    }
  };
  const auto stamp = std::chrono::steady_clock::now ().time_since_epoch ();
  Assets assets {
    std::filesystem::temp_directory_path () /
      ("moppe-land-" + std::to_string (stamp.count ())),
    {},
  };
  if (const char* base = environment ("MOPPE_ASSETS"))
    assets.previous = base;
  std::filesystem::create_directories (assets.root / "worlds");
  set_environment ("MOPPE_ASSETS", assets.root.string ().c_str ());
  const auto file = game::land_file_name (
    game::make_launch_recipe (parsed ({ "--seed", "123" })));
  std::ofstream (assets.root / "worlds" / file) << "marker";

  MOPPE_CHECK (game::select_launch_seed (world, profile, -1, fresh) == 123);
  MOPPE_CHECK (game::select_launch_seed (world, profile, 0, fresh) == 0);
  MOPPE_CHECK (game::select_launch_seed (world, profile, 722, fresh) == 722);
  auto other = world;
  other.water_level += 1.f * u::m;
  MOPPE_CHECK (game::select_launch_seed (other, profile, -1, fresh) == fresh);
  const auto small = parsed ({ "--world-size", "12" });
  MOPPE_CHECK (game::select_launch_seed (small.world, profile, -1, fresh) ==
               fresh);
}

MOPPE_TEST (cinematic_adds_light_to_the_high_preset) {
  using Light = render::IndirectLight;
  const char* override = moppe::environment ("MOPPE_GI");
  const std::string saved = override ? override : "";
  const bool had_override = override != nullptr;
  moppe::set_environment ("MOPPE_GI", nullptr);
  MOPPE_CHECK (parsed ({}).config.indirect == Light::off);
  const auto shot = parsed ({ "--graphics-quality", "cinematic" });
  MOPPE_CHECK (shot.graphics.terrain_shadows && shot.graphics.undergrowth);
  MOPPE_CHECK (shot.config.indirect == Light::trace);
  game::LaunchOptions desktop;
  const auto scale = desktop.graphics.render_scale_override;
  desktop.enable_cinematic_lighting ();
  std::string error;
  MOPPE_CHECK (parse ({}, desktop, error));
  MOPPE_CHECK (desktop.config.indirect == shot.config.indirect);
  MOPPE_CHECK (desktop.graphics.rock_view == shot.graphics.rock_view);
  MOPPE_CHECK (desktop.graphics.render_scale_override == scale);
  MOPPE_CHECK (parse ({ "--graphics-quality", "deck" }, desktop, error));
  MOPPE_CHECK (desktop.config.indirect == Light::off);
  MOPPE_CHECK (
    parsed ({ "--graphics-quality", "cinematic", "--graphics-quality", "high" })
      .config.indirect == Light::off);
  moppe::set_environment ("MOPPE_GI", "trace");
  MOPPE_CHECK (parsed ({ "--graphics-quality", "low" }).config.indirect ==
               Light::terrain);
  moppe::set_environment ("MOPPE_GI", "screen");
  MOPPE_CHECK (parsed ({ "--graphics-quality", "cinematic" }).config.indirect ==
               Light::screen);
  moppe::set_environment ("MOPPE_GI", had_override ? saved.c_str () : nullptr);
}

MOPPE_TEST (cinematic_brings_the_contact_and_relief_fields_together) {
  using Stone = render::RockView;
  using Feet = render::ContactView;
  struct Restore {
    const char* key;
    std::optional<std::string> saved;
    explicit Restore (const char* name) : key (name) {
      if (const char* value = environment (key))
        saved = value;
      set_environment (key, nullptr);
    }
    ~Restore () {
      set_environment (key, saved ? saved->c_str () : nullptr);
    }
  } contact ("MOPPE_CONTACT"), rock ("MOPPE_ROCK"), gi ("MOPPE_GI");

  const auto ordinary = parsed ({}).graphics;
  MOPPE_CHECK (ordinary.rock_view == Stone::pbr &&
               ordinary.contact_view == Feet::material);
  const auto high = parsed (
    { "--graphics-quality", "cinematic", "--graphics-quality", "high" });
  MOPPE_CHECK (high.graphics.rock_view == Stone::pbr &&
               high.graphics.contact_view == Feet::material);
  MOPPE_CHECK (high.config.indirect == render::IndirectLight::off);
  for (const char* name : { "deck", "low", "balanced" }) {
    const auto preset =
      parsed ({ "--graphics-quality", "cinematic", "--graphics-quality", name })
        .graphics;
    MOPPE_CHECK (preset.rock_view == Stone::off &&
                 preset.contact_view == Feet::off);
  }

  const auto cinema = [] {
    return parsed ({ "--graphics-quality", "cinematic" }).graphics;
  };
  auto shot = cinema ();
  MOPPE_CHECK (shot.rock_view == Stone::relief &&
               shot.contact_view == Feet::material);
  set_environment ("MOPPE_GI", "off");
  set_environment ("MOPPE_CONTACT", "field");
  shot = cinema ();
  MOPPE_CHECK (shot.rock_view == Stone::relief &&
               shot.contact_view == Feet::field);
  set_environment ("MOPPE_ROCK", "flat");
  set_environment ("MOPPE_CONTACT", "soil");
  shot = parsed ({}).graphics;
  MOPPE_CHECK (shot.rock_view == Stone::flat &&
               shot.contact_view == Feet::material);
  set_environment ("MOPPE_ROCK", "pbr");
  MOPPE_CHECK (cinema ().rock_view == Stone::pbr);
  set_environment ("MOPPE_ROCK", "field");
  MOPPE_CHECK (cinema ().rock_view == Stone::field);
  set_environment ("MOPPE_ROCK", "off");
  set_environment ("MOPPE_CONTACT", "off");
  shot = cinema ();
  MOPPE_CHECK (shot.rock_view == Stone::off && shot.contact_view == Feet::off);
  set_environment ("MOPPE_ROCK", "");
  set_environment ("MOPPE_CONTACT", "");
  shot = cinema ();
  MOPPE_CHECK (shot.rock_view == Stone::relief &&
               shot.contact_view == Feet::material);
}

MOPPE_TEST (launch_defaults_to_an_activated_play_window) {
  const game::LaunchOptions options = parsed ({});
  MOPPE_CHECK (options.generation_profile ==
               terrain::TerrainGenerationProfile::Play);
  MOPPE_CHECK (options.config.activate);
  MOPPE_CHECK (options.config.fullscreen);
  MOPPE_CHECK (!parsed ({ "--windowed" }).config.fullscreen);
  MOPPE_CHECK (!options.config.capture_frames);
  MOPPE_CHECK (!options.record_key);
  MOPPE_CHECK (parsed ({ "--record-key" }).record_key);
  moppe::set_environment ("MOPPE_RECORD_KEY", "1");
  MOPPE_CHECK (parsed ({}).record_key);
  moppe::set_environment ("MOPPE_RECORD_KEY", "0");
  MOPPE_CHECK (!parsed ({}).record_key);
  moppe::set_environment ("MOPPE_RECORD_KEY", nullptr);
  MOPPE_CHECK_NEAR (
    options.graphics.render_scale_override.numerical_value_in (one),
    0.5f,
    0.0f);
  MOPPE_CHECK (options.graphics.motion_blur);
  MOPPE_CHECK (options.screenshot_path.empty ());
  // Unresolved: main recalls the last played seed for an ordinary launch.
  MOPPE_CHECK (options.seed < 0);
}

MOPPE_TEST (launch_help_lists_every_supported_option_and_short_alias) {
  game::LaunchOptions options;
  std::string error;
  MOPPE_CHECK (parse ({ "-h" }, options, error));
  MOPPE_CHECK (options.show_help);

  const std::string help = game::launch_options_help ("/tmp/moppe");
  MOPPE_CHECK (help.starts_with ("Usage: moppe [options]"));
  for (const char* option : {
         "--help",
         "--fullscreen",
         "--windowed",
         "--graphics-quality",
         "--render-scale",
         "--world-size",
         "--terrain-resolution",
         "--screenshot",
         "--window-size",
         "--inactive",
         "--record-key",
         "--seed",
         "--multiplayer",
         "--join",
       })
    MOPPE_CHECK (help.find (option) != std::string::npos);
  MOPPE_CHECK (help.find ("-h, --help") != std::string::npos);
}

MOPPE_TEST (launch_multiplayer_pins_the_shared_world) {
  MOPPE_CHECK (!parsed ({}).multiplayer);
  const game::LaunchOptions lan = parsed ({ "--multiplayer" });
  MOPPE_CHECK (lan.multiplayer && lan.multiplayer->empty ());
  MOPPE_CHECK (lan.seed == 123);
  const game::LaunchOptions room = parsed ({ "--join", "room:birch-42" });
  MOPPE_CHECK (room.multiplayer && *room.multiplayer == "room:birch-42");
  MOPPE_CHECK (room.seed == 123);

  moppe::set_environment ("MOPPE_MULTIPLAYER", "1");
  const game::LaunchOptions found = parsed ({});
  MOPPE_CHECK (found.multiplayer && found.multiplayer->empty ());
  MOPPE_CHECK (found.seed == 123);
  const game::LaunchOptions cli_join =
    parsed ({ "--join", "ws://relay.example/room/pine" });
  MOPPE_CHECK (cli_join.multiplayer &&
               *cli_join.multiplayer == "ws://relay.example/room/pine");
  moppe::set_environment ("MOPPE_MULTIPLAYER", "chapel:27961");
  const game::LaunchOptions named = parsed ({});
  MOPPE_CHECK (named.multiplayer && *named.multiplayer == "chapel:27961");
  const game::LaunchOptions cli_lan = parsed ({ "--multiplayer" });
  MOPPE_CHECK (cli_lan.multiplayer && cli_lan.multiplayer->empty ());
  MOPPE_CHECK (parsed ({ "--seed", "7" }).seed == 7);
  moppe::set_environment ("MOPPE_MULTIPLAYER", nullptr);
}

MOPPE_TEST (launch_quality_flags_select_settings) {
  for (const char* preset : { "low", "deck", "balanced", "high", "cinematic" })
    MOPPE_CHECK (parsed ({ "--graphics-quality", preset }).graphics.ocean);
  MOPPE_CHECK (!parsed ({ "--graphics-quality", "low" }).graphics.bloom);
  MOPPE_CHECK (parsed ({ "--graphics-quality", "high" }).graphics.bloom);
  const game::LaunchOptions high = parsed ({ "--graphics-quality", "high" });
  MOPPE_CHECK_NEAR (
    high.graphics.render_scale_override.numerical_value_in (one), 0.0f, 0.0f);
  MOPPE_CHECK (high.graphics.motion_blur);
  const game::LaunchOptions scales = parsed ({ "--render-scale", "0.375" });
  MOPPE_CHECK_NEAR (
    scales.graphics.render_scale_override.numerical_value_in (one),
    0.375f,
    0.0f);
  // Play sheds resolution to hold 60 frames a second, unless a scale is
  // asked for outright.
  MOPPE_CHECK_NEAR (
    parsed ({}).graphics.target_frame_rate.numerical_value_in (u::Hz),
    60.0f,
    0.0f);
  MOPPE_CHECK_NEAR (
    scales.graphics.target_frame_rate.numerical_value_in (u::Hz), 0.0f, 0.0f);
}

MOPPE_TEST (deck_preserves_scene_detail_and_paces_live_play) {
  const auto deck = parsed ({ "--graphics-quality", "deck" });
  MOPPE_CHECK (deck.config.frame_limit == 30.f * u::Hz);
  MOPPE_CHECK (deck.graphics.target_frame_rate == deck.config.frame_limit);
  MOPPE_CHECK (deck.graphics.render_scale_override == 0.f * scale_factor[one]);
  MOPPE_CHECK (deck.graphics.minimum_scene_share == 0.6875f * proportion[one]);
  MOPPE_CHECK (deck.graphics.vegetation_detail < 1.f * scale_factor[one]);
  MOPPE_CHECK (deck.graphics.undergrowth && deck.graphics.terrain_shadows);
  MOPPE_CHECK (!deck.graphics.motion_blur && !deck.graphics.depth_of_field);

  const auto high =
    parsed ({ "--graphics-quality", "deck", "--graphics-quality", "high" });
  MOPPE_CHECK (high.config.frame_limit == 0.f * u::Hz);
  MOPPE_CHECK (high.graphics.target_frame_rate == 60.f * u::Hz);
  MOPPE_CHECK (high.graphics.vegetation_detail == 1.f * scale_factor[one]);
  const auto fixed =
    parsed ({ "--graphics-quality", "deck", "--render-scale", "0.5" });
  MOPPE_CHECK (fixed.graphics.target_frame_rate == 0.f * u::Hz);
}

MOPPE_TEST (launch_rejects_malformed_command_lines) {
  // A rejected command line leaves its options half-written, so each case
  // starts from a fresh launch rather than the wreckage of the last.
  const auto rejects = [] (std::vector<std::string> arguments) {
    game::LaunchOptions options;
    std::string error;
    return !parse (std::move (arguments), options, error) && !error.empty ();
  };
  MOPPE_CHECK (rejects ({ "--graphics-quality" }));
  MOPPE_CHECK (rejects ({ "--graphics-quality", "medium" }));
  MOPPE_CHECK (rejects ({ "--render-scale", "1.1" }));
  MOPPE_CHECK (rejects ({ "--world-size", "200" }));
  MOPPE_CHECK (rejects ({ "--terrain-resolution", "1024.5" }));
  MOPPE_CHECK (rejects ({ "--terrain-resolution", "64" }));
  MOPPE_CHECK (rejects ({ "--screenshot" }));
  MOPPE_CHECK (rejects ({ "--seed" }));
  MOPPE_CHECK (rejects ({ "--seed", "banana" }));
  MOPPE_CHECK (rejects ({ "--seed", "-1" }));
  MOPPE_CHECK (rejects ({ "--seed", "12.5" }));
  MOPPE_CHECK (rejects ({ "--window-size", "1280x" }));
  MOPPE_CHECK (rejects ({ "--window-size", "1280x720extra" }));
  MOPPE_CHECK (rejects ({ "--window-size", "32x720" }));
  MOPPE_CHECK (rejects ({ "--window-size", "99999x720" }));
  MOPPE_CHECK (rejects ({ "--join" }));
  MOPPE_CHECK (rejects ({ "--join", "" }));
  // An unrecognized argument is not an error; it is simply not a setting.
  MOPPE_CHECK (!rejects ({ "--not-a-flag" }));
}

MOPPE_TEST (launch_captures_pin_a_seed_and_stay_out_of_the_way) {
  const game::LaunchOptions shot = parsed ({ "--screenshot", "/tmp/shot.png" });
  MOPPE_CHECK (shot.screenshot_path == "/tmp/shot.png");
  MOPPE_CHECK (!shot.config.fullscreen);
  MOPPE_CHECK (shot.config.capture_frames);
  MOPPE_CHECK (!shot.config.activate);
  MOPPE_CHECK (shot.seed == 123);

  // An explicit seed still wins over the capture default.
  MOPPE_CHECK (
    parsed ({ "--screenshot", "/tmp/shot.png", "--seed", "7" }).seed == 7);
}

MOPPE_TEST (launch_resolutions_follow_the_generation_they_serve) {
  MOPPE_CHECK (parsed ({}).world.resolution == 4096);
  const auto defaults = parsed ({}).world;
  MOPPE_CHECK (extent_value (defaults.map_size)[0] == 80000);
  MOPPE_CHECK (extent_value (defaults.map_size)[2] == 80000);
  MOPPE_CHECK (defaults.fog_scale ==
               parsed ({ "--world-size", "80" }).world.fog_scale);
  MOPPE_CHECK (parsed ({ "--terrain-resolution", "1024" }).world.resolution ==
               1024);
  // A wider world is spread over the same samples unless more are asked
  // for.
  const game::LaunchOptions wide = parsed ({ "--world-size", "10" });
  MOPPE_CHECK (extent_value (wide.world.map_size)[0] == 10000.0f);
  const game::LaunchOptions very_wide = parsed ({ "--world-size", "40" });
  MOPPE_CHECK (extent_value (very_wide.world.map_size)[0] == 40000.0f);
  MOPPE_CHECK (very_wide.world.fog_scale < wide.world.fog_scale);
  MOPPE_CHECK (extent_value (wide.world.map_size)[1] ==
               extent_value (parsed ({}).world.map_size)[1]);
  MOPPE_CHECK (wide.world.resolution == parsed ({}).world.resolution);
  MOPPE_CHECK (parsed ({ "--world-size", "10", "--terrain-resolution", "4096" })
                 .world.resolution == 4096);
}

MOPPE_TEST (launch_recipe_carries_the_resolved_seed_and_profile) {
  game::LaunchOptions options = parsed ({ "--world-size", "10" });
  options.seed = 4321;
  const terrain::WorldRecipe recipe = game::make_launch_recipe (options);
  MOPPE_CHECK (recipe.seed ().value == 4321u);
  MOPPE_CHECK (recipe.generation_profile () == options.generation_profile);
  MOPPE_CHECK (recipe.resolution () == options.world.resolution);
  MOPPE_CHECK (extent_value (recipe.extent ())[0] == 10000.0f);
}

MOPPE_TEST (window_state_round_trips_and_respects_cli_overrides) {
  using moppe::platform::sdl::format_window_state;
  using moppe::platform::sdl::parse_window_state;
  using moppe::platform::sdl::resolve_window_state;
  using moppe::platform::sdl::WindowState;

  const WindowState saved {
    .fullscreen = false,
    .width = 1332,
    .height = 1000,
    .x = 628,
    .y = 80,
  };
  const auto reparsed = parse_window_state (format_window_state (saved));
  MOPPE_CHECK (reparsed && *reparsed == saved);
  MOPPE_CHECK (!parse_window_state (""));
  MOPPE_CHECK (!parse_window_state ("x 10\ny 20\n"));

  // Normal desktop launch restores saved mode, size, and position.
  game::LaunchOptions normal = parsed ({});
  normal.config.remember_window = true;
  MOPPE_CHECK (resolve_window_state (normal.config, saved) == saved);

  // Explicit --fullscreen overrides saved mode while keeping saved bounds.
  game::LaunchOptions forced_full = parsed ({ "--fullscreen" });
  forced_full.config.remember_window = true;
  const WindowState full_resolved =
    resolve_window_state (forced_full.config, saved);
  MOPPE_CHECK (full_resolved.fullscreen);
  MOPPE_CHECK (full_resolved.width == 1332 && full_resolved.height == 1000);
  MOPPE_CHECK (full_resolved.x == 628 && full_resolved.y == 80);

  // Explicit --window-size overrides saved bounds and mode.
  game::LaunchOptions sized = parsed ({ "--window-size", "960x540" });
  sized.config.remember_window = true;
  const WindowState sized_resolved = resolve_window_state (sized.config, saved);
  MOPPE_CHECK (!sized_resolved.fullscreen);
  MOPPE_CHECK (sized_resolved.width == 960 && sized_resolved.height == 540);
  MOPPE_CHECK (!sized_resolved.x && !sized_resolved.y);

  // Captures never apply saved preferences.
  game::LaunchOptions capture = parsed ({ "--screenshot", "/tmp/shot.png" });
  capture.config.remember_window = false;
  const WindowState cap_resolved = resolve_window_state (capture.config, saved);
  MOPPE_CHECK (!cap_resolved.fullscreen);
  MOPPE_CHECK (cap_resolved.width == 1280 && cap_resolved.height == 800);
}
