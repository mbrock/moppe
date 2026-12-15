#ifndef MOPPE_GAME_SNOW_HH
#define MOPPE_GAME_SNOW_HH

#include <moppe/game/doing.hh>
#include <moppe/gfx/math.hh>
#include <moppe/mov/ground_contact.hh>

#include <array>
#include <map>
#include <optional>
#include <vector>

namespace moppe::game {
  // Vertex height of the wind-deposited layer, before compression.
  mov::GroundOffset powder_layer (proportion_t cover);

  class GameSession;
  class SnowPack;
  class Dust;
  struct WalkerPose;

  class SkiTrail {
  public:
    void cut (const WalkerPose& pose,
              SnowPack& snow,
              proportion_t cover,
              Dust* dust);
    void lift () {
      m_last = {};
      m_spray = {};
      m_air.reset ();
      m_settled = false;
    }

  private:
    std::array<std::optional<position_t>, 2> m_last {};
    std::array<meters_t, 2> m_spray {};
    std::optional<plan_position_t> m_air;
    bool m_settled = false;
  };

  // Per-player track memory so local and remote actors press snow alike.
  struct SnowTrail {
    std::optional<position_t> last;
    direction_t heading {};
    Doing mode;
    meters_t distance {};
    bool left = false;
  };

  void disturb_snow (GameSession& session, proportion_t cover);
  void press_snow_tracks (SnowPack& snow,
                          SnowTrail& trail,
                          Doing mode,
                          const position_t& at,
                          direction_t heading,
                          bool contact,
                          proportion_t cover,
                          const WalkerPose* walker = nullptr);

  // Signed relief relative to untouched powder. Keep only tiles somebody
  // has crossed, independent of the camera. Revisit a tile and the old
  // tracks are still there. At the budget, retire the least recently used.
  class SnowPack {
  public:
    static constexpr int tile = 64, window = 12, pixels = window * tile;
    static constexpr meters_t spacing = 0.08f * u::m;
    static constexpr meters_t depth = 0.16f * u::m;
    using Key = std::array<int, 2>;
    static Key tile_at (plan_position_t at);
    // Shear moves loose snow across the cut. Positive to the right
    // of travel, zero for a boot or a wheel pressing straight down.
    void press (plan_position_t from,
                plan_position_t to,
                meters_t radius,
                meters_t sink,
                meters_t belt_phase = -1.0f * u::m,
                control_signal_t shear = {});
    // Origin is a tile corner; the upload is centred about the camera.
    bool read (Key origin, std::vector<std::uint8_t>& image) const;
    std::uint64_t revision () const {
      return m_revision;
    }

  private:
    struct Tile {
      std::array<std::uint8_t, tile * tile> height;
      std::uint64_t touched {};
      Tile () {
        height.fill (128);
      }
    };
    std::map<Key, Tile> m_tiles;
    std::uint64_t m_revision {};
  };
}
#endif
