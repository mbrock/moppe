#ifndef MOPPE_GAME_LIFT_BRIDGE_HH
#define MOPPE_GAME_LIFT_BRIDGE_HH

#include <moppe/game/bus.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/render/renderer.hh>
#include <moppe/shared/outfit.hh>

#include <array>
#include <optional>

namespace moppe::game {
  struct WorldGround;
  struct AvatarCustomization;

  class LiftBridge {
  public:
    void plan (const WorldGround&, const BusLine& rail);
    void sync (GameSession&, plan_extent_t period, seconds_t dt) const;
    void rebuild (render::Renderer&);
    void draw (render::Renderer&,
               const BusLine& rail,
               play_time_t now,
               const position_t& camera) const;
    bool active () const {
      return m_run > meters_t::zero ();
    }
    meters_t centre () const {
      return m_centre;
    }
    meters_t half_span () const {
      return 16.0f * u::m;
    }
    position_t viewpoint () const {
      return m_eye;
    }
    play_time_t passage () const {
      return m_passage;
    }
    const BusLine& ferry () const {
      return m_line;
    }
    // The ferry as drawn at `now` in the copy of the world nearest
    // `camera`, riding the swell, while it is near enough to be seen.
    std::optional<BoatPose>
    boat (const BusLine& rail, play_time_t now, const position_t& camera) const;
    // Her company, recorded into `dl`: the skipper at the wheel, two
    // locals on the benches, and the player when riding (`rider`), on
    // the bench facing `rider_facing` (GameLogicState::m_seat_heading).
    void draw_company (render::DrawList& dl,
                       const BusLine& rail,
                       play_time_t now,
                       const position_t& camera,
                       std::optional<Outfit> rider,
                       direction_t rider_facing,
                       const AvatarCustomization* avatar,
                       bool headless) const;

  private:
    meters_t rise (play_time_t now) const;
    // The ferry's masthead over the still water.
    meters_t mast_top () const;

    BusLine m_line;
    meters_t m_centre {}, m_run {}, m_clearance {};
    position_t m_eye {};
    std::array<position_t, 9> m_track {};
    std::array<meters_t, 2> m_foundations {};
    direction_t m_course = unit_direction (Vec3 (1, 0, 0));
    play_time_t m_passage {};
    duration_t m_interval {};
    render::MeshPtr m_towers, m_deck, m_weights;
    // The ferry's model near by, and her silhouette from afar.
    render::MeshPtr m_hull, m_glass, m_mast, m_masthead, m_far;
  };
}

#endif
