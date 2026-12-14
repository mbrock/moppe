#ifndef MOPPE_GAME_AIR_MAIL_HH
#define MOPPE_GAME_AIR_MAIL_HH

#include <moppe/game/frame_view.hh>
#include <moppe/game/vehicle_equip.hh>

namespace moppe::render {
  class Renderer;
}

namespace moppe::game {
  struct WorldGround;
  struct FleetScene;

  // A passing saucer loses its load. Both actors are scenery, so skipping
  // even in mid-drop leaves the player's fleet and physics untouched.
  struct AirMail {
    enum class Cargo { IceCream, Police, Monster };
    static constexpr seconds_t duration = 12.0f * u::s;

    position_t origin;
    direction_t course;
    Cargo cargo;
    seconds_t time = 0.0f * u::s;

    struct Shot {
      FrameCameraReading camera;
      HelicopterPose saucer;
      CarPose load;
      UfoEquip lights;
    };

    static AirMail plan_flight (const WorldGround& ground,
                                const position_t& player,
                                unsigned seed);
    int shot_index () const {
      return time < 3.0f * u::s   ? 0
             : time < 5.6f * u::s ? 1
             : time < 8.5f * u::s ? 2
                                  : 3;
    }
    Shot shot () const;
    void draw (const FleetScene& scene) const;
    void glow (render::Renderer& renderer, const position_t& eye) const;
  };
}

#endif
