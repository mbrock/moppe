#ifndef MOPPE_GAME_CUSTOMIZER_HH
#define MOPPE_GAME_CUSTOMIZER_HH

#include <moppe/game/frame_view.hh>
#include <moppe/game/interaction.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/mov/car.hh>
#include <moppe/mov/helicopter.hh>
#include <moppe/mov/tractor.hh>
#include <moppe/mov/vehicle.hh>
#include <moppe/platform/platform.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/text.hh>
#include <moppe/shared/customization.hh>
#include <moppe/shared/walker.hh>

#include <cstdint>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

namespace moppe::game {
  class GameSession;
  class Hud;

  // Live 3D showcase opened with X or Y during play. Captures can go
  // straight to the showcase with MOPPE_CUSTOMIZER=1.
  class CustomizerScreen {
  public:
    enum class Tab { Avatar, Vehicle, Backpack, Market, Basket, Letters };

    struct Action {
      bool consumed = false;
      bool finished = false;
      bool vehicle_changed = false;
      bool avatar_changed = false;
      bool tab_changed = false;
      std::optional<WheelAction::Kind> use;
      std::optional<Affordance> offer;
      std::optional<Pack::Harvest> harvest;
      std::optional<Pack::Goods> sale;
      std::optional<Letter> letter;
      bool toggle_flashlight = false;
      Load put_down = Load::none;
    };

    bool open () const noexcept {
      return m_open;
    }

    Tab tab () const noexcept {
      return m_tab;
    }

    // Opens the customizer, staging the hiker and selected preview vehicle
    // at an open showcase spot facing the sun.
    void begin (GameSession& session,
                const WorldGround& ground,
                const direction_t& sun_dir,
                PlayerCustomization& customization,
                bool startup,
                Tab initial_tab = Tab::Avatar,
                std::optional<Pack> pack = {});

    // Finishes customization and leaves the chosen vehicle staged beside the
    // player (or returns the player to their previous driving seat when
    // reopened mid-game without switching vehicles).
    void finish (GameSession& session,
                 const WorldGround& ground,
                 const PlayerCustomization& customization);

    // Restores any staged preview vehicle and closes without keeping changes
    // to vehicle placement (e.g., on world regeneration).
    void abort (GameSession& session);

    // Re-stages the newly chosen vehicle into the showcase bay, returning the
    // previously staged vehicle to its saved parked pose.
    void stage_vehicle (GameSession& session,
                        const WorldGround& ground,
                        Machine machine);

    void tick (seconds_t dt) noexcept;
    void
    draw_presents (render::DrawList&, scale_factor_t, const WorldGround&) const;
    bool snow_scene () const noexcept {
      return m_snow_time.has_value ();
    }
    AvatarCustomization preview_style (AvatarCustomization style) const;
    // Only the preview turns its back to show the pack. The simulated
    // walker and peers keep their normal heading.
    void stage_preview (FrameView& frame,
                        const AvatarCustomization& avatar,
                        const WorldGround& ground) const noexcept;
    FrameDepthOfField
    focus (const FrameCameraReading& camera,
           scale_factor_t size = 1.f * scale_factor[one]) const noexcept;

    // The world clock pauses in the workshop. Keep the model breathing.
    seconds_t preview_time () const noexcept {
      return m_preview_time;
    }

    Action handle_key (platform::Key key,
                       bool down,
                       PlayerCustomization& customization);

    Action handle_pointer_button (platform::PointerButton button,
                                  bool down,
                                  points_t x,
                                  points_t y,
                                  points_t hud_width,
                                  points_t hud_height,
                                  PlayerCustomization& customization);

    void handle_pointer_move (points_t x, points_t y, points_t dx, points_t dy);

    // The subject stays in the clear part of the screen, beside or above
    // the pockets depending on the shape of the window.
    FrameCameraReading camera (const GameSession& session,
                               const WorldGround& ground,
                               const PlayerCustomization& customization,
                               points_t width,
                               points_t height) const;

    void draw (const Hud& hud,
               render::DrawList& dl,
               render::TextList& text,
               points_t width,
               points_t height,
               const PlayerCustomization& customization) const;

  private:
    using SavedMachineState = std::variant<std::monostate,
                                           mov::Vehicle::State,
                                           mov::Car::State,
                                           mov::Tractor::State,
                                           mov::Helicopter::State>;

    position_t portrait_target (position_t feet) const noexcept;
    void restore_staged (GameSession& session);
    void save_and_place_vehicle (GameSession& session,
                                 const WorldGround& ground,
                                 Machine machine);
    void step_row (int delta, PlayerCustomization& customization, Action& act);
    void choose_character (PlayerCustomization&, Action&, int delta);
    struct Pocket {
      int picture;
      const char* word;
      Action action { .consumed = true };
    };
    Pocket pocket (int item) const;
    void open_market ();
    void back_to_pack ();
    struct Panel;
    void remember (const AvatarCustomization& before);

    bool m_open = false;
    int m_badges = 4;
    bool m_startup = false;
    Tab m_tab = Tab::Avatar;
    int m_row = 0;
    enum class Look { Outfit, Portrait, Back };
    Look m_look = Look::Outfit;
    std::optional<Pack> m_pack;
    std::vector<int> m_links;
    std::vector<int> m_stored;
    int m_card = 0;
    bool m_from_basket = false;
    std::optional<WheelAction::Kind> m_winter;
    bool m_can_bounce = false;
    std::vector<AvatarCustomization> m_favourites;
    std::vector<AvatarCustomization> m_undo;

    // Smooth camera framing blend (0 = Avatar focus, 1 = Vehicle focus).
    proportion_t m_tab_blend = 0.0f * proportion[one];
    proportion_t m_detail {};
    proportion_t m_back_view {};
    seconds_t m_preview_time {};
    std::optional<seconds_t> m_snow_time;
    radians_t m_orbit_yaw = 0.0f * u::rad;
    radians_t m_orbit_pitch = 0.14f * u::rad;
    std::optional<platform::CursorPosition> m_press;
    bool m_orbiting = false;
    bool m_dragging = false;
    std::optional<std::pair<points_t, points_t>> m_hover;
    std::uint32_t m_rng = 0x51a7c0deu;

    // Showcase ground anchor & facing (oriented toward warm daylight).
    position_t m_hiker_pos {};
    direction_t m_showcase_fwd = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    position_t m_vehicle_pos {};
    direction_t m_vehicle_fwd = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));

    // Saved original state of the currently showcased vehicle and the player's
    // mode prior to opening mid-game.
    std::optional<Machine> m_staged_machine;
    SavedMachineState m_saved_state {};
    Walker::State m_previous_walker {};
    Doing m_previous_mode = Doing::on_foot ();
    Machine m_initial_vehicle = Machine::pickup;
    bool m_had_previous_vehicle = false;
  };
}

#endif
