#pragma once

#include <moppe/platform/live_edit.hh>

#include <filesystem>
#include <future>
#include <memory>
#include <vector>

#include <SDL3/SDL.h>

namespace moppe::render {
  class Renderer;
}

namespace moppe::platform::sdl {
  class VoiceEditor : public LiveEdit {
    using Clock = std::chrono::steady_clock;
    std::filesystem::path m_work, m_save;
    std::string m_source, m_current = "mapped", m_candidate, m_audio;
    std::string m_context;
    unsigned m_attempt = 0;
    std::vector<std::string> m_undo;
    std::future<std::string> m_job;
    std::unique_ptr<SDL_AudioStream, decltype (&SDL_DestroyAudioStream)> m_mic {
      nullptr, SDL_DestroyAudioStream
    };
    bool m_talk = false, m_back = false, m_keep = false, m_undoing = false;
    std::uint64_t m_revision = 0;
    Clock::time_point m_deadline {};
    using Frames = std::deque<std::pair<Clock::time_point, std::string>>;
    std::shared_ptr<Frames> m_frames;
    Clock::time_point m_pressed {}, m_next_frame {};
    bool m_video = false, m_switch = false;
    void submit (std::string expression, bool undo);
    void notice (Phase result);

  public:
    VoiceEditor ();
    ~VoiceEditor ();
    void update (SDL_Gamepad* pad, bool active, render::Renderer& renderer);
  };
}
