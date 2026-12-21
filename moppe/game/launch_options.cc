#include <moppe/game/launch_options.hh>

#include <moppe/environment.hh>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <iterator>
#include <limits>
#include <sstream>
#include <string_view>
#include <vector>

namespace moppe::game {
  namespace {
    // A capture keeps its own window, since an automated run should never
    // take over the display it was started from.
    void capture_to (LaunchOptions& options, const char* path) {
      options.screenshot_path = path;
      options.config.fullscreen = false;
    }

    bool unknown (const char* what, const char* value, std::string& error) {
      error = std::string ("unknown ") + what + ": " + value;
      return false;
    }

    // A number on the command line, read in the unit of `Q`.
    template <class Q>
    bool parse_quantity_option (const char* value,
                                const char* option,
                                Q minimum,
                                Q maximum,
                                Q& result,
                                std::string& error) {
      char* end = nullptr;
      errno = 0;
      const Q parsed = std::strtof (value, &end) * Q::reference;
      if (errno || end == value || *end != '\0' ||
          !std::isfinite (parsed.numerical_value_in (Q::unit)) ||
          parsed < minimum || parsed > maximum) {
        std::ostringstream message;
        message << option << " must be between "
                << minimum.numerical_value_in (Q::unit) << " and "
                << maximum.numerical_value_in (Q::unit);
        error = message.str ();
        return false;
      }
      result = parsed;
      return true;
    }

    bool parse_scale (const char* value,
                      const char* option,
                      scale_factor_t& result,
                      std::string& error) {
      return parse_quantity_option (value,
                                    option,
                                    0.25f * scale_factor[one],
                                    1.0f * scale_factor[one],
                                    result,
                                    error);
    }

    bool parse_seed (const char* value, int& result, std::string& error) {
      char* end = nullptr;
      errno = 0;
      const long parsed = std::strtol (value, &end, 10);
      if (errno || end == value || *end != '\0' || parsed < 0 ||
          parsed > std::numeric_limits<int>::max ()) {
        error = "--seed must be a non-negative integer";
        return false;
      }
      result = static_cast<int> (parsed);
      return true;
    }

    bool parse_terrain_resolution (const char* value,
                                   int& result,
                                   std::string& error) {
      char* end = nullptr;
      errno = 0;
      const long parsed = std::strtol (value, &end, 10);
      if (errno || end == value || *end != '\0' || parsed < 128 ||
          parsed > 4096) {
        error = "--terrain-resolution must be an integer from 128 to 4096";
        return false;
      }
      result = static_cast<int> (parsed);
      return true;
    }

    // One recognized flag: how many values it consumes, what to say when they
    // are missing, and what it means for the launch.  Keeping the arity beside
    // the handler is what lets the parse loop bounds-check every flag once
    // rather than every handler repeating the same test.
    struct Flag {
      std::string_view name;
      std::string_view alias;
      int arity;
      const char* expects;
      const char* description;
      bool (*apply) (LaunchOptions&, const char* const*, std::string&);
    };

    constexpr Flag flags[] = {
      { "--help",
        "-h",
        0,
        "",
        "Show this help and exit.",
        [] (LaunchOptions& options, const char* const*, std::string&) {
          options.show_help = true;
          return true;
        } },
      { "--fullscreen",
        "",
        0,
        "",
        "Present in a fullscreen Space (the default).",
        [] (LaunchOptions& options, const char* const*, std::string&) {
          options.config.fullscreen = true;
          options.config.explicit_fullscreen = true;
          return true;
        } },
      { "--windowed",
        "",
        0,
        "",
        "Present in a resizable window.",
        [] (LaunchOptions& options, const char* const*, std::string&) {
          options.config.fullscreen = false;
          options.config.explicit_fullscreen = true;
          return true;
        } },
      { "--graphics-quality",
        "",
        1,
        "<low|balanced|high|cinematic|deck>",
        "Cinematic adds reflected light, local shadows and stone relief.",
        [] (LaunchOptions& options,
            const char* const* values,
            std::string& error) {
          const std::string_view quality = values[0];
          if (quality == "deck")
            options.graphics = deck_graphics_settings ();
          else if (quality == "low")
            options.graphics = low_graphics_settings ();
          else if (quality == "balanced")
            options.graphics = balanced_graphics_settings ();
          else if (quality == "high" || quality == "cinematic")
            options.graphics = high_graphics_settings ();
          else
            return unknown ("graphics quality", values[0], error);
          if (quality == "cinematic") {
            options.graphics.rock_view = render::RockView::relief;
            options.graphics.contact_view = render::ContactView::material;
          }
          options.config.frame_limit = quality == "deck"
                                         ? options.graphics.target_frame_rate
                                         : 0.f * u::Hz;
          options.config.indirect = quality == "cinematic"
                                      ? render::IndirectLight::trace
                                      : render::IndirectLight::off;
          return true;
        } },
      { "--render-scale",
        "",
        1,
        "<0.25..1>",
        "Set 3D scene dimensions relative to the drawable.",
        [] (LaunchOptions& options,
            const char* const* values,
            std::string& error) {
          // An explicit scale is held, whatever the frame rate.
          options.graphics.target_frame_rate = 0.0f * u::Hz;
          scale_factor_t scale {};
          if (!parse_scale (values[0], "--render-scale", scale, error))
            return false;
          options.graphics.render_scale_override = scale;
          return true;
        } },
      { "--world-size",
        "",
        1,
        "<KM>",
        "Make the world this many kilometres across (desktop default 80, "
        "range 2.5 to 160).",
        [] (LaunchOptions& options,
            const char* const* values,
            std::string& error) {
          quantity<si::kilo<si::metre>, float> across {};
          if (!parse_quantity_option (values[0],
                                      "--world-size",
                                      2.5f * u::km,
                                      160.0f * u::km,
                                      across,
                                      error))
            return false;
          options.world_size =
            across.numerical_value_in (u::km) * 1000.0f * u::m;
          return true;
        } },
      { "--terrain-resolution",
        "",
        1,
        "<SAMPLES>",
        "Override terrain samples per side for a resolution experiment.",
        [] (LaunchOptions& options,
            const char* const* values,
            std::string& error) {
          int resolution = 0;
          if (!parse_terrain_resolution (values[0], resolution, error))
            return false;
          options.terrain_resolution = resolution;
          return true;
        } },
      { "--screenshot",
        "",
        1,
        "<PNG>",
        "Capture one gameplay PNG and exit.",
        [] (LaunchOptions& options, const char* const* values, std::string&) {
          capture_to (options, values[0]);
          return true;
        } },
      { "--window-size",
        "",
        1,
        "<WIDTHxHEIGHT>",
        "Set the windowed logical size.",
        [] (LaunchOptions& options,
            const char* const* values,
            std::string& error) {
          int width = 0;
          int height = 0;
          char separator = 0;
          std::istringstream text (values[0]);
          text >> width >> separator >> height;
          if (!text || !text.eof () || (separator != 'x' && separator != 'X') ||
              width < 64 || height < 64 || width > 16384 || height > 16384)
            return unknown ("window size", values[0], error);
          options.config.width = width;
          options.config.height = height;
          options.config.fullscreen = false;
          options.config.explicit_fullscreen = true;
          options.config.explicit_size = true;
          return true;
        } },
      // Profiling a large window should not pull focus away from whatever
      // the developer is reading while it runs.
      { "--inactive",
        "",
        0,
        "",
        "Keep the window behind the active application.",
        [] (LaunchOptions& options, const char* const*, std::string&) {
          options.stay_inactive = true;
          return true;
        } },
      { "--record-key",
        "",
        0,
        "",
        "Allow V to start and stop in-game video recording.",
        [] (LaunchOptions& options, const char* const*, std::string&) {
          options.record_key = true;
          return true;
        } },
      { "--seed",
        "",
        1,
        "<INTEGER>",
        "Select a deterministic world seed.",
        [] (LaunchOptions& options,
            const char* const* values,
            std::string& error) {
          int seed = 0;
          if (!parse_seed (values[0], seed, error))
            return false;
          options.seed = seed;
          return true;
        } },
      { "--multiplayer",
        "",
        0,
        "",
        "Discover and play with others on the local network.",
        [] (LaunchOptions& options, const char* const*, std::string&) {
          options.multiplayer = std::string ();
          return true;
        } },
      { "--join",
        "",
        1,
        "<ADDRESS>",
        "Join multiplayer at host[:port], ws[s]://url, or room:<name>.",
        [] (LaunchOptions& options,
            const char* const* values,
            std::string& error) {
          if (!values[0] || !*values[0]) {
            error = "--join requires a non-empty address";
            return false;
          }
          options.multiplayer = std::string (values[0]);
          return true;
        } },
    };

    const Flag* find_flag (std::string_view name) {
      for (const Flag& flag : flags)
        if (flag.name == name || (!flag.alias.empty () && flag.alias == name))
          return &flag;
      return nullptr;
    }

    // What the flags imply once they have all been seen.  Resolving these
    // once here is what keeps every later reader of a launch from re-deriving
    // them, and it is why the order flags arrive in does not matter.
    bool resolve_launch_settings (LaunchOptions& options, std::string& error) {
      if (options.generation_profile ==
            terrain::TerrainGenerationProfile::Smoke ||
          options.generation_profile == terrain::TerrainGenerationProfile::Fast)
        options.world.resolution = 1024;
      if (options.world_size) {
        // More country over the same samples, so a wider world costs no
        // more grid memory. --terrain-resolution sets its independent grain.
        const meters_t across = *options.world_size;
        const meters_t height = extent_value (options.world.map_size)[1] * u::m;
        options.world.map_size = spatial_extent_in_metres (Vec3 (
          meters_value (across), meters_value (height), meters_value (across)));
        if (across > 10000.0f * u::m) {
          const scale_factor_t ratio =
            quantity_cast<scale_factor> ((10000.0f * u::m) / across);
          options.world.fog_scale =
            0.0004f * std::pow (ratio.numerical_value_in (one), 0.81f) / u::m;
        }
      }
      if (const char* fog = moppe::environment ("MOPPE_FOG_SCALE");
          fog && *fog) {
        char* end = nullptr;
        const attenuation_t parsed = std::strtof (fog, &end) / u::m;
        if (end != fog && *end == '\0' &&
            std::isfinite (attenuation_value (parsed)) && parsed >= 0.0f / u::m)
          options.world.fog_scale = parsed;
      }
      if (options.terrain_resolution)
        options.world.resolution = *options.terrain_resolution;
      // Resolve both before streaming starts. A detached camera needs
      // the same roots for the very first frame as for every other one.
      if (const char* value = moppe::environment ("MOPPE_CONTACT")) {
        using View = render::ContactView;
        const std::string_view mode (value);
        auto& contacts = options.graphics.contact_view;
        if (mode == "off")
          contacts = View::off;
        else if (mode == "soil")
          contacts = View::material;
        else if (mode == "field")
          contacts = View::field;
      }
      if (const char* value = moppe::environment ("MOPPE_ROCK")) {
        using View = render::RockView;
        const std::string_view mode (value);
        auto& rock = options.graphics.rock_view;
        if (mode == "off")
          rock = View::off;
        else if (mode == "pbr")
          rock = View::pbr;
        else if (mode == "relief")
          rock = View::relief;
        else if (mode == "field")
          rock = View::field;
        else if (mode == "flat")
          rock = View::flat;
      }
      // The diagnostic switch can also choose a particular fallback.
      // Mesh tracing reuses the shadow-caster stream. A low preset never
      // creates that stream, so avoid building unused proxies for it.
      using Light = render::IndirectLight;
      auto& light = options.config.indirect;
      if (const char* gi = moppe::environment ("MOPPE_GI")) {
        const std::string_view mode (gi);
        if (mode == "off")
          light = Light::off;
        if (mode == "screen")
          light = Light::screen;
        if (mode == "terrain")
          light = Light::terrain;
        if (mode == "trace")
          light = Light::trace;
      }
      if (!options.graphics.terrain_shadows && light == Light::trace)
        light = Light::terrain;

      options.config.capture_frames = !options.screenshot_path.empty ();
      // A capture keeps its own window (capture_to), as do those asked
      // for by the environment alone.
      if (options.config.capture_frames)
        options.config.fullscreen = false;
      // An automated run stays behind whatever the developer is looking at.
      options.config.activate =
        !options.config.capture_frames && !options.stay_inactive;
      // A capture pins its own seed so repeated runs compare like with like.
      if (options.config.capture_frames && options.seed < 0)
        options.seed = 123;
      // MOPPE_MULTIPLAYER=1 finds a companion on the local network; any
      // other value is their address.
      if (const char* companion = moppe::environment ("MOPPE_MULTIPLAYER");
          companion && !options.multiplayer) {
        const std::string_view value (companion);
        options.multiplayer =
          value == "1" ? std::string () : std::string (value);
      }
      // Two players must stand in the same world, so neither launch may
      // fall back on whichever seed its own machine last remembered.
      if (options.multiplayer && options.seed < 0)
        options.seed = 123;
      if (const char* record_key = moppe::environment ("MOPPE_RECORD_KEY");
          record_key && *record_key && *record_key != '0')
        options.record_key = true;
      return true;
    }
  }

  std::string launch_options_help (std::string_view program_name) {
    const std::size_t separator = program_name.find_last_of ("/\\");
    if (separator != std::string_view::npos)
      program_name.remove_prefix (separator + 1);

    std::vector<std::string> syntax;
    syntax.reserve (std::size (flags));
    std::size_t width = 0;
    for (const Flag& flag : flags) {
      std::string line;
      if (!flag.alias.empty ())
        line = std::string (flag.alias) + ", ";
      line += flag.name;
      if (flag.arity > 0)
        line += " " + std::string (flag.expects);
      width = std::max (width, line.size ());
      syntax.push_back (std::move (line));
    }

    std::ostringstream output;
    output << "Usage: " << program_name << " [options]\n\nOptions:\n";
    for (std::size_t index = 0; index < std::size (flags); ++index)
      output << "  " << std::left << std::setw (static_cast<int> (width + 2))
             << syntax[index] << flags[index].description << '\n';
    return output.str ();
  }

  bool parse_launch_options (int argc,
                             char** argv,
                             LaunchOptions& options,
                             std::string& error) {
    for (int i = 1; i < argc; ++i) {
      const Flag* flag = find_flag (argv[i]);
      if (flag && flag->name == "--help") {
        options.show_help = true;
        return true;
      }
    }

    // Presets are a baseline, while every other graphics flag is an explicit
    // override. Resolve all presets first so spelling --graphics-quality at
    // the end of a command cannot erase an earlier --render-scale or feature
    // selection. If more than one preset is present, the last still wins.
    for (int i = 1; i < argc; ++i) {
      const Flag* flag = find_flag (argv[i]);
      if (!flag)
        continue;
      if (i + flag->arity >= argc) {
        error = std::string (argv[i]) + " requires " + flag->expects;
        return false;
      }
      if (flag->name == "--graphics-quality" &&
          !flag->apply (options, argv + i + 1, error))
        return false;
      i += flag->arity;
    }

    for (int i = 1; i < argc; ++i) {
      // An unrecognized argument is not an error: hosts append their own.
      const Flag* flag = find_flag (argv[i]);
      if (!flag)
        continue;
      if (i + flag->arity >= argc) {
        error = std::string (argv[i]) + " requires " + flag->expects;
        return false;
      }
      if (flag->name != "--graphics-quality" &&
          !flag->apply (options, argv + i + 1, error))
        return false;
      i += flag->arity;
    }
    return resolve_launch_settings (options, error);
  }

  terrain::WorldRecipe make_launch_recipe (const LaunchOptions& options) {
    const terrain::Seed seed { static_cast<std::uint32_t> (options.seed) };
    return terrain::make_world_recipe (options.world.map_size,
                                       options.world.resolution,
                                       seed,
                                       options.world.water_level,
                                       options.generation_profile);
  }
}
