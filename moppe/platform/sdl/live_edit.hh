#pragma once

#include <moppe/platform/live_edit.hh>
#include <moppe/shared/video.hh>

#include <filesystem>
#include <future>
#include <memory>
#include <mutex>
#include <stop_token>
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
    std::string m_rules = "[]";
    std::string m_summary, m_runner, m_space;
    bool m_preview_pending = false;
    std::unique_ptr<SDL_SharedObject, decltype (&SDL_UnloadObject)> m_host {
      nullptr, SDL_UnloadObject
    };
    int (*m_swap) (unsigned long) = nullptr;
    unsigned long m_native_revision = 0;
    bool m_native = false, m_swapped = false, m_rendered = false,
         m_restored = false;
    std::string m_context, m_thread, m_progress, m_proposal, m_base;
    std::string m_spoken, m_comment, m_location;
    std::mutex m_lock;
    std::stop_source m_stop;
    unsigned m_queries = 0;
    unsigned m_attempt = 0;
    struct Edit {
      std::string value;
      bool native;
    };
    std::vector<Edit> m_undo;
    std::future<std::string> m_job;
    std::future<std::string> m_speech;
    bool m_interrupted = false;
    std::unique_ptr<SDL_AudioStream, decltype (&SDL_DestroyAudioStream)>
      m_radio { nullptr, SDL_DestroyAudioStream };
    std::unique_ptr<SDL_AudioStream, decltype (&SDL_DestroyAudioStream)> m_mic {
      nullptr, SDL_DestroyAudioStream
    };
    bool m_talk = false, m_back = false, m_keep = false, m_undoing = false;
    std::uint64_t m_revision = 0;
    Clock::time_point m_deadline {};
    using Frames =
      std::deque<std::pair<Clock::time_point, render::FramePixels>>;
    std::shared_ptr<Frames> m_frames;
    std::unique_ptr<game::VideoRecorder> m_movie;
    Clock::time_point m_next_frame {}, m_origin {};
    bool m_video = false, m_switch = false;
    void submit (Edit edit, bool undo);
    void notice (Phase result);
    void speak (std::string line);
    void progress (std::string text);
    std::string request (std::string input,
                         std::string context,
                         std::unique_ptr<game::VideoRecorder> movie,
                         bool build);

  public:
    VoiceEditor ();
    ~VoiceEditor ();
    void rendered (unsigned long long turn);
    void update (SDL_Gamepad* pad, bool active, render::Renderer& renderer);
  };
}
