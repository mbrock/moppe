#include <moppe/game/doing.hh>
#include <moppe/game/input_frame.hh>
#include <moppe/game/play_director.hh>
#include <moppe/runtime/decision.hh>

#include <optional>

namespace moppe::game {
  namespace {
    using Scene = runtime::Decision<PlayState, PlayScene>;
    using Controls = runtime::Decision<PlayState, Pilot>;
    using Focus = runtime::Decision<PlayState, Hands>;
    using Steering = runtime::Decision<SteeringState, Guidance>;

    template <class State = PlayState, class Action>
    auto claim (Action action, bool State::* active = nullptr) ->
      typename runtime::Decision<State, Action>::Rule {
      using Turn = runtime::Decision<State, Action>;
      for (;;) {
        const auto state = std::get<State> (co_yield Turn::begin ());
        if (!active || state.*active)
          co_yield Turn::offer (action);
      }
    }

    Scene::Rule studio_camera () {
      for (;;) {
        const auto state = std::get<PlayState> (co_yield Scene::begin ());
        if (state.studio)
          co_yield Scene::veto ([] (const PlayScene& scene) {
            return scene == PlayScene::letter || scene == PlayScene::point;
          });
      }
    }

    Scene::Game scenes () {
      Scene::Game game;
      // Registration order breaks ties. The scene that owns a cut also
      // advances it, even when another view is waiting underneath.
      game.add (claim (PlayScene::air_mail, &PlayState::air_mail));
      game.add (claim (PlayScene::opening, &PlayState::opening));
      game.add (claim (PlayScene::rescue, &PlayState::rescue));
      game.add (claim (PlayScene::customizer, &PlayState::customizing));
      game.add (claim (PlayScene::moon, &PlayState::moon));
      game.add (claim (PlayScene::return_trip, &PlayState::returning));
      game.add (claim (PlayScene::letter, &PlayState::filming));
      game.add (claim (PlayScene::point, &PlayState::pointing));
      game.add (claim (PlayScene::field));
      game.add (studio_camera ());
      return game;
    }

    Focus::Game focus () {
      Focus::Game game;
      game.add (claim (Hands::dialog, &PlayState::menu));
      game.add (claim (Hands::dialog, &PlayState::dialog));
      game.add (claim (Hands::map, &PlayState::reading_map));
      game.add (claim (Hands::world));
      return game;
    }

    Controls::Rule shared_clock () {
      for (;;) {
        const auto state = std::get<PlayState> (co_yield Controls::begin ());
        if (state.connected)
          co_yield Controls::veto (
            [] (const Pilot& pilot) { return pilot == Pilot::paused; });
      }
    }

    Controls::Game controls () {
      Controls::Game game;
      // Being online can veto pause. The menu still consumes controls.
      game.add (claim (Pilot::paused, &PlayState::menu));
      game.add (claim (Pilot::coast, &PlayState::menu));
      game.add (claim (Pilot::walk, &PlayState::script));
      game.add (claim (Pilot::demo, &PlayState::demo));
      game.add (claim (Pilot::player));
      game.add (shared_clock ());
      return game;
    }

    Steering::Rule takeover (bool SteeringState::* active) {
      for (;;) {
        const auto state =
          std::get<SteeringState> (co_yield Steering::begin ());
        if (state.*active)
          co_yield Steering::veto (
            [] (const Guidance& g) { return g == Guidance::keep; });
      }
    }

    using Prompt = runtime::Decision<PromptWindow, Invitation>;
    // Wait for the turn before advertising a stop on its far side.
    // Otherwise the same chip could appear twice, split by the fork.
    Prompt::Rule this_leg_only () {
      for (;;) {
        const auto window = std::get<PromptWindow> (co_yield Prompt::begin ());
        if (window.beyond_fork)
          co_yield Prompt::veto (
            [] (const Invitation& ask) { return ask == Invitation::stop; });
      }
    }

    Prompt::Game invitations () {
      Prompt::Game game;
      // At the destination there is no longer an exit to choose.
      game.add (claim (Invitation::arrival, &PromptWindow::arrival));
      // The exit question owns the approach. An unanswered stop can
      // still win beyond the fork, but only inside its own window.
      game.add (claim (Invitation::junction, &PromptWindow::junction));
      game.add (claim (Invitation::stop, &PromptWindow::stop));
      game.add (claim<PromptWindow> (Invitation::none));
      game.add (this_leg_only ());
      return game;
    }

    Steering::Game steering () {
      Steering::Game game;
      // A postcard borrows only the lens. Neither it nor a future
      // route owner may outrank a rider taking back the bars.
      game.add (claim (Guidance::keep, &SteeringState::postcard));
      game.add (claim (Guidance::keep, &SteeringState::guiding));
      game.add (claim<SteeringState> (Guidance::cancel));
      game.add (takeover (&SteeringState::manual));
      game.add (takeover (&SteeringState::mode_changed));
      game.add (takeover (&SteeringState::cycle_camera));
      game.add (takeover (&SteeringState::hang_on_foot));
      return game;
    }
  }

  struct PlayDirector::Rules {
    Scene scene { scenes () };
    Controls pilot { controls () };
    Focus hands { focus () };
    std::optional<PlayState> last;
    PlayPlan plan {};
    runtime::CachedDecision<SteeringState, Guidance> bars { steering () };
    runtime::CachedDecision<PromptWindow, Invitation> prompts {
      invitations ()
    };
  };

  PlayDirector::PlayDirector () : m_rules (std::make_unique<Rules> ()) {}
  PlayDirector::~PlayDirector () = default;

  PlayPlan PlayDirector::read (const PlayState& state) const {
    // All policy inputs are values. Reuse an election across the fixed
    // step, camera, HUD and pointer until one of those values changes.
    auto& r = *m_rules;
    if (r.last != state) {
      r.plan = { r.scene.choose (state),
                 r.pilot.choose (state),
                 r.hands.choose (state) };
      r.last = state;
    }
    return r.plan;
  }

  bool SteeringState::manual_control (const InputFrame& input, Doing mode) {
    // Operating the pump and beacons must not release the parking brake
    // or interrupt the drive. The same buttons can steer other machines.
    const bool pump = mode == Doing::driving (Machine::fire_truck);
    const bool riding = mode != Doing::on_foot ();
    return input.turn != control_signal_t {} ||
           input.drive != control_signal_t {} || input.toggle_mount ||
           input.toggle_pogo || (input.use && !pump) ||
           (riding && (input.run || (input.lean_back && !pump) ||
                       input.boost > .1f * proportion[one]));
  }

  Guidance PlayDirector::guidance (const SteeringState& state) const {
    return m_rules->bars.choose (state);
  }

  Invitation PlayDirector::invite (PromptWindow approach) const {
    return m_rules->prompts.choose (approach);
  }
}
