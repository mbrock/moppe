#include <moppe/renderer/core/ray_geometry.hh>

#include <algorithm>
#include <cmath>

namespace moppe::nhal::core {
  namespace {
    constexpr meters_t reach = 50.f * u::m;
    constexpr meters_t cluster_width = 64.f * u::m;
    constexpr float fraction = 32767.f; // full scale of a packed coordinate

    position_t point (const render::Vertex& v) {
      return position ({ v.px, v.py, v.pz });
    }

    std::array<meters_t, 3> components (const position_t& p) {
      return { x_of (p), y_of (p), z_of (p) };
    }

    // Match core/shared.lisp's conversion to linear light before averaging.
    std::uint8_t tint (std::uint8_t a, std::uint8_t b, std::uint8_t c) {
      static const auto linear = [] {
        std::array<float, 256> table;
        for (int i = 0; i < 256; ++i)
          table[i] = std::pow (i / 255.f, 2.2f);
        return table;
      }();
      return render::PackedRgba8::quantize (
        (linear[a] + linear[b] + linear[c]) / 3.f);
    }

    // A tyre or a car body can have tens of thousands of little bevelled
    // faces. Removing the smallest would leave holes everywhere. Collapse
    // nearby corners onto an actual outer vertex instead. Keep the original
    // geometry for buildings, sparse shapes and the figure's posed limbs.
    std::vector<std::uint32_t>
    outer_vertices (const render::IndexedMesh& source,
                    const position_t& centre,
                    displacement_t half,
                    meters_t radius) {
      if (radius >= 4.f * u::m || radius <= 0.f * u::m ||
          source.indices.size () < 3 * 1536)
        return {};
      constexpr int side = 5;
      struct Choice {
        square_meters_t distance2 {};
        std::uint32_t index {};
      };
      std::array<Choice, side * side * side> grid {};
      std::array<per_metre_t, 3> scale;
      for (int k = 0; k < 3; ++k)
        scale[k] = (.5f * side) /
                   std::max (.1f * radius, displacement_value (half)[k] * u::m);
      constexpr auto none = std::numeric_limits<std::uint32_t>::max ();
      std::vector<std::uint32_t> cells (source.vertices.size (), none);
      for (const auto& run : source.runs) {
        if (!run.state.opaque ())
          continue;
        for (auto i = run.first; i < run.first + run.count; ++i) {
          const auto index = source.indices[i];
          if (cells[index] != none)
            continue;
          const displacement_t delta = point (source.vertices[index]) - centre;
          int cell = 0;
          for (int k = 0; k < 3; ++k) {
            const meters_t d = displacement_value (delta)[k] * u::m;
            const auto offset = (d * scale[k]).numerical_value_in (one);
            cell =
              cell * side + std::clamp (int (.5f * side + offset), 0, side - 1);
          }
          cells[index] = cell;
          const square_meters_t d2 =
            length2 (displacement_value (delta)) * u::m * u::m;
          if (d2 >= grid[cell].distance2)
            grid[cell] = { d2, index };
        }
      }
      for (auto& i : cells)
        if (i != none)
          i = grid[i].index;
      return cells;
    }

    std::size_t face_budget (meters_t radius, std::size_t triangles) {
      // A single building or garden can include the masonry, all the
      // stairs and a grove. Preserve these local faces without expanding
      // the per-cell budget of map-wide batches.
      if (radius >= 4.f * u::m && radius <= cluster_width && triangles >= 4096)
        return 2048;
      if (radius * 2 > cluster_width)
        return 96;
      if (radius <= 1.f * u::m)
        return 80;
      if (triangles < 4096)
        return 160;
      return 240;
    }

    // Unit tapered hexagon. The field supplies the rendered stem's root,
    // lean, girth and length into the crown. No leaf cards or solid crowns.
    RayProxy stem (render::PackedRgba8 bark) {
      constexpr std::array<std::array<float, 2>, 6> ring {
        { { 1.f, 0.f },
          { .5f, .8660254f },
          { -.5f, .8660254f },
          { -1.f, 0.f },
          { -.5f, -.8660254f },
          { .5f, -.8660254f } }
      };
      render::IndexedMesh mesh;
      for (const auto& [x, z] : ring) {
        render::Vertex base {};
        base.px = x;
        base.pz = z;
        base.color = bark;
        render::Vertex tip = base;
        tip.px *= .32f;
        tip.pz *= .32f;
        tip.py = 1.f;
        const auto i = std::uint32_t (mesh.vertices.size ());
        const auto next = (i + 2u) % 12u;
        mesh.vertices.insert (mesh.vertices.end (), { base, tip });
        mesh.indices.insert (mesh.indices.end (),
                             { i, i + 1, next, next, i + 1, next + 1 });
      }
      mesh.runs.push_back (
        { {}, nullptr, 0, std::uint32_t (mesh.indices.size ()) });
      return { mesh, position ({ 0, .5f, 0 }), displacement ({ 1, .5f, 1 }) };
    }

    const RayProxy& stem_for (render::ForestSpecies species) {
      // Mean trunk tints from tree-archetype-albedo in forest.lisp.
      static const auto spruce = stem ({ .38f, .30f, .24f });
      static const auto pine = stem ({ .50f, .38f, .28f });
      static const auto birch = stem ({ .80f, .78f, .72f });
      static const auto snag = stem ({ .39f, .37f, .34f });
      using enum render::ForestSpecies;
      switch (species) {
      case Oak:
      case Apple:
      case Conifer:
        return spruce;
      case Pine:
        return pine;
      case Snag:
        return snag;
      default:
        return birch;
      }
    }

    struct Candidate {
      std::array<int, 2> cell;
      square_meters_t area;
      std::uint32_t first;
    };

    // A conservative distance to the transformed box, including rotation
    // and non-uniform scales. A bridge may cross the observer even though
    // its pivot and both ends lie outside the query radius.
    square_meters_t nearest (const displacement_t& centre, const Mat4& basis) {
      square_meters_t d2 {};
      for (int i = 0; i < 3; ++i) {
        const meters_t half =
          (std::abs (basis.at (0, i)) + std::abs (basis.at (1, i)) +
           std::abs (basis.at (2, i))) *
          u::m;
        const meters_t d = std::max (
          0.f * u::m, std::abs (displacement_value (centre)[i]) * u::m - half);
        d2 += d * d;
      }
      return d2;
    }
  }

  RayProxy::RayProxy (const render::IndexedMesh& source,
                      const position_t& origin,
                      displacement_t half_extent) {
    const auto vertex = [&] (std::uint32_t i) -> const render::Vertex& {
      return source.vertices[source.indices[i]];
    };
    const meters_t radius =
      std::max ({ x_of (half_extent), y_of (half_extent), z_of (half_extent) });
    const bool wide = radius * 2 > cluster_width;
    const auto outer = outer_vertices (source, origin, half_extent, radius);
    const auto sample = [&] (std::uint32_t i) {
      if (outer.empty ())
        return point (vertex (i));
      return point (source.vertices[outer[source.indices[i]]]);
    };
    // Ignore trim relative to the model's size. Cap the threshold for
    // world-sized batches such as every road sign on the map.
    const meters_t trim = radius * .02f;
    const auto cutoff =
      radius <= cluster_width && radius >= 4.f * u::m ? .025f : .125f;
    const square_meters_t minimum =
      std::min (trim * trim, cutoff * u::m * u::m);
    std::vector<Candidate> candidates;
    for (const auto& run : source.runs) {
      if (!run.state.opaque ())
        continue;
      for (auto i = run.first; i + 2 < run.first + run.count; i += 3) {
        const position_t a = sample (i);
        const displacement_t ab = sample (i + 1) - a;
        const displacement_t ac = sample (i + 2) - a;
        const square_meters_t area =
          .5f *
          length (cross (displacement_value (ab), displacement_value (ac))) *
          u::m * u::m;
        if (!(area > minimum))
          continue;
        std::array<int, 2> cell {};
        if (wide) {
          const displacement_t offset = (ab + ac) / 3.f;
          const auto tile = [] (meters_t offset) {
            return int (
              std::floor ((offset / cluster_width).numerical_value_in (one)));
          };
          cell = { tile (x_of (a) + x_of (offset)),
                   tile (z_of (a) + z_of (offset)) };
        }
        candidates.push_back ({ cell, area, i });
      }
    }
    if (wide)
      std::sort (candidates.begin (), candidates.end (), [] (auto& a, auto& b) {
        return a.cell < b.cell;
      });

    // Limit each locality independently. The largest wall on the map must
    // not evict the door, deck or roof near the viewer. Retain the original
    // openings rather than filling doors and windows with a bounding box.
    const std::size_t limit = face_budget (radius, source.indices.size () / 3);
    for (auto first = candidates.begin (); first != candidates.end ();) {
      const auto end =
        std::find_if (first + 1, candidates.end (), [&] (auto& c) {
          return c.cell != first->cell;
        });
      const auto count = std::min<std::size_t> (end - first, limit);
      const auto last = first + count;
      if (last != end)
        std::nth_element (first, last, end, [] (auto& a, auto& b) {
          return a.area == b.area ? a.first < b.first : a.area > b.area;
        });

      auto lo = components (sample (first->first)), hi = lo;
      for (auto it = first; it != last; ++it)
        for (int j = 0; j < 3; ++j) {
          const auto p = components (sample (it->first + j));
          for (int k = 0; k < 3; ++k) {
            lo[k] = std::min (lo[k], p[k]);
            hi[k] = std::max (hi[k], p[k]);
          }
        }
      std::array<meters_t, 3> centre, half;
      std::array<per_metre_t, 3> scale;
      for (int k = 0; k < 3; ++k) {
        centre[k] = (lo[k] + hi[k]) * .5f;
        half[k] = std::max (centre[k] - lo[k], hi[k] - centre[k]);
        scale[k] = half[k] > 0.f * u::m ? fraction / half[k] : per_metre_t {};
      }
      m_clusters.push_back (
        { at_height (plan_position (centre[0], centre[2]), centre[1]),
          displacement (half[0], half[1], half[2]),
          m_faces.size (),
          count });
      if (m_faces.empty ())
        m_faces.reserve (count);
      for (auto it = first; it != last; ++it) {
        auto& face = m_faces.emplace_back ();
        for (int j = 0; j < 3; ++j) {
          const auto p = components (sample (it->first + j));
          for (int k = 0; k < 3; ++k) {
            const meters_t delta = p[k] - centre[k];
            face.corner[j][k] = std::int16_t (
              std::round ((delta * scale[k]).numerical_value_in (one)));
          }
        }
        const auto a = vertex (it->first).color;
        const auto b = vertex (it->first + 1).color;
        const auto c = vertex (it->first + 2).color;
        face.linear = { tint (a.r, b.r, c.r),
                        tint (a.g, b.g, c.g),
                        tint (a.b, b.b, c.b) };
      }
      first = end;
    }
  }

  RayProxy::RayProxy (std::span<const displacement_t> offsets,
                      std::span<const std::uint16_t> indices,
                      render::PackedRgba8 color) {
    if (indices.empty ())
      return;
    std::array<meters_t, 3> half {};
    for (const auto& offset : offsets)
      for (int k = 0; k < 3; ++k)
        half[k] =
          std::max (half[k], std::abs (displacement_value (offset)[k]) * u::m);
    std::array<per_metre_t, 3> scale;
    for (int k = 0; k < 3; ++k)
      scale[k] = half[k] > 0.f * u::m ? fraction / half[k] : per_metre_t {};
    const std::array<std::uint8_t, 3> linear { tint (color.r, color.r, color.r),
                                               tint (color.g, color.g, color.g),
                                               tint (
                                                 color.b, color.b, color.b) };
    m_faces.resize (indices.size () / 3);
    for (std::size_t i = 0; i < m_faces.size (); ++i) {
      auto& face = m_faces[i];
      face.linear = linear;
      for (int j = 0; j < 3; ++j) {
        const auto& p = displacement_value (offsets[indices[3 * i + j]]);
        for (int k = 0; k < 3; ++k) {
          const meters_t d = p[k] * u::m;
          face.corner[j][k] =
            std::int16_t (std::round ((d * scale[k]).numerical_value_in (one)));
        }
      }
    }
    m_clusters.push_back (
      { {}, displacement (half[0], half[1], half[2]), 0, m_faces.size () });
  }

  void RayGeometry::clear () {
    m_frame = invalid_frame;
    m_nearby.clear ();
    m_positions.clear ();
    m_surfaces.clear ();
  }

  void RayGeometry::begin (std::uint32_t frame_index, const position_t& eye) {
    clear ();
    m_frame = frame_index;
    m_eye = eye;
    m_positions.reserve (max_triangles * 9);
    m_surfaces.reserve (max_triangles);
    m_nearby.reserve (256);
  }

  void RayGeometry::add (const RayProxy& proxy,
                         const render::MeshTransform& model) {
    enqueue (proxy, model, false);
  }

  void RayGeometry::trunk (const position_t& root,
                           const direction_t& axis,
                           meters_t height,
                           meters_t radius,
                           render::ForestSpecies species) {
    if (radius < .075f * u::m || height < 2.f * u::m)
      return;
    // The collider grid visits whole cells. Clip the true distance here,
    // including the height of a stem beneath an elevated camera.
    const displacement_t delta = root - m_eye;
    const auto& up = direction_value (axis);
    const meters_t t = std::clamp (
      -dot (displacement_value (delta), up) * u::m, 0.f * u::m, height);
    const displacement_t closest = delta + along (axis, t);
    const square_meters_t d2 =
      length2 (displacement_value (closest)) * u::m * u::m;
    if (d2 > trunk_reach * trunk_reach)
      return;
    const auto x = normalized (cross (up, Vec3 (0, 0, 1)));
    const auto z = cross (x, up);
    const auto model = Mat4::basis (x * meters_value (radius),
                                    up * meters_value (height),
                                    z * meters_value (radius),
                                    position_value (root));
    enqueue (stem_for (species), { model }, true);
  }

  void RayGeometry::enqueue (const RayProxy& proxy,
                             const render::MeshTransform& model,
                             bool tree) {
    // Rebase before applying the mesh-local transform. Adding a local
    // millimetre to a world coordinate first loses it on an 80 km map.
    const auto relative = model.relative_to (position_value (m_eye));
    for (const auto& cluster : proxy.m_clusters) {
      const auto& half = displacement_value (cluster.half);
      const displacement_t centre = displacement (
        relative.transform_point (position_value (cluster.centre)));
      Mat4 basis = relative;
      for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j)
          basis.set (j, i, relative.at (j, i) * half[j]);
        basis.set (3, i, displacement_value (centre)[i]);
      }
      const square_meters_t d2 = nearest (centre, basis);
      if (d2 > reach * reach)
        continue;
      for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
          basis.set (j, i, basis.at (j, i) / fraction);
      m_nearby.push_back (
        { std::span (proxy.m_faces).subspan (cluster.first, cluster.count),
          basis,
          d2,
          m_nearby.size (),
          tree });
    }
  }

  void RayGeometry::finish () {
    std::sort (m_nearby.begin (), m_nearby.end (), [] (auto& a, auto& b) {
      return a.distance2 == b.distance2 ? a.order < b.order
                                        : a.distance2 < b.distance2;
    });
    std::size_t stems = 0;
    for (const auto& instance : m_nearby) {
      if (instance.tree && ++stems > max_trunks)
        continue;
      if (instance.faces.size () > max_triangles - size ())
        continue; // no partial silhouettes when the scene is full
      for (const auto& face : instance.faces) {
        const auto unpack = [&] (int j) {
          const auto& p = face.corner[j];
          return instance.to_eye.transform_point (
            Vec3 (float (p[0]), float (p[1]), float (p[2])));
        };
        const Vec3 a = unpack (0), b = unpack (1), c = unpack (2);
        // Recompute after posing, including nonuniform and mirrored scales.
        const Vec3 n = cross (b - a, c - a);
        const auto l1 = std::abs (n[0]) + std::abs (n[1]) + std::abs (n[2]);
        if (!(l1 > 0))
          continue;
        const auto oct = [&] (int i) {
          if (n[2] >= 0)
            return n[i] / l1;
          const auto folded = 1.f - std::abs (n[1 - i]) / l1;
          return n[i] < 0 ? -folded : folded;
        };
        const auto& colour = face.linear;
        m_surfaces.push_back ({ oct (0),
                                oct (1),
                                colour[0] + 256.f * colour[1],
                                colour[2] / 255.f });
        m_positions.insert (
          m_positions.end (),
          { a[0], a[1], a[2], b[0], b[1], b[2], c[0], c[1], c[2] });
      }
    }
    m_nearby.clear ();
  }
}
