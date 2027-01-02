#ifndef MOPPE_GAME_VIDEO_HH
#define MOPPE_GAME_VIDEO_HH

// Recording the game to a video file: finished frames
// (render::Renderer::request_frame) go as raw pixels down a pipe to an
// ffmpeg that encodes H.264 into an MP4. ffmpeg is the one on PATH -- the
// development shell has it -- or the one MOPPE_FFMPEG names; without one,
// or on a platform that cannot start a program, nothing is recorded.
//
// The GPU, the game and the encoder all work at once. A frame reaches the
// recording a little after it was asked for, and its own thread feeds the
// pipe. The game waits only when the encoder falls several frames behind.

#include <moppe/render/renderer.hh>

#include <memory>
#include <string>

namespace moppe::game {
  struct Soundscape;
  enum class SoundtrackMix;

  class VideoRecorder {
  public:
    VideoRecorder ();
    VideoRecorder (const VideoRecorder&) = delete;
    VideoRecorder& operator= (const VideoRecorder&) = delete;
    ~VideoRecorder ();

    // Begins a recording to `path` at `fps` frames a second, scaled to
    // `height` pixels high when that is not zero. The encoder starts with
    // the first frame, whose size it takes.
    void begin (std::string path, int fps, int height = 0);
    // A companion WAV follows the encoder clock. Start it after begin,
    // before the first image. Silent captures need no mixer.
    void soundtrack (const std::string& path, SoundtrackMix mix);
    // One more frame of it, the one being drawn. A frame of another size
    // than the first ends the recording.
    void request (render::Renderer&, const Soundscape&);
    // Silent recording from already captured pixels, on the caller's clock.
    void append (render::FramePixels pixels);
    // Ends the recording. The file is complete once the frames asked for
    // have arrived, which Renderer::finish_frames makes sure of.
    void finish ();

    bool recording () const;
    // The frames asked for so far.
    int frames () const;

  private:
    struct Take;
    std::shared_ptr<Take> m_take;
  };
}

#endif
