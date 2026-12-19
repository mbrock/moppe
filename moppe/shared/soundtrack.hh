#pragma once

#include <moppe/shared/atmosphere.hh>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace moppe::game {
  enum class SoundtrackMix { full, body };

  // A planned recording may take minutes to draw a second. Mix each
  // accepted image's share of the soundtrack on the encoder clock,
  // independent of the presence or speed of an audio device.
  class Soundtrack {
  public:
    using Mix = SoundtrackMix;

    Soundtrack (const std::string& path, int fps, Mix mix)
        : m_file (path, std::ios::binary), m_fps (fps), m_mix (mix) {
      if (!m_file || fps <= 0)
        throw std::runtime_error ("cannot begin video audio: " + path);
      header ();
    }

    void add (const Soundscape& scene) {
      Soundscape source;
      if (m_mix == Mix::body) {
        source.wearer = scene.wearer;
        source.body = scene.body;
      } else {
        source = scene;
      }
      m_mixer.listen (source);
      m_remainder += platform::Audio::rate;
      const auto count = m_remainder / m_fps;
      m_remainder %= m_fps;
      if ((std::numeric_limits<std::uint32_t>::max () - 36u - m_bytes) / 4u <
          count)
        throw std::runtime_error ("video audio exceeds WAV size limit");
      m_frames.resize (count);
      m_mixer.mix (m_frames);
      m_pcm.clear ();
      for (const auto& frame : m_frames)
        for (auto sample : frame) {
          const auto pcm = static_cast<std::uint16_t> (
            std::lround (32767.f * std::clamp (sample, -1.f, 1.f)));
          m_pcm.push_back (static_cast<char> (pcm & 255));
          m_pcm.push_back (static_cast<char> (pcm >> 8));
        }
      m_file.write (m_pcm.data (), m_pcm.size ());
      if (!m_file)
        throw std::runtime_error ("cannot write video audio");
      m_bytes += static_cast<std::uint32_t> (m_pcm.size ());
    }

    void finish () {
      close ();
      if (!m_file)
        throw std::runtime_error ("cannot finish video audio");
    }

    ~Soundtrack () {
      close ();
    }

  private:
    void close () {
      if (m_file.is_open ()) {
        m_file.seekp (0);
        header ();
        m_file.close ();
      }
    }

    void header () {
      const auto put = [this] (std::uint32_t n) {
        for (int i = 0; i < 4; ++i)
          m_file.put (static_cast<char> ((n >> (8 * i)) & 255));
      };
      m_file.write ("RIFF", 4);
      put (36 + m_bytes);
      m_file.write ("WAVEfmt ", 8);
      put (16);
      put (1 | (2 << 16)); // Linear PCM, stereo.
      put (platform::Audio::rate);
      put (platform::Audio::rate * 4);
      put (4 | (16 << 16)); // Four bytes per frame, 16 bits per sample.
      m_file.write ("data", 4);
      put (m_bytes);
    }

    std::ofstream m_file;
    int m_fps;
    Mix m_mix;
    std::uint32_t m_bytes = 0;
    std::uint64_t m_remainder = 0;
    Atmosphere m_mixer;
    std::vector<platform::Audio::Stereo> m_frames;
    std::vector<char> m_pcm;
  };
}
