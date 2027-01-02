// The entry point every Moppe host shares: resolve the command line, settle
// on a seed, and hand the resulting recipe to the application shell.  It is
// deliberately the only file compiled per executable, so a platform's own
// defaults are the one thing that varies here.

#include <moppe/environment.hh>
#include <moppe/game/launch_options.hh>
#include <moppe/game/moppe_game.hh>
#include <moppe/game/seed_memory.hh>
#include <moppe/game/world_loading.hh>
#include <moppe/platform/input.hh>
#include <moppe/platform/platform.hh>
#include <moppe/profile.hh>

#include <exception>
#include <iostream>
#include <memory>
#include <optional>
#include <string>

#if defined(_WIN32) && !defined(MOPPE_DEFAULT_XBOX_WORLD)
#include <SDL3/SDL_messagebox.h>
#endif

#ifdef MOPPE_SPARKLE
extern "C" void game_updates_finish (void);
#endif

#ifdef MOPPE_DEFAULT_XBOX_WORLD
int moppe_main (int argc, char** argv) {
#else
int main (int argc, char** argv) {
#endif
  using namespace moppe;
  MOPPE_PROFILE_THREAD ("Main");
  MOPPE_PROFILE_ZONE ("main");

  game::LaunchOptions options;
#if defined(MOPPE_PHONE_WORLD) || defined(MOPPE_DEFAULT_APPLE_TV_GRAPHICS) ||  \
  defined(MOPPE_DEFAULT_XBOX_WORLD) || defined(__EMSCRIPTEN__)
  options.world_size.reset ();
#else
  options.enable_cinematic_lighting ();
  options.point_controls = true;
  options.config.remember_window = true;
#endif
#ifdef MOPPE_PHONE_WORLD
  // Match the compact browser world even without a bundled cache.
  options.world.resolution = 1024;
  options.seed = 123;
  options.point_controls = true;
  options.graphics = game::low_graphics_settings ();
  // UIKit already limits the drawable to one pixel per point.
  options.graphics.scene_scale = 1.f * scale_factor[one];
  options.graphics.target_frame_rate = 30.f * u::Hz;
#endif
#ifdef MOPPE_DEFAULT_APPLE_TV_GRAPHICS
  options.graphics = game::apple_tv_graphics_settings ();
  // The Apple TV bundle carries this exact evolved landscape. Command-line
  // launch arguments can still replace the seed for development runs.
  options.world.resolution = 1024;
  options.seed = 123;
#endif
#ifdef MOPPE_DEFAULT_XBOX_WORLD
  // A console package without a baked world generates one at first launch,
  // three times slower than an M5; a 1024-sample world keeps that wait
  // to about a minute.
  options.world.resolution = 1024;
  options.seed = 123;
#endif
#ifdef __EMSCRIPTEN__
  // A page makes its world on every visit, in WebAssembly's four gigabytes
  // and with nowhere to keep it: the 1024-sample world, whose land the
  // page carries (docs/web.md), and no finished-world cache.
  options.world.resolution = 1024;
  options.seed = 123;
  options.world_cache.mode = game::WorldCacheMode::Disabled;
  // The page owns fullscreen. Fingers and mice start in the same view.
  options.point_controls = true;
  options.config.fullscreen = false;
#endif
  // A package carrying a host-baked world starts in that world by default;
  // the command line can still ask for another, which is then generated.
#ifdef MOPPE_BUNDLED_WORLD_CACHE
  if (!environment ("MOPPE_BAKED_WORLD")) {
    const auto directory = platform::asset_path (MOPPE_BUNDLED_WORLD_CACHE);
    if (game::read_world_cache_identity (directory))
      set_environment ("MOPPE_BAKED_WORLD", directory.c_str ());
  }
#endif
  if (const std::optional bundled =
        game::read_world_cache_identity (game::bundled_world_cache ())) {
    options.world_size.reset ();
    options.world.map_size = bundled->extent;
    options.terrain_resolution = bundled->resolution;
    options.seed = bundled->seed;
    options.generation_profile = bundled->profile;
  }

  std::string error;
  if (!game::parse_launch_options (argc, argv, options, error)) {
    std::cerr << error << '\n';
    return -1;
  }
  if (options.show_help) {
    std::cout << game::launch_options_help (argc > 0 ? argv[0] : "moppe");
    return 0;
  }
  game::prune_obsolete_terrain_caches ();
  if (options.seed < 0)
    options.seed =
      game::remembered_seed (options.world, options.generation_profile);

  // A desktop package can accelerate the default without selecting it
  // over a player's remembered seed, landscape edits or command line.
  if (const char* output = environment ("MOPPE_BAKE_WORLD");
      output && *output) {
    try {
      game::WorldLoading::bake (
        options.world, game::make_launch_recipe (options), output);
      return 0;
    } catch (const std::exception& e) {
      std::cerr << "World bake failed: " << e.what () << '\n';
      return -1;
    }
  }
  if (!environment ("MOPPE_BAKED_WORLD") && !environment ("MOPPE_MAPCACHE") &&
      !environment ("MOPPE_OROGENY") &&
      platform::has_asset ("worlds/default/topology.bin"))
    set_environment ("MOPPE_BAKED_WORLD",
                     platform::asset_path ("worlds/default").c_str ());

  std::unique_ptr<platform::Game> game =
    game::make_moppe_game (options, game::make_launch_recipe (options));

  try {
    const int status = platform::run (std::move (game), options.config);
#ifdef MOPPE_SPARKLE
    // The game has already saved and closed when the native loop returns.
    game_updates_finish ();
#endif
    return status;
  } catch (const std::exception& e) {
    std::cerr << "\nError: " << e.what () << "\n";
#if defined(_WIN32) && !defined(MOPPE_DEFAULT_XBOX_WORLD)
    if (options.config.activate && !options.config.capture_frames) {
      const std::string message =
        std::string (e.what ()) +
        "\n\nFor graphics errors, select High performance for moppe.exe "
        "in Windows Graphics settings and update the graphics driver. "
        "To reduce graphics load, try:\n\n"
        "moppe.exe --windowed --window-size 1280x720 --graphics-quality low";
      SDL_ShowSimpleMessageBox (
        SDL_MESSAGEBOX_ERROR, "Moppe stopped", message.c_str (), nullptr);
    }
#endif
    return -1;
  }
}
