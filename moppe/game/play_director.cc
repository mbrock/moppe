#include <moppe/game/play_director.hh>
#include <moppe/runtime/decision.hh>

#include <optional>

namespace moppe::game {
  namespace {
    using Scene = runtime::Decision<PlayState, PlayScene>;
    using Controls = runtime::Decision<PlayState, Pilot>;
    using Focus = runtime::Decision<PlayState, Hands>;

    template <class Action>
    auto claim (Action action, bool PlayState::* active = nullptr) ->
      typename runtime::Decision<PlayState, Action>::Rule {
      using Turn = runtime::Decision<PlayState, Action>;
      for (;;) {
        const auto state = std::get<PlayState> (co_yield Turn::begin ());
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
  }

  struct PlayDirector::Rules {
    Scene scene { scenes () };
    Controls pilot { controls () };
    Focus hands { focus () };
    std::optional<PlayState> last;
    PlayPlan plan {};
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
}
