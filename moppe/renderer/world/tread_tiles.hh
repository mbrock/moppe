#pragma once

#include <moppe/gfx/math.hh>
#include <moppe/renderer/core/frustum.hh>
#include <moppe/spatial/finite.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

namespace moppe::nhal::world {
  // A near survey is a page of control vertices. Refine individual
  // quads within it in powers of two. At a shared edge the finer side
  // collapses onto the coarser side's samples, including across survey
  // stations with different row counts. The parent diagonal stays put.
  class TreadTiles {
  public:
    static constexpr unsigned levels = 7; // one to 64 intervals per edge
    static constexpr unsigned controls = 24576;
    static constexpr unsigned vertices = 128 * 1024;
    static_assert (vertices >= 4 * controls);
    using TileWords = std::array<float, 4>;
    using Batches = std::array<std::vector<TileWords>, levels>;

    // Only the ordinary, unsubdivided strips can skip interior rows.
    // Aim for five pixels per station on the nearest possible bank,
    // with an upper bound on the gap even at a distant bend. The
    // columns and both end rows remain identical at every level.
    static unsigned
    ribbon_lod (meters_t length, meters_t nearest, pixels_t focal) {
      if (nearest <= meters_t {} || focal <= pixels_t {})
        return 0;
      const auto step =
        std::min (1.2f * u::m, nearest * (5.f / pixels_value (focal)));
      return length <= 8.f * step ? 2 : length <= 16.f * step ? 1 : 0;
    }

    struct Page {
      unsigned rows, columns;
      plan_position_t from, to;
      meters_t elevation_a, elevation_b;
      meters_t half_width, shoulder;
      bool path, paved;
      bool field = false;
      // RoadSurface emits each survey in order. Only its first segment
      // has station zero, including on a closed course.
      std::optional<unsigned> segment {};
      bool starts_run = false;
    };

    void clear () {
      m_pages.clear ();
      m_level.clear ();
      m_excess.clear ();
      m_total = 0;
      m_cost = 0;
      m_has_field = false;
      clear_batches ();
    }

    unsigned size () const {
      return m_total;
    }

    unsigned cost () const {
      return m_cost;
    }

    const Batches& batches (bool field = false) const {
      return field ? m_floor : m_batches;
    }

    // The positions below are for choosing a sampling rate only. Keep
    // them on the survey chord. The GPU picks the actual bent section
    // and cuts the bank once per control vertex.
    bool add (const Page& page,
              position_t eye,
              bool track,
              const core::PlanFrustum* frame = nullptr) {
      const auto& p = page;
      // The bank and the tread both need at least one interval.
      // Test the size before multiplying the two unsigned dimensions.
      const auto bank = p.path ? 6u : p.paved ? 8u : 3u;
      if (p.field || p.rows < 2 || p.columns % 2 == 0 ||
          p.columns / 2 <= bank || p.rows > (controls - m_total) / p.columns ||
          !spatial::finite (eye) || !isfinite (p.elevation_a) ||
          !isfinite (p.elevation_b) || !isfinite (p.half_width) ||
          !isfinite (p.shoulder) || p.shoulder < meters_t {} ||
          (p.paved && (p.path || p.shoulder <= .055f * u::m)) ||
          p.half_width <= (p.paved ? .055f * u::m : meters_t {}))
        return false;
      const auto count = p.rows * p.columns;
      const auto segment = p.to - p.from;
      const auto len = length (segment);
      if (!isfinite (len) || len < .001f * u::m)
        return false;
      const auto dir = direction_of (segment);
      const auto local = plan (eye) - p.from;
      const auto along = meters_t (dot (local, dir));
      const auto right = plan_value (dir);
      const auto side = right.x () * z_of (local) - right.z () * x_of (local);
      const auto dy = y_of (eye);
      const auto span = p.half_width + p.shoulder;
      const auto radius = span + (p.path ? 2.4f : 1.5f) * u::m;
      const auto at = std::clamp (along, meters_t {}, len);
      const auto y = p.elevation_a + (p.elevation_b - p.elevation_a) *
                                       (at / len).numerical_value_in (one);
      // A height difference is possible up to nine metres away, and
      // the ruts of an unsealed road have a silhouette to eighteen.
      // Allow for the width of a mitre and a bent centreline.
      const bool worn = !p.path && !p.paved;
      const auto extent = (worn ? 18.f : 10.f) * u::m;
      const auto reach = extent - .5f * u::m + p.half_width;
      if (abs (along - at) > reach ||
          abs (side) > reach + p.shoulder + 1.f * u::m ||
          abs (dy - y) > 12.f * u::m + radius)
        return false;

      const auto start = unsigned (m_level.size ());
      m_pages.push_back ({ p, m_total, start });
      m_total += count;
      const auto advance = len / float (p.rows - 1);
      const auto h = (p.columns - 1) / 2;
      const auto flat = float (h - bank);
      const auto edge = p.paved ? p.half_width - .055f * u::m : span;
      const auto pitch = edge / flat;
      const auto apron = (radius - edge) / (float (h) - flat);
      for (unsigned r = 0; r + 1 < p.rows; ++r) {
        const auto t = (float (r) + .5f) / float (p.rows - 1);
        const auto ds = t * len - along;
        const auto dh =
          p.elevation_a + (p.elevation_b - p.elevation_a) * t - dy;
        const auto ahead = ds * ds + dh * dh;
        for (unsigned c = 0; c + 1 < p.columns; ++c) {
          const auto column = float (h) - float (c) - .5f;
          const auto x = std::abs (column);
          auto lateral =
            std::min (x, flat) * pitch + std::max (0.f, x - flat) * apron;
          auto breadth = x < flat ? pitch : apron;
          if (p.paved && x > flat) {
            // Mirror ribbon-control's single bevel, four shoulder
            // intervals and three longer intervals into the batter.
            const auto off = x - flat;
            if (off < 1.f) {
              lateral = p.half_width;
              breadth = .11f * u::m;
            } else if (off < 5.f) {
              breadth = (p.shoulder - .055f * u::m) / 4.f;
              lateral = p.half_width + .055f * u::m + (off - 1.f) * breadth;
            } else {
              breadth = .50f * u::m;
              lateral = span + (off - 5.f) * breadth;
            }
          }
          const auto d = (column > 0 ? lateral : -lateral) - side;
          const auto d2 = d * d + ahead;
          unsigned lod = 0, priority = 0;
          // The dry toe has no millimetre details. Outside the
          // frustum retain the survey and a coarse caster for the
          // near sun. Leave a guard band for the arc and its tilt.
          if (d2 < extent * extent && (track || lateral < span + .53f * u::m)) {
            const bool edge_band = abs (lateral - p.half_width) < .44f * u::m;
            const bool roll = (track && !p.paved) ||
                              (p.path && lateral < .45f * u::m) ||
                              (!p.paved && p.half_width > 1.99f * u::m &&
                               lateral > .28f * u::m && lateral < 1.76f * u::m);
            // The roller leaves a nearly flat plane. Spend detail on
            // the paint film, the broken face and the loose shoulder.
            const bool flat_tar =
              !edge_band && lateral > .16f * u::m && lateral < p.half_width;
            const auto tolerance = p.paved ? (flat_tar    ? .072f
                                              : edge_band ? .014f
                                                          : .024f) *
                                                 u::m +
                                               .0135f * d2 / u::m
                                           : (roll        ? .0032f
                                              : edge_band ? .006f
                                                          : .012f) *
                                                 u::m +
                                               .0034f * d2 / u::m;
            // Beyond the reach of single chips the bed's own shape
            // needs the same width on screen at every distance.
            const auto rutted = std::max (.012f * u::m, .0062f * sqrt (d2));
            const auto finest = worn ? std::min (tolerance, rutted) : tolerance;
            const auto gap = std::max (advance, breadth);
            const auto pad = .4f * u::m + gap * .7f + .2f * lateral;
            const auto front =
              !frame || frame->admits (ds * right.x () - d * right.z (),
                                       ds * right.z () + d * right.x (),
                                       pad,
                                       pad);
            const auto cap = front ? levels - 1 : 1u;
            auto size = gap;
            while (size > finest && lod < cap) {
              ++lod;
              size *= .5f;
            }
            priority = excess (size, finest, cap);
          }
          m_level.push_back (lod);
          m_excess.push_back (priority);
          m_cost += vertex_count (lod);
        }
      }
      return true;
    }

    // A drive can simply follow the ground. On an 80 km map the
    // motorbike's footprint then lies inside a single 4.88 m terrain
    // triangle. Split just those parent triangles within reach of it.
    // Origin, subdivision and outer boundary line up with that lattice.
    struct Window {
      unsigned side, split;
      plan_position_t origin;
      meters_t step, radius;
    };

    std::optional<Window> field (plan_position_t eye,
                                 meters_t pitch,
                                 bool rolling,
                                 const core::PlanFrustum* frame = nullptr) {
      // The parent terrain opens one window per frame. An unsuccessful
      // request leaves its position and both budgets untouched.
      if (m_has_field || !spatial::finite (eye) || !isfinite (pitch) ||
          pitch <= meters_t {})
        return {};
      // The nearest parent node can be half a pitch from the eye. Keep
      // the outer row beyond the full 4.5 m displacement fade even then.
      const auto needed =
        std::ceil ((4.75f * u::m / pitch).numerical_value_in (one) + .5f);
      if (needed > 48.f)
        return {};
      const auto cells = unsigned (needed);
      unsigned split = 1;
      while (pitch / float (split) > .40f * u::m && cells * split <= 24)
        split *= 2;
      const auto step = pitch / float (split);
      const auto span = float (cells) * pitch;
      const auto half = cells * split;
      const auto side = 2 * half + 1;
      if (side * side > controls - m_total)
        return {};
      const auto first = [pitch, span] (meters_t at) {
        return std::floor ((at / pitch).numerical_value_in (one) + .5f) *
                 pitch -
               span;
      };
      const auto from = plan_position (first (x_of (eye)), first (z_of (eye)));
      const auto to = from + plan_displacement (2.f * span, 2.f * span);
      if (!spatial::finite (from) || !spatial::finite (to))
        return {};
      m_pages.push_back (
        { { side, side, from, to, {}, {}, {}, {}, false, false, true },
          m_total,
          unsigned (m_level.size ()) });
      m_total += side * side;
      m_has_field = true;
      const auto offset = from - eye;
      for (unsigned r = 0; r + 1 < side; ++r) {
        const auto z = z_of (offset) + (float (r) + .5f) * step;
        for (unsigned c = 0; c + 1 < side; ++c) {
          const auto x = x_of (offset) + (float (c) + .5f) * step;
          const auto d2 = x * x + z * z;
          unsigned lod = 0, priority = 0;
          if (d2 < 25.f * u::m * u::m) {
            const auto tolerance =
              (rolling ? .0039f : .0065f) * u::m + .0075f * d2 / u::m;
            const auto cap =
              !frame || frame->admits (x, z, step, step) ? levels - 1 : 1u;
            auto size = step;
            while (size > tolerance && lod < cap) {
              ++lod;
              size *= .5f;
            }
            priority = excess (size, tolerance, cap);
          }
          m_level.push_back (lod);
          m_excess.push_back (priority);
          m_cost += vertex_count (lod);
        }
      }
      return Window { side, split, from, step, span };
    }

    // Preserve every parent in a junction. Relax the sampling tolerance
    // uniformly, independent of page order. Removing a whole level when
    // one more tile enters view made the bank pulse at riding speed.
    void finish (unsigned pixels_high = 2048) {
      clear_batches ();
      // The control lattice always survives. Spend the extra vertices
      // in proportion to scene area. Two half-size edges cover a
      // quarter as many pixels. Subpixel slivers can still launch a
      // whole shading quad, even with no displacement to evaluate.
      // Account for a large junction's parent nodes separately.
      const unsigned parents = 4 * unsigned (m_level.size ());
      const unsigned height = std::clamp (pixels_high, 384u, 2048u);
      const unsigned refinement = height * height / 20u;
      const unsigned budget = std::min (vertices, parents + refinement);
      if (m_cost > budget)
        fit (budget);

      for (const auto& page : m_pages) {
        const auto cols = page.site.columns;
        const auto rows = page.site.rows;
        const auto w = cols - 1;
        const auto* start = adjacent (page, false);
        const auto* end = adjacent (page, true);
        if (start && adjacent (*start, true) != &page)
          start = nullptr;
        if (end && adjacent (*end, false) != &page)
          end = nullptr;
        for (unsigned r = 0; r + 1 < rows; ++r) {
          // A neighbouring coarse ribbon has no fine relief. Taper
          // just the unpaired end row to that shared control edge.
          // The shader reads the integer part as the column stride.
          const auto ends = page.site.field
                              ? 0u
                              : (!r && !start) + 2u * (r + 2 == rows && !end);
          for (unsigned c = 0; c < w; ++c) {
            const auto i = page.first + r * w + c;
            const auto level = m_level[i];
            const unsigned left = c ? m_level[i - 1] : 0;
            const unsigned right = c + 1 < w ? m_level[i + 1] : 0;
            const unsigned top =
              r       ? m_level[i - w]
              : start ? m_level[start->first + (start->site.rows - 2) * w + c]
                      : 0;
            const unsigned bottom = r + 2 < rows ? m_level[i + w]
                                    : end        ? m_level[end->first + c]
                                                 : 0;
            // Each digit gives the step along one of the four edges.
            const auto step = [level] (unsigned neighbour) {
              return 1u << (level - std::min (level, neighbour));
            };
            const auto origin = page.base + r * cols + c;
            (page.site.field ? m_floor : m_batches)[level].push_back (
              { float (origin),
                float (cols) + .25f * float (ends),
                float (step (top) + 128 * step (bottom)),
                float (step (left) + 128 * step (right)) });
          }
        }
      }
    }

  private:
    struct Resident {
      Page site;
      unsigned base, first;
    };

    static constexpr unsigned vertex_count (unsigned level) {
      const auto n = (1u << level) + 1;
      return n * n;
    }

    // Rank each split by how much its parent exceeds the tolerance.
    // Within a level, a half step is just worth splitting. A whole
    // step is almost worth splitting again. Offscreen casters go first.
    static constexpr unsigned bins = 32;
    static unsigned excess (meters_t size, meters_t tolerance, unsigned cap) {
      if (cap == 1)
        return 0;
      const auto fraction = meters_value (size) / meters_value (tolerance);
      return unsigned (
        std::clamp ((2.f * fraction - 1.f) * bins, 0.f, float (bins - 1)));
    }

    void fit (unsigned budget) {
      std::array<unsigned, bins*(levels - 1)> savings {};
      for (unsigned i = 0; i < m_level.size (); ++i) {
        auto slot = m_excess[i];
        for (auto k = m_level[i]; k; --k, slot += bins)
          savings[slot] += vertex_count (k) - vertex_count (k - 1);
      }
      unsigned cutoff = 0;
      while (m_cost > budget)
        m_cost -= savings[cutoff++];
      for (unsigned i = 0; i < m_level.size (); ++i) {
        const auto count = (cutoff + bins - 1 - m_excess[i]) / bins;
        m_level[i] -= std::min (m_level[i], count);
      }
    }

    void clear_batches () {
      for (auto& batch : m_batches)
        batch.clear ();
      for (auto& batch : m_floor)
        batch.clear ();
    }

    static bool continues (const Page& a, const Page& b) {
      if (a.field || b.field || b.starts_run || a.columns != b.columns ||
          a.path != b.path || a.paved != b.paved ||
          a.half_width != b.half_width || a.shoulder != b.shoulder ||
          a.elevation_b != b.elevation_a)
        return false;
      if (!a.segment && !b.segment)
        return a.to == b.from;
      // A shared endpoint alone can be a fork. Adjacent station IDs
      // identify the through way. Allow roundoff when the two segments
      // independently move to the eye's image of an 80 km world.
      return a.segment && b.segment && *b.segment > 0 &&
             *a.segment == *b.segment - 1 &&
             length (a.to - b.from) < .02f * u::m;
    }

    const Resident* adjacent (const Resident& page, bool forward) const {
      const auto& a = page.site;
      if (a.field)
        return nullptr;
      const Resident* match = nullptr;
      for (const auto& other : m_pages) {
        const auto& b = other.site;
        if (&page != &other &&
            (forward ? continues (a, b) : continues (b, a))) {
          if (match)
            return nullptr;
          match = &other;
        }
      }
      return match;
    }

    std::vector<Resident> m_pages;
    std::vector<unsigned> m_level, m_excess;
    unsigned m_total = 0, m_cost = 0;
    bool m_has_field = false;
    Batches m_batches, m_floor;
  };
}
