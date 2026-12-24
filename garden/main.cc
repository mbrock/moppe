#include "launch.hh"
#include "layouts.hh"
#include "print.hh"
#include "projects.hh"
#include "reference.hh"
#include "survey_source.hh"
#include "yard.hh"

#include <moppe/environment.hh>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <iostream>
#include <map>
#include <sstream>

namespace moppe::garden {
  fs::path printing_fonts () {
    return fs::path (platform::asset_path ("fonts/Geomini-Regular.ttf"))
      .parent_path ();
  }

  namespace {
    std::string arguments () {
      return "moppe-garden [--projects DIR]\n"
             "moppe-garden --site DIR --check-project\n"
             "moppe-garden --site DIR --copy-project NEW_DIRECTORY\n"
             "moppe-garden --site DIR --use-survey REVISION\n"
             "moppe-garden --site DIR [--plan FILE] [--date YYYY-MM-DD] "
             "[--time HOURS]\n  [--mode garden|plan|orbit|walk|district|scan] "
             "[--layer terrain|aerial|drone|sun|routes|hose]\n  [--centre EAST "
             "SOUTH] "
             "[--range M] [--focus-height M] [--heading DEG] [--pitch DEG]\n"
             "  [--reference IMAGE] [--probe EAST SOUTH]\n"
             "  [--section EAST_A SOUTH_A EAST_B SOUTH_B]\n"
             "  [--no-hud] [--no-labels] [--hide-trees] [--bare|--leaf] "
             "[--size 1280x800]\n  [--screenshot FILE|--video FILE] "
             "[--frames N] [--fps N] [--audio FILE.wav]\n"
             "  [--avatar gardener|hiker|cecilia|marcel] [--end-time HOURS] "
             "[--turn DEG] [--toast] [--cinematic]\n"
             "  [--audit | --pdf OUTPUT_DIRECTORY]\n";
    }

    Options parse (int argc, char** argv, platform::Config& window) {
      Options result;
      window.indirect = render::IndirectLight::screen;
      bool explicit_mode = false;
      for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto text = [&] () -> std::string {
          if (++i >= argc)
            throw std::invalid_argument ("Missing value for " + arg);
          return argv[i];
        };
        auto number = [&] () {
          auto str = text ();
          std::size_t n;
          float a = std::stof (str, &n);
          if (!std::isfinite (a) || n != str.size ())
            throw std::invalid_argument ("Invalid number for " + arg);
          return a;
        };
        auto time = [&] {
          auto h = number ();
          if (h < 0 || h >= 24)
            throw std::invalid_argument ("Time must be in [0,24)");
          return h * si::hour;
        };
        if (arg == "--site")
          result.directory = text ();
        else if (arg == "--projects")
          result.projects = text ();
        else if (arg == "--plan")
          result.plan = text ();
        else if (arg == "--reference")
          result.reference = text ();
        else if (arg == "--screenshot")
          result.capture = text ();
        else if (arg == "--video")
          result.video = text ();
        else if (arg == "--audio")
          result.audio = text ();
        else if (arg == "--toast")
          result.toast = true;
        else if (arg == "--cinematic") {
          result.cinematic = true;
          window.indirect = render::IndirectLight::trace;
        } else if (arg == "--frames")
          result.frames = std::stoi (text ());
        else if (arg == "--fps")
          result.fps = std::stoi (text ());
        else if (arg == "--size") {
          char sep;
          if (!(std::istringstream (text ()) >> window.width >> sep >>
                window.height) ||
              sep != 'x' || window.width < 640 || window.height < 360)
            throw std::invalid_argument ("Expected a size such as 1280x800");
        } else if (arg == "--mode") {
          const std::map<std::string, Mode> modes {
            { "garden", Mode::garden },     { "orbit", Mode::orbit },
            { "walk", Mode::walk },         { "plan", Mode::plan },
            { "district", Mode::district }, { "scan", Mode::scan }
          };
          explicit_mode = true;
          result.mode = modes.at (text ());
        } else if (arg == "--avatar") {
          auto name = text ();
          if (!name.empty ())
            name.front () =
              std::toupper (static_cast<unsigned char> (name.front ()));
          const auto it = std::ranges::find (looks, name, &WalkerLook::name);
          if (it == looks.end ())
            throw std::invalid_argument ("Unknown avatar " + name);
          result.avatar = it - looks.begin ();
        } else if (arg == "--layer") {
          const std::map<std::string, Layer> layers {
            { "terrain", Layer::terrain }, { "aerial", Layer::aerial },
            { "drone", Layer::drone },     { "sun", Layer::sun },
            { "routes", Layer::routes },   { "hose", Layer::hose }
          };
          result.layer = layers.at (text ());
        } else if (arg == "--date")
          result.date = date_from (text ());
        else if (arg == "--time")
          result.hour = time ();
        else if (arg == "--end-time")
          result.end = time ();
        else if (arg == "--heading")
          result.heading = number () * u::deg;
        else if (arg == "--turn")
          result.turn = number () * u::deg;
        else if (arg == "--pitch")
          result.pitch = number () * u::deg;
        else if (arg == "--range")
          result.range = number () * u::m;
        else if (arg == "--focus-height")
          result.focus_height = number () * u::m;
        else if (arg == "--centre" || arg == "--probe") {
          auto east = number ();
          (arg == "--centre" ? result.centre : result.inspect) =
            plan_position (east, number ());
        } else if (arg == "--section") {
          const auto east = number (), south = number ();
          const auto x = number (), z = number ();
          result.ruler =
            Transect { plan_position (east, south), plan_position (x, z) };
        } else if (arg == "--hide-trees")
          result.hide = true;
        else if (arg == "--no-hud")
          result.hud = false;
        else if (arg == "--no-labels")
          result.labels = false;
        else if (arg == "--leaf" || arg == "--bare")
          result.foliage = arg == "--leaf";
        else if (arg == "--audit")
          result.audit = true;
        else if (arg == "--pdf")
          result.paper = text ();
        else
          throw std::invalid_argument ("Unknown option " + arg);
      }
      if (result.directory.empty () && result.projects.empty ()) {
        std::error_code ec;
        auto base = fs::canonical (argv[0], ec).parent_path ();
        if (base.filename () == "MacOS" &&
            base.parent_path ().filename () == "Contents")
          base = base.parent_path ().parent_path ().parent_path ();
        if (!ec && (fs::is_regular_file (base / "site" / "survey.txt", ec) ||
                    fs::is_regular_file (base / "site" / "plot.txt", ec)))
          result.directory = base / "site";
      }
      if (result.directory.empty ()) {
        if (result.projects.empty ()) {
          const auto* home = environment ("HOME");
          if (!home)
            home = environment ("USERPROFILE");
          result.projects =
            (home ? fs::path (home) : fs::current_path ()) / "Gardens";
        }
        if (result.audit || !result.paper.empty () || !result.plan.empty () ||
            result.ruler || result.inspect)
          throw std::invalid_argument ("Specify --site for this operation.");
        if (!explicit_mode) {
          result.mode = Mode::plan;
          result.use_arrival = result.layer == Layer::terrain;
        }
      } else if (!result.projects.empty ())
        throw std::invalid_argument ("Choose either --projects or --site.");
      if (!result.reference.empty ()) {
        if (result.directory.empty () || result.audit ||
            !result.paper.empty () || result.inspect || result.ruler ||
            result.layer != Layer::terrain ||
            (explicit_mode && result.mode != Mode::plan))
          throw std::invalid_argument ("Use --reference with --site in Plan.");
        result.mode = Mode::plan;
      }
      if ((result.focus_height &&
           (result.mode != Mode::orbit || *result.focus_height < 0.f * u::m ||
            *result.focus_height > View::max_height)) ||
          (result.ruler && result.inspect) ||
          (!result.audio.empty () &&
           (result.video.empty () || result.video == result.audio)) ||
          result.frames < 1 || result.fps < 1 || result.fps > 120 ||
          (result.range && *result.range <= 0.f * u::m))
        throw std::invalid_argument (arguments ());
      result.resume = result.plan.empty () && !result.audit &&
                      result.capture.empty () && result.video.empty ();
      if (result.plan.empty () && !result.directory.empty ())
        result.plan = result.directory.parent_path () / "design.garden";
      window.capture_frames = result.automated ();
      window.activate = !window.capture_frames;
      window.frame_limit = 60.f * u::Hz;
      window.title = "Dārzs   •   Garden planner";
      return result;
    }

    // Load the same inputs as the editor, without a window or an export.
    // Check examples as well as today's work before sharing a project.
    void check_project (const fs::path& directory) {
      auto project = LocalProject::read (directory);
      auto& site = project.site;
      Reference::read (site);
      if (!site.planar ())
        check_survey_assets (site);
      Shade shade;
      prepare_site (site, shade);
      std::cout << site.name << " — " << site.parcel.corners ().size ()
                << " corners, " << site.trees.size () << " trees, "
                << project.designs.size () << " layouts\n";
      bool valid = true;
      for (const auto& layout : project.designs) {
        const auto& plan = *layout.preview;
        std::cout << layout.title << " — " << plan.items.size () << " items\n";
        for (int i = 0; i < int (plan.items.size ()); ++i) {
          const auto& p = plan.items[i];
          if (p.existing)
            continue;
          if (auto why = plan.conflict (site, p, i); !why.empty ()) {
            std::cerr << layout.title << " #" << i + 1 << " "
                      << (p.label.empty () ? name (p.kind) : p.label) << " — "
                      << why << '\n';
            valid = false;
          }
        }
      }
      if (!valid)
        throw std::runtime_error ("Resolve the layout conflicts above.");
    }

    void audit (Survey& site, const Options& o) {
      Shade shade;
      auto parts = prepare_site (site, shade);
      auto plan = Plan::read (site, o.plan);
      View v;
      v.date (site, o.date.value_or (v.day));
      if (o.foliage)
        v.visibility.foliage = *o.foliage;
      if (!o.paper.empty ()) {
        auto out = print_design (site,
                                 shade,
                                 plan,
                                 v.day,
                                 v.visibility,
                                 Layouts (o.plan).title (),
                                 o.paper,
                                 printing_fonts (),
                                 o.inspect,
                                 o.ruler,
                                 parts);
        std::cout << out.a3 << '\n' << out.a4 << '\n';
        return;
      }
      parts.clear ();
      auto proposal = plan.shadows (site);
      const SunDay day (site, v.day);
      auto sky = sky_at (site, v.day, o.hour.value_or (v.hour));
      auto angle = [] (degrees_t d) { return d.numerical_value_in (u::deg); };
      auto hours = [] (hours_t h) { return h.numerical_value_in (si::hour); };
      std::cout << site.name << " " << iso (v.day) << " light "
                << hours (day.daylight ()) << " h"
                << " altitude " << angle (altitude (sky.sun)) << " bearing "
                << angle (azimuth (site, sky.sun)) << "\n";
      auto points = site.marks;
      if (o.inspect)
        points.push_back ({ *o.inspect, "Probe" });
      for (auto& m : points) {
        const auto p = sensor_at (site, shade, m.at, v.visibility, &proposal);
        const auto block = shade.first (p, sky.sun, v.visibility);
        const auto actual = day.at (shade, p, v.visibility, &proposal);
        auto no_city = v.visibility;
        no_city.buildings = false;
        auto bare = v.visibility;
        bare.foliage = false;
        std::cout << m.name << " " << meters_value (site.elevation (m.at))
                  << " m " << name (block.kind) << " at "
                  << meters_value (block.distance) << " m, " << hours (actual)
                  << " h (no buildings "
                  << hours (day.at (shade, p, no_city, &proposal)) << ", bare "
                  << hours (day.at (shade, p, bare, &proposal)) << ")\n";
      }
      auto map =
        sample_day (site, shade, v.day, v.visibility, .5f * u::m, &proposal);
      map.save (site, site.directory.parent_path () / "exports");
      std::cout << map.cells.size () << " samples saved\n";
    }
  }

}

int main (int argc, char** argv) {
  using namespace moppe;
  using namespace moppe::garden;
  try {
    if (argc == 2 && std::string_view (argv[1]) == "--help") {
      std::cout << arguments ();
      return 0;
    }
    // These are exclusive file operations. Never start the editor or
    // write a design to the source directory as part of a conversion.
    if (argc == 4 && std::string_view (argv[1]) == "--site" &&
        std::string_view (argv[3]) == "--check-project") {
      check_project (argv[2]);
      return 0;
    }
    if (argc == 5 && std::string_view (argv[1]) == "--site") {
      const auto action = std::string_view (argv[3]);
      if (action == "--copy-project") {
        auto destination = fs::absolute (argv[4]).lexically_normal ();
        if (!destination.has_filename ())
          destination = destination.parent_path ();
        auto source = LocalProject::read (argv[2]);
        const auto copy = source.duplicate (destination.parent_path (),
                                            destination.filename ().string ());
        std::cout << "Created " << copy.directory << " with "
                  << source.designs.size () << " layouts\n";
        return 0;
      }
      if (action == "--use-survey") {
        auto site = LocalProject::read (argv[2]).use_survey (argv[4]);
        std::cout << "Using " << site.assets () << '\n';
        return 0;
      }
    }
    platform::Config window;
    auto options = parse (argc, argv, window);
    if (options.directory.empty ())
      return run_planner (std::move (options), window, {});
    auto site = Survey::load (options.directory);
    if (auto t = options.ruler) {
      if (!site.ground.back ().sample (t->from) ||
          !site.ground.back ().sample (t->to) ||
          length (t->to - t->from) < .01f * moppe::u::m)
        throw std::invalid_argument (
          "Choose two distinct points inside the survey");
    }
    if (options.audit || !options.paper.empty ()) {
      audit (site, options);
      return 0;
    }
    return run_planner (std::move (options), window, std::move (site));
  } catch (const std::exception& e) {
    std::cerr << "Dārzs: " << e.what () << '\n';
    return -1;
  }
}
