// On-demand background fine terrain tile cache.

#include <moppe/environment.hh>
#include <moppe/parallel.hh>
#include <moppe/terrain/fine_terrain_cache.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>
#include <string_view>
#include <system_error>
#include <tuple>
#include <type_traits>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

namespace moppe::terrain {
  namespace {
    int wrap_tile (int v, int count) noexcept {
      return wrap_index (v, count);
    }

    int toroidal_delta (int a, int b, int count) noexcept {
      int d = wrap_index (a - b, count);
      if (d > count / 2)
        d -= count;
      return d;
    }

#ifdef __EMSCRIPTEN__
    // What the page sends each Web Worker once: the coarse torus and the
    // parameters, followed by the heights and the drainage codes.
    struct WebSetup {
      std::int32_t worker = 0;
      std::uint32_t width = 0;
      std::uint32_t height = 0;
      meters_t spacing_x = 0.0f * u::m;
      meters_t spacing_z = 0.0f * u::m;
      std::uint32_t drainage_size = 0;
      TileRefinementParameters parameters;
    };
    static_assert (std::is_trivially_copyable_v<TileRefinementParameters>);
    static_assert (sizeof (SurfaceElevation) == sizeof (float));

    seconds_f64_t web_clock () {
      return emscripten_get_now () * si::milli<si::second>;
    }

    // A tile asked for, and the head of the reply before its heights.
    struct WebJob {
      std::int32_t tx = 0;
      std::int32_t tz = 0;
    };

#endif
#if defined(__EMSCRIPTEN__) && defined(MOPPE_REFINE_WORKER)
    // The coarse torus as a Web Worker holds it.
    struct WebWorkerState {
      TerrainDomain domain;
      std::vector<SurfaceElevation> heights;
      TileRefinementParameters parameters;
      std::vector<std::uint8_t> drainage;
    };
    std::optional<WebWorkerState> web_worker_state;
#endif
  }

  std::vector<SurfaceElevation> FineTerrainCache::refine_tile_at (
    const TerrainDomain& coarse_domain,
    std::span<const SurfaceElevation> coarse_heights,
    const TileRefinementParameters& parameters,
    std::span<const std::uint8_t> coarse_drainage_log2,
    int tx,
    int tz) {
    const TileBounds bounds {
      .origin_x = static_cast<std::size_t> (tx) * tile_coarse,
      .origin_z = static_cast<std::size_t> (tz) * tile_coarse,
      .coarse_width = tile_coarse,
      .coarse_height = tile_coarse,
    };
    TileRefinementResult res = refine_tile (coarse_domain,
                                            coarse_heights,
                                            bounds,
                                            parameters,
                                            {},
                                            coarse_drainage_log2);
    return std::move (res.heights);
  }

  FineTerrainCache::FineTerrainCache (
    TerrainDomain coarse_domain,
    std::span<const SurfaceElevation> coarse_heights,
    TileRefinementParameters parameters,
    std::span<const std::uint8_t> coarse_drainage_log2,
    RockShelves shelves,
    ChannelBeds beds)
      : m_coarse_domain (coarse_domain), m_coarse_heights (coarse_heights),
        m_parameters (std::move (parameters)),
        m_coarse_drainage_log2 (coarse_drainage_log2),
        m_shelves (std::move (shelves)), m_beds (std::move (beds)) {
    m_parameters.factor = factor;
    m_parameters.pin_edges = true;
    const std::size_t w = m_coarse_domain.width ();
    const std::size_t h = m_coarse_domain.height ();
    if (w >= tile_coarse && h >= tile_coarse && (w % tile_coarse) == 0 &&
        (h % tile_coarse) == 0 &&
        m_coarse_heights.size () == m_coarse_domain.size ()) {
      m_tiles_x = static_cast<int> (w / tile_coarse);
      m_tiles_z = static_cast<int> (h / tile_coarse);
      // Toroidal slot mapping (tx & 7) requires tiles_x/z to be a multiple of
      // window_tiles, or smaller than window_tiles (covering the whole world).
      if ((m_tiles_x <= window_tiles || (m_tiles_x % window_tiles) == 0) &&
          (m_tiles_z <= window_tiles || (m_tiles_z % window_tiles) == 0)) {
        m_window_x = std::min (m_tiles_x, window_tiles);
        m_window_z = std::min (m_tiles_z, window_tiles);
        m_active = true;
      }
    }
#ifndef __EMSCRIPTEN__
    if (m_active) {
      // A fast diagonal flight can expose two strips before a single
      // worker has finished one. Reserve the other cores for the game.
      m_workers[0] = std::thread ([this] { worker_loop (0); });
      if (parallel_width () >= 6 && m_window_x * m_window_z > 1) {
        try {
          m_workers[1] = std::thread ([this] { worker_loop (1); });
        } catch (const std::system_error&) {
          // The first worker will still drain the entire queue.
        }
      }
    }
#endif
  }

  FineTerrainCache::~FineTerrainCache () {
    {
      std::lock_guard<std::mutex> lock (m_queue_mutex);
      m_stop = true;
      m_queue.clear ();
    }
    m_queue_cv.notify_all ();
#ifndef __EMSCRIPTEN__
    for (auto& worker : m_workers)
      if (worker.joinable ())
        worker.join ();
#else
    // A destroyed worker's replies are dropped, never delivered to `this`.
    for (const WebWorker& worker : m_web_workers)
      emscripten_destroy_worker (worker.handle);
#endif
  }

  bool FineTerrainCache::in_window_locked (int tx, int tz) const noexcept {
    if (!m_has_origin)
      return false;
    const int rx = wrap_tile (tx - m_origin_tx, m_tiles_x);
    const int rz = wrap_tile (tz - m_origin_tz, m_tiles_z);
    return rx < m_window_x && rz < m_window_z;
  }

  int FineTerrainCache::slot_index_for (int tx, int tz) const noexcept {
    const int sx = tx & (window_tiles - 1);
    const int sz = tz & (window_tiles - 1);
    return sz * window_tiles + sx;
  }

  std::vector<SurfaceElevation> FineTerrainCache::refine_one (int tx,
                                                              int tz) const {
    return refine_tile_at (m_coarse_domain,
                           m_coarse_heights,
                           m_parameters,
                           m_coarse_drainage_log2,
                           tx,
                           tz);
  }

  void FineTerrainCache::move_window_locked (int origin_tx, int origin_tz) {
    if (m_has_origin && m_origin_tx == origin_tx && m_origin_tz == origin_tz)
      return;
    m_origin_tx = origin_tx;
    m_origin_tz = origin_tz;
    m_has_origin = true;
    bool evicted = false;
    for (Slot& s : m_slots) {
      if (s.valid && !in_window_locked (s.tx, s.tz)) {
        s = {};
        evicted = true;
      }
    }
    publish_snapshot_locked (evicted);
  }

  void FineTerrainCache::publish_snapshot_locked (bool changed) {
    auto snap = std::make_shared<Snapshot> (m_coarse_domain);
    const auto revision = m_revision.load (std::memory_order_relaxed) + changed;
    snap->revision = revision;
    snap->tiles_x = m_tiles_x;
    snap->tiles_z = m_tiles_z;
    snap->window_x = m_window_x;
    snap->window_z = m_window_z;
    snap->origin_tx = m_origin_tx;
    snap->origin_tz = m_origin_tz;
    snap->has_origin = m_has_origin;
    for (int i = 0; i < slot_count; ++i) {
      const Slot& s = m_slots[static_cast<std::size_t> (i)];
      if (s.valid && s.heights) {
        snap->slots[static_cast<std::size_t> (i)] = {
          s.tx, s.tz, s.heights, s.installed_at
        };
      }
    }
    m_snapshot = std::move (snap);
    m_window.store (m_has_origin
                      ? std::uint64_t (std::uint32_t (m_origin_tx)) << 32 |
                          std::uint32_t (m_origin_tz)
                      : no_window,
                    std::memory_order_release);
    if (changed)
      m_revision.store (revision, std::memory_order_release);
  }

  void FineTerrainCache::set_earthworks (SiteEarthworks earthworks) {
    std::scoped_lock lock (m_queue_mutex, m_slots_mutex);
#ifndef __EMSCRIPTEN__
    // A worker might already be grading with the previous pads. Do not
    // let that job suppress its replacement in the new queue.
    m_running = {};
#endif
    m_focus_tx = m_focus_tz = -1; // Refill even at a stationary focus.
    m_earthworks =
      earthworks.empty ()
        ? nullptr
        : std::make_shared<const SiteEarthworks> (std::move (earthworks));
    for (Slot& s : m_slots) {
      s.valid = false;
      s.gpu_pending = false;
      s.tx = s.tz = -1;
      s.heights.reset ();
    }
    publish_snapshot_locked (true);
  }

  bool FineTerrainCache::needed_locked (int tx, int tz) const noexcept {
    if (!in_window_locked (tx, tz))
      return false;
    const auto& s = m_slots[static_cast<std::size_t> (slot_index_for (tx, tz))];
    return !s.valid || s.tx != tx || s.tz != tz;
  }

  // Run on the host after either kind of worker, and for offline snapshots.
  // Grading is last so buildings always have a level foundation.
  void
  FineTerrainCache::finish_ground (int tx,
                                   int tz,
                                   const SiteEarthworks* pads,
                                   std::span<SurfaceElevation> heights) const {
    const TileBounds tile { static_cast<std::size_t> (tx) * tile_coarse,
                            static_cast<std::size_t> (tz) * tile_coarse,
                            tile_coarse,
                            tile_coarse };
    m_shelves.shape (m_coarse_domain, m_coarse_heights, tile, factor, heights);
    m_beds.shape (m_coarse_domain, m_coarse_heights, tile, factor, heights);
    if (pads)
      pads->apply_to_tile (
        m_coarse_domain, tx, tz, tile_coarse, factor, heights);
  }

  void FineTerrainCache::install_tile (
    int tx, int tz, std::vector<SurfaceElevation>&& heights) {
    // Don't block the frame's height and normal probes while grading
    // thousands of samples. A synchronous prime may win the same tile
    // or a new window or earthworks may supersede this job meanwhile.
    std::shared_ptr<const SiteEarthworks> pads;
    {
      std::shared_lock lock (m_slots_mutex);
      if (!needed_locked (tx, tz))
        return;
      pads = m_earthworks;
    }
    finish_ground (tx, tz, pads.get (), heights);
    std::unique_lock lock (m_slots_mutex);
    if (pads != m_earthworks || !needed_locked (tx, tz))
      return;
    Slot& slot = m_slots[static_cast<std::size_t> (slot_index_for (tx, tz))];
    slot.tx = tx;
    slot.tz = tz;
    slot.heights = std::make_shared<const std::vector<SurfaceElevation>> (
      std::move (heights));
    slot.valid = true;
    slot.gpu_pending = true;
    // Writers hold m_slots_mutex. Publish the tile's identity with its
    // heights before exposing the new revision to readers.
    slot.installed_at = m_revision.load (std::memory_order_relaxed) + 1;
    publish_snapshot_locked (true);
  }

  void FineTerrainCache::prime_around (plan_position_t at, int half_span) {
    if (!m_active || !std::isfinite (meters_value (x_of (at))) ||
        !std::isfinite (meters_value (z_of (at))))
      return;
    const scale_factor_t gx = quantity_cast<scale_factor> (
      wrap_coordinate (x_of (at), m_coarse_domain.period_x ()) /
      m_coarse_domain.spacing_x ());
    const scale_factor_t gz = quantity_cast<scale_factor> (
      wrap_coordinate (z_of (at), m_coarse_domain.period_z ()) /
      m_coarse_domain.spacing_z ());
    if (!std::isfinite (gx.numerical_value_in (one)) ||
        !std::isfinite (gz.numerical_value_in (one)))
      return;
    const int cam_tx = wrap_tile (
      static_cast<int> (std::floor (gx.numerical_value_in (one) /
                                    static_cast<float> (tile_coarse))),
      m_tiles_x);
    const int cam_tz = wrap_tile (
      static_cast<int> (std::floor (gz.numerical_value_in (one) /
                                    static_cast<float> (tile_coarse))),
      m_tiles_z);
    const int new_ox =
      m_tiles_x <= window_tiles ? 0 : wrap_tile (cam_tx - 3, m_tiles_x);
    const int new_oz =
      m_tiles_z <= window_tiles ? 0 : wrap_tile (cam_tz - 3, m_tiles_z);

    std::vector<std::pair<int, int>> needed;
    {
      std::unique_lock<std::shared_mutex> slock (m_slots_mutex);
      move_window_locked (new_ox, new_oz);
      std::array<bool, slot_count> requested {};
      const int rx_lim = std::min (half_span, m_window_x / 2);
      const int rz_lim = std::min (half_span, m_window_z / 2);
      for (int dz = -rz_lim; dz <= rz_lim; ++dz)
        for (int dx = -rx_lim; dx <= rx_lim; ++dx) {
          const int tx = wrap_tile (cam_tx + dx, m_tiles_x);
          const int tz = wrap_tile (cam_tz + dz, m_tiles_z);
          auto& seen =
            requested[static_cast<std::size_t> (slot_index_for (tx, tz))];
          if (!seen && needed_locked (tx, tz)) {
            seen = true;
            needed.emplace_back (tx, tz);
          }
        }
    }

    if (!needed.empty ()) {
      std::vector<std::vector<SurfaceElevation>> results (needed.size ());
      parallel_for (
        needed.size (), 1, [&] (std::size_t begin, std::size_t end) {
          for (std::size_t i = begin; i < end; ++i)
            results[i] = refine_one (needed[i].first, needed[i].second);
        });
      for (std::size_t i = 0; i < needed.size (); ++i)
        install_tile (
          needed[i].first, needed[i].second, std::move (results[i]));
    }
    update_focus (at);
  }

  void FineTerrainCache::update_focus (plan_position_t at) {
    if (!m_active || !std::isfinite (meters_value (x_of (at))) ||
        !std::isfinite (meters_value (z_of (at))))
      return;
    const scale_factor_t gx = quantity_cast<scale_factor> (
      wrap_coordinate (x_of (at), m_coarse_domain.period_x ()) /
      m_coarse_domain.spacing_x ());
    const scale_factor_t gz = quantity_cast<scale_factor> (
      wrap_coordinate (z_of (at), m_coarse_domain.period_z ()) /
      m_coarse_domain.spacing_z ());
    if (!std::isfinite (gx.numerical_value_in (one)) ||
        !std::isfinite (gz.numerical_value_in (one)))
      return;
    const int cam_tx = wrap_tile (
      static_cast<int> (std::floor (gx.numerical_value_in (one) /
                                    static_cast<float> (tile_coarse))),
      m_tiles_x);
    const int cam_tz = wrap_tile (
      static_cast<int> (std::floor (gz.numerical_value_in (one) /
                                    static_cast<float> (tile_coarse))),
      m_tiles_z);
    const int new_ox =
      m_tiles_x <= window_tiles ? 0 : wrap_tile (cam_tx - 3, m_tiles_x);
    const int new_oz =
      m_tiles_z <= window_tiles ? 0 : wrap_tile (cam_tz - 3, m_tiles_z);

    {
      std::unique_lock lock (m_slots_mutex);
      // A settled camera needs no queue scan. The first prime and any
      // replacement of the earthworks have an invalid focus.
      if (cam_tx == m_focus_tx && cam_tz == m_focus_tz)
        return;
      m_focus_tx = cam_tx;
      m_focus_tz = cam_tz;
      move_window_locked (new_ox, new_oz);
    }
#ifdef __EMSCRIPTEN__
    // The site planner grades the coarse heights in place after creating
    // this cache. Give workers their copy at first focus, once it matches
    // the surface used by the synchronous spawn prime.
    if (m_web_workers.empty ()) {
      const char* workers = moppe::environment ("MOPPE_REFINE_WORKERS");
      if (!workers || std::string_view (workers) != "0")
        start_web_workers ();
    }
#endif
    std::lock_guard lock (m_queue_mutex);
    rebuild_queue_locked (cam_tx, cam_tz);
    m_queue_cv.notify_all ();
    if (m_queue.empty () && !m_in_flight)
      m_idle_cv.notify_all ();
  }

  void FineTerrainCache::rebuild_queue_locked (int cam_tx, int cam_tz) {
    m_queue.clear ();
    std::shared_lock<std::shared_mutex> slock (m_slots_mutex);
    if (!m_has_origin)
      return;
    for (int rz = 0; rz < m_window_z; ++rz)
      for (int rx = 0; rx < m_window_x; ++rx) {
        const int tx = wrap_tile (m_origin_tx + rx, m_tiles_x);
        const int tz = wrap_tile (m_origin_tz + rz, m_tiles_z);
#ifndef __EMSCRIPTEN__
        if (std::ranges::find (m_running, PendingJob { tx, tz }) !=
            m_running.end ())
          continue;
#endif
        if (needed_locked (tx, tz))
          m_queue.push_back ({ tx, tz });
      }
    // Sort farthest-first so popping from the back refines nearest tiles first.
    std::ranges::sort (m_queue, [&] (const PendingJob& a, const PendingJob& b) {
      const int dax = toroidal_delta (a.tx, cam_tx, m_tiles_x);
      const int daz = toroidal_delta (a.tz, cam_tz, m_tiles_z);
      const int dbx = toroidal_delta (b.tx, cam_tx, m_tiles_x);
      const int dbz = toroidal_delta (b.tz, cam_tz, m_tiles_z);
      return (dax * dax + daz * daz) > (dbx * dbx + dbz * dbz);
    });
  }

#ifndef __EMSCRIPTEN__
  void FineTerrainCache::worker_loop (std::size_t index) {
    for (;;) {
      PendingJob job {};
      {
        std::unique_lock<std::mutex> qlock (m_queue_mutex);
        m_queue_cv.wait (qlock, [this] { return m_stop || !m_queue.empty (); });
        if (m_stop)
          return;
        job = m_queue.back ();
        m_queue.pop_back ();
        m_running[index] = job;
        ++m_in_flight;
      }

      // A synchronous prime can have installed a queued tile.
      bool needed;
      {
        std::shared_lock lock (m_slots_mutex);
        needed = needed_locked (job.tx, job.tz);
      }
      if (needed)
        install_tile (job.tx, job.tz, refine_one (job.tx, job.tz));

      {
        std::lock_guard<std::mutex> qlock (m_queue_mutex);
        m_running[index] = {};
        --m_in_flight;
        if (m_in_flight == 0 && m_queue.empty ())
          m_idle_cv.notify_all ();
      }
    }
  }

#endif

  void FineTerrainCache::refine_queued () {
#ifdef __EMSCRIPTEN__
    if (!m_active)
      return;
    // Workers take the tiles once one has said it is ready; until then, or
    // if none answers within a few seconds (a page without the worker's
    // script), the page refines a tile a frame itself.
    if (!m_web_workers.empty ()) {
      if (dispatch_to_web_workers ())
        return;
      if (web_clock () - m_web_workers_started < 3.0 * si::second)
        return;
    }
    PendingJob job {};
    {
      std::lock_guard<std::mutex> qlock (m_queue_mutex);
      if (m_queue.empty ())
        return;
      job = m_queue.back ();
      m_queue.pop_back ();
    }
    auto heights = refine_one (job.tx, job.tz);
    install_tile (job.tx, job.tz, std::move (heights));
#endif
  }

#ifdef __EMSCRIPTEN__
  void FineTerrainCache::start_web_workers () {
    const int cores =
      EM_ASM_INT ({ return (navigator.hardwareConcurrency | 0) || 4; });
    const int count = std::clamp (cores - 1, 1, 4);
    WebSetup setup;
    setup.width = static_cast<std::uint32_t> (m_coarse_domain.width ());
    setup.height = static_cast<std::uint32_t> (m_coarse_domain.height ());
    setup.spacing_x = m_coarse_domain.spacing_x ();
    setup.spacing_z = m_coarse_domain.spacing_z ();
    setup.drainage_size =
      static_cast<std::uint32_t> (m_coarse_drainage_log2.size ());
    setup.parameters = m_parameters;
    const std::size_t heights_bytes =
      m_coarse_heights.size () * sizeof (SurfaceElevation);
    std::vector<char> message (sizeof setup + heights_bytes +
                               m_coarse_drainage_log2.size ());
    std::memcpy (
      message.data () + sizeof setup, m_coarse_heights.data (), heights_bytes);
    if (!m_coarse_drainage_log2.empty ())
      std::memcpy (message.data () + sizeof setup + heights_bytes,
                   m_coarse_drainage_log2.data (),
                   m_coarse_drainage_log2.size ());
    for (int i = 0; i < count; ++i) {
      WebWorker worker;
      worker.handle = emscripten_create_worker ("moppe-refine-worker.js");
      setup.worker = i;
      std::memcpy (message.data (), &setup, sizeof setup);
      emscripten_call_worker (worker.handle,
                              "moppe_refine_setup",
                              message.data (),
                              static_cast<int> (message.size ()),
                              on_web_worker_ready,
                              this);
      m_web_workers.push_back (worker);
    }
    m_web_workers_started = web_clock ();
  }

  void FineTerrainCache::on_web_worker_ready (char* data, int size, void* arg) {
    auto* cache = static_cast<FineTerrainCache*> (arg);
    std::int32_t index = -1;
    if (size >= static_cast<int> (sizeof index))
      std::memcpy (&index, data, sizeof index);
    if (index >= 0 && index < static_cast<int> (cache->m_web_workers.size ()))
      cache->m_web_workers[static_cast<std::size_t> (index)].ready = true;
    cache->dispatch_to_web_workers ();
  }

  void FineTerrainCache::on_web_worker_tile (char* data, int size, void* arg) {
    auto* cache = static_cast<FineTerrainCache*> (arg);
    WebJob job;
    if (size < static_cast<int> (sizeof job))
      return;
    std::memcpy (&job, data, sizeof job);
    for (WebWorker& worker : cache->m_web_workers)
      if (worker.busy && worker.tx == job.tx && worker.tz == job.tz)
        worker.busy = false;
    {
      std::lock_guard<std::mutex> qlock (cache->m_queue_mutex);
      --cache->m_in_flight;
    }
    const std::size_t cells = tile_fine * tile_fine;
    if (static_cast<std::size_t> (size) ==
        sizeof job + cells * sizeof (SurfaceElevation)) {
      std::vector<SurfaceElevation> heights (cells);
      std::memcpy (
        heights.data (), data + sizeof job, cells * sizeof (SurfaceElevation));
      cache->install_tile (job.tx, job.tz, std::move (heights));
    } else {
      std::unique_lock lock (cache->m_slots_mutex);
      cache->m_focus_tx = cache->m_focus_tz = -1;
    }
    // Keep the workers fed between frames too.
    cache->dispatch_to_web_workers ();
  }

  // Hands the nearest wanted tiles to idle ready workers; says whether any
  // worker is ready at all.
  bool FineTerrainCache::dispatch_to_web_workers () {
    bool any_ready = false;
    for (WebWorker& worker : m_web_workers) {
      if (!worker.ready)
        continue;
      any_ready = true;
      if (worker.busy)
        continue;
      PendingJob job {};
      bool have = false;
      {
        std::lock_guard<std::mutex> qlock (m_queue_mutex);
        std::shared_lock<std::shared_mutex> slock (m_slots_mutex);
        while (!have && !m_queue.empty ()) {
          job = m_queue.back ();
          m_queue.pop_back ();
          const bool taken =
            std::ranges::any_of (m_web_workers, [&] (const WebWorker& other) {
              return other.busy && other.tx == job.tx && other.tz == job.tz;
            });
          have = !taken && needed_locked (job.tx, job.tz);
        }
        if (have)
          ++m_in_flight;
      }
      if (!have)
        break;
      worker.busy = true;
      worker.tx = job.tx;
      worker.tz = job.tz;
      WebJob message { job.tx, job.tz };
      emscripten_call_worker (worker.handle,
                              "moppe_refine_tile",
                              reinterpret_cast<char*> (&message),
                              sizeof message,
                              on_web_worker_tile,
                              this);
    }
    return any_ready;
  }
#endif

  bool FineTerrainCache::pop_ready_gpu_tile (ReadyTile& out) {
    if (!m_active)
      return false;
    std::unique_lock<std::shared_mutex> slock (m_slots_mutex);
    int best_idx = -1;
    int best_dist2 = std::numeric_limits<int>::max ();
    for (int idx = 0; idx < slot_count; ++idx) {
      const Slot& s = m_slots[static_cast<std::size_t> (idx)];
      if (!s.valid || !s.gpu_pending)
        continue;
      const int dx = toroidal_delta (s.tx, m_focus_tx, m_tiles_x);
      const int dz = toroidal_delta (s.tz, m_focus_tz, m_tiles_z);
      const int dist2 = dx * dx + dz * dz;
      if (dist2 < best_dist2) {
        best_dist2 = dist2;
        best_idx = idx;
      }
    }
    if (best_idx < 0)
      return false;
    Slot& s = m_slots[static_cast<std::size_t> (best_idx)];
    s.gpu_pending = false;
    out.tx = s.tx;
    out.tz = s.tz;
    out.slot_x = best_idx % window_tiles;
    out.slot_z = best_idx / window_tiles;
    out.heights = s.heights;
    return true;
  }

  void FineTerrainCache::wait_idle () {
    std::unique_lock<std::mutex> qlock (m_queue_mutex);
    m_idle_cv.wait (qlock,
                    [this] { return m_queue.empty () && m_in_flight == 0; });
  }

  FineTerrainCache::WindowState FineTerrainCache::window_state () const {
    WindowState state {};
    if (!m_active)
      return state;
    std::shared_lock<std::shared_mutex> slock (m_slots_mutex);
    if (!m_has_origin)
      return state;
    state.origin_tx = m_origin_tx;
    state.origin_tz = m_origin_tz;
    state.tiles_x = m_tiles_x;
    state.tiles_z = m_tiles_z;
    state.tile_coarse_cells = static_cast<int> (tile_coarse);
    state.window_side = window_tiles;
    state.revision = m_revision.load (std::memory_order_acquire);
    for (int sz = 0; sz < window_tiles; ++sz)
      for (int sx = 0; sx < window_tiles; ++sx) {
        const Slot& s =
          m_slots[static_cast<std::size_t> (sz * window_tiles + sx)];
        if (s.valid && !s.gpu_pending && in_window_locked (s.tx, s.tz)) {
          const int word = sz / 2;
          const int bit = (sz % 2) * window_tiles + sx;
          state.valid_mask[static_cast<std::size_t> (word)] |=
            static_cast<std::uint16_t> (1u << bit);
        }
      }
    return state;
  }

  bool FineTerrainCache::Snapshot::in_window (int tx, int tz) const noexcept {
    if (!has_origin)
      return false;
    const int rx = wrap_tile (tx - origin_tx, tiles_x);
    const int rz = wrap_tile (tz - origin_tz, tiles_z);
    return rx < window_x && rz < window_z;
  }

  namespace {
    using FineCoord = mp_units::quantity<scale_factor[one], double>;

    // sample_coarse_bicubic centres the subcells on each coarse sample.
    FineCoord fine_coord (meters_t at, meters_t spacing) noexcept {
      constexpr auto factor = FineTerrainSnapshot::factor;
      // Promote before division so whole laps don't round away part of
      // the subcell fraction before we wrap.
      const auto coarse =
        (mp_units::value_cast<double> (at) / spacing).numerical_value_in (one);
      return (coarse * factor + 0.5 * (factor - 1)) * scale_factor[one];
    }

    // Include both bilinear taps, even when only the upper one crosses a
    // tile boundary. Wrap after computing the span so seams and full laps
    // work alike. Stop after one lap in each direction.
    auto tile_range (meters_t lo, meters_t hi, meters_t step, int n) {
      constexpr auto tile_fine = FineTerrainSnapshot::tile_fine;
      const auto a = fine_coord (lo, step).numerical_value_in (one);
      const auto b = fine_coord (hi, step).numerical_value_in (one);
      if (!std::isfinite (a) || !std::isfinite (b) || b < a || n <= 0)
        return std::pair { 0, 0 };
      const auto start = std::floor (a / tile_fine);
      const auto end = std::floor ((b + 1) / tile_fine);
      const int origin = static_cast<int> (std::fmod (start, n));
      const int count =
        static_cast<int> (std::min<double> (n, end - start + 1));
      return std::pair { origin, count };
    }
  }

  std::shared_ptr<const FineTerrainCache::Snapshot>
  FineTerrainCache::snapshot_around (plan_position_t centre,
                                     meters_t radius) const {
    if (!m_active)
      return nullptr;
    auto snap = std::make_shared<Snapshot> (m_coarse_domain);
    std::shared_ptr<const SiteEarthworks> pads;
    {
      std::shared_lock lock (m_slots_mutex);
      if (m_snapshot)
        *snap = *m_snapshot;
      pads = m_earthworks;
    }
    const auto span = [radius] (meters_t c, meters_t step, int n) {
      const auto [first, count] = tile_range (c - radius, c + radius, step, n);
      const int kept = std::min (window_tiles, count);
      return std::pair { wrap_tile (first + (count - kept) / 2, n), kept };
    };
    snap->tiles_x = m_tiles_x;
    snap->tiles_z = m_tiles_z;
    std::tie (snap->origin_tx, snap->window_x) =
      span (x_of (centre), m_coarse_domain.spacing_x (), m_tiles_x);
    std::tie (snap->origin_tz, snap->window_z) =
      span (z_of (centre), m_coarse_domain.spacing_z (), m_tiles_z);
    snap->has_origin = true;
    const auto count =
      static_cast<std::size_t> (snap->window_x * snap->window_z);
    parallel_for (count, 1, [&] (std::size_t begin, std::size_t end) {
      for (std::size_t i = begin; i < end; ++i) {
        const int col = static_cast<int> (i) % snap->window_x;
        const int row = static_cast<int> (i) / snap->window_x;
        const int x = wrap_tile (snap->origin_tx + col, m_tiles_x);
        const int z = wrap_tile (snap->origin_tz + row, m_tiles_z);
        auto& slot =
          snap->slots[static_cast<std::size_t> (slot_index_for (x, z))];
        if (slot.tx == x && slot.tz == z && slot.heights)
          continue;
        {
          const std::lock_guard lock (m_surveyed_mutex);
          const auto kept = m_surveyed.find ({ x, z });
          if (kept != m_surveyed.end () && kept->second.pads == pads)
            if (auto heights = kept->second.heights.lock ()) {
              slot = { x, z, std::move (heights) };
              continue;
            }
        }
        auto h = refine_one (x, z);
        finish_ground (x, z, pads.get (), h);
        slot = { x,
                 z,
                 std::make_shared<const std::vector<SurfaceElevation>> (
                   std::move (h)) };
        const std::lock_guard lock (m_surveyed_mutex);
        m_surveyed[{ x, z }] = { pads, slot.heights };
      }
    });
    return snap;
  }

  FineTerrainSnapshot::HeightRevision
  FineTerrainSnapshot::height_revision (plan_position_t first,
                                        plan_position_t last) const noexcept {
    HeightRevision result;
    if (!has_origin)
      return result;
    const auto [tx, nx] = tile_range (
      x_of (first), x_of (last), coarse_domain.spacing_x (), tiles_x);
    const auto [tz, nz] = tile_range (
      z_of (first), z_of (last), coarse_domain.spacing_z (), tiles_z);
    static_assert (slot_count <= 64);
    for (int j = 0; j < nz; ++j)
      for (int i = 0; i < nx; ++i) {
        const int x = wrap_tile (tx + i, tiles_x);
        const int z = wrap_tile (tz + j, tiles_z);
        if (!in_window (x, z))
          continue;
        const int idx = (z % window_tiles) * window_tiles + x % window_tiles;
        const SlotView& slot = slots[static_cast<std::size_t> (idx)];
        if (!slot.heights || slot.tx != x || slot.tz != z)
          continue;
        result.mask |= std::uint64_t { 1 } << idx;
        result.latest = std::max (result.latest, slot.installed_at);
      }
    return result;
  }

  std::optional<SurfaceElevation>
  FineTerrainCache::Snapshot::sample_height (plan_position_t at) const {
    if (!has_origin)
      return std::nullopt;
    const FineCoord fine_w =
      static_cast<double> (coarse_domain.width () * factor) * scale_factor[one];
    const FineCoord fine_h =
      static_cast<double> (coarse_domain.height () * factor) *
      scale_factor[one];
    FineCoord fx = fine_coord (x_of (at), coarse_domain.spacing_x ());
    FineCoord fz = fine_coord (z_of (at), coarse_domain.spacing_z ());
    if (!std::isfinite (fx.numerical_value_in (one)) ||
        !std::isfinite (fz.numerical_value_in (one)))
      return std::nullopt;
    fx -= fine_w * std::floor ((fx / fine_w).numerical_value_in (one));
    fz -= fine_h * std::floor ((fz / fine_h).numerical_value_in (one));
    if (fx >= fine_w || fx < 0.0 * scale_factor[one])
      fx = 0.0 * scale_factor[one];
    if (fz >= fine_h || fz < 0.0 * scale_factor[one])
      fz = 0.0 * scale_factor[one];
    const int fw = static_cast<int> (coarse_domain.width () * factor);
    const int fh = static_cast<int> (coarse_domain.height () * factor);
    const int x0 = wrap_index (
      static_cast<int> (std::floor (fx.numerical_value_in (one))), fw);
    const int z0 = wrap_index (
      static_cast<int> (std::floor (fz.numerical_value_in (one))), fh);
    const proportion_t tx_frac =
      std::clamp (static_cast<float> (fx.numerical_value_in (one) -
                                      static_cast<double> (x0)),
                  0.0f,
                  1.0f) *
      proportion[one];
    const proportion_t tz_frac =
      std::clamp (static_cast<float> (fz.numerical_value_in (one) -
                                      static_cast<double> (z0)),
                  0.0f,
                  1.0f) *
      proportion[one];
    const int x1 = (x0 + 1) % fw;
    const int z1 = (z0 + 1) % fh;

    auto tap = [&] (int ix, int iz, SurfaceElevation& out) -> bool {
      const int tile_x = ix / static_cast<int> (tile_fine);
      const int tile_z = iz / static_cast<int> (tile_fine);
      if (!in_window (tile_x, tile_z))
        return false;
      const int idx = (tile_z & (window_tiles - 1)) * window_tiles +
                      (tile_x & (window_tiles - 1));
      const SlotView& s = slots[static_cast<std::size_t> (idx)];
      if (!s.heights || s.tx != tile_x || s.tz != tile_z)
        return false;
      const int lx = ix % static_cast<int> (tile_fine);
      const int lz = iz % static_cast<int> (tile_fine);
      out = (*s.heights)[static_cast<std::size_t> (lz) * tile_fine +
                         static_cast<std::size_t> (lx)];
      return true;
    };

    SurfaceElevation h00 {}, h10 {}, h01 {}, h11 {};
    if (!tap (x0, z0, h00) || !tap (x1, z0, h10) || !tap (x0, z1, h01) ||
        !tap (x1, z1, h11))
      return std::nullopt;
    const SurfaceElevation h0 =
      h00 + (h10 - h00) * tx_frac.numerical_value_in (one);
    const SurfaceElevation h1 =
      h01 + (h11 - h01) * tx_frac.numerical_value_in (one);
    return h0 + (h1 - h0) * tz_frac.numerical_value_in (one);
  }

  std::optional<TerrainNormal>
  FineTerrainCache::Snapshot::sample_normal (plan_position_t at) const {
    if (!has_origin)
      return std::nullopt;
    const meters_t step_x =
      coarse_domain.spacing_x () / static_cast<float> (factor);
    const meters_t step_z =
      coarse_domain.spacing_z () / static_cast<float> (factor);
    const auto hx0 =
      sample_height (plan_position (x_of (at) - step_x, z_of (at)));
    const auto hx1 =
      sample_height (plan_position (x_of (at) + step_x, z_of (at)));
    const auto hz0 =
      sample_height (plan_position (x_of (at), z_of (at) - step_z));
    const auto hz1 =
      sample_height (plan_position (x_of (at), z_of (at) + step_z));
    if (!hx0 || !hx1 || !hz0 || !hz1)
      return std::nullopt;
    const grade_t dhdx = quantity_cast<grade> (
      quantity_cast<isq::length> (*hx1 - *hx0) / (2.0f * step_x));
    const grade_t dhdz = quantity_cast<grade> (
      quantity_cast<isq::length> (*hz1 - *hz0) / (2.0f * step_z));
    return normalized (Vec3 (-dhdx.numerical_value_in (one),
                             1.0f,
                             -dhdz.numerical_value_in (one))) *
           terrain_normal[one];
  }

  std::shared_ptr<const FineTerrainCache::Snapshot>
  FineTerrainCache::snapshot () const {
    if (!m_active)
      return nullptr;
    std::shared_lock<std::shared_mutex> slock (m_slots_mutex);
    return m_snapshot;
  }

  // Leaves a tile to spare all round for the taps of a sample, so it only
  // answers for places the snapshot would certainly turn down.
  bool FineTerrainCache::far_outside (plan_position_t at) const noexcept {
    const auto window = m_window.load (std::memory_order_acquire);
    if (window == no_window)
      return true;
    const auto beyond =
      [] (meters_t p, meters_t step, int n, std::uint32_t origin, int size) {
        const int tile = tile_range (p, p, step, n).first;
        return wrap_tile (tile - static_cast<int> (origin) + 1, n) >= size + 2;
      };
    return beyond (x_of (at),
                   m_coarse_domain.spacing_x (),
                   m_tiles_x,
                   std::uint32_t (window >> 32),
                   m_window_x) ||
           beyond (z_of (at),
                   m_coarse_domain.spacing_z (),
                   m_tiles_z,
                   std::uint32_t (window),
                   m_window_z);
  }

  std::optional<SurfaceElevation>
  FineTerrainCache::sample_height (plan_position_t at) const {
    if (far_outside (at))
      return std::nullopt;
    const auto snap = snapshot ();
    return snap ? snap->sample_height (at) : std::nullopt;
  }

  std::optional<TerrainNormal>
  FineTerrainCache::sample_normal (plan_position_t at) const {
    if (far_outside (at))
      return std::nullopt;
    const auto snap = snapshot ();
    return snap ? snap->sample_normal (at) : std::nullopt;
  }
}

#if defined(__EMSCRIPTEN__) && defined(MOPPE_REFINE_WORKER)
// The Web Worker's side (moppe-refine-worker.js, built with
// BUILD_AS_WORKER from this file and the terrain sources): it keeps the
// coarse torus it is sent and refines the tiles it is asked for.
extern "C" {
EMSCRIPTEN_KEEPALIVE void moppe_refine_setup (char* data, int size) {
  using namespace moppe::terrain;
  WebSetup setup;
  if (!data || size < static_cast<int> (sizeof setup))
    return;
  std::memcpy (&setup, data, sizeof setup);
  if (setup.width <= 0 || setup.height <= 0)
    return;
  const std::size_t cells = static_cast<std::size_t> (setup.width) *
                            static_cast<std::size_t> (setup.height);
  if (cells / static_cast<std::size_t> (setup.width) !=
        static_cast<std::size_t> (setup.height) ||
      cells >
        std::numeric_limits<std::size_t>::max () / sizeof (SurfaceElevation))
    return;
  const std::size_t heights_bytes = cells * sizeof (SurfaceElevation);
  const std::size_t payload = static_cast<std::size_t> (size) - sizeof setup;
  if (payload < heights_bytes || payload - heights_bytes != setup.drainage_size)
    return;
  std::vector<SurfaceElevation> heights (cells);
  std::memcpy (heights.data (), data + sizeof setup, heights_bytes);
  std::vector<std::uint8_t> drainage (setup.drainage_size);
  if (!drainage.empty ())
    std::memcpy (
      drainage.data (), data + sizeof setup + heights_bytes, drainage.size ());
  web_worker_state.emplace (WebWorkerState {
    .domain = TerrainDomain (
      setup.width, setup.height, setup.spacing_x, setup.spacing_z),
    .heights = std::move (heights),
    .parameters = setup.parameters,
    .drainage = std::move (drainage),
  });
  emscripten_worker_respond (reinterpret_cast<char*> (&setup.worker),
                             sizeof setup.worker);
}

EMSCRIPTEN_KEEPALIVE void moppe_refine_tile (char* data, int size) {
  using namespace moppe::terrain;
  WebJob job;
  if (!web_worker_state || size != static_cast<int> (sizeof job)) {
    emscripten_worker_respond (data, size);
    return;
  }
  std::memcpy (&job, data, sizeof job);
  const WebWorkerState& state = *web_worker_state;
  const std::vector<SurfaceElevation> heights =
    FineTerrainCache::refine_tile_at (state.domain,
                                      state.heights,
                                      state.parameters,
                                      state.drainage,
                                      job.tx,
                                      job.tz);
  std::vector<char> reply (sizeof job +
                           heights.size () * sizeof (SurfaceElevation));
  std::memcpy (reply.data (), &job, sizeof job);
  std::memcpy (reply.data () + sizeof job,
               heights.data (),
               heights.size () * sizeof (SurfaceElevation));
  emscripten_worker_respond (reply.data (), static_cast<int> (reply.size ()));
}
}
#endif
