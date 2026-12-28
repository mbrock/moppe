// What a launch takes of its own frames: the still named on the command
// line (--screenshot), the screenshot key's numbered series and the poses
// beside it, the video key's clips, and a video recorded from start to
// end (MOPPE_VIDEO, tools/record), which also sets how the world steps.
#ifndef MOPPE_GAME_FRAME_CAPTURE_HH
#define MOPPE_GAME_FRAME_CAPTURE_HH

#include <moppe/game/frame_view.hh>
#include <moppe/game/snapshot_note.hh>
#include <moppe/platform/platform.hh>
#include <moppe/render/renderer.hh>
#include <moppe/render/text.hh>
#include <moppe/shared/atmosphere.hh>
#include <moppe/shared/video.hh>

#include <cmath>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>

namespace moppe::game {
  class GeneratedWorld;
  class SkyClock;

  // References are read only while queuing this frame. The GPU callback
  // owns the resulting text, even when the player has changed worlds.
  struct SnapshotContext {
    const GeneratedWorld& world;
    const SkyClock& sky;
    clock_time_t clock;
    play_time_t played;
    position_t player;
    bool moon;
  };

  class FrameCapture {
  public:
    explicit FrameCapture (std::string screenshot_path);
    ~FrameCapture ();

    // A launch told to record itself: MOPPE_VIDEO names the file, and
    // beside it MOPPE_VIDEO_SECONDS how long the video runs before the
    // game quits (otherwise until it is quit), MOPPE_VIDEO_START the
    // seconds of play to let pass first, MOPPE_VIDEO_FPS 30 or 60,
    // MOPPE_VIDEO_SPEED a whole number of times faster than life, and
    // MOPPE_VIDEO_HEIGHT a height to scale to. The world then advances a
    // sixtieth of a second per rendered frame, so the video is even
    // however long its frames took (tools/record).
    struct VideoPlan {
      std::string path;
      int fps = 30;
      seconds_t seconds = 0.0f * u::s;
      seconds_t start = 0.0f * u::s;
      int speed = 1;
      int height = 0;
      bool audio = false;
      // A remote control's taps are timed by drawn frames.
      bool driven = false;
    };

    // Whether the launch takes the still named on its command line.
    bool taking_still () const noexcept {
      return !m_screenshot_path.empty ();
    }

    // Whether the launch records a planned video.
    bool video_planned () const noexcept {
      return m_video_plan.has_value ();
    }

    // With MOPPE_VIDEO_AUDIO=1 the film consumes the game's stereo mix.
    // The host must leave its audio device closed for the entire take.
    bool video_audio () const noexcept {
      return m_video_plan && m_video_plan->audio;
    }

    // Whether the last before_frame queued an image for the encoder.
    bool took_video_frame () const noexcept {
      return m_took_video_frame;
    }

    // Captures and recordings draw each frame they are given however long
    // that takes; only play keeps pace with the display.
    bool keeping_pace () const noexcept {
      return !video_planned () && !taking_still ();
    }

    // How many 1/60 s steps of the world this drawn frame stands for in a
    // planned video: two in a 30 fps take, and many while the time before
    // it begins goes by unseen.
    int video_steps () const;

    // Lets a frame of a recorded mix go by without a picture, because the
    // video does not keep it. The mix needs every step on its own, so
    // video_steps leaves it one. Returns false when this frame must be
    // drawn.
    bool pass_unseen (platform::Audio& source);

    // Counts the frames a planned video's steps stood for beyond one.
    void skip_video_frames (int frames) noexcept {
      m_video_render_frame += frames;
    }

    // The moment of a planned video drawn so far, for its remote
    // control: its seconds after the host clock's epoch, and before the
    // epoch until play shows.
    std::optional<platform::host_time_t> script_seconds (bool playing) const;

    // The screenshot key: the next frame drawn is kept.
    void request_snapshot (bool annotate = false) noexcept {
      m_snapshot_requested = true;
      m_annotate = annotate;
    }

    bool editing_note () const noexcept {
      return m_note.has_value ();
    }

    void note_text (std::string_view input) {
      m_note->append (input);
    }
    // True when the editor closed.
    bool note_key (platform::Key key);
    void draw_note (render::Renderer& r, const render::Font& font) const;

    // The video key: a clip starts, or the one recording ends.
    void toggle_clip ();

    // Ends any video being recorded, before quitting.
    void finish_video ();

    // After begin_frame succeeds, asks the renderer for the still
    // when its delay is up, for a requested snapshot (with its pose, at
    // `play_time` under `sun_height`, daylight.hh's old reading of the
    // sun: a half at the horizon), and for a video's frame. Returns
    // whether the still was asked for this frame.
    bool before_frame (render::Renderer& r,
                       const FrameView& frame,
                       const SnapshotContext& context,
                       bool opening_active,
                       const Soundscape& audio = {});
    // After the frame: a launch whose still is taken quits.
    void after_frame (bool still_taken, platform::Audio& source);

  private:
    static std::optional<VideoPlan> plan_video ();

    // How many of the world's steps one of the video's frames spans.
    static int video_stride (const VideoPlan& plan) noexcept {
#ifdef __EMSCRIPTEN__
      // The page samples its canvas itself.
      if (plan.path == "canvas" && plan.speed == 1)
        return 1;
#endif
      return 60 / plan.fps * plan.speed;
    }

    // Whether a planned video draws the world after `index` steps.
    bool draws_video_frame (int index) const;

    // The plan's first frame, counted in the world's steps.
    int first_video_frame () const {
      return static_cast<int> (
        std::lround (seconds_value (m_video_plan->start) * 60.0f));
    }

    // Hands this frame to the video being recorded, if it is one of the
    // frames the video takes.
    void record_frame (render::Renderer& r,
                       bool opening_active,
                       const Soundscape& audio);

    std::string next_clip_path ();

    // The screenshot key and the video key drop their files into one
    // per-run timestamped directory.
    const std::string& snapshot_directory ();

    // The in-game screenshot key's frames number on through a run, so a
    // walk through the world becomes a reviewable series.
    std::string next_snapshot_path ();

    // Beside each screenshot, the camera that took it as a `shot` line for
    // data/opening.txt: printed to the log (on the Xbox, LocalState's
    // log.txt) and gathered in the run directory's shots.txt.
    std::string record_shot_pose (const FrameView& frame,
                                  const std::string& path,
                                  const SnapshotContext& context,
                                  render::Viewport viewport,
                                  render::Viewport scene);

    std::string m_screenshot_path;
    int m_screenshot_frames = 0;
    bool m_snapshot_requested = false;
    bool m_annotate = false;
    bool m_save_error = false;
    std::optional<SnapshotNote> m_note;
    std::string m_snapshot_directory;
    int m_snapshot_count = 0;
    VideoRecorder m_video;
    bool m_took_video_frame = false;
    std::optional<VideoPlan> m_video_plan = plan_video ();
#ifndef __EMSCRIPTEN__
    std::unique_ptr<std::FILE, decltype (&std::fclose)> m_pcm { nullptr,
                                                                std::fclose };
#endif
    int m_video_render_frame = 0;
    bool m_video_saw_flight = false;
    int m_clip_count = 0;
    bool m_video_done = false;
  };
}

#endif
