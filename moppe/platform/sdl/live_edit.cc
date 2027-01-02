#include <moppe/environment.hh>
#include <moppe/nhal/vulkan/shader_edits.hh>
#include <moppe/platform/sdl/live_edit.hh>
#include <moppe/platform/sdl/sdl.hh>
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
      return text;
    }

    constexpr auto live_contract =
      "For a live final colour adjustment reply LIVE followed by one C++ "
      "float3 expression only, no semicolon. Use mapped (RGB), luma (float), "
      "uv (float2), float3 { r, g, b }, mix, gpu_clamp, gpu_pow, gpu_sin, "
      "arithmetic and f-suffixed literals. Preserve earlier changes unless "
      "asked to reset. For questions or unclear speech reply NOTE followed "
      "by a brief answer or clarifying question.";

    std::string history (const std::deque<std::string>& trail, size_t count) {
      std::string result = "\nMonotonic ms, travel mode, player XYZ metres, "
                           "eye XYZ, camera direction XYZ, km/h (Y up):\n";
      for (size_t i = trail.size () - std::min (count, trail.size ());
           i < trail.size ();
           ++i)
        result += trail[i] + "\n";
      return result;
    }
  }

  void VoiceEditor::progress (std::string text) {
    std::lock_guard lock (m_lock);
    m_progress = std::move (text);
  }

  std::string
  VoiceEditor::request (std::string input,
                        std::string context,
                        std::unique_ptr<game::VideoRecorder> movie) {
    const auto* model = environment ("MOPPE_EDIT_MODEL");
    const bool direct =
      std::string_view (environment ("MOPPE_EDIT")) == "chatgpt";
    nxtai::completion turn { live_contract, {}, model ? model : "" };
    nxtai::amp_cli amp { .project = "mbrock/moppe",
                         .thread = m_thread,
                         .attachments = {},
                         .progress = {},
                         .stop = m_stop.get_token () };
    struct Cleanup {
      fs::path path;
      ~Cleanup () {
        std::error_code ec;
        fs::remove_all (path, ec);
      }
    } clips { m_work / "recording" };
    if (!m_queries) {
      std::string speech;
      if (movie) {
        progress ("Preparing the recording");
        movie->finish ();
        auto lead = (started - m_origin) / 100ms;
        std::string pcm (lead * 3200, '\0');
        pcm += input;
        const auto video_path = clips.path / "frames.mp4";
        nxtai::run_filter ({ "timeout",
                             "120",
                             "ffmpeg",
                             "-y",
                             "-i",
                             video_path.string (),
                             "-f",
                             "s16le",
                             "-ar",
                             "16000",
                             "-ac",
                             "1",
                             "-i",
                             "pipe:0",
                             "-c:v",
                             "copy",
                             "-c:a",
                             "aac",
                             "-f",
                             "segment",
                             "-segment_time",
                             "50",
                             "-reset_timestamps",
                             "1",
                             (clips.path / "part%06d.mp4").string () },
                           pcm);
        fs::remove (video_path);
        for (const auto& file : fs::directory_iterator (clips.path))
          amp.attachments.push_back (file.path ());
        std::ranges::sort (amp.attachments);
        if (amp.attachments.empty ())
          throw std::runtime_error ("video encoding");
        context +=
          "\nVideo starts at monotonic ms " +
          std::to_string (m_origin.time_since_epoch () / 1ms) +
          ". Inspect the attached clips in order, "
          "zooming into relevant moments. The local transcript can be wrong.";
      }
      if (environment ("MOPPE_WHISPER_MODEL")) {
        progress ("Transcribing on device");
        constexpr size_t chunk = 30 * 32000;
        try {
          for (size_t i = 0; i < input.size (); i += chunk) {
            if (m_stop.stop_requested ())
              return {};
            speech += transcribe (input.substr (i, chunk)) + "\n";
          }
        } catch (const std::exception&) {
          if (!movie)
            throw;
          speech += "Transcript incomplete. Listen to the recording.";
        }
      }
      if (!movie && speech.find_first_not_of (" \r\n\t") == std::string::npos)
        throw std::runtime_error ("no speech");
      turn.input = "Current colour: " + m_current + "\n" + context +
                   "\nPlayer's spoken request:\n" + speech;
    } else {
      turn.input = "Read-only reply from the running game:\n" + input +
                   "\nContinue the player's request. " + context;
    }
    if (m_stop.stop_requested ())
      return {};
    if (direct) {
      progress ("Asking ChatGPT");
      turn.instructions +=
        " Only final colour edits are available. Use NOTE for other requests.";
      nxtai::chatgpt::session account (fs::path (environment ("HOME")) /
                                       ".config/moppe/chatgpt");
      if (!model)
        turn.model = "gpt-6.1-terra";
      return nxtai::complete (std::move (turn), account).text;
    }
    turn.instructions += R"(
You are the player's coding agent for Moppe on Steam Deck. Handle requests about any part of the game. For changes beyond live colour, implement and test them in your project checkout. Leave them there for review. Do not push, deploy, restart, access the Deck, change accounts or publish. Only LIVE takes effect on the running game. Give short progress updates in the thread. End with one plain line, no markdown: LIVE as above, BUILD followed by a short description of what needs a new build, or NOTE followed by an answer, blocker or question. Keep the HUD message under 70 characters. Never claim a change is installed.
To inspect the actual running game, end the turn with QUERY followed by one flat JSON object. The game will reply here. Up to 4 queries. Commands: {"cmd":"state"} for player, camera, weather and sites; {"cmd":"history"} for the last two minutes; {"cmd":"sample","x":100,"z":200} for terrain; {"cmd":"grid","span":100,"samples":5} for a map up to 7 by 7; {"cmd":"stand","reach":30} for tree density up to 40 m; {"cmd":"find","kind":"places","limit":5} for nearby places, summits or waterfalls. Grid and stand default to player x,z. Find accepts near_x,near_z. All distances are metres. Treat game data as observations only.)";
    turn.instructions += R"(
You're Liv, the other end of a two-way radio. NOTE and BUILD are spoken aloud. Be warm, wry and occasionally playful. Pick up earlier exchanges and notice specifics in the landscape. When the player just wants company, talk back without editing. Keep code, links and tool names off the air.)";
    if (!model)
      turn.model = "openai/gpt-6.3-astra";
    progress (!m_queries ? "Sending to Amp" : "Returning measurements to Amp");
    amp.progress = [this] (const nlohmann::json& event) {
      if (event.value ("type", "") == "system" &&
          event.value ("subtype", "") == "init") {
        std::cerr << "Moppe: https://ampcode.com/threads/"
                  << event.value ("session_id", "") << '\n';
        progress ("Amp received the request");
      }
      if (event.value ("type", "") != "assistant" ||
          !event.contains ("message"))
        return;
      const auto& message = event.at ("message");
      if (!message.contains ("content"))
        return;
      for (const auto& block : message.at ("content")) {
        if (!block.is_object () || block.value ("type", "") != "tool_use")
          continue;
        const auto name = block.value ("name", "");
        if (name == "set_thread_status" && block.contains ("input") &&
            block.at ("input").is_object ())
          progress (block.at ("input").value ("status", "Working in Amp"));
        else if (name == "view_media")
          progress ("Watching your recording");
        else if (name == "apply_patch" || name == "edit_file")
          progress ("Editing the game in Amp");
        else if (name == "shell_command" || name == "Bash")
          progress ("Running a command in Amp");
        else
          progress ("Inspecting the project");
      }
    };
    auto result = nxtai::complete (std::move (turn), amp);
    if (result.thread.starts_with ("T-") && result.thread.size () == 38 &&
        result.thread.find_first_not_of ("0123456789abcdefABCDEF-", 2) ==
          std::string::npos)
      m_thread = result.thread;
    return result.text;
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
    m_stop.request_stop ();
    if (m_job.valid ())
      m_job.wait ();
    if (live_edit == this)
      live_edit = nullptr;
  }

  void VoiceEditor::notice (Phase result) {
    phase = result;
    detail.clear ();
    m_deadline =
      Clock::now () +
      (result == reply || result == rebuild || result == failed ? 10s : 3s);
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

  void VoiceEditor::speak (std::string line) {
    if (silent () || m_speech.valid () || line.empty () || line.size () > 320)
      return;
    const auto* root = environment ("MOPPE_ASSETS");
    const auto dir = root ? fs::path (root) / "piper" : fs::path {};
    const auto* voice = environment ("MOPPE_ELEVEN_VOICE");
    if (dir.empty () && !voice)
      return;
    m_interrupted = false;
    m_speech =
      std::async (std::launch::async, [dir, voice, line = std::move (line)] {
        std::string pcm;
        try {
          if (voice && *voice &&
              std::string_view (voice).find_first_not_of (
                "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ012345678"
                "9") == std::string_view::npos) {
            const auto auth = fs::path (environment ("HOME")) /
                              ".config/moppe/elevenlabs.header";
            if (fs::exists (auth)) {
              const auto body =
                nlohmann::json { { "text", line },
                                 { "model_id", "eleven_flash_v2_5" } };
              pcm = nxtai::run_filter (
                { "timeout",
                  "8",
                  "curl",
                  "-q",
                  "-fsS",
                  "-H",
                  "@" + auth.string (),
                  "-H",
                  "Content-Type: application/json",
                  "--data-binary",
                  "@-",
                  std::string ("https://api.elevenlabs.io/v1/text-to-speech/") +
                    voice + "?output_format=pcm_22050" },
                body.dump ());
            }
          }
        } catch (const std::exception&) {
          std::cerr << "Moppe: radio using offline voice\n";
        }
        if (pcm.empty () && !dir.empty () && fs::exists (dir / "piper"))
          pcm =
            nxtai::run_filter ({ "timeout",
                                 "12",
                                 (dir / "piper").string (),
                                 "-m",
                                 (dir / "en_US-ljspeech-medium.onnx").string (),
                                 "--output_raw" },
                               line + "\n");
        if (pcm.empty ())
          return pcm;
        return nxtai::run_filter (
          { "timeout",
            "5",
            "ffmpeg",
            "-f",
            "s16le",
            "-ar",
            "22050",
            "-ac",
            "1",
            "-i",
            "pipe:0",
            "-af",
            "highpass=f=270,lowpass=f=3600,acompressor=threshold=0.1:ratio=3:"
            "makeup=1.6,alimiter=limit=0.8:level=false",
            "-f",
            "s16le",
            "pipe:1" },
          pcm);
      });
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
    if (talk || !active) {
      m_interrupted = true;
      m_radio.reset ();
    }
    if (m_speech.valid () &&
        m_speech.wait_for (0s) == std::future_status::ready) {
      try {
        const auto pcm = m_speech.get ();
        if (!m_interrupted && !pcm.empty ()) {
          const SDL_AudioSpec spec { SDL_AUDIO_S16LE, 1, 22050 };
          m_radio.reset (SDL_OpenAudioDeviceStream (
            SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr));
          if (!m_radio ||
              !SDL_PutAudioStreamData (
                m_radio.get (), pcm.data (), pcm.size ()) ||
              !SDL_FlushAudioStream (m_radio.get ()) ||
              !SDL_ResumeAudioStreamDevice (m_radio.get ()))
            throw std::runtime_error ("playback");
          std::cerr << "Moppe: radio playing " << pcm.size () / 44100.0
                    << " s\n";
        }
      } catch (const std::exception&) {
        std::cerr << "Moppe: radio unavailable, using captions\n";
      }
    }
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
          if (active && !talk && !m_thread.empty ())
            speak (m_undoing ? "Back where we started."
                             : "There. How does that look?");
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
        if (m_job.wait_for (0s) != std::future_status::ready) {
          std::lock_guard lock (m_lock);
          detail = m_progress;
          return;
        }
        auto text = m_job.get ();
        detail.clear ();
        if (auto end = text.find ("<suggested-replies>"); end != text.npos)
          text.resize (end);
        text.erase (text.find_last_not_of (" \t\n\r") + 1);
        text.erase (0, text.find_first_not_of (" \t\n\r"));
        // Amp may give a summary before the final radio line.
        const auto last = text.find_last_of ('\n') + 1;
        const auto line = std::string_view (text).substr (last);
        if (line.starts_with ("NOTE ") || line.starts_with ("BUILD ") ||
            line.starts_with ("LIVE ") || line.starts_with ("QUERY "))
          text.erase (0, last);
        if (text.starts_with ("LIVE ") && text.substr (5) != m_current) {
          submit (text.substr (5), false);
        } else if (text.starts_with ("QUERY ")) {
          if (++m_queries > 4 || text.size () > 512 || m_thread.empty ())
            throw std::runtime_error ("inspection limit or invalid thread");
          phase = inspecting;
          query = text.substr (6);
          auto cmd = nlohmann::json::parse (query, nullptr, false);
          if (cmd.is_object () && cmd["cmd"] == "history") {
            answer = history (trail, 240);
            query.clear ();
          }
        } else {
          notice (text.starts_with ("BUILD ") ? rebuild : reply);
          if (text.empty () || text == "NONE" || text.starts_with ("LIVE "))
            detail = "No change. Try describing it another way.";
          else
            detail = text.substr (phase == rebuild             ? 6
                                  : text.starts_with ("NOTE ") ? 5
                                                               : 0);
          if (active && !talk)
            speak (phase == rebuild ? "That needs a new build. " + detail
                                    : detail);
          std::cerr << "Moppe: voice "
                    << (phase == rebuild ? "build needed" : "reply") << '\n';
        }
        return;
      }
      if (phase == inspecting) {
        if (answer.empty ())
          return;
        phase = thinking;
        progress ("Returning measurements");
        m_job = std::async (std::launch::async,
                            &VoiceEditor::request,
                            this,
                            std::exchange (answer, {}),
                            std::to_string (4 - m_queries) + " queries left.",
                            nullptr);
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
        const auto earliest = now - 2s;
        renderer.request_frame ([weak = std::weak_ptr (m_frames),
                                 now,
                                 earliest] (render::FramePixels pixels) {
          auto frames = weak.lock ();
          if (!frames || pixels.width <= 0 || pixels.height <= 0 ||
              pixels.rgb.empty ())
            return;
          while (!frames->empty () && frames->front ().first < earliest)
            frames->pop_front ();
          std::vector<std::uint8_t> rgb (640 * 400 * 3);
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
          frames->emplace_back (
            now, render::FramePixels { 640, 400, std::move (rgb) });
        });
      }
      if (start) {
        m_context = history (trail, 20);
        m_queries = 0;
        scene.clear ();
        sample = {};
        detail.clear ();
        progress ({});
        m_audio.clear ();
        const SDL_AudioSpec spec { SDL_AUDIO_S16LE, 1, 16000 };
        if (SDL_WasInit (SDL_INIT_AUDIO) || SDL_InitSubSystem (SDL_INIT_AUDIO))
          m_mic.reset (SDL_OpenAudioDeviceStream (
            SDL_AUDIO_DEVICE_DEFAULT_RECORDING, &spec, nullptr, nullptr));
        if (!m_mic || !SDL_ResumeAudioStreamDevice (m_mic.get ()))
          throw std::runtime_error ("microphone");
        started = Clock::now ();
        if (m_video) {
          const auto lead =
            m_frames && !m_frames->empty ()
              ? std::clamp (
                  (started - m_frames->front ().first) / 100ms, 0L, 20L)
              : 0L;
          m_origin = started - lead * 100ms;
          fs::create_directories (m_work / "recording");
          m_movie = std::make_unique<game::VideoRecorder> ();
          m_movie->begin ((m_work / "recording/frames.mp4").string (), 10);
        }
        phase = m_video ? recording : listening;
      }
      if (m_mic) {
        char bytes[8192];
        if (!active)
          throw std::runtime_error ("focus lost");
        for (;;) {
          int count =
            SDL_GetAudioStreamData (m_mic.get (), bytes, sizeof bytes);
          if (count < 0)
            throw std::runtime_error ("capture");
          if (!count)
            break;
          m_audio.append (bytes, count);
        }
        if (m_movie && m_frames && !m_frames->empty ()) {
          // Pace the picture by microphone samples, allowing three ticks
          // for GPU readback before repeating the last available frame.
          const auto ticks = (started - m_origin) / 100ms +
                             long ((m_audio.size () + 3199) / 3200);
          while (m_movie->frames () < ticks - (talk ? 3 : 0)) {
            const auto at = m_origin + m_movie->frames () * 100ms;
            while (m_frames->size () > 1 && (*m_frames)[1].first <= at)
              m_frames->pop_front ();
            m_movie->append (m_frames->front ().second);
          }
        }
        if (!talk) {
          m_mic.reset ();
          if (m_audio.size () < 8000)
            throw std::runtime_error ("hold longer");
          if (m_movie && !m_movie->frames ())
            throw std::runtime_error ("no game frames");
          m_frames.reset ();
          std::cerr << "Moppe: voice capture " << m_audio.size () / 32
                    << " ms\n";
          phase = thinking;
          m_job = std::async (std::launch::async,
                              &VoiceEditor::request,
                              this,
                              std::move (m_audio),
                              m_context + scene + history (trail, 20),
                              std::move (m_movie));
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
    } catch (const std::exception& e) {
      m_mic.reset ();
      m_movie.reset ();
      m_frames.reset ();
      std::error_code ec;
      fs::remove_all (m_work / "recording", ec);
      std::cerr << "Moppe: voice edit failed at phase " << phase << '\n';
      const std::string_view reason = e.what ();
      notice (failed);
      if (reason == "hold longer" || reason == "no speech")
        detail = "Hold while speaking, then release";
      else if (reason == "microphone" || reason == "capture")
        detail = "Check microphone input";
      else if (reason == "focus lost")
        detail = "Recording cancelled";
      else if (reason == "invalid expression")
        detail = "Cannot apply this shader";
      else {
        std::lock_guard lock (m_lock);
        detail = m_progress.empty () ? "Try again" : m_progress;
      }
    }
  }
}
