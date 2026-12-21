// G, for whoever is lost or stuck: rescue back to the nearest spot that
// makes sense for what they are doing -- the road by the nearest bus stop
// for wheeled machines and walkers, the nearest rideable snowfield for the
// snowmobile, the nearest open water for the boat or jet ski, and the
// nearest open clearing for the helicopter, aimed in a clear direction to
// set off. The view does not cut there. It rises out of play's view,
// looking down on where they were, flies over high enough to clear the
// ground between, and comes down into play's view again where they have
// been set down, which it hands back as it ends.
#ifndef MOPPE_GAME_WAY_BACK_HH
#define MOPPE_GAME_WAY_BACK_HH

#include <moppe/game/frame_view.hh>
#include <moppe/gfx/math.hh>

#include <cstddef>
#include <optional>
#include <span>

namespace moppe::game {
  class BusLine;
  class GameSession;
  struct WorldGround;

  // Where a rescue sets one down, in the copy of the world nearest where
  // they were: on the road a little before a bus stop (left half, which
  // buses leave free), on a snowfield facing an open run, afloat on open
  // navigable water facing away from shore, or in a clear opening for the
  // helicopter. `stop` is set only when arriving at a bus stop.
  struct RoadsidePlace {
    std::optional<std::size_t> stop;
    position_t machine {};
    position_t feet {};
    direction_t heading = unit_direction (Vec3 (0, 0, 1));
    std::optional<meters_t> water_level;
    const char* destination = "road";
  };

  // The place by the stop nearest `from`, clear of any positions in `avoid`;
  // none when the world has no bus.
  [[nodiscard]] std::optional<RoadsidePlace>
  roadside_near (const BusLine& line,
                 const WorldGround& ground,
                 const position_t& from,
                 std::span<const position_t> avoid = {});

  // The nearest rideable snowfield spot aimed along an open snowy run.
  [[nodiscard]] std::optional<RoadsidePlace>
  snowfield_near (const WorldGround& ground,
                  const position_t& from,
                  std::span<const position_t> avoid = {});

  // The nearest unfrozen navigable water of at least `min_depth`, aimed out
  // into open water.
  [[nodiscard]] std::optional<RoadsidePlace>
  water_near (const WorldGround& ground,
              const position_t& from,
              meters_t min_depth,
              std::span<const position_t> avoid = {});

  // The nearest dry, level clearing large enough for a helicopter's rotors,
  // aimed into clear air.
  [[nodiscard]] std::optional<RoadsidePlace>
  clearing_near (const WorldGround& ground,
                 const position_t& from,
                 std::span<const position_t> avoid = {});

  // Picks the right rescue spot for what `session` is currently doing,
  // keeping clear of any companion positions in `avoid`.
  [[nodiscard]] std::optional<RoadsidePlace>
  rescue_place_for (const GameSession& session,
                    const BusLine& line,
                    const WorldGround& ground,
                    const position_t& from,
                    std::span<const position_t> avoid = {});

  // Whether the way back takes the player as they are: not riding the bus
  // or along in the other player's machine, nor lying in the hammock.
  [[nodiscard]] bool can_take_way_back (const GameSession& session);

  // Whether they arrive on foot at `place`: walking, pogoing, parachuting,
  // gliding without the bike, or a watercraft with no water destination.
  [[nodiscard]] bool arrives_on_foot (const GameSession& session,
                                      const RoadsidePlace& place);
  [[nodiscard]] bool arrives_on_foot (const GameSession& session);

  // Moves the player to `place`, and the machine they drive with them,
  // stopped and out of trouble; a rope, hose, bucket, or slung load is let
  // go and the fishing line comes in.
  void set_down (GameSession& session, const RoadsidePlace& place);

  // Teleports the player (and their active vehicle or flight rig where the
  // destination supports it) immediately to `target` (e.g., right-clicking on
  // the unfolded map).
  void teleport_to (GameSession& session,
                    const WorldGround& ground,
                    const plan_position_t& target);

  // Wheel experiments retain the selected machine, even a beached boat.
  RoadsidePlace sandbox_arrival (const GameSession&,
                                 const WorldGround&,
                                 plan_position_t,
                                 direction_t);

  class WayBack {
  public:
    // Begins the flight from play's view `from`, which looks at `subject`,
    // to `place`, where the player arrives at `to`.
    void start (const FrameCameraReading& from,
                const position_t& subject,
                const position_t& to,
                const RoadsidePlace& place,
                const WorldGround& ground);
    void stop () noexcept {
      m_active = false;
    }
    // Moves the flight on by `dt`. True on the one step it passes over
    // the top, where the player is to be set down.
    bool tick (seconds_t dt);

    bool active () const noexcept {
      return m_active;
    }
    const RoadsidePlace& place () const noexcept {
      return m_place;
    }
    // The view, given play's own just now: after the top the flight
    // comes down into it.
    FrameCameraReading camera (const FrameCameraReading& play,
                               const WorldGround& ground) const;
    proportion_t motion_blur () const;

  private:
    // How far through the flight, 0 to 1.
    proportion_t progress () const;

    FrameCameraReading m_from {};
    position_t m_subject {};
    position_t m_to {};
    // The top of the flight, over the middle of the way, and the level
    // way across.
    position_t m_top {};
    displacement_t m_across {};
    RoadsidePlace m_place {};
    seconds_t m_elapsed {};
    seconds_t m_length {};
    bool m_arrived = false;
    bool m_active = false;
  };
}

#endif
