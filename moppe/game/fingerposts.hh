#ifndef MOPPE_GAME_FINGERPOSTS_HH
#define MOPPE_GAME_FINGERPOSTS_HH

#include <moppe/gfx/math.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/text.hh>
#include <moppe/terrain/domain.hh>
#include <moppe/terrain/roads.hh>
#include <moppe/terrain/route_graph.hh>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace moppe::game {
  struct Directions;
  struct PostedRoute;
  // A fingerpost where ways meet: at each junction of the road network
  // (roads.hh) and where a footpath leaves a road, a post beside the way
  // with an arm along each way, carrying the names of the places that way
  // is the shortest to and how far they are along the network.
  struct Fingerpost {
    // A cut of a real way. Keep only the cut ends and the intervening
    // vertex range. Long stretches can appear on dozens of boards.
    struct Leg {
      std::size_t road;
      plan_position_t from, to;
      std::size_t first, past;
      bool reverse;
      // In stored road order. A reversed leg enters at b instead of a.
      bool fork_at_a = false, fork_at_b = false;
      // Preserved when a board or map pin shortens or reverses this cut.
      std::size_t edge = std::size_t (-1);
    };

    struct Board {
      // Into the list of place names, including route destinations.
      std::size_t place = 0;
      // How far along the network.
      meters_t distance {};
      plan_position_t place_at {};
      std::vector<Leg> legs;
    };

    struct Arm {
      // The way the arm points across the ground from the post.
      plan_direction_t direction = plan_unit_direction (Vec2 (1.0f, 0.0f));
      terrain::Road::Kind kind = terrain::Road::Kind::Road;
      terrain::WayTier tier = terrain::WayTier::Count;
      // The way it points along is no longer used (roads.hh).
      bool abandoned = false;
      // The nearest first, at most two.
      std::vector<Board> boards;
    };

    // Where the post stands, beside the junction and off the tread, and
    // the junction itself; both within one period of the world.
    plan_position_t at {};
    plan_position_t junction {};
    std::vector<Arm> arms;
    // A single marked footpath laid by a building, outside the road graph.
    std::shared_ptr<const Directions> guide;

    // Read down the post, nearest place in each direction first.
    void boards (auto visit) const {
      for (std::size_t rank = 0; rank < 2; ++rank)
        for (const auto& arm : arms)
          if (rank < arm.boards.size ())
            visit (arm, arm.boards[rank]);
    }
  };

  // Survey junctions are shared by the timber, the map and the rider.
  // Keep the cuts, not another copy of the world's polylines. A click
  // can split any edge at a fractional station without editing this graph.
  struct PostGraph {
    struct Edge {
      std::size_t a = 0, b = 0;
      meters_t length {};
      Fingerpost::Leg leg {};
      plan_direction_t a_way = plan_unit_direction (Vec2 (1.f, 0.f));
      plan_direction_t b_way = plan_unit_direction (Vec2 (1.f, 0.f));
      // First board leaving each end, in the signs' place index space.
      std::optional<std::size_t> from_a {}, from_b {};
    };
    std::vector<Edge> edges;
    std::vector<std::vector<std::size_t>> touching;

    // A site adds a last stretch to a journey, never a shortcut for
    // through traffic. The first point is on a public carriageway.
    // The marker can be a short walk beyond the end of the tread.
    struct Driveway {
      std::vector<plan_position_t> points;
      plan_position_t marker;
    };
    std::vector<Driveway> driveways;

    struct Paths {
      // First edge leaving a post, last edge before a destination.
      std::vector<std::size_t> by, previous;
      std::vector<meters_t> metres;
    };
    struct Start {
      std::size_t node;
      meters_t metres;
    };
    Paths paths (std::span<const Start> starts,
                 const terrain::RoadNetwork* driving = nullptr) const;
  };

  // Reads the network as a graph -- cut where a way's end meets another
  // way (the planner lays each new way from or to an old one, so that is
  // where they all meet) and where each place lies on it -- and
  // plans a post at each junction that is not itself one of the places
  // (they have their own landmarks). When `routes` is supplied, named
  // RouteGraph destinations (villages, harbors, passes, waterfalls, beaches,
  // summits, campsites) are also signposted with place indices offset by
  // `network.places.size ()`.
  [[nodiscard]] std::vector<Fingerpost>
  plan_fingerposts (const terrain::RoadNetwork& network,
                    plan_extent_t period,
                    const terrain::RouteGraph* routes = nullptr,
                    PostGraph* graph = nullptr);

  // A board's distance as a Swedish signpost gives it: metres to the
  // nearest ten under a kilometre ("320 m"), and beyond, kilometres as a
  // bare figure with a decimal comma ("2,4").
  [[nodiscard]] std::string fingerpost_distance (meters_t distance);

  // The posts made: weathered square timber with a board for each place
  // an arm leads to, stacked down the post and pointed at the tip, as
  // long as its lettering, after Sweden's vägvisare. Cart roads' boards
  // are an enskild väg's yellow with black letters, footpaths' a hiking
  // trail's brown with white, and those along ways no longer used grey
  // and faded. `font` is the signs' face (Geomini SemiBold). `mesh`,
  // recorded in world space to be drawn as a mesh, is the timber and the
  // boards; `lettering` is what is painted on each face of a board -- the
  // name and distance set in the HUD's face, and a border following the
  // board's edge -- as Slug glyphs placed in world metres, for
  // Renderer::create_world_text. `ground` is the ground's elevation, roads
  // and all, under a point within one period.
  struct FingerpostSigns {
    // Measured with the same face and board lengths as the mesh.
    // These local line segments let a click on a painted tip count.
    struct Board {
      meters_t height;
      plan_displacement_t reach;
    };
    struct Timber {
      static constexpr meters_t top = 3.0f * u::m;
      position_t foot;
      std::vector<Board> arms;
    };
    std::vector<Timber> timber;
    render::DrawList mesh;
    render::TextList lettering;
  };

  [[nodiscard]] FingerpostSigns
  make_fingerposts (render::Renderer& renderer,
                    const render::Font& font,
                    std::span<const Fingerpost> posts,
                    std::span<const std::string> names,
                    const terrain::ElevationField& ground);

  struct FrameCamera;

  std::shared_ptr<const PostedRoute>
  site_path (std::string destination,
             std::span<const plan_position_t> points,
             bool club_trail);

  // A world's posts, planned with it and made the first time they are
  // drawn, when the renderer and the HUD's face are up.
  class RoadSigns {
  public:
    // Plans the posts of a world just activated, to be made anew.
    void plan (const terrain::RoadNetwork& network,
               plan_extent_t period,
               const terrain::RouteGraph* routes = nullptr);

    void add_path (plan_position_t at,
                   std::size_t board,
                   std::string destination,
                   std::span<const plan_position_t> points,
                   bool club_trail = false);
    void add_driveway (plan_position_t post,
                       std::size_t board,
                       std::string destination,
                       std::span<const plan_position_t> drive,
                       std::span<const position_t> walk = {});
    std::shared_ptr<const PostedRoute> path_to (plan_position_t place,
                                                plan_extent_t period) const;

    const PostGraph& graph () const {
      return m_graph;
    }

    std::span<const Fingerpost> posts () const {
      return m_posts;
    }

    std::span<const FingerpostSigns::Timber> timber () const {
      return m_timber;
    }

    // Install before the first step, independently of fonts and visibility.
    void settle_shafts (mov::TrunkField& field,
                        std::uint64_t key,
                        const terrain::ElevationField& ground,
                        std::uint64_t revision);

    // Settle timber, letters and click targets together before either
    // the sun or the camera sees the posts. When supplied, the revision
    // covers every change to ground since plan(). Without one, read the
    // field each time.
    void settle (render::Renderer& r,
                 const render::Font* hud_font,
                 std::span<const std::string> names,
                 const terrain::ElevationField& ground,
                 std::optional<std::uint64_t> height_revision = {});

    void draw (render::Renderer& r, const FrameCamera& camera) const;

    // The timber and boards in the sun's shadow.
    void cast_shadow (render::Renderer& r) const;

  private:
    PostGraph m_graph;
    std::vector<Fingerpost> m_posts;
    std::vector<mov::SolidBox> m_shafts;
    std::uint64_t m_shaft_revision = 0;
    std::vector<FingerpostSigns::Timber> m_timber;
    // Each group owns the boards and the ink of one map square.
    // Indices stay in planner order for the picker and route graph.
    struct Square {
      std::vector<std::size_t> indices;
      render::MeshPtr mesh;
      render::WorldTextPtr lettering;
      meters_t reach {};
    };
    std::vector<Square> m_squares;
    std::optional<std::uint64_t> m_height_revision;
    // The signs letter in the face's heavier cut, which carries further.
    std::unique_ptr<render::Font> m_font;
  };
}

#endif
