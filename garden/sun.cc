#include "sun.hh"

#include <moppe/file_output.hh>
#include <moppe/parallel.hh>
#include <moppe/render/tree_archetypes.hh>
#include <moppe/spatial/footprint.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <limits>
#include <stdexcept>

namespace moppe::garden {
  game::SkyReading sky_at (const Survey& site, Date date, hours_t hour) {
    const auto sky =
      game::Almanac::local (date, site.latitude, site.longitude, site.clock);
    auto result =
      sky.at (game::clock_time (hour.numerical_value_in (si::hour)));
    // The survey's -Z is grid north. Rotate the true-north sky into
    // this frame, including the moon and the spin axis of the stars.
    const auto delta = radians_in (radians_t (site.convergence));
    const auto c = std::cos (delta), s = std::sin (delta);
    auto grid = [c, s] (direction_t ray) {
      const auto d = direction_value (ray);
      return unit_direction (
        Vec3 (d[0] * c + d[2] * s, d[1], d[2] * c - d[0] * s));
    };
    result.sun = grid (result.sun);
    result.light =
      direction_value (result.sun)[1] > 0 ? result.sun : grid (result.light);
    result.moon = grid (result.moon);
    result.pole = grid (result.pole);
    return result;
  }

  degrees_t altitude (direction_t ray) {
    return degrees_t (
      std::asin (std::clamp (direction_value (ray)[1], -1.f, 1.f)) * u::rad);
  }

  degrees_t azimuth (const Survey& s, direction_t ray) {
    auto d = direction_value (ray);
    auto result = degrees_t (std::atan2 (d[0], -d[2]) * u::rad) + s.convergence;
    return result < 0.f * u::deg ? result + 360.f * u::deg : result;
  }

  std::array<Crown, 3> crowns (const Tree& tree) {
    const auto x = tree.east_radius, z = tree.north_radius;
    const auto h = tree.height;
    if (tree.evergreen ()) {
      // Use the game's crown base to leave the tall pine trunk clear.
      auto tier = [&] (float level, float spread, float deep) {
        return Crown { moved (tree.foot,
                              displacement (0.f * u::m, h * level, 0.f * u::m)),
                       displacement (x * spread, h * deep, z * spread) };
      };
      if (tree.kind == "pine") {
        const auto profile =
          render::tree_species_profile (render::ForestSpecies::Pine);
        const auto span =
          1.f - profile.crown_base_ratio.numerical_value_in (one);
        return { tier (1.f - .73f * span, .75f, .27f * span),
                 tier (1.f - .51f * span, 1.f, .28f * span),
                 tier (1.f - .25f * span, .73f, .25f * span) };
      }
      // Three overlapping whorls taper towards the spruce spire.
      return { tier (.33f, 1.f, .22f),
               tier (.56f, .78f, .21f),
               tier (.79f, .42f, .21f) };
    }
    const bool brush = tree.kind == "brush";
    const auto level = brush ? .55f : .69f;
    const auto centre =
      moved (tree.foot, displacement (0.f * u::m, h * level, 0.f * u::m));
    return {
      Crown { centre, displacement (x * .81f, h * (1.f - level), z * .86f) },
      Crown { moved (centre, displacement (-x * .36f, -.08f * h, z * .23f)),
              displacement (x * .64f, h * .23f, z * .77f) },
      Crown { moved (centre, displacement (x * .35f, -.02f * h, -z * .22f)),
              displacement (x * .65f, h * .25f, z * .78f) }
    };
  }

  std::string_view name (Block block) {
    switch (block) {
    case Block::clear:
      return "Direct sun";
    case Block::night:
      return "Sun below horizon";
    case Block::building:
      return "Building";
    case Block::structure:
      return "Yard structure";
    case Block::trunk:
      return "Tree trunk";
    case Block::leaves:
      return "Tree canopy";
    case Block::ground:
      return "Terrain";
    case Block::proposal:
      return "Your plan";
    }
    return {};
  }

  void
  Shade::triangle (const Triangle& points, Block kind, Cover cover, int item) {
    const auto a = points[0], b = points[1] - a, c = points[2] - a;
    if (length2 (cross (b, c)) > 1e-14f)
      m_shapes.push_back ({ a, b, c, kind, false, false, cover, item });
  }

  void Shade::crown (const Crown& crown, Block kind, int item) {
    auto r = displacement_value (crown.radii);
    m_shapes.push_back ({ position_value (crown.centre),
                          r,
                          Vec3 (1 / r[0], 1 / r[1], 1 / r[2]),
                          kind,
                          true,
                          false,
                          Cover::fixed,
                          item });
  }

  void Shade::tree (const Tree& t, int item) {
    const bool proposed = item >= 0;
    const auto r = t.trunk_radius, h = t.height * .36f;
    crown ({ moved (t.foot, displacement (0.f * u::m, h, 0.f * u::m)),
             displacement (r, h, r) },
           proposed ? Block::proposal : Block::trunk,
           item);
    for (const auto& c : crowns (t)) {
      crown (c, proposed ? Block::proposal : Block::leaves, item);
      m_shapes.back ().deciduous = !t.evergreen ();
    }
  }

  spatial::Footprint Bed::footprint () const {
    return { spatial::PlanFrame::rotated (plan (soil), angle), width, depth };
  }

  plan_position_t Bed::probe (int column, int row) const {
    return footprint ().frame.world (width * ((column - 1) * .35f),
                                     depth * ((row - 1) * .35f));
  }

  bool Bed::contains (plan_position_t p) const {
    return footprint ().contains (p);
  }

  void Shade::bed (Bed b) {
    m_beds.push_back (b);
  }

  const Bed* Shade::bed_at (plan_position_t p, meters_t tolerance) const {
    for (const auto& bed : m_beds) {
      auto rim = bed;
      rim.width += 2 * tolerance;
      rim.depth += 2 * tolerance;
      if (rim.contains (p))
        return &bed;
    }
    return nullptr;
  }

  meters_t Shade::soil (plan_position_t p, meters_t ground) const {
    for (const auto& bed : m_beds)
      if (bed.contains (p))
        ground = std::max (ground, y_of (bed.soil));
    return ground;
  }

  position_t sensor_at (const Survey& site,
                        const Shade& world,
                        plan_position_t at,
                        Visibility v,
                        const Shade* design) {
    auto level = world.soil (at, site.level (at));
    if (v.proposed && design)
      level = design->soil (at, level);
    return at_height (at, level + sensor_height);
  }

  void Shade::surroundings (const Survey& s) {
    for (auto& tri : s.fixed_surfaces ())
      triangle (tri, Block::building);
    for (const auto& feature : s.hardscape)
      if (feature.kind == Kind::bed)
        feature.shadows (s, *this, -1);
    for (auto& t : s.trees)
      tree (t);
    // A local plot has a single planar slope. Its two triangles are
    // exact, even for an off-centre property beyond the city study.
    if (s.planar ()) {
      auto& g = s.ground.front ();
      auto vertex = [&] (int x, int z) {
        return position_value (s.on_ground (g.point (x, z)));
      };
      auto a = vertex (0, 0), b = vertex (g.width - 1, 0);
      auto c = vertex (0, g.height - 1), d = vertex (g.width - 1, g.height - 1);
      triangle ({ a, b, c }, Block::ground);
      triangle ({ b, c, d }, Block::ground);
      return;
    }
    if (!s.source.kalna) {
      // Share the sampler's exact diagonals and omit only cells already
      // represented by a finer grid. This also covers off-centre sites.
      const Grid* inner = nullptr;
      for (const auto& g : s.ground) {
        const auto ring = inner ? g.outside (*inner) : Grid::Ring {};
        auto vertex = [&] (int x, int z) {
          return position_value (g.vertex (x, z));
        };
        for (int z = 0; z + 1 < g.height; ++z)
          for (int x = 0; x + 1 < g.width; ++x)
            if (ring (x, z)) {
              const auto b = vertex (x, z + 1), c = vertex (x + 1, z);
              triangle ({ vertex (x, z), b, c }, Block::ground);
              triangle ({ b, c, vertex (x + 1, z + 1) }, Block::ground);
            }
        inner = &g;
      }
      return;
    }
    // The planning surface is the triangular ground itself. Outside the
    // parcel sample more coarsely, where the horizon is mostly rooflines.
    auto patch = [&] (int left,
                      int top,
                      int right,
                      int bottom,
                      int step,
                      int skip_x,
                      int skip_z) {
      auto point = [&] (int x, int z) {
        return position_value (
          s.on_ground (plan_position (x * .25f, z * .25f)));
      };
      for (int z = top; z < bottom; z += step)
        for (int x = left; x < right; x += step) {
          if (x >= -skip_x && x < skip_x && z >= -skip_z && z < skip_z)
            continue;
          auto a = point (x, z), b = point (x, z + step),
               c = point (x + step, z), d = point (x + step, z + step);
          triangle ({ a, b, c }, Block::ground);
          triangle ({ b, c, d }, Block::ground);
        }
    };
    patch (-128, -176, 128, 176, 1, 0, 0);
    patch (-640, -640, 640, 640, 8, 128, 176);
  }

  void Shade::index () {
    m_nodes.clear ();
    if (!m_shapes.empty ()) {
      m_nodes.reserve (m_shapes.size () / 2);
      split (0, static_cast<int> (m_shapes.size ()));
    }
  }

  int Shade::split (int start, int count) {
    Bounds box { Vec3 (1e20f, 1e20f, 1e20f), Vec3 (-1e20f, -1e20f, -1e20f) };
    for (int i = start; i < start + count; ++i) {
      const auto& s = m_shapes[i];
      for (int k = 0; k < 3; ++k) {
        const auto a = s.a[k], b = s.b[k], c = s.c[k];
        const auto lo = s.ellipsoid ? -b : std::min ({ 0.f, b, c });
        const auto hi = s.ellipsoid ? b : std::max ({ 0.f, b, c });
        box.lo[k] = std::min (float (box.lo[k]), a + lo);
        box.hi[k] = std::max (float (box.hi[k]), a + hi);
      }
    }
    const auto node = int (m_nodes.size ());
    m_nodes.push_back ({ box, start, count, 0 });
    if (count > 6) {
      auto extent = box.hi - box.lo;
      int k = extent[0] < extent[1] ? 1 : 0;
      if (extent[k] < extent[2])
        k = 2;
      auto key = [k] (const Shape& s) {
        return s.a[k] + (s.ellipsoid ? 0.f : (s.b[k] + s.c[k]) / 3.f);
      };
      auto it = m_shapes.begin () + start;
      std::nth_element (
        it, it + count / 2, it + count, [&] (const Shape& a, const Shape& b) {
          return key (a) < key (b);
        });
      split (start, count / 2);
      int r = split (start + count / 2, count - count / 2);
      m_nodes[node].right = r;
      m_nodes[node].count = 0;
    }
    return node;
  }

  Hit Shade::trace (position_t point,
                    direction_t ray,
                    Visibility v,
                    bool nearest,
                    bool cursor) const {
    const auto p = position_value (point), d = direction_value (ray);
    if (!cursor && d[1] <= 0)
      return { Block::night };
    if (m_nodes.empty ())
      return {};
    Vec3 inv;
    for (int i = 0; i < 3; ++i)
      inv[i] = 1.f / (std::abs (d[i]) < 1e-12f ? 1e-12f : d[i]);
    float best = 1e6f;
    Block kind = Block::clear;
    int owner = -1;
    // The median split halves the number of primitives at each level.
    // 48 entries suffice for every representable (int-sized) survey.
    std::array<int, 48> stack {};
    int top = 1;
    while (top > 0) {
      const auto idx = stack[--top];
      const auto& node = m_nodes[idx];
      float lo = 0, hi = best;
      for (int k = 0; k < 3; ++k) {
        auto a = (node.box.lo[k] - p[k]) * inv[k];
        auto b = (node.box.hi[k] - p[k]) * inv[k];
        lo = std::max (lo, std::min (a, b));
        hi = std::min (hi, std::max (a, b));
      }
      if (hi < lo)
        continue;
      if (!node.count) {
        stack[top++] = node.right;
        stack[top++] = idx + 1;
        continue;
      }
      for (int j = node.start; j < node.start + node.count; ++j) {
        const auto& s = m_shapes[j];
        if ((s.item >= 0 && s.item == v.except) ||
            (cursor && s.kind == Block::ground) ||
            (v.open_store &&
             (s.cover == Cover::store || s.cover == Cover::store_roof)) ||
            (v.lift_roofs &&
             (s.cover == Cover::roof || s.cover == Cover::store_roof)) ||
            (cursor && s.kind == Block::leaves) ||
            (!v.foliage && s.deciduous) ||
            (!v.buildings && s.kind == Block::building) ||
            (!v.proposed && s.kind == Block::proposal))
          continue;
        const auto origin = p - s.a;
        float hit;
        if (s.ellipsoid) {
          const auto r = scaled (origin, s.c), u = scaled (d, s.c);
          const auto a = length2 (u), b = dot (u, r);
          const auto disc = b * b - a * (length2 (r) - 1.f);
          if (disc < 0)
            continue;
          const auto root = std::sqrt (disc);
          hit = (-b - root) / a;
          if (hit < 0)
            hit = (-b + root) / a;
        } else {
          const auto h = cross (d, s.c);
          const auto det = dot (s.b, h);
          if (std::abs (det) < 1e-9f)
            continue;
          const auto u = dot (origin, h) / det;
          if (u < 0 || u > 1)
            continue;
          const auto q = cross (origin, s.b);
          const auto w = dot (d, q) / det;
          if (w < 0 || w + u > 1)
            continue;
          hit = dot (s.c, q) / det;
        }
        if (hit > .002f && hit < best) {
          if (!nearest)
            return { s.kind, hit * si::metre, s.item };
          kind = s.kind;
          owner = s.item;
          best = hit;
        }
      }
    }
    return kind == Block::clear ? Hit {}
                                : Hit { kind, best * si::metre, owner };
  }

  Hit Shade::first (position_t p, direction_t d, Visibility v) const {
    return trace (p, d, v, true);
  }

  Hit Shade::pick (position_t p, direction_t d, Visibility v) const {
    v.foliage = false;
    return trace (p, d, v, true, true);
  }

  bool Shade::lit (position_t p, direction_t d, Visibility v) const {
    return trace (p, d, v, false).kind == Block::clear;
  }

  SunDay::SunDay (const Survey& s, Date date) {
    for (std::size_t i = 0; i < rays.size (); ++i)
      rays[i] = sky_at (s, date, (i + .5f) * step_time).sun;
  }

  hours_t SunDay::daylight () const {
    return step_time * static_cast<float> (std::count_if (
                         rays.begin (), rays.end (), [] (direction_t d) {
                           return direction_value (d)[1] > 0;
                         }));
  }

  hours_t SunDay::at (const Shade& shade,
                      position_t p,
                      Visibility v,
                      const Shade* proposals) const {
    int bright = 0;
    for (auto d : rays)
      if (shade.lit (p, d, v) &&
          (!v.proposed || !proposals || proposals->lit (p, d, v)))
        ++bright;
    return bright * step_time;
  }

  hours_t LightDay::direct () const {
    return step_time *
           float (std::count (sky.begin (), sky.end (), Block::clear));
  }

  LightStudy study_light (const Survey& s,
                          const Shade& world,
                          const Shade& proposals,
                          plan_position_t at,
                          Date date,
                          Visibility visible,
                          const Shade* previous) {
    LightStudy study {};
    study.sensor = sensor_at (s, world, at, visible, &proposals);
    auto read = [&] (const SunDay& day, Visibility v) {
      LightDay sample;
      for (std::size_t i = 0; i < day.rays.size (); ++i) {
        const auto ray = day.rays[i];
        auto hit = world.first (study.sensor, ray, v);
        if (v.proposed && hit.kind != Block::night) {
          auto other = proposals.first (study.sensor, ray, v);
          if (other.kind == Block::proposal &&
              (hit.kind == Block::clear || other.distance < hit.distance))
            hit = other;
        }
        sample.sky[i] = hit.kind;
      }
      return sample;
    };
    const SunDay day (s, date);
    study.today = read (day, visible);
    // Sample the same horizontal point at each design's own soil level.
    const auto reference =
      previous && visible.proposed
        ? std::optional (sensor_at (s, world, at, visible, previous))
        : std::nullopt;
    if (reference) {
      study.change.emplace ();
      study.change->today =
        study.today.direct () - day.at (world, *reference, visible, previous);
    }
    for (unsigned i = 0; i < study.months.size (); ++i) {
      auto d = study_date (date, i + 1);
      auto v = visible;
      v.foliage = Season (d, s.latitude).in_leaf ();
      const auto month = SunDay (s, d);
      study.months[i] = read (month, v);
      if (reference)
        study.change->months[i] =
          study.months[i].direct () - month.at (world, *reference, v, previous);
    }
    // Measure the effect of removing a blocker, including any shade
    // behind it. Counting first hits would overstate the change.
    auto city = visible;
    city.buildings = true;
    study.with_city = day.at (world, study.sensor, city, &proposals);
    city.buildings = false;
    study.without_city = day.at (world, study.sensor, city, &proposals);

    auto bed = visible.proposed ? proposals.bed_at (at) : nullptr;
    if (!bed)
      bed = world.bed_at (at);
    if (bed) {
      LightStudy::BedRange range { day.daylight (), {} };
      for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
          auto point = bed->probe (i, j);
          auto sensor = sensor_at (s, world, point, visible, &proposals);
          const auto sun = day.at (world, sensor, visible, &proposals);
          range.least = std::min (range.least, sun);
          range.most = std::max (range.most, sun);
        }
      study.bed = range;
    }
    return study;
  }

  SunSampler::SunSampler (const Survey& s,
                          const Shade& shade,
                          Date date,
                          Visibility v,
                          meters_t step,
                          const Shade* proposals,
                          const Shade* previous)
      : m_site (s), m_world (shade), m_proposals (proposals),
        m_previous (previous), m_day (s, date),
        m_map { date, v, step, {}, previous && v.proposed, {}, {} } {
    if (step < .1f * u::m || step > 10.f * u::m)
      throw std::invalid_argument ("Invalid sun study resolution");
    auto [lo, hi] = s.parcel.bounds ();
    const auto x = x_of (lo), z = z_of (lo);
    const auto x1 = x_of (hi), z1 = z_of (hi);
    const auto start = [step] (meters_t a) {
      return (std::floor ((a / step).numerical_value_in (one)) + .5f) * step;
    };
    for (auto j = start (z); j < z1; j += step)
      for (auto i = start (x); i < x1; i += step) {
        auto here = plan_position (i, j);
        if (s.parcel.contains (here))
          m_map.cells.push_back ({ sensor_at (s, shade, here, v, proposals) });
      }
    // Sample the tops separately. A parcel cell crossing a rim must
    // never hang off the box. These readings match the nine-point study
    // and stay out of the parcel area totals and the regular CSV grid.
    for (const auto& bed : shade.beds ())
      m_map.beds.push_back ({ bed, true });
    if (proposals && v.proposed)
      for (const auto& bed : proposals->beds ())
        m_map.beds.push_back ({ bed, false });
    for (auto& b : m_map.beds)
      for (int i = 0; i < 9; ++i)
        b.readings[i].point =
          sensor_at (s, shade, b.bed.probe (i % 3, i / 3), v, proposals);
  }

  std::size_t SunSampler::size () const {
    return m_map.cells.size () + 9 * m_map.beds.size ();
  }

  void SunSampler::sample (std::size_t first,
                           std::size_t last,
                           std::stop_token cancel) {
    const auto count = m_map.cells.size ();
    const auto v = m_map.visibility;
    last = std::min (last, size ());
    for (auto i = first; i < last && !cancel.stop_requested (); ++i) {
      auto& cell = i < count
                     ? m_map.cells[i]
                     : m_map.beds[(i - count) / 9].readings[(i - count) % 9];
      if (!m_map.comparing) {
        cell.sun = m_day.at (m_world, cell.point, v, m_proposals);
        continue;
      }
      const auto other =
        sensor_at (m_site, m_world, plan (cell.point), v, m_previous);
      cell.previous_soil = y_of (other) - sensor_height;
      // Most pairs have the same height. Share the district ray there.
      // A moved bed changes the soil level and needs a fresh ray.
      if (other == cell.point) {
        int current = 0, prior = 0;
        for (auto d : m_day.rays)
          if (m_world.lit (cell.point, d, v)) {
            current += !m_proposals || m_proposals->lit (cell.point, d, v);
            prior += m_previous->lit (other, d, v);
          }
        cell.sun = current * step_time;
        cell.change = (current - prior) * step_time;
      } else {
        cell.sun = m_day.at (m_world, cell.point, v, m_proposals);
        cell.change = cell.sun - m_day.at (m_world, other, v, m_previous);
      }
    }
  }

  SunMap SunSampler::finish () && {
    const auto step = m_map.step;
    for (const auto& cell : m_map.cells) {
      if (cell.sun >= 6.f * si::hour)
        m_map.area.six_hours += step * step;
      if (cell.change <= -1.f * si::hour)
        m_map.area.lost += step * step;
      if (cell.change >= 1.f * si::hour)
        m_map.area.gained += step * step;
    }
    return std::move (m_map);
  }

  SunMap sample_day (const Survey& s,
                     const Shade& shade,
                     Date date,
                     Visibility v,
                     meters_t step,
                     const Shade* proposals,
                     std::stop_token cancel,
                     const Shade* previous) {
    SunSampler study (s, shade, date, v, step, proposals, previous);
    // Keep the five-lane limit. The engine runs the same range on a
    // single thread when a page prints or the desktop requests one.
    const auto grain = std::max<std::size_t> (32, (study.size () + 4) / 5);
    parallel_for (study.size (), grain, [&] (auto first, auto last) {
      study.sample (first, last, cancel);
    });
    if (cancel.stop_requested ())
      return { date, v, step, {}, previous && v.proposed, {}, {} };
    return std::move (study).finish ();
  }

  fs::path SunMap::save (const Survey& s,
                         const fs::path& directory,
                         std::string_view current,
                         std::string_view reference) const {
    const auto stem = std::string ("light-") + iso (date) +
                      (visibility.foliage ? "-leaf" : "-bare") +
                      (visibility.proposed ? "-plan" : "-base") +
                      (visibility.buildings ? "" : "-no-buildings") +
                      (comparing ? "-change" : "");
    auto path = directory / (stem + ".csv");
    // Keep an interactive A/B export when the user switches and exports B/A.
    if (!current.empty () || comparing)
      for (int i = 2; fs::exists (path); ++i)
        path = directory / (stem + "-" + std::to_string (i) + ".csv");
    files::AtomicOutput output (path);
    auto& out = output.stream ();
    out << s.source.grid_columns () << ',' << s.source.level_column ("soil")
        << ",sensor_m,"
           "direct_sun_h,cell_m,date,leaves,plan";
    if (!current.empty ())
      out << ",layout";
    if (comparing)
      out << ",reference,reference_soil_m,reference_direct_sun_h,change_h";
    out << '\n';
    const auto label = [&] (std::string_view value) {
      out << ",\"";
      for (char c : value) {
        if (c == '"')
          out << '"';
        out << c;
      }
      out << '"';
    };
    for (const auto& c : cells) {
      auto [east, north] = s.coordinates (plan (c.point));
      out << std::fixed << std::setprecision (3)
          << east.numerical_value_in (u::m) << ','
          << north.numerical_value_in (u::m) << ','
          << meters_value (s.datum + y_of (c.point) - sensor_height) << ','
          << meters_value (sensor_height) << ','
          << c.sun.numerical_value_in (si::hour) << ',' << meters_value (step)
          << ',' << iso (date) << ',' << visibility.foliage << ','
          << visibility.proposed;
      if (!current.empty ())
        label (current);
      if (comparing) {
        label (reference);
        out << ',' << meters_value (s.datum + c.previous_soil) << ','
            << (c.sun - c.change).numerical_value_in (si::hour) << ','
            << c.change.numerical_value_in (si::hour);
      }
      out << '\n';
    }
    output.publish ();
    return path;
  }
}
