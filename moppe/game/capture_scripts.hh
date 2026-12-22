// The automated captures' scripted walks (MOPPE_WALK, walk_scripts.cc):
// where each starts, what it keeps from step to step, and the input it
// drives the walker with; and the cameras that film them
// (capture_cameras.cc).
#ifndef MOPPE_GAME_CAPTURE_SCRIPTS_HH
#define MOPPE_GAME_CAPTURE_SCRIPTS_HH

#include <moppe/game/camp.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/input_frame.hh>
#include <moppe/game/market_outing.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/gfx/mat4.hh>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace moppe::render {
  class Renderer;
}

namespace moppe::game {
  struct WorldPlaces;
  struct MarketDay;

  struct WalkScriptState {
    seconds_t time = 0.0f * u::s;
    // MOPPE_WALK=forage: the poisonous mushrooms it has left be.
    std::vector<std::uint32_t> forage_refused;
    // MOPPE_WALK=supper: when the foraging was done.
    seconds_t supper_since = -1.0f * u::s;
    // MOPPE_WALK=barn|byre|eggs: the barn's frame, and how far through
    // the way out of it the egg gatherer has come.
    std::optional<Mat4> barn;
    int egg_leg = 0;
    std::size_t hola_leg = 0;
    // MOPPE_WALK=fish: when the line last came in.
    seconds_t fish_rest = 1.0f * u::s;
    // MOPPE_WALK=boat-fish: when it got under way again.
    seconds_t boat_fish_off = -1.0f * u::s;
    // MOPPE_WALK=camp: the trees it camps between, the side it walks in
    // from, and how far through its steps it is.
    struct Camp {
      std::optional<HammockSite> site;
      bool wake = false;
      float side = 1.0f;
      int step = 0;
      seconds_t since = 0.0f * u::s;
    };
    Camp camp;
    // The camera follows an ordinary sequence of actions. A change
    // of leg depends on the loaded board, the hull and the walk.
    struct Delivery {
      enum class Leg {
        table,
        lift,
        carry,
        load,
        launch,
        outward,
        land,
        unload,
        fit,
        inspect,
        embark,
        homeward,
        finish
      };
      Leg leg = Leg::table;
      seconds_t since {};
      std::size_t next = 1;
    };
    Delivery delivery;
    market::Outing::State outing;
  };

  // The cameras automated captures film with (MOPPE_WALK_CAMERA=side,
  // MOPPE_RIDE_CAMERA, MOPPE_ANIMAL_CAMERA), and the view from the
  // hammock, each taking over play's following camera where it applies.
  class CaptureCameras {
  public:
    // Keep the focus pull and minimum horizontal coverage with the
    // lens. Replacing the shot replaces all three together.
    struct Lens {
      degrees_t vertical;
      aspect_ratio_t min_aspect {};
      std::optional<meters_t> depth {};
      degrees_t field_of_view (aspect_ratio_t aspect) const;
      static Lens portrait (degrees_t fov, meters_t distance) {
        return { fov, 1.16f * aspect_ratio[one], distance };
      }
    };

    // After the session's step: places play's camera where one of the
    // views applies.
    void override_camera (GameSession& session,
                          const WorldGround& ground,
                          seconds_t interval,
                          const MarketDay* day = nullptr);

    // MOPPE_WALK=animals: the animal the walk began by, to film from the
    // side `side` of it (or the side last filmed from).
    void watch_flock (std::size_t flock, direction_t side) {
      watched_flock = flock;
      watch_side = side;
    }
    void watch (std::size_t animal, std::optional<direction_t> side) {
      watched = animal;
      if (side)
        watch_side = *side;
    }

    // The lens a film camera asks for this step.
    std::optional<degrees_t> lens (aspect_ratio_t aspect) const {
      if (m_lens)
        return m_lens->field_of_view (aspect);
      return std::nullopt;
    }

    std::optional<meters_t> portrait_distance () const {
      return m_lens ? m_lens->depth : std::nullopt;
    }

    // A one-step insert for a walk reel. Eye and target share a pivot
    // to retain millimetres on a large map.
    struct Insert {
      position_t pivot;
      displacement_t eye, target;
      Lens lens;
    };
    void insert (Insert shot) {
      m_insert = shot;
    }

  private:
    std::optional<Insert> m_insert;
    // Someone in the hammock sees through eyes that lie back in it; any
    // other camera stands off and can be walked round with the look.
    // Both ease from and to where the walker stood.
    void rest (GameSession&, const WorldGround&, const MarketDay*);
    // The camera is placed back into the chase spring on each tick.
    // Keep an independent starting point for the reversible turn.
    struct Approach {
      PlaceView view; // eye relative to the seat
      position_t seat, feet;
      CamMode mode;
      play_time_t last;
    };
    std::optional<Approach> seat_approach;

    // MOPPE_WALK_CAMERA=side: a camera locked beside the walking figure,
    // so the gait can be judged against the ground passing beneath it.
    void walk_side (GameSession& session,
                    const WorldGround& ground,
                    seconds_t interval);
    std::optional<direction_t> study_heading;

    // MOPPE_ANIMAL_CAMERA=<metres>, with MOPPE_WALK=animals[:SPECIES]: a
    // camera that far from the animal the walk began by, square to the
    // walker's way in so both show, following it as it goes.
    void follow_animal (GameSession& session,
                        const WorldGround& ground,
                        seconds_t interval);

    // MOPPE_RIDE_CAMERA=side|front: a camera locked beside or ahead of
    // the ridden bike or mountainbike, the glider, the driven jeep or
    // boat, or whatever hangs under the helicopter, to judge the rider
    // and the machine. Detail and orbit film the vehicle itself.
    // MOPPE_RIDE_CAMERA_ANGLE sets their starting angle from behind.
    // The helm view puts you at the controls of any driven vehicle.
    void
    ride (GameSession& session, const WorldGround& ground, seconds_t interval);

    // MOPPE_BOARD_CAMERA=side|reverse: stay on the same side of the
    // same machine before, during and after a mount or dismount.
    void board (GameSession& session, const WorldGround& ground);
    std::optional<Machine> board_machine;
    int board_side = 1;

    // Cameras for filming the boat (MOPPE_RIDE_CAMERA): `drone` follows
    // high behind, `aerial` far off with a long lens, `orbit` circles it,
    // `top` looks straight down on it, `fpv` races close behind and low,
    // `hull` is mounted low on its side looking back at the helmsman,
    // `stern` over the long-tail looking ahead, `helm` is the helmsman's
    // eyes, and `flyby` stands on the water ahead of it and watches it
    // pass on a long lens. MOPPE_RIDE_CAMERA_ANGLE swings the following
    // ones round, degrees to the right of behind.
    bool film_boat (GameSession& session,
                    const WorldGround& ground,
                    std::string_view view,
                    seconds_t interval);

    // The side camera's height over a swimmer, eased between afloat and
    // under.
    meters_t swim_lift = 1.25f * u::m;
    // A precise point in the vicinity of a moving subject. Offset
    // stays in metres even if the subject is 70 km from the origin.
    struct TrackingPoint {
      position_t pivot {};
      displacement_t offset {};
      displacement_t from (position_t eye) const;
      displacement_t
      follow (position_t subject, per_second_t rate, seconds_t dt);
    };
    // The animal camera's subject, its side of it, and its eased aim.
    std::optional<std::size_t> watched;
    std::optional<std::size_t> watched_flock;
    direction_t watch_side = unit_direction (Vec3 (1, 0, 0));
    std::optional<TrackingPoint> watch_target;
    // Elapsed orbit time. For the boat, also the subject and its
    // heading as eased, the fly-by's stand, and its lens.
    seconds_t film_time = 0.0f * u::s;
    TrackingPoint film_at, film_stand;
    direction_t film_heading;
    std::optional<Lens> m_lens;
  };

  // What a walk script stands in and moves.
  struct ScriptStage {
    GameSession& session;
    WorldGround ground;
    Surroundings around;
    const WorldPlaces& places;
    const MushroomPatch& mushrooms;
    position_t spawn;
    CaptureCameras& cameras;
    render::Renderer* renderer;
  };

  class WalkScripts {
  public:
    // Once the world is ready, places the walker where the launch's
    // script begins: MOPPE_WALK=camp a few steps from the fit pair of
    // trees nearest the spawn, on whichever side is clearer to walk in
    // from; fish on the bank of the open water nearest the spawn, facing
    // out over it; landing|sanctuary|farm and the like on foot at the
    // landing's jetty, a sanctuary's gate, or a farm, facing it.
    void stage (const ScriptStage& s);
    void small_supper () {
      m_supper_for_one = true;
    }

    // A deterministic on-foot script: "walk", "run", and "jump" hold one
    // gait, "tour" stands, walks, runs, jumps twice from the run, and
    // comes to rest, turning gently throughout so a following camera
    // sees the figure from changing sides, and "forage" starts beside the
    // mushrooms nearest the spawn and picks its way from one to the next.
    InputFrame
    step (const ScriptStage& s, std::string_view script, seconds_t interval);

  private:
    void stage_bank (const ScriptStage& s);
    void stage_place (const ScriptStage& s);
    void stage_camp (const ScriptStage& s);

    // The camp script: walk in between the trees and hang the hammock,
    // step out and light a fire, come back and lie down, and after a
    // while see the sky through the sleeper's eyes.
    InputFrame camp (const ScriptStage& s, seconds_t interval);

    WalkScriptState m_state;
    bool m_supper_for_one = false;
  };
}

#endif
