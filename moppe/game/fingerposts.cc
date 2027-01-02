#include <moppe/game/directions.hh>
#include <moppe/game/fingerpost_model.hh>
#include <moppe/game/fingerposts.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/shared/tiled_texture.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/spatial/search.hh>
#include <moppe/terrain/torus.hh>

#include <moppe/render/renderer.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <numbers>
#include <numeric>
#include <ranges>
#include <string_view>
#include <utility>

namespace moppe::game {
  namespace {
    constexpr meters_t k_infinite =
      std::numeric_limits<float>::infinity () * u::m;
    // The small-world planner smooths each alignment independently.
    // Its lattice junctions can be tens of metres apart. The route
    // graph fits all approaches together, within rounding at the seam.
    constexpr meters_t k_join = 40.0f * u::m;
    constexpr meters_t k_node = 10.0f * u::m;
    constexpr meters_t k_survey = 0.25f * u::m;
    // How near a place must lie to a way to stand on it.
    constexpr meters_t k_place = 25.0f * u::m;
    // No post nearer a place than this: the place is its own landmark.
    constexpr meters_t k_clear_of_place = 60.0f * u::m;
    // Nor nearer another post.
    constexpr meters_t k_clear_of_post = 30.0f * u::m;

    // Into the world's one copy, lane by lane (not torus.hh's wrap, which
    // also sends a point that rounds up to the period back to zero).
    plan_position_t post_wrap (const plan_position_t& at,
                               const plan_extent_t& period) {
      const meters_t px = x_of (at);
      const meters_t pz = z_of (at);
      const meters_t nx = x_of (period);
      const meters_t nz = z_of (period);
      return plan_position (
        px - nx * std::floor ((px / nx).numerical_value_in (one)),
        pz - nz * std::floor ((pz / nz).numerical_value_in (one)));
    }

    // How far a plan step reaches, as std::hypot measures it (which
    // rounds otherwise than cr::hypot).
    meters_t reach_of (const plan_displacement_t& step) {
      return std::hypot (meters_value (x_of (step)),
                         meters_value (z_of (step))) *
             u::m;
    }

    struct PostLine {
      std::vector<plan_position_t> points;
      // How far along from the first point.
      std::vector<meters_t> along;
      plan_position_t centre {};
      meters_t half_x {}, half_z {};
    };

    struct PostCut {
      std::size_t road = 0;
      // A fractional point index.
      float at = 0.0f;
      plan_position_t point {};
    };

    using PostEdge = PostGraph::Edge;
  }

  PostGraph::Paths
  PostGraph::paths (std::span<const Start> starts,
                    const terrain::RoadNetwork* driving) const {
    const auto nodes = touching.size ();
    Paths paths;
    const auto unset = edges.size ();
    paths.by.resize (nodes, unset);
    paths.previous.resize (nodes, unset);
    paths.metres.resize (nodes, k_infinite);
    using Entry = std::pair<meters_t, std::size_t>;
    spatial::MinHeap<Entry> open;
    for (const auto& [node, cost] : starts) {
      if (cost < paths.metres[node]) {
        paths.metres[node] = cost;
        open.push ({ cost, node });
      }
    }
    while (!open.empty ()) {
      const auto [reached, node] = open.pop ();
      if (reached > paths.metres[node])
        continue;
      for (const auto e : touching[node]) {
        const auto& edge = edges[e];
        if (driving && !road_for_driving (driving->roads[edge.leg.road]))
          continue;
        const auto next = edge.a == node ? edge.b : edge.a;
        const auto further = reached + edge.length;
        if (further < paths.metres[next]) {
          paths.metres[next] = further;
          paths.by[next] = paths.by[node] == unset ? e : paths.by[node];
          paths.previous[next] = e;
          open.push ({ further, next });
        }
      }
    }
    return paths;
  }

  std::vector<Fingerpost> plan_fingerposts (const terrain::RoadNetwork& network,
                                            plan_extent_t period,
                                            const terrain::RouteGraph* routes,
                                            PostGraph* keep) {
    const auto distance = [&] (const plan_position_t& a,
                               const plan_position_t& b) {
      return reach_of (terrain::torus_offset (b, a, period));
    };

    // Every way as a line within one period, read point by point.
    std::vector<PostLine> lines (network.roads.size ());
    for (std::size_t r = 0; r < network.roads.size (); ++r) {
      PostLine& line = lines[r];
      meters_t along = meters_t::zero ();
      for (std::size_t i = 0; i < network.roads[r].points.size (); ++i) {
        const plan_position_t& p = network.roads[r].points[i];
        if (i > 0)
          along += reach_of (p - network.roads[r].points[i - 1]);
        line.points.push_back (post_wrap (p, period));
        line.along.push_back (along);
      }
      if (line.points.size () < 2)
        continue;
      // Either query needs only the nearest cut within k_join. Bound
      // the line in the middle vertex's chart, lifting the far end of
      // each segment *from its start* so a seam never hides its interior.
      line.centre = line.points[line.points.size () / 2];
      for (std::size_t i = 1; i < line.points.size (); ++i) {
        const auto p = line.points[i - 1];
        const auto a = terrain::torus_offset (line.centre, p, period);
        const auto b = a + terrain::torus_offset (p, line.points[i], period);
        line.half_x =
          std::max ({ line.half_x, abs (x_of (a)), abs (x_of (b)) });
        line.half_z =
          std::max ({ line.half_z, abs (z_of (a)), abs (z_of (b)) });
      }
      // Allow for rounding when translating between charts.
      constexpr auto padding = std::max (k_join, k_place) + 1.f * u::m;
      line.half_x += padding;
      line.half_z += padding;
    }
    const auto point_at = [&] (const PostLine& line, float at) {
      at = std::max (0.0f, at);
      const std::size_t i =
        std::min (static_cast<std::size_t> (at), line.points.size () - 2);
      const proportion_t t = (at - static_cast<float> (i)) * proportion[one];
      const plan_displacement_t d =
        terrain::torus_offset (line.points[i], line.points[i + 1], period);
      return post_wrap (line.points[i] + d * t.numerical_value_in (one),
                        period);
    };
    const auto metres_at = [&] (const PostLine& line, float at) {
      at = std::max (0.0f, at);
      const std::size_t i =
        std::min (static_cast<std::size_t> (at), line.points.size () - 2);
      const proportion_t t = (at - static_cast<float> (i)) * proportion[one];
      return line.along[i] +
             t.numerical_value_in (one) * (line.along[i + 1] - line.along[i]);
    };
    // The nearest point on a nearby line and its offset. Distant
    // lines can return infinity. Keep the exact test and tie order.
    const auto nearest = [&] (const PostLine& line, const plan_position_t& at) {
      std::pair<float, meters_t> best { 0.0f, k_infinite };
      const auto d = terrain::torus_offset (line.centre, at, period);
      if (abs (x_of (d)) > line.half_x || abs (z_of (d)) > line.half_z)
        return best;
      for (std::size_t i = 0; i + 1 < line.points.size (); ++i) {
        const plan_displacement_t a =
          terrain::torus_offset (line.points[i], at, period);
        const plan_displacement_t s =
          terrain::torus_offset (line.points[i], line.points[i + 1], period);
        const square_meters_t len2 = dot (s, s);
        const proportion_t t = len2 > 0.0f * u::m * u::m
                                 ? std::clamp (proportion_t (dot (a, s) / len2),
                                               0.0f * proportion[one],
                                               1.0f * proportion[one])
                                 : 0.0f * proportion[one];
        const meters_t off = reach_of (a - s * t.numerical_value_in (one));
        if (off < best.second)
          best = { static_cast<float> (i) + t.numerical_value_in (one), off };
      }
      return best;
    };

    // Where the ways are cut: at their ends, where another's end meets
    // them, and where a place stands on them.
    std::vector<PostCut> cuts;
    const auto cut = [&] (std::size_t road, float at) {
      cuts.push_back ({ road, at, point_at (lines[road], at) });
      return cuts.size () - 1;
    };
    std::vector<std::array<std::size_t, 2>> ends (lines.size ());
    for (std::size_t r = 0; r < lines.size (); ++r) {
      if (lines[r].points.size () < 2)
        continue;
      ends[r][0] = cut (r, 0.0f);
      ends[r][1] = cut (r, static_cast<float> (lines[r].points.size () - 1));
    }
    // Never invent a shortcut between neighbouring surveyed roads,
    // or an exit from the middle of a bridge onto a path below it.
    const bool surveyed = routes && !routes->ways.empty ();
    const auto join_reach = surveyed ? k_survey : k_join;
    const auto same_point = surveyed ? k_survey : k_node;
    const auto deck = [&] (std::size_t road, float at) {
      return std::ranges::any_of (network.roads[road].bridges,
                                  [at] (const terrain::RoadBridge& span) {
                                    return at > span.first && at < span.last;
                                  });
    };
    std::vector<std::pair<std::size_t, std::size_t>> joins;
    for (std::size_t r = 0; r < lines.size (); ++r) {
      if (lines[r].points.size () < 2)
        continue;
      for (const bool back : { false, true }) {
        const plan_position_t end =
          back ? lines[r].points.back () : lines[r].points.front ();
        for (std::size_t s = 0; s < lines.size (); ++s) {
          if (s == r || lines[s].points.size () < 2)
            continue;
          const auto [at, off] = nearest (lines[s], end);
          if (off < join_reach && !deck (s, at))
            joins.emplace_back (cut (s, at), ends[r][back ? 1 : 0]);
        }
      }
    }
    struct SignTarget {
      plan_position_t at {};
      std::size_t name_index = 0;
    };
    std::vector<SignTarget> targets;
    targets.reserve (network.places.size () +
                     (routes ? routes->places.size () : 0));
    for (std::size_t p = 0; p < network.places.size (); ++p)
      targets.push_back ({ post_wrap (network.places[p].at, period), p });
    if (routes) {
      for (std::size_t rp = 0; rp < routes->places.size (); ++rp) {
        const terrain::RoutePlace& place = routes->places[rp];
        using PK = terrain::PlaceKind;
        if (place.kind != PK::Village && place.kind != PK::Crossroads &&
            place.kind != PK::Harbor && place.kind != PK::Beach &&
            place.kind != PK::Waterfall && place.kind != PK::Pass &&
            place.kind != PK::Summit && place.kind != PK::Campsite)
          continue;
        const plan_position_t wrapped = post_wrap (place.at, period);
        bool duplicate = false;
        for (std::size_t p = 0; p < network.places.size (); ++p) {
          if (distance (wrapped, targets[p].at) <= 45.0f * u::m) {
            duplicate = true;
            break;
          }
        }
        if (!duplicate)
          targets.push_back ({ wrapped, network.places.size () + rp });
      }
    }

    std::vector<std::size_t> place_cut (targets.size (),
                                        static_cast<std::size_t> (-1));
    for (std::size_t p = 0; p < targets.size (); ++p) {
      const plan_position_t place = targets[p].at;
      std::size_t best_road = 0;
      std::pair<float, meters_t> best { 0.0f, k_infinite };
      for (std::size_t r = 0; r < lines.size (); ++r) {
        if (lines[r].points.size () < 2)
          continue;
        const auto found = nearest (lines[r], place);
        if (found.second < best.second) {
          best = found;
          best_road = r;
        }
      }
      if (best.second < k_place)
        place_cut[p] = cut (best_road, best.first);
    }

    // Cuts close together are one node.
    std::vector<std::size_t> parent (cuts.size ());
    std::iota (parent.begin (), parent.end (), std::size_t { 0 });
    const std::function<std::size_t (std::size_t)> root = [&] (std::size_t i) {
      return parent[i] == i ? i : parent[i] = root (parent[i]);
    };
    for (std::size_t i = 0; i < cuts.size (); ++i)
      for (std::size_t j = i + 1; j < cuts.size (); ++j)
        if (distance (cuts[i].point, cuts[j].point) < same_point &&
            (cuts[i].road == cuts[j].road ||
             (!deck (cuts[i].road, cuts[i].at) &&
              !deck (cuts[j].road, cuts[j].at))))
          parent[root (j)] = root (i);
    for (const auto& [join, end] : joins)
      parent[root (end)] = root (join);
    std::vector<std::size_t> node_of (cuts.size ());
    std::vector<std::size_t> node_cut;
    {
      std::vector<std::size_t> numbered (cuts.size (),
                                         static_cast<std::size_t> (-1));
      for (std::size_t i = 0; i < cuts.size (); ++i) {
        const std::size_t r = root (i);
        if (numbered[r] == static_cast<std::size_t> (-1)) {
          numbered[r] = node_cut.size ();
          node_cut.push_back (i);
        }
        node_of[i] = numbered[r];
        // The node stands on the way that runs through it, if one does,
        // rather than at the end of one that meets it.
        const PostCut& c = cuts[i];
        if (c.at > 0.0f &&
            c.at < static_cast<float> (lines[c.road].points.size () - 1))
          node_cut[numbered[r]] = i;
      }
    }
    const std::size_t nodes = node_cut.size ();

    // The stretches of way between consecutive cuts.
    PostGraph graph;
    auto& edges = graph.edges;
    // A closed road with just one cut is still rideable. It cannot
    // direct a traveller away from its own junction on a sign.
    std::vector<PostEdge> loops;
    for (std::size_t r = 0; r < lines.size (); ++r) {
      std::vector<std::pair<float, std::size_t>> along;
      for (std::size_t i = 0; i < cuts.size (); ++i)
        if (cuts[i].road == r)
          along.emplace_back (cuts[i].at, node_of[i]);
      std::ranges::sort (along);
      const PostLine& line = lines[r];
      for (std::size_t k = 0; k + 1 < along.size (); ++k) {
        const auto [from, a] = along[k];
        const auto [to, b] = along[k + 1];
        PostEdge edge { a,
                        b,
                        metres_at (line, to) - metres_at (line, from),
                        { r,
                          point_at (line, from),
                          point_at (line, to),
                          std::size_t (from) + 1,
                          std::size_t (std::ceil (to)),
                          false } };
        if (a == b) {
          if (keep && edge.length > .25f * u::m)
            loops.push_back (edge);
          continue;
        }
        // The way's heading some fifteen metres in from each end.
        const auto heading = [&] (float start, float sign) {
          const meters_t s = metres_at (line, start);
          const meters_t reach = std::min (15.0f * u::m, 0.5f * edge.length);
          float at = start;
          while (sign > 0.0f ? at < to : at > from) {
            if (abs (metres_at (line, at) - s) >= reach)
              break;
            at += 0.25f * sign;
          }
          at = std::clamp (at, from, to);
          const plan_displacement_t d = terrain::torus_offset (
            point_at (line, start), point_at (line, at), period);
          const meters_t n = reach_of (d);
          return plan_unit_direction (
            n > 1e-4f * u::m ? Vec2 ((x_of (d) / n).numerical_value_in (one),
                                     (z_of (d) / n).numerical_value_in (one))
                             : Vec2 (1.0f, 0.0f));
        };
        edge.a_way = heading (from, 1.0f);
        edge.b_way = heading (to, -1.0f);
        edges.push_back (edge);
      }
    }
    graph.touching.resize (nodes);
    auto& touching = graph.touching;
    for (std::size_t e = 0; e < edges.size (); ++e) {
      touching[edges[e].a].push_back (e);
      touching[edges[e].b].push_back (e);
    }

    // Only a choice between drivable exits merits a driving instruction.
    // Count both ends of a closed road, even at its only junction.
    std::vector<unsigned> arms (nodes);
    const auto count_arms = [&] (const PostEdge& edge) {
      if (road_for_driving (network.roads[edge.leg.road])) {
        ++arms[edge.a];
        ++arms[edge.b];
      }
    };
    std::ranges::for_each (edges, count_arms);
    std::ranges::for_each (loops, count_arms);
    const auto mark_forks = [&] (PostEdge& edge) {
      edge.leg.fork_at_a = arms[edge.a] >= 3;
      edge.leg.fork_at_b = arms[edge.b] >= 3;
    };
    std::ranges::for_each (edges, mark_forks);
    std::ranges::for_each (loops, mark_forks);
    for (std::size_t e = 0; e < edges.size (); ++e)
      edges[e].leg.edge = e;

    std::vector<std::size_t> place_node (targets.size (),
                                         static_cast<std::size_t> (-1));
    for (std::size_t p = 0; p < targets.size (); ++p)
      if (place_cut[p] != static_cast<std::size_t> (-1))
        place_node[p] = node_of[place_cut[p]];

    std::vector<Fingerpost> posts;
    for (std::size_t n = 0; n < nodes; ++n) {
      const std::vector<std::size_t>& ways = touching[n];
      if (ways.size () < 2)
        continue;
      bool mixed = false;
      for (const std::size_t e : ways)
        mixed = mixed || network.roads[edges[e].leg.road].kind !=
                           network.roads[edges[ways.front ()].leg.road].kind;
      if (ways.size () < 3 && !mixed)
        continue;
      const PostCut& here = cuts[node_cut[n]];
      bool clear = true;
      for (const terrain::RoadPlace& place : network.places)
        clear = clear && distance (here.point, post_wrap (place.at, period)) >=
                           k_clear_of_place;
      for (const Fingerpost& post : posts)
        clear =
          clear && distance (here.point, post.junction) >= k_clear_of_post;
      // A nearby post or settlement can keep timber out of a fork.
      // Still read the same shortest-way names for the navigator.
      if (!clear && (!keep || arms[n] < 3))
        continue;

      // The shortest ways out from here, and which arm each leaves by.
      const std::array start { PostGraph::Start { n, {} } };
      const auto [by, previous, metres] = graph.paths (start);

      Fingerpost post;
      post.junction = here.point;
      for (const std::size_t e : ways) {
        Fingerpost::Arm arm;
        const PostEdge& edge = edges[e];
        arm.direction = edge.a == n ? edge.a_way : edge.b_way;
        const auto& road = network.roads[edge.leg.road];
        arm.kind = road.kind;
        arm.tier = road.tier;
        arm.abandoned = road.abandoned > age_t::zero ();
        for (std::size_t p = 0; p < targets.size (); ++p)
          if (place_node[p] != static_cast<std::size_t> (-1) &&
              by[place_node[p]] == e && metres[place_node[p]] >= 80.0f * u::m)
            arm.boards.push_back (
              { p, metres[place_node[p]], targets[p].at, {} });
        if (arm.boards.empty ())
          continue;
        std::ranges::sort (arm.boards, {}, &Fingerpost::Board::distance);
        (edge.a == n ? edges[e].from_a : edges[e].from_b) =
          targets[arm.boards.front ().place].name_index;
        if (!clear)
          continue;
        if (arm.boards.size () > 2)
          arm.boards.resize (2);
        for (auto& board : arm.boards) {
          auto node = place_node[board.place];
          board.place = targets[board.place].name_index;
          while (node != n) {
            const auto& step = edges[previous[node]];
            auto& leg = board.legs.emplace_back (step.leg);
            leg.reverse = node == step.a;
            if (leg.reverse)
              std::swap (leg.from, leg.to);
            node = leg.reverse ? step.b : step.a;
          }
          std::ranges::reverse (board.legs);
        }
        post.arms.push_back (std::move (arm));
      }
      if (post.arms.size () < 2)
        continue;

      // The post stands in the widest gap between the ways, off the tread.
      std::vector<radians_t> angles;
      for (const std::size_t e : ways) {
        const PostEdge& edge = edges[e];
        const plan_direction_t way = edge.a == n ? edge.a_way : edge.b_way;
        angles.push_back (
          std::atan2 (plan_value (way).z (), plan_value (way).x ()) * u::rad);
      }
      std::ranges::sort (angles);
      radians_t widest = -1.0f * u::rad, middle = radians_t::zero ();
      for (std::size_t i = 0; i < angles.size (); ++i) {
        const radians_t a = angles[i];
        const radians_t b =
          i + 1 < angles.size ()
            ? angles[i + 1]
            : angles.front () + 2.0f * std::numbers::pi_v<float> * u::rad;
        if (b - a > widest) {
          widest = b - a;
          middle = 0.5f * (a + b);
        }
      }
      // Clear of a cart road's carriageway and shoulder, and of its
      // batter, unless the gap is narrow and the way beside it close.
      const meters_t off =
        6.5f * u::m / std::max (0.6f, std::sin (0.5f * radians_value (widest)));
      const plan_direction_t out = plan_unit_direction (Vec2 (
        std::cos (radians_value (middle)), std::sin (radians_value (middle))));
      post.at = post_wrap (
        here.point + along (out, std::min (off, 11.0f * u::m)), period);
      posts.push_back (std::move (post));
    }
    if (keep) {
      for (const auto& loop : loops) {
        touching[loop.a].push_back (edges.size ());
        edges.push_back (loop);
        edges.back ().leg.edge = edges.size () - 1;
      }
      *keep = std::move (graph);
    }
    return posts;
  }

  namespace {
    // The boards, in metres, after Sweden's vägvisare (Transportstyrelsen's
    // F5): an arrow, its tip a right-angled chevron, with a border inset
    // along its edge and letters whose capitals stand about half its
    // height. Each is as long as its lettering wants.
    constexpr meters_t k_board_height = 0.34f * u::m;
    constexpr meters_t k_board_tip = k_board_height / 2;
    constexpr meters_t k_board_thickness = 0.045f * u::m;
    constexpr meters_t k_board_step = k_board_height + 0.05f * u::m;
    constexpr meters_t k_post_half = 0.085f * u::m;
    constexpr meters_t k_post_top = FingerpostSigns::Timber::top;
    constexpr meters_t k_buried = 0.3f * u::m;

    direction_t timber_axis (const Fingerpost& post) {
      return post.arms.empty () ? unit_direction (Vec3 (1, 0, 0))
                                : unit_direction (lift (
                                    plan_value (post.arms.front ().direction)));
    }
    constexpr int k_most_boards = 6;
    // The lettering's em, the room it keeps from either end (the back of
    // the board reads the other way along it, so both ends are a tip's
    // and a margin's), and between the name and the distance.
    constexpr meters_t k_letter_em = 0.24f * u::m;
    constexpr meters_t k_margin = 0.04f * u::m;
    constexpr meters_t k_gap = 0.09f * u::m;
    constexpr meters_t k_shortest_board = 0.8f * u::m;
    constexpr meters_t k_longest_board = 2.7f * u::m;
    // The paint stands this far proud of the face, so that it is never
    // behind it.
    constexpr meters_t k_paint_m = 0.002f * u::m;
    // The painted border's band, in from the board's edge.
    constexpr meters_t k_border_outer_m = 0.011f * u::m;
    constexpr meters_t k_border_inner_m = 0.019f * u::m;
    // Keep the chamfer outside the painted border on both faces.
    constexpr meters_t k_chamfer = .008f * u::m;

    struct BoardPaint {
      DisplayColor board, letters, edge;
    };

    // Swedish vägvisare colours by tier: blue with white letters for paved
    // Highways, yellow with black for CountryRoads (enskild väg), warm birch
    // cream for ForestTracks, brown with white for hiking Trails/FaintPaths,
    // and weathered grey along abandoned ways.
    BoardPaint board_paint (const Fingerpost::Arm& arm) {
      // Extra white on dark boards compensates for strokes narrower than
      // a scene pixel. Keep the paint lit and fogged, even at night.
      constexpr DisplayColor white { 1.48f, 1.46f, 1.40f };
      if (arm.abandoned)
        return { { 0.74f, 0.72f, 0.67f },
                 { 0.12f, 0.11f, 0.09f },
                 { 0.42f, 0.40f, 0.37f } };
      if (arm.tier == terrain::WayTier::Highway)
        return { { 0.07f, 0.28f, 0.58f }, white, { 0.05f, 0.20f, 0.42f } };
      if (arm.tier == terrain::WayTier::ForestTrack)
        return { { 0.85f, 0.80f, 0.68f },
                 { 0.16f, 0.14f, 0.10f },
                 { 0.54f, 0.50f, 0.41f } };
      if (arm.kind == terrain::Road::Kind::Footpath ||
          arm.tier == terrain::WayTier::Trail ||
          arm.tier == terrain::WayTier::FaintPath)
        return { { 0.36f, 0.20f, 0.10f }, white, { 0.26f, 0.15f, 0.08f } };
      return { { 0.98f, 0.78f, 0.06f },
               { 0.04f, 0.04f, 0.04f },
               { 0.12f, 0.12f, 0.12f } };
    }

    render::TextStyle letter_style (const DisplayColor& ink) {
      render::TextStyle style;
      style.size = meters_value (k_letter_em);
      style.red = ink.red;
      style.green = ink.green;
      style.blue = ink.blue;
      return style;
    }

    // How long a board must be to carry its name and distance, to a
    // twentieth of a metre, so that boards share their borders' shapes.
    meters_t board_length (const render::Font& font,
                           std::string_view name,
                           std::string_view distance) {
      const render::TextStyle style = letter_style ({});
      const meters_t wanted = 2.0f * (k_board_tip + k_margin) +
                              font.measure (name, style) * u::m + k_gap +
                              font.measure (distance, style) * u::m;
      return std::clamp (std::ceil (meters_value (wanted) * 20.0f) / 20.0f *
                           u::m,
                         k_shortest_board,
                         k_longest_board);
    }

    // One face's lettering in its own plane, in millimetres along the
    // board from the end its reader starts at and down from its top (in
    // millimetres because Font::draw sets a line's start on a whole
    // pixel, here a fraction of one): the name, and the distance flush
    // right, shrunk only should a board at its longest still be short of
    // room.
    void letter_board (render::TextList& text,
                       const render::Font& font,
                       std::string_view name,
                       std::string_view distance,
                       const DisplayColor& ink,
                       meters_t length) {
      render::TextStyle style = letter_style (ink);
      style.size *= 1000.0f;
      const meters_t pad = k_board_tip + k_margin;
      const meters_t room = length - 2.0f * pad;
      const meters_t wanted = font.measure (name, style) * 0.001f * u::m +
                              k_gap +
                              font.measure (distance, style) * 0.001f * u::m;
      if (wanted > room)
        style.size *= (room / wanted).numerical_value_in (one);
      const meters_t baseline =
        0.5f * (k_board_height + font.cap_height (style.size) * 0.001f * u::m);
      font.draw (text,
                 pad.numerical_value_in (si::milli<si::metre>),
                 baseline.numerical_value_in (si::milli<si::metre>),
                 name,
                 style);
      font.draw (text,
                 (length - pad).numerical_value_in (si::milli<si::metre>),
                 baseline.numerical_value_in (si::milli<si::metre>),
                 distance,
                 style,
                 render::TextAlign::Right);
    }

    // A board's edge, counterclockwise from the bottom corner at the
    // post, in metres out along the arm and up from its middle line.
    std::array<render::OutlinePoint, 5> board_edge (meters_t length) {
      const meters_t h = 0.5f * k_board_height;
      const meters_t shoulder = length - k_board_tip;
      return { {
        { 0.0f, -meters_value (h) },
        { meters_value (shoulder), -meters_value (h) },
        { meters_value (length), 0.0f },
        { meters_value (shoulder), meters_value (h) },
        { 0.0f, meters_value (h) },
      } };
    }

    // The board's outline moved in by `inset`.
    std::array<render::OutlinePoint, 5> inset_edge (meters_t length,
                                                    meters_t inset) {
      const std::array<render::OutlinePoint, 5> edge = board_edge (length);
      struct InsetLine {
        meters_t px, py;
        proportion_t dx, dy;
      };
      // Each side moved inward, to its left, and its ends where it meets
      // its neighbours.
      const auto side = [&] (int k) -> InsetLine {
        const render::OutlinePoint a = edge[k], b = edge[(k + 1) % 5];
        const meters_t ax = a.x * u::m, ay = a.y * u::m;
        const meters_t dx_m = (b.x - a.x) * u::m;
        const meters_t dy_m = (b.y - a.y) * u::m;
        const meters_t span = libm::hypot (dx_m, dy_m);
        const proportion_t dx =
          (dx_m / span).numerical_value_in (one) * proportion[one];
        const proportion_t dy =
          (dy_m / span).numerical_value_in (one) * proportion[one];
        return { ax - inset * dy.numerical_value_in (one),
                 ay + inset * dx.numerical_value_in (one),
                 dx,
                 dy };
      };
      std::array<render::OutlinePoint, 5> corner;
      for (int k = 0; k < 5; ++k) {
        const InsetLine a = side ((k + 4) % 5);
        const InsetLine b = side (k);
        const meters_t t =
          ((b.px - a.px) * b.dy.numerical_value_in (one) -
           (b.py - a.py) * b.dx.numerical_value_in (one)) /
          (a.dx.numerical_value_in (one) * b.dy.numerical_value_in (one) -
           a.dy.numerical_value_in (one) * b.dx.numerical_value_in (one));
        corner[k] = {
          meters_value (a.px + t * a.dx.numerical_value_in (one)),
          meters_value (a.py + t * a.dy.numerical_value_in (one)),
        };
      }
      return corner;
    }

    render::OutlineContour board_outline (meters_t length, meters_t inset) {
      const auto corner = inset_edge (length, inset);
      render::OutlineContour contour;
      for (int k = 0; k < 5; ++k)
        contour.push_back (
          render::outline_line (corner[k], corner[(k + 1) % 5]));
      return contour;
    }

    // The painted border, a band round the board's edge, as one Slug
    // shape: the outline in, with a hole a little further in.
    render::SlugGlyph board_border (render::SlugAtlasBuilder& builder,
                                    meters_t length) {
      render::OutlineContour hole;
      for (const render::OutlineCurve& c :
           board_outline (length, k_border_inner_m) | std::views::reverse)
        hole.push_back (render::outline_line (c.p3, c.p1));
      const render::OutlineContour contours[] = {
        board_outline (length, k_border_outer_m), hole
      };
      return builder.add (contours);
    }

    using spatial::moved;

    void post_quad (render::DrawList& dl,
                    const position_t& a,
                    const position_t& b,
                    const position_t& c,
                    const position_t& d) {
      for (const auto& p : { a, b, c, a, c, d })
        dl.vertex (position_value (p));
    }
  }

  static FingerpostSigns
  bake_fingerposts (render::Renderer& renderer,
                    const render::Font& font,
                    const auto& posts,
                    std::span<const std::string> names,
                    const terrain::ElevationField& ground) {
    FingerpostSigns signs;
    // The boards, one to each place an arm leads to, topmost first.
    struct Placed {
      int row;
      std::string_view name;
      std::string distance;
      BoardPaint paintwork;
      meters_t length = 0.0f * u::m;
      position_t middle {};
      direction_t along_dir = unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
      direction_t face = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
      std::array<displacement_t, 2> paint {};
    };
    std::vector<Placed> placed;
    signs.timber.reserve (posts.size ());
    placed.reserve (posts.size () * k_most_boards);
    const direction_t up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
    for (const Fingerpost& post : posts) {
      int row = 0;
      const position_t foot = terrain::at_elevation (post.at, ground (post.at));
      auto& timber = signs.timber.emplace_back (foot);
      post.boards ([&] (const auto& arm, const auto& board) {
        if (row >= k_most_boards || board.place >= names.size ())
          return;
        Placed p { row++,
                   names[board.place],
                   fingerpost_distance (board.distance),
                   board_paint (arm) };
        if (const auto path = post.guide ? post.guide->path () : nullptr;
            path && path->club_trail)
          p.paintwork = { { 1.f, .29f, .035f },
                          { .06f, .045f, .02f },
                          { .6f, .13f, .01f } };
        p.length = board_length (font, p.name, p.distance);
        p.along_dir = unit_direction (lift (plan_value (arm.direction)));
        // To the left of the way the arm points: the face whose reader
        // sees the tip on the right.
        p.face = unit_direction (Vec3 (-direction_value (p.along_dir)[2],
                                       0.0f,
                                       direction_value (p.along_dir)[0]));
        const auto height =
          k_post_top - .30f * u::m - k_board_step * static_cast<float> (p.row);
        p.middle = moved (foot, along (up, height));
        timber.arms.push_back (
          { height, along (arm.direction, k_post_half + p.length) });
        placed.push_back (std::move (p));
      });
    }
    if (placed.empty ())
      return signs;

    render::DrawList& dl = signs.mesh;
    dl.state (render::DrawState ());
    dl.lit (true);
    dl.fogged (true);
    static constexpr int wood_key = 0;
    const auto* wood = renderer.cached_texture (&wood_key, [] (auto& r) {
      return load_tiled_tga (r, "textures/weathered-timber.tga");
    });

    // The faces, in their boards' paint, and the edges round them.
    dl.begin (render::Prim::Triangles);
    for (Placed& p : placed) {
      const BoardPaint paint = p.paintwork;
      const auto edge = inset_edge (p.length, k_chamfer);
      const auto rim = board_edge (p.length);
      // Depth is signed from the middle plane of the board.
      const auto at = [&] (const render::OutlinePoint& e, meters_t depth) {
        return moved (p.middle,
                      along (p.along_dir, k_post_half + e.x * u::m) +
                        along (up, e.y * u::m) + along (p.face, depth));
      };
      constexpr auto face = .5f * k_board_thickness;
      constexpr auto lip = face - k_chamfer;
      dl.material (0.f, .66f, .08f);
      dl.color (paint.board, 1.0f);
      for (const int side : { 1, -1 }) {
        const direction_t outward = side > 0 ? p.face : -p.face;
        const auto depth = side > 0 ? face : -face;
        dl.normal (direction_value (outward));
        // A 2 mm lift from the ideal face can fall inside the timber.
        // On an 80 km map the mesh corners round independently to a
        // grid up to 7.8 mm apart. Put the ink just beyond the most
        // exposed corner, in the same local plane on the whole board.
        meters_t outer {};
        for (const auto& e : edge)
          outer = std::max (outer,
                            meters_t (dot (at (e, depth) - p.middle, outward)));
        p.paint[side > 0] = along (outward, outer + k_paint_m);
        // A fan from the corner at the post, wound to face out.
        for (int k = 1; k + 1 < 5; ++k)
          for (int i : { 0, side > 0 ? k : k + 1, side > 0 ? k + 1 : k }) {
            dl.occlusion ((i == 0 || i == 4 ? .76f : 1.f) * proportion[one]);
            dl.vertex (position_value (at (edge[i], depth)));
          }
      }
      dl.occlusion (1.f * proportion[one]);
      dl.material (0.f, .82f, 0.f);
      for (int k = 0; k < 5; ++k) {
        const int j = (k + 1) % 5;
        const auto& a = rim[k];
        const auto& b = rim[j];
        // Derive the normals before rounding the narrow bevel to world space.
        const auto n = normalized (direction_value (p.along_dir) * (b.y - a.y) -
                                   direction_value (up) * (b.x - a.x));
        dl.color (paint.edge, 1.f);
        dl.normal (n);
        post_quad (dl, at (a, -lip), at (b, -lip), at (b, lip), at (a, lip));
        dl.color (paint.board, 1.f);
        dl.normal (normalized (n + direction_value (p.face)));
        post_quad (
          dl, at (a, lip), at (b, lip), at (edge[j], face), at (edge[k], face));
        dl.normal (normalized (n - direction_value (p.face)));
        post_quad (dl,
                   at (b, -lip),
                   at (a, -lip),
                   at (edge[k], -face),
                   at (edge[j], -face));
      }
    }
    dl.end ();

    // The lettering on each face, laid out in metres from the top corner
    // its reader starts at, and then the borders, so that each glyph set
    // is one run.
    for (const Placed& p : placed) {
      const DisplayColor ink = p.paintwork.letters;
      for (const int side : { 1, -1 }) {
        const direction_t right = side > 0 ? p.along_dir : -p.along_dir;
        const displacement_t corner =
          p.paint[side > 0] +
          along (p.along_dir, side > 0 ? k_post_half : k_post_half + p.length) +
          along (up, 0.5f * k_board_height);
        const std::size_t first = signs.lettering.quads ().size ();
        letter_board (signs.lettering, font, p.name, p.distance, ink, p.length);
        signs.lettering.place_at (position_value (p.middle),
                                  displacement_value (corner),
                                  direction_value (right) * 0.001f,
                                  direction_value (up) * 0.001f,
                                  first);
      }
    }
    render::SlugAtlasBuilder shapes;
    std::map<int, render::SlugGlyph> borders;
    const auto border_key = [] (meters_t len) {
      return static_cast<int> (std::lround (meters_value (len) * 20.0f));
    };
    for (const Placed& p : placed) {
      const int key = border_key (p.length);
      if (!borders.contains (key))
        borders[key] = board_border (shapes, p.length);
    }
    const render::GlyphSetPtr border_set =
      renderer.create_glyph_set (shapes.data ());
    for (const Placed& p : placed) {
      const DisplayColor ink = p.paintwork.letters;
      const render::SlugGlyph& border = borders.at (border_key (p.length));
      for (const int side : { 1, -1 }) {
        // The outline's own frame on either face: out along the arm and
        // up, from the post.
        const displacement_t origin =
          p.paint[side > 0] + along (p.along_dir, k_post_half);
        render::GlyphQuad quad {};
        quad.axis_x[0] = 1.f;
        quad.axis_y[1] = -1.f;
        quad.origin[3] = 1.0f;
        quad.bounds[0] = border.min_x;
        quad.bounds[1] = border.min_y;
        quad.bounds[2] = border.max_x;
        quad.bounds[3] = border.max_y;
        quad.color[0] = ink.red;
        quad.color[1] = ink.green;
        quad.color[2] = ink.blue;
        quad.color[3] = 1.0f;
        quad.glyph[0] = border.band_offset;
        quad.glyph[1] = border.horizontal_bands;
        quad.glyph[2] = border.vertical_bands;
        signs.lettering.add (border_set, quad);
        signs.lettering.place_at (position_value (p.middle),
                                  displacement_value (origin),
                                  direction_value (p.along_dir),
                                  direction_value (up),
                                  signs.lettering.quads ().size () - 1);
      }
    }

    // Each heel iron follows its board. Only the first arm sets the square
    // of the timber. Bake both into the same survey square as the lettering.
    for (const auto& p : placed) {
      dl.push ();
      dl.mult (Mat4::basis (direction_value (p.along_dir),
                            direction_value (up),
                            direction_value (p.face),
                            position_value (p.middle)));
      model_mesh::record (dl, fingerpost_model::clamp);
      dl.pop ();
    }
    const model_mesh::ReliefPaint timber[] {
      { fingerpost_model::paint_pine, wood, up }
    };
    for (std::size_t i = 0; i < posts.size (); ++i) {
      const auto& post = posts[i];
      const direction_t e = timber_axis (post);
      dl.push ();
      dl.mult (Mat4::basis (direction_value (e),
                            direction_value (up),
                            cross (direction_value (e), direction_value (up)),
                            position_value (signs.timber[i].foot)));
      model_mesh::record (
        dl, fingerpost_model::standard, false, nullptr, timber);
      dl.pop ();
    }
    dl.batch_static_materials ();
    return signs;
  }

  FingerpostSigns make_fingerposts (render::Renderer& renderer,
                                    const render::Font& font,
                                    std::span<const Fingerpost> posts,
                                    std::span<const std::string> names,
                                    const terrain::ElevationField& ground) {
    return bake_fingerposts (renderer, font, posts, names, ground);
  }

  std::string fingerpost_distance (meters_t distance) {
    const meters_t non_negative = std::max (0.0f * u::m, distance);
    const long tens =
      std::lround ((non_negative / (10.0f * u::m)).numerical_value_in (one));
    if (tens < 100)
      return std::to_string (tens * 10) + " m";
    const long tenths =
      std::lround ((non_negative / (100.0f * u::m)).numerical_value_in (one));
    return std::to_string (tenths / 10) + "," + std::to_string (tenths % 10);
  }

  void RoadSigns::plan (const terrain::RoadNetwork& network,
                        plan_extent_t period,
                        const terrain::RouteGraph* routes) {
    m_posts = plan_fingerposts (network, period, routes, &m_graph);
    m_shafts.clear ();
    std::cerr << "moppe: fingerposts: " << m_posts.size () << '\n';
    m_timber.clear ();
    m_height_revision.reset ();
    m_squares.clear ();
    const auto cell = [] (meters_t at) {
      return static_cast<int> (
        std::floor ((at / (8000.f * u::m)).numerical_value_in (one)));
    };
    std::map<std::pair<int, int>, std::size_t> squares;
    for (std::size_t i = 0; i < m_posts.size (); ++i) {
      const auto& at = m_posts[i].at;
      const auto [it, added] = squares.try_emplace (
        std::pair { cell (x_of (at)), cell (z_of (at)) }, m_squares.size ());
      if (added)
        m_squares.emplace_back ();
      m_squares[it->second].indices.push_back (i);
    }
  }

  std::shared_ptr<const PostedRoute>
  site_path (std::string destination,
             std::span<const plan_position_t> points,
             bool club_trail) {
    using enum terrain::WayTier;
    auto path = std::make_shared<PostedRoute> ();
    path->name = std::move (destination);
    path->place = points.back ();
    path->bearing = direction_of (points[1] - points[0]);
    path->trail = true;
    path->club_trail = club_trail;
    path->line.kind = terrain::Road::Kind::Footpath;
    path->line.tier = Trail;
    path->line.points.assign (points.begin (), points.end ());
    for (std::size_t i = 1; i < points.size (); ++i) {
      path->distance += length (points[i] - points[i - 1]);
      path->sections.push_back (
        { .tier = Trail, .trail = true, .end = path->distance });
    }
    return path;
  }

  void RoadSigns::add_path (plan_position_t at,
                            std::size_t board,
                            std::string destination,
                            std::span<const plan_position_t> points,
                            bool club_trail) {
    if (points.size () < 2)
      return;
    auto path = site_path (std::move (destination), points, club_trail);
    Fingerpost::Arm arm {
      .direction = path->bearing,
      .kind = path->line.kind,
      .tier = path->line.tier,
      .boards = { { board, path->distance, path->place, {} } },
    };
    auto guide = std::make_shared<Directions> ();
    guide->ways.push_back (std::move (path));
    m_squares.emplace_back ().indices.push_back (m_posts.size ());
    m_posts.push_back ({ .at = at,
                         .junction = points.front (),
                         .arms = { std::move (arm) },
                         .guide = std::move (guide) });
  }

  void RoadSigns::add_driveway (plan_position_t post,
                                std::size_t board,
                                std::string destination,
                                std::span<const plan_position_t> drive,
                                std::span<const position_t> walk) {
    if (drive.size () < 2)
      return;
    std::vector<plan_position_t> path (drive.begin (), drive.end ());
    for (const auto& step : walk)
      if (length (moppe::plan (step) - path.back ()) > .035f * u::m)
        path.push_back (moppe::plan (step));
    m_graph.driveways.push_back (
      { { drive.begin (), drive.end () }, path.back () });
    add_path (post, board, std::move (destination), path);
    auto& arm = m_posts.back ().arms.front ();
    arm.kind = terrain::Road::Kind::Road;
    arm.tier = terrain::WayTier::ForestTrack;
  }

  Directions::Way RoadSigns::path_to (plan_position_t place,
                                      plan_extent_t period) const {
    // The local posts follow all the junctions. A named map target
    // sits at the building's centre, the path ends on its doorstep.
    for (auto it = m_posts.rbegin (); it != m_posts.rend () && it->guide; ++it)
      if (auto path = it->guide->path ();
          path && length (terrain::torus_offset (place, path->place, period)) <
                    6.f * u::m)
        return path;
    return {};
  }

  void RoadSigns::settle_shafts (mov::TrunkField& field,
                                 std::uint64_t key,
                                 const terrain::ElevationField& ground,
                                 std::uint64_t revision) {
    const auto made = m_shafts.size ();
    bool changed = made != m_posts.size ();
    if (!changed && revision == m_shaft_revision)
      return;
    m_shaft_revision = revision;
    m_shafts.resize (m_posts.size ());
    for (std::size_t i = 0; i < m_posts.size (); ++i) {
      const auto& post = m_posts[i];
      auto& shaft = m_shafts[i];
      const auto center = terrain::at_elevation (
        post.at, ground (post.at) + (k_post_top - k_buried) / 2);
      if (i < made && abs (y_of (center) - y_of (shaft.center)) <= .05f * u::m)
        continue;
      shaft.center = center;
      shaft.x_axis = timber_axis (post);
      const auto x = direction_value (shaft.x_axis);
      shaft.z_axis = unit_direction (Vec3 (-x[2], 0, x[0]));
      shaft.half_extents = spatial_extent_in_metres (
        Vec3 (meters_value (k_post_half),
              meters_value ((k_post_top + k_buried) / 2),
              meters_value (k_post_half)));
      changed = true;
    }
    if (!changed)
      return;
    auto boxes = m_shafts;
    for (const auto& timber : m_timber) {
      for (const auto& board : timber.arms) {
        // End halfway into the tapered nose rather than adding a square tip.
        const auto half =
          (reach_of (board.reach) - k_post_half - k_board_tip / 2) / 2;
        const auto x = normalized (Vec3 (meters_value (x_of (board.reach)),
                                         0,
                                         meters_value (z_of (board.reach))));
        auto& box = boxes.emplace_back ();
        box.x_axis = unit_direction (x);
        box.z_axis = unit_direction (Vec3 (-x[2], 0, x[0]));
        box.center = moved (timber.foot,
                            along (box.y_axis, board.height) +
                              along (box.x_axis, k_post_half + half));
        box.half_extents = spatial_extent_in_metres (
          Vec3 (meters_value (half),
                meters_value (k_board_height / 2),
                meters_value (k_board_thickness / 2)));
      }
    }
    field.set_tile_boxes (key, boxes);
  }

  void RoadSigns::settle (render::Renderer& r,
                          const render::Font* hud_font,
                          std::span<const std::string> names,
                          const terrain::ElevationField& ground,
                          std::optional<std::uint64_t> height_revision) {
    if (m_posts.empty () || !hud_font)
      return;
    const auto made = m_timber.size ();
    const bool changed =
      !height_revision || height_revision != m_height_revision;
    if (!changed && made == m_posts.size ())
      return;
    // First layout supplies the measured board lengths for collision, even
    // if the shafts were already planted at this same terrain revision.
    if (made != m_posts.size ())
      m_shafts.clear ();
    if (!m_font)
      m_font = render::Font::load (r, "fonts/Geomini-SemiBold.ttf");

    m_timber.resize (m_posts.size ());
    for (Square& square : m_squares) {
      // Indices are in planner order. A path can join an existing plan
      // at zero elevation, even while the ground stays exactly still.
      const bool fresh = square.indices.back () >= made;
      // Only the ground in the fine streaming window can change.
      // Keep click geometry current even behind the camera.
      const auto moved = [&] (std::size_t i) {
        const auto level =
          terrain::surface_elevation_point (y_of (m_timber[i].foot));
        return abs (ground (m_posts[i].at) - level) > 0.05f * u::m;
      };
      if (fresh || (changed && std::ranges::any_of (square.indices, moved))) {
        const auto posts =
          square.indices |
          std::views::transform (
            [this] (std::size_t i) -> const Fingerpost& { return m_posts[i]; });
        auto signs = bake_fingerposts (
          r, m_font->ok () ? *m_font : *hud_font, posts, names, ground);
        square.reach = k_post_top + 1.f * u::m;
        for (std::size_t j = 0; j < posts.size (); ++j) {
          auto& timber = signs.timber[j];
          for (const auto& board : timber.arms)
            square.reach =
              std::max (square.reach, k_post_top + reach_of (board.reach));
          m_timber[square.indices[j]] = std::move (timber);
        }
        square.mesh =
          signs.mesh.empty () ? nullptr : r.create_mesh (signs.mesh);
        square.lettering = signs.lettering.empty ()
                             ? nullptr
                             : r.create_world_text (signs.lettering);
      }
    }
    m_height_revision = height_revision;
  }

  void RoadSigns::draw (render::Renderer& r, const FrameCamera& camera) const {
    for (const auto& square : m_squares) {
      if (!square.mesh && !square.lettering)
        continue;
      // Test both the finite view depth and the sides of the frustum
      // before submitting either half. Ink alone has no mesh bounds.
      const auto visible = [&] (std::size_t i) {
        const auto& foot = m_timber[i].foot;
        return dot (foot - camera.position, camera.frame_forward) <=
                 camera.far_plane + square.reach &&
               r.in_scene (foot, square.reach);
      };
      if (std::ranges::none_of (square.indices, visible))
        continue;
      if (square.mesh)
        r.draw_mesh (*square.mesh, Mat4 {}, 0);
      if (square.lettering)
        r.draw_world_text (*square.lettering);
    }
  }

  void RoadSigns::cast_shadow (render::Renderer& r) const {
    // The sun has its own frustum, independent of the viewer.
    for (const auto& square : m_squares)
      if (square.mesh)
        r.draw_mesh (*square.mesh, Mat4 {}, 0);
  }
}
