#ifndef MOPPE_GAME_ICE_TRAIL_HH
#define MOPPE_GAME_ICE_TRAIL_HH

#include <moppe/game/game_clock.hh>

#include <array>
#include <optional>
#include <vector>

namespace moppe::render {
  class DrawList;
}

namespace moppe::game {
  class Dust;
  struct WalkerPose;

  void draw_skate_shadow (render::DrawList& dl,
                          const WalkerPose& pose,
                          meters_t level);

  // Per skater, just like snow tracks. Ice is a separate sheet above
  // the terrain, so draw short fading scratches on that sheet instead
  // of pressing footprints into the lake bed.
  class IceTrail {
  public:
    void cut (const WalkerPose& pose, play_time_t now, Dust& dust);
    void lift ();
    bool visible (play_time_t now) const;
    void draw (render::DrawList& dl, play_time_t now) const;

  private:
    struct Scratch {
      position_t from, to;
      play_time_t when;
      proportion_t pressure;
    };
    static constexpr int limit = 420;
    static constexpr duration_t lifetime = 6.0 * u::s;
    std::array<std::optional<position_t>, 2> m_last {};
    play_time_t m_when = play_time (0);
    std::vector<Scratch> m_cuts;
    unsigned m_next = 0;
  };
}

#endif
