#include <moppe/game/market.hh>

#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  const Harbor* MarketDay::harbor (std::string_view name) const {
    for (const auto& place : ports)
      if (name.empty () || name == place.name)
        return &place;
    return nullptr;
  }

  void sound_harbors (PlacesPlan& places,
                      const terrain::RouteGraph& graph,
                      const PlaceGround& ground,
                      std::span<const std::string> names) {
    auto market = std::make_shared<MarketDay> ();
    std::vector<bool> reached (graph.nodes.size ());
    for (const auto& way : graph.ways) {
      if (way.abandoned > age_t {} || way.points.size () < 2 ||
          way.from >= reached.size () || way.to >= reached.size ())
        continue;
      reached[way.from] = reached[way.to] = true;
    }
    for (std::size_t i = 0; i < graph.places.size (); ++i) {
      const auto& hub = graph.places[i];
      if (hub.kind != terrain::PlaceKind::Harbor ||
          hub.node >= reached.size () || !reached[hub.node])
        continue;
      // Preserve existing docks. The town may already have a waterfront
      // or share a pier with a ferry.
      if (std::ranges::any_of (places.stages, [&] (const Jetty& j) {
            const auto v =
              terrain::torus_offset (hub.at, plan (j.root), graph.period);
            return length (v) < 70.f * u::m;
          }))
        continue;
      auto port = survey_harbor (hub, ground, places);
      if (!port)
        continue;
      port->place = i;
      port->name =
        i < names.size () && !names[i].empty () ? names[i] : "Hamnen";
      const auto clear = [&] (plan_position_t p, meters_t radius) {
        const auto q = terrain::wrap (p, ground.period);
        places.clearings.push_back (
          { terrain::at_elevation (q, ground.ground (q)), radius });
      };
      const auto& line = port->walk.points;
      for (std::size_t j = 1; j < line.size (); ++j) {
        const auto step = line[j] - line[j - 1];
        const int n = int (std::ceil (meters_value (length (step)) / 1.65f));
        for (int k = 0; k < n; ++k)
          clear (line[j - 1] + step * k / n, 1.6f * u::m);
      }
      clear (port->walk.post, 1.22f * u::m);
      const auto& pier = port->jetty;
      for (auto d = -10.f * u::m; d <= pier.length; d += 2.f * u::m)
        clear (plan (spatial::moved (pier.root, pier.out, d)),
               d < meters_t {} ? 4.1f * u::m : 2.f * u::m);
      market->ports.push_back (std::move (*port));
    }
    places.market = std::move (market);
  }
}
