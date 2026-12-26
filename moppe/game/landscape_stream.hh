#ifndef MOPPE_GAME_LANDSCAPE_STREAM_HH
#define MOPPE_GAME_LANDSCAPE_STREAM_HH

#include <moppe/frame_workers.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/terrain/fine_terrain_cache.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

namespace moppe::game {
  // Includes the margin read by tree roots, boulder rims and fungi.
  [[nodiscard]] terrain::FineTerrainSnapshot::HeightRevision
  fine_ground_signature (const terrain::FineTerrainSnapshot* fine,
                         int tiles_x,
                         int tiles_z,
                         int tx,
                         int tz);

  struct LandscapeGrid {
    int columns, rows;
    meters_t width, depth;
    meters_t visual_load, visual_evict;
    meters_t collision_load, collision_evict;
    meters_t spawn_collision, cut_visual;
    std::uint64_t trunk_prefix = 0;
    bool keep_hosts = false;
    meters_t camera_jump = 0.0f * u::m;
    // Keep an extra one-tile ring of stems around a detached camera.
    bool camera_trunks = false;
  };

  // Forest and stone use the same toroidal windows. Each keeps separate
  // visual and collision residency because the camera can leave the player.
  // Only the foreground publishes results. A worker borrows the world for
  // the current frame and leaves plain CPU data to check on the next one.
  template <typename Instance>
  class LandscapeStream {
    using Snapshot = terrain::FineTerrainSnapshot;
    using Ground = Snapshot::HeightRevision;
    struct Visual {
      Ground ground;
      std::size_t count;
    };
    struct Collision {
      Ground ground;
      std::vector<Instance> hosts;
    };
    struct Focus {
      int vx, vz, px, pz;
      std::uint64_t revision;
      bool operator== (const Focus&) const = default;
    };
    struct Job {
      int x, z;
      Ground ground;
      bool visual, physics, cast;
      square_meters_t distance2;
    };
    struct Plan {
      Job job;
      std::vector<Instance> instances;
      std::vector<mov::Trunk> trunks;
      bool ready = false;
    };

  public:
    void reset (const LandscapeGrid& grid = {}) {
      *this = {};
      m_grid = grid;
    }

    // A changed non-terrain input, such as a felled tree, invalidates a
    // pending result even if the height samples did not change.
    void discard_plans () {
      m_prepared.clear ();
    }

    // The renderer discarded its tiles, but collision cells remain resident.
    void discard_visuals () {
      discard_plans ();
      m_focus.reset ();
      m_visual.clear ();
      m_count = 0;
    }

    std::size_t count () const noexcept {
      return m_count;
    }
    std::size_t visible () const noexcept {
      return m_visual.size ();
    }
    std::size_t collidable () const noexcept {
      return m_collision.size ();
    }
    std::size_t host_bytes () const noexcept {
      std::size_t bytes = 0;
      for (const auto& [key, tile] : m_collision)
        bytes += tile.hosts.capacity () * sizeof (Instance);
      for (const auto& [key, trunks] : m_casters)
        bytes += trunks.capacity () * sizeof (mov::Trunk);
      return bytes;
    }

    // Only the part of the view not already served by TrunkField. Rebase
    // at query time so a camera that crosses the seam keeps the same trees.
    template <class Emit>
    void visit_camera_trunks (const position_t& eye, Emit emit) const {
      const auto period = plan_extent (m_grid.width, m_grid.depth);
      for (const auto& [id, trunks] : m_casters)
        for (const auto& stem : trunks) {
          auto tree = stem;
          tree.root = terrain::nearest_image (stem.root, eye, period);
          emit (tree);
        }
    }

    const std::vector<Instance>* hosts (int x, int z, Ground ground) const {
      const auto it = m_collision.find (key (x, z));
      if (it == m_collision.end () || it->second.ground != ground)
        return nullptr;
      return &it->second.hosts;
    }

    template <class Build, class Upload, class Evict>
    void update (const position_t& camera,
                 const position_t& player,
                 const std::shared_ptr<const Snapshot>& fine,
                 bool cut,
                 mov::TrunkField& obstacles,
                 FrameWorkers::Batch* batch,
                 Build build,
                 Upload upload,
                 Evict evict) {
      const auto& g = m_grid;
      const auto dx = g.width / static_cast<float> (g.columns);
      const auto dz = g.depth / static_cast<float> (g.rows);
      const auto index = [] (meters_t at, meters_t size, int n) {
        return terrain::wrap_index (
          static_cast<int> (std::floor ((at / size).numerical_value_in (one))),
          n);
      };
      const Focus focus { index (x_of (plan (camera)), dx, g.columns),
                          index (z_of (plan (camera)), dz, g.rows),
                          index (x_of (plan (player)), dx, g.columns),
                          index (z_of (plan (player)), dz, g.rows),
                          fine ? fine->revision : 0 };
      const bool spawn = std::exchange (m_spawn, false);
      // A scripted camera may cut kilometres away while the player
      // stays put. Only prime missing foreground when we leave the
      // resident window. Ordinary motion retains the two-tile budget.
      const bool jump = g.camera_jump > 0.0f * u::m &&
                        !m_visual.contains (key (focus.vx, focus.vz));
      if (m_focus != focus) {
        refresh (focus, dx, dz, spawn, fine.get (), obstacles, evict);
        // Initial placement can require a larger collision ring.
        if (!spawn)
          m_focus = focus;
      }
      if (m_cursor == m_jobs.size ()) {
        discard_plans ();
        return;
      }

      const auto urgent = [&] (const Job& job) {
        return job.cast ||
               (job.physics && (cut || job.distance2 <= dx * dx + dz * dz)) ||
               (cut && job.distance2 <= g.cut_visual * g.cut_visual) ||
               (jump && job.visual &&
                job.distance2 <= g.camera_jump * g.camera_jump);
      };
      // The queue normally puts all collision work first. While the
      // rider's outer ring refills, an unrelated camera cut must still
      // see its foreground in the very first frame. Keep the ordering
      // within each group, including the player's immediate neighbours.
      if (jump && !spawn && !cut)
        std::stable_partition (
          m_jobs.begin () + m_cursor, m_jobs.end (), urgent);

      const auto publish = [&] (const Job& job, Plan& plan) {
        const auto id = key (job.x, job.z);
        if (job.visual) {
          auto& tile = m_visual[id];
          m_count -= tile.count;
          upload (job.x, job.z, plan.instances);
          tile = { job.ground, plan.instances.size () };
          m_count += tile.count;
        }
        if (job.physics) {
          m_casters.erase (id);
          obstacles.set_tile_trunks (g.trunk_prefix | id, plan.trunks);
          auto& tile = m_collision[id];
          tile.ground = job.ground;
          if (g.keep_hosts)
            tile.hosts = std::move (plan.instances);
        } else if (job.cast) {
          m_casters[id] = std::move (plan.trunks);
        }
      };
      // The window can move between preparation and consumption. Require
      // the same requested tile, local ground and collision data. A stale
      // plan can never reintroduce an evicted tile.
      constexpr std::size_t budget = 2;
      std::size_t published = 0;
      while (m_cursor < m_jobs.size () && published < budget) {
        const auto& job = m_jobs[m_cursor];
        const auto found =
          std::ranges::find_if (m_prepared, [&] (const Plan& p) {
            return p.ready && p.job.x == job.x && p.job.z == job.z &&
                   p.job.ground == job.ground &&
                   (!(job.physics || job.cast) || p.job.physics || p.job.cast);
          });
        if (found == m_prepared.end ())
          break;
        publish (job, *found);
        ++m_cursor;
        ++published;
      }
      discard_plans ();

      const bool defer = batch && batch->parallel () && !spawn;
      const auto prepare = [build, fine] (Plan& plan) {
        const auto& job = plan.job;
        build (job.x,
               job.z,
               plan.instances,
               (job.physics || job.cast) ? &plan.trunks : nullptr,
               fine.get ());
        plan.ready = true;
      };
      // Never wait a turn for adjacent physics or for a camera cut. On
      // single-threaded hosts plan the normal budget directly as well.
      auto end = m_cursor;
      for (; end < m_jobs.size (); ++end) {
        const auto& job = m_jobs[end];
        if (spawn || (!defer && published + end - m_cursor < budget) ||
            urgent (job))
          continue;
        break;
      }
      if (end > m_cursor) {
        std::vector<Plan> now (end - m_cursor);
        parallel_for (now.size (), 1, [&] (std::size_t lo, std::size_t hi) {
          for (std::size_t i = lo; i < hi; ++i) {
            now[i].job = m_jobs[m_cursor + i];
            prepare (now[i]);
          }
        });
        for (auto& plan : now)
          publish (plan.job, plan);
        m_cursor = end;
      }
      if (defer) {
        m_prepared.resize (std::min (budget, m_jobs.size () - m_cursor));
        for (std::size_t i = 0; i < m_prepared.size (); ++i) {
          auto& plan = m_prepared[i];
          plan.job = m_jobs[m_cursor + i];
          batch->submit ([prepare, &plan] { prepare (plan); });
        }
      }
    }

  private:
    static std::uint64_t key (int x, int z) {
      return (static_cast<std::uint64_t> (x) << 32) |
             static_cast<std::uint32_t> (z);
    }

    template <class Evict>
    void refresh (Focus f,
                  meters_t dx,
                  meters_t dz,
                  bool spawn,
                  const Snapshot* fine,
                  mov::TrunkField& obstacles,
                  Evict evict) {
      const auto& g = m_grid;
      const auto distance = [] (int a, int b, int n) {
        const int d = std::abs (a - b);
        return static_cast<float> (std::min (d, n - d));
      };
      const auto trim =
        [&] (auto& map, int cx, int cz, meters_t limit, auto drop) {
          for (auto it = map.begin (); it != map.end ();) {
            const int x = static_cast<int> (it->first >> 32);
            const int z = static_cast<int> (it->first & 0xffffffffu);
            const auto w = distance (x, cx, g.columns) * dx;
            const auto d = distance (z, cz, g.rows) * dz;
            if (w * w + d * d > limit * limit) {
              drop (x, z, it->second);
              it = map.erase (it);
            } else
              ++it;
          }
        };
      trim (m_visual,
            f.vx,
            f.vz,
            g.visual_evict,
            [&] (int x, int z, const Visual& tile) {
              m_count -= tile.count;
              evict (x, z);
            });
      trim (m_collision,
            f.px,
            f.pz,
            g.collision_evict,
            [&] (int x, int z, const Collision&) {
              obstacles.evict_tile_trunks (g.trunk_prefix | key (x, z));
            });

      const auto in_view = [&] (int x, int z) {
        return distance (x, f.vx, g.columns) <= 1 &&
               distance (z, f.vz, g.rows) <= 1;
      };
      std::erase_if (m_casters, [&] (const auto& entry) {
        return !in_view (static_cast<int> (entry.first >> 32),
                         static_cast<int> (entry.first & 0xffffffffu));
      });

      m_cursor = 0;
      m_jobs.clear ();
      std::unordered_map<std::uint64_t, std::size_t> indices;
      const auto gather = [&] (int cx, int cz, meters_t radius, bool physics) {
        const auto extent = [radius] (meters_t step, int n) {
          return std::min (n / 2,
                           static_cast<int> (std::ceil (
                             (radius / step).numerical_value_in (one))));
        };
        const int rx = extent (dx, g.columns);
        const int rz = extent (dz, g.rows);
        for (int j = -rz; j <= rz; ++j)
          for (int i = -rx; i <= rx; ++i) {
            const auto w = i * dx, d = j * dz;
            const auto dist2 = w * w + d * d;
            if (dist2 > radius * radius)
              continue;
            const int x = terrain::wrap_index (cx + i, g.columns);
            const int z = terrain::wrap_index (cz + j, g.rows);
            const auto id = key (x, z);
            const auto ground =
              fine_ground_signature (fine, g.columns, g.rows, x, z);
            const auto v = m_visual.find (id);
            const auto p = m_collision.find (id);
            const bool draw =
              v == m_visual.end () ? !physics : v->second.ground != ground;
            const bool collide =
              p == m_collision.end () ? physics : p->second.ground != ground;
            // Reuse a pending visual plan. A cut into already drawn
            // scenery can also ask for just the missing stem data.
            const bool cast = g.camera_trunks && !physics &&
                              p == m_collision.end () && in_view (x, z) &&
                              (draw || !m_casters.contains (id));
            if (!draw && !collide && !cast)
              continue;
            const auto [it, added] = indices.emplace (id, m_jobs.size ());
            if (added)
              m_jobs.push_back ({ x, z, ground, draw, collide, cast, dist2 });
            else {
              auto& job = m_jobs[it->second];
              job.visual |= draw;
              job.physics |= collide;
              job.cast |= cast;
              job.distance2 = std::min (job.distance2, dist2);
            }
          }
      };
      gather (f.vx, f.vz, g.visual_load, false);
      gather (f.px, f.pz, spawn ? g.spawn_collision : g.collision_load, true);
      std::ranges::sort (m_jobs, [] (const Job& a, const Job& b) {
        if (a.cast != b.cast)
          return a.cast > b.cast;
        if (a.physics != b.physics)
          return a.physics > b.physics;
        return a.distance2 < b.distance2;
      });
    }

    LandscapeGrid m_grid {};
    bool m_spawn = true;
    std::optional<Focus> m_focus;
    std::unordered_map<std::uint64_t, Visual> m_visual;
    std::unordered_map<std::uint64_t, Collision> m_collision;
    std::unordered_map<std::uint64_t, std::vector<mov::Trunk>> m_casters;
    std::size_t m_count = 0;
    std::vector<Job> m_jobs;
    std::size_t m_cursor = 0;
    std::vector<Plan> m_prepared;
  };
}

#endif
