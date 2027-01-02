#include <moppe/shared/video.hh>

#include <moppe/environment.hh>
#include <moppe/shared/soundtrack.hh>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

// Starting an encoder needs a shell and a pipe: the desktops have them.
#if (defined(__linux__) || (defined(__APPLE__) && TARGET_OS_OSX)) &&           \
  !defined(__EMSCRIPTEN__)
#define MOPPE_VIDEO_PIPE 1
#include <csignal>
#include <cstdlib>
#endif

namespace moppe::game {
  namespace video_parts {
    // A word the shell reads as itself.
    std::string quoted (const std::string& word) {
      std::string out = "'";
      for (const char c : word)
        out += c == '\'' ? std::string ("'\\''") : std::string (1, c);
      return out + "'";
    }
  }

  // One recording. Frames still on the GPU keep it alive after the
  // recorder has moved on, and the last of them completes the file.
  struct VideoRecorder::Take {
    std::string path;
    int fps = 30;
    int scaled_height = 0;
    std::unique_ptr<Soundtrack> audio;
    int asked = 0;
    int arrived = 0;
    bool ended = false;
    // Set on either thread when the encoder will take no more.
    std::atomic<bool> failed = false;

    ~Take () {
      // Soundtrack closes its stream without throwing on destruction.
      audio.reset ();
      close ();
    }

    void receive (render::FramePixels frame, const Soundscape& scene) {
      ++arrived;
      if (add (std::move (frame)) && audio)
        audio->add (scene);
      settle ();
    }

    // Completes the files once nothing more is on its way.
    void settle () {
      if (!ended || arrived < asked)
        return;
      close ();
      if (const auto track = std::move (audio))
        track->finish ();
    }

#ifdef MOPPE_VIDEO_PIPE
    // Enough to ride out a slow frame, about 50 MB at 1080p.
    static constexpr std::size_t most_waiting = 8;

    std::FILE* pipe = nullptr;
    int width = 0;
    int height = 0;
    int written = 0;
    std::mutex mutex;
    std::condition_variable changed;
    std::deque<std::vector<std::uint8_t>> waiting;
    bool complete = false;
    std::thread writer;

    bool add (render::FramePixels frame) {
      if (failed)
        return false;
      if (!pipe && !start (frame)) {
        failed = true;
        return false;
      }
      if (frame.width != width || frame.height != height ||
          frame.rgb.size () != std::size_t (width) * std::size_t (height) * 3) {
        std::cerr << "moppe: video: the frame changed size\n";
        failed = true;
        return false;
      }
      std::unique_lock lock (mutex);
      changed.wait (lock,
                    [&] { return waiting.size () < most_waiting || failed; });
      if (failed)
        return false;
      waiting.push_back (std::move (frame.rgb));
      changed.notify_all ();
      return true;
    }

    bool start (const render::FramePixels& frame) {
      if (frame.width <= 0 || frame.height <= 0 || fps <= 0) {
        std::cerr << "moppe: video: invalid frame dimensions or framerate\n";
        return false;
      }
      const char* named = moppe::environment ("MOPPE_FFMPEG");
      const std::string ffmpeg = video_parts::quoted (named ? named : "ffmpeg");
      if (std::system (
            ("command -v " + ffmpeg + " >/dev/null 2>&1").c_str ())) {
        std::cerr << "moppe: video: no ffmpeg on PATH (the development shell "
                     "has one; MOPPE_FFMPEG names another)\n";
        return false;
      }
      // An encoder that dies must not take the game with it.
      std::signal (SIGPIPE, SIG_IGN);
      width = frame.width;
      height = frame.height;
      // H.264's 4:2:0 wants even dimensions.
      std::ostringstream filter;
      if (scaled_height > 0)
        filter << "scale=-2:" << std::max (2, scaled_height / 2 * 2)
               << ":flags=lanczos";
      else
        filter << "pad=ceil(iw/2)*2:ceil(ih/2)*2";
      std::ostringstream command;
      command << ffmpeg << " -hide_banner -loglevel error -y"
              << " -f rawvideo -pix_fmt rgb24 -video_size " << width << 'x'
              << height << " -framerate " << fps << " -i -"
              << " -vf " << video_parts::quoted (filter.str ())
              << " -c:v libx264 -preset medium -crf 18 -pix_fmt yuv420p"
              << " -movflags +faststart " << video_parts::quoted (path);
      pipe = ::popen (command.str ().c_str (), "w");
      if (!pipe) {
        std::cerr << "moppe: video: could not start ffmpeg\n";
        return false;
      }
      std::cerr << "moppe: video: recording " << width << 'x' << height
                << " at " << fps << " fps to " << path << std::endl;
      writer = std::thread ([this] { feed (); });
      return true;
    }

    // The writer thread: every waiting frame in order, then the end.
    void feed () {
      for (;;) {
        std::vector<std::uint8_t> rgb;
        {
          std::unique_lock lock (mutex);
          changed.wait (lock, [&] { return !waiting.empty () || complete; });
          if (waiting.empty ())
            return;
          rgb = std::move (waiting.front ());
          waiting.pop_front ();
          changed.notify_all ();
        }
        if (!write (rgb)) {
          std::cerr << "moppe: video: ffmpeg stopped taking frames\n";
          const std::lock_guard lock (mutex);
          failed = true;
          changed.notify_all ();
          return;
        }
        ++written;
      }
    }

    bool write (const std::vector<std::uint8_t>& rgb) {
      std::size_t done = 0;
      while (done < rgb.size ()) {
        const std::size_t n =
          std::fwrite (rgb.data () + done, 1, rgb.size () - done, pipe);
        if (n == 0) {
          if (errno != EINTR)
            return false;
          std::clearerr (pipe);
        }
        done += n;
      }
      return true;
    }

    void close () {
      if (!pipe)
        return;
      {
        const std::lock_guard lock (mutex);
        complete = true;
        changed.notify_all ();
      }
      writer.join ();
      const int status = ::pclose (std::exchange (pipe, nullptr));
      if (status == 0)
        std::cerr << "moppe: video: wrote " << path << ", " << written
                  << " frames, " << static_cast<float> (written) / fps << " s"
                  << std::endl;
      else
        std::cerr << "moppe: video: ffmpeg failed writing " << path
                  << std::endl;
    }
#else
    bool add (render::FramePixels) {
      return false;
    }
    void close () {}
#endif
  };

  VideoRecorder::VideoRecorder () = default;
  VideoRecorder::~VideoRecorder () = default;

  void VideoRecorder::begin (std::string path, int fps, int height) {
    finish ();
#ifdef MOPPE_VIDEO_PIPE
    m_take = std::make_shared<Take> ();
    m_take->path = std::move (path);
    m_take->fps = fps;
    m_take->scaled_height = height;
#else
    (void)path;
    (void)fps;
    (void)height;
    std::cerr << "moppe: video: this platform cannot record\n";
#endif
  }

  bool VideoRecorder::recording () const {
    return m_take && !m_take->failed;
  }

  int VideoRecorder::frames () const {
    return m_take ? m_take->asked : 0;
  }

  void VideoRecorder::soundtrack (const std::string& path, SoundtrackMix mix) {
    if (!recording ())
      return;
    if (m_take->asked || m_take->audio)
      throw std::logic_error ("video: the recording has already started");
    namespace fs = std::filesystem;
    std::error_code ec;
    if (fs::weakly_canonical (path) == fs::weakly_canonical (m_take->path) ||
        fs::equivalent (path, m_take->path, ec))
      throw std::runtime_error ("video and audio need separate files");
    m_take->audio = std::make_unique<Soundtrack> (path, m_take->fps, mix);
  }

  void VideoRecorder::request (render::Renderer& r, const Soundscape& audio) {
    if (!recording ())
      return;
    ++m_take->asked;
    r.request_frame (
      [take = m_take, scene = m_take->audio ? audio : Soundscape {}] (
        render::FramePixels p) { take->receive (std::move (p), scene); });
  }

  void VideoRecorder::append (render::FramePixels pixels) {
    if (!recording () || m_take->audio || !m_take->add (std::move (pixels)))
      throw std::runtime_error ("video encoder");
    ++m_take->asked;
    ++m_take->arrived;
  }

  void VideoRecorder::finish () {
    if (const auto take = std::exchange (m_take, nullptr)) {
      take->ended = true;
      take->settle ();
    }
  }
}
