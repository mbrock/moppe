#include "digger.hh"
#include "layouts.hh"
#include "levels.hh"
#include "panel.hh"
#include "person.hh"
#include "print.hh"
#include "scene.hh"
#include "yard.hh"

#include <moppe/game/irrigation_audio.hh>
#include <moppe/game/soundtrack.hh>
#include <moppe/game/video.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/platform/platform.hh>

#include <cmath>
#include <future>
#include <iostream>
#include <map>
#include <set>
#include <sstream>

namespace moppe::garden {
  namespace {
    using Key = platform::Key;
    using Mouse = platform::PointerButton;

    struct Options {
      fs::path directory, plan, capture, video, audio, paper;
      Mode mode = Mode::garden;
      Layer layer = Layer::terrain;
      Date date = date_from ("2026-06-21");
      hours_t hour = 14.5f * si::hour;
      std::optional<hours_t> end;
      bool hud = true, hide = false, labels = true, audit = false;
      bool gardener = true, resume = false;
      std::optional<bool> foliage;
      int frames = 18, fps = 30;
      std::optional<plan_position_t> centre, inspect;
      std::optional<Transect> ruler;
      std::optional<meters_t> range, focus_height;
      std::optional<degrees_t> heading, turn, pitch;
    };

    std::string arguments () {
      return "moppe-garden --site DIR [--plan FILE] [--date YYYY-MM-DD] "
             "[--time HOURS]\n  [--mode garden|plan|orbit|walk|district|scan] "
             "[--layer terrain|aerial|drone|sun|routes]\n  [--centre EAST "
             "SOUTH] "
             "[--range M] [--focus-height M] [--heading DEG] [--pitch DEG]\n"
             "  [--probe EAST SOUTH]\n"
             "  [--section EAST_A SOUTH_A EAST_B SOUTH_B]\n"
             "  [--no-hud] [--no-labels] [--hide-trees] [--bare|--leaf] "
             "[--size 1280x800]\n  [--screenshot FILE|--video FILE] "
             "[--frames N] [--fps N] [--audio FILE.wav]\n"
             "  [--avatar gardener|hiker] [--end-time HOURS] [--turn DEG]\n"
             "  [--audit | --pdf OUTPUT_DIRECTORY]\n";
    }

    Options parse (int argc, char** argv, platform::Config& window) {
      Options result;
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
        else if (arg == "--plan")
          result.plan = text ();
        else if (arg == "--screenshot")
          result.capture = text ();
        else if (arg == "--video")
          result.video = text ();
        else if (arg == "--audio")
          result.audio = text ();
        else if (arg == "--frames")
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
          result.mode = modes.at (text ());
        } else if (arg == "--avatar") {
          auto name = text ();
          if (name != "gardener" && name != "hiker")
            throw std::invalid_argument ("Unknown avatar " + name);
          result.gardener = name == "gardener";
        } else if (arg == "--layer") {
          const std::map<std::string, Layer> layers {
            { "terrain", Layer::terrain },
            { "aerial", Layer::aerial },
            { "drone", Layer::drone },
            { "sun", Layer::sun },
            { "routes", Layer::routes }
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
      if (result.directory.empty ()) {
        std::error_code ec;
        auto base = fs::canonical (argv[0], ec).parent_path ();
        if (base.filename () == "MacOS" &&
            base.parent_path ().filename () == "Contents")
          base = base.parent_path ().parent_path ().parent_path ();
        if (!ec && (fs::is_regular_file (base / "site" / "survey.txt", ec) ||
                    fs::is_regular_file (base / "site" / "plot.txt", ec)))
          result.directory = base / "site";
      }
      if ((result.focus_height &&
           (result.mode != Mode::orbit || *result.focus_height < 0.f * u::m ||
            *result.focus_height > View::max_height)) ||
          (result.ruler && result.inspect) ||
          (!result.audio.empty () &&
           (result.video.empty () || result.video == result.audio)) ||
          result.directory.empty () || result.frames < 1 || result.fps < 1 ||
          result.fps > 120 || (result.range && *result.range <= 0.f * u::m))
        throw std::invalid_argument (arguments ());
      result.resume = result.plan.empty () && !result.audit &&
                      result.capture.empty () && result.video.empty ();
      if (result.plan.empty ())
        result.plan = result.directory.parent_path () / "design.garden";
      window.capture_frames =
        !result.capture.empty () || !result.video.empty ();
      window.activate = !window.capture_frames;
      window.frame_limit = 60.f * u::Hz;
      window.title = "Dārzs   •   Garden planner";
      return result;
    }

    fs::path printing_fonts () {
      return fs::path (platform::asset_path ("fonts/Geomini-Regular.ttf"))
        .parent_path ();
    }

    void audit (Survey& site, const Options& o) {
      Shade shade;
      shade.surroundings (site);
      yard (site, shade, nullptr);
      shade.index ();
      auto plan = Plan::read (site, o.plan);
      auto proposal = plan.shadows (site);
      View v;
      v.date (o.date);
      if (o.foliage)
        v.visibility.foliage = *o.foliage;
      if (!o.paper.empty ()) {
        auto out = print_design (site,
                                 shade,
                                 plan,
                                 o.date,
                                 v.visibility,
                                 Layouts (o.plan).title (),
                                 o.paper,
                                 printing_fonts (),
                                 o.inspect,
                                 o.ruler);
        std::cout << out.a3 << '\n' << out.a4 << '\n';
        return;
      }
      const SunDay day (site, v.day);
      auto sky = sky_at (site, v.day, o.hour);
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
        std::cout << m.name << " "
                  << meters_value (site.level (m.at) + site.datum) << " m "
                  << name (block.kind) << " at "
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

  class Garden : public platform::Game {
  public:
    Garden (Survey site, Options options)
        : m_site (std::move (site)), m_options (std::move (options)),
          m_layouts (m_options.plan, m_options.resume),
          m_plan (m_layouts.start (m_site)), m_person (m_site) {
      const auto& o = m_options;
      if (o.mode == Mode::scan && m_site.scan_date.empty ())
        throw std::invalid_argument (
          "There is no registered scan in this survey");
      if (m_site.local_plot () &&
          (o.layer == Layer::aerial || o.layer == Layer::drone))
        throw std::invalid_argument ("No photographs for this plot");
      m_view.go (m_site, o.mode);
      m_view.date (o.date);
      m_view.hour = o.hour;
      m_view.layer = o.layer;
      m_view.labels = o.labels;
      m_view.gardener = o.gardener;
      m_view.hide_trees = o.hide;
      m_view.hud = o.hud;
      if (o.centre)
        m_view.target = *o.centre;
      if (o.range)
        m_view.distance = *o.range;
      if (o.focus_height)
        m_view.orbit_height = *o.focus_height;
      if (o.pitch)
        m_view.pitch = *o.pitch;
      if (o.heading)
        m_view.heading = *o.heading;
      m_initial = m_view.heading;
      if (o.foliage)
        m_view.visibility.foliage = *o.foliage;
      if (o.inspect) {
        m_inspect.at = o.inspect;
        m_inspect.pinned = true;
      }
      if (o.ruler) {
        m_inspect.start = o.ruler->from;
        m_inspect.at = o.ruler->to;
        m_inspect.pinned = true;
      }
    }

    ~Garden () override {
      m_cancel.request_stop ();
    }

    void setup (render::Renderer& r, int width, int height) override {
      resize (width, height);
      std::cerr << "Dārzs: loading " << m_site.name << " from survey\n";
      m_panel.load (r);
      m_scene.load (r, m_site, m_world);
      m_digger.load (m_site);
      m_world.surroundings (m_site);
      m_world.index ();
      m_proposals = m_plan.shadows (m_site);
      compare_light ();
      auto spawn = m_view.on_foot () ? m_view.target : m_site.spawn ();
      m_person.load (spawn, m_view.heading, m_plan);
      if (m_view.on_foot ())
        m_view.target = plan (m_person.feet ());
      m_scene.update (r, m_site, m_plan);
      if (m_view.layer == Layer::sun) {
        m_map = sample_day (m_site,
                            m_world,
                            m_view.day,
                            m_view.visibility,
                            .5f * u::m,
                            &m_proposals);
        m_scene.heat (r, m_site, *m_map);
      }
      if (!m_options.video.empty ())
        m_video.begin (m_options.video.string (), m_options.fps);
      if (!m_options.audio.empty ())
        m_soundtrack.emplace (m_options.audio.string (),
                              m_options.fps,
                              game::Soundtrack::Mix::full);
      std::cerr << "Dārzs: ready, " << m_site.trees.size () << " crowns, "
                << m_site.parcel.size () << " parcel corners, "
                << m_plan.items.size () << " proposals\n";
    }

    void resize (int w, int h) override {
      m_w = w;
      m_h = h;
    }

    platform::Audio* audio () override {
      return automated () ? nullptr : &m_air;
    }

    game::Soundscape listen (const game::SkyReading& sky,
                             const Frame& view) const {
      game::Soundscape audio;
      if (!m_view.on_foot ())
        return audio;
      auto pose = m_person.pose ();
      audio.wearer.gain =
        (m_view.mode == Mode::walk ? .89f : .65f) * proportion[one];
      audio.boots.phase = pose.stride_phase;
      const auto speed = pose.stride_speed.numerical_value_in (u::m / u::s);
      if (pose.grounded && speed > .1f)
        audio.boots.strength = std::min (1.f, .28f * speed) * proportion[one];
      audio.boots.hardness =
        (m_site.contains (plan (pose.position)) ? .15f : .72f) *
        proportion[one];
      auto nearby = 0.f;
      m_person.obstacles ().visit (
        pose.position, 23.f * u::m, [&] (const mov::Trunk& tree) {
          const auto d = length (plan (tree.root) - plan (pose.position));
          nearby += std::max (0.f, 1.f - scalar_value (d / (23.f * u::m)));
        });
      audio.canopy = std::min (1.f, .13f * nearby) * proportion[one];
      audio.wind = .52f * proportion[one];
      audio.birds =
        sky.daylight * (.29f + .58f * audio.canopy.numerical_value_in (one));
      if (!m_view.visibility.foliage) {
        audio.canopy *= .24f;
        audio.birds *= .19f;
      }
      if (m_site.yard.water.installed () || m_digger.sand ().natural) {
        const auto ear =
          moved (pose.position, displacement ({}, 1.6f * u::m, {}));
        auto source = [&] (position_t point, meters_t reach) {
          const auto ray = point - ear;
          auto distance = ray.magnitude ();
          const auto pan = dot (displacement_value (ray), view.right) /
                           std::max (3.f, meters_value (distance));
          return game::Sound {
            (1.f - smoothstep (.03f, 1.f, scalar_value (distance / reach))) *
              proportion[one],
            pan * control_signal[one]
          };
        };
        if (m_site.yard.water.installed ())
          game::irrigation::listen (
            audio, m_person.water (), m_site.yard.water, source);
        m_digger.listen (audio, source (m_site.yard.sand.at, 8.f * u::m));
        const auto door = m_person.yard ().doors[game::yard::store];
        const auto t = door.travel.numerical_value_in (one);
        if (t > 0 && t < 1) {
          audio.yard.source =
            source (game::yard::threshold (m_site.yard, game::yard::store).at,
                    12.f * u::m);
          audio.yard.hinge = smoothstep (.06f, .29f, t) *
                             (1.f - smoothstep (.76f, .99f, t)) *
                             proportion[one];
          audio.yard.impact =
            std::exp (-34.f * std::min (t, 1.f - t)) * proportion[one];
        }
      }
      if (pose.pick_age < game::WalkerPose::pick_time) {
        audio.yard.source.gain = .83f * proportion[one];
        auto t = seconds_value (pose.pick_age);
        auto pulse = [] (float d) { return std::exp (-d * d); };
        audio.yard.grains = pulse ((t - .39f) / .16f) * proportion[one];
        audio.yard.impact =
          .58f * pulse ((t - .405f) / .045f) * proportion[one];
      }
      return audio;
    }

    std::optional<platform::host_time_t> script_seconds () const override {
      if (automated ())
        return platform::host_time (double (m_frames) / m_options.fps);
      return {};
    }

    void tick (seconds_t dt) override {
      if (automated ())
        dt = (1.f / m_options.fps) * u::s;
      m_view.elapsed += dt;
      if (m_print.valid () && m_print.wait_for (std::chrono::seconds (0)) ==
                                std::future_status::ready) {
        try {
          auto files = m_print.get ();
          std::cout << "Dārzs: saved " << files.a3 << " and " << files.a4
                    << '\n';
          m_menu.notice = "Saved A3 and A4 in Plans / Layouts";
          say (m_menu.notice);
        } catch (const std::exception& e) {
          std::cerr << "Dārzs: " << e.what () << '\n';
          m_menu.error = "Unable to write the PDFs. Check the project drive.";
          say (m_menu.error);
        }
      }
      m_menu.printing = m_print.valid ();
      if (m_menu.visible ())
        return;
      const auto t = seconds_value (dt);
      if (m_view.playing)
        clock (m_view.hour + t * .6f * si::hour);
      if (!m_inspect.editing) {
        int f = int (m_held.contains (Key::W)) - int (m_held.contains (Key::S));
        int r = int (m_held.contains (Key::D)) - int (m_held.contains (Key::A));
        if (m_view.on_foot ()) {
          if (r || f) {
            m_digger.cancel_approach ();
            m_inspect.menu.reset ();
            m_inspect.preview.reset ();
          }
          auto step = m_person.advance (
            dt, { m_view.heading, r, f, m_held.contains (Key::Shift) });
          if (step.blocked) {
            m_digger.cancel_approach ();
            say ("No clear path. Try a nearby spot.");
          }
          if (step.placed) {
            m_layouts.history ().remember (m_plan);
            if (step.sowing) {
              m_inspect.selected = m_plan.sow (*step.placed);
            } else {
              m_plan.items.push_back (*step.placed);
              m_inspect.selected = int (m_plan.items.size ()) - 1;
            }
            m_inspect.at = step.placed->at;
            m_inspect.pinned = true;
            save ();
          }
          m_view.target = plan (m_person.feet ());
          m_inspect.moving_to = m_person.goal ()
                                  ? std::optional (plan (*m_person.goal ()))
                                  : std::nullopt;
          if (!m_down && !m_digger.mounted ())
            hover ();
        } else if (r || f) {
          const auto pace = m_view.distance * .22f;
          auto step = pace * (t * (m_held.contains (Key::Shift) ? 2.3f : 1.f) /
                              (r && f ? 1.414214f : 1.f));
          m_view.pan (m_site, step * r, step * f);
          hover ();
        }
      }
      const bool walking = m_digger.approaching ();
      m_digger.advance (dt, m_person);
      if (walking && m_digger.mounted ()) {
        m_held.clear ();
        m_down = false;
        m_button.reset ();
        m_inspect.fixture.clear ();
        m_inspect.at.reset ();
      }
      water (dt);
      if (m_options.turn || m_options.end) {
        auto fraction = float (m_frames) / std::max (1, m_options.frames - 1);
        if (m_options.end)
          m_view.hour =
            m_options.hour + fraction * (*m_options.end - m_options.hour);
        if (m_options.turn)
          m_view.heading = m_initial + *m_options.turn * fraction;
      }
    }

    void render (render::Renderer& r) override {
      m_inspect.show_pointer = automated () && m_x >= 0.f && m_y >= 0.f;
      if (!m_inspect.studying && !m_view.visibility.buildings) {
        m_view.visibility.buildings = true;
        m_reset = true;
        invalidate ();
      }
      if (m_changed) {
        m_inspect.light.reset ();
        m_layout_dirty = true;
        m_panel.plan_changed ();
        m_proposals = m_plan.shadows (m_site);
        m_person.proposals (m_view.visibility.proposed ? m_plan : Plan {});
        m_scene.update (r, m_site, m_plan);
        m_changed = false;
      }
      if (m_inspect.studying && m_inspect.at && !m_inspect.light)
        m_inspect.light = study_light (m_site,
                                       m_world,
                                       m_proposals,
                                       *m_inspect.at,
                                       m_view.day,
                                       m_view.visibility,
                                       light_reference ());
      m_scene.crops (r, m_site, m_plan, m_view);
      if (m_inspect.ruling () && m_inspect.levels)
        m_scene.levels (r, m_site);
      study (r);
      if (m_view.layer == Layer::routes)
        routes (r);
      m_digger.prepare (r);
      auto frame = camera ();
      auto sky = sky_at (m_site, m_view.day, m_view.hour);
      auto sound = listen (sky, frame);
      if (!automated ())
        m_air.listen (sound);
      auto fp = frame.params (sky, m_view.elapsed);
      if (m_view.mode == Mode::plan || m_view.mode == Mode::scan)
        fp.fog_scale = 0.f / u::m;
      if (m_view.mode == Mode::district)
        fp.fog_scale = .00018f / u::m;
      if (m_view.mode == Mode::scan)
        fp.clear_color = DisplayColor (.17f, .22f, .21f);
      if (m_reset) {
        r.reset_temporal_state ();
        m_reset = false;
      }
      if (!r.begin_frame (fp))
        return;
      m_scene.draw (
        r, m_site, frame, m_view, sky, m_plan, m_inspect, m_person, m_digger);
      if (m_view.hud)
        m_panel.draw (r,
                      m_site,
                      frame,
                      m_view,
                      sky,
                      m_plan,
                      m_inspect,
                      m_layouts,
                      m_menu,
                      m_person,
                      m_digger,
                      m_world,
                      m_proposals,
                      m_x,
                      m_y,
                      m_map ? &*m_map : nullptr,
                      light_reference ());
      if (!m_snapshot.empty ()) {
        r.request_screenshot (m_snapshot.string ());
        m_snapshot.clear ();
      }
      if (m_frames + 1 == m_options.frames && !m_options.capture.empty ())
        r.request_screenshot (m_options.capture.string ());
      if (!m_options.video.empty ())
        r.request_frame ([this, sound] (const render::FramePixels& p) {
          const auto before = m_video.frames ();
          m_video.add (p);
          if (m_soundtrack && m_video.frames () > before)
            m_soundtrack->add (sound);
        });
      r.end_frame ();
      ++m_frames;
      if (automated () && m_frames >= m_options.frames) {
        std::cerr << "Dārzs: gardener at "
                  << meters_value (x_of (m_person.feet ())) << " "
                  << meters_value (z_of (m_person.feet ())) << ", "
                  << m_plan.items.size () << " proposals, "
                  << (m_person.busy () ? "en route" : "resting") << "\n";
        const auto& water = m_person.water ();
        const auto& arm = m_digger.sand ().digger;
        if (m_digger.mounted () || arm.tipped > cubic_meters_t {})
          std::cerr << "Dārzs: digger "
                    << (m_digger.mounted () ? "mounted" : "parked")
                    << ", scoop " << scalar_value (arm.load / Watering::litre)
                    << " L, poured "
                    << scalar_value (arm.tipped / Watering::litre) << " L\n";
        if (water.supply_open || water.carrying () || water.serial)
          std::cerr
            << "Dārzs: " << game::irrigation::hint (water) << ", landed "
            << scalar_value (m_person.watering ().landed / Watering::litre)
            << " L, on beds "
            << scalar_value (m_person.watering ().in_beds / Watering::litre)
            << " L\n";
        if (!m_options.video.empty ())
          m_video.finish ();
        if (m_soundtrack)
          m_soundtrack->finish ();
        platform::request_quit ();
      }
    }

    void key (Key k, bool down) override;
    void text_input (const char* utf8) override;
    void pointer_move (points_t, points_t, points_t, points_t) override;
    void pointer_button (Mouse, bool, points_t, points_t) override;
    void pointer_scroll (points_t, points_t, platform::wheel_travel_t) override;

  private:
    bool automated () const {
      return !m_options.capture.empty () || !m_options.video.empty ();
    }

    Visibility camera_visibility () const {
      auto visible = m_view.visibility;
      visible.foliage = false;
      visible.open_store = m_view.on_foot () && m_person.at_store ();
      visible.lift_roofs = m_view.cutaway;
      return visible;
    }

    Frame camera () const {
      auto frame = m_view.frame (m_site, m_w, m_h);
      const auto visible = camera_visibility ();
      if (m_view.mode == Mode::garden && visible.open_store) {
        // The hose rack sits against the side wall. Lift the view
        // through the open roof as the gardener crosses the threshold.
        // Keep the player's heading and a clear view through the doors.
        const auto room = game::yard::room (m_site.yard, game::yard::store);
        const auto p = room.local (m_person.feet (), {});
        const auto x = meters_value (x_of (p));
        const auto z = meters_value (z_of (p));
        const auto along = -dot (frame.right, direction_value (room.forward));
        const auto doorway =
          smoothstep (.86f, .97f, along) * smoothstep (1.3f, 2.4f, x);
        const auto lift = (1.f - smoothstep (3.15f, 4.68f, std::abs (x))) *
                          (1.f - smoothstep (1.12f, 1.9f, std::abs (z))) *
                          (1.f - doorway);
        auto view = m_view;
        const auto boom = std::max (4.f * u::m, .70f * view.distance);
        view.distance += (boom - view.distance) * lift;
        view.pitch +=
          (std::min (view.pitch, -76.f * u::deg) - view.pitch) * lift;
        frame = view.frame (m_site, m_w, m_h);
        // Keep the coil and the gardener together above the controls.
        const auto centre = m_site.on_ground (m_view.target, 1.1f * u::m);
        const auto offset = (centre - frame.focus) * (.47f * lift);
        frame.eye = moved (frame.eye, offset);
        frame.focus = moved (frame.focus, offset);
      }
      if (m_view.on_foot ()) {
        auto offset = displacement ({},
                                    m_person.ground ().height (m_view.target) -
                                      m_site.level (m_view.target),
                                    {});
        frame.eye = moved (frame.eye, offset);
        frame.focus = moved (frame.focus, offset);
      }
      if (m_view.mode == Mode::garden) {
        const auto origin =
          at_height (m_view.target,
                     m_person.ground ().height (m_view.target) + 1.18f * u::m);
        auto ray = direction_of (frame.eye - origin);
        Hit wall = m_world.first (origin, ray, visible);
        if (wall.kind != Block::clear && wall.kind != Block::night &&
            wall.distance < (frame.eye - origin).magnitude () + .13f * u::m) {
          // Don't snap the camera to the upper door frame as we pass.
          if (visible.open_store && wall.kind == Block::structure) {
            const auto room = game::yard::room (m_site.yard, game::yard::store);
            const auto p =
              room.local (moved (origin, along (ray, wall.distance)), {});
            if (abs (x_of (p) - 2.68f * u::m) < .45f * u::m &&
                abs (z_of (p)) < 1.25f * u::m && y_of (p) > 2.12f * u::m)
              return frame;
          }
          auto reach = std::max (.25f * u::m, wall.distance - .18f * u::m);
          frame.eye = moved (origin, along (ray, reach));
        }
      }
      return m_digger.camera (frame);
    }

    void say (std::string message) {
      m_inspect.message = std::move (message);
      m_inspect.until = m_view.elapsed + 3.f * u::s;
    }

    void clock (hours_t h) {
      auto shifted = std::fmod (h.numerical_value_in (si::hour) + 24.f, 24.f);
      m_view.hour = shifted * si::hour;
    }

    void routes (render::Renderer& r) {
      if (m_layout_dirty && !m_anchor) {
        if (m_view.visibility.proposed)
          m_access.layout (m_site, m_plan);
        else
          m_access.layout (m_site, {});
        m_layout_dirty = false;
        m_origin_dirty = true;
      }
      if (m_origin_dirty) {
        m_access.measure (m_view.departure.point (m_site));
        m_scene.access (r, m_site, m_access);
        m_origin_dirty = false;
      }
      m_inspect.source = m_access.start ();
      m_inspect.trip.reset ();
      if (!m_inspect.at || !m_site.contains (*m_inspect.at) || m_anchor)
        return;
      auto at = *m_inspect.at;
      std::optional<Plant> measured;
      const Plant* item = nullptr;
      if (m_view.visibility.proposed)
        if (auto i = m_plan.find (at))
          item = &m_plan.items[*i];
      if (!item)
        if (auto bed = m_world.bed_at (at)) {
          measured = Plant::measured (m_site, *bed);
          item = &*measured;
        }
      m_inspect.trip = m_access.to (at, item);
    }

    void invalidate () {
      m_inspect.light.reset ();
      m_map.reset ();
      m_scene.clear_heat ();
      m_cancel.request_stop ();
      m_due = m_view.elapsed + .10f * u::s;
    }

    const Shade* light_reference () const {
      if (m_other)
        return &*m_other;
      return m_view.difference ? &m_unplanted : nullptr;
    }

    void study (render::Renderer& r) {
      if (m_job.valid () && m_job.wait_for (std::chrono::seconds (0)) ==
                              std::future_status::ready) {
        auto result = m_job.get ();
        if (!m_cancel.stop_requested ()) {
          m_map = std::move (result);
          m_scene.heat (r, m_site, *m_map);
        }
      }
      if (!m_map && !m_job.valid () &&
          (m_view.layer == Layer::sun || m_export) && m_view.elapsed >= m_due) {
        m_cancel = {};
        std::optional<Shade> reference;
        if (m_view.difference)
          reference = *light_reference ();
        m_job = std::async (std::launch::async,
                            [this,
                             token = m_cancel.get_token (),
                             v = m_view.visibility,
                             d = m_view.day,
                             plan = m_proposals,
                             before = std::move (reference)] {
                              return sample_day (m_site,
                                                 m_world,
                                                 d,
                                                 v,
                                                 .5f * u::m,
                                                 &plan,
                                                 token,
                                                 before ? &*before : nullptr);
                            });
      }
      if (m_map && m_export) {
        m_export = false;
        try {
          auto file = m_map->save (
            m_site,
            m_site.directory.parent_path () / "exports",
            m_view.visibility.proposed ? m_layouts.title () : "Survey",
            m_other ? m_layouts.other_title () : "Survey");
          say ("Saved " + file.filename ().string ());
        } catch (const std::exception& e) {
          say ("Export failed");
          std::cerr << e.what () << '\n';
        }
      }
    }

    void compare_light () {
      m_other.reset ();
      if (auto other = m_layouts.comparison (m_site))
        m_other = other->shadows (m_site);
    }

    void save (bool geometry = true) {
      try {
        m_layouts.save (m_site, m_plan);
        say ("Plan saved");
      } catch (const std::exception& e) {
        say ("Save failed. Use Layouts to save a copy.");
        std::cerr << e.what () << '\n';
      }
      if (geometry) {
        m_changed = true;
        invalidate ();
      }
    }

    void hover ();
    void act (Action action, int arg = 0, float fraction = 0);
    void cancel (bool keep_ruler = false);
    void finish_name (bool accept);
    void layout_action (Action, int arg);
    void click ();
    void menu ();
    void water (seconds_t dt);
    std::optional<Chore> fixture () const;
    bool digger_hit () const;
    std::optional<plan_position_t> pick () const;
    std::optional<Plant> bed_here () const;
    void tend (std::optional<Crop> crop);
    void plant_here (Plant);
    void preview (Plant, int except = -1);

    Survey m_site;
    Options m_options;
    Layouts m_layouts;
    LayoutMenu m_menu;
    Plan m_plan;
    Gardener m_person;
    Digger m_digger;
    std::optional<degrees_t> m_yaw;
    std::optional<meters_t> m_distance;
    std::optional<degrees_t> m_pitch;
    View m_view;
    Inspect m_inspect;
    Scene m_scene;
    Panel m_panel;
    Shade m_world, m_proposals, m_unplanted;
    std::optional<Shade> m_other;
    Access m_access;
    bool m_layout_dirty = true, m_origin_dirty = true;
    int m_frames = 0, m_w = 0, m_h = 0;
    float m_x = -1, m_y = -1, m_x0 = 0, m_y0 = 0;
    degrees_t m_initial {};
    std::set<Key> m_held;
    bool m_changed = false, m_reset = true, m_export = false;
    bool m_down = false, m_secondary = false, m_dragged = false;
    std::optional<seconds_t> m_trigger;
    std::optional<Button> m_button;
    // A drag never mutates the committed design. Its origin stays fixed
    // through invalid positions and Escape can discard it at any time.
    std::optional<plan_position_t> m_anchor;
    std::string m_old_name;
    fs::path m_snapshot;
    game::VideoRecorder m_video;
    game::Atmosphere m_air;
    std::optional<game::Soundtrack> m_soundtrack;
    seconds_t m_due {};
    std::optional<SunMap> m_map;
    std::stop_source m_cancel;
    std::future<SunMap> m_job;
    std::future<PrintFiles> m_print;
  };
}

namespace moppe::garden {
  void Garden::finish_name (bool accept) {
    if (!m_inspect.editing)
      return;
    platform::set_text_input (false);
    m_inspect.editing = false;
    auto& label = m_plan.items[*m_inspect.selected].label;
    auto entered = label;
    label = m_old_name;
    if (accept && label != entered) {
      m_layouts.history ().remember (m_plan);
      label = entered;
      save (false);
    }
  }

  void Garden::cancel (bool keep_ruler) {
    finish_name (false);
    m_digger.cancel_approach ();
    m_trigger.reset ();
    m_person.cancel ();
    if (!keep_ruler || !m_inspect.ruling ())
      m_inspect = {};
    if (m_anchor)
      m_down = false;
    m_anchor.reset ();
  }

  void Garden::layout_action (Action action, int arg) {
    using A = Action;
    using Page = LayoutMenu::Page;
    auto& menu = m_menu;
    menu.error.clear ();
    try {
      switch (action) {
      case A::layouts:
        m_view.hud = true;
        m_view.help = false;
        m_held.clear ();
        m_trigger.reset ();
        menu = {};
        menu.page = Page::list;
        menu.printing = m_print.valid ();
        menu.choices = m_layouts.list (m_site);
        for (int i = 0; i < int (menu.choices.size ()); ++i)
          if (menu.choices[i].file == m_layouts.active ()) {
            menu.first = (i / menu.page_size) * menu.page_size;
            menu.choices[i].preview = m_plan;
          }
        if (m_layouts.unsaved ())
          menu.error = "Changes are in memory. Save a copy before switching.";
        else if (m_inspect.measurement ())
          menu.notice = "PDFs include the pinned ground profile.";
        return;
      case A::layout_print:
        if (!m_print.valid ()) {
          menu.notice.clear ();
          menu.printing = true;
          m_print = std::async (
            std::launch::async,
            [&s = m_site,
             &world = m_world,
             layout = m_plan,
             date = m_view.day,
             visible = m_view.visibility,
             title = m_layouts.title (),
             out = m_layouts.print_folder (),
             fonts = printing_fonts (),
             ruler = m_inspect.measurement (),
             pin = m_inspect.pinned ? m_inspect.at : std::nullopt] {
              return print_design (
                s, world, layout, date, visible, title, out, fonts, pin, ruler);
            });
        }
        return;
      case A::layout_page: {
        int next = menu.first + menu.page_size * arg;
        if (next >= 0 && next < int (menu.choices.size ()))
          menu.first = next;
        return;
      }
      case A::layout_close:
        if (menu.typing ()) {
          platform::set_text_input (false);
          menu.page = Page::list;
        } else
          menu = {};
        return;
      case A::layout_copy:
      case A::layout_blank:
        menu.suggestion = m_layouts.suggest (action == A::layout_blank
                                               ? "New layout"
                                               : m_layouts.title () + " copy");
        menu.input.clear ();
        menu.page = action == A::layout_blank ? Page::blank : Page::copy;
        platform::set_text_input (true);
        return;
      case A::layout_create: {
        if (!menu.typing ())
          return;
        auto name = menu.input.empty () ? menu.suggestion : menu.input;
        if (menu.page == Page::blank) {
          m_layouts.create (m_site, {}, name);
          m_plan = {};
        } else
          m_layouts.create (m_site, m_plan, name);
        platform::set_text_input (false);
        break;
      }
      case A::layout_open: {
        if (arg < 0 || arg >= int (menu.choices.size ()))
          return;
        const auto& file = menu.choices[arg];
        if (file.file == m_layouts.active ()) {
          menu = {};
          return;
        }
        m_plan = m_layouts.open (m_site, file);
        break;
      }
      case A::layout_swap:
        if (m_layouts.previous ().empty ())
          return layout_action (A::layouts, 0);
        m_plan = m_layouts.swap (m_site);
        break;
      default:
        return;
      }
    } catch (const std::exception& e) {
      std::cerr << "Dārzs: layout change failed. " << e.what () << '\n';
      if (menu.visible ())
        menu.error = e.what ();
      else
        say ("Could not open that layout. Check Layouts.");
      return;
    }

    // Keep the eye and the point under study fixed for a direct comparison.
    bool studying = m_inspect.studying;
    auto pin = m_inspect.at;
    bool routes = m_view.layer == Layer::routes && m_inspect.pinned;
    menu = {};
    cancel (true);
    if ((studying || routes) && pin) {
      m_inspect.studying = studying;
      m_inspect.at = pin;
      m_inspect.pinned = true;
    }
    m_view.visibility.proposed = true;
    m_changed = m_reset = true;
    compare_light ();
    invalidate ();
    say ("Opened " + m_layouts.title ());
  }

  void Garden::act (Action action, int arg, float fraction) {
    using A = Action;
    finish_name (true);
    if (m_digger.approaching () && action != A::digger &&
        action != A::save_picture)
      cancel ();
    auto go = [&] (Mode mode) {
      bool studying = m_inspect.studying && mode != Mode::scan;
      const auto barrel = m_inspect.collector (m_view, m_plan) &&
                              mode != Mode::district && mode != Mode::scan
                            ? m_inspect.selected
                            : std::nullopt;
      auto destination =
        (studying || m_view.layer == Layer::routes) && m_inspect.pinned
          ? m_inspect.at
          : std::nullopt;
      cancel (mode != Mode::scan);
      if (m_view.on_foot ())
        m_yaw = m_view.heading;
      if (m_view.mode == Mode::garden) {
        m_distance = m_view.distance;
        m_pitch = m_view.pitch;
      }
      m_view.go (m_site, mode);
      if (barrel) {
        m_inspect.selected = barrel;
        m_inspect.at = m_plan.items[*barrel].at;
        m_inspect.pinned = true;
      }
      if (m_view.layer != Layer::sun && m_view.difference) {
        m_view.difference = false;
        invalidate ();
      }
      if ((studying || m_view.layer == Layer::routes) && destination) {
        m_inspect.studying = studying;
        m_inspect.at = destination;
        m_inspect.pinned = true;
      }
      if (m_view.on_foot ()) {
        m_view.target = plan (m_person.feet ());
        if (m_yaw)
          m_view.heading = *m_yaw;
      }
      if (mode == Mode::garden && m_distance) {
        m_view.distance = *m_distance;
        m_view.pitch = *m_pitch;
      }
      m_view.help = false;
      m_reset = true;
    };
    auto colour = [&] (Layer layer) {
      if (m_site.local_plot () &&
          (layer == Layer::aerial || layer == Layer::drone))
        return;
      if (m_view.mode == Mode::scan ||
          ((layer == Layer::drone || layer == Layer::aerial) &&
           m_view.mode != Mode::plan))
        go (Mode::plan);
      m_view.layer = layer;
      if (layer != Layer::sun && m_view.difference) {
        m_view.difference = false;
        invalidate ();
      }
      m_reset = true;
    };
    switch (action) {
    case A::none:
      return;
    case A::layouts:
    case A::layout_open:
    case A::layout_copy:
    case A::layout_print:
    case A::layout_blank:
    case A::layout_create:
    case A::layout_swap:
    case A::layout_page:
    case A::layout_close:
      return layout_action (action, arg);
    case A::routes:
      if (m_inspect.studying)
        cancel ();
      if (m_view.mode == Mode::district || m_view.mode == Mode::scan)
        go (Mode::plan);
      m_view.water = false;
      m_view.help = false;
      m_view.hud = true;
      colour (m_view.layer == Layer::routes ? Layer::terrain : Layer::routes);
      return;
    case A::departure:
      if (From (arg) == From::pin && m_view.departure.from != From::pin)
        m_view.departure.pin = plan (m_person.feet ());
      m_view.departure.from = From (arg);
      m_origin_dirty = true;
      return;
    case A::visits:
      m_view.visits = std::clamp (m_view.visits + arg, 1, 50);
      return;
    case A::from_here:
      if (m_inspect.at && m_site.contains (*m_inspect.at)) {
        m_view.departure = { From::pin, *m_inspect.at };
        m_origin_dirty = true;
        cancel ();
      } else
        say ("Pick a starting point inside the plot");
      return;
    case A::water:
      if (m_site.yard.water.installed ()) {
        if (m_view.layer == Layer::routes)
          colour (Layer::terrain);
        if (m_view.mode == Mode::scan || m_view.mode == Mode::district)
          go (Mode::plan);
        m_view.hud = true;
        m_view.water = !m_view.water;
        m_view.help = false;
        m_inspect = {};
      }
      return;
    case A::digger:
      if (m_digger.approaching ()) {
        cancel ();
      } else if (m_digger.available (m_view, m_inspect, m_person)) {
        cancel ();
        m_held.clear ();
        m_down = false;
        m_button.reset ();
        if (!m_digger.approach (m_person))
          say ("Leave room to climb onto the digger");
      }
      return;
    case A::use_fixture:
      if (m_person.water ().gesture)
        return;
      if (!m_view.on_foot ())
        go (Mode::garden);
      cancel ();
      if (!m_person.use (arg))
        say (m_person.water ().armed ()
               ? "Beyond reach. Set down the hose first."
               : "No clear approach to this fitting");
      return;
    case A::garden:
      go (Mode::garden);
      return;
    case A::plan:
      go (Mode::plan);
      return;
    case A::orbit:
      go (Mode::orbit);
      return;
    case A::walk:
      go (Mode::walk);
      return;
    case A::district:
      go (Mode::district);
      return;
    case A::scan:
      if (!m_site.scan_date.empty ())
        go (m_view.mode == Mode::scan ? Mode::orbit : Mode::scan);
      return;
    case A::help:
      m_view.help = !m_view.help;
      return;
    case A::close:
      m_view.help = false;
      return;
    case A::photos:
      colour (m_view.layer == Layer::drone    ? Layer::aerial
              : m_view.layer == Layer::aerial ? Layer::terrain
                                              : Layer::drone);
      return;
    case A::choose_drone:
      colour (Layer::drone);
      return;
    case A::terrain:
      colour (Layer::terrain);
      return;
    case A::heat:
      colour (m_view.layer == Layer::sun ? Layer::terrain : Layer::sun);
      return;
    case A::difference:
      if (!m_view.visibility.proposed)
        act (A::plan_visible);
      colour (Layer::sun);
      m_view.difference = !m_view.difference;
      invalidate ();
      return;
    case A::export_csv:
      m_export = true;
      if (!m_map)
        say ("Calculating direct sun...");
      return;
    case A::run_clock:
      m_view.playing = !m_view.playing;
      return;
    case A::city:
      if (m_inspect.studying) {
        m_view.visibility.buildings = !m_view.visibility.buildings;
        m_reset = true;
        invalidate ();
      }
      return;
    case A::study_month:
    case A::study_time: {
      const auto date = study_date (m_view.day, unsigned (arg));
      if (date != m_view.day ||
          m_view.visibility.foliage != summer_foliage (date)) {
        m_view.date (date);
        m_reset = true;
        invalidate ();
      }
      m_view.playing = false;
      if (action == A::study_time)
        clock ((std::clamp (int (96 * fraction), 0, 95) + .5f) * step_time);
      return;
    }
    case A::time:
      m_view.playing = false;
      clock (std::min (24.f - 1.f / 60, fraction * 24.f) * si::hour);
      return;
    case A::date: {
      using namespace std::chrono;
      auto year = year_month_day (m_view.day).year ();
      auto first = sys_days (year / January / 1);
      auto value =
        first +
        days (int (std::round (fraction * (year.is_leap () ? 365 : 364))));
      if (value != m_view.day) {
        m_view.date (value);
        invalidate ();
      }
      return;
    }
    case A::cut:
      m_view.cutaway = !m_view.cutaway;
      return;
    case A::labels:
      m_view.labels = !m_view.labels;
      return;
    case A::parcel:
      m_view.boundary = !m_view.boundary;
      return;
    case A::snap:
      m_view.snap = !m_view.snap;
      hover ();
      return;
    case A::grid:
      m_view.grid = !m_view.grid;
      return;
    case A::trees:
      m_view.hide_trees = !m_view.hide_trees;
      return;
    case A::foliage:
      m_view.visibility.foliage = !m_view.visibility.foliage;
      invalidate ();
      return;
    case A::mature_crops:
      m_view.mature_crops = !m_view.mature_crops;
      m_reset = true;
      return;
    case A::plan_visible: {
      m_view.visibility.proposed = !m_view.visibility.proposed;
      if (!m_view.visibility.proposed)
        m_view.difference = false;
      auto point = m_inspect.at;
      bool studying = m_inspect.studying;
      bool keep =
        (studying || m_view.layer == Layer::routes) && m_inspect.pinned;
      cancel (true);
      if (keep && point) {
        m_inspect.studying = studying;
        m_inspect.pinned = true;
        m_inspect.at = point;
      }
      m_changed = true;
      invalidate ();
      return;
    }
    case A::plant: {
      auto kind = kinds[arg];
      if (!m_view.on_foot () && m_view.mode != Mode::plan &&
          m_view.mode != Mode::orbit)
        go (Mode::plan);
      bool stop = m_inspect.planting && m_inspect.planting->kind == kind;
      cancel ();
      if (!stop)
        m_inspect.planting = Plant::make (kind, {});
      if (!m_view.visibility.proposed) {
        m_view.visibility.proposed = true;
        m_changed = true;
        invalidate ();
      }
      return;
    }
    case A::sow_menu: {
      if (!m_inspect.at)
        return;
      const auto point = *m_inspect.at;
      cancel ();
      m_inspect.at = point;
      m_inspect.pinned = true;
      m_inspect.menu = Vec2 (m_x, m_y);
      return;
    }
    case A::sow:
      tend (crops[arg]);
      return;
    case A::mulch_menu:
      if (!arg) {
        m_inspect.covering.reset ();
      } else if (auto item = bed_here ()) {
        m_inspect.covering = item->mulch.present ()
                               ? item->mulch
                               : Mulch { Covering::straw, .05f * u::m };
      }
      return;
    case A::mulch_type:
      if (auto& cover = m_inspect.covering) {
        cover->material = coverings[arg];
        if (!cover->present ())
          cover->thickness = {};
        else if (!cover->valid ())
          cover->thickness = .05f * u::m;
      }
      return;
    case A::mulch_depth:
      if (auto& cover = m_inspect.covering; cover && cover->present ())
        cover->thickness = arg * .01f * u::m;
      return;
    case A::mulch_apply:
      if (m_inspect.covering)
        tend (std::nullopt);
      return;
    case A::walk_section:
    case A::walk_to:
    case A::place:
    case A::inspect:
    case A::edit:
    case A::start_ruler: {
      const auto target =
        action == A::walk_section ? m_inspect.section_point () : m_inspect.at;
      if (!target)
        return;
      const auto p = *target;
      cancel (action == A::walk_section);
      if (action == A::walk_to || action == A::walk_section) {
        if (!m_view.on_foot ())
          go (Mode::garden);
        if (!m_person.within_hose (p))
          say ("Beyond hose reach. Press X to set it down.");
        else if (!m_person.walk (p))
          say ("Choose clear ground to walk on");
      } else if (action == A::place)
        plant_here (Plant::make (kinds[arg], p).placed (p, m_view.snap));
      else if (action == A::start_ruler) {
        m_inspect.start = p;
        m_inspect.measuring = true;
      } else {
        m_inspect.at = p;
        m_inspect.pinned = true;
        if (action == A::inspect) {
          m_inspect.studying = true;
          m_view.water = false;
          if (m_view.layer != Layer::sun)
            colour (Layer::terrain);
        }
        if (action == A::edit) {
          m_inspect.selected = m_plan.find (p);
          if (m_inspect.selected)
            m_inspect.at = m_plan.items[*m_inspect.selected].at;
        }
      }
      return;
    }
    case A::rain_depth:
      m_view.rain.rain = (arg * .001f) * u::m;
      return;
    case A::rain_loss:
      m_view.rain.efficiency = ((100 - arg) * .01f) * proportion[one];
      return;
    case A::rain_source:
      m_view.rain.source = arg;
      return;
    case A::rain_roof:
      m_view.rain.half = arg == 1;
      return;
    case A::rain_target:
      m_view.rain.target = arg;
      return;
    case A::contours:
      m_inspect.levels = !m_inspect.levels;
      return;
    case A::reverse_section:
      if (m_inspect.start && m_inspect.at && m_inspect.pinned) {
        std::swap (m_inspect.at, m_inspect.start);
        m_inspect.station = 1.f * proportion[one] - m_inspect.station;
      }
      return;
    case A::sample_section:
      m_inspect.station = std::clamp (fraction, 0.f, 1.f) * proportion[one];
      return;
    case A::save_section:
      if (m_inspect.start && m_inspect.at && m_inspect.pinned) {
        try {
          auto profile = section (m_site, *m_inspect.start, *m_inspect.at);
          const auto dir = m_site.directory.parent_path () / "exports";
          say ("Saved " + profile.save (m_site, dir).filename ().string ());
        } catch (const std::exception& e) {
          say (e.what ());
        }
      }
      return;
    case A::measure: {
      const bool measuring = m_inspect.measuring;
      if (m_view.mode == Mode::scan)
        go (Mode::plan);
      cancel ();
      m_inspect.measuring = !measuring;
      return;
    }
    case A::deselect:
      cancel ();
      return;
    case A::back:
    case A::forward:
      cancel ();
      if (action == A::back ? m_layouts.history ().undo (m_plan)
                            : m_layouts.history ().redo (m_plan))
        save ();
      return;
    case A::save_picture: {
      auto folder = m_site.directory.parent_path () / "review";
      fs::create_directories (folder);
      auto stamp = std::chrono::system_clock::now ().time_since_epoch ();
      m_snapshot = folder / ("Garden-" + iso (m_view.day) + "-" +
                             std::to_string (stamp.count ()) + ".png");
      return;
    }
    case A::centre:
      if (m_view.on_foot ()) {
        cancel ();
        auto d = direction_value (m_person.pose ().heading);
        m_view.heading = degrees_t (std::atan2 (d[0], -d[2]) * u::rad);
        m_view.pitch = (m_view.mode == Mode::garden ? -27.f : -5.f) * u::deg;
        m_view.distance = 7.4f * u::m;
      } else
        go (m_view.mode);
      return;
    case A::focus:
      if (m_inspect.at) {
        auto focus = *m_inspect.at;
        if (m_inspect.collector (m_view, m_plan)) {
          go (Mode::orbit);
          m_view.target = focus;
          m_view.distance = 9.5f * u::m;
          m_view.pitch = -32.f * u::deg;
        } else if (m_view.on_foot ())
          act (Action::walk_to);
        else {
          go (Mode::orbit);
          m_view.target = focus;
          m_view.distance = 12.f * u::m;
        }
      }
      return;
    default:
      break;
    }
    if (!m_inspect.selected)
      return;
    const auto index = *m_inspect.selected;
    auto next = m_plan.items[index];
    if (next.existing && action != A::rename && action != A::remove)
      return;
    switch (action) {
    case A::width:
      next.width += arg * .1f * u::m;
      if (next.round ())
        next.depth = next.width;
      break;
    case A::depth:
      next.depth += arg * .1f * u::m;
      break;
    case A::outlet:
      if (next.kind != Kind::barrel || next.height < .03f * u::m)
        return;
      next.outlet = std::clamp (next.tap_height () + arg * .05f * u::m,
                                .02f * u::m,
                                next.height * .90f);
      break;
    case A::height:
      if (next.cover ())
        next.height =
          std::clamp (next.height + arg * .02f * u::m,
                      .06f * u::m,
                      next.kind == Kind::clover ? .26f * u::m : .92f * u::m);
      else
        next.height += arg * .1f * u::m;
      if (next.kind == Kind::barrel &&
          (next.height < .1f * u::m || next.outlet > next.height * .90f)) {
        say ("The rim needs to stay above the tap");
        return;
      }
      break;
    case A::turn:
      next.angle += arg * 5.f * u::deg;
      break;
    case A::remove:
      m_layouts.history ().remember (m_plan);
      m_plan.items.erase (m_plan.items.begin () + index);
      cancel ();
      save ();
      return;
    case A::copy:
      cancel ();
      if (m_view.on_foot ())
        go (Mode::plan);
      m_inspect.planting = next;
      say ("Choose a spot for the copy");
      return;
    case A::rename:
      m_inspect.editing = true;
      m_old_name = next.label;
      m_plan.items[index].label.clear ();
      m_held.clear ();
      platform::set_text_input (true);
      return;
    default:
      return;
    }
    if (auto reason = m_plan.conflict (m_site, next, index); !reason.empty ()) {
      say (std::string (reason));
      return;
    }
    m_layouts.history ().remember (m_plan);
    m_plan.items[index] = next;
    save ();
  }

  void Garden::key (Key k, bool down) {
    if (m_digger.mounted () && k != Key::Tab && k != Key::F5) {
      m_digger.key (k, down);
      return;
    }
    if (!down) {
      m_held.erase (k);
      return;
    }
    if (m_menu.visible () && !m_menu.typing ()) {
      if (k == Key::Escape)
        act (Action::layout_close);
      if (k == Key::Left || k == Key::Right)
        act (Action::layout_page, k == Key::Left ? -1 : 1);
      return;
    }
    if (m_inspect.editing || m_menu.typing ()) {
      if (k == Key::Enter || k == Key::Escape) {
        if (m_menu.typing ())
          act (k == Key::Enter ? Action::layout_create : Action::layout_close);
        else
          finish_name (k == Key::Enter);
      } else if (k == Key::Backspace) {
        auto& label = m_menu.typing ()
                        ? m_menu.input
                        : m_plan.items[*m_inspect.selected].label;
        if (!label.empty ()) {
          auto start = label.size () - 1;
          while (start &&
                 (static_cast<unsigned char> (label[start]) & 192) == 128)
            --start;
          label.resize (start);
        }
      }
      return;
    }
    m_held.insert (k);
    using A = Action;
    switch (k) {
    case Key::Z:
      act (A::routes);
      break;
    case Key::U:
      act (A::water);
      break;
    case Key::Mount:
      if (m_view.on_foot ()) {
        if (m_digger.approaching ())
          cancel ();
        else if (auto t = m_person.nearby ())
          act (A::use_fixture, t->id ());
        else if (m_digger.available (m_view, m_inspect, m_person) &&
                 m_digger.nearby (m_person))
          act (A::digger);
        else if (!m_view.water)
          act (A::water);
      }
      break;
    case Key::X:
      if (m_view.on_foot () && m_person.water ().carrying ())
        m_person.put_down ();
      break;
    case Key::One:
      act (A::plan);
      break;
    case Key::Two:
      act (A::orbit);
      break;
    case Key::Three:
      act (A::walk);
      break;
    case Key::Four:
      act (A::district);
      break;
    case Key::Five:
      act (A::scan);
      break;
    case Key::Six:
      act (A::garden);
      break;
    case Key::J:
      act (m_held.contains (Key::Shift) ? A::layout_swap
           : m_view.on_foot ()          ? A::plan
                                        : A::garden);
      break;
    case Key::Seven:
      m_view.gardener = !m_view.gardener;
      m_reset = true;
      say (m_view.gardener ? "Gardener" : "Hiker");
      break;
    case Key::Escape:
      if (m_digger.approaching ())
        cancel ();
      else if (m_view.help)
        m_view.help = false;
      else if (m_view.mode == Mode::scan)
        act (A::orbit);
      else if (!m_view.hud)
        m_view.hud = true;
      else if (m_view.water && !m_inspect.menu && !m_person.busy ())
        m_view.water = false;
      else
        cancel ();
      break;
    case Key::Left:
    case Key::Right:
      m_view.playing = false;
      clock (m_view.hour + (k == Key::Left ? -1 : 1) *
                             (m_held.contains (Key::Shift) ? 1.f : .25f) *
                             si::hour);
      break;
    case Key::Up:
    case Key::Down: {
      auto offset =
        (k == Key::Up ? 1 : -1) * (m_held.contains (Key::Shift) ? 30 : 1);
      m_view.date (m_view.day + std::chrono::days (offset));
      invalidate ();
      break;
    }
    case Key::Space:
      act (A::run_clock);
      break;
    case Key::Tab:
      m_view.hud = !m_view.hud;
      break;
    case Key::T:
      act (A::trees);
      break;
    case Key::B:
      act (A::plant, 0);
      break;
    case Key::L:
      act (m_held.contains (Key::Shift) ? A::layouts : A::foliage);
      break;
    case Key::G:
      act (A::grid);
      break;
    case Key::H:
      act (m_held.contains (Key::Shift) ? A::difference : A::heat);
      break;
    case Key::E:
      act (m_inspect.ruling () ? A::save_section : A::export_csv);
      break;
    case Key::C:
      act (m_held.contains (Key::Shift) ? A::mature_crops : A::cut);
      break;
    case Key::N:
      act (A::labels);
      break;
    case Key::M:
      act (A::measure);
      break;
    case Key::I:
      act (A::help);
      break;
    case Key::R:
      if (m_inspect.planting) {
        auto& item = *m_inspect.planting;
        if (!item.round ())
          item.angle += (m_held.contains (Key::Shift) ? 5.f : 90.f) * u::deg;
        hover ();
      } else
        act (m_inspect.selected ? A::turn : A::centre, 1);
      break;
    case Key::Enter:
      act (A::focus);
      break;
    case Key::Screenshot:
      act (A::photos);
      break;
    case Key::F5:
      act (A::save_picture);
      break;
    case Key::Backspace:
      act (A::remove);
      break;
    case Key::Q:
      act (A::back);
      break;
    case Key::Y:
      act (A::forward);
      break;
    default:
      break;
    }
  }

  void Garden::text_input (const char* utf8) {
    if (!m_inspect.editing && !m_menu.typing ())
      return;
    auto& text =
      m_menu.typing () ? m_menu.input : m_plan.items[*m_inspect.selected].label;
    std::string input (utf8);
    if (text.size () + input.size () <= 48 &&
        input.find_first_of ("\r\n") == std::string::npos)
      text += input;
  }

  void Garden::water (seconds_t dt) {
    const auto& state = m_person.water ();
    if (!m_site.yard.water.installed ())
      return;
    game::irrigation::Input input;
    if (m_view.on_foot () && !m_inspect.editing && !m_inspect.menu &&
        state.armed () && !m_view.help) {
      // Short taps still walk. Holding or dragging the nozzle uses the
      // ordinary primary button and leaves a secondary drag for looking.
      const auto down =
        m_trigger && (m_dragged || m_view.elapsed - *m_trigger >= .18f * u::s);
      if (down)
        m_dragged = true;
      input.spray = down || m_held.contains (Key::Record);
      if (input.spray) {
        const auto f = camera ();
        const auto x = m_x < 0 ? f.width * .5f : m_x;
        const auto y = m_y < 0 ? f.height * .5f : m_y;
        auto ray = f.ray (x, y);
        input.pitch =
          std::asin (std::clamp (direction_value (ray)[1], -1.f, 1.f)) * u::rad;
        auto ground = m_site.pick (f.eye, ray);
        if (auto target = pick ())
          input.aim =
            moved (sensor_at (
                     m_site, m_world, *target, m_view.visibility, &m_proposals),
                   displacement ({}, -sensor_height, {}));
        else if (ground)
          input.aim = *ground;
        else {
          // Aiming above the horizon sprays into the air.
          const auto origin =
            moved (m_person.feet (), displacement ({}, 1.18f * u::m, {}));
          input.aim = moved (origin, along (ray, 7.f * u::m));
        }
      }
    }
    static const Shade empty;
    m_person.flow (
      dt, input, m_world, m_view.visibility.proposed ? m_proposals : empty);
  }

  std::optional<Chore> Garden::fixture () const {
    if (!m_site.yard.water.installed () || m_view.mode == Mode::scan ||
        m_view.mode == Mode::district || (!m_view.on_foot () && !m_view.water))
      return {};
    const auto frame = camera ();
    float best = 1.f;
    std::optional<Chore> answer;
    for (const auto& task : m_person.tasks ()) {
      const auto& target = task.target;
      if (target.radius <= meters_t {})
        continue;
      auto q = frame.screen (target.at);
      if (!q)
        continue;
      const auto dist = (target.at - frame.eye).magnitude ();
      if (m_view.on_foot () && dist > 17.f * u::m)
        continue;
      const auto radius = std::clamp (
        frame.focal * scalar_value (target.radius / dist), 8.f, 39.f);
      const auto score = std::hypot (m_x - q->x (), m_y - q->z ()) / radius;
      if (score < best) {
        best = score;
        answer = task;
      }
    }
    return answer;
  }

  bool Garden::digger_hit () const {
    return m_digger.available (m_view, m_inspect, m_person) &&
           m_digger.hit (
             camera (), m_x, m_y, m_world, m_proposals, camera_visibility ());
  }

  void Garden::preview (Plant item, int except) {
    m_inspect.conflict = m_plan.conflict (m_site, item, except);
    m_inspect.preview = std::move (item);
  }

  void Garden::hover () {
    m_inspect.fixture.clear ();
    if (m_inspect.menu) {
      m_inspect.preview.reset ();
      m_inspect.conflict = {};
      auto over = m_panel.button (m_x, m_y);
      if (over && over->action == Action::place && m_inspect.at) {
        auto item = Plant::make (kinds[over->argument], *m_inspect.at);
        preview (item.placed (*m_inspect.at, m_view.snap));
      }
      return;
    }
    if (m_anchor || m_inspect.pinned || m_view.mode == Mode::scan)
      return;
    // Keep the preview still while crossing onto its own controls.
    if (m_inspect.measuring && m_inspect.start && m_view.hud &&
        m_panel.button (m_x, m_y))
      return;
    m_inspect.at.reset ();
    m_inspect.preview.reset ();
    m_inspect.conflict = {};
    if (m_x < 0 || m_y < 0 || (m_view.hud && m_panel.button (m_x, m_y)))
      return;
    if (!m_inspect.planting && !m_inspect.measuring)
      if (auto t = fixture ()) {
        m_inspect.fixture = std::string (t->label ());
        return;
      }
    if (digger_hit ())
      m_inspect.fixture = "Click to ride the digger";
    m_inspect.at = pick ();
    if (m_inspect.planting && m_inspect.at) {
      auto item = m_inspect.planting->placed (*m_inspect.at, m_view.snap);
      if (!m_site.ground.back ().sample (item.at)) {
        m_inspect.at.reset ();
        return;
      }
      m_inspect.at = item.at;
      preview (std::move (item));
    }
  }

  std::optional<plan_position_t> Garden::pick () const {
    const auto f = camera ();
    const auto ray = f.ray (m_x, m_y);
    auto ground = m_site.pick (f.eye, ray);
    if (m_inspect.measuring || (m_inspect.planting && !m_view.on_foot ()) ||
        m_view.layer == Layer::aerial || m_view.layer == Layer::drone)
      return ground ? std::optional (plan (*ground)) : std::nullopt;
    auto hit = m_world.pick (f.eye, ray, camera_visibility ());
    if (m_view.visibility.proposed) {
      const auto proposal = m_proposals.pick (f.eye, ray);
      if (proposal.kind != Block::clear &&
          (hit.kind == Block::clear || proposal.distance < hit.distance))
        hit = proposal;
    }
    if (hit.kind != Block::clear &&
        (!ground || hit.distance < (*ground - f.eye).magnitude ())) {
      // Step just inside the rim when the cursor is on the near face.
      auto q = plan (moved (f.eye, along (ray, hit.distance + .018f * u::m)));
      if (auto bed = m_world.bed_at (q, .114f * u::m))
        return bed->contains (q) ? q : plan (bed->soil);
      if (hit.kind == Block::proposal || hit.kind == Block::trunk)
        return q;
      if (m_view.on_foot () && !m_view.cutaway)
        return {};
    }
    return ground ? std::optional (plan (*ground)) : std::nullopt;
  }

  std::optional<Plant> Garden::bed_here () const {
    if (!m_inspect.at)
      return {};
    const auto at = *m_inspect.at;
    if (auto i = m_plan.find (at); i && m_plan.items[*i].kind == Kind::bed)
      return m_plan.items[*i];
    if (auto b = m_world.bed_at (at))
      return Plant::measured (m_site, *b);
    return {};
  }

  void Garden::tend (std::optional<Crop> crop) {
    if (m_view.on_foot () && m_person.water ().carrying ()) {
      say ("Set down the hose with X to tend the bed");
      return;
    }
    auto bed = bed_here ();
    if (!bed)
      return;
    Plant item = *bed;
    if (crop)
      item.crop = *crop;
    else if (m_inspect.covering)
      item.mulch = *m_inspect.covering;
    cancel ();
    if (bed->crop == item.crop && bed->mulch == item.mulch)
      return;
    if (!m_view.visibility.proposed) {
      m_view.visibility.proposed = true;
      m_layout_dirty = true;
      m_person.proposals (m_plan);
      invalidate ();
    }
    if (m_view.on_foot ()) {
      if (!m_person.place (item, true))
        say ("No clear side to reach this bed");
      else if (!crop)
        say (item.mulch.present () ? "Walking over to spread mulch"
                                   : "Removing mulch");
      else
        say (*crop == Crop::soil
               ? "Clearing the crop"
               : "Walking over to plant " + std::string (name (*crop)));
      return;
    }
    m_layouts.history ().remember (m_plan);
    m_inspect.selected = m_plan.sow (item);
    m_inspect.at = item.at;
    m_inspect.pinned = true;
    save ();
  }

  void Garden::plant_here (Plant item) {
    const auto kind = item.kind;
    if (m_view.on_foot () && m_person.water ().carrying ()) {
      say ("Set down the hose with X to plant");
      return;
    }
    if (auto reason = m_plan.conflict (m_site, item); !reason.empty ()) {
      say (std::string (reason));
      return;
    }
    if (!m_view.visibility.proposed) {
      m_view.visibility.proposed = true;
      m_person.proposals (m_plan);
      invalidate ();
    }
    if (!m_view.on_foot ()) {
      m_layouts.history ().remember (m_plan);
      m_inspect = {};
      m_inspect.at = item.at;
      m_inspect.pinned = true;
      m_inspect.selected = int (m_plan.items.size ());
      m_plan.items.push_back (item);
      save ();
    } else if (!m_person.place (item))
      say ("No clear planting spot here");
    else {
      m_inspect = {};
      say (kind == Kind::clover ? "Walking over to sow white clover"
           : kind == Kind::meadow
             ? "Walking over to sow wildflowers"
             : "Walking over to place " + std::string (name (kind)));
    }
  }

  void Garden::menu () {
    cancel ();
    if (m_view.mode == Mode::scan || m_view.mode == Mode::district)
      return;
    if (!m_view.hud)
      m_view.hud = true;
    if (fixture ()) {
      m_view.water = true;
      return;
    }
    hover ();
    if (!m_inspect.at) {
      say ("Right-click a point on the ground");
      return;
    }
    m_inspect.menu = Vec2 (m_x, m_y);
    m_inspect.pinned = true;
  }

  void Garden::click () {
    if (m_view.mode == Mode::scan)
      return;
    if (m_inspect.menu) {
      cancel ();
      return;
    }
    if (m_inspect.studying) {
      if (!m_view.on_foot ()) {
        if (auto q = pick ()) {
          m_inspect.at = q;
          m_inspect.light.reset ();
        }
        return;
      }
      cancel ();
    }
    if (!m_inspect.planting && !m_inspect.measuring &&
        (m_view.on_foot () || m_view.water)) {
      if (const auto target = fixture ()) {
        act (Action::use_fixture, target->id ());
        return;
      }
      if (digger_hit ())
        return act (Action::digger);
    }
    m_inspect.pinned = false;
    hover ();
    if (!m_inspect.at)
      return;
    auto here = *m_inspect.at;
    if (m_inspect.measuring) {
      if (!m_inspect.start)
        m_inspect.start = here;
      else if (length (here - *m_inspect.start) >= .01f * u::m) {
        m_inspect.measuring = false;
        m_inspect.pinned = true;
      }
      return;
    }
    m_inspect.start.reset ();
    if (m_inspect.planting) {
      if (m_inspect.preview)
        plant_here (*m_inspect.preview);
      return;
    }
    m_inspect.pinned = true;
    m_inspect.selected =
      m_view.visibility.proposed ? m_plan.find (here) : std::nullopt;
    if (m_view.on_foot () && m_inspect.selected &&
        m_plan.items[*m_inspect.selected].walkable ())
      m_inspect.selected.reset ();
    if (m_inspect.selected)
      m_inspect.at = m_plan.items[*m_inspect.selected].at;
    else if (m_view.on_foot ())
      act (Action::walk_to);
  }

  void Garden::pointer_button (Mouse b, bool down, points_t x, points_t y) {
    m_x = points_value (x);
    m_y = points_value (y);
    if (m_digger.mounted ()) {
      if (down) {
        m_inspect.pulse_until = m_view.elapsed + .42f * u::s;
        if (auto hit = m_view.hud ? m_panel.button (m_x, m_y) : std::nullopt) {
          if (b == Mouse::Primary && hit->action == Action::digger)
            m_digger.leave ();
          if (b == Mouse::Primary && hit->action == Action::digger_lever)
            m_digger.lever (game::SandLever (hit->argument));
          return;
        }
        m_digger.pointer (camera (), m_x, m_y);
      }
      return m_digger.button (b, down);
    }
    if (down) {
      if (m_anchor)
        cancel ();
      finish_name (true);
      m_inspect.pulse_until = m_view.elapsed + .42f * u::s;
      m_down = true;
      m_secondary = b != Mouse::Primary;
      m_dragged = false;
      m_x0 = m_x;
      m_y0 = m_y;
      m_button = m_view.hud ? m_panel.button (m_x, m_y) : std::nullopt;
      if (m_button) {
        act (m_button->action, m_button->argument, m_button->fraction (m_x));
        return;
      }
      if (m_view.on_foot () && !m_secondary && m_person.water ().armed () &&
          !m_inspect.measuring && !m_inspect.menu && !m_inspect.planting) {
        m_trigger = m_view.elapsed;
        return;
      }
      if (!m_secondary && m_inspect.planting && m_view.mode == Mode::plan) {
        m_anchor = pick ();
        return;
      }
      if (!m_secondary && m_view.visibility.proposed &&
          m_view.mode != Mode::scan && !m_inspect.planting &&
          !m_inspect.ruling () && !m_inspect.menu && !m_inspect.studying) {
        auto frame = camera ();
        if (auto q = m_site.pick (frame.eye, frame.ray (m_x, m_y))) {
          auto at = pick ();
          auto hit = at ? m_plan.find (*at) : std::nullopt;
          if (hit && !m_plan.items[*hit].existing &&
              (!m_view.on_foot () || !m_plan.items[*hit].walkable () ||
               hit == m_inspect.selected)) {
            m_anchor = plan (*q);
            m_inspect.selected = *hit;
            m_inspect.at = m_plan.items[*hit].at;
            m_inspect.pinned = true;
          }
        }
      }
    } else if (m_down) {
      m_trigger.reset ();
      if (m_dragged && m_anchor && m_inspect.planting) {
        if (m_inspect.preview)
          plant_here (*m_inspect.preview);
        else
          say ("Choose a spot on the ground");
      } else if (m_dragged && m_anchor && m_inspect.selected) {
        auto& p = m_plan.items[*m_inspect.selected];
        if (m_inspect.preview && m_inspect.conflict.empty () &&
            m_inspect.preview->at != p.at) {
          m_layouts.history ().remember (m_plan);
          p = *m_inspect.preview;
          save ();
        } else if (!m_inspect.conflict.empty ())
          say (std::string (m_inspect.conflict));
        m_inspect.at = p.at;
        m_inspect.preview.reset ();
        m_inspect.conflict = {};
      } else if (!m_button && !m_dragged) {
        m_anchor.reset ();
        if (b == Mouse::Secondary)
          menu ();
        else if (m_secondary)
          act (Action::centre);
        else
          click ();
      }
      m_anchor.reset ();
      m_button.reset ();
      m_down = false;
    }
  }

  void Garden::pointer_move (points_t x, points_t y, points_t dx, points_t dy) {
    if (m_down && dx == points_t {} && dy == points_t {}) {
      dx = x - display_points (m_x);
      dy = y - display_points (m_y);
    }
    m_x = points_value (x);
    m_y = points_value (y);
    if (m_digger.mounted ()) {
      if (!m_view.hud || !m_panel.button (m_x, m_y))
        m_digger.pointer (camera (), m_x, m_y);
      return;
    }
    if (m_down && m_button) {
      auto type = m_button->action;
      if (type == Action::date || type == Action::time ||
          type == Action::study_time || type == Action::sample_section)
        act (type, m_button->argument, m_button->fraction (m_x));
      return;
    }
    if (m_down && (m_dragged || std::hypot (m_x - m_x0, m_y - m_y0) >= 3.f)) {
      m_dragged = true;
      if (m_trigger)
        return;
      const auto frame = camera ();
      if (m_anchor && (m_inspect.selected || m_inspect.planting)) {
        auto q = m_site.pick (frame.eye, frame.ray (m_x, m_y));
        if (!q || (m_view.hud && m_panel.button (m_x, m_y))) {
          m_inspect.preview.reset ();
          m_inspect.conflict = "Release on the ground to place";
        } else if (m_inspect.planting) {
          auto item =
            m_inspect.planting->stretched (*m_anchor, plan (*q), m_view.snap);
          m_inspect.at = item.at;
          preview (std::move (item));
        } else {
          const auto i = *m_inspect.selected;
          const auto& item = m_plan.items[i];
          preview (item.placed (item.at + (plan (*q) - *m_anchor), m_view.snap),
                   i);
        }
      } else if (m_view.mode == Mode::orbit && !m_secondary &&
                 m_held.contains (Key::Shift)) {
        const auto scale = std::clamp (
          m_view.distance / frame.focal, .008f * u::m, .044f * u::m);
        m_view.lift (-points_value (dy) * scale);
      } else if (m_view.mode == Mode::plan ||
                 (m_secondary && !m_view.on_foot ())) {
        auto scale = m_view.distance / frame.focal;
        m_view.pan (
          m_site, -points_value (dx) * scale, points_value (dy) * scale);
      } else {
        if (m_inspect.menu)
          cancel ();
        m_view.look (points_value (dx), points_value (dy));
      }
    }
    hover ();
  }

  void
  Garden::pointer_scroll (points_t x, points_t y, platform::wheel_travel_t d) {
    m_x = points_value (x);
    m_y = points_value (y);
    if (m_menu.visible ())
      return;
    if (m_digger.mounted ())
      return m_digger.scroll (d);
    float delta = std::clamp (d.numerical_value_in (one), -6.f, 6.f);
    auto old = camera ();
    m_view.zoom (delta);
    if (m_view.mode == Mode::plan) {
      auto current = camera ();
      auto a = m_site.pick (old.eye, old.ray (m_x, m_y));
      auto b = m_site.pick (current.eye, current.ray (m_x, m_y));
      if (a && b)
        m_view.pan (m_site, x_of (*a) - x_of (*b), z_of (*b) - z_of (*a));
    }
    hover ();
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
    platform::Config window;
    auto options = parse (argc, argv, window);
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
    Garden garden (std::move (site), options);
    return platform::run (garden, window);
  } catch (const std::exception& e) {
    std::cerr << "Dārzs: " << e.what () << '\n';
    return -1;
  }
}
