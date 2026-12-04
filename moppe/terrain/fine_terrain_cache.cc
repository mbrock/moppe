// On-demand background fine terrain tile cache.

#include <moppe/parallel.hh>
#include <moppe/terrain/fine_terrain_cache.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <cstring>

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
  }

  FineTerrainCache::FineTerrainCache (
    TerrainDomain coarse_domain,
    std::span<const SurfaceElevation> coarse_heights,
    TileRefinementParameters parameters,
    std::span<const std::uint8_t> coarse_drainage_log2)
      : m_coarse_domain (coarse_domain), m_coarse_heights (coarse_heights),
        m_parameters (std::move (parameters)),
        m_coarse_drainage_log2 (coarse_drainage_log2) {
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
    if (m_active)
      m_worker = std::thread ([this] { worker_loop (); });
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
    if (m_worker.joinable ())
      m_worker.join ();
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
    const TileBounds bounds {
      .origin_x = static_cast<std::size_t> (tx) * tile_coarse,
      .origin_z = static_cast<std::size_t> (tz) * tile_coarse,
      .coarse_width = tile_coarse,
      .coarse_height = tile_coarse,
    };
    TileRefinementResult res = refine_tile (m_coarse_domain,
                                            m_coarse_heights,
                                            bounds,
                                            m_parameters,
                                            {},
                                            m_coarse_drainage_log2);
    return std::move (res.heights);
  }

  void FineTerrainCache::install_tile_locked (
    int tx, int tz, std::vector<SurfaceElevation>&& heights) {
    if (!in_window_locked (tx, tz))
      return;
    Slot& slot = m_slots[static_cast<std::size_t> (slot_index_for (tx, tz))];
    slot.tx = tx;
    slot.tz = tz;
    slot.heights = std::move (heights);
    slot.valid = true;
    slot.gpu_pending = true;
    m_revision.fetch_add (1, std::memory_order_release);
  }

  void FineTerrainCache::prime_around (plan_position_t at, int half_span) {
    if (!m_active)
      return;
    const scale_factor_t gx =
      quantity_cast<scale_factor> (x_of (at) / m_coarse_domain.spacing_x ());
    const scale_factor_t gz =
      quantity_cast<scale_factor> (z_of (at) / m_coarse_domain.spacing_z ());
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
      if (!m_has_origin || new_ox != m_origin_tx || new_oz != m_origin_tz) {
        m_origin_tx = new_ox;
        m_origin_tz = new_oz;
        m_has_origin = true;
        for (Slot& s : m_slots) {
          if (s.valid && !in_window_locked (s.tx, s.tz)) {
            s.valid = false;
            s.gpu_pending = false;
            s.tx = s.tz = -1;
            std::vector<SurfaceElevation> ().swap (s.heights);
          }
        }
      }
      const int rx_lim = std::min (half_span, m_window_x / 2);
      const int rz_lim = std::min (half_span, m_window_z / 2);
      for (int dz = -rz_lim; dz <= rz_lim; ++dz)
        for (int dx = -rx_lim; dx <= rx_lim; ++dx) {
          const int tx = wrap_tile (cam_tx + dx, m_tiles_x);
          const int tz = wrap_tile (cam_tz + dz, m_tiles_z);
          if (!in_window_locked (tx, tz))
            continue;
          const Slot& s =
            m_slots[static_cast<std::size_t> (slot_index_for (tx, tz))];
          if (!s.valid || s.tx != tx || s.tz != tz)
            needed.emplace_back (tx, tz);
        }
    }

    if (!needed.empty ()) {
      std::vector<std::vector<SurfaceElevation>> results (needed.size ());
      parallel_for (
        needed.size (), 1, [&] (std::size_t begin, std::size_t end) {
          for (std::size_t i = begin; i < end; ++i)
            results[i] = refine_one (needed[i].first, needed[i].second);
        });
      std::unique_lock<std::shared_mutex> slock (m_slots_mutex);
      for (std::size_t i = 0; i < needed.size (); ++i)
        install_tile_locked (
          needed[i].first, needed[i].second, std::move (results[i]));
    }
    update_focus (at);
  }

  void FineTerrainCache::update_focus (plan_position_t at) {
    if (!m_active)
      return;
    const scale_factor_t gx =
      quantity_cast<scale_factor> (x_of (at) / m_coarse_domain.spacing_x ());
    const scale_factor_t gz =
      quantity_cast<scale_factor> (z_of (at) / m_coarse_domain.spacing_z ());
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

    bool window_changed = false;
    {
      std::unique_lock<std::shared_mutex> slock (m_slots_mutex);
      if (!m_has_origin || new_ox != m_origin_tx || new_oz != m_origin_tz) {
        m_origin_tx = new_ox;
        m_origin_tz = new_oz;
        m_has_origin = true;
        window_changed = true;
        bool evicted = false;
        for (Slot& s : m_slots) {
          if (s.valid && !in_window_locked (s.tx, s.tz)) {
            s.valid = false;
            s.gpu_pending = false;
            s.tx = s.tz = -1;
            std::vector<SurfaceElevation> ().swap (s.heights);
            evicted = true;
          }
        }
        if (evicted)
          m_revision.fetch_add (1, std::memory_order_release);
      }
    }

    if (window_changed) {
      std::lock_guard<std::mutex> qlock (m_queue_mutex);
      rebuild_queue_locked (cam_tx, cam_tz);
      m_queue_cv.notify_all ();
    } else {
      // Ensure any tiles not yet refined in the initial primed window are
      // queued on the first update_focus after prime_around.
      std::lock_guard<std::mutex> qlock (m_queue_mutex);
      if (m_queue.empty () && m_in_flight == 0) {
        rebuild_queue_locked (cam_tx, cam_tz);
        if (!m_queue.empty ())
          m_queue_cv.notify_all ();
      }
    }
  }

  void FineTerrainCache::rebuild_queue_locked (int cam_tx, int cam_tz) {
    m_queue.clear ();
    const std::uint64_t gen = ++m_generation;
    std::shared_lock<std::shared_mutex> slock (m_slots_mutex);
    if (!m_has_origin)
      return;
    for (int rz = 0; rz < m_window_z; ++rz)
      for (int rx = 0; rx < m_window_x; ++rx) {
        const int tx = wrap_tile (m_origin_tx + rx, m_tiles_x);
        const int tz = wrap_tile (m_origin_tz + rz, m_tiles_z);
        const Slot& s =
          m_slots[static_cast<std::size_t> (slot_index_for (tx, tz))];
        if (s.valid && s.tx == tx && s.tz == tz)
          continue;
        m_queue.push_back ({ tx, tz, gen });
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

  void FineTerrainCache::worker_loop () {
    for (;;) {
      PendingJob job {};
      {
        std::unique_lock<std::mutex> qlock (m_queue_mutex);
        m_queue_cv.wait (qlock, [this] { return m_stop || !m_queue.empty (); });
        if (m_stop)
          return;
        job = m_queue.back ();
        m_queue.pop_back ();
        ++m_in_flight;
      }

      std::vector<SurfaceElevation> heights = refine_one (job.tx, job.tz);

      {
        std::unique_lock<std::shared_mutex> slock (m_slots_mutex);
        install_tile_locked (job.tx, job.tz, std::move (heights));
      }

      {
        std::lock_guard<std::mutex> qlock (m_queue_mutex);
        --m_in_flight;
        if (m_in_flight == 0 && m_queue.empty ())
          m_idle_cv.notify_all ();
      }
    }
  }

  bool FineTerrainCache::pop_ready_gpu_tile (ReadyTile& out) {
    if (!m_active)
      return false;
#ifdef __EMSCRIPTEN__
    // Single-threaded browser build: refine one queued tile synchronously.
    {
      PendingJob job {};
      bool have = false;
      {
        std::lock_guard<std::mutex> qlock (m_queue_mutex);
        if (!m_queue.empty ()) {
          job = m_queue.back ();
          m_queue.pop_back ();
          have = true;
        }
      }
      if (have) {
        auto heights = refine_one (job.tx, job.tz);
        std::unique_lock<std::shared_mutex> slock (m_slots_mutex);
        install_tile_locked (job.tx, job.tz, std::move (heights));
      }
    }
#endif
    std::unique_lock<std::shared_mutex> slock (m_slots_mutex);
    for (int idx = 0; idx < slot_count; ++idx) {
      Slot& s = m_slots[static_cast<std::size_t> (idx)];
      if (!s.valid || !s.gpu_pending)
        continue;
      s.gpu_pending = false;
      out.tx = s.tx;
      out.tz = s.tz;
      out.slot_x = idx % window_tiles;
      out.slot_z = idx / window_tiles;
      out.heights = s.heights;
      return true;
    }
    return false;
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

  std::optional<SurfaceElevation>
  FineTerrainCache::sample_height (plan_position_t at) const {
    if (!m_active)
      return std::nullopt;
    using GridCoord = mp_units::quantity<scale_factor[one], double>;
    const GridCoord gx =
      static_cast<double> (
        (x_of (at) / m_coarse_domain.spacing_x ()).numerical_value_in (one)) *
      scale_factor[one];
    const GridCoord gz =
      static_cast<double> (
        (z_of (at) / m_coarse_domain.spacing_z ()).numerical_value_in (one)) *
      scale_factor[one];
    const GridCoord fine_w =
      static_cast<double> (m_coarse_domain.width () * factor) *
      scale_factor[one];
    const GridCoord fine_h =
      static_cast<double> (m_coarse_domain.height () * factor) *
      scale_factor[one];
    // Align with sample_coarse_bicubic's centroid offset:
    // coarse_u = cx + (sub - 1.5) / 4  <=>  fine = 4 * coarse_u + 1.5
    const GridCoord centroid = 0.5 * (factor - 1) * scale_factor[one];
    GridCoord fx = gx * static_cast<double> (factor) + centroid;
    GridCoord fz = gz * static_cast<double> (factor) + centroid;
    fx -= fine_w * std::floor ((fx / fine_w).numerical_value_in (one));
    fz -= fine_h * std::floor ((fz / fine_h).numerical_value_in (one));
    const int x0 = static_cast<int> (std::floor (fx.numerical_value_in (one)));
    const int z0 = static_cast<int> (std::floor (fz.numerical_value_in (one)));
    const proportion_t tx_frac =
      static_cast<float> (fx.numerical_value_in (one) -
                          static_cast<double> (x0)) *
      proportion[one];
    const proportion_t tz_frac =
      static_cast<float> (fz.numerical_value_in (one) -
                          static_cast<double> (z0)) *
      proportion[one];
    const int fw = static_cast<int> (m_coarse_domain.width () * factor);
    const int fh = static_cast<int> (m_coarse_domain.height () * factor);
    const int x1 = (x0 + 1) % fw;
    const int z1 = (z0 + 1) % fh;

    std::shared_lock<std::shared_mutex> slock (m_slots_mutex);
    if (!m_has_origin)
      return std::nullopt;
    auto tap = [&] (int ix, int iz, SurfaceElevation& out) -> bool {
      const int tile_x = ix / static_cast<int> (tile_fine);
      const int tile_z = iz / static_cast<int> (tile_fine);
      if (!in_window_locked (tile_x, tile_z))
        return false;
      const Slot& s =
        m_slots[static_cast<std::size_t> (slot_index_for (tile_x, tile_z))];
      if (!s.valid || s.tx != tile_x || s.tz != tile_z)
        return false;
      const int lx = ix % static_cast<int> (tile_fine);
      const int lz = iz % static_cast<int> (tile_fine);
      out = s.heights[static_cast<std::size_t> (lz) * tile_fine +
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
  FineTerrainCache::sample_normal (plan_position_t at) const {
    if (!m_active)
      return std::nullopt;
    const meters_t step_x =
      m_coarse_domain.spacing_x () / static_cast<float> (factor);
    const meters_t step_z =
      m_coarse_domain.spacing_z () / static_cast<float> (factor);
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
}
