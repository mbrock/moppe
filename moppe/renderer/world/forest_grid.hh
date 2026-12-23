#pragma once

#include <moppe/render/renderer.hh>
#include <moppe/renderer/core/frustum.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <unordered_map>
#include <vector>

namespace moppe::nhal::detail {
  // Project the camera frustum along the sun's rays. The two sides
  // of the resulting wedge bound every tree that can cast a visible
  // shadow, including trees behind the camera. The four corners
  // suffice because the frustum is convex. If the light looks down
  // the frustum the projection covers the plane and neither side
  // clips anything. Pack offsets relative to the cascade focus.
  using ReceiverPlane = std::array<float, 4>;
  inline std::array<ReceiverPlane, 2> forest_receiver_planes (
    const Mat4& camera, const Mat4& sun, const Vec3& focus_from_eye) {
    const auto row = [] (const Mat4& m, int i) {
      return Vec3 (m.element (i), m.element (i + 4), m.element (i + 8));
    };
    const auto light = cross (row (sun, 0), row (sun, 1));
    const auto front = row (camera, 3);
    const auto x = row (camera, 0);
    const auto y = row (camera, 1);
    const auto corner = [&] (const Vec3& a, const Vec3& b) {
      const auto ray = cross (front + a, front + b);
      return dot (ray, front) < 0 ? -ray : ray;
    };
    const std::array rays {
      corner (x, y), corner (-x, y), corner (x, -y), corner (-x, -y)
    };
    std::array<ReceiverPlane, 2> planes {};
    for (const auto& ray : rays) {
      const auto axis = cross (light, ray);
      if (length (axis) < 1e-10f)
        continue;
      const bool flip = dot (axis, front) < 0;
      const auto n = normalized (flip ? -axis : axis);
      if (std::ranges::all_of (
            rays, [&] (const auto& r) { return dot (n, r) >= -1e-5f; }))
        planes[flip] = { n[0], n[1], n[2], dot (n, focus_from_eye) };
    }
    return planes;
  }

  // Projection along an infinite line also keeps casters downstream
  // of every visible receiver. A real shadow runs in just one direction.
  // For each camera plane facing the sun, moving a receiver towards
  // the light can only take it farther inside the plane.
  inline std::array<ReceiverPlane, 4> forest_caster_planes (
    const Mat4& camera, direction_t sun, const Vec3& focus_from_eye) {
    const auto row = [&] (int i) {
      return Vec3 (
        camera.element (i), camera.element (i + 4), camera.element (i + 8));
    };
    const auto front = row (3);
    std::array<ReceiverPlane, 4> planes {};
    if (length2 (front) < 1e-8f)
      return planes;
    for (int i = 0; i < 4; ++i) {
      const auto axis = row (i / 2);
      const auto face = i % 2 ? front - axis : front + axis;
      if (dot (face, direction_value (sun)) <= 1e-5f)
        continue;
      const auto n = normalized (face);
      planes[i] = { n[0], n[1], n[2], dot (n, focus_from_eye) };
    }
    return planes;
  }

  // Index into the periodic forest records. Each selected block supplies
  // up to 64 contiguous records to one compute workgroup.
  class ForestGrid {
  public:
    using Block = std::array<std::uint32_t, 2>;
    struct Bounds {
      meters_t low = std::numeric_limits<float>::max () * u::m, high = -low;
      meters_t bound {}, crown {};

      void include (const Bounds& other) {
        low = std::min (low, other.low);
        high = std::max (high, other.high);
        bound = std::max (bound, other.bound);
        crown = std::max (crown, other.crown);
      }
      void include (const render::ForestInstance& tree) {
        const meters_t centre = y_of (tree.root) + 0.52f * tree.height;
        include (Bounds { centre,
                          centre,
                          0.55f * tree.height + 1.4f * tree.crown_radius,
                          tree.crown_radius });
      }
    };
    const plan_extent_t& period () const {
      return m_period;
    }
    static float row_length (const Mat4& view, int r) {
      return std::sqrt (view.element (r) * view.element (r) +
                        view.element (4 + r) * view.element (4 + r) +
                        view.element (8 + r) * view.element (8 + r));
    }
    std::vector<std::uint32_t>
    build (std::span<const render::ForestInstance> instances,
           plan_extent_t forest_period) {
      m_streaming = false;
      m_sparse_tiles.clear ();
      m_resident_trees = 0;
      m_period = forest_period;
      m_bounds = {};
      m_tiles.clear ();
      if (instances.empty ())
        return {};
      const auto tile_side = [] (meters_t extent) {
        return std::max (
          1,
          int (std::ceil ((extent / (128.f * u::m)).numerical_value_in (one))));
      };
      const int nx = tile_side (x_of (forest_period));
      const int nz = tile_side (z_of (forest_period));
      m_dimensions = { nx, nz };
      m_tiles.resize (std::size_t (nx) * nz);
      const auto tile_of = [&] (const render::ForestInstance& tree) {
        const auto tile = [] (meters_t at, meters_t period, int n) {
          if (n == 1)
            return 0;
          const proportion_t phase = quantity_cast<proportion> (
            terrain::wrap_coordinate (at, period) / period);
          return std::min (n - 1, int (phase.numerical_value_in (one) * n));
        };
        return tile (x_of (tree.root), x_of (forest_period), nx) +
               nx * tile (z_of (tree.root), z_of (forest_period), nz);
      };
      for (const auto& tree : instances) {
        auto& tile = m_tiles[tile_of (tree)];
        ++tile.count;
        tile.bounds.include (tree);
      }
      std::vector<std::uint32_t> cursor;
      std::uint32_t first = 0;
      for (auto& tile : m_tiles) {
        m_bounds.include (tile.bounds);
        cursor.push_back (first);
        tile.first = first;
        first += tile.count;
      }
      std::vector<std::uint32_t> order (instances.size ());
      for (std::uint32_t i = 0; i < instances.size (); ++i)
        order[cursor[tile_of (instances[i])]++] = i;
      m_resident_trees = std::uint32_t (instances.size ());
      return order;
    }

    void
    init_streaming (plan_extent_t forest_period, int tiles_x, int tiles_z) {
      m_streaming = true;
      m_period = forest_period;
      m_dimensions = { std::max (1, tiles_x), std::max (1, tiles_z) };
      m_tiles.clear ();
      m_sparse_tiles.clear ();
      m_bounds = {};
      m_resident_trees = 0;
    }

    const std::array<int, 2>& dimensions () const {
      return m_dimensions;
    }

    std::uint32_t resident_tree_count () const {
      return m_resident_trees;
    }

    std::size_t resident_tile_count () const {
      return m_streaming ? m_sparse_tiles.size () : m_tiles.size ();
    }

    // A small periodic table in unwrapped tile coordinates. A view
    // transfers to the stand within 1020 m, fewer than nine 128 m
    // tiles in each direction. Both cullers read this same snapshot.
    static constexpr int coverage_side = 32;
    using Coverage = std::array<float, coverage_side * coverage_side>;

    bool loaded (int tx, int tz) const {
      return m_sparse_tiles.contains (tile_key (tx, tz));
    }

    std::array<float, 2> tile_scale () const {
      if (!m_streaming || x_of (m_period) <= 0.f * u::m ||
          z_of (m_period) <= 0.f * u::m)
        return {};
      return { float (m_dimensions[0]) / meters_value (x_of (m_period)),
               float (m_dimensions[1]) / meters_value (z_of (m_period)) };
    }

    Coverage update_coverage (const Vec3& eye, std::uint64_t frame) {
      Coverage result;
      result.fill (1.0f);
      const auto scale = tile_scale ();
      if (scale[0] == 0)
        return result;
      const int cx = int (std::floor (eye[0] * scale[0]));
      const int cz = int (std::floor (eye[2] * scale[1]));
      constexpr int mask = coverage_side - 1;
      for (int z = cz - 10; z <= cz + 10; ++z) {
        const int wz = terrain::wrap_index (z, m_dimensions[1]);
        for (int x = cx - 10; x <= cx + 10; ++x) {
          const int wx = terrain::wrap_index (x, m_dimensions[0]);
          const auto it = m_sparse_tiles.find (tile_key (wx, wz));
          auto& value = result[(z & mask) * coverage_side + (x & mask)];
          if (it == m_sparse_tiles.end ())
            value = 0.0f;
          else if (const auto start = it->second.arrived; start > 0) {
            // Foreground tiles are primed on camera jumps. Once
            // full, stay full even if the camera immediately leaves.
            const int dx = x - cx;
            const int dz = z - cz;
            const auto elapsed = frame - std::min (start, frame);
            constexpr unsigned fade_frames = 18;
            if (dx * dx + dz * dz <= 5 || elapsed + 1 >= fade_frames)
              it->second.arrived = 0;
            else
              value = float (elapsed + 1) / fade_frames;
          }
        }
      }
      return result;
    }

    void set_tile (int tx,
                   int tz,
                   std::span<const Block> blocks,
                   std::uint32_t count,
                   const Bounds& bounds,
                   std::uint64_t arrived = 0) {
      if (!m_streaming)
        return;
      if (count && blocks.empty ()) {
        evict_tile (tx, tz);
        return;
      }
      const int wx = terrain::wrap_index (tx, m_dimensions[0]);
      const int wz = terrain::wrap_index (tz, m_dimensions[1]);
      const std::uint64_t key = tile_key (wx, wz);
      const auto existing = m_sparse_tiles.find (key);
      bool replaced = false;
      if (existing != m_sparse_tiles.end ()) {
        m_resident_trees -= existing->second.count;
        replaced = true;
      }
      // A loaded clearing deliberately has no trees. It still retires
      // the stand, unlike a tile that has not arrived yet.
      Tile tile;
      tile.arrived = arrived;
      tile.count = count;
      tile.blocks.assign (blocks.begin (), blocks.end ());
      tile.bounds = bounds;
      m_sparse_tiles[key] = std::move (tile);
      m_resident_trees += count;
      if (replaced) {
        recompute_bounds ();
      } else if (count) {
        m_bounds.include (bounds);
      }
    }

    void evict_tile (int tx, int tz) {
      if (!m_streaming)
        return;
      const int wx = terrain::wrap_index (tx, m_dimensions[0]);
      const int wz = terrain::wrap_index (tz, m_dimensions[1]);
      const auto existing = m_sparse_tiles.find (tile_key (wx, wz));
      if (existing == m_sparse_tiles.end ())
        return;
      m_resident_trees -= existing->second.count;
      m_sparse_tiles.erase (existing);
      recompute_bounds ();
    }

    void visible_blocks (const Mat4& view,
                         const position_t& camera,
                         pixels_t height,
                         bool shadow,
                         std::vector<Block>& blocks,
                         bool all_tiles = false,
                         meters_t max_distance = {}) const {
      blocks.clear ();
      const auto& eye = position_value (camera);
      // Enumerate only tiles within the greatest possible pixel reach.
      // Orthographic shadow maps cover a finite box in all three axes.
      const auto clip = [&] (int r, const Vec3& p) {
        return view.element (r) * p[0] + view.element (4 + r) * p[1] +
               view.element (8 + r) * p[2] + view.element (12 + r);
      };
      if (m_streaming ? !m_resident_trees : m_tiles.empty ())
        return;
      const float rx = row_length (view, 0), ry = row_length (view, 1),
                  rw = row_length (view, 3);
      const float rz = row_length (view, 2);
      const auto [sx, sy] = core::frustum_radius_scale (view);
      // With a stand the shader transfers every size of tree inside
      // the same distance. The old four-pixel cutoff could drop an
      // entire tile of small crowns before their replacements appeared.
      const auto crown_reach = [&] (meters_t crown) -> meters_t {
        return max_distance > 0.0f * u::m
                 ? max_distance
                 : crown * ry * height / (1.35f * u::px);
      };
      const meters_t radius =
        crown_reach (m_bounds.crown) + m_bounds.bound + one_meter;
      std::array<meters_t, 2> reach { radius, radius };
      if (shadow) {
        const meters_t depth_bound = ((1 + std::abs (clip (0, eye))) / rx +
                                      (1 + std::abs (clip (1, eye))) / ry +
                                      (1 + std::abs (clip (2, eye))) / rz) *
                                       u::m +
                                     m_bounds.bound + one_meter;
        reach.fill (depth_bound);
        // Intersect the orthographic frustum with the forest's height range.
        // The inverse of its two horizontal rows bounds x and z separately.
        // Near a horizontal sun the finite depth bound still applies.
        const float a = view.element (0), b = view.element (8);
        const float c = view.element (1), d = view.element (9);
        const float det = std::abs (a * d - b * c);
        if (det > 1e-5f * rx * ry) {
          const meters_t dy = std::max (abs (m_bounds.low - y_of (camera)),
                                        abs (m_bounds.high - y_of (camera)));
          const float u = 1 + std::abs (clip (0, eye)) +
                          std::abs (view.element (4)) * meters_value (dy) +
                          rx * meters_value (m_bounds.bound);
          const float v = 1 + std::abs (clip (1, eye)) +
                          std::abs (view.element (5)) * meters_value (dy) +
                          ry * meters_value (m_bounds.bound);
          reach[0] = std::min (
            depth_bound,
            ((std::abs (d) * u + std::abs (b) * v) / det + 1) * one_meter);
          reach[1] = std::min (
            depth_bound,
            ((std::abs (c) * u + std::abs (a) * v) / det + 1) * one_meter);
        }
      }
      const std::array periods { x_of (m_period), z_of (m_period) };
      const bool all =
        all_tiles || periods[0] <= 0.f * u::m || periods[1] <= 0.f * u::m;
      std::array<int, 2> start {}, span = m_dimensions;
      meters_t step[2] {};
      for (int axis = 0; axis < 2; ++axis) {
        const meters_t period = periods[axis];
        step[axis] = period / span[axis];
        if (!all && 2 * reach[axis] < period) {
          const meters_t at =
            terrain::wrap_coordinate (eye[2 * axis] * u::m, period);
          const auto index = [&] (meters_t edge) {
            return int (
              std::floor ((edge / step[axis]).numerical_value_in (one)));
          };
          start[axis] = index (at - reach[axis]);
          span[axis] =
            std::min (span[axis], index (at + reach[axis]) - start[axis] + 1);
        }
      }
      for (int j = 0; j < span[1]; ++j) {
        const int z = terrain::wrap_index (start[1] + j, m_dimensions[1]);
        for (int i = 0; i < span[0]; ++i) {
          const int x = terrain::wrap_index (start[0] + i, m_dimensions[0]);
          const Tile* tile_ptr = nullptr;
          if (m_streaming) {
            const auto found = m_sparse_tiles.find (tile_key (x, z));
            if (found != m_sparse_tiles.end () && found->second.count)
              tile_ptr = &found->second;
          } else {
            const auto& dense = m_tiles[x + z * m_dimensions[0]];
            if (dense.count)
              tile_ptr = &dense;
          }
          if (!tile_ptr)
            continue;
          const auto& tile = *tile_ptr;
          if (!all) {
            const Bounds& bounds = tile.bounds;
            const meters_t cx = terrain::nearest_image (
              (x + .5f) * step[0], x_of (camera), periods[0]);
            const meters_t cz = terrain::nearest_image (
              (z + .5f) * step[1], z_of (camera), periods[1]);
            const meters_t cy = (bounds.low + bounds.high) * .5f;
            const Vec3 centre (
              meters_value (cx), meters_value (cy), meters_value (cz));
            const meters_t tile_radius =
              one_meter + bounds.bound +
              .5f * hypot (step[0], step[1], bounds.high - bounds.low);
            const auto visible = [&] (const Vec3& p) {
              const float radius = meters_value (tile_radius);
              const float w = clip (3, p);
              const auto pad_x = radius * sx.numerical_value_in (one);
              const auto pad_y = radius * sy.numerical_value_in (one);
              if (w + radius * (1 + rw) < 0 ||
                  std::abs (clip (0, p)) > w + pad_x ||
                  std::abs (clip (1, p)) > w + pad_y)
                return false;
              if (shadow)
                return clip (2, p) >= -rz * radius &&
                       clip (2, p) <= w + (rw + rz) * radius;
              return length (p - eye) * u::m <=
                     tile_radius + crown_reach (bounds.crown);
            };
            // At an antipode different trees in one tile can choose
            // different nearest images. Test each possible image once.
            if (!visible (centre)) {
              Vec3 alternate = centre;
              for (int d = 0; d < 2; ++d) {
                const int axis = 2 * d;
                const meters_t delta = (centre[axis] - eye[axis]) * u::m;
                if (2 * abs (delta) + step[d] >= periods[d])
                  alternate[axis] -= std::copysign (meters_value (periods[d]),
                                                    meters_value (delta));
              }
              const bool x = alternate[0] != centre[0];
              const bool z = alternate[2] != centre[2];
              if (!((x || z) && visible (alternate)) &&
                  !(x && z &&
                    (visible (Vec3 (centre[0], centre[1], alternate[2])) ||
                     visible (Vec3 (alternate[0], centre[1], centre[2])))))
                continue;
            }
          }
          if (m_streaming) {
            blocks.insert (
              blocks.end (), tile.blocks.begin (), tile.blocks.end ());
          } else {
            for (std::uint32_t n = 0; n < tile.count; n += 64)
              blocks.push_back (
                { tile.first + n, std::min (64u, tile.count - n) });
          }
        }
      }
    }

    std::vector<Block> visible_blocks (const Mat4& view,
                                       const position_t& eye,
                                       pixels_t height,
                                       bool shadow,
                                       bool all_tiles = false,
                                       meters_t max_distance = {}) const {
      std::vector<Block> blocks;
      visible_blocks (
        view, eye, height, shadow, blocks, all_tiles, max_distance);
      return blocks;
    }

  private:
    static std::uint64_t tile_key (int x, int z) {
      return (static_cast<std::uint64_t> (static_cast<std::uint32_t> (x))
              << 32) |
             static_cast<std::uint32_t> (z);
    }

    void recompute_bounds () {
      m_bounds = {};
      for (const auto& [key, tile] : m_sparse_tiles) {
        if (!tile.count)
          continue;
        m_bounds.include (tile.bounds);
      }
    }

    struct Tile {
      std::uint32_t first = 0, count = 0;
      std::uint64_t arrived = 0;
      std::vector<Block> blocks;
      Bounds bounds;
    };
    bool m_streaming = false;
    plan_extent_t m_period {};
    std::array<int, 2> m_dimensions {};
    std::vector<Tile> m_tiles;
    std::unordered_map<std::uint64_t, Tile> m_sparse_tiles;
    std::uint32_t m_resident_trees = 0;
    Bounds m_bounds;
  };
}
