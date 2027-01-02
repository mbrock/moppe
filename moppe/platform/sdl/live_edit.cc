#include <moppe/environment.hh>
#include <moppe/nhal/vulkan/shader_edits.hh>
#include <moppe/platform/sdl/live_edit.hh>
#include <moppe/render/renderer.hh>

#include <cstring>
#include <fstream>
#include <iostream>

#include <nxtai/completion.hpp>

namespace moppe::platform::sdl {
  namespace {
    using namespace std::chrono_literals;
    namespace fs = std::filesystem;
    constexpr auto target = "return rgba (mapped, 1.0f);";

    void publish (const fs::path& path, const std::string& text) {
      auto tmp = path;
      tmp += ".tmp";
      std::ofstream out;
      out.exceptions (std::ios::badbit | std::ios::failbit);
      out.open (tmp);
      out << text;
      out.close ();
      fs::rename (tmp, path);
    }

    std::string transcribe (std::string pcm) {
      // The Linux host captures little-endian mono PCM at 16 kHz.
      std::string wav ("RIFF....WAVEfmt \x10\0\0\0\1\0\1\0\x80\x3e\0\0"
                       "\0\x7d\0\0\2\0\x10\0data....",
                       44);
      std::uint32_t size = pcm.size ();
      std::memcpy (wav.data () + 40, &size, 4);
      size += 36;
      std::memcpy (wav.data () + 4, &size, 4);
      auto text = nxtai::run_filter ({ "timeout",
                                       "30",
                                       "whisper-cli",
                                       "-np",
                                       "-nt",
                                       "-t",
                                       "3",
                                       "-m",
                                       environment ("MOPPE_WHISPER_MODEL"),
                                       "-f",
                                       "/dev/stdin" },
                                     wav + pcm);
      if (text.find_first_of (
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ") ==
            std::string::npos ||
          text.size () > 2048)
        throw std::runtime_error ("no speech");
      return text;
    }

    std::string propose (std::string speech,
                         std::string context,
                         std::string current,
                         fs::path work,
                         fs::path clip) {
      const auto* model = environment ("MOPPE_EDIT_MODEL");
      nxtai::completion turn {
        "Edit Moppe's final colour shader. Reply with only one C++ float3 "
        "expression, no fences or semicolon. Use mapped (RGB), luma (float), "
        "uv (float2), float3 { r, g, b }, mix, gpu_clamp, gpu_pow, gpu_sin, "
        "arithmetic and f-suffixed literals. For monochrome return float3 "
        "{ luma, luma, luma }. Preserve earlier changes unless asked to reset. "
        "For unrelated requests or unclear speech return NONE.",
        "Current expression: " + current + "\nRecent travel (metres): " +
          context + "\nSpoken request: " + speech,
        model ? model : ""
      };
      nxtai::completion_result result;
      if (!clip.empty ()) {
        turn.instructions +=
          " Listen to the attached clip. Inspect frames "
          "around spoken references, cropping or resampling as needed. "
          "Use tools only to inspect the clip. Do not edit files.";
        if (!model)
          turn.model = "openai/gpt-6.3-astra";
        result =
          nxtai::complete (std::move (turn), nxtai::amp_cli { {}, clip });
      } else if (std::string_view (environment ("MOPPE_EDIT")) != "chatgpt") {
        const auto settings = work / "amp.json";
        publish (settings, R"({"amp.tools.enable":["read_thread"]})");
        result =
          nxtai::complete (std::move (turn), nxtai::amp_cli { settings });
      } else {
        nxtai::chatgpt::session account (fs::path (environment ("HOME")) /
                                         ".config/moppe/chatgpt");
        if (!model)
          turn.model = "gpt-6.1-terra";
        result = nxtai::complete (std::move (turn), account);
      }
      if (result.thread.starts_with ("T-"))
        std::cerr << "Moppe: https://ampcode.com/threads/" << result.thread
                  << '\n';
      auto& text = result.text;
      text.erase (0, text.find_first_not_of (" \n\r\t"));
      text.erase (text.find_last_not_of (" \n\r\t") + 1);
      return text;
    }
  }

  VoiceEditor::VoiceEditor () {
    const auto* work = environment ("MOPPE_SHADER_SCRATCH");
    const auto* mode = environment ("MOPPE_EDIT");
    if (!work || !mode)
      return;
    m_video = std::string_view (mode) == "amp-video";
    if (m_video && environment ("MOPPE_VIDEO"))
      throw std::runtime_error ("Video recorder already owns frame capture");
    if ((!m_video && std::string_view (mode) != "amp" &&
         std::string_view (mode) != "chatgpt") ||
        !environment ("HOME") ||
        (!m_video && !environment ("MOPPE_WHISPER_MODEL")))
      throw std::runtime_error (
        "Set MOPPE_EDIT=amp-video or use amp/chatgpt with MOPPE_WHISPER_MODEL");
    m_work = work;
    m_save = fs::path (environment ("HOME")) / ".config/moppe/present.expr";
    std::ifstream source (m_work / "src/present.cc");
    m_source.assign (std::istreambuf_iterator<char> (source), {});
    if (m_source.find (target) == std::string::npos)
      throw std::runtime_error ("Missing present colour expression");
    live_edit = this;
  }

  VoiceEditor::~VoiceEditor () {
    if (live_edit == this)
      live_edit = nullptr;
  }

  void VoiceEditor::notice (Phase result) {
    phase = result;
    m_deadline = Clock::now () + 2s;
  }

  void VoiceEditor::submit (std::string expression, bool undo) {
    // Only replace the final expression. Never compile directives, comments,
    // declarations, statements or edits to resource bindings from a reply.
    if (expression.empty () || expression == "NONE" ||
        expression == m_current || expression.size () > 1024 ||
        expression.find_first_not_of (
          "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_., "
          "\n\t+-*/(){}") != std::string::npos ||
        expression.contains ("//") || expression.contains ("/*"))
      throw std::runtime_error ("invalid expression");
    auto source = m_source;
    source.replace (source.find (target),
                    std::strlen (target),
                    "return rgba (" + expression + ", 1.0f);");
    // The watcher compares bytes. Even retrying the last rejected expression
    // must trigger a build and get its own receipt.
    source += "\n// Attempt " + std::to_string (++m_attempt) + "\n";
    fs::remove (m_work / "rejected");
    publish (m_work / "src/present.cc", source);
    m_candidate = std::move (expression);
    m_undoing = undo;
    phase = compiling;
    m_deadline = Clock::now () + 15s;
  }

  void VoiceEditor::update (SDL_Gamepad* pad,
                            bool active,
                            render::Renderer& renderer) {
    if (!live_edit)
      return;
    const auto* keys = SDL_GetKeyboardState (nullptr);
    auto held = [&] (SDL_GamepadButton button, SDL_Scancode key, bool chord) {
      return active && (chord || keys[key] ||
                        (pad && SDL_GetGamepadButton (pad, button)));
    };
    const bool talk =
      held (SDL_GAMEPAD_BUTTON_LEFT_PADDLE1, SDL_SCANCODE_F6, this->talk);
    const bool back =
      held (SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1, SDL_SCANCODE_F7, this->undo);
    const bool keep =
      held (SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2, SDL_SCANCODE_F9, this->save);
    const bool start = !std::exchange (m_talk, talk) && talk;
    const bool undo = !std::exchange (m_back, back) && back;
    const bool save = !std::exchange (m_keep, keep) && keep;
    const bool toggle =
      held (SDL_GAMEPAD_BUTTON_LEFT_PADDLE2, SDL_SCANCODE_F8, this->toggle);
    const bool change = !std::exchange (m_switch, toggle) && toggle;
    try {
      using namespace nhal::vulkan;
      if (!m_revision && installed_revision) {
        m_revision = installed_revision;
        std::ifstream checkpoint (m_save);
        if (checkpoint) {
          std::string expr (std::istreambuf_iterator<char> (checkpoint), {});
          if (expr != m_current)
            submit (expr, false);
        }
      }
      if (phase == compiling) {
        if (installed_revision > m_revision) {
          m_revision = installed_revision;
          if (m_undoing)
            m_undo.pop_back ();
          else
            m_undo.push_back (m_current);
          m_current = std::move (m_candidate);
          notice (m_undoing ? undone : applied);
        } else if (rejected_revision > m_revision ||
                   fs::exists (m_work / "rejected")) {
          m_revision = std::max (m_revision, rejected_revision);
          notice (failed);
        } else if (Clock::now () > m_deadline) {
          // Never attribute a late receipt to another request.
          std::cerr << "Moppe: shader watcher timed out\n";
          phase = failed;
          m_revision = UINT64_MAX;
        }
        return;
      }
      if (!m_revision || m_revision == UINT64_MAX)
        return;
      if (m_job.valid ()) {
        if (m_job.wait_for (0s) != std::future_status::ready)
          return;
        auto text = m_job.get ();
        if (phase == transcribing) {
          phase = thinking;
          m_job = std::async (std::launch::async,
                              propose,
                              std::move (text),
                              m_context,
                              m_current,
                              m_work,
                              fs::path {});
        } else
          submit (std::move (text), false);
        return;
      }
      if (change && !talk && !m_mic && environment ("MOPPE_WHISPER_MODEL") &&
          std::string_view (environment ("MOPPE_EDIT")) == "amp-video") {
        m_video = !m_video;
        notice (m_video ? video : transcript);
      }
      const auto now = Clock::now ();
      if (!active || !m_video)
        m_frames.reset ();
      else if (now >= m_next_frame) {
        if (!m_frames)
          m_frames = std::make_shared<Frames> ();
        m_next_frame = now + 100ms;
        // Timestamp at render, not at GPU readback. Late completions must
        // never enter the next recording or race the encoder.
        const auto earliest = (m_mic ? m_pressed : now) - 2s;
        renderer.request_frame ([weak = std::weak_ptr (m_frames),
                                 now,
                                 earliest] (render::FramePixels pixels) {
          auto frames = weak.lock ();
          if (!frames || pixels.width <= 0 || pixels.height <= 0 ||
              pixels.rgb.empty ())
            return;
          while (!frames->empty () && frames->front ().first < earliest)
            frames->pop_front ();
          std::string rgb (640 * 400 * 3, '\0');
          const int w = std::min (640, 400 * pixels.width / pixels.height);
          const int h = std::min (400, 640 * pixels.height / pixels.width);
          for (int y = 0; y < h; ++y) {
            auto* row =
              pixels.rgb.data () + 3 * (y * pixels.height / h) * pixels.width;
            auto* dst =
              rgb.data () + 3 * ((y + (400 - h) / 2) * 640 + (640 - w) / 2);
            for (int x = 0; x < w; ++x)
              std::memcpy (dst + 3 * x, row + 3 * (x * pixels.width / w), 3);
          }
          frames->emplace_back (now, std::move (rgb));
        });
      }
      if (start) {
        m_context.clear ();
        for (const auto& entry : trail)
          m_context += entry + "; ";
        m_audio.clear ();
        const SDL_AudioSpec spec { SDL_AUDIO_S16LE, 1, 16000 };
        if (SDL_WasInit (SDL_INIT_AUDIO) || SDL_InitSubSystem (SDL_INIT_AUDIO))
          m_mic.reset (SDL_OpenAudioDeviceStream (
            SDL_AUDIO_DEVICE_DEFAULT_RECORDING, &spec, nullptr, nullptr));
        if (!m_mic || !SDL_ResumeAudioStreamDevice (m_mic.get ()))
          throw std::runtime_error ("microphone");
        m_pressed = Clock::now ();
        phase = m_video ? recording : listening;
      }
      if (m_mic) {
        char bytes[8192];
        const auto duration = m_video ? 15s : 30s;
        const auto limit = std::size_t (duration.count ()) * 32000;
        while (m_audio.size () < limit) {
          int count =
            SDL_GetAudioStreamData (m_mic.get (), bytes, sizeof bytes);
          if (count < 0)
            throw std::runtime_error ("capture");
          if (!count)
            break;
          m_audio.append (bytes, count);
        }
        if (!talk || m_audio.size () >= limit || now - m_pressed >= duration) {
          m_mic.reset ();
          if (!active || m_audio.size () < 8000 || m_audio.size () >= limit ||
              now - m_pressed >= duration) {
            m_frames.reset ();
            notice (failed);
            return;
          }
          if (m_video) {
            if (!m_frames || m_frames->empty () ||
                m_frames->back ().first < m_pressed)
              throw std::runtime_error ("no game frames");
            phase = thinking;
            m_job = std::async (
              std::launch::async,
              [frames = std::move (*m_frames),
               pcm = std::move (m_audio),
               pressed = m_pressed,
               work = m_work,
               context = m_context,
               current = m_current] () mutable {
                const auto raw = work / "game.rgb", clip = work / "request.mp4";
                struct Cleanup {
                  fs::path raw, clip;
                  ~Cleanup () {
                    std::error_code ec;
                    fs::remove (raw, ec);
                    fs::remove (clip, ec);
                  }
                } cleanup { raw, clip };
                // One 100 ms video tick spans 1600 mono samples. Repeat
                // frames across stalls instead of speeding up the picture.
                const auto lead = std::clamp (
                  (pressed - frames.front ().first) / 100ms, 0L, 20L);
                pcm.insert (0, lead * 3200, '\0');
                std::ofstream out;
                out.exceptions (std::ios::badbit | std::ios::failbit);
                out.open (raw);
                for (std::size_t i = 0; i < pcm.size (); i += 3200) {
                  const auto t =
                    pressed - lead * 100ms + long (i / 3200) * 100ms;
                  while (frames.size () > 1 && frames[1].first <= t)
                    frames.pop_front ();
                  out << frames.front ().second;
                }
                out.close ();
                nxtai::run_filter ({ "timeout",
                                     "30",
                                     "ffmpeg",
                                     "-y",
                                     "-f",
                                     "rawvideo",
                                     "-pixel_format",
                                     "rgb24",
                                     "-video_size",
                                     "640x400",
                                     "-framerate",
                                     "10",
                                     "-i",
                                     raw.string (),
                                     "-f",
                                     "s16le",
                                     "-ar",
                                     "16000",
                                     "-ac",
                                     "1",
                                     "-i",
                                     "pipe:0",
                                     "-c:v",
                                     "libx264",
                                     "-preset",
                                     "veryfast",
                                     "-threads",
                                     "2",
                                     "-pix_fmt",
                                     "yuv420p",
                                     "-c:a",
                                     "aac",
                                     clip.string () },
                                   pcm);
                fs::remove (raw);
                return propose ("See attachment", context, current, work, clip);
              });
            m_frames.reset ();
            return;
          }
          phase = transcribing;
          m_job =
            std::async (std::launch::async, transcribe, std::move (m_audio));
        }
      } else if (undo) {
        if (m_undo.empty ())
          notice (failed);
        else
          submit (m_undo.back (), true);
      } else if (save) {
        fs::create_directories (m_save.parent_path ());
        publish (m_save, m_current);
        notice (saved);
      } else if (Clock::now () > m_deadline)
        phase = idle;
    } catch (...) {
      m_mic.reset ();
      std::cerr << "Moppe: voice edit failed at phase " << phase << '\n';
      notice (failed);
    }
  }
}
