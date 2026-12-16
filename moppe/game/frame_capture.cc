#include <moppe/environment.hh>
#include <moppe/game/frame_capture.hh>
#include <moppe/game/opening.hh>
#include <moppe/game/soundtrack.hh>
#include <moppe/platform/platform.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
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

  int FrameCapture::video_steps (bool driven) const {
    // Warm up the mix as well as the picture. A cut into a horn or an
    // echo needs exactly the same history as the uncut take.
    if (!m_video_plan || m_video_done || driven || video_audio ())
      return 1;
    const int first = static_cast<int> (
      std::lround (seconds_value (m_video_plan->start) * 60.0f));
    return std::clamp (first - 120 - m_video_render_frame, 1, 20);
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
    if (m_audio) {
      m_audio->finish ();
      m_audio.reset ();
    }
  }

  bool FrameCapture::before_frame (render::Renderer& r,
                                   const FrameView& frame,
                                   seconds_t play_time,
                                   proportion_t sun_height,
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
      r.request_screenshot (path);
      record_shot_pose (frame, path, play_time, sun_height);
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
      if (m_audio) {
        r.request_frame ([this, audio] (const render::FramePixels& frame) {
          const auto before = m_video.frames ();
          m_video.add (frame);
          if (m_audio && m_video.frames () > before)
            m_audio->add (audio);
        });
        return;
      }
      r.request_frame (
        [this] (const render::FramePixels& frame) { m_video.add (frame); });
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
    const int first =
      static_cast<int> (std::lround (seconds_value (plan.start) * 60.0f));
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
        namespace fs = std::filesystem;
        if (fs::weakly_canonical (path) == fs::weakly_canonical (plan.path))
          throw std::runtime_error ("video and audio need separate files");
        m_audio = std::make_unique<Soundtrack> (
          path,
          plan.fps,
          mix == "body" ? Soundtrack::Mix::body : Soundtrack::Mix::full);
      }
#endif
    }
    const bool sample = (index - first) % (60 / plan.fps * plan.speed) == 0;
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

  void FrameCapture::record_shot_pose (const FrameView& frame,
                                       const std::string& path,
                                       seconds_t play_time,
                                       proportion_t sun_height) {
    const std::string name = std::filesystem::path (path).stem ().string ();
    const std::string line = format_opening_shot (name,
                                                  frame.camera.position,
                                                  frame.camera.forward,
                                                  frame.camera.field_of_view,
                                                  play_time,
                                                  sun_height);
    std::cerr << "moppe: pose: " << line << '\n';
    std::ofstream shots (std::filesystem::path (m_snapshot_directory) /
                           "shots.txt",
                         std::ios::app);
    shots << line << '\n';
  }
}
