#ifndef MOPPE_GAME_PLAY_DIRECTOR_HH
#define MOPPE_GAME_PLAY_DIRECTOR_HH

#include <memory>

namespace moppe::game {
  struct Doing;
  struct InputFrame;

  // What can claim the next step. None of these facts owns borrowed
  // world data, user input, or a time interval.
  struct PlayState {
    bool menu = false;
    bool connected = false;
    bool air_mail = false;
    bool opening = false;
    bool rescue = false;
    bool customizing = false;
    bool moon = false;
    bool returning = false;
    bool filming = false;
    bool pointing = false;
    bool studio = false;
    bool script = false;
    bool demo = false;
    bool dialog = false;
    bool reading_map = false;
    bool operator== (const PlayState&) const = default;
  };

  enum class PlayScene {
    field,
    point,
    letter,
    return_trip,
    moon,
    rescue,
    customizer,
    opening,
    air_mail
  };

  enum class Pilot { player, walk, demo, coast, paused };

  enum class Hands { world, map, dialog };

  // Steering is elected after input is sampled. A look around is not
  // a takeover, and changes in stick magnitude need no new election.
  struct SteeringState {
    bool manual = false;
    bool mode_changed = false;
    bool cycle_camera = false;
    bool hang_on_foot = false;
    bool postcard = false;
    bool guiding = false;
    static bool manual_control (const InputFrame& input, Doing mode);
    bool operator== (const SteeringState&) const = default;
  };

  enum class Guidance { keep, cancel };

  enum class Invitation { none, junction, stop, arrival };
  struct PromptWindow {
    bool junction = false, stop = false, beyond_fork = false, arrival = false;
    bool operator== (const PromptWindow&) const = default;
  };

  struct PlayPlan {
    PlayScene scene;
    Pilot pilot;
    Hands hands = Hands::world;

    // Reading transfers the pointer, but an existing driver still
    // owns the bars. A modal interaction takes both.
    bool guiding () const {
      return scene == PlayScene::point && hands != Hands::dialog;
    }

    bool pointing () const {
      return guiding () && hands == Hands::world;
    }

    // A letter borrows the lens while the player keeps moving.
    bool in_field () const {
      return scene == PlayScene::field || scene == PlayScene::point ||
             scene == PlayScene::letter;
    }

    bool operator== (const PlayPlan&) const = default;
  };

  // The clock and the camera consult the same scene selection. A local
  // menu can pause time while the chosen shot remains on screen.
  class PlayDirector {
  public:
    PlayDirector ();
    ~PlayDirector ();
    PlayPlan read (const PlayState& state) const;
    Guidance guidance (const SteeringState& state) const;
    Invitation invite (PromptWindow) const;

  private:
    struct Rules;
    std::unique_ptr<Rules> m_rules;
  };
}

#endif
