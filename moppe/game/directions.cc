#include <moppe/game/directions.hh>

#include <moppe/game/fingerposts.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>
#include <string_view>

namespace moppe::game {
  namespace {
    std::string labelled_distance (meters_t distance) {
      const auto label = fingerpost_distance (distance);
      return label.ends_with (" m") ? label : label + " km";
    }

    int octant (plan_direction_t heading) {
      const auto& d = plan_value (heading);
      const auto eighths =
        std::lround (std::atan2 (d.x (), -d.z ()) * (4 / std::numbers::pi));
      return int ((eighths + 8) % 8);
    }

    std::string distance_words (meters_t distance) {
      return distance < 10.f * u::m ? "a few metres"
                                    : labelled_distance (distance);
    }

    std::string_view tread (const PostedRoute::Section& section) {
      if (section.abandoned)
        return "old way";
      if (section.gap)
        return "unmarked ground";
      if (section.trail)
        return "footpath";
      if (section.tier == terrain::WayTier::ForestTrack)
        return "forest track";
      return section.paved ? "paved road" : "country road";
    }
  }

  void PostedRoute::Bounds::include (plan_position_t p) {
    left = std::min (left, x_of (p));
    right = std::max (right, x_of (p));
    top = std::min (top, z_of (p));
    bottom = std::max (bottom, z_of (p));
  }

  plan_position_t PostedRoute::Bounds::middle () const {
    return plan_position ((left + right) * .5f, (top + bottom) * .5f);
  }

  PostedRoute::Bounds PostedRoute::bounds () const {
    const auto p = line.points.empty () ? place : line.points.front ();
    Bounds box { x_of (p), x_of (p), z_of (p), z_of (p) };
    for (const auto& point : line.points)
      box.include (point);
    return box;
  }

  std::string PostedRoute::length_label () const {
    return labelled_distance (distance);
  }

  std::string PostedRoute::compass () const {
    static constexpr const char* points[] = { "N", "NE", "E", "SE",
                                              "S", "SW", "W", "NW" };
    return points[octant (bearing)];
  }

  std::string PostedRoute::surface () const {
    if (abandoned)
      return "Old way";
    if (trail)
      return "Footpath";
    if (broken)
      return "Unmarked gap";
    for (const auto& section : sections)
      if (section.tier == terrain::WayTier::ForestTrack)
        return "Forest track";
    for (const auto& section : sections)
      if (!section.paved)
        return "Country road";
    return "Paved road";
  }

  std::string PostedRoute::description () const {
    static constexpr const char* points[] = { "north", "northeast",
                                              "east",  "southeast",
                                              "south", "southwest",
                                              "west",  "northwest" };
    if (sections.empty ())
      return {};
    const auto first = tread (sections.front ());
    std::string out = "Head ";
    out += points[octant (bearing)];
    out += " along the ";
    out += first;
    out += ".";
    if (abandoned)
      return out + " Part of the way has fallen out of use.";
    meters_t along {};
    for (std::size_t i = 0; i < sections.size (); ++i) {
      const auto& section = sections[i];
      if (section.gap)
        return out + " The marked ways break off before they meet.";
      if (tread (section) != first) {
        if (section.trail)
          return out + " Continue on foot after " + distance_words (along) +
                 ".";
        return out + " After " + distance_words (along) + ", take the " +
               std::string (tread (section)) + ".";
      }
      along += length (line.points[i + 1] - line.points[i]);
    }
    return out;
  }

  std::shared_ptr<const Directions>
  read_post (const Fingerpost& post,
             const terrain::RoadNetwork& roads,
             std::span<const std::string> names,
             plan_extent_t period,
             bool riding) {
    auto book = std::make_shared<Directions> ();
    book->riding = riding;
    const auto paved = terrain::paved_roads (roads);
    post.boards ([&] (const auto& arm, const auto& board) {
      if (board.place >= names.size () || names[board.place].empty ())
        return;
      auto route = std::make_shared<PostedRoute> ();
      route->name = names[board.place];
      route->distance = board.distance;
      route->place = board.place_at;
      route->bearing = arm.direction;
      auto& points = route->line.points;
      std::optional<std::pair<std::size_t, std::uint32_t>> previous;
      for (const auto& leg : board.legs) {
        const auto& road = roads.roads.at (leg.road);
        for (const auto& bridge : road.bridges) {
          if (bridge.last < leg.first || bridge.first >= leg.past)
            continue;
          const auto id = std::pair { leg.road, bridge.first };
          if (previous != id)
            ++route->bridges;
          previous = id;
        }
        const bool trail = road.kind == terrain::Road::Kind::Footpath ||
                           road.tier == terrain::WayTier::Trail ||
                           road.tier == terrain::WayTier::FaintPath;
        const bool abandoned = road.abandoned > age_t {};
        route->trail |= trail;
        route->abandoned |= abandoned;
        const auto append = [&] (plan_position_t p, bool joining = false) {
          if (points.empty ()) {
            points.push_back (p);
            return;
          }
          const auto next = terrain::nearest_image (p, points.back (), period);
          const auto step = length (next - points.back ());
          if (step < .035f * u::m)
            return;
          // A sign can span a gap a driver cannot. Record such links
          // for the map without ever treating them as built roads.
          const bool gap = joining && step > 5.f * u::m;
          route->broken |= gap;
          route->sections.push_back (
            { road.tier, trail, abandoned, gap, paved[leg.road] });
          points.push_back (next);
        };
        append (leg.from, true);
        if (leg.reverse) {
          for (auto j = leg.past; j > leg.first; --j)
            append (road.points.at (j - 1));
        } else {
          for (auto j = leg.first; j < leg.past; ++j)
            append (road.points.at (j));
        }
        append (leg.to);
      }
      if (points.size () >= 2)
        book->ways.push_back (std::move (route));
    });
    return book;
  }
}
