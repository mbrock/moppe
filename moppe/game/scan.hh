#ifndef MOPPE_GAME_SCAN_HH
#define MOPPE_GAME_SCAN_HH

// Q sends a pulse over the soil. Its glow lives in the world, while
// captions follow projected anchors in sharp display points. Each may
// answer for just the object that the scan exposed.

#include <moppe/game/camp.hh>
#include <moppe/game/hud.hh>
#include <moppe/game/interaction.hh>
#include <moppe/game/mushrooms.hh>
#include <moppe/gfx/math.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/text.hh>
#include <moppe/shared/game_clock.hh>

#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace moppe::game {
  class RoadSigns;
  struct WorldGround;

  // How far the ring goes, how fast, and how long what it finds stays lit
  // before fading.
  inline constexpr meters_t scan_reach = 60.0f * u::m;
  inline constexpr speed_t scan_speed = 24.0f * u::m / u::s;
  inline constexpr seconds_t scan_lit = 12.0f * u::s;
  inline constexpr seconds_t scan_fade = 1.5f * u::s;

  struct ScanFind {
    enum class Kind : std::uint8_t { mushrooms, poisonous, hammock };
    Kind kind = Kind::mushrooms;
    // Where the thing is: a group's middle on the ground, or the middle
    // of a hammock's span at strap height.
    position_t at = position (Vec3 ());
    // How many mushrooms of one kind the group holds.
    int count = 1;
    MushroomKind mushroom = MushroomKind::chanterelle;
    HammockSite hammock {};
    // In order of increasing distance when the scan began. Names and
    // positions can coincide, so preserve the actual ids for picking.
    std::vector<std::uint32_t> sites;
  };

  // The unpicked mushrooms within reach of `origin`, a find for each group
  // of one kind standing together (within a few metres of the group's
  // first), the poisonous apart.
  [[nodiscard]] std::vector<ScanFind>
  scan_mushrooms (const MushroomPatch& patch, const position_t& origin);

  [[nodiscard]] std::vector<ScanFind>
  scan_hammocks (std::span<const HammockSite> sites);

  class Scan {
  public:
    void start (const position_t& origin,
                play_time_t now,
                std::vector<ScanFind> finds);

    void refresh (const MushroomPatch& mushrooms);
    // Whether anything of it still shows.
    bool showing (play_time_t now) const;
    // How far the ring has gone.
    meters_t radius (play_time_t now) const;
    // How much a find shows: none until the ring reaches it.
    proportion_t shown (const ScanFind& find, play_time_t now) const;
    // The same pulse for a moving object, even across a map seam.
    proportion_t shown_at (const position_t& at,
                           const plan_extent_t& period,
                           play_time_t now) const;
    // The time since the ring reached it, negative before.
    seconds_t since_found (const ScanFind& find, play_time_t now) const;

    const position_t& origin () const {
      return m_origin;
    }
    const std::vector<ScanFind>& finds () const {
      return m_finds;
    }

  private:
    position_t m_origin = position (Vec3 ());
    play_time_t m_start = play_time (-1e9);
    std::vector<ScanFind> m_finds;
  };

  // The ring on the ground and the lines from each find up to its label,
  // as additive glow in world space.
  void draw_scan_glow (render::DrawList& dl,
                       const Scan& scan,
                       play_time_t now,
                       const position_t& camera,
                       const WorldGround& ground);

  struct FrameCamera;

  struct ScanView {
    const FrameCamera& camera;
    bool vehicles = false;
    bool show_walker = false;
    std::optional<std::pair<points_t, points_t>> pointer;
  };

  struct ScanTag {
    Hud::Callout bounds;
    position_t at;
    Subject item;
    bool named;
  };

  // Lay out nearer finds first. False hides a covered mark. Otherwise
  // the returned bounds also define where this subject can be chosen.
  bool place_scan_tag (ScanTag& tag,
                       points_t width,
                       points_t height,
                       std::span<const ScanTag> nearer,
                       std::span<const HudBox> reserved);

  // The scan as play keeps it: started at the walker's feet with what is
  // there to find, and drawn over the scene while it shows.
  class Scanner {
  public:
    // A ring out from `feet` from `now`, finding the mushrooms and the
    // trees fit for a hammock within reach.
    void start (const position_t& feet,
                play_time_t now,
                const MushroomPatch& mushrooms,
                const mov::TrunkField& trunks,
                const GroundHeight& ground);

    const Scan& current () const {
      return m_scan;
    }

    void glow (render::Renderer&,
               play_time_t,
               const position_t& eye,
               const WorldGround&,
               const MushroomPatch&);
    void captions (render::Renderer&,
                   const Hud&,
                   play_time_t,
                   const ScanView&,
                   const GameSession&,
                   const MushroomPatch&,
                   const RoadSigns&,
                   const plan_extent_t& period);
    void clear_tags () {
      m_tags.clear ();
    }
    const ScanTag* pick (points_t x, points_t y) const;
    const ScanTag* mark (Machine machine) const;

  private:
    Scan m_scan;
    std::vector<ScanTag> m_tags;
    render::DrawList m_dl;
    render::TextList m_text;
    render::CurveList m_curves;
  };
}

#endif
