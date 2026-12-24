#include "garden.hh"
#include "existing.hh"
#include "house.hh"
#include "plot.hh"
#include "yard.hh"

#include <moppe/gfx/signal.hh>
#include <moppe/render/surface_detail.hh>
#include <moppe/shared/irrigation_audio.hh>
#include <moppe/shared/yard_audio.hh>

#include <chrono>
#include <cmath>
#include <iostream>

namespace moppe::garden {
  Garden::Garden (Survey site, Options options, Panel& panel)
      : m_site (std::move (site)), m_options (std::move (options)),
        m_layouts (m_options.plan, m_options.resume),
        m_plan (m_layouts.start (m_site)), m_person (m_site), m_panel (panel) {
    const auto& o = m_options;
    if (o.mode == Mode::scan && m_site.scan_date.empty ())
      throw std::invalid_argument (
        "There is no registered scan in this survey");
    if ((o.layer == Layer::aerial && !m_site.source.aerial) ||
        (o.layer == Layer::drone && !m_site.source.drone)) {
      if (o.layer == Layer::aerial)
        load_reference ();
      if (o.layer == Layer::aerial && m_view.reference) {
        m_view.show_reference = true;
        m_options.layer = Layer::terrain;
        m_options.mode = Mode::plan;
      } else
        throw std::invalid_argument ("No photograph for this plot");
    }
    m_view.go (m_site, o.mode);
    m_christmas = Christmas::load (m_site);
    m_view.christmas = m_christmas.has_value ();
    m_view.outings = m_christmas && m_christmas->outings;
    const bool eve = m_christmas && m_view.on_foot ();
    m_view.date (m_site,
                 o.date.value_or (eve ? date_from ("2026-12-24") : m_view.day));
    m_view.hour = o.hour.value_or (eve ? 16.f * si::hour : m_view.hour);
    m_options.hour = m_view.hour;
    m_view.layer = o.layer;
    m_view.labels = o.labels;
    m_view.avatar = o.avatar.value_or (m_christmas ? 2 : 0);
    if (o.toast && (!m_christmas || o.mode != Mode::garden))
      throw std::invalid_argument (
        "The toast needs a Christmas lounge in Garden mode");
    if (o.mode == Mode::garden && m_christmas) {
      const auto& room = m_christmas->lounge;
      const auto d = direction_value (room.forward);
      m_view.target = room.ground ().world (.42f * u::m, .52f * u::m);
      m_view.heading = degrees_t (std::atan2 (-d[0], d[2]) * u::rad);
      m_view.pitch = 11.f * u::deg;
      m_view.distance = 12.3f * u::m;
      m_inside = 1.f * proportion[one];
      say ("God jul!  ·  Find the sparkling bottle");
      if (o.toast)
        m_christmas->start ();
    }
    m_view.hide_trees = o.hide;
    m_view.hud = o.hud;
    m_view.cinematic = o.cinematic;
    if (!o.reference.empty ()) {
      open_reference (o.reference);
      m_options.reference.clear ();
    }
    if (o.centre || o.range || o.heading || o.pitch || o.focus_height)
      m_view.whole_plot = false;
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

  // Keep the open design alive while trying changes to the site. No
  // layer is replaced until every layout fits and the new scene loads.
  std::unique_ptr<Garden> Garden::edit_site (render::Renderer& r) {
    Options config;
    config.directory = m_site.directory;
    config.projects = m_options.projects;
    config.plan = existing_file (m_site);
    config.mode = Mode::plan;
    config.date = m_view.day;
    config.hour = m_view.hour;
    auto bare = read_plot (m_site.directory);
    if (bare.plot_id != m_site.plot_id ||
        bare.source.revision != m_site.source.revision)
      throw std::runtime_error ("Survey changed on disk. Reopen this garden.");
    auto session =
      std::make_unique<Garden> (std::move (bare), std::move (config), m_panel);
    session->m_view.editing_site = true;
    session->m_view.snap = m_view.snap;
    session->m_view.reference = m_view.reference;
    session->m_view.show_reference = m_view.show_reference;
    session->m_original = session->m_plan;
    session->setup (r, m_w, m_h);
    session->say (
      "Model what is already here. Save site updates every layout.");
    m_down = false;
    m_button.reset ();
    return session;
  }

  std::unique_ptr<Garden> Garden::apply_site (render::Renderer& r,
                                              const Garden& previous) {
    const auto file = existing_file (m_site);
    auto bare = read_plot (m_site.directory);
    if (bare.plot_id != m_site.plot_id ||
        bare.source.revision != m_site.source.revision ||
        Plan::read (m_site, file) != *m_original)
      throw std::runtime_error ("Site changed on disk. Discard and reopen.");
    // Load planting records against the frames they were drawn on.
    auto layouts = previous.m_layouts.list (previous.m_site);
    auto survey = with_existing (bare, m_plan, layouts);
    auto result = std::make_unique<Garden> (
      std::move (survey), previous.m_options, m_panel);
    result->m_view = previous.m_view;
    result->m_view.rain = {};
    result->m_layouts = previous.m_layouts;
    // Do not let undo bring back an item inside a newly measured house.
    result->m_layouts.discard_if ([&] (const Plan& p) {
      return new_conflict (m_site, result->m_site, p) != nullptr;
    });
    result->m_plan = previous.m_plan;
    result->setup (r, m_w, m_h);
    m_plan.save (m_site, file);
    result->say ("Site saved for every layout.");
    return result;
  }

  Garden::~Garden () {
#if !MOPPE_THREADLESS
    m_cancel.request_stop ();
#endif
  }

  void Garden::setup (render::Renderer& r, int width, int height) {
    resize (width, height);
    std::cerr << "Dārzs: loading " << m_site.name
              << (m_site.planar () ? " from plot\n" : " from survey\n");
    {
      const auto* detail =
        m_site.source.kalna ? render::surface_detail (r) : nullptr;
      auto parts = prepare_site (m_site, m_world, detail);
      m_scene.load (r, m_site, m_world, parts);
    }
    m_digger.load (m_site);
    m_proposals = m_plan.shadows (m_site);
    compare_light ();
    auto spawn = m_view.on_foot () ? m_view.target : m_site.spawn ();
    m_person.load (spawn, m_view.heading, visible_plan ());
    if (m_view.outings) {
      m_driveway = parking ()[0];
      m_person.parked (parking ());
    }
    sync_supply ();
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
    std::cerr << "Dārzs: ready, " << m_site.trees.size () << " crowns, "
              << m_site.parcel.corners ().size () << " parcel corners, "
              << m_plan.items.size () << " proposals\n";
  }

  void Garden::resize (int w, int h) {
    m_w = w;
    m_h = h;
    m_view.fit (m_site, w, h);
  }

  game::Soundscape Garden::listen (const game::SkyReading& sky,
                                   const Frame& view) const {
    game::Soundscape audio;
    if (toasting ()) {
      const auto t = m_christmas->time;
      audio.arrival =
        t >= Christmas::clink && t < Christmas::clink + .3f * u::s;
      audio.cork = t >= Christmas::pop && t < Christmas::pop + .3f * u::s;
    }
    if (!m_view.on_foot ())
      return audio;
    if (m_christmas) {
      const auto distance = (view.focus - m_christmas->lounge.at).magnitude ();
      const auto gain = 1.f - smoothstep (4.f, 23.f, meters_value (distance));
      audio.carol =
        (m_person.indoors () ? .86f : .38f) * gain * proportion[one];
      if (audio.cork || audio.arrival)
        audio.carol *= .35f;
    }
    if (m_view.riding) {
      const auto& ride = m_christmas->rides[int (*m_view.riding)];
      auto pace = abs (ride.speed).numerical_value_in (u::m / u::s);
      audio.wind = (.25f + .035f * pace) * proportion[one];
      if (*m_view.riding == Ride::bike) {
        audio.bike.pipe.gain = .65f * proportion[one];
        audio.bike.speed = pace / 14.f * proportion[one];
        audio.bike.throttle =
          std::abs (game::input_value (m_fleet->bike ().thrust ())) *
          proportion[one];
        audio.bike.scrub = m_fleet->bike ().skid ();
      } else if (*m_view.riding == Ride::car) {
        audio.diesel.gain = .52f * proportion[one];
        audio.throttle =
          std::abs (game::input_value (m_fleet->car ().throttle ())) *
          proportion[one];
      } else {
        audio.boots.phase =
          std::fmod (meters_value (abs (ride.travel)) / 2.6f, 1.f) *
          proportion[one];
        audio.boots.strength = std::min (1.f, pace) * proportion[one];
        audio.boots.hardness = .95f * proportion[one];
      }
      return audio;
    }
    const auto pose = m_person.pose ();
    const auto& steps = toasting () ? m_christmas->marcel : pose;
    audio.wearer.gain =
      (m_view.mode == Mode::walk ? .89f : .65f) * proportion[one];
    audio.boots.phase = steps.stride_phase;
    const auto speed = steps.stride_speed.numerical_value_in (u::m / u::s);
    if (steps.grounded && speed > .1f)
      audio.boots.strength = std::min (1.f, .28f * speed) * proportion[one];
    audio.boots.hardness =
      (m_site.parcel.contains (plan (pose.position)) ? .15f : .72f) *
      proportion[one];
    auto nearby = 0.f;
    m_person.obstacles ().visit (
      pose.position, 23.f * u::m, [&] (const mov::Trunk& tree) {
        const auto d = length (plan (tree.root) - plan (pose.position));
        nearby += std::max (0.f, 1.f - scalar_value (d / (23.f * u::m)));
      });
    audio.canopy = std::min (1.f, .13f * nearby) * proportion[one];
    const auto shelter = m_inside.numerical_value_in (one);
    audio.boots.hardness +=
      (.78f * proportion[one] - audio.boots.hardness) * shelter;
    audio.wind = (.52f - .43f * shelter) * proportion[one];
    audio.birds =
      sky.daylight * (.29f + .58f * audio.canopy.numerical_value_in (one));
    audio.birds *= 1.f - .67f * shelter;
    if (!m_view.visibility.foliage) {
      audio.canopy *= .24f;
      audio.birds *= .19f;
    }
    if (m_person.supply ().installed () || m_digger.sand ().natural ||
        !m_person.doors ().empty ()) {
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
      if (m_person.supply ().installed ())
        game::irrigation::listen (
          audio, m_person.water (), m_person.supply (), source);
      m_digger.listen (audio, source (m_site.yard.sand.at, 8.f * u::m));
      game::yard::listen (
        audio.yard,
        m_person.yard ().doors[game::yard::store],
        source (game::yard::threshold (m_site.yard, game::yard::store).at,
                12.f * u::m),
        true);
      for (int i = 0; i < int (m_person.doors ().size ()); ++i)
        game::yard::listen (
          audio.yard,
          m_person.doors ()[i],
          source (m_site.interior.doors[i].threshold ().at, 12.f * u::m));
    }
    if (pose.pick_age < game::WalkerPose::pick_time) {
      audio.yard.source.gain = .83f * proportion[one];
      auto t = seconds_value (pose.pick_age);
      auto pulse = [] (float d) { return std::exp (-d * d); };
      audio.yard.grains = pulse ((t - .39f) / .16f) * proportion[one];
      audio.yard.impact = .58f * pulse ((t - .405f) / .045f) * proportion[one];
    }
    return audio;
  }

  void Garden::tick (seconds_t dt, int number) {
    m_view.elapsed += dt;
    if (m_christmas && m_view.on_foot ()) {
      const bool film = toasting ();
      m_christmas->advance (dt);
      if (!film && !m_view.riding && !m_wheel.open () &&
          m_inspect.until <= m_view.elapsed &&
          (m_view.avatar == 3 || m_person.indoors ())) {
        const auto now = seconds_value (m_christmas->idle);
        const auto phase = std::fmod (now, 48.f);
        auto cue = [&] (float start, const char* line) {
          if (phase >= start && phase - seconds_value (dt) < start)
            say (std::string ("Marcel: ") + line);
        };
        if (m_person.indoors ()) {
          cue (5, "Zo, dat zit lekker!");
          cue (14, "Heel mooi, die sneeuw.");
          cue (34, "Waar is de afstandsbediening?");
        } else {
          cue (10, "Wat een mooie tuin!");
          cue (36, "Brrr… tijd voor warme chocomel!");
        }
      }
      if (film) {
        if (!toasting ())
          m_reset = true;
        return;
      }
    }
    if (m_wheel.open ())
      m_wheel.tick (dt);
    picture_ready ();
    if (m_layout_picker.valid () &&
        m_layout_picker.wait_for (std::chrono::seconds (0)) ==
          std::future_status::ready)
      layout_action (Action::layout_import, 0);
    if (m_print.valid () && m_print.wait_for (std::chrono::seconds (0)) !=
                              std::future_status::timeout) {
      try {
        auto files = m_print.get ();
        std::cout << "Dārzs: saved " << files.a3 << " and " << files.a4 << '\n';
#ifdef __EMSCRIPTEN__
        m_menu.notice = "A3 and A4 plans ready to download";
#else
        m_menu.notice = "Saved A3 and A4 in Plans / Layouts";
#endif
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
    if (!m_inspect.editing && !m_wheel.open ()) {
      int f = int (m_held.contains (Key::W)) - int (m_held.contains (Key::S));
      int r = int (m_held.contains (Key::D)) - int (m_held.contains (Key::A));
      if (m_view.riding) {
        drive (dt);
        follow_ride (dt);
        m_view.target = m_christmas->rides[int (*m_view.riding)].at;
        return;
      }
      if (m_view.on_foot ()) {
        if (r || f) {
          m_to_driveway = false;
          m_boarding.reset ();
          m_digger.cancel_approach ();
          m_inspect.menu.reset ();
          m_inspect.preview.reset ();
        }
        auto step = m_person.advance (
          dt, { m_view.heading, r, f, m_held.contains (Key::Shift) });
        if (step.blocked) {
          m_to_driveway = false;
          m_boarding.reset ();
          m_digger.cancel_approach ();
          say ("No clear path. Try a nearby spot.");
        }
        if (m_to_driveway && !m_person.busy ()) {
          m_to_driveway = false;
          const auto at =
            m_driveway.ground ().world (-2.2f * u::m, 4.6f * u::m);
          if (!m_person.indoors () && m_person.walk (at)) {
            const auto centre =
              m_driveway.world (displacement (.85f * u::m, {}, {}));
            auto d =
              direction_value (direction_of (centre - m_site.on_ground (at)));
            m_view.heading = degrees_t (std::atan2 (d[0], -d[2]) * u::rad);
            m_view.pitch = -18.f * u::deg;
            m_view.distance = 7.5f * u::m;
          }
        }
        if (m_boarding && !m_person.busy ())
          return board (*m_boarding);
        if (step.tended) {
          m_inspect = {};
          say (*step.tended == Care::water ? "Watered · Growing"
                                           : "Harvested · Water to grow again");
        }
        if (step.placed) {
          m_layouts.history ().remember (m_plan);
          const auto& item = *step.placed;
          if (step.sowing)
            m_plan.sow (item);
          else
            m_plan.items.push_back (item);
          m_inspect = {};
          save ();
          if (!m_view.editing_site && !m_layouts.unsaved ()) {
            if (step.sowing) {
              auto result = std::string (name (item.crop)) + " · " +
                            std::string (name (item.mulch.material));
              if (item.mulch.present ()) {
                auto cm =
                  std::lround (meters_value (item.mulch.thickness) * 100);
                result += " " + std::to_string (cm) + " cm";
              }
              say (result);
            } else
              say (std::string (name (item.kind)) + " in place");
          }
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
    const auto lift = m_person.cutaway () ? 1.f : 0.f;
    m_inside = (lift + (m_inside.numerical_value_in (one) - lift) *
                         std::exp (-8.f * t)) *
               proportion[one];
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
      auto fraction = float (number) / std::max (1, m_options.frames - 1);
      if (m_options.end)
        m_view.hour =
          *m_options.hour + fraction * (*m_options.end - *m_options.hour);
      if (m_options.turn)
        m_view.heading = m_initial + *m_options.turn * fraction;
    }
  }

  bool Garden::draw (render::Renderer& r, game::Soundscape& sound) {
    if (!m_inspect.studying && !m_view.visibility.buildings) {
      m_view.visibility.buildings = true;
      m_reset = true;
      invalidate ();
    }
    if (m_changed) {
      m_inspect.light.reset ();
      m_layout_dirty = true;
      m_proposals = m_plan.shadows (m_site);
      m_person.plantings (m_plan);
      m_person.proposals (visible_plan ());
      sync_supply ();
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
    m_scene.vegetation (r,
                        m_site,
                        m_plan,
                        m_view,
                        m_view.on_foot () && !m_view.mature_crops ? &m_person
                                                                  : nullptr);
    if (m_inspect.ruling () && m_inspect.levels)
      m_scene.levels (r, m_site);
    study (r);
    if (m_view.routes ())
      routes (r);
    m_digger.prepare (r);
    auto frame = camera ();
    auto sky = sky_at (m_site, m_view.day, m_view.hour);
    auto fp = frame.params (sky, m_view.elapsed, m_view.haze (m_site));
    std::array<render::LocalLight, 4> lamps;
    if (m_christmas && m_view.on_foot ()) {
      const auto lamp =
        [&] (displacement_t at, meters_t reach, DisplayColor color) {
          return render::LocalLight { .source = m_christmas->lounge.world (at),
                                      .axis = unit_direction ({ 0, -1, 0 }),
                                      .reach = reach,
                                      .color = color,
                                      .shape = render::LocalLight::Shape::spill,
                                      .lens = false };
        };
      using u::m;
      lamps = { lamp (displacement (-.58f * m, 2.36f * m, -2.95f * m),
                      4.f * m,
                      { 1.f, .53f, .17f }),
                lamp (displacement (.25f * m, 2.47f * m, 1.24f * m),
                      5.f * m,
                      { 1.f, .68f, .39f }),
                lamp (displacement (1.72f * m, 1.64f * m, -2.46f * m),
                      2.8f * m,
                      { 1.f, .46f, .12f }),
                lamp (displacement (4.3f * m, 2.25f * m, .3f * m),
                      4.5f * m,
                      { .95f, .61f, .32f }) };
      if (m_view.riding == Ride::car && direction_value (sky.sun)[1] < .08f) {
        const auto car = *m_christmas->rides[int (Ride::car)].chassis;
        for (int i = 0; i < 2; ++i)
          lamps[i] = { .source = car.world (displacement (
                         (i ? .73f : -.73f) * m, .68f * m, 2.49f * m)),
                       .axis = car.forward,
                       .reach = 39.f * m,
                       .color = { 1.f, .91f, .78f },
                       .shape = render::LocalLight::Shape::dipped };
      }
      fp.lights = lamps;
      if (direction_value (sky.sun)[1] < 0)
        fp.ambient = { .31f, .36f, .51f };
    }
    if (m_view.mode == Mode::garden && !toasting ()) {
      const auto& home = m_site.interior;
      const auto& floor = m_person.show_loft () ? home.loft : home.floor;
      if (floor && m_inside > .005f * proportion[one]) {
        fp.cutaway = game::indoor::cutaway (room_for (*floor), frame.eye, {});
        fp.cutaway.amount = m_inside;
      }
    }
    if (m_view.landscape ()) {
      fp.bloom = fp.auto_exposure = true;
      fp.lens_flare = !m_view.on_foot () || !m_person.indoors ();
      if (m_view.cinematic)
        fp.render_scale_override = 1.f * scale_factor[one];
      // Let the sky and the reflected-light pass supply the fill outdoors.
      fp.ambient =
        mix_display (fp.ambient, sky.ambient, .54f * blend_weight[one]);
    }
    if (m_view.mode == Mode::scan)
      fp.clear_color = DisplayColor (.17f, .22f, .21f);
    if (m_reset) {
      r.reset_temporal_state ();
      m_reset = false;
    }
    if (!r.begin_frame (fp))
      return false;
    m_scene.draw (r,
                  m_site,
                  frame,
                  m_view,
                  sky,
                  m_plan,
                  m_inspect,
                  m_person,
                  m_digger,
                  m_christmas && m_view.on_foot () ? &*m_christmas : nullptr);
    if (m_view.landscape ()) {
      const bool daylight = direction_value (sky.sun)[1] > .02f;
      if (daylight || !fp.lights.empty ())
        r.apply_light_shafts ({ .sun_dir = sky.sun,
                                .sun_color = sky.light_diffuse,
                                .strength = (daylight ? .55f : 0.f) * one });
      if (toasting ())
        r.apply_depth_of_field (
          { .focus_distance = (frame.focus - frame.eye).magnitude (),
            .max_blur = 6.f * u::pt,
            .near_strength = .7f * proportion[one],
            .far_strength = .48f * proportion[one] });
    }
    m_panel.swedish (m_view.christmas);
    if (toasting () && m_view.hud)
      m_panel.toast (r, frame, m_christmas->time);
    else if (m_wheel.open ())
      m_panel.wheel (r, frame, m_wheel, m_inspect, m_choices);
    else if (m_view.hud)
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
    if (m_cursor && draws_cursor ())
      draw_cursor (r);
    if (!m_snapshot.empty ()) {
      r.request_screenshot (m_snapshot.string ());
      m_snapshot.clear ();
    }
    sound = listen (sky, frame);
    return true;
  }

  void Garden::report () const {
    std::cerr << "Dārzs: gardener at " << meters_value (x_of (m_person.feet ()))
              << " " << meters_value (z_of (m_person.feet ())) << ", "
              << m_plan.items.size () << " proposals, "
              << (m_person.busy () ? "en route" : "resting") << "\n";
    const auto& water = m_person.water ();
    const auto& arm = m_digger.sand ().digger;
    if (m_digger.mounted () || arm.tipped > cubic_meters_t {})
      std::cerr << "Dārzs: digger "
                << (m_digger.mounted () ? "mounted" : "parked") << ", scoop "
                << scalar_value (arm.load / Watering::litre) << " L, poured "
                << scalar_value (arm.tipped / Watering::litre) << " L\n";
    if (water.supply_open || water.carrying () || water.serial)
      std::cerr << "Dārzs: "
                << game::irrigation::hint (water, m_person.supply ().service)
                << ", landed "
                << scalar_value (m_person.watering ().landed / Watering::litre)
                << " L, on beds "
                << scalar_value (m_person.watering ().in_beds / Watering::litre)
                << " L\n";
  }

  Visibility Garden::camera_visibility () const {
    auto visible = m_view.visibility;
    visible.foliage = false;
    visible.open_store = m_view.on_foot () && m_person.at_store ();
    visible.lift_roofs =
      m_view.cutaway || (m_view.mode == Mode::garden && m_person.cutaway ());
    return visible;
  }

  Frame Garden::camera () const {
    if (m_view.riding) {
      const auto dir = direction_value (m_chase.forward ());
      const radians_t fov =
        (64.f + 22.f * m_widening.numerical_value_in (one)) * u::deg;
      const auto right = normalized (cross (dir, Vec3 (0, 1, 0)));
      return { m_chase.position (),
               m_chase.state ().target,
               dir,
               right,
               cross (right, dir),
               display_points (m_w),
               display_points (m_h),
               display_points (m_h) * (m_w < m_h ? .43f : .5f) /
                 std::tan (radians_value (fov) * .5f) };
    }
    auto frame = m_view.frame (m_site, m_w, m_h);
    if (toasting ())
      return m_christmas->camera (frame);
    const auto visible = camera_visibility ();
    if (m_view.on_foot () &&
        (m_inside > .005f * proportion[one] || m_person.upstairs ())) {
      if (m_view.mode == Mode::garden) {
        auto view = m_view;
        const auto lift = m_inside.numerical_value_in (one);
        // Orbit and zoom remain live on both sides of the threshold.
        const auto elevation = std::clamp (
          game::indoor::elevation - view.pitch, 34.f * u::deg, 79.f * u::deg);
        const auto zoom = scalar_value (view.distance / (7.4f * u::m));
        view.pitch += (-elevation - view.pitch) * lift;
        view.distance +=
          (std::clamp (game::indoor::boom * zoom, 3.2f * u::m, 14.f * u::m) -
           view.distance) *
          lift;
        // Keep the sofa and the shelf in the same shot on a narrow phone.
        const auto portrait =
          m_christmas && m_w < m_h
            ? lift * std::min (1.f, (1.f - float (m_w) / m_h) * 2)
            : 0.f;
        view.target +=
          plan (along (spatial::left_of (spatial::bearing (view.heading)),
                       .62f * portrait * u::m));
        frame = view.frame (m_site, m_w, m_h);
        frame.focal *= 1.f - .32f * portrait;
      }
      if (m_person.upstairs () || m_person.climbing ()) {
        const auto offset =
          displacement ({},
                        m_person.ground ().height (m_view.target) -
                          m_site.walking_level (m_view.target),
                        {});
        frame.eye = moved (frame.eye, offset);
        frame.focus = moved (frame.focus, offset);
      }
      if (m_person.cutaway () || m_inside > .35f * proportion[one])
        return frame;
    }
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
      view.pitch += (std::min (view.pitch, -76.f * u::deg) - view.pitch) * lift;
      frame = view.frame (m_site, m_w, m_h);
      // Keep the coil and the gardener together above the controls.
      const auto centre = m_site.on_ground (m_view.target, 1.1f * u::m);
      const auto offset = (centre - frame.focus) * (.47f * lift);
      frame.eye = moved (frame.eye, offset);
      frame.focus = moved (frame.focus, offset);
    }
    if (m_view.mode == Mode::garden) {
      const auto origin =
        at_height (m_view.target,
                   m_person.ground ().height (m_view.target) + 1.18f * u::m);
      auto ray = direction_of (frame.eye - origin);
      Hit wall = m_world.first (origin, ray, visible);
      // Backing into a wall at a tap should keep both hands in sight.
      // Swing the boom up before shortening it, keeping the same bearing.
      if ((wall.kind == Block::structure || wall.kind == Block::building) &&
          !visible.open_store &&
          wall.distance < (frame.eye - origin).magnitude () &&
          wall.distance < 5.f * u::m) {
        auto view = m_view;
        const auto lift =
          1.f - smoothstep (1.8f, 5.f, meters_value (wall.distance));
        view.pitch +=
          (std::min (view.pitch, -78.f * u::deg) - view.pitch) * lift;
        frame = view.frame (m_site, m_w, m_h);
        ray = direction_of (frame.eye - origin);
        wall = m_world.first (origin, ray, visible);
      }
      if (visible.proposed) {
        const auto built = m_proposals.first (origin, ray, visible);
        if (built.kind != Block::clear &&
            (wall.kind == Block::clear || built.distance < wall.distance))
          wall = built;
      }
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

  void Garden::say (std::string message) {
    m_inspect.message = std::move (message);
    m_inspect.until = m_view.elapsed + 3.f * u::s;
  }

  void Garden::clock (hours_t h) {
    auto shifted = std::fmod (h.numerical_value_in (si::hour) + 24.f, 24.f);
    m_view.hour = shifted * si::hour;
  }

  void Garden::routes (render::Renderer& r) {
    if (m_layout_dirty && !m_anchor) {
      m_access.layout (m_site, visible_plan ());
      m_layout_dirty = false;
      m_origin_dirty = true;
    }
    const auto& w = m_person.supply ();
    std::optional<meters_t> reach;
    if (m_view.layer == Layer::hose)
      reach = w.service.reach ();
    const bool measure =
      m_origin_dirty || m_painted_reach.has_value () != reach.has_value ();
    if (measure) {
      if (reach)
        m_access.measure_taps (m_site, w);
      else
        m_access.measure (m_view.departure.point (m_site, w));
      m_origin_dirty = false;
      m_inspect.reach.reset ();
    }
    const bool paint = measure || reach != m_painted_reach;
    if (paint) {
      m_scene.access (r, m_site, m_access, reach);
      m_painted_reach = reach;
    }
    if (reach && (paint || !m_inspect.reach)) {
      if (!m_inspect.reach)
        m_inspect.reach =
          m_access.beds (m_site, m_world.beds (), visible_plan ());
      m_inspect.reach->assess (w.service);
    }
    m_inspect.source = m_access.start ();
    m_inspect.trip.reset ();
    if (!m_inspect.at || !m_site.parcel.contains (*m_inspect.at) || m_anchor)
      return;
    m_inspect.trip =
      m_access.to (*m_inspect.at, m_site, visible_plan (), m_world);
    if (reach && m_inspect.trip)
      m_inspect.source = m_inspect.trip->line.front ();
  }

  const Plan& Garden::visible_plan () const {
    static const Plan empty;
    return m_view.visibility.proposed ? m_plan : empty;
  }

  void Garden::sync_supply () {
    const auto& w = m_person.supply ();
    if (!w.installed ()) {
      m_view.water = false;
      if (m_view.layer == Layer::hose)
        m_view.layer = Layer::routes;
    }
    const auto at = m_view.departure.from;
    if (at != Station::pin && !std::ranges::contains (departures (w), at))
      m_view.departure = {};
  }

  void Garden::show_plan (bool visible) {
    if (m_view.visibility.proposed == visible)
      return;
    m_view.visibility.proposed = visible;
    if (!visible)
      m_view.difference = false;
    // The same meshes and indexed shadows are ready when it comes back.
    // Walking, routes and the live sun study depend on what is visible.
    m_person.proposals (visible_plan ());
    sync_supply ();
    m_layout_dirty = m_reset = true;
    invalidate ();
  }

  void Garden::invalidate () {
    m_inspect.light.reset ();
    m_map.reset ();
    m_scene.clear_heat ();
#if MOPPE_THREADLESS
    m_study.reset ();
#else
    m_cancel.request_stop ();
#endif
    m_due = m_view.elapsed + .10f * u::s;
  }

  void Garden::study (render::Renderer& r) {
#if MOPPE_THREADLESS
    // Let the page present frames and change the study while tracing.
    // invalidate() drops unfinished work before the next batch can run.
    if (!m_study && !m_map && (m_view.layer == Layer::sun || m_export) &&
        m_view.elapsed >= m_due) {
      m_study.emplace (m_site,
                       m_world,
                       m_view.day,
                       m_view.visibility,
                       .5f * u::m,
                       &m_proposals,
                       m_view.difference ? light_reference () : nullptr);
      m_next_reading = 0;
    }
    if (m_study) {
      using Clock = std::chrono::steady_clock;
      const auto until = Clock::now () + std::chrono::milliseconds (6);
      do {
        m_study->sample (m_next_reading, m_next_reading + 16);
        m_next_reading += 16;
      } while (m_next_reading < m_study->size () && Clock::now () < until);
      if (m_next_reading >= m_study->size ()) {
        m_map = std::move (*m_study).finish ();
        m_study.reset ();
        m_scene.heat (r, m_site, *m_map);
      }
    }
#else
    if (m_job.valid () && m_job.wait_for (std::chrono::seconds (0)) ==
                            std::future_status::ready) {
      auto result = m_job.get ();
      if (!m_cancel.stop_requested ()) {
        m_map = std::move (result);
        m_scene.heat (r, m_site, *m_map);
      }
    }
    if (!m_map && !m_job.valid () && (m_view.layer == Layer::sun || m_export) &&
        m_view.elapsed >= m_due) {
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
#endif
    if (m_map && m_export) {
      m_export = false;
      try {
        auto file = m_map->save (m_site,
                                 m_site.directory.parent_path () / "exports",
                                 m_view.visibility.proposed ? m_layouts.title ()
                                                            : "Survey",
                                 m_other ? m_layouts.other_title () : "Survey");
        say ("Saved " + file.filename ().string ());
      } catch (const std::exception& e) {
        say ("Export failed");
        std::cerr << e.what () << '\n';
      }
    }
  }

  void Garden::compare_light () {
    m_other.reset ();
    if (auto other = m_layouts.comparison (m_site))
      m_other = other->shadows (m_site);
  }

  void Garden::save (bool geometry) {
    if (m_view.editing_site)
      say ("Editing the shared site. Save site when ready.");
    else {
      try {
        m_layouts.save (m_site, m_plan);
        say ("Plan saved");
      } catch (const std::exception& e) {
        say ("Save failed. Use Layouts to save a copy.");
        std::cerr << e.what () << '\n';
      }
    }
    if (geometry) {
      m_changed = true;
      invalidate ();
    }
  }
}
