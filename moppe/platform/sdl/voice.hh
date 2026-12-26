#pragma once

#include <moppe/platform/voice.hh>

#include <array>
#include <memory>

#include <SDL3/SDL.h>

namespace moppe::platform::sdl {
#ifdef __APPLE__
  bool microphone_allowed ();
#endif
  class VoiceChat final : public Voice {
    using Stream =
      std::unique_ptr<SDL_AudioStream, decltype (&SDL_DestroyAudioStream)>;
    struct Speaker {
      std::uint64_t player = 0;
      Stream output { nullptr, SDL_DestroyAudioStream };
    };
    std::array<Speaker, 7> m_speakers;
    Stream m_input { nullptr, SDL_DestroyAudioStream };
    bool m_held = false;
    bool m_polled = false;
    bool m_failed = false;

    static Stream open (SDL_AudioDeviceID id) {
      const SDL_AudioSpec spec { SDL_AUDIO_S16LE, 1, 16000 };
      Stream stream { SDL_OpenAudioDeviceStream (id, &spec, nullptr, nullptr),
                      SDL_DestroyAudioStream };
      if (stream && !SDL_ResumeAudioStreamDevice (stream.get ()))
        stream.reset ();
      return stream;
    }

  public:
    ~VoiceChat () override {
      if (voice == this)
        voice = nullptr;
    }

    void begin_frame (bool held) {
      m_polled = false;
      m_held = held;
      if (!held) {
        m_input.reset ();
        m_failed = false;
      }
    }

    void end_frame () {
      if (!m_polled)
        m_input.reset ();
    }

    const char* status () const override {
      if (m_failed)
        return "Microphone unavailable. Check microphone permission.";
      return m_input ? "Talking   /   Release Left Control to mute" : nullptr;
    }

    bool capture (VoiceFrame& frame) override {
      m_polled = true;
      if (!m_held || m_failed)
        return false;
      if (!m_input) {
#ifdef __APPLE__
        if (!microphone_allowed ()) {
          m_failed = true;
          return false;
        }
#endif
        m_input = open (SDL_AUDIO_DEVICE_DEFAULT_RECORDING);
        m_failed = !m_input;
        return false;
      }
      const int available = SDL_GetAudioStreamAvailable (m_input.get ());
      constexpr int bytes = VoiceFrame {}.size ();
      if (available > 10 * bytes) {
        SDL_ClearAudioStream (m_input.get ());
        return false;
      }
      return available >= bytes &&
             SDL_GetAudioStreamData (m_input.get (), frame.data (), bytes) ==
               bytes;
    }

    void play (std::uint64_t player, const VoiceFrame& frame) override {
      // Separate streams let SDL mix simultaneous speakers. Reuse drained
      // slots when someone leaves, and bound latency on a congested link.
      Speaker* slot = nullptr;
      for (auto& s : m_speakers) {
        if (s.player == player) {
          slot = &s;
          break;
        }
        if (!s.output || SDL_GetAudioStreamQueued (s.output.get ()) == 0)
          slot = &s;
      }
      if (!slot)
        return;
      slot->player = player;
      if (!slot->output)
        slot->output = open (SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK);
      auto* out = slot->output.get ();
      if (out && SDL_GetAudioStreamQueued (out) < 8 * int (frame.size ()))
        SDL_PutAudioStreamData (out, frame.data (), int (frame.size ()));
    }
  };
}
