#ifndef MOPPE_GAME_GAME_SESSION_HH
#define MOPPE_GAME_GAME_SESSION_HH

#include <moppe/game/adventure_camera.hh>
#include <moppe/game/fleet.hh>
#include <moppe/game/game_state.hh>
#include <moppe/game/input_frame.hh>
#include <moppe/game/loose_gear.hh>
#include <moppe/game/vehicle_missions.hh>
#include <moppe/map/surface.hh>
#include <moppe/mov/rig_world.hh>
#include <moppe/shared/world.hh>
#include <moppe/terrain/water_view.hh>

#include <optional>
#include <span>

namespace moppe::game {
  // Observable application-side effects of an ordinary simulation step.
  // The application decides how to realize these, keeping platform services
  // outside the simulation seam.
  struct GameSessionAdvanceResult {
    bool say_ouchies = false;
  };

  struct Surroundings;
  struct Toboggan;

  // How the view follows whatever the player is doing, the same for every
  // way of getting about: the eyes and the way ahead they look along, and
  // for the following cameras the point on the subject they swing about,
  // how it moves, and how far behind and how high above it they stand.
  struct CameraRig {
    scale_factor_t scale = 1.f * scale_factor[one];
    position_t eye = position (Vec3 ());
    // A seat in motion keeps the fractional part of its offset, even
    // close to the far edge of the map.
    displacement_t eye_residual {};
    direction_t ahead = unit_direction (Vec3 (0, 0, 1));
    position_t pivot = position (Vec3 ());
    velocity_t velocity = moppe::velocity (Vec3 ());
    meters_t distance = 6.5f * u::m;
    // As near as the ground may pull the camera in.
    meters_t nearest = 2.6f * u::m;
    degrees_t elevation = 18.0f * u::deg;
  };

  // How fast the subject goes, as the speedometer reads it.
  using kilometres_per_hour_t = quantity<si::kilo<si::metre> / si::hour, float>;

  // The mutable state of one playable session on a completed world.  The
  // world retains the surface; the bike and the glider borrow it for their
  // physical readings. A checkpoint is therefore meaningful only on the same
  // completed world.
  class GameSession {
  public:
    using State = GameState;

    // Live play copies the persistent phone progress into the session.
    // Isolated simulations and scripted captures have the full test fleet.
    void set_badges (int n) {
      m_badges = n;
    }
    int badges () const {
      return m_badges;
    }
    bool unlocked (Machine m) const {
      return m_badges >= unlock_badges (m);
    }

    GameSession (const WorldParams& world, const map::SurfaceGeometry& surface);
    GameSession (const GameSession&) = delete;
    GameSession& operator= (const GameSession&) = delete;
    GameSession (GameSession&&) = delete;
    GameSession& operator= (GameSession&&) = delete;

    GameLogicState& logic () noexcept {
      return m_logic;
    }
    const GameLogicState& logic () const noexcept {
      return m_logic;
    }

    // Every machine this player has (game/fleet.hh).
    Fleet& fleet () noexcept {
      return m_fleet;
    }
    const Fleet& fleet () const noexcept {
      return m_fleet;
    }
    const mov::PhysicsWorld& physics () const {
      return m_physics;
    }
    void settle_bike ();
    void sync_traffic (std::span<const MachineBody> traffic);
    void sync_work_equipment (seconds_t dt);
    void
    sync_outing_parts (const Toboggan* run, plan_extent_t period, seconds_t dt);

#define MOPPE_MACHINE(name, body, ...)                                         \
  mov::body& name () noexcept {                                                \
    return m_fleet.name;                                                       \
  }                                                                            \
  const mov::body& name () const noexcept {                                    \
    return m_fleet.name;                                                       \
  }
#include <moppe/shared/machines.inc>
#undef MOPPE_MACHINE

    // The bike being ridden, the motocross, the mountainbike, or the Long
    // John, or the motocross when none is.
    mov::Vehicle& ridden_bike () noexcept {
      return m_logic.m_doing == Doing::driving (Machine::mountain_bike)
               ? m_fleet.mountain_bike
             : m_logic.m_doing == Doing::driving (Machine::long_john)
               ? m_fleet.long_john
               : m_fleet.bike;
    }
    const mov::Vehicle& ridden_bike () const noexcept {
      return m_logic.m_doing == Doing::driving (Machine::mountain_bike)
               ? m_fleet.mountain_bike
             : m_logic.m_doing == Doing::driving (Machine::long_john)
               ? m_fleet.long_john
               : m_fleet.bike;
    }

    mov::Glider& glider () noexcept {
      return m_glider;
    }
    const mov::Glider& glider () const noexcept {
      return m_glider;
    }

    mov::Pogo& pogo () noexcept {
      return m_pogo;
    }
    const mov::Pogo& pogo () const noexcept {
      return m_pogo;
    }

    mov::Parachute& parachute () noexcept {
      return m_parachute;
    }
    const mov::Parachute& parachute () const noexcept {
      return m_parachute;
    }

    Walker& walker () noexcept {
      return m_walker;
    }
    const Walker& walker () const noexcept {
      return m_walker;
    }

    ChaseCamera& camera () noexcept {
      return m_camera;
    }
    const ChaseCamera& camera () const noexcept {
      return m_camera;
    }

    Stars& stars () noexcept {
      return m_stars;
    }
    const Stars& stars () const noexcept {
      return m_stars;
    }

    Dust& dust () noexcept {
      return m_dust;
    }
    const Dust& dust () const noexcept {
      return m_dust;
    }

    // The animals and the barns' poultry, planned with the world
    // (rebuild) and stepped with the session.
    Animals& animals () noexcept {
      return m_animals;
    }
    const Animals& animals () const noexcept {
      return m_animals;
    }
    Hens& hens () noexcept {
      return m_hens;
    }
    const Hens& hens () const noexcept {
      return m_hens;
    }
    Firefighting& firefighting () noexcept {
      return m_firefighting;
    }
    const Firefighting& firefighting () const noexcept {
      return m_firefighting;
    }

    position_t subject_position () const;
    direction_t subject_heading () const;
    kilometres_per_hour_t subject_speed_kmh () const;
    bool can_deploy_glider (const map::SurfaceGeometry& terrain) const;
    bool can_drop_bike () const;
    bool can_deploy_parachute (const map::SurfaceGeometry& terrain) const;
    bool can_mount_pogo () const;
    bool holding_fire_hose () const noexcept {
      return m_logic.m_fire_hose;
    }
    bool can_take_fire_hose () const;
    position_t fire_hose_reel () const;
    bool jeep_in_pickup () const noexcept {
      return m_logic.m_jeep_in_pickup;
    }
    bool can_load_jeep_in_pickup () const;
    bool can_unload_jeep_from_pickup () const;
    // What the mount key would take, on foot: of the machines, the
    // nearest within its reach (MachineKind::reach).
    std::optional<Machine> mount_within_reach () const;
    // Where someone stepping out of the boat, or off the jet ski, stands:
    // over whichever side, or the bow, has the shallowest water there, as
    // last reckoned.
    position_t boat_landing () const {
      return m_boat_landing;
    }
    // Each machine as the bumpers see it, and a blow to it
    // (game/rescue.hh).
    MachineBody machine_body (Machine machine) const;
    void push_machine (Machine machine,
                       const position_t& at,
                       const impulse_t& impulse);
    // On foot beside a stuck machine, which the mount key would take up a
    // rope to haul rather than get into.
    std::optional<Machine> haul_within_reach () const;
    // The machine on the rope, and where the rope is tied to it.
    std::optional<Machine> hauling () const;
    position_t rope_end () const;
    // Driving a machine that is stuck.
    bool stuck () const;
    // Flying, the machine the hook is over and the line would reach
    // (game/sling.hh), which the mount key would hook on.
    std::optional<Machine> hook_within_reach () const;
    // Out in the world for a hook to take, the helicopter's or the crane's.
    bool can_be_slung (Machine machine) const;
    // Flying low and slow enough to step out (of the helicopter or any air
    // machine).
    bool can_step_out_of_aircraft () const;
    bool can_step_out_of_helicopter () const;
    void clear_controls ();
    // Begin standing beside the parked bike, seen from behind.
    void start_on_foot ();
    CameraRig camera_rig () const;
    position_t pointer_subject (const map::SurfaceGeometry& surface) const;
    // In point play the hiker can turn without swinging the boom.
    std::optional<direction_t> orbit;
    std::optional<AdventureIntent> adventure;
    degrees_t orbit_lower {};
    scale_factor_t orbit_zoom = 1.f * scale_factor[one];
    // Moves the camera the way the current view follows the player over
    // `dt`; a following camera reset beforehand stands straight at its
    // place (settle_camera).
    void follow_camera (const map::SurfaceGeometry& surface, seconds_t dt);
    // Puts the camera straight where the current view rests, with no
    // easing: after a cinematic hands the view back.
    void settle_camera (const map::SurfaceGeometry& surface);
    // Changes how the player gets about, and with it the view: mounting
    // takes up the view last used for riding (from behind, unless Tab
    // chose another) and stepping off the one last used on foot.
    void set_mode (Doing mode);
    void apply_avatar_scale ();

    State state () const;
    void restore (const State& state);

    const std::optional<IndoorRoom>& interior () const {
      return m_interior;
    }

    void set_rooms (std::vector<IndoorRoom> rooms, plan_extent_t period) {
      m_interior.reset ();
      m_rooms = std::move (rooms);
      m_room_period = period;
    }

    void set_boat_landing (const position_t& at) {
      m_boat_landing = at;
    }

  private:
    int m_badges = 99;
    std::optional<IndoorRoom> m_interior;
    std::vector<IndoorRoom> m_rooms;
    plan_extent_t m_room_period = plan_extent (0.0f * u::m, 0.0f * u::m);
    GameLogicState m_logic;
    mov::PhysicsWorld m_physics;

  public:
    std::vector<LooseGear> gear;
    Carry carry;
    // The bridge moves as two rigid assemblies in this session's world.
    b3BodyId lift_deck {}, lift_weights {};

  private:
    std::vector<b3BodyId> m_traffic;
    struct WorkPart {
      b3BodyId body = b3_nullBodyId;
      b3Vec3 half {};
    };
    void sync_part (WorkPart& part,
                    seconds_t dt,
                    const Mat4& frame,
                    b3Vec3 centre,
                    b3Vec3 half,
                    bool present,
                    int group);
    WorkPart m_cabin, m_cradle, m_sled, m_coach, m_raft, m_launch;
    std::vector<WorkPart> m_work_parts;
    Fleet m_fleet;
    mov::Glider m_glider;
    mov::Pogo m_pogo;
    mov::Parachute m_parachute;
    position_t m_boat_landing = position (Vec3 ());
    Walker m_walker;
    ChaseCamera m_camera;
    AdventureCamera m_adventure;
    Stars m_stars;
    Dust m_dust;
    Animals m_animals;
    Hens m_hens;
    Firefighting m_firefighting;
  };

  // What the hands do with the machines, when game/affordances.hh says
  // a button does it: open the glider over the airborne bike, or let the
  // bike go from under it; take up a rope to a stuck machine, or let it
  // go; get in, or step out; and from the helicopter, hook a machine on
  // the line, or let it go.
  void deploy_glider (GameSession& session,
                      const map::SurfaceGeometry& terrain);
  void drop_bike (GameSession& session);
  void mount_pogo (GameSession& session);
  void dismount_pogo (GameSession& session);
  void deploy_parachute (GameSession& session,
                         const map::SurfaceGeometry& terrain);
  void cut_parachute (GameSession& session);
  bool take_rope (GameSession& session, Machine machine);
  void let_go_rope (GameSession& session);
  void take_fire_hose (GameSession& session);
  void drop_fire_hose (GameSession& session);
  void load_jeep_in_pickup (GameSession& session);
  void unload_jeep_from_pickup (GameSession& session,
                                const map::SurfaceGeometry& surface);
  void deploy_heli_bucket (GameSession& session);
  void stow_heli_bucket (GameSession& session);
  void toggle_heli_bucket_dump (GameSession& session);
  void get_in (GameSession& session, Machine machine);
  // The cheat menu's: at the wheel of `machine` wherever it stands, the
  // machine left behind let go of, and any rope or load with it.
  void take_over (GameSession& session, Machine machine);
  void step_out (GameSession& session, Machine machine);
  void hook_load (GameSession& session, Machine load);
  void let_load_go (GameSession& session);

  // What the wheels roll over, read from the world by the caller: how much
  // loose dust the ground gives up and its colour, and how thickly fallen
  // leaves lie there to be thrown up.
  struct GroundCover {
    proportion_t snow {};
    proportion_t dust = 1.0f * proportion[one];
    DisplayColor dust_color { 0.60f, 0.52f, 0.40f };
    DisplayColor clod_color { 0.42f, 0.34f, 0.24f };
    proportion_t leaves = 0.0f * proportion[one];
    // An open roof keeps rain off without shutting out the wind.
    bool under_cover = false;
  };

  // `strangers` are the other player's machines, which ours bump into
  // and are pushed off by, though only the other game moves them. With
  // `around`, the step also tends the clock, the camp, the line, the pan,
  // the basket, the beacons, and the animals (surroundings.hh).
  GameSessionAdvanceResult
  advance_game_session (const WorldParams& world,
                        const map::SurfaceGeometry& surface,
                        GameSession& session,
                        const InputFrame& input,
                        seconds_t dt,
                        const mov::TrunkField* trunks = nullptr,
                        const GroundCover& ground = {},
                        terrain::WaterView water = nullptr,
                        std::span<const MachineBody> strangers = {},
                        const Surroundings* around = nullptr);
}

#endif
