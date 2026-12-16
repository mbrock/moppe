#include <atelier/flight/tiles.hh>

#include <moppe/parallel.hh>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>
#include <stdexcept>
#include <utility>

namespace moppe::flight {
  int Tile::slot () const {
    // The mask also wraps negative world indices, without truncating
    // negative coordinates towards zero as a remainder would.
    return (level * across + (z & (across - 1))) * across + (x & (across - 1));
  }

  meters_t Tile::spacing () const {
    return static_cast<float> (2 << level) * u::m;
  }

  plan_position_t Tile::origin () const {
    return plan_position (x * cells * spacing (), z * cells * spacing ());
  }

  void
  sample_tile (const terrain::ElevationField& field, Tile tile, Upload& out) {
    // Ghost rows on all four sides supply central differences at both
    // spacings. A shared vertex gets the same normal from either tile.
    constexpr int stride = side + 4;
    std::array<meters_t, stride * stride> grid;
    const auto at = [&] (int x, int z) -> meters_t& {
      return grid[(z + 2) * stride + x + 2];
    };
    const auto step = tile.spacing ();
    for (int z = -2; z <= cells + 2; ++z) {
      for (int x = -2; x <= cells + 2; ++x) {
        const auto point = plan_position ((tile.x * cells + x) * step,
                                          (tile.z * cells + z) * step);
        at (x, z) = terrain::surface_elevation_value (field (point)) * u::m;
      }
    }

    const auto pack = [&] (int x, int z, int d) -> std::array<float, 4> {
      const auto w = at (x - d, z), e = at (x + d, z);
      const auto n = at (x, z - d), s = at (x, z + d);
      const auto h = at (x, z);
      const auto width = 2 * d * step;
      return { meters_value (h),
               ((e - w) / width).numerical_value_in (one),
               ((s - n) / width).numerical_value_in (one),
               ((w + e + n + s - 4 * h) / width).numerical_value_in (one) };
    };

    out.patch = { tile, at (0, 0), at (0, 0) };
    for (int z = 0; z <= cells; ++z) {
      for (int x = 0; x <= cells; ++x) {
        auto& vertex = out.vertices[z * side + x];
        vertex.fine = pack (x, z, 1);
        const auto a = pack (x - (x & 1), z - (z & 1), 2);
        const auto b = pack (x + (x & 1), z + (z & 1), 2);
        for (int i = 0; i < 4; ++i)
          vertex.parent[i] = (a[i] + b[i]) * 0.5f;
        out.patch.low = std::min (out.patch.low, at (x, z));
        out.patch.high = std::max (out.patch.high, at (x, z));
      }
    }
  }

  Tiles::Tiles (terrain::ElevationField field) : m_field (std::move (field)) {
    m_visible.reserve (cover);
    m_wanted.reserve (cover);
  }

  Tiles::Layout Tiles::layout (plan_position_t eye) {
    Layout centres;
    for (int i = 0; i < rings; ++i) {
      const auto unit = 2 * cells * Tile { 0, 0, i }.spacing ();
      const auto centre = [unit] (meters_t coordinate) {
        return 2 * static_cast<int> (std::floor (
                     (coordinate / unit).numerical_value_in (one) + 0.5f));
      };
      centres[i] = { centre (x_of (eye)), centre (z_of (eye)) };
    }
    return centres;
  }

  void Tiles::request (Layout layout) {
    m_next = layout;
    m_wanted.clear ();
    std::vector<Tile> missing;
    for (int i = 0; i < rings; ++i) {
      const Centre c = layout[i];
      for (int z = c.z - 4; z < c.z + 4; ++z) {
        for (int x = c.x - 4; x < c.x + 4; ++x) {
          if (i > 0) {
            const Centre fine = layout[i - 1];
            if (x >= fine.x / 2 - 2 && x < fine.x / 2 + 2 &&
                z >= fine.z / 2 - 2 && z < fine.z / 2 + 2)
              continue;
          }
          const Tile tile { x, z, i };
          m_wanted.push_back (tile);
          const auto& cached = m_cache[tile.slot ()];
          if (!cached || cached->tile != tile)
            missing.push_back (tile);
        }
      }
    }
    m_job = std::async (
      std::launch::async, [field = m_field, work = std::move (missing)] {
        std::vector<Upload> result (work.size ());
        std::vector<std::exception_ptr> failures (work.size ());
        parallel_chunks (
          work.size (), 8, [&] (std::size_t begin, std::size_t end) {
            try {
              for (std::size_t i = begin; i < end; ++i)
                sample_tile (field, work[i], result[i]);
            } catch (...) {
              failures[begin] = std::current_exception ();
            }
          });
        for (const auto& error : failures)
          if (error)
            std::rethrow_exception (error);
        return result;
      });
  }

  void Tiles::prime (plan_position_t eye) {
    if (m_current || m_job.valid ())
      throw std::logic_error ("Flight tiles already started");
    request (layout (eye));
  }

  bool Tiles::ready () const {
    return m_job.valid () && m_job.wait_for (std::chrono::seconds (0)) ==
                               std::future_status::ready;
  }

  void Tiles::install () {
    m_uploads = m_job.get ();
    for (const auto& upload : m_uploads)
      m_cache[upload.patch.tile.slot ()] = upload.patch;
    m_visible.clear ();
    for (const Tile tile : m_wanted)
      m_visible.push_back (*m_cache[tile.slot ()]);
    m_current = m_next;
  }

  std::span<const Upload> Tiles::follow (plan_position_t eye,
                                         bool synchronous) {
    using namespace std::chrono_literals;
    const Layout wanted = layout (eye);
    if (!m_job.valid () && m_current != wanted)
      request (wanted);
    if (!m_job.valid ())
      return {};
    if (m_current && !synchronous &&
        m_job.wait_for (0s) != std::future_status::ready)
      return {};
    // A cut can overtake a pending scroll. Discard its uninstalled pages
    // before comparing the new layout to the actual GPU cache.
    if (synchronous && m_next != wanted) {
      (void)m_job.get ();
      request (wanted);
    }
    install ();
    return m_uploads;
  }

  plan_position_t Tiles::focus (plan_position_t eye) const {
    // Keep every outer edge fully morphed and every inner edge untouched,
    // even if the worker is a few frames behind a fast-moving camera.
    for (int i = 0; i < rings; ++i) {
      const auto size = cells * Tile { 0, 0, i }.spacing ();
      const auto c = m_current.value ()[i];
      const auto clamp = [size] (meters_t p, int centre) {
        return std::clamp (p, (centre - 1) * size, (centre + 1) * size);
      };
      eye = plan_position (clamp (x_of (eye), c.x), clamp (z_of (eye), c.z));
    }
    return eye;
  }
}
