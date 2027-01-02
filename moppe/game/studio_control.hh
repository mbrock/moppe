// Live programmable director & telemetry socket (MOPPE_STUDIO): lets a running
// desktop Moppe instance answer live topography, ecology, landmark, and solar
// queries, compose camera / sky / DoF setups without restarting, export tables
// for DuckDB, and capture settled frames on demand over a Unix domain socket.
#ifndef MOPPE_GAME_STUDIO_CONTROL_HH
#define MOPPE_GAME_STUDIO_CONTROL_HH

#include <moppe/game/frame_view.hh>

#include <optional>
#include <string>

namespace moppe::render {
  class Renderer;
}

namespace moppe::game {
  class MoppeGame;

  class StudioControl {
  public:
    StudioControl () = default;
    ~StudioControl ();
    StudioControl (const StudioControl&) = delete;
    StudioControl& operator= (const StudioControl&) = delete;

    // Starts listening if MOPPE_STUDIO names a socket path, or on the default
    // desktop socket `/tmp/moppe-studio.sock` when `interactive_default` is
    // true and MOPPE_STUDIO is not set to "0"/"off".
    void start (bool interactive_default);

    // Non-blocking accept and command dispatch; safe to call every tick/frame.
    void poll (MoppeGame& game);

    // A voice thread may inspect the game but never direct it.
    std::string inspect (MoppeGame& game, const std::string& line);

    // Applies any active director camera, HUD visibility, or DoF override.
    void apply_view (FrameViewInput& input) const;

    // Arms a screenshot request once the settle countdown reaches zero.
    void before_frame (render::Renderer& renderer);

    // Completes a dispatched screenshot reply after end_frame() flushes disk.
    void on_frame_presented (MoppeGame& game);

    bool camera_active () const noexcept {
      return m_camera.has_value ();
    }

    const std::string& socket_path () const noexcept {
      return m_socket_path;
    }

  private:
    struct CameraOverride {
      FrameCameraReading reading {};
      bool hide_hud = false;
      bool hide_player = true;
      std::optional<FrameDepthOfField> dof;
    };

    struct PendingShot {
      int client_fd = -1;
      std::string path;
      int settle_frames = 0;
      bool dispatched = false;
    };

    std::string build_state_json (const MoppeGame& game) const;

    std::string handle_command (MoppeGame& game,
                                const std::string& line,
                                int client_fd,
                                bool& defer_reply);

    int m_listen_fd = -1;
    std::string m_socket_path;
    std::optional<CameraOverride> m_camera;
    std::optional<PendingShot> m_pending_shot;
  };
}

#endif
