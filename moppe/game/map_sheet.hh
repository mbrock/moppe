#ifndef MOPPE_GAME_MAP_SHEET_HH
#define MOPPE_GAME_MAP_SHEET_HH

#include <moppe/color.hh>
#include <moppe/game/map_vectors.hh>
#include <moppe/game/place_kind.hh>
#include <moppe/game/relief_map.hh>
#include <moppe/gfx/math.hh>
#include <moppe/platform/wheel.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/screen.hh>
#include <moppe/render/text.hh>
#include <moppe/render/texture_mips.hh>
#include <moppe/terrain/torus.hh>

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace moppe::render {
  class Renderer;
}

namespace moppe::game {
  struct PostedRoute;

  // One map at three sizes. The navigator stays in the corner,
  // leaving the road and its controls live. Only the atlas fills
  // the view and owns every pointer gesture.
  class MapSheet {
  public:
    enum class View { Closed, Navigator, Whole, Near };

    // Something to find on the sheet. The first is the walker, whom the
    // near view keeps in the middle.
    struct Mark {
      static constexpr auto wildfire_name = "Forest fire";
      enum class Kind {
        Walker,
        Companion,
        Waypoint,
        Bike,
        Jeep,
        Camp,
        Wildfire,
        Sauna,
        Music,
        Garden,
        Downhill,
        // The road network's places (roads.hh): the trailhead, and the
        // rest drawn with their names.
        Place,
        // A named RouteGraph convivial center (village, harbor, pass,
        // waterfall, beach, campsite, etc.); its symbol is already drawn by
        // map_vectors.cc and this mark provides zoom-tiered labeling & hover.
        RoutePlace,
        // A bus on the loop, and a stop of its (bus.hh), whose name is
        // set only in the near view.
        Bus,
        BusStop,
        Station,
      };
      Kind kind = Kind::Walker;
      terrain::torus_position_t position = terrain::torus_position (Vec3 ());
      // The way it faces, for those drawn as arrows.
      direction_t heading = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
      DisplayColor colour { 0.1f, 0.1f, 0.1f };
      const char* name = "";
      // Which place, for a Place.
      terrain::RoadPlace::Kind place = terrain::RoadPlace::Kind::Trailhead;
      // Optional zoom ceiling (world span) above which a local label
      // hides to keep continental sheets calm; zero means always visible.
      meters_t max_span = 0.0f * u::m;
      // True when an idle parked machine sits inside the trailhead fleet depot;
      // collapsed on Whole view and shown cleanly without a text stack in Near.
      bool at_depot = false;
      // Keep a bearing on the small chart's rim even when off the chart.
      bool keep_bearing = false;
      // Name a passing load on the sheet. The index leads to its
      // source, which stays put when the load changes hands.
      bool in_transit = false;

      // A place on the map rather than a thing, named in the sheet's
      // own lettering.
      bool badge () const {
        return kind == Kind::Wildfire || kind == Kind::Sauna ||
               kind == Kind::Music || kind == Kind::Garden ||
               kind == Kind::Downhill;
      }
      bool named () const {
        return badge () || (kind == Kind::Place && place_kind (place).named);
      }
    };

    static void site_symbol (render::DrawList& dl,
                             Mark::Kind kind,
                             points_t x,
                             points_t y,
                             points_t unit,
                             DisplayColor colour);

    // The label can be much wider than its symbol. Remember the
    // rectangles that survived decluttering, in the coordinates that
    // were actually drawn. Own the names beyond this frame's marks.
    struct Targets {
      using Box = render::ScreenBounds;
      struct Place {
        Box box;
        terrain::torus_plan_position_t at;
        std::string name;
      };
      std::vector<Place> visible;
      void add (const Mark& mark, const Box& box);
      const Place* find (points_t x, points_t y) const;
    };

    struct Search {
      std::string query;
      int choice = 0;

      void append (std::string_view input);
      void backspace ();

      struct Match {
        Mark mark;
        int number;
        int count;
      };
      std::optional<Match> find (std::span<const Mark> marks) const;
    };
    std::optional<Search> search;

    View view () const noexcept {
      return m_view;
    }

    // Only the atlas is a full-screen overlay.
    bool open () const noexcept {
      return m_view == View::Whole || m_view == View::Near;
    }

    bool expanded () const noexcept {
      return m_view == View::Navigator;
    }

    void show (View view) noexcept {
      m_view = view;
      reset_camera ();
    }

    void turn () noexcept {
      show (expanded () ? View::Closed : View::Navigator);
    }

    void reset_camera () noexcept {
      m_custom_span = 0.0f * u::m;
      m_has_custom_center = false;
      m_grab.reset ();
    }

    // Zooms smoothly around screen point `(x, y)` (relative to safe area),
    // keeping the world coordinate beneath the pointer stationary.
    void zoom_at (points_t x,
                  points_t y,
                  points_t width,
                  points_t height,
                  const position_t& reference,
                  platform::wheel_travel_t wheel_delta);

    // The map tilts at close range. Follow the point actually grabbed.
    void drag_at (points_t x,
                  points_t y,
                  points_t dx,
                  points_t dy,
                  points_t width,
                  points_t height,
                  const position_t& reference);

    // Sets a waypoint pin at `at`, or clears it if clicking near the current
    // waypoint.
    void toggle_waypoint (plan_position_t at, meters_t clear_radius);

    // A passive marker (e.g. a phone tracker) has no destination.
    // A click on bare ground is a destination with an empty place name.
    void set_waypoint (plan_position_t at,
                       std::optional<std::string> name = {}) noexcept {
      m_route.reset ();
      m_waypoint = at;
      m_waypoint_name = std::move (name);
    }

    void clear_waypoint () noexcept {
      m_route.reset ();
      m_waypoint.reset ();
      m_waypoint_name.reset ();
    }

    const std::optional<std::string>& waypoint_name () const noexcept {
      return m_waypoint_name;
    }

    void set_route (std::shared_ptr<const PostedRoute> route);

    // Include the player, path and pin in one unwrapped view.
    void show_route (plan_position_t here);
    void show_route (plan_position_t here, const PostedRoute& route);
    void focus (plan_position_t center, meters_t span);

    const std::shared_ptr<const PostedRoute>& route () const noexcept {
      return m_route;
    }

    const std::optional<plan_position_t>& waypoint () const noexcept {
      return m_waypoint;
    }

    // Current viewed center and span in metres (for streaming the local sheet).
    std::pair<plan_position_t, meters_t>
    active_region (plan_position_t subject) const noexcept;

    // Radius of ground needed to cover the inclined square sheet.
    static meters_t atlas_reach (meters_t span);

    const render::Font& names (const render::Font& fallback) const {
      return m_names && m_names->ok () ? *m_names : fallback;
    }

    bool painted () const noexcept {
      return static_cast<bool> (m_texture);
    }

    // The uploaded picture and the ground it covers, for the chart in the
    // HUD's corner (hud.hh).
    const render::Texture* picture () const noexcept {
      return m_texture.get ();
    }

    plan_extent_t period () const noexcept {
      return m_sheet.period;
    }

    terrain::ElevationChange highest_above_sea () const noexcept {
      return m_sheet.highest_above_sea;
    }

    const std::vector<ReliefMap::Summit>& summits () const noexcept {
      return m_sheet.summits;
    }

    // Crisp local high-resolution sheet around the subject for large worlds.
    const render::Texture* local_picture () const noexcept {
      return m_local_texture.get ();
    }

    plan_position_t local_center () const noexcept {
      return m_local_center;
    }

    meters_t local_span () const noexcept {
      return m_local_span;
    }

    // Takes a painted sheet and uploads its picture.
    void set (render::Renderer& renderer, ReliefMap sheet);

    struct LocalPicture {
      ReliefMap sheet;
      render::RgbaMipChain mips;
    };

    // Uploads a crisp local regional sheet centered at `center` covering
    // `span`.
    void set_local (render::Renderer& renderer,
                    LocalPicture picture,
                    plan_position_t center,
                    meters_t span);

    // Stores sheet metadata without uploading a GPU texture (for headless
    // tests of coordinate picking).
    void set_metadata (ReliefMap sheet) {
      m_sheet = std::move (sheet);
    }

    // The world changed: the sheet is of another country.
    void forget ();

    // Maps a screen position (HUD points, y down, relative to the safe area)
    // inside the unfolded map's neatline to the nearest world plan position to
    // `reference`. Returns std::nullopt when closed or outside the neatline.
    std::optional<plan_position_t> pick (points_t x,
                                         points_t y,
                                         points_t width,
                                         points_t height,
                                         const position_t& reference) const;

    // Optional mouse hover target drawn on the unfolded sheet: screen position
    // in HUD points and a short elevation/water/distance readout.
    struct Hover {
      points_t x {};
      points_t y {};
      std::string note;
    };

    void prepare_relief (const map::SurfaceGeometry& surface,
                         const terrain::WaterView& water,
                         meters_t sea,
                         plan_position_t subject);

    // Drape the survey colours over the local height field. Also used
    // by the heading-up navigator and by the directions at a post.
    void draw_ground (render::DrawList& dl, const MapViewTransform& view) const;

    // Stage 1: backdrop, archival paper sheet, and shaded-relief base texture;
    // returns the view transform so GPU analytic Bézier layers can draw cleanly
    // above the relief and below the neatline, symbols, and typography.
    std::optional<MapViewTransform> draw_base (render::DrawList& shapes,
                                               std::span<const Mark> marks,
                                               points_t width,
                                               points_t height) const;

    // Stage 2: graduated surveyor border, grid figures, summit elevations,
    // inline contour figures, marks, labels, footer, scale bar, compass rose,
    // and pointer readout.
    void draw_overlay (render::DrawList& shapes,
                       render::TextList& text,
                       const render::Font* font,
                       std::span<const Mark> marks,
                       std::span<const ContourLabel> contour_labels,
                       const std::string& title,
                       points_t width,
                       points_t height,
                       const std::optional<Hover>& hover = std::nullopt,
                       Targets* targets = nullptr,
                       bool placing = false) const;

    void draw (render::DrawList& shapes,
               render::TextList& text,
               const render::Font* font,
               std::span<const Mark> marks,
               const std::string& title,
               points_t width,
               points_t height,
               const std::optional<Hover>& hover = std::nullopt) const;

  private:
    struct Grab {
      plan_position_t at;
      points_t x, y, side;
    };
    void reposition (points_t x,
                     points_t y,
                     points_t dx,
                     points_t dy,
                     points_t width,
                     points_t height,
                     const position_t& reference,
                     scale_factor_t factor);
    void align_grab ();
    std::optional<Grab> m_grab;
    View m_view = View::Closed;
    ReliefMap m_sheet;
    MapReliefCache m_relief;
    std::unique_ptr<render::Font> m_names;
    render::TexturePtr m_texture;
    render::TexturePtr m_local_texture;
    plan_position_t m_local_center = plan_position (0.0f, 0.0f);
    meters_t m_local_span = 0.0f * u::m;
    // Custom interactive zoom/pan state (active when m_custom_span > 0).
    meters_t m_custom_span = 0.0f * u::m;
    plan_position_t m_custom_center = plan_position (0.0f, 0.0f);
    bool m_has_custom_center = false;
    std::optional<plan_position_t> m_waypoint;
    std::optional<std::string> m_waypoint_name;
    std::shared_ptr<const PostedRoute> m_route;
  };
}

#endif
