#include "snapshot_build.hh"
#include <moppe/environment.hh>
#include <moppe/game/frame_capture.hh>
#include <moppe/game/land.hh>
#include <moppe/game/opening.hh>
#include <moppe/game/sky_clock.hh>
#include <moppe/game/world_cache.hh>
#include <moppe/platform/platform.hh>
#include <moppe/render/panels.hh>
#include <moppe/shared/soundtrack.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string_view>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

namespace moppe::game {
  FrameCapture::FrameCapture (std::string screenshot_path)
      : m_screenshot_path (std::move (screenshot_path)) {}

  FrameCapture::~FrameCapture () = default;

  bool FrameCapture::draws_video_frame (int index) const {
    const VideoPlan& plan = *m_video_plan;
    if (plan.driven)
      return true;
    const int first = first_video_frame ();
    // The renderer frees what it no longer needs as frames complete, so
    // even a pre-roll nobody sees draws one frame in twenty.
    if (index < first - 120)
      return index % 20 == 0;
    // From two seconds before the take, draw at the pace of its frames.
    // The picture's history and motion blur then settle as they do in a
    // game running at that rate.
    return (first - index) % video_stride (plan) == 0;
  }

  int FrameCapture::video_steps () const {
    // Warm up the mix as well as the picture. A cut into a horn or an
    // echo needs exactly the same history as the uncut take.
    if (!m_video_plan || m_video_done || video_audio ())
      return 1;
    int steps = 1;
    while (!draws_video_frame (m_video_render_frame + steps - 1))
      ++steps;
    return steps;
  }

  bool FrameCapture::pass_unseen (platform::Audio& source) {
    if (!video_audio () || m_video_done ||
        draws_video_frame (m_video_render_frame))
      return false;
    ++m_video_render_frame;
    m_took_video_frame = false;
    after_frame (false, source);
    return true;
  }

  std::optional<platform::host_time_t>
  FrameCapture::script_seconds (bool playing) const {
    if (!m_video_plan)
      return std::nullopt;
    return platform::host_time (playing ? m_video_render_frame / 60.0 : -1.0);
  }

  void FrameCapture::toggle_clip () {
    if (m_video.recording ())
      finish_video ();
    else if (!m_video_plan)
      m_video.begin (next_clip_path (), 30);
  }

  void FrameCapture::finish_video () {
    m_video.finish ();
#ifndef __EMSCRIPTEN__
    if (m_pcm && std::fclose (m_pcm.release ()) != 0)
      throw std::runtime_error ("video: closing stereo track failed");
#endif
  }

  bool FrameCapture::before_frame (render::Renderer& r,
                                   const FrameView& frame,
                                   const SnapshotContext& context,
                                   bool opening_active,
                                   const Soundscape& audio) {
    m_took_video_frame = false;
    static const int screenshot_delay = [] {
      if (const char* frames = moppe::environment ("MOPPE_SCREENSHOT_FRAMES"))
        return std::max (1, ::atoi (frames));
      return 30;
    }();
    const bool captured =
      !m_screenshot_path.empty () && ++m_screenshot_frames >= screenshot_delay;
    if (captured)
      r.request_screenshot (m_screenshot_path);
    if (m_snapshot_requested) {
      m_snapshot_requested = false;
      const std::string path = next_snapshot_path ();
      const auto json = record_shot_pose (
        frame, path, context, r.viewport_pixels (), r.scene_pixels ());
      r.request_screenshot (path, json);
      if (m_annotate) {
        m_note.emplace (SnapshotNote { path, json, {} });
        m_save_error = false;
      }
    }
    record_frame (r, opening_active, audio);
    return captured;
  }

  void FrameCapture::after_frame (bool still_taken, platform::Audio& source) {
    // One block per simulation frame, including those between images at
    // 30 fps. A pre-roll advances the filters without writing to disk.
    if (video_audio () && !m_video_done) {
      using Audio = platform::Audio;
      static_assert (Audio::rate % 60 == 0 && sizeof (Audio::Stereo) == 8);
      std::array<Audio::Stereo, Audio::rate / 60> block;
      source.mix (block);
#ifdef __EMSCRIPTEN__
      // Copy before the next block reuses this part of the wasm stack.
      EM_ASM (
        {
          const begin = $1 >>> 2;
          globalThis['moppeFrame'](
            Module['canvas'], $0, HEAPF32.slice (begin, begin + $2), false);
        },
        m_video_render_frame - 1,
        block.data (),
        block.size () * 2);
#else
      if (m_pcm && std::fwrite (block.data (),
                                sizeof (Audio::Stereo),
                                block.size (),
                                m_pcm.get ()) != block.size ())
        throw std::runtime_error ("video: writing stereo track failed");
#endif
    }
#ifdef __EMSCRIPTEN__
    // Read the canvas before the browser composites it. A landing ends
    // an audio take without adding the walker's first idle frame.
    else if (m_video_plan && m_video_plan->path == "canvas") {
      EM_ASM (
        { globalThis['moppeFrame'](Module['canvas'], $0, null, !!$1); },
        m_video_render_frame - 1,
        int (m_video_done));
      if (m_video_done)
        platform::request_quit ();
    }
#endif
    if (!still_taken)
      return;
    m_screenshot_path.clear ();
    platform::request_quit ();
  }

  std::optional<FrameCapture::VideoPlan> FrameCapture::plan_video () {
    const char* path = moppe::environment ("MOPPE_VIDEO");
    if (!path || !*path)
      return std::nullopt;
    VideoPlan plan;
    plan.path = path;
    if (const char* audio = moppe::environment ("MOPPE_VIDEO_AUDIO"))
      plan.audio = std::string_view (audio) == "1";
#ifdef __EMSCRIPTEN__
    plan.audio &= plan.path == "canvas";
#endif
    const auto number = [] (const char* name, float otherwise) {
      const char* value = moppe::environment (name);
      return value ? (float)::atof (value) : otherwise;
    };
    plan.driven = moppe::environment ("MOPPE_CONTROL_FILE") != nullptr;
    plan.fps = number ("MOPPE_VIDEO_FPS", 30.0f) > 45.0f ? 60 : 30;
    plan.seconds =
      seconds (std::max (0.0f, number ("MOPPE_VIDEO_SECONDS", 0.0f)));
    plan.start = seconds (std::max (0.0f, number ("MOPPE_VIDEO_START", 0.0f)));
    plan.speed =
      std::max (1, static_cast<int> (number ("MOPPE_VIDEO_SPEED", 1.0f)));
    plan.height =
      std::max (0, static_cast<int> (number ("MOPPE_VIDEO_HEIGHT", 0.0f)));
    return plan;
  }

  void FrameCapture::record_frame (render::Renderer& r,
                                   bool opening_active,
                                   const Soundscape& audio) {
    const auto take = [&] {
      m_took_video_frame = true;
      m_video.request (r, audio);
    };
    const int index = m_video_render_frame++;
    if (!m_video_plan) {
      // A video begun with V takes every second frame as they come.
      if (m_video.recording () && index % 2 == 0)
        take ();
      return;
    }
    if (m_video_done)
      return;
    const VideoPlan& plan = *m_video_plan;
    const int first = first_video_frame ();
    if (index < first && !plan.audio)
      return;
    // A video of a drone flight (`flight` or `river`) is over when the flight
    // lands: what follows is only the walker standing at the trailhead.
    static const bool flight_only = [] {
      const char* opening = moppe::environment ("MOPPE_OPENING");
      return opening && (std::string_view (opening) == "river" ||
                         std::string_view (opening) == "flight");
    }();
    if (flight_only && opening_active)
      m_video_saw_flight = true;
    const bool landed = flight_only && m_video_saw_flight && !opening_active;
#ifdef __EMSCRIPTEN__
    if (plan.path == "canvas") {
      m_video_done = plan.audio && landed;
      return;
    }
#endif
    if (index < first && !landed)
      return;
    if (index == first && !landed) {
      m_video.begin (plan.path, plan.fps, plan.height);
#ifndef __EMSCRIPTEN__
      if (plan.audio && m_video.recording ()) {
        m_pcm.reset (std::fopen ((plan.path + ".f32").c_str (), "wbx"));
        if (!m_pcm)
          throw std::runtime_error ("video: cannot open stereo track");
      }
      const auto path = moppe::environment ("MOPPE_VIDEO_AUDIO");
      if (!plan.audio && m_video.recording () && path && *path) {
        const auto mode = moppe::environment ("MOPPE_VIDEO_AUDIO_MODE");
        const std::string_view mix = mode && *mode ? mode : "full";
        if (mix != "body" && mix != "full")
          throw std::runtime_error ("video audio mode must be body or full");
        m_video.soundtrack (
          path, mix == "body" ? SoundtrackMix::body : SoundtrackMix::full);
      }
#endif
    }
    const bool sample = (index - first) % video_stride (plan) == 0;
    // The last image owns a full interval of sound, even when only
    // every second or fourth image goes to the encoder.
    if (!m_video.recording () || landed ||
        ((!plan.audio || sample) && plan.seconds > seconds (0.0f) &&
         m_video.frames () >=
           std::lround (seconds_value (plan.seconds) * plan.fps))) {
      finish_video ();
      m_video_done = true;
      platform::request_quit ();
      return;
    }
    if (sample)
      take ();
  }

  std::string FrameCapture::next_clip_path () {
    std::ostringstream path;
    path << snapshot_directory () << "/clip-" << std::setfill ('0')
         << std::setw (3) << m_clip_count++ << ".mp4";
    return path.str ();
  }

  const std::string& FrameCapture::snapshot_directory () {
    namespace fs = std::filesystem;
    if (m_snapshot_directory.empty ()) {
      char stamp[32];
      const std::time_t now = std::time (nullptr);
      std::strftime (
        stamp, sizeof stamp, "run-%Y%m%d-%H%M%S", std::localtime (&now));
      fs::path directory = fs::path ("screenshots") / stamp;
      std::error_code error;
      fs::create_directories (directory, error);
      if (error) {
        directory = fs::temp_directory_path () / "moppe-screenshots" / stamp;
        fs::create_directories (directory, error);
      }
      m_snapshot_directory = directory.string ();
    }
    return m_snapshot_directory;
  }

  std::string FrameCapture::next_snapshot_path () {
    std::ostringstream path;
    path << snapshot_directory () << "/shot-" << std::setfill ('0')
         << std::setw (3) << m_snapshot_count++ << ".png";
    std::cerr << "moppe: screenshot " << path.str () << '\n';
    return path.str ();
  }

  std::string FrameCapture::record_shot_pose (const FrameView& frame,
                                              const std::string& path,
                                              const SnapshotContext& context,
                                              render::Viewport viewport,
                                              render::Viewport scene) {
    namespace fs = std::filesystem;
    const auto name = fs::path (path).stem ().string ();
    const auto& camera = frame.camera;
    const auto& light = frame.lighting;
    const auto& recipe = context.world.recipe ();
    const auto played = seconds_into_play (context.played);
    const auto sun_height = context.sky.sky ().sun_height;
    const auto line =
      format_opening_shot (name,
                           camera.position,
                           camera.forward,
                           camera.field_of_view,
                           seconds (static_cast<float> (played)),
                           sun_height);
    std::cerr << "moppe: pose: " << line << '\n';
    std::ofstream shots (fs::path (m_snapshot_directory) / "shots.txt",
                         std::ios::app);
    if (!(shots << line << '\n'))
      std::cerr << "moppe: cannot append the shot to shots.txt\n";

    // Capture full precision separately from the compact, pasteable
    // pose. Clock hours are independent of seconds into play.
    const std::time_t now = std::time (nullptr);
    char stamp[32] {};
    if (const auto* utc = std::gmtime (&now))
      std::strftime (stamp, sizeof stamp, "%Y-%m-%dT%H:%M:%SZ", utc);
    const auto weather = context.sky.forecast (context.clock);
    const auto hours = hours_since_midnight (context.clock);
    const auto time_of_day = hours - 24.0 * std::floor (hours / 24.0);
    const int second =
      static_cast<int> (std::floor (time_of_day * 3600.0)) % 86400;
    const auto machine = driven_machine (frame.actors.active_mode);
    const auto driver =
      machine ? machine : passenger_in (frame.actors.active_mode);
    const auto mode = frame.actors.camera_mode;
    const auto& graphics = frame.graphics;
    std::ostringstream data;
    data.imbue (std::locale::classic ());
    data << std::setprecision (std::numeric_limits<float>::max_digits10);
    const auto vector = [&] (const Vec3& v) {
      data << '[' << v[0] << ", " << v[1] << ", " << v[2] << ']';
    };
    data << "{\n  \"schema\": \"moppe.shot.v1\","
         << "\n  \"image\": \"" << name << ".png\","
         << "\n  \"captured_utc\": \"" << stamp << "\","
         << "\n  \"build\": {\"version\": " << std::quoted (MOPPE_SHOT_VERSION)
         << ", \"revision\": " << std::quoted (MOPPE_SHOT_REVISION) << "},"
         << "\n  \"world\": {\"seed\": " << recipe.seed ().value
         << ", \"profile\": \""
         << terrain::profile_id (recipe.generation_profile ())
         << "\", \"resolution\": " << recipe.resolution () << ", \"size_m\": ";
    vector (extent_value (recipe.extent ()));
    data << ", \"sea_level_m\": " << meters_value (recipe.water_datum ())
         << ", \"backend\": \""
         << terrain::backend_name (context.world.evolution_backend ())
         << "\", \"tag\": \"0x" << std::hex << std::setfill ('0')
         << std::setw (8) << context.world.world_tag () << std::dec
         << "\", \"land_version\": " << LAND_VERSION
         << ", \"cache_version\": " << world_cache_version ()
         << ", \"recipe\": " << std::quoted (recipe_cache_identity (recipe))
         << ", \"realm\": \"" << (context.moon ? "moon" : "earth") << "\"},"
         << "\n  \"time\": {\"local\": \"" << std::setw (2) << second / 3600
         << ':' << std::setw (2) << second / 60 % 60 << ':' << std::setw (2)
         << second % 60 << "\", \"hours_since_midnight\": "
         << std::setprecision (std::numeric_limits<double>::max_digits10)
         << time_of_day << ", \"world_hours\": " << hours
         << ", \"play_seconds\": " << played
         << ", \"frame_seconds\": " << seconds_into_play (frame.at) << "},"
         << std::setprecision (std::numeric_limits<float>::max_digits10)
         << "\n  \"weather\": {\"kind\": ";
    if (weather)
      data << std::quoted (sky_kind_name (*weather));
    else
      data << "null";
    data << ", \"cloud_cover\": " << light.cloudiness.numerical_value_in (one)
         << ", \"rain\": " << light.rain.numerical_value_in (one)
         << ", \"mist\": " << light.mist.numerical_value_in (one)
         << ", \"sun_height\": " << light.sun_height.numerical_value_in (one)
         << ", \"sun_direction\": ";
    vector (direction_value (light.sky_sun));
    data << "},\n  \"player\": {\"position_m\": ";
    vector (position_value (context.player));
    data << ", \"vehicle\": ";
    if (driver)
      data << std::quoted (machine_kind (*driver).name);
    else
      data << "null";
    data << ", \"speed_kmh\": "
         << frame.hud.speed.numerical_value_in (si::kilo<si::metre> / si::hour);
    // The lens can look sideways or remain level in a rollover. Preserve
    // the rendered body independently, including a bike's additional lean.
    // A guest's machine belongs to the host, not to this player's fleet.
    if (machine) {
      visit (frame.actors.fleet, *machine, [&] (Machine, const auto& pose) {
        data << ", \"vehicle_pose\": {\"position_m\": ";
        vector (position_value (pose.position));
        data << ", \"forward\": ";
        if constexpr (requires { pose.render_orientation; }) {
          vector (direction_value (pose.render_orientation));
          data << ", \"up\": ";
          vector (direction_value (pose.render_normal));
          data << ", \"fork_rad\": " << radians_value (pose.fork);
        } else {
          vector (direction_value (pose.forward));
          data << ", \"up\": ";
          vector (direction_value (pose.up));
        }
        if constexpr (requires { pose.lean; })
          data << ", \"lean_rad\": " << radians_value (pose.lean);
        if constexpr (requires { pose.steer; })
          data << ", \"steer_rad\": " << radians_value (pose.steer);
        data << '}';
      });
    }
    data << "},\n  \"camera\": {\"position_m\": ";
    vector (position_value (camera.position));
    data << ", \"eye_residual_m\": ";
    vector (displacement_value (camera.eye_residual));
    data << ", \"forward\": ";
    vector (direction_value (camera.forward));
    data << ", \"frame_forward\": ";
    vector (direction_value (camera.frame_forward));
    data << ", \"up\": ";
    vector (direction_value (camera.up));
    data << ", \"heading_deg\": "
         << heading_degrees (camera.forward).numerical_value_in (u::deg)
         << ", \"pitch_deg\": "
         << pitch_degrees (camera.forward).numerical_value_in (u::deg)
         << ", \"fov_deg\": "
         << camera.field_of_view.numerical_value_in (u::deg)
         << ", \"near_m\": " << meters_value (camera.near_plane)
         << ", \"far_m\": " << meters_value (camera.far_plane)
         << ", \"mode\": \""
         << (frame.scene == FrameSceneMode::Cinematic ? "cinematic"
             : mode == CAM_CHASE                      ? "chase"
             : mode == CAM_FRONT                      ? "front"
                                                      : "helmet")
         << "\"},"
         << "\n  \"render\": {\"width_px\": " << viewport.width
         << ", \"height_px\": " << viewport.height
         << ", \"scene_width_px\": " << scene.width
         << ", \"scene_height_px\": " << scene.height << ", \"scene_scale\": "
         << graphics.scene_scale.numerical_value_in (one)
         << ", \"scale_override\": "
         << graphics.render_scale_override.numerical_value_in (one)
         << ", \"contact_view\": "
         << std::quoted (contact_names[std::size_t (graphics.contact_view)])
         << ", \"rock_view\": "
         << std::quoted (rock_names[std::size_t (graphics.rock_view)])
         << ", \"terrain_distance_m\": "
         << meters_value (frame.terrain_distance)
         << "},\n  \"shot\": " << std::quoted (line) << "\n}\n";
    const auto json = data.str ();
    save_shot_sidecar (path, json);
    return json;
  }

  bool FrameCapture::note_key (platform::Key key) {
    using platform::Key;
    if (key == Key::Backspace)
      m_note->backspace ();
    if (key != Key::Enter && key != Key::Escape)
      return false;
    if (key == Key::Enter && !m_note->save ()) {
      m_save_error = true;
      return false;
    }
    m_note.reset ();
    return true;
  }

  void FrameCapture::draw_note (render::Renderer& r,
                                const render::Font& font) const {
    using namespace render;
    const auto width = display_points (r.width_pts ());
    const auto height = display_points (r.height_pts ());
    const auto w = std::min (width - 24.f * u::pt, 530.f * u::pt);
    const auto x = (width - w) * .5f;
    const auto y =
      height - 122.f * u::pt - std::min (44.f * u::pt, height * .08f);
    const auto left = x + 17.f * u::pt;
    const auto right = x + w - 17.f * u::pt;
    const DisplayColor paper (.99f, .966f, .89f), amber (1.f, .75f, .37f),
      subdued (.69f, .75f, .76f);
    const auto full = 1.f * opacity[one];
    DrawList dl;
    TextList text;
    ui::fill_rounded_rect (dl,
                           { x, y, w, 122.f * u::pt },
                           10.f * u::pt,
                           DisplayColor (.053f, .098f, .116f),
                           .993f * opacity[one]);
    ui::fill_rounded_rect (
      dl,
      { x + 11.f * u::pt, y + 39.f * u::pt, w - 22.f * u::pt, 42.f * u::pt },
      5.f * u::pt,
      DisplayColor (.014f, .045f, .06f),
      full);
    const auto label = [&] (points_t px,
                            points_t dy,
                            std::string_view s,
                            points_t size,
                            DisplayColor color,
                            TextAlign align = TextAlign::Left) {
      font.draw (text,
                 points_value (px),
                 points_value (y + dy),
                 s,
                 ui::make_style (size, color),
                 align);
    };
    label (left, 26.f * u::pt, "Bug report", 17.f * u::pt, amber);
    label (right,
           25.f * u::pt,
           m_note->image.filename ().string (),
           13.f * u::pt,
           subdued,
           TextAlign::Right);
    const auto style = ui::make_style (16.f * u::pt, paper);
    const auto start = left + 6.f * u::pt;
    const auto line =
      font.visible_tail (m_note->message, style, right - start - 8.f * u::pt);
    if (m_note->message.empty ())
      label (start + 5.f * u::pt,
             66.f * u::pt,
             "What did you notice?",
             16.f * u::pt,
             subdued);
    else
      label (start, 66.f * u::pt, line, 16.f * u::pt, paper);
    const auto caret = start + font.measure (line, style) * u::pt;
    ui::fill_rect (
      dl,
      { caret + 1.f * u::pt, y + 50.f * u::pt, 1.5f * u::pt, 20.f * u::pt },
      amber,
      full);
    label (left,
           106.f * u::pt,
           m_save_error ? "Save failed  ·  Enter to retry" : "Enter  Save note",
           13.f * u::pt,
           m_save_error ? amber : paper);
    label (right,
           106.f * u::pt,
           "Esc  Skip note",
           13.f * u::pt,
           subdued,
           TextAlign::Right);
    r.draw_hud_text (text);
    r.draw_hud (dl);
  }
}
