#include <moppe/gfx/signal.hh>
#include <moppe/renderer/world/boulder_hull.hh>
#include <moppe/renderer/world/river_rocks.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

namespace moppe::nhal::world {
  namespace {
    // The icosahedron every boulder is shaped from, and its twenty faces as
    // corner triples.
    constexpr float icosahedron[12][3] = {
      { -0.525731f, 0.850651f, 0.0f },  { 0.525731f, 0.850651f, 0.0f },
      { -0.525731f, -0.850651f, 0.0f }, { 0.525731f, -0.850651f, 0.0f },
      { 0.0f, -0.525731f, 0.850651f },  { 0.0f, 0.525731f, 0.850651f },
      { 0.0f, -0.525731f, -0.850651f }, { 0.0f, 0.525731f, -0.850651f },
      { 0.850651f, 0.0f, -0.525731f },  { 0.850651f, 0.0f, 0.525731f },
      { -0.850651f, 0.0f, -0.525731f }, { -0.850651f, 0.0f, 0.525731f },
    };
    constexpr std::uint32_t icosahedron_faces[60] = {
      0, 11, 5,  0, 5,  1, 0, 1, 7, 0, 7,  10, 0, 10, 11, 1, 5, 9, 5, 11,
      4, 11, 10, 2, 10, 7, 6, 7, 1, 8, 3,  9,  4, 3,  4,  2, 3, 2, 6, 3,
      6, 8,  3,  8, 9,  4, 9, 5, 2, 4, 11, 6,  2, 10, 8,  6, 7, 9, 8, 1,
    };
  }

  BoulderTopology::BoulderTopology () {
    // Start from the 12 icosahedron unit-sphere corners (indices 0..11, used
    // directly by coarse boulders and shadows), then subdivide twice into a
    // shared 162-vertex, 320-triangle icosphere for sculpted near-field rocks.
    corners.reserve (162);
    for (const auto& c : icosahedron)
      corners.push_back ({ c[0], c[1], c[2], 0.0f });

    std::vector<std::uint16_t> tris (std::begin (icosahedron_faces),
                                     std::end (icosahedron_faces));
    auto subdivide = [&] () {
      std::map<std::pair<std::uint16_t, std::uint16_t>, std::uint16_t> mids;
      auto midpoint = [&] (std::uint16_t a, std::uint16_t b) -> std::uint16_t {
        const auto key = a < b ? std::pair { a, b } : std::pair { b, a };
        if (const auto it = mids.find (key); it != mids.end ())
          return it->second;
        const auto& pa = corners[a];
        const auto& pb = corners[b];
        const direction_t dir = unit_direction (
          normalized (Vec3 (pa[0] + pb[0], pa[1] + pb[1], pa[2] + pb[2])));
        const Vec3 m = direction_value (dir);
        const std::uint16_t idx = std::uint16_t (corners.size ());
        // The straight edge on the *sculpted* parent is the start of
        // the morph. Keep its two indices in the unused fourth lane.
        corners.push_back ({ m[0], m[1], m[2], float (a + 256u * b) });
        mids.emplace (key, idx);
        return idx;
      };
      std::vector<std::uint16_t> next;
      next.reserve (tris.size () * 4u);
      for (std::size_t i = 0; i < tris.size (); i += 3u) {
        const std::uint16_t a = tris[i];
        const std::uint16_t b = tris[i + 1u];
        const std::uint16_t c = tris[i + 2u];
        const std::uint16_t ab = midpoint (a, b);
        const std::uint16_t bc = midpoint (b, c);
        const std::uint16_t ca = midpoint (c, a);
        next.insert (next.end (),
                     { a, ab, ca, ab, b, bc, ca, bc, c, ab, bc, ca });
      }
      tris = std::move (next);
    };
    subdivide ();
    medium = tris;
    subdivide ();

    indices.assign (std::begin (icosahedron_faces),
                    std::end (icosahedron_faces));
    indices.insert (indices.end (), tris.begin (), tris.end ());
  }

  const BoulderTopology& boulder_topology () {
    static const BoulderTopology mesh;
    return mesh;
  }

  // Host mirror of shape-boulder and boulder-sculpt in world/boulders.lisp.
  // The GPU deforms a unit sphere in the vertex shader. Recover the same
  // local positions for a handful of nearby stones without a readback.
  BoulderHull::BoulderHull (const render::BoulderInstance& stone) {
    // Match tree-hash, including which bits survive float conversion.
    const auto random = [&] (std::uint32_t lane) {
      return unit_hash (lattice_hash (lane, 0, stone.seed));
    };
    const auto axis_for = [&] (unsigned lane) {
      const auto y = 2.f * random (lane) - 1.f;
      const auto angle = PI2 * random (lane + 1);
      const auto r = std::sqrt (1.f - y * y);
      return Vec3 (r * std::cos (angle), y, r * std::sin (angle));
    };
    const auto up = normalized (Vec3 (0, 1, 0) +
                                stone.ground_normal.numerical_value_in (one));
    const auto yaw = PI2 * random (1);
    const auto& strike = plan_value (stone.bed.strike);
    const bool bedded = dot (strike, strike) > .5f;
    const auto heading = bedded ? Vec3 (strike[0], 0, strike[1])
                                : Vec3 (std::cos (yaw), 0, std::sin (yaw));
    const auto right = normalized (heading - up * dot (heading, up));
    const auto forward = cross (right, up);
    const auto elongation = .77f + .49f * random (2);
    const auto stretch = bedded ? Vec3 (1.06f + .19f * random (2), .81f, .85f)
                                : Vec3 (elongation,
                                        .7f * (.85f + .39f * random (3)),
                                        1.f / std::sqrt (elongation));
    const auto axis = axis_for (4);
    const auto angle = PI2 * random (6);
    const auto c = std::cos (angle), s = std::sin (angle);
    const auto crown = axis_for (8);
    struct Plane {
      direction_t normal;
      magnitude_t distance;
    };
    std::array<Plane, 5> faces;
    const auto dip = bedded ? .48f : .65f;
    faces[0] = {
      unit_direction (normalized (Vec3 (0, 1, 0) + dip * crown)),
      (bedded ? .76f + .11f * random (19) : .72f + .23f * random (19)) * one
    };
    for (unsigned k = 1; k < faces.size (); ++k) {
      const auto bearing = (bedded ? -.30f : PI2 * random (10)) +
                           1.5707963f * k +
                           (bedded ? .60f : .67f) * random (11 + k);
      const auto tilt = .02f + (bedded ? .54f : .76f) * random (14 + k);
      const auto normal = Vec3 (std::cos (bearing), tilt, std::sin (bearing));
      faces[k] = { unit_direction (normalized (normal)),
                   (bedded ? .64f + .30f * random (20 + k)
                           : .61f + .36f * random (20 + k)) *
                     one };
    }

    const auto& directions = boulder_topology ().corners;
    for (std::size_t i = 0; i < offsets.size (); ++i) {
      const auto& v = directions[i];
      const auto unit = normalized (Vec3 (v[0], v[1], v[2]));
      const auto t =
        c * unit + s * cross (axis, unit) + (1.f - c) * dot (axis, unit) * axis;
      const auto x = t[0] * 2.3f + 6.28f * random (41);
      const auto y = t[1] * 2.7f + 6.28f * random (42);
      const auto z = t[2] * 2.1f + 6.28f * random (43);
      const auto block = 1.f / std::sqrt (length (scaled (t, t)));
      const auto angular = bedded ? .78f : .25f + .73f * random (32);
      const auto lobe = .12f * std::sin (x) * std::cos (y) +
                        .091f * std::cos (z) * std::sin (x + y);
      const auto crag = .078f * std::abs (std::sin (x * 1.4f + z * .9f)) *
                        std::cos (y * 2.4f + x * 1.3f);
      const auto r = std::lerp (.998f, block, angular) + lobe + crag;
      const auto taper =
        1.06f - (bedded ? .23f : .31f) * smoothstep (-.36f, 1.f, t[1]);
      const auto lean = Vec3 (random (44) - .5f, 0, random (45) - .5f);
      auto p = (scaled (t, Vec3 (taper, 1, taper)) +
                lean * ((bedded ? .39f : .55f) * t[1])) *
               r;
      for (const auto& face : faces) {
        const auto n = direction_value (face.normal);
        const auto over = dot (p, n) - scalar_value (face.distance);
        p -= n * (.963f * std::max (over, 0.f));
      }
      if (bedded)
        p *= 1.f + .62f * lobe + .75f * crag;
      if (p[1] < 0.f)
        p[1] *= 1.65f;
      const auto d = scaled (p, stretch) * meters_value (stone.radius);
      offsets[i] = displacement (right * d[0] + up * d[1] + forward * d[2]);
    }
    const auto hue = .08f * (bedded ? .32f : 1.f) * (random (30) - .5f);
    const auto value = .97f + (bedded ? .08f : .26f) * (random (31) - .5f);
    tint = { (.54f + hue) * value, .52f * value, (.49f - hue) * value };
    if (bedded) {
      const auto lime = stone.bed.limestone.numerical_value_in (one);
      tint = { (.51f + .14f * lime + hue) * value,
               (.49f + .14f * lime) * value,
               (.47f + .10f * lime - hue) * value };
    }
  }

  core::RayProxy BoulderHull::proxy (bool fine) const {
    const auto& mesh = boulder_topology ();
    if (fine)
      return { offsets, std::span (mesh.indices).subspan (60), tint };
    return { std::span (offsets).first (42), mesh.medium, tint };
  }

  void BoulderWindow::begin () {
    m_next.clear ();
  }

  RiverRock::RiverRock (const BoulderHull& hull) {
    // Fit the azimuth from the second moments, then measure all six
    // supports. A tilted block's centre need not be the seed position.
    square_meters_t xx {}, xz {}, zz {};
    for (const auto& p : hull.offsets) {
      xx += x_of (p) * x_of (p);
      xz += x_of (p) * z_of (p);
      zz += z_of (p) * z_of (p);
    }
    const auto turn = .5f * std::atan2 ((2.f * xz).numerical_value_in (u::m2),
                                        (xx - zz).numerical_value_in (u::m2));
    const auto c = std::cos (turn), s = std::sin (turn);
    axis = plan_unit_direction (Vec2 (c, s));
    meters_t left {}, right {}, low {}, high {}, back {}, front {};
    for (const auto& p : hull.offsets) {
      const auto a = c * x_of (p) + s * z_of (p);
      const auto b = c * z_of (p) - s * x_of (p);
      left = std::min (left, a);
      right = std::max (right, a);
      back = std::min (back, b);
      front = std::max (front, b);
      low = std::min (low, y_of (p));
      high = std::max (high, y_of (p));
    }
    const auto a = .5f * (left + right), b = .5f * (back + front);
    centre = displacement (c * a - s * b, .5f * (low + high), s * a + c * b);
    major = .5f * (right - left);
    minor = .5f * (front - back);
    height = .5f * (high - low);
  }

  void RiverRocks::begin () {
    m_near.clear ();
  }

  void RiverRocks::include (std::span<const BoulderSeed> records,
                            const position_t& eye,
                            const plan_extent_t& period) {
    for (const auto& seed : records) {
      const auto& p = seed.centre_radius;
      const auto radius = p[3] * u::m;
      if (!(radius >= .18f * u::m))
        continue;
      const auto at =
        terrain::nearest_image (position ({ p[0], p[1], p[2] }), eye, period);
      const displacement_t delta = at - eye;
      const meters_t range = delta.magnitude () - radius;
      if (range < reach)
        m_near.push_back ({ seed, delta, range });
    }
  }

  std::span<const RiverRocks::RockLanes> RiverRocks::finish () {
    m_next.clear ();
    m_rows.assign (1, RockLanes {});
    if (m_near.empty ()) {
      m_shapes.clear ();
      return m_rows;
    }
    const auto n = std::min (m_near.size (), capacity);
    std::partial_sort (m_near.begin (),
                       m_near.begin () + n,
                       m_near.end (),
                       [] (const Nearby& a, const Nearby& b) {
                         if (a.range != b.range)
                           return a.range < b.range;
                         return a.seed.seed < b.seed.seed;
                       });
    const meters_t limit = n < m_near.size () ? m_near[n - 1].range : reach;
    m_near.resize (n);
    const auto by_seed = [] (const Shape& a, std::uint32_t id) {
      return a.seed.seed < id;
    };
    // The working set survives between frames. A tile replacement may
    // settle the same seed differently, so compare all shape inputs.
    for (const auto& entry : m_near) {
      const auto& key = entry.seed;
      const auto cached = std::lower_bound (
        m_shapes.begin (), m_shapes.end (), key.seed, by_seed);
      if (cached != m_shapes.end () && cached->seed.seed == key.seed &&
          cached->seed.normal == key.normal &&
          cached->seed.centre_radius[3] == key.centre_radius[3] &&
          cached->seed.bed == key.bed) {
        m_next.push_back (*cached);
        continue;
      }
      const auto& v = key.normal;
      const BoulderHull hull (render::BoulderInstance {
        .ground_normal = Vec3 (v[0], v[1], v[2]) * terrain::terrain_normal[one],
        .radius = key.centre_radius[3] * u::m,
        .seed = key.seed,
        .bed = key.bed });
      m_next.push_back ({ key, RiverRock (hull) });
    }
    // Cells share shapes. Each reference is two lanes, with the
    // direction, transverse spans, centre and vertical span in metres.
    std::array<std::uint32_t, side * side> cursor {};
    const auto visit = [&] (std::size_t i, auto emit) {
      const auto& rock = m_next[i].rock;
      const auto p = m_near[i].offset + rock.centre;
      const auto radius = std::max (rock.major, rock.minor);
      const auto band = std::min (5.f * radius, radius + 4.f * u::m);
      const auto cell = [] (meters_t d) {
        return int (std::floor ((d / pitch).numerical_value_in (one))) +
               side / 2;
      };
      for (int z = std::max (0, cell (z_of (p) - band));
           z <= std::min (side - 1, cell (z_of (p) + band));
           ++z)
        for (int x = std::max (0, cell (x_of (p) - band));
             x <= std::min (side - 1, cell (x_of (p) + band));
             ++x)
          emit (z * side + x, p);
    };
    for (std::size_t i = 0; i < n; ++i)
      visit (i, [&] (int cell, displacement_t) { ++cursor[cell]; });
    m_rows.resize (1 + side * side);
    m_rows[0] = { float (side),
                  1.f / meters_value (pitch),
                  meters_value (limit),
                  meters_value (reach) };
    std::uint32_t start = 1 + side * side;
    for (int i = 0; i < side * side; ++i) {
      const auto size = cursor[i];
      m_rows[1 + i] = { float (start), float (size), 0.f, 0.f };
      cursor[i] = start;
      start += 2 * size;
    }
    m_rows.resize (start);
    for (std::size_t i = 0; i < n; ++i) {
      const auto& rock = m_next[i].rock;
      const auto& axis = plan_value (rock.axis);
      visit (i, [&] (int cell, displacement_t p) {
        m_rows[cursor[cell]++] = { meters_value (x_of (p)),
                                   meters_value (z_of (p)),
                                   meters_value (y_of (p)),
                                   meters_value (rock.height) };
        m_rows[cursor[cell]++] = { axis.x (),
                                   axis.z (),
                                   meters_value (rock.major),
                                   meters_value (rock.minor) };
      });
    }
    std::sort (
      m_next.begin (), m_next.end (), [] (const Shape& a, const Shape& b) {
        return a.seed.seed < b.seed.seed;
      });
    m_shapes.swap (m_next);
    return m_rows;
  }

  void BoulderWindow::include (std::span<const BoulderSeed> records,
                               const position_t& eye,
                               const plan_extent_t& period,
                               bool outcrops) {
    for (const auto& record : records) {
      const auto& p = record.centre_radius;
      const meters_t radius = p[3] * u::m;
      if (!(radius >= min_radius))
        continue;
      const auto centre =
        terrain::nearest_image (position ({ p[0], p[1], p[2] }), eye, period);
      const displacement_t delta = centre - eye;
      const square_meters_t d2 =
        length2 (displacement_value (delta)) * u::m * u::m;
      const meters_t limit = 25.f * u::m + 2.2f * radius;
      const auto reach = outcrops && radius >= outcrop_radius
                           ? std::max (limit, outcrop_reach + radius)
                           : limit;
      if (!(d2 < reach * reach))
        continue;
      auto& item = m_next.emplace_back ();
      const auto& n = record.normal;
      item.instance = { .centre = centre,
                        .ground_normal = Vec3 (n[0], n[1], n[2]) *
                                         terrain::terrain_normal[one],
                        .radius = radius,
                        .seed = record.seed,
                        .bed = record.bed };
      item.distance = mp_units::sqrt (d2);
    }
  }

  void BoulderWindow::finish (bool trace, bool fields) {
    // A talus field can have hundreds of stones. Keep the nearest
    // surfaces, not just centres, so a large block wins over a chip.
    const auto order = [] (const LocalStone& a, const LocalStone& b) {
      const auto left = a.range ();
      const auto right = b.range ();
      return left == right ? a.instance.seed < b.instance.seed : left < right;
    };
    const auto n = std::min (capacity, m_next.size ());
    std::partial_sort (
      m_next.begin (), m_next.begin () + n, m_next.end (), order);
    const bool crowded = m_next.size () > n;
    m_next.resize (n);
    std::size_t remaining = field_rows;
    auto far = crowded ? std::min (outcrop_reach, m_next.back ().range ())
                       : outcrop_reach;
    auto cutoff = std::min (far, 24.f * u::m);
    std::size_t blocks = 0;
    std::size_t left = ray_budget;
    std::size_t detailed = 0;
    for (auto& stone : m_next) {
      const auto& rock = stone.instance;
      const auto same = [&] (const LocalStone& old) {
        const auto& prior = old.instance;
        return old.hull && prior.seed == rock.seed &&
               prior.radius == rock.radius && prior.bed == rock.bed &&
               prior.ground_normal == rock.ground_normal;
      };
      const auto it = std::find_if (m_stones.begin (), m_stones.end (), same);
      if (it != m_stones.end ()) {
        stone.hull = std::move (it->hull);
        stone.rays = std::move (it->rays);
        stone.field = std::move (it->field);
        stone.coarse = std::move (it->coarse);
      } else {
        stone.hull = std::make_unique<BoulderHull> (rock);
      }
      if (fields && stone.range () < cutoff) {
        const int side = BoulderField::cells (rock.radius);
        const auto cost = BoulderField::row_count (side);
        if (cost <= remaining) {
          if (!stone.field)
            stone.field = std::make_unique<BoulderField> (*stone.hull, side);
          remaining -= cost;
        } else {
          cutoff = stone.range ();
          stone.field.reset ();
        }
      } else {
        stone.field.reset ();
      }
      if (fields && rock.radius >= outcrop_radius && ++blocks > outcrop_count)
        far = std::min (far, stone.range ());
      // Resolve the nearest broad faces exactly. Keep at least twelve
      // smaller bodies in play even when the eye is inside a rockfall.
      if (trace && rock.radius >= .28f * u::m && left >= 80 &&
          stone.distance < 25.f * u::m + 2.2f * rock.radius) {
        const bool fine = left >= 320 && detailed < 3 &&
                          rock.radius >= .55f * u::m &&
                          stone.distance < 10.f * rock.radius;
        if (fine)
          ++detailed;
        if (!stone.rays || stone.rays->size () != (fine ? 320u : 80u))
          stone.rays = stone.hull->proxy (fine);
        left -= stone.rays->size ();
      } else {
        stone.rays.reset ();
      }
    }
    // Fade the last admitted surfaces on a crowded bank. Blend signed
    // gaps before testing for soil or cover, so there is just one edge.
    const auto fade = [] (meters_t range, meters_t limit, meters_t width) {
      const auto margin = std::clamp (.2f * limit, .5f * u::m, width);
      return std::clamp (((limit - range) / margin).numerical_value_in (one),
                         0.f,
                         1.f) *
             proportion[one];
    };
    for (auto& stone : m_next) {
      const auto fine = stone.field ? fade (stone.range (), cutoff, 5.f * u::m)
                                    : proportion_t {};
      const auto broad = fields && stone.instance.radius >= outcrop_radius
                           ? fade (stone.range (), far, 12.f * u::m)
                           : proportion_t {};
      stone.coverage = std::max (fine, broad);
      if (broad > fine) {
        if (!stone.coarse)
          stone.coarse =
            std::make_unique<BoulderField> (*stone.hull, coarse_cells);
        if (stone.field)
          stone.transition =
            (1.f - (fine / broad).numerical_value_in (one)) * blend_weight[one];
      } else {
        stone.coarse.reset ();
      }
    }
    m_stones.swap (m_next);
    m_next.clear ();
  }
}
