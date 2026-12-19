#include "survey.hh"
#include "existing.hh"
#include "plot.hh"
#include "structures.hh"
#include "survey_file.hh"
#include "survey_source.hh"
#include "yard.hh"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace moppe::garden {
  game::SiteFrame Doorway::hinge (int i) const {
    const auto a = at_height (sill.a, floor), b = at_height (sill.b, floor);
    return i == 0 ? game::SiteFrame { a, direction_of (b - a) }
                  : game::SiteFrame { b, direction_of (a - b) };
  }

  game::SiteFrame Doorway::threshold () const {
    auto f = hinge ();
    return { moved (f.at, along (f.forward, width () * count / 2)),
             f.across () };
  }

  std::string Doorway::model (int i) const {
    return "door-" + std::to_string (i);
  }

  spatial::Footprint Fitting::footprint () const {
    auto d = axis.b - axis.a;
    return { { axis.a + d / 2, direction_of (d) }, length (d), depth };
  }

  bool Fitting::contains (plan_position_t p) const {
    return footprint ().contains (p);
  }

  Grid Grid::read (const fs::path& path) {
    SurveyFile f (path);
    Grid g;
    g.width = f.take<int> ();
    g.height = f.take<int> ();
    const float x = f.take<float> (), z = f.take<float> ();
    g.first = plan_position (x, z);
    g.spacing = f.take<float> () * u::m;
    if (g.width < 2 || g.height < 2 || g.width > 65536 || g.height > 65536 ||
        !(g.spacing > 0.f * u::m) || !std::isfinite (x + z) ||
        !std::isfinite (meters_value (g.spacing) *
                        std::max (g.width, g.height)))
      throw std::runtime_error ("Invalid ground dimensions");
    auto n = static_cast<std::size_t> (g.width) * g.height;
    if (n > 2'000'000)
      throw std::runtime_error ("Use a smaller grid or coarser spacing");
    f.require (20 + 4 * n);
    g.samples.resize (n);
    f.read (g.samples.data (), 4 * n);
    for (float v : g.samples)
      if (!std::isfinite (v))
        throw std::runtime_error ("Invalid ground sample");
    return g;
  }

  plan_position_t Grid::point (int x, int z) const {
    return first + plan_displacement (spacing * x, spacing * z);
  }

  game::lawn::Cover Survey::grass (plan_position_t at) const {
    using enum game::lawn::Cover;
    if (turf.empty ())
      return lawn;
    const auto& g = ground.front ();
    if (at != g.limit (at))
      return bare;
    const auto p = plan_value (at - g.first) / meters_value (g.spacing);
    auto i = std::clamp (int (std::round (p.x ())), 0, g.width - 1);
    auto j = std::clamp (int (std::round (p.z ())), 0, g.height - 1);
    return turf[j * g.width + i];
  }

  Grid::Ring Grid::cells (ParcelBounds bounds) const {
    auto offset = [&] (plan_position_t p) {
      return plan_value (limit (p) - first) / meters_value (spacing);
    };
    auto a = offset (bounds.lo), b = offset (bounds.hi);
    return { int (a.x ()),
             int (a.z ()),
             std::min (width - 1, int (std::ceil (b.x ()))),
             std::min (height - 1, int (std::ceil (b.z ()))) };
  }

  Grid::Ring Grid::outside (const Grid& finer) const {
    auto corner = [&] (plan_position_t p) {
      auto q = plan_value (p - first) / meters_value (spacing);
      auto index = [] (float value) {
        if (std::abs (value - std::round (value)) > .001f)
          throw std::runtime_error ("Nested terrain edges must align");
        return int (std::round (value));
      };
      return std::pair (index (q.x ()), index (q.z ()));
    };
    auto [x, z] = corner (finer.first);
    auto [x1, z1] = corner (finer.point (finer.width - 1, finer.height - 1));
    if (x == x1 || z == z1 || (!x && !z && x1 == width - 1 && z1 == height - 1))
      throw std::runtime_error ("Each terrain grid must add coverage");
    return { x, z, x1, z1 };
  }

  direction_t Grid::normal (int x, int z) const {
    const int l = std::max (0, x - 1), r = std::min (width - 1, x + 1);
    const int t = std::max (0, z - 1), b = std::min (height - 1, z + 1);
    const auto east =
      (samples[z * width + l] - samples[z * width + r]) / (r - l);
    const auto south =
      (samples[t * width + x] - samples[b * width + x]) / (b - t);
    return direction_of (displacement (east * u::m, spacing, south * u::m));
  }

  // For a planar plot, taking differences over the full span avoids
  // magnifying the rounding of individual height samples on a steep site.
  direction_t Grid::plane_normal () const {
    const auto east = (samples.front () - samples[width - 1]) / (width - 1);
    const auto south =
      (samples.front () - samples[width * (height - 1)]) / (height - 1);
    return direction_of (displacement (east * u::m, spacing, south * u::m));
  }

  plan_position_t Grid::limit (plan_position_t p, meters_t inset) const {
    const auto last = point (width - 1, height - 1);
    auto clip = [inset] (meters_t v, meters_t a, meters_t b) {
      auto edge = std::min (inset, (b - a) / 2);
      return std::clamp (v, a + edge, b - edge);
    };
    return plan_position (clip (x_of (p), x_of (first), x_of (last)),
                          clip (z_of (p), z_of (first), z_of (last)));
  }

  std::optional<meters_t> Grid::sample (plan_position_t at) const {
    const auto last = point (width - 1, height - 1);
    if (!(x_of (at) >= x_of (first) && x_of (at) <= x_of (last) &&
          z_of (at) >= z_of (first) && z_of (at) <= z_of (last)))
      return {};
    const auto offset = plan_value (at - first) / meters_value (spacing);
    const auto i = std::min (int (offset.x ()), width - 2);
    const auto j = std::min (int (offset.z ()), height - 2);
    const auto* v = samples.data () + i + j * width;
    const auto u = std::min (1.f, offset.x () - i);
    const auto w = std::min (1.f, offset.z () - j);
    // The survey mesh cuts from southwest to northeast. Interpolate
    // inside that triangle even on the last row or column.
    if (u + w <= 1)
      return (v[0] * (1 - u - w) + v[1] * u + v[width] * w) * si::metre;
    return (v[1] * (1 - w) + v[width] * (1 - u) + v[width + 1] * (u + w - 1)) *
           si::metre;
  }

  void Survey::add_solid (Fitting solid) {
    fittings.push_back (solid);
    auto [a, b, c, d] = solid.footprint ().corners ();
    walls.push_back ({ d, c });
    walls.push_back ({ a, b });
    walls.push_back ({ a, d });
    walls.push_back ({ b, c });
  }

  void Survey::add_building (Building b) {
    marks.push_back ({ plan (b.frame.at), b.name });
    auto end = [&] (int sign) {
      return plan (b.frame.world (displacement (sign * b.width / 2, {}, {})));
    };
    add_solid ({ { end (-1), end (1) },
                 b.depth,
                 b.bottom,
                 y_of (b.frame.at) + b.eaves });
    buildings.push_back (std::move (b));
  }

  Survey Survey::load (const fs::path& dir) {
    if (fs::exists (dir / "plot.txt")) {
      if (fs::exists (dir / "survey.txt"))
        throw std::runtime_error ("Choose either plot.txt or survey.txt");
      auto s = read_plot (dir);
      if (fs::exists (existing_file (s)))
        install_existing (s, Plan::read (s, existing_file (s)));
      return s;
    }
    Survey s;
    s.directory = dir;
    read_survey (s);
    return s;
  }

  meters_t Survey::level (plan_position_t p) const {
    for (const auto& g : ground)
      if (auto h = g.sample (p))
        return *h;
    throw std::out_of_range ("Point outside survey");
  }

  meters_t Survey::walking_level (plan_position_t p) const {
    // The capsule's side probes can straddle the last sample.
    p = ground.back ().limit (p);
    // Keep decks out of the surveyed soil profile. Ease up a low step
    // over a stride so the mover's slope probe can cross the edge.
    const auto ground = level (p);
    auto high = ground;
    for (const auto& deck : platforms) {
      constexpr auto step = .42f * u::m;
      const auto d = deck.area.distance_squared (p);
      if (d >= step * step)
        continue;
      const auto blend = 1.f - std::sqrt (scalar_value (d / (step * step)));
      high = std::max (high, ground + (deck.top - ground) * blend);
    }
    return yard.water.installed () ? store_floor (yard, p, high) : high;
  }

  position_t Survey::on_ground (plan_position_t p, meters_t rise) const {
    return at_height (p, level (p) + rise);
  }

  // A line on a triangulated grid changes grade at a row, column or
  // SW-NE diagonal (x + z). Clip the line to each grid first, so that a
  // district-wide section does not extend the finest grid for kilometres.
  std::vector<proportion_t> Survey::crossings (plan_position_t a,
                                               plan_position_t b) const {
    std::vector<proportion_t> stops;
    for (const auto& g : ground) {
      auto p = plan_value (a - g.first) / meters_value (g.spacing);
      auto q = plan_value (b - g.first) / meters_value (g.spacing);
      auto cut = [&] (float from, float to, int end) {
        auto [lo, hi] = std::minmax (from, to);
        if (hi <= 0 || lo >= end || from == to)
          return;
        const int start = lo < 0 ? 0 : int (lo) + 1;
        for (int i = start; i <= end && i < hi; ++i)
          stops.push_back (((i - from) / (to - from)) * proportion[one]);
      };
      cut (p.x (), q.x (), g.width - 1);
      cut (p.z (), q.z (), g.height - 1);
      cut (p.x () + p.z (), q.x () + q.z (), g.width + g.height - 2);
      if (g.limit (a) == a && g.limit (b) == b)
        break;
    }
    std::ranges::sort (stops);
    auto tail = std::ranges::unique (stops);
    stops.erase (tail.begin (), tail.end ());
    return stops;
  }

  std::optional<position_t> Survey::pick (position_t eye,
                                          direction_t ray) const {
    // A zoomed-out orbit can put the eye beyond the sampled patch.
    // Intersect a plot's plane before checking its finite extent.
    if (planar ()) {
      const auto& g = ground.front ();
      const auto n = g.plane_normal ();
      const auto rate = dot (n, ray).numerical_value_in (one);
      if (rate >= -1e-6f)
        return {};
      const auto start = at_height (g.first, g.samples.front () * u::m);
      const auto t = quantity_cast<isq::length> (dot (n, start - eye)) / rate;
      if (t < meters_t {} || t > 9000.f * u::m)
        return {};
      const auto p = plan (moved (eye, along (ray, t)));
      if (auto h = g.sample (p))
        return at_height (p, *h);
      return {};
    }
    // A view can start well beyond the survey. Intersect the finite
    // volume before looking for the first visible surface. A fixed march
    // can skip a ridge entirely, especially when looking along a slope.
    const Grid& g = ground.back ();
    const auto last = g.point (g.width - 1, g.height - 1);
    meters_t near {}, far = 9000.f * u::m;
    const auto& d = direction_value (ray);
    auto clip = [&] (meters_t at, float rate, meters_t lo, meters_t hi) {
      if (std::abs (rate) < 1.e-8f)
        return at >= lo && at <= hi;
      const auto a = (lo - at) / rate;
      const auto b = (hi - at) / rate;
      near = std::max (near, std::min (a, b));
      far = std::min (far, std::max (a, b));
      return near <= far;
    };
    if (!clip (x_of (eye), d[0], x_of (g.first), x_of (last)) ||
        !clip (z_of (eye), d[2], z_of (g.first), z_of (last)))
      return {};
    const auto pad = .01f * u::m;
    if (relief &&
        !clip (y_of (eye), d[1], relief->first - pad, relief->second + pad))
      return {};
    const auto enter = moved (eye, along (ray, near));
    const auto exit = moved (eye, along (ray, far));
    const auto a = g.limit (plan (enter)), b = g.limit (plan (exit));
    auto previous = y_of (enter) - level (a);
    if (previous < meters_t {})
      return {};
    if (previous == meters_t {})
      return on_ground (a);
    auto stops = crossings (a, b);
    stops.push_back (1.f * proportion[one]);
    auto from = a;
    for (const auto stop : stops) {
      const auto t = stop.numerical_value_in (one);
      const auto at = g.limit (a + (b - a) * t);
      const auto h = y_of (enter) + (y_of (exit) - y_of (enter)) * t;
      const auto gap = h - level (at);
      if (gap <= meters_t {}) {
        const auto f = scalar_value (previous / (previous - gap));
        return on_ground (g.limit (from + (at - from) * f));
      }
      // A ray tangent to a ridge never changes sign. Projecting it from
      // a distant eye can put that vertex a few float ulps below the ray.
      if (gap < .00005f * u::m)
        return on_ground (at);
      from = at;
      previous = gap;
    }
    return {};
  }

  bool Survey::clear (plan_position_t at, meters_t radius) const {
    if (!ground.back ().sample (at))
      return false;
    for (const auto& tree : trees)
      if (length (at - plan (tree.foot)) < tree.trunk_radius + radius)
        return false;
    for (auto wall : walls)
      if (wall.touches (at, radius))
        return false;
    for (const auto& object : fittings)
      if (object.contains (at))
        return false;
    for (const auto& item : hardscape)
      if (!item.walkable () &&
          item.footprint ().expanded (radius).contains (at))
        return false;
    for (auto edge : parcel.boundary ())
      if (edge.touches (at, radius))
        return false;
    return true;
  }

  std::vector<Triangle> Survey::imported_surfaces () const {
    const auto path = assets () / "roofs.bin";
    if (planar () || (!source.kalna && !fs::exists (path)))
      return {};
    SurveyFile f (path);
    using Packed = std::array<float, 9>;
    const auto count = fs::file_size (path) / sizeof (Packed);
    f.require (count * sizeof (Packed));
    std::vector<Packed> packed (count);
    f.read (packed.data (), count * sizeof (Packed));
    std::vector<Triangle> result (count);
    for (std::size_t i = 0; i < count; ++i)
      for (int j = 0; j < 3; ++j) {
        const auto* v = &packed[i][3 * j];
        if (!std::isfinite (v[0] + v[1] + v[2]))
          throw std::runtime_error ("Invalid roof coordinate");
        result[i][j] = Vec3 (v[0], v[1], v[2]);
      }
    return result;
  }

  std::vector<Triangle> Survey::fixed_surfaces () const {
    auto result = imported_surfaces ();
    if (has_structures ()) {
      auto added = fixed_triangles (*this);
      if (result.empty ())
        return added;
      result.insert (result.end (), added.begin (), added.end ());
    }
    return result;
  }

  Photo read_photo (const fs::path& path) {
    return SurveyFile (path).picture ();
  }

  render::IndexedMesh read_mesh (const fs::path& path) {
    SurveyFile f (path);
    auto nv = f.take<std::uint32_t> (), ni = f.take<std::uint32_t> ();
    constexpr std::size_t record = offsetof (render::Vertex, lit);
    static_assert (record == 36);
    f.require (8ull + nv * record + ni * 4ull);
    if (!nv || !ni || ni % 3)
      throw std::runtime_error ("Invalid survey triangles");
    std::vector<std::byte> packed (nv * record);
    f.read (packed.data (), packed.size ());
    render::IndexedMesh mesh;
    mesh.vertices.resize (nv);
    mesh.indices.resize (ni);
    f.read (mesh.indices.data (), 4ull * ni);
    if (*std::max_element (mesh.indices.begin (), mesh.indices.end ()) >= nv)
      throw std::runtime_error ("Invalid survey index");
    for (std::size_t i = 0; i < nv; ++i) {
      auto& v = mesh.vertices[i];
      std::memcpy (&v.px, packed.data () + i * record, record);
      if (!std::isfinite (v.px + v.py + v.pz + v.nx + v.ny + v.nz + v.u + v.v))
        throw std::runtime_error ("Invalid survey vertex");
      v.lit = 1;
      v.fogged = 1;
    }
    render::DrawState state;
    state.cull = false;
    mesh.runs.push_back ({ state, nullptr, 0, ni });
    return mesh;
  }
}
