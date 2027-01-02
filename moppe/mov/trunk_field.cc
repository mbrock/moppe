#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <map>
#include <optional>
#include <unordered_map>

#include <box3d/box3d.h>

namespace moppe {
  namespace mov {
    namespace {
      // Separate living trees from other capsules such as pillars or
      // boulders. Every ordinary Box3D query still accepts both.
      constexpr std::uint64_t forest_category = 1u << 1;
      constexpr meters_t target_cell = 32.0f * u::m;
      // Cells within this reach of the focus are resident; a cell leaves only
      // once it is a further cell away, so a rider on a border does not churn.
      constexpr meters_t resident_reach = 96.0f * u::m;

      std::int64_t cell_key (int x, int z) {
        return (static_cast<std::int64_t> (x) << 32) ^
               static_cast<std::uint32_t> (z);
      }

      int wrap (int value, int count) {
        const int r = value % count;
        return r < 0 ? r + count : r;
      }

      bool gather_plane (b3ShapeId,
                         const b3PlaneResult* planes,
                         int count,
                         void* context) {
        auto& out = *static_cast<CollisionPlaneBuffer*> (context);
        for (int i = 0; i < count; ++i)
          out.push_back ({ planes[i].plane, FLT_MAX, 0.0f, true });
        return true;
      }

      bool finite_b3 (const b3Vec3& v) {
        return std::isfinite (v.x) && std::isfinite (v.y) &&
               std::isfinite (v.z);
      }

      bool gather_mover_plane (b3ShapeId,
                               const b3PlaneResult* planes,
                               int count,
                               void* context) {
        auto& out = *static_cast<std::vector<MoverPlane>*> (context);
        for (int i = 0; i < count; ++i) {
          if (finite_b3 (planes[i].plane.normal) &&
              std::isfinite (planes[i].plane.offset))
            out.push_back ({ unit_direction (from_b3 (planes[i].plane.normal)),
                             planes[i].plane.offset * u::m });
        }
        return true;
      }
    }

    struct TrunkField::Impl {
      struct TileCellBucket {
        std::uint64_t tile_key = 0;
        std::vector<Trunk> trunks;
      };

      b3WorldId world = b3_nullWorldId;
      std::vector<Trunk> trunks;
      std::uint64_t box_revision = 0;
      std::uint64_t revision = 0, reset = 0;
      // Keep the stamp when the last obstacle leaves a cell: patches may
      // still hold its old geometry.
      std::unordered_map<std::int64_t, std::uint64_t> changed;
      // Wrapped cell -> indices of static trunks rooted in it.
      std::unordered_map<std::int64_t, std::vector<std::uint32_t>> cells;
      // Keep boxes in publication order in each cell. Map entries have
      // stable addresses across rehashes; nullptr marks appended boxes
      // without reserving any caller's tile key.
      using BoxFootprint = std::vector<std::int64_t>;
      struct CellBox {
        SolidBox box;
        const BoxFootprint* owner;
      };
      std::unordered_map<std::uint64_t, BoxFootprint> box_footprints;
      std::unordered_map<std::int64_t, std::vector<CellBox>> box_cells;
      // A tile may span several cells or straddle a seam. Keep its local
      // BVH intact and put one body per intersecting image in each world.
      struct Rock {
        position_t origin;
        std::shared_ptr<const b3MeshData> mesh;
        int x0, x1, z0, z1;
        std::vector<b3BodyId> resident;

        void unload () {
          for (auto body : resident)
            b3DestroyBody (body);
          resident.clear ();
        }
      };
      std::map<std::uint64_t, Rock> rocks;
      std::optional<plan_position_t> rock_focus;
      // Wrapped cell -> streamed tile buckets rooted in it.
      std::unordered_map<std::int64_t, std::vector<TileCellBucket>> tile_cells;
      // Streamed tile key -> wrapped cell keys touched by that tile.
      std::unordered_map<std::uint64_t, std::vector<std::int64_t>>
        tile_footprint;
      // Harvestable tree_index -> (tile_key, wrapped cell key) for O(1) remove.
      std::unordered_map<std::uint32_t, std::pair<std::uint64_t, std::int64_t>>
        dynamic_tree_cell;
      std::size_t dynamic_trunk_count = 0;
      // Unwrapped cell around the focus -> its static body.
      std::unordered_map<std::int64_t, b3BodyId> resident;
      int cells_x = 1, cells_z = 1;
      meters_t cell_x = target_cell, cell_z = target_cell;
      bool wraps = false;
      plan_extent_t period {};

      Impl () {
        b3WorldDef def = b3DefaultWorldDef ();
        def.gravity = { 0.0f, 0.0f, 0.0f };
        world = b3CreateWorld (&def);
      }

      ~Impl () {
        b3DestroyWorld (world);
      }

      void
      visit (const position_t& centre, meters_t reach, const auto& emit) const;

      void clear_resident () {
        for (const auto& [key, body] : resident)
          b3DestroyBody (body);
        resident.clear ();
      }

      int cell_index (meters_t coordinate, meters_t size) const {
        if (!std::isfinite (meters_value (coordinate)) ||
            !std::isfinite (meters_value (size)) || !(size > 0.0f * u::m))
          return 0;
        return static_cast<int> (std::floor (std::clamp (
          double (meters_value (coordinate)) / double (meters_value (size)),
          -1e8,
          1e8)));
      }

      // Builders work in a continuous local frame. A floor or a post
      // may straddle a seam even if the building origin lies in [0,L).
      // Both the stored centre and its index must belong to the same
      // copy. The resident body or the gatherer adds the image shift.
      void canonicalize (position_t& p) const {
        if (!wraps || (x_of (p) >= meters_t {} && x_of (p) < x_of (period) &&
                       z_of (p) >= meters_t {} && z_of (p) < z_of (period)))
          return;
        if (finite_b3 (to_b3 (p)))
          p = at_height (terrain::wrap (plan (p), period), y_of (p));
      }

      void index_trunks (std::uint32_t first) {
        for (auto i = first; i < trunks.size (); ++i) {
          canonicalize (trunks[i].root);
          cells[wrapped_cell_key (trunks[i])].push_back (i);
        }
      }

      std::int64_t wrapped_cell_key (meters_t px, meters_t pz) const {
        int x = cell_index (px, cell_x);
        int z = cell_index (pz, cell_z);
        if (wraps) {
          x = wrap (x, cells_x);
          z = wrap (z, cells_z);
        }
        return cell_key (x, z);
      }

      std::int64_t wrapped_cell_key (const Trunk& trunk) const {
        return wrapped_cell_key (x_of (trunk.root), z_of (trunk.root));
      }

      std::int64_t wrapped_cell_key (const SolidBox& box) const {
        return wrapped_cell_key (x_of (box.center), z_of (box.center));
      }

      void stamp (const Rock& rock) {
        for (int z = rock.z0; z <= rock.z1; ++z)
          for (int x = rock.x0; x <= rock.x1; ++x)
            changed[cell_key (wraps ? wrap (x, cells_x) : x,
                              wraps ? wrap (z, cells_z) : z)] = revision;
      }

      void place (const Rock& rock,
                  plan_position_t at,
                  meters_t reach,
                  b3WorldId target,
                  const b3ShapeDef& shape,
                  auto emit) const {
        // Image i intersects iff lo + i * count <= last and
        // hi + i * count >= first. Round down even for negative cells.
        const auto images =
          [&] (meters_t p, meters_t size, int count, int lo, int hi) {
            const int first = cell_index (p - reach, size);
            const int last = cell_index (p + reach, size);
            if (!wraps)
              return std::pair { 0, lo <= last && hi >= first ? 0 : -1 };
            const auto down = [count] (int n) {
              return (n - wrap (n, count)) / count;
            };
            return std::pair { -down (hi - first), down (last - lo) };
          };
        const auto [x0, x1] =
          images (x_of (at), cell_x, cells_x, rock.x0, rock.x1);
        const auto [z0, z1] =
          images (z_of (at), cell_z, cells_z, rock.z0, rock.z1);
        for (int z = z0; z <= z1; ++z)
          for (int x = x0; x <= x1; ++x) {
            b3BodyDef def = b3DefaultBodyDef ();
            def.position = b3OffsetPos (world_point (rock.origin),
                                        { meters_value (x * x_of (period)),
                                          0.f,
                                          meters_value (z * z_of (period)) });
            const auto body = b3CreateBody (target, &def);
            b3CreateMeshShape (body, &shape, rock.mesh.get (), b3Vec3_one);
            emit (body);
          }
      }

      void focus_rock (Rock& rock) {
        rock.unload ();
        if (rock_focus)
          place (rock,
                 *rock_focus,
                 resident_reach + std::max (cell_x, cell_z),
                 world,
                 b3DefaultShapeDef (),
                 [&] (b3BodyId body) { rock.resident.push_back (body); });
      }

      void make_resident (int x, int z) {
        const int wx = wraps ? wrap (x, cells_x) : x;
        const int wz = wraps ? wrap (z, cells_z) : z;
        const std::int64_t wkey = cell_key (wx, wz);
        const auto found = cells.find (wkey);
        const auto dyn = tile_cells.find (wkey);
        const auto bfound = box_cells.find (wkey);
        const bool has_static =
          found != cells.end () && !found->second.empty ();
        const bool has_dyn = dyn != tile_cells.end () && !dyn->second.empty ();
        const bool has_boxes =
          bfound != box_cells.end () && !bfound->second.empty ();
        if (!has_static && !has_dyn && !has_boxes)
          return;
        // Keep the shape geometry cell-local. The body carries both the
        // cell origin and the translation to the active torus image.
        const position_t origin =
          at_height (plan_position (wx * cell_x, wz * cell_z), 0.0f * u::m);
        b3BodyDef body_def = b3DefaultBodyDef ();
        body_def.type = b3_staticBody;
        body_def.position = b3OffsetPos (world_point (origin),
                                         { meters_value ((x - wx) * cell_x),
                                           0.0f,
                                           meters_value ((z - wz) * cell_z) });
        const b3BodyId body = b3CreateBody (world, &body_def);
        b3ShapeDef shape_def = b3DefaultShapeDef ();
        const auto add_capsule = [&] (const Trunk& trunk) {
          if (!(trunk.radius > 0.0f * u::m) ||
              !std::isfinite (meters_value (trunk.radius)) ||
              !std::isfinite (meters_value (trunk.height)) ||
              !finite_b3 (to_b3 (trunk.root)) ||
              !finite_b3 (to_b3 (trunk.axis)))
            return;
          b3Capsule capsule;
          const displacement_t root = trunk.root - origin;
          capsule.center1 = to_b3 (root + along (trunk.axis, trunk.radius));
          capsule.center2 = to_b3 (root + along (trunk.axis, trunk.height));
          capsule.radius = meters_value (trunk.radius);
          auto definition = shape_def;
          if (trunk.tree_index != Trunk::no_tree)
            definition.filter.categoryBits = forest_category;
          b3CreateCapsuleShape (body, &definition, &capsule);
        };
        if (has_static)
          for (const std::uint32_t index : found->second)
            add_capsule (trunks[index]);
        if (has_dyn)
          for (const TileCellBucket& bucket : dyn->second)
            for (const Trunk& trunk : bucket.trunks)
              add_capsule (trunk);
        if (has_boxes) {
          for (const CellBox& entry : bfound->second) {
            const SolidBox& box = entry.box;
            const Vec3 he = extent_value (box.half_extents);
            if (!(he[0] > 0.0f && he[1] > 0.0f && he[2] > 0.0f) ||
                !finite_b3 (to_b3 (box.center)) || !finite_b3 (to_b3 (he)))
              continue;
            const b3Matrix3 basis { to_b3 (box.x_axis),
                                    to_b3 (box.y_axis),
                                    to_b3 (box.z_axis) };
            const b3Quat turn = b3NormalizeQuat (b3MakeQuatFromMatrix (&basis));
            const displacement_t local_center = box.center - origin;
            const b3BoxHull hull = b3MakeTransformedBoxHull (
              he[0], he[1], he[2], { to_b3 (local_center), turn });
            b3CreateHullShape (body, &shape_def, &hull.base);
          }
        }
        resident.emplace (cell_key (x, z), body);
      }

      void refresh_wrapped_cells (std::span<const std::int64_t> touched) {
        if (touched.empty ())
          return;
        ++revision;
        for (const auto key : touched)
          changed[key] = revision;
        std::vector<std::pair<int, int>> refresh;
        for (const auto& [key, body] : resident) {
          const int rx = static_cast<int> (key >> 32);
          const int rz = static_cast<int> (static_cast<std::int32_t> (key));
          const int wx = wraps ? wrap (rx, cells_x) : rx;
          const int wz = wraps ? wrap (rz, cells_z) : rz;
          const std::int64_t wkey = cell_key (wx, wz);
          if (std::ranges::find (touched, wkey) != touched.end ())
            refresh.emplace_back (rx, rz);
        }
        for (const auto& [rx, rz] : refresh) {
          const std::int64_t key = cell_key (rx, rz);
          const auto it = resident.find (key);
          if (it != resident.end ()) {
            b3DestroyBody (it->second);
            resident.erase (it);
          }
          make_resident (rx, rz);
        }
      }

      void remove_tile_buckets (std::uint64_t tile_key,
                                std::vector<std::int64_t>& touched) {
        const auto fp = tile_footprint.find (tile_key);
        if (fp == tile_footprint.end ())
          return;
        for (const std::int64_t wkey : fp->second) {
          touched.push_back (wkey);
          const auto cit = tile_cells.find (wkey);
          if (cit == tile_cells.end ())
            continue;
          auto& buckets = cit->second;
          for (auto bit = buckets.begin (); bit != buckets.end ();) {
            if (bit->tile_key == tile_key) {
              dynamic_trunk_count -= bit->trunks.size ();
              for (const Trunk& tr : bit->trunks)
                if (tr.tree_index != Trunk::no_tree)
                  dynamic_tree_cell.erase (tr.tree_index);
              bit = buckets.erase (bit);
            } else {
              ++bit;
            }
          }
          if (buckets.empty ())
            tile_cells.erase (cit);
        }
        tile_footprint.erase (fp);
      }
    };

    TrunkField::TrunkField () : m_impl (std::make_unique<Impl> ()) {
      m_scenery = m_impl->world;
    }
    TrunkField::~TrunkField () = default;

    void TrunkField::set_trunks (std::vector<Trunk> trunks,
                                 const plan_extent_t& period) {
      Impl& m = *m_impl;
      m.clear_resident ();
      m.rock_focus.reset ();
      for (auto& [key, rock] : m.rocks)
        rock.unload ();
      m.rocks.clear ();
      m.cells.clear ();
      m.box_cells.clear ();
      m.box_footprints.clear ();
      m.tile_cells.clear ();
      m.tile_footprint.clear ();
      m.dynamic_tree_cell.clear ();
      m.dynamic_trunk_count = 0;
      m.trunks = std::move (trunks);
      m.period = period;
      ++m.box_revision;
      m.changed.clear ();
      m.reset = ++m.revision;
      const meters_t period_x = plan_value (period).x () * u::m;
      const meters_t period_z = plan_value (period).z () * u::m;
      m.wraps = std::isfinite (meters_value (period_x)) &&
                std::isfinite (meters_value (period_z)) &&
                period_x > 0.0f * u::m && period_z > 0.0f * u::m;
      if (m.wraps) {
        m.cells_x = std::max (
          1,
          static_cast<int> ((period_x / target_cell).numerical_value_in (one)));
        m.cells_z = std::max (
          1,
          static_cast<int> ((period_z / target_cell).numerical_value_in (one)));
        m.cell_x = period_x / m.cells_x;
        m.cell_z = period_z / m.cells_z;
      } else {
        m.cell_x = m.cell_z = target_cell;
      }
      m.index_trunks (0);
    }

    void TrunkField::append_trunks (std::span<const Trunk> extra) {
      if (extra.empty ())
        return;
      Impl& m = *m_impl;
      m.clear_resident ();
      const auto first = static_cast<std::uint32_t> (m.trunks.size ());
      m.trunks.insert (m.trunks.end (), extra.begin (), extra.end ());
      m.index_trunks (first);
      ++m.revision;
      for (auto i = first; i < m.trunks.size (); ++i)
        m.changed[m.wrapped_cell_key (m.trunks[i])] = m.revision;
    }

    void TrunkField::append_boxes (std::span<const SolidBox> extra) {
      if (extra.empty ())
        return;
      Impl& m = *m_impl;
      m.clear_resident ();
      ++m.revision;
      for (SolidBox box : extra) {
        m.canonicalize (box.center);
        const auto key = m.wrapped_cell_key (box);
        m.box_cells[key].push_back ({ box, nullptr });
        m.changed[key] = m.revision;
      }
      ++m.box_revision;
    }

    void TrunkField::set_tile_rock (std::uint64_t key,
                                    position_t origin,
                                    std::span<const displacement_t> vertices,
                                    std::span<const std::uint32_t> indices) {
      Impl& m = *m_impl;
      std::shared_ptr<const b3MeshData> mesh;
      if (!indices.empty () && indices.size () % 3 == 0 &&
          finite_b3 (to_b3 (origin)) &&
          std::ranges::all_of (indices,
                               [&] (auto i) { return i < vertices.size (); })) {
        std::vector<b3Vec3> points;
        points.reserve (vertices.size ());
        for (const auto& v : vertices)
          points.push_back (to_b3 (v));
        std::vector<std::int32_t> faces (indices.begin (), indices.end ());
        b3MeshDef def {};
        def.vertices = points.data ();
        def.vertexCount = int (points.size ());
        def.indices = faces.data ();
        def.triangleCount = int (faces.size () / 3);
        def.identifyEdges = true;
        if (std::ranges::all_of (points, finite_b3))
          if (auto* data = b3CreateMesh (&def, nullptr, 0))
            mesh.reset (data, b3DestroyMesh);
      }
      const auto old = m.rocks.find (key);
      if (!mesh && old == m.rocks.end ())
        return;
      ++m.revision;
      if (old != m.rocks.end ()) {
        m.stamp (old->second);
        old->second.unload ();
        m.rocks.erase (old);
      }
      if (!mesh)
        return;
      const auto& bounds = mesh->bounds;
      auto& rock = m.rocks[key];
      rock = {
        origin,
        mesh,
        m.cell_index (x_of (origin) + bounds.lowerBound.x * u::m, m.cell_x),
        m.cell_index (x_of (origin) + bounds.upperBound.x * u::m, m.cell_x),
        m.cell_index (z_of (origin) + bounds.lowerBound.z * u::m, m.cell_z),
        m.cell_index (z_of (origin) + bounds.upperBound.z * u::m, m.cell_z),
        {}
      };
      m.stamp (rock);
      m.focus_rock (rock);
    }

    void TrunkField::add_rocks (b3WorldId world,
                                const b3ShapeDef& shape,
                                plan_position_t at,
                                meters_t reach,
                                std::vector<RockBody>& bodies) const {
      for (const auto& [key, rock] : m_impl->rocks)
        m_impl->place (rock, at, reach, world, shape, [&] (b3BodyId body) {
          bodies.push_back ({ body, rock.mesh });
        });
    }

    void TrunkField::set_tile_boxes (std::uint64_t tile_key,
                                     std::span<const SolidBox> tile_boxes) {
      Impl& m = *m_impl;
      if (tile_boxes.empty () && !m.box_footprints.contains (tile_key))
        return;
      auto& footprint = m.box_footprints[tile_key];
      Impl::BoxFootprint touched;
      touched.reserve (footprint.size () + tile_boxes.size ());
      for (const auto key : footprint) {
        touched.push_back (key);
        std::erase_if (m.box_cells.at (key), [&] (const Impl::CellBox& entry) {
          return entry.owner == &footprint;
        });
      }
      footprint.clear ();
      for (SolidBox box : tile_boxes) {
        m.canonicalize (box.center);
        const auto key = m.wrapped_cell_key (box);
        m.box_cells[key].push_back ({ box, &footprint });
        footprint.push_back (key);
      }
      // Reuse cell storage when a moving box stays in the same cell.
      for (const auto key : touched)
        if (const auto it = m.box_cells.find (key); it->second.empty ())
          m.box_cells.erase (it);
      std::ranges::sort (footprint);
      footprint.erase (std::unique (footprint.begin (), footprint.end ()),
                       footprint.end ());
      touched.insert (touched.end (), footprint.begin (), footprint.end ());
      if (footprint.empty ())
        m.box_footprints.erase (tile_key);
      ++m.box_revision;
      m.refresh_wrapped_cells (touched);
    }

    void TrunkField::set_tile_trunks (std::uint64_t tile_key,
                                      std::span<const Trunk> tile_trunks) {
      Impl& m = *m_impl;
      std::vector<std::int64_t> touched;
      m.remove_tile_buckets (tile_key, touched);
      if (!tile_trunks.empty ()) {
        std::unordered_map<std::int64_t, std::vector<Trunk>> grouped;
        for (Trunk tr : tile_trunks) {
          m.canonicalize (tr.root);
          const std::int64_t wkey = m.wrapped_cell_key (tr);
          grouped[wkey].push_back (tr);
          if (tr.tree_index != Trunk::no_tree)
            m.dynamic_tree_cell[tr.tree_index] = { tile_key, wkey };
        }
        std::vector<std::int64_t> footprint;
        footprint.reserve (grouped.size ());
        for (auto& [wkey, list] : grouped) {
          m.dynamic_trunk_count += list.size ();
          footprint.push_back (wkey);
          touched.push_back (wkey);
          m.tile_cells[wkey].push_back ({ tile_key, std::move (list) });
        }
        m.tile_footprint.emplace (tile_key, std::move (footprint));
      }
      std::ranges::sort (touched);
      touched.erase (std::unique (touched.begin (), touched.end ()),
                     touched.end ());
      m.refresh_wrapped_cells (touched);
    }

    void TrunkField::evict_tile_trunks (std::uint64_t tile_key) {
      Impl& m = *m_impl;
      std::vector<std::int64_t> touched;
      m.remove_tile_buckets (tile_key, touched);
      m.refresh_wrapped_cells (touched);
    }

    bool TrunkField::remove_tree (std::uint32_t tree_index) {
      if (tree_index == Trunk::no_tree)
        return false;
      Impl& m = *m_impl;
      if (const auto dyn = m.dynamic_tree_cell.find (tree_index);
          dyn != m.dynamic_tree_cell.end ()) {
        const std::uint64_t tile_key = dyn->second.first;
        const std::int64_t wkey = dyn->second.second;
        m.dynamic_tree_cell.erase (dyn);
        bool removed = false;
        if (const auto cit = m.tile_cells.find (wkey);
            cit != m.tile_cells.end ()) {
          auto& buckets = cit->second;
          for (auto bit = buckets.begin (); bit != buckets.end (); ++bit) {
            if (bit->tile_key != tile_key)
              continue;
            const std::size_t before = bit->trunks.size ();
            std::erase_if (bit->trunks, [tree_index] (const Trunk& tr) {
              return tr.tree_index == tree_index;
            });
            if (bit->trunks.size () < before) {
              m.dynamic_trunk_count -= (before - bit->trunks.size ());
              removed = true;
            }
            if (bit->trunks.empty ())
              buckets.erase (bit);
            break;
          }
          if (buckets.empty ())
            m.tile_cells.erase (cit);
        }
        if (removed) {
          const std::array<std::int64_t, 1> one_cell { wkey };
          m.refresh_wrapped_cells (one_cell);
        }
        return removed;
      }
      std::size_t slot = m.trunks.size ();
      if (tree_index < m.trunks.size () &&
          m.trunks[tree_index].tree_index == tree_index) {
        slot = tree_index;
      } else {
        for (std::size_t i = 0; i < m.trunks.size (); ++i) {
          if (m.trunks[i].tree_index == tree_index) {
            slot = i;
            break;
          }
        }
      }
      if (slot >= m.trunks.size ())
        return false;
      const plan_position_t root = plan (m.trunks[slot].root);
      int cx = m.cell_index (x_of (root), m.cell_x);
      int cz = m.cell_index (z_of (root), m.cell_z);
      if (m.wraps) {
        cx = wrap (cx, m.cells_x);
        cz = wrap (cz, m.cells_z);
      }
      const std::int64_t wkey = cell_key (cx, cz);
      const auto found = m.cells.find (wkey);
      if (found != m.cells.end ()) {
        auto& list = found->second;
        std::erase (list, static_cast<std::uint32_t> (slot));
        if (list.empty ())
          m.cells.erase (found);
      }
      m.trunks[slot].tree_index = Trunk::no_tree;
      m.trunks[slot].height = 0.0f * u::m;
      m.trunks[slot].radius = 0.0f * u::m;
      const std::array<std::int64_t, 1> one_cell { wkey };
      m.refresh_wrapped_cells (one_cell);
      return true;
    }

    void TrunkField::focus (const position_t& centre) {
      Impl& m = *m_impl;
      const plan_position_t at = plan (centre);
      if (!std::isfinite (meters_value (x_of (at))) ||
          !std::isfinite (meters_value (z_of (at))))
        return;
      const int cx = m.cell_index (x_of (at), m.cell_x);
      const int cz = m.cell_index (z_of (at), m.cell_z);
      if (!m.rock_focus ||
          cx != m.cell_index (x_of (*m.rock_focus), m.cell_x) ||
          cz != m.cell_index (z_of (*m.rock_focus), m.cell_z)) {
        m.rock_focus = at;
        for (auto& [key, rock] : m.rocks)
          m.focus_rock (rock);
      }
      if (m.trunks.empty () && m.dynamic_trunk_count == 0 &&
          m.box_cells.empty ())
        return;
      const int reach_x = static_cast<int> (
        std::ceil ((resident_reach / m.cell_x).numerical_value_in (one)));
      const int reach_z = static_cast<int> (
        std::ceil ((resident_reach / m.cell_z).numerical_value_in (one)));
      for (auto it = m.resident.begin (); it != m.resident.end ();) {
        const int x = static_cast<int> (it->first >> 32);
        const int z = static_cast<std::int32_t> (it->first & 0xffffffff);
        if (std::abs (x - cx) > reach_x + 1 ||
            std::abs (z - cz) > reach_z + 1) {
          b3DestroyBody (it->second);
          it = m.resident.erase (it);
        } else {
          ++it;
        }
      }
      for (int z = cz - reach_z; z <= cz + reach_z; ++z)
        for (int x = cx - reach_x; x <= cx + reach_x; ++x)
          if (!m.resident.contains (cell_key (x, z)))
            m.make_resident (x, z);
    }

    TrunkContact TrunkField::collide (const position_t& bottom,
                                      const position_t& top,
                                      meters_t radius) const {
      TrunkContact contact;
      if (!(radius > 0.0f * u::m) || !std::isfinite (meters_value (radius)) ||
          !finite_b3 (to_b3 (bottom)) || !finite_b3 (to_b3 (top)))
        return contact;
      b3Capsule mover;
      mover.center1 = { 0.0f, 0.0f, 0.0f };
      mover.center2 = to_b3 ((top - bottom).numerical_value_in (si::metre));
      mover.radius = meters_value (radius);
      CollisionPlaneBuffer planes;
      b3World_CollideMover (m_impl->world,
                            world_point (bottom),
                            &mover,
                            b3DefaultQueryFilter (),
                            gather_plane,
                            &planes);
      if (planes.empty ())
        return contact;
      const b3PlaneSolverResult solved = b3SolvePlanes (
        b3Vec3 { 0.0f, 0.0f, 0.0f }, planes.data (), (int)planes.size ());
      Vec3 normal (0, 0, 0);
      for (const b3CollisionPlane& plane : planes)
        if (plane.push > 0.0f)
          normal += from_b3 (plane.plane.normal) * plane.push;
      if (length2 (normal) <= 0.0f)
        return contact;
      contact.hit = true;
      contact.push = displacement (from_b3 (solved.delta));
      contact.normal = unit_direction (normalized (normal));
      return contact;
    }

    void TrunkField::Impl::visit (const position_t& centre,
                                  meters_t reach,
                                  const auto& emit) const {
      const auto& m = *this;
      if ((m.trunks.empty () && m.dynamic_trunk_count == 0) ||
          reach < 0.0f * u::m || !std::isfinite (meters_value (reach)))
        return;
      const plan_position_t at = plan (centre);
      if (!std::isfinite (meters_value (x_of (at))) ||
          !std::isfinite (meters_value (z_of (at))))
        return;
      const int x0 = m.cell_index (x_of (at) - reach, m.cell_x);
      const int x1 = m.cell_index (x_of (at) + reach, m.cell_x);
      const int z0 = m.cell_index (z_of (at) - reach, m.cell_z);
      const int z1 = m.cell_index (z_of (at) + reach, m.cell_z);
      for (int z = z0; z <= z1; ++z)
        for (int x = x0; x <= x1; ++x) {
          const int wx = m.wraps ? wrap (x, m.cells_x) : x;
          const int wz = m.wraps ? wrap (z, m.cells_z) : z;
          const std::int64_t wkey = cell_key (wx, wz);
          const auto found = m.cells.find (wkey);
          const auto dyn = m.tile_cells.find (wkey);
          if (found == m.cells.end () && dyn == m.tile_cells.end ())
            continue;
          const displacement_t offset =
            displacement (Vec3 (meters_value ((x - wx) * m.cell_x),
                                0.0f,
                                meters_value ((z - wz) * m.cell_z)));
          if (found != m.cells.end ()) {
            for (const std::uint32_t index : found->second) {
              Trunk trunk = m.trunks[index];
              trunk.root += quantity_cast<isq::position_vector> (offset);
              emit (trunk);
            }
          }
          if (dyn != m.tile_cells.end ()) {
            for (const auto& bucket : dyn->second) {
              for (Trunk trunk : bucket.trunks) {
                trunk.root += quantity_cast<isq::position_vector> (offset);
                emit (trunk);
              }
            }
          }
        }
    }

    void TrunkField::visit (const position_t& centre,
                            meters_t reach,
                            nxt::function_ref<void (const Trunk&)> emit) const {
      m_impl->visit (centre, reach, emit);
    }

    std::vector<Trunk> TrunkField::gather (const position_t& centre,
                                           meters_t reach) const {
      std::vector<Trunk> gathered;
      m_impl->visit (centre, reach, [&] (const Trunk& trunk) {
        gathered.push_back (trunk);
      });
      return gathered;
    }

    std::vector<SolidBox> TrunkField::gather_boxes (const position_t& centre,
                                                    meters_t reach) const {
      const Impl& m = *m_impl;
      std::vector<SolidBox> gathered;
      if (m.box_cells.empty () || reach < 0.0f * u::m ||
          !std::isfinite (meters_value (reach)))
        return gathered;
      const plan_position_t at = plan (centre);
      if (!std::isfinite (meters_value (x_of (at))) ||
          !std::isfinite (meters_value (z_of (at))))
        return gathered;
      const int x0 = m.cell_index (x_of (at) - reach, m.cell_x);
      const int x1 = m.cell_index (x_of (at) + reach, m.cell_x);
      const int z0 = m.cell_index (z_of (at) - reach, m.cell_z);
      const int z1 = m.cell_index (z_of (at) + reach, m.cell_z);
      for (int z = z0; z <= z1; ++z)
        for (int x = x0; x <= x1; ++x) {
          const int wx = m.wraps ? wrap (x, m.cells_x) : x;
          const int wz = m.wraps ? wrap (z, m.cells_z) : z;
          const auto found = m.box_cells.find (cell_key (wx, wz));
          if (found == m.box_cells.end ())
            continue;
          const displacement_t offset =
            displacement (Vec3 (meters_value ((x - wx) * m.cell_x),
                                0.0f,
                                meters_value ((z - wz) * m.cell_z)));
          for (const Impl::CellBox& entry : found->second) {
            SolidBox box = entry.box;
            box.center += quantity_cast<isq::position_vector> (offset);
            gathered.push_back (box);
          }
        }
      return gathered;
    }

    void MoverScene::query (Sweep sweep, auto visit) const {
      auto filter = b3DefaultQueryFilter ();
      if (sweep == Sweep::lens)
        filter.maskBits &= ~forest_category;
      if (B3_IS_NON_NULL (m_scenery))
        visit (m_scenery, filter);
      // All rigs put wheels on bit 4 and hulls on bit 8. Never query
      // their private copies of the ground and streamed obstacles.
      filter.maskBits = 4 | 8;
      if (B3_IS_NON_NULL (m_machines))
        visit (m_machines, filter);
    }

    void MoverScene::collide_mover (const position_t& origin,
                                    const displacement_t& centre1,
                                    const displacement_t& centre2,
                                    meters_t radius,
                                    std::vector<MoverPlane>& planes) const {
      if (!(radius > 0.0f * u::m) || !std::isfinite (meters_value (radius)) ||
          !finite_b3 (to_b3 (origin)) || !finite_b3 (to_b3 (centre1)) ||
          !finite_b3 (to_b3 (centre2)))
        return;
      b3Capsule mover;
      mover.center1 = to_b3 (displacement_value (centre1));
      mover.center2 = to_b3 (displacement_value (centre2));
      mover.radius = meters_value (radius);
      const std::size_t first = planes.size ();
      query (Sweep::body, [&] (b3WorldId world, b3QueryFilter filter) {
        b3World_CollideMover (world,
                              world_point (origin),
                              &mover,
                              filter,
                              gather_mover_plane,
                              &planes);
      });
      // The broadphase reports shapes in tree order, which depends on the
      // streaming history; the plane solver is order-sensitive, so a replay
      // must see the same planes in the same order.
      std::sort (planes.begin () + first,
                 planes.end (),
                 [] (const MoverPlane& a, const MoverPlane& b) {
                   const Vec3& p = direction_value (a.normal);
                   const Vec3& q = direction_value (b.normal);
                   if (p[0] != q[0])
                     return p[0] < q[0];
                   if (p[2] != q[2])
                     return p[2] < q[2];
                   if (p[1] != q[1])
                     return p[1] < q[1];
                   return a.depth < b.depth;
                 });
    }

    namespace {
      struct ClosestCast {
        proportion_t fraction = 1.f * proportion[one];
        GroundHit* floor = nullptr;
        bool ignore_overlap = false;
      };

      float keep_closest (b3ShapeId,
                          b3Pos at,
                          b3Vec3 normal,
                          float fraction,
                          uint64_t,
                          int,
                          int,
                          void* context) {
        auto& best = *static_cast<ClosestCast*> (context);
        if (best.ignore_overlap && fraction <= 0.f)
          return -1.f;
        const proportion_t hit = fraction * proportion[one];
        if (hit < best.fraction) {
          best.fraction = hit;
          if (best.floor)
            *best.floor = { true,
                            position (from_b3 (at)),
                            unit_direction (from_b3 (normal)) };
        }
        return fraction;
      }
    }

    proportion_t MoverScene::cast_solid (position_t origin,
                                         std::span<const displacement_t> hull,
                                         meters_t radius,
                                         displacement_t translation) const {
      b3Vec3 points[B3_MAX_SHAPE_CAST_POINTS];
      if (hull.empty () || hull.size () > std::size (points))
        return 1.f * proportion[one];
      for (std::size_t i = 0; i < hull.size (); ++i)
        points[i] = to_b3 (hull[i]);
      const b3ShapeProxy proxy { points,
                                 int (hull.size ()),
                                 meters_value (radius) };
      ClosestCast closest;
      query (Sweep::body, [&] (b3WorldId world, b3QueryFilter filter) {
        // The released bike still carries a rider capsule. Let the pilot
        // separate from it, but catch a wing opened inside scenery.
        closest.ignore_overlap =
          b3StoreWorldId (world) == b3StoreWorldId (m_machines);
        b3World_CastShape (world,
                           world_point (origin),
                           &proxy,
                           to_b3 (translation),
                           filter,
                           keep_closest,
                           &closest);
      });
      return closest.fraction;
    }

    proportion_t MoverScene::cast_mover (const position_t& origin,
                                         const displacement_t& centre1,
                                         const displacement_t& centre2,
                                         meters_t radius,
                                         const displacement_t& translation,
                                         Sweep sweep) const {
      if (!(radius > 0.0f * u::m) || !std::isfinite (meters_value (radius)) ||
          !finite_b3 (to_b3 (origin)) || !finite_b3 (to_b3 (centre1)) ||
          !finite_b3 (to_b3 (centre2)) || !finite_b3 (to_b3 (translation)))
        return 1.0f * proportion[one];
      b3Capsule mover;
      mover.center1 = to_b3 (displacement_value (centre1));
      mover.center2 = to_b3 (displacement_value (centre2));
      mover.radius = meters_value (radius);
      proportion_t free = 1.f * proportion[one];
      query (sweep, [&] (b3WorldId world, b3QueryFilter filter) {
        free =
          std::min (free,
                    b3World_CastMover (world,
                                       world_point (origin),
                                       &mover,
                                       to_b3 (displacement_value (translation)),
                                       filter,
                                       nullptr,
                                       nullptr) *
                      proportion[one]);
      });
      return free;
    }

    GroundHit MoverScene::cast_down (const position_t& centre,
                                     meters_t radius,
                                     meters_t distance) const {
      GroundHit floor;
      ClosestCast closest { 2.f * proportion[one], &floor, true };
      if (!(radius > 0.0f * u::m) || !std::isfinite (meters_value (radius)) ||
          !(distance > 0.0f * u::m) ||
          !std::isfinite (meters_value (distance)) ||
          !finite_b3 (to_b3 (centre)))
        return floor;
      const b3Vec3 point { 0.0f, 0.0f, 0.0f };
      b3ShapeProxy proxy {};
      proxy.points = &point;
      proxy.count = 1;
      proxy.radius = meters_value (radius);
      query (Sweep::body, [&] (b3WorldId world, b3QueryFilter filter) {
        b3World_CastShape (world,
                           world_point (centre),
                           &proxy,
                           b3Vec3 { 0.0f, -meters_value (distance), 0.0f },
                           filter,
                           keep_closest,
                           &closest);
      });
      return floor;
    }

    std::uint64_t TrunkField::box_revision () const noexcept {
      return m_impl->box_revision;
    }

    std::uint64_t TrunkField::revision () const noexcept {
      return m_impl->revision;
    }

    bool TrunkField::changed_since (std::uint64_t revision,
                                    plan_position_t at,
                                    meters_t reach) const {
      const Impl& m = *m_impl;
      if (revision < m.reset)
        return true;
      const int x0 = m.cell_index (x_of (at) - reach, m.cell_x);
      const int x1 = m.cell_index (x_of (at) + reach, m.cell_x);
      const int z0 = m.cell_index (z_of (at) - reach, m.cell_z);
      const int z1 = m.cell_index (z_of (at) + reach, m.cell_z);
      for (int z = z0; z <= z1; ++z)
        for (int x = x0; x <= x1; ++x) {
          const auto key = cell_key (m.wraps ? wrap (x, m.cells_x) : x,
                                     m.wraps ? wrap (z, m.cells_z) : z);
          const auto it = m.changed.find (key);
          if (it != m.changed.end () && it->second > revision)
            return true;
        }
      return false;
    }

    std::size_t TrunkField::trunk_count () const noexcept {
      return m_impl->trunks.size () + m_impl->dynamic_trunk_count;
    }

    std::uint64_t TrunkField::digest () const {
      std::uint64_t sum = 0;
      const auto add = [&sum] (const Trunk& trunk) {
        const auto& root = position_value (trunk.root);
        std::uint64_t h = 0xcbf29ce484222325ULL;
        for (const auto lane :
             { root[0], root[1], root[2], meters_value (trunk.radius) }) {
          h = (h ^ std::bit_cast<std::uint32_t> (lane)) * 0x100000001b3ULL;
          h ^= h >> 32;
        }
        sum += h;
      };
      for (const Trunk& trunk : m_impl->trunks)
        add (trunk);
      for (const auto& [cell, buckets] : m_impl->tile_cells)
        for (const auto& bucket : buckets)
          for (const Trunk& trunk : bucket.trunks)
            add (trunk);
      return sum;
    }

    std::size_t TrunkField::resident_cells () const noexcept {
      return m_impl->resident.size ();
    }
  }
}
