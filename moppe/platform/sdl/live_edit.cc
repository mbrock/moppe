#include <moppe/environment.hh>
#include <moppe/nhal/vulkan/shader_edits.hh>
#include <moppe/platform/sdl/live_edit.hh>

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
                         fs::path work) {
      const auto* model = environment ("MOPPE_EDIT_MODEL");
      nxtai::completion turn {
        "Edit Moppe's final colour shader. Reply with only one C++ float3 "
        "expression, no fences or semicolon. Use mapped (RGB), luma (float), "
        "uv (float2), float3 { r, g, b }, mix, gpu_clamp, gpu_pow, gpu_sin, "
        "arithmetic and f-suffixed literals. For monochrome return float3 "
        "{ luma, luma, luma }. Preserve earlier changes unless asked to reset. "
        "For unrelated requests or unclear speech return NONE. No tools.",
        "Current expression: " + current + "\nRecent travel (metres): " +
          context + "\nSpoken request: " + speech,
        model ? model : ""
      };
      nxtai::completion_result result;
      if (std::string_view (environment ("MOPPE_EDIT")) == "amp") {
        const auto settings = work / "amp.json";
        publish (settings, R"({"amp.tools.enable":["read_thread"]})");
        result =
          nxtai::complete (std::move (turn), nxtai::amp_cli { settings });
        if (result.thread.starts_with ("T-"))
          std::cerr << "Moppe: https://ampcode.com/threads/" << result.thread
                    << '\n';
      } else {
        nxtai::chatgpt::session account (fs::path (environment ("HOME")) /
                                         ".config/moppe/chatgpt");
        if (!model)
          turn.model = "gpt-6.1-terra";
        result = nxtai::complete (std::move (turn), account);
      }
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
    if ((std::string_view (mode) != "amp" &&
         std::string_view (mode) != "chatgpt") ||
        !environment ("HOME") || !environment ("MOPPE_WHISPER_MODEL"))
      throw std::runtime_error (
        "Set MOPPE_EDIT=amp or chatgpt and MOPPE_WHISPER_MODEL");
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

  void VoiceEditor::update (SDL_Gamepad* pad, bool active) {
    if (!live_edit)
      return;
    const auto* keys = SDL_GetKeyboardState (nullptr);
    auto held = [&] (SDL_GamepadButton button, SDL_Scancode key) {
      return active &&
             (keys[key] || (pad && SDL_GetGamepadButton (pad, button)));
    };
    const bool talk = held (SDL_GAMEPAD_BUTTON_LEFT_PADDLE1, SDL_SCANCODE_F6);
    const bool back = held (SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1, SDL_SCANCODE_F7);
    const bool keep = held (SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2, SDL_SCANCODE_F9);
    const bool start = !std::exchange (m_talk, talk) && talk;
    const bool undo = !std::exchange (m_back, back) && back;
    const bool save = !std::exchange (m_keep, keep) && keep;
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
                              m_work);
        } else
          submit (std::move (text), false);
        return;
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
        phase = listening;
      }
      if (m_mic) {
        char bytes[8192];
        constexpr int limit = 30 * 32000;
        while (m_audio.size () < limit) {
          int count =
            SDL_GetAudioStreamData (m_mic.get (), bytes, sizeof bytes);
          if (count < 0)
            throw std::runtime_error ("capture");
          if (!count)
            break;
          m_audio.append (bytes, count);
        }
        if (!talk || m_audio.size () >= limit) {
          m_mic.reset ();
          if (!active || m_audio.size () < 8000 || talk) {
            notice (failed);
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
