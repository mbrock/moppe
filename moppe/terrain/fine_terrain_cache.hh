// On-demand background fine terrain tile cache: maintains an 8x8 toroidal
// window of 4x-refined 256x256 height tiles around the player/camera,
// derived deterministically from the always-resident coarse torus via
// refine_tile() and shared between physics and the renderer.
#ifndef MOPPE_TERRAIN_FINE_TERRAIN_CACHE_HH
#define MOPPE_TERRAIN_FINE_TERRAIN_CACHE_HH

#include <moppe/terrain/channel_beds.hh>
#include <moppe/terrain/rock_shelves.hh>
#include <moppe/terrain/site_earthworks.hh>
#include <moppe/terrain/tile_refinement.hh>

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <span>
#include <thread>
#include <utility>
#include <vector>

namespace moppe::terrain {
  // Immutable lock-free read view of the 8x8 fine terrain window. Acquired
  // once per streaming tick so parallel forest/boulder tile planners query
  // thousands of heights and normals with zero mutex contention.
  struct FineTerrainSnapshot {
    static constexpr std::size_t tile_coarse = 64;
    static constexpr std::size_t factor = 4;
    static constexpr std::size_t tile_fine = tile_coarse * factor; // 256
    static constexpr int window_tiles = 8;
    static constexpr int slot_count = window_tiles * window_tiles; // 64

    struct SlotView {
      int tx = -1;
      int tz = -1;
      std::shared_ptr<const std::vector<SurfaceElevation>> heights;
      std::uint64_t installed_at = 0;
    };

    explicit FineTerrainSnapshot (TerrainDomain domain)
        : coarse_domain (domain) {}

    TerrainDomain coarse_domain;
    int tiles_x = 0;
    int tiles_z = 0;
    int window_x = 0;
    int window_z = 0;
    int origin_tx = 0;
    int origin_tz = 0;
    bool has_origin = false;
    std::uint64_t revision = 0;
    std::array<SlotView, slot_count> slots {};

    // Compare the same closed rectangle between snapshots of one cache.
    // The mask detects removals. Any new or replaced tile has a newer
    // installation serial than every tile in the previous snapshot.
    struct HeightRevision {
      std::uint64_t mask = 0;
      std::uint64_t latest = 0;
      bool operator== (const HeightRevision&) const = default;
    };

    HeightRevision height_revision (plan_position_t first,
                                    plan_position_t last) const noexcept;
    bool in_window (int tx, int tz) const noexcept;
    std::optional<SurfaceElevation> sample_height (plan_position_t at) const;
    std::optional<TerrainNormal> sample_normal (plan_position_t at) const;
  };

  class FineTerrainCache {
  public:
    static constexpr std::size_t tile_coarse = FineTerrainSnapshot::tile_coarse;
    static constexpr std::size_t factor = FineTerrainSnapshot::factor;
    static constexpr std::size_t tile_fine = FineTerrainSnapshot::tile_fine;
    static constexpr int window_tiles = FineTerrainSnapshot::window_tiles;
    static constexpr int slot_count = FineTerrainSnapshot::slot_count;
    using Snapshot = FineTerrainSnapshot;

    struct WindowState {
      int origin_tx = 0;
      int origin_tz = 0;
      int tiles_x = 0;
      int tiles_z = 0;
      int tile_coarse_cells = static_cast<int> (tile_coarse);
      int window_side = 0; // 0 when inactive
      // Four 16-bit row masks (rows 0..1, 2..3, 4..5, 6..7) indexing slot
      // (slot_z * 8 + slot_x) so shaders test validity without float bit-casts.
      std::array<std::uint16_t, 4> valid_mask {};
      std::uint64_t revision = 0;
    };

    struct ReadyTile {
      int tx = 0;
      int tz = 0;
      int slot_x = 0;
      int slot_z = 0;
      // Share the snapshot's immutable storage through upload, even
      // if the camera has already evicted the slot.
      std::shared_ptr<const std::vector<SurfaceElevation>> heights;
    };

    // `coarse_heights` and `coarse_drainage_log2` must outlive the cache.
    FineTerrainCache (TerrainDomain coarse_domain,
                      std::span<const SurfaceElevation> coarse_heights,
                      TileRefinementParameters parameters,
                      std::span<const std::uint8_t> coarse_drainage_log2 = {},
                      RockShelves shelves = {},
                      ChannelBeds beds = {});
    ~FineTerrainCache ();

    FineTerrainCache (const FineTerrainCache&) = delete;
    FineTerrainCache& operator= (const FineTerrainCache&) = delete;

    bool active () const noexcept {
      return m_active;
    }

    // Installs engineered cut-and-fill grading pads applied to every refined
    // tile as it is installed (before prime_around or after re-grading).
    void set_earthworks (SiteEarthworks earthworks);

    // Synchronously refines a (2*half_span+1)^2 neighbourhood centered on `at`
    // in parallel so spawn/teleport frames start with sharp near-field detail.
    void prime_around (plan_position_t at, int half_span = 1);

    // Advances the 8x8 toroidal window to center on `at`, evicts out-of-window
    // tiles, and queues missing tiles nearest-first on the workers.
    void update_focus (plan_position_t at);

    // On single-threaded builds (Emscripten), refines the nearest queued
    // tile on the calling thread; elsewhere the worker refines them and this
    // does nothing. Call it once a frame.
    void refine_queued ();

    // Pops one newly completed tile for GPU upload; returns false when none
    // are waiting.
    bool pop_ready_gpu_tile (ReadyTile& out);

    // Waits until all currently queued tiles have finished refining (tests).
    void wait_idle ();

    WindowState window_state () const;

    // Acquire a lock-free immutable snapshot of the current tile window.
    std::shared_ptr<const Snapshot> snapshot () const;

    // Fit distant structures once at play resolution. Reuse resident tiles
    // and refine the missing ones privately without moving the live window.
    // The requested square is clipped to one window around its centre.
    std::shared_ptr<const Snapshot> snapshot_around (plan_position_t centre,
                                                     meters_t radius) const;

    // Centroid-aligned bilinear elevation over the fine tile window when all
    // 4 bilinear corner texels sit in valid refined tiles; nullopt otherwise.
    std::optional<SurfaceElevation> sample_height (plan_position_t at) const;

    // 4-tap central-difference unit normal over the fine tile window when the
    // stencil sits in valid refined tiles; nullopt otherwise.
    std::optional<TerrainNormal> sample_normal (plan_position_t at) const;

    // Monotonic revision bumped whenever a tile enters or leaves the window.
    std::uint64_t revision () const noexcept {
      return m_revision.load (std::memory_order_acquire);
    }

    const TerrainDomain& coarse_domain () const noexcept {
      return m_coarse_domain;
    }

    // Refines tile (tx, tz) of the coarse torus; `parameters` as the cache
    // holds them (factor and pinned edges set). The worker and the web
    // page's own Web Workers call this alike, so every tile is the same.
    static std::vector<SurfaceElevation>
    refine_tile_at (const TerrainDomain& coarse_domain,
                    std::span<const SurfaceElevation> coarse_heights,
                    const TileRefinementParameters& parameters,
                    std::span<const std::uint8_t> coarse_drainage_log2,
                    int tx,
                    int tz);

  private:
    struct Slot {
      int tx = -1;
      int tz = -1;
      bool valid = false;
      bool gpu_pending = false;
      std::shared_ptr<const std::vector<SurfaceElevation>> heights;
      std::uint64_t installed_at = 0;
    };

    struct PendingJob {
      int tx = -1;
      int tz = -1;
      bool operator== (const PendingJob&) const = default;
    };

    bool in_window_locked (int tx, int tz) const noexcept;
    bool far_outside (plan_position_t at) const noexcept;
    int slot_index_for (int tx, int tz) const noexcept;
    void move_window_locked (int origin_tx, int origin_tz);
    void publish_snapshot_locked (bool changed);
    std::vector<SurfaceElevation> refine_one (int tx, int tz) const;
    void finish_ground (int tx,
                        int tz,
                        const SiteEarthworks* pads,
                        std::span<SurfaceElevation> heights) const;
    bool needed_locked (int tx, int tz) const noexcept;
    void install_tile (int tx, int tz, std::vector<SurfaceElevation>&& heights);
    void rebuild_queue_locked (int cam_tx, int cam_tz);
    void worker_loop (std::size_t index);

    TerrainDomain m_coarse_domain;
    std::span<const SurfaceElevation> m_coarse_heights;
    TileRefinementParameters m_parameters;
    std::span<const std::uint8_t> m_coarse_drainage_log2;
    RockShelves m_shelves;
    ChannelBeds m_beds;

    int m_tiles_x = 0;
    int m_tiles_z = 0;
    int m_window_x = 0;
    int m_window_z = 0;
    bool m_active = false;

    mutable std::shared_mutex m_slots_mutex;
    int m_origin_tx = 0;
    int m_origin_tz = 0;
    int m_focus_tx = -1;
    int m_focus_tz = -1;
    bool m_has_origin = false;
    std::array<Slot, slot_count> m_slots {};
    std::shared_ptr<const SiteEarthworks> m_earthworks;
    std::shared_ptr<const Snapshot> m_snapshot;
    // Tiles outside the window that some survey still holds, so the next
    // one nearby need not refine them again.
    struct Surveyed {
      std::shared_ptr<const SiteEarthworks> pads;
      std::weak_ptr<const std::vector<SurfaceElevation>> heights;
    };
    mutable std::mutex m_surveyed_mutex;
    mutable std::map<std::pair<int, int>, Surveyed> m_surveyed;
    // Where the snapshot's window begins, its tile x above its tile z. A
    // survey of the whole world asks for heights on every thread, nearly
    // all of them outside, and must not queue for the lock to hear so.
    static constexpr std::uint64_t no_window = ~std::uint64_t { 0 };
    std::atomic<std::uint64_t> m_window { no_window };
    std::atomic<std::uint64_t> m_revision { 0 };

    std::mutex m_queue_mutex;
    std::condition_variable m_queue_cv;
    std::condition_variable m_idle_cv;
    std::vector<PendingJob> m_queue;
    int m_in_flight = 0;
    bool m_stop = false;
#ifndef __EMSCRIPTEN__
    std::array<std::thread, 2> m_workers;
    std::array<PendingJob, 2> m_running {};
#else
    // The page has one thread, so tiles are refined in Web Workers
    // (moppe-refine-worker.js), one tile each at a time, and their results
    // installed when the page's loop delivers them.
    struct WebWorker {
      int handle = 0;
      bool ready = false;
      bool busy = false;
      int tx = -1;
      int tz = -1;
    };
    std::vector<WebWorker> m_web_workers;
    seconds_f64_t m_web_workers_started {};
    void start_web_workers ();
    bool dispatch_to_web_workers ();
    static void on_web_worker_ready (char* data, int size, void* arg);
    static void on_web_worker_tile (char* data, int size, void* arg);
#endif
  };
}

#endif
