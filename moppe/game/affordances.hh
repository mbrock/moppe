#ifndef MOPPE_GAME_AFFORDANCES_HH
#define MOPPE_GAME_AFFORDANCES_HH

// What can be done just now, and with which button: one reckoning that
// the step reads to do what a pressed button does, and the HUD reads to
// prompt for it and to label a touch screen's buttons (hud.cc words it).
// Steering, the throttle, and the thumb (Space) are not here: they are held,
// not pressed, and every machine reads them its own way
// (game/machine_controls.hh).

#include <moppe/game/action_wheel.hh>
#include <moppe/game/machine.hh>
#include <moppe/map/surface.hh>
#include <moppe/shared/action_list.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace moppe::game {
  class GameSession;
  struct InputFrame;
  struct Surroundings;
  enum class Supper : std::uint8_t;
  enum class RigaAction : std::uint8_t;
  struct WorldGround;
  std::optional<WheelAction::Kind> winter_gear (const GameSession& session,
                                                const WorldGround& ground);

  // The game's few buttons, whatever the host calls them.
  enum class Button : std::uint8_t { use, mount, hammock, fire, pogo };

  // Something the player could do just now, and to what.
  struct Affordance {
    enum class Verb : std::uint8_t {
      // On foot, by hand.
      let_go_rope,
      tend_line,
      pick,
      take_egg,
      cook,
      get_up,
      lie_down,
      sit_bench,
      rest_shelter,
      read_kiosk,
      use_computer,
      use_radar,
      hang_hammock,
      take_down_hammock,
      tend_beacon,
      light_fire,
      douse_fire,
      cast,
      take_water,
      filter_water,
      drink_water,
      // Carried equipment: the pogo stick, the parachute, and the fire hose.
      mount_pogo,
      dismount_pogo,
      deploy_parachute,
      cut_parachute,
      take_hose,
      drop_hose,
      // Cargo bed: loading and unloading the jeep in the back of the pickup.
      load_jeep_in_pickup,
      unload_jeep_from_pickup,
      // The machines.
      drop_bike,
      deploy_glider,
      let_load_go,
      hook,
      deploy_bucket,
      stow_bucket,
      drop_water,
      water_cannon,
      toggle_lights,
      harvester_cut,
      harvester_load,
      harvester_drop,
      rally_turbo,
      garbage_compact,
      timber_crane,
      crane_set_up,
      crane_lower,
      crane_pack_up,
      plane_smoke,
      monster_nitro,
      ice_cream_party,
      shuttle_burn,
      shuttle_bay,
      shuttle_chute,
      police_beacons,
      haul,
      ride_along,
      take,
      step_out,
      // The bus: on at a stop, and off (or off at the next stop).
      board_bus,
      leave_bus,
      wait_train,
      board_train,
      leave_train,
      wait_ferry,
      board_ferry,
      leave_ferry,
      // Only said: a machine stuck.
      stuck,
      steam_stones,
      visit_riga,
      lift_plank,
      lower_plank,
      mend_pier,
      load_plank,
      unload_plank,
      return_plank,
      board_pickup,
      await_driver,
      ride_ahead,
      leave_pickup,
      take_portion,
      return_portion,
      give_portion,
      leave_portion,
      store_portion,
      wait_at_fire,
      wait_at_market,
      share_supper,
      start_supper,
    };
    Verb verb = Verb::stuck;
    // The button that does it; none for what is only said.
    std::optional<Button> button;
    // Worth a prompt of its own. What can be done almost anywhere (light
    // a fire, step out) is only offered on its button.
    bool prompted = true;
    // Pressing it does nothing but show that it will not do: a
    // poisonous mushroom, a basket full of eggs.
    bool refused = false;
    // The machine, mushroom, nest box, beacon, stop or peer it is done to.
    Machine machine = Machine::bike;
    std::uint32_t object = 0;
    std::uint64_t peer = 0;
    RigaAction activity {};
    // A presented action can outlive a bite, a pan toss or a stop.
    // Repeating the button binding would silently do something else.
    enum class Moment : std::uint8_t {
      ordinary,
      wind,
      strike,
      turn,
      eat,
      burnt,
      busy,
      request_stop,
      stay_on,
      step_down
    } moment = Moment::ordinary;
    bool same_offer (const Affordance& seen) const {
      return !refused && !seen.refused && verb == seen.verb &&
             moment == seen.moment && button == seen.button &&
             machine == seen.machine && object == seen.object &&
             peer == seen.peer && activity == seen.activity;
    }
  };

  // One ordered reading of the world. The first prompt, the effect of
  // a button, and a still-valid click can be three different offers.
  // A reply is a value so it can safely outlive this reading.
  class Affordances {
  public:
    void offer (Affordance action);
    void prefer (Affordance action);

    std::optional<Affordance> prompt () const;
    std::optional<Affordance> for_button (Button button) const;
    std::optional<Affordance> matching (const Affordance& seen) const;

    const Affordance* begin () const {
      return m_actions.begin ();
    }
    const Affordance* end () const {
      return m_actions.end ();
    }
    bool empty () const {
      return m_actions.empty ();
    }
    const Affordance& front () const {
      return m_actions.front ();
    }

    // Count even mutually exclusive choices. Four for the rope, hose
    // and pickup. Twelve by hand. Sixteen for carried and driven gear
    // (only one matching equipment binding). Ten for travel, seats,
    // pogo and a stuck machine. Each line and each reach test names
    // at most one target regardless of the size of the world.
    // Two more for a sauna seat and its stove.
    // By the passenger door, or on the market run.
    static constexpr std::size_t capacity = 4 + 12 + 16 + 10 + 2 + 2;

  private:
    ActionList<Affordance, capacity> m_actions;
  };

  // What can be done here, most pressing first. `around` is the world
  // the walker's hands reach into; without it only the machines are
  // reckoned with.
  Affordances affordances (const GameSession& session,
                           const map::SurfaceGeometry& terrain,
                           const Surroundings* around);

  // The prompt and a distant player looking at the same pan see the
  // same moment, including the brief chance to turn the food.
  Affordance cooking_offer (Supper supper);

  // Does it. The one switch on Verb that acts.
  void perform (GameSession& session,
                const map::SurfaceGeometry& terrain,
                const Surroundings* around,
                const Affordance& affordance);

  // For each button `input` presses, does the first thing here that
  // button does, and takes the press from `input`.
  void press_buttons (GameSession& session,
                      const map::SurfaceGeometry& terrain,
                      const Surroundings* around,
                      InputFrame& input);
}

#endif
