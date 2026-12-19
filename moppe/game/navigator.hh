#ifndef MOPPE_GAME_NAVIGATOR_HH
#define MOPPE_GAME_NAVIGATOR_HH

#include <moppe/game/action_wheel.hh>
#include <moppe/game/directions.hh>
#include <moppe/game/map_sheet.hh>
#include <moppe/game/trip_planner.hh>

#include <array>
#include <optional>
#include <string>

namespace moppe::game {
  struct HudWorld;
  struct RoadLead;
  struct RoadRide;

  struct ChartBox {
    points_t left {}, top {}, right {}, bottom {};

    points_t width () const {
      return right - left;
    }
    points_t height () const {
      return bottom - top;
    }
    points_t x () const {
      return .5f * (left + right);
    }
    points_t y () const {
      return .5f * (top + bottom);
    }
    ChartBox inset (points_t d) const {
      return { left + d, top + d, right - d, bottom - d };
    }
    bool contains (points_t x, points_t y) const {
      return right > left && bottom > top && x >= left && x <= right &&
             y >= top && y <= bottom;
    }
  };

  class Navigator {
  public:
    enum class RideState { normal, turning, waiting, searching, blocked };
    enum class Hit {
      outside,
      expand,
      collapse,
      maximize,
      center,
      locate,
      ground,
      depart,
      accept,
      dismiss,
      frame
    };

    // Camera inputs in the player's chart. Changing a board changes the
    // target, never the active route.
    struct Frame {
      points_t width {}, height {};
      plan_position_t here {};
      plan_direction_t ahead = plan_unit_direction (Vec2 (0, -1));
      speed_t speed {};
      seconds_t dt {};
      bool driving = false;
      bool expanded = false;
      bool touch = false;
      bool diagnostics = false;
      Sheet page {};
      int choice = 0;
      const RoadRide* ride = nullptr;
      const RoadLead* lead = nullptr;
      RideState ride_state = RideState::normal;
    };

    struct Pick {
      plan_position_t at;
      std::string name;
      bool remove = false;
    };
    // Capture the world point on press. The rider and the corner map
    // can both be moving while we distinguish a click from a pan.
    std::optional<Pick> pick (const MapSheet&, points_t x, points_t y) const;
    MapSheet::Targets targets;
    RoutePreview draft;
    RoutePreview shown () const {
      return m_presented.lock ();
    }

    void hide ();
    void follow ();
    void locate (plan_position_t pin);
    void scroll (points_t x, points_t y, platform::wheel_travel_t ticks);
    void drag (points_t x, points_t y, points_t dx, points_t dy);

    // Every control is hit against what was actually painted.
    Hit hit (points_t x, points_t y) const;
    bool offers (const Sheet& page, int choice) const;
    const ChartBox& bounds () const {
      return m_bounds;
    }
    const MapViewTransform& view () const {
      return m_view;
    }

    bool frame (const Frame&, plan_extent_t period);
    void relief (const HudWorld&);
    void backdrop (render::DrawList&, const MapSheet&) const;
    void ink (render::CurveList&, const MapSheet&, const Frame&, MapPen&);
    void overlay (render::DrawList&,
                  render::TextList&,
                  const render::Font&,
                  const MapSheet&,
                  const Frame&,
                  std::span<const MapSheet::Mark>);
    void atlas (render::DrawList&,
                render::TextList&,
                const render::Font&,
                const MapViewTransform&,
                plan_position_t here,
                bool searching);

  private:
    void actions (render::DrawList&,
                  render::TextList&,
                  const render::Font&,
                  ChartBox space,
                  plan_position_t here,
                  const PostedRoute* board,
                  bool riding);
    MapViewTransform m_view {};
    MapReliefCache m_relief;
    ChartBox m_bounds {}, m_glass {}, m_maximize {}, m_collapse {}, m_follow {},
      m_choose {}, m_dismiss {}, m_bearing {};
    struct Grab {
      plan_position_t at;
      points_t x, y;
    };
    std::optional<Grab> m_grab;
    std::optional<plan_position_t> m_center;
    meters_t m_span {};
    radians_t m_yaw {};
    proportion_t m_unfold {};
    std::weak_ptr<const Destination> m_presented;
    std::weak_ptr<const ActionSheet> m_page;
    int m_index = -1;
    Directions::Way m_board;
    struct Caption {
      std::string title, detail;
    };
    std::optional<Caption> m_caption;
    bool m_expanded = false, m_atlas = false, m_visible = false;
    void clear_controls ();
  };
}

#endif
