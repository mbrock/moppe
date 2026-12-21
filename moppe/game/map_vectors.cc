#include <moppe/game/map_vectors.hh>

#include <moppe/game/directions.hh>
#include <moppe/game/map_vectors_ink.hh>
#include <moppe/profile.hh>
#include <moppe/shared/map_clipping.hh>
#include <moppe/shared/map_grid.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <numbers>
#include <ranges>
#include <utility>

namespace moppe::game {
  namespace map_vec {
    using terrain::ElevationChange;
    using terrain::SurfaceElevation;

    // Cartographic inks tuned for the luminous Swiss/Nordic relief sheet.
    constexpr DisplayColor grid_ink { 0.175f, 0.305f, 0.455f };
    constexpr DisplayColor contour_sepia { 0.475f, 0.315f, 0.195f };
    constexpr DisplayColor contour_index_sepia { 0.405f, 0.255f, 0.145f };
    constexpr DisplayColor contour_snow { 0.255f, 0.515f, 0.785f };
    constexpr DisplayColor river_bank_ink { 0.155f, 0.395f, 0.625f };
    constexpr DisplayColor river_ink { 0.150f, 0.495f, 0.835f };
    constexpr DisplayColor road_casing_ink { 0.235f, 0.195f, 0.160f };
    constexpr DisplayColor highway_fill_ink { 0.895f, 0.355f, 0.215f };
    constexpr DisplayColor road_fill_ink { 0.985f, 0.885f, 0.615f };
    constexpr DisplayColor forest_track_ink { 0.625f, 0.545f, 0.375f };
    constexpr DisplayColor mountain_trail_ink { 0.645f, 0.275f, 0.165f };
    constexpr DisplayColor footpath_ink { 0.315f, 0.215f, 0.145f };
    constexpr DisplayColor old_way_ink { 0.425f, 0.370f, 0.515f };
    constexpr DisplayColor village_ink { 0.720f, 0.245f, 0.155f };
    constexpr DisplayColor harbor_ink { 0.110f, 0.340f, 0.640f };
    constexpr DisplayColor trailhead_ink { 0.175f, 0.475f, 0.255f };
    constexpr DisplayColor campsite_ink { 0.765f, 0.430f, 0.110f };
    constexpr DisplayColor waterfall_ink { 0.120f, 0.520f, 0.790f };
    constexpr DisplayColor bench_ink { 0.380f, 0.265f, 0.165f };
    constexpr DisplayColor garden_ink { 0.265f, 0.530f, 0.245f };
    constexpr DisplayColor trail_halo_ink { 0.980f, 0.968f, 0.925f };
    constexpr DisplayColor trail_ink { 0.825f, 0.140f, 0.115f };
    constexpr DisplayColor sightline_ink { 0.790f, 0.420f, 0.175f };
    constexpr DisplayColor sanctuary_halo_ink { 0.980f, 0.968f, 0.930f };
    constexpr DisplayColor sanctuary_ink { 0.605f, 0.120f, 0.160f };
    constexpr DisplayColor tarmac_ink { 0.315f, 0.335f, 0.365f };
    constexpr DisplayColor concrete_pad_ink { 0.765f, 0.760f, 0.735f };
    constexpr DisplayColor marking_ink { 0.975f, 0.970f, 0.950f };
    constexpr DisplayColor building_shadow_ink { 0.135f, 0.150f, 0.185f };
    constexpr DisplayColor building_roof_ink { 0.535f, 0.185f, 0.135f };
    constexpr DisplayColor pier_ink { 0.415f, 0.300f, 0.200f };

    template <Quantity Q>
    float ratio (Q value) {
      return value.numerical_value_in (one);
    }

    meters_t wrap_delta (meters_t delta, meters_t period) {
      if (period <= 0.0f * u::m)
        return delta;
      delta -= period * std::floor (ratio (delta / period));
      if (delta > 0.5f * period)
        delta -= period;
      return delta;
    }

    plan_displacement_t wrap_delta (const plan_displacement_t& d,
                                    const plan_extent_t& period) {
      const Vec2& lap = plan_value (period);
      return plan_displacement (wrap_delta (x_of (d), lap.x () * u::m),
                                wrap_delta (z_of (d), lap.z () * u::m));
    }

    meters_t view_padding (const MapViewTransform& v) {
      const auto size = std::max (v.span_x, v.span_z);
      const auto beyond = v.reach () - .5f * size;
      return beyond + .08f * size + 120.f * u::m;
    }

    ScreenPt project (const MapViewTransform& v,
                      meters_t dx,
                      meters_t dz,
                      points_t hw = 0.0f * u::pt) {
      const auto p = v.project (dx, dz);
      return { p.x, p.y, hw * p.magnification.numerical_value_in (one) };
    }

    points_t seg_length (const ScreenPt& a, const ScreenPt& b) {
      return hypot (b.x - a.x, b.y - a.y);
    }

    // Approximate arc length of quadratic Bézier (a, b, c) via chord/hull
    // Simpson blend (< 0.3% error on smooth cartographic curves).
    points_t
    bezier_length (const ScreenPt& a, const ScreenPt& b, const ScreenPt& c) {
      const points_t chord = seg_length (a, c);
      const points_t poly = seg_length (a, b) + seg_length (b, c);
      return (chord + 2.0f * poly) * (1.0f / 3.0f);
    }

    // Smooths a screen-space polyline while keeping endpoints pinned (or
    // wrapping smoothly when closed) so coarse lattice staircases melt into
    // natural cartographic curves.
    void
    smooth_screen_polyline (std::span<ScreenPt> pts, bool closed, int passes) {
      const auto n = pts.size ();
      if (n < 3)
        return;
      for (int pass = 0; pass < passes; ++pass) {
        const auto first = pts.front ();
        auto prev = closed ? pts.back () : first;
        const auto end = closed ? n : n - 1;
        for (std::size_t i = closed ? 0 : 1; i < end; ++i) {
          const auto cur = pts[i];
          const auto& next = i + 1 == n ? first : pts[i + 1];
          pts[i] = { 0.22f * prev.x + 0.56f * cur.x + 0.22f * next.x,
                     0.22f * prev.y + 0.56f * cur.y + 0.22f * next.y,
                     cur.hw };
          prev = cur;
        }
      }
    }

    // Compact the caller's line in place. The returned prefix still
    // borrows the run until the next projection begins.
    std::span<ScreenPt> decimate_screen_polyline (std::span<ScreenPt> in,
                                                  bool closed,
                                                  points_t min_step) {
      if (in.size () <= 2)
        return in;
      // max(dx, dy) <= distance <= dx + dy. The overview compresses
      // most adjacent points well below a single display point.
      const auto far_enough = [&] (const ScreenPt& a, const ScreenPt& b) {
        const auto dx = abs (b.x - a.x), dy = abs (b.y - a.y);
        if (dx >= min_step || dy >= min_step)
          return true;
        if (dx + dy < min_step)
          return false;
        return hypot (dx, dy) >= min_step;
      };
      std::size_t n = 1;
      const auto last = closed ? in.size () : in.size () - 1;
      for (std::size_t i = 1; i < last; ++i)
        if (far_enough (in[n - 1], in[i]))
          in[n++] = in[i];
      if (!closed) {
        if (n >= 2 && seg_length (in[n - 1], in.back ()) < 0.35f * min_step)
          --n;
        in[n++] = in.back ();
      } else if (n >= 3 &&
                 seg_length (in[n - 1], in.front ()) < 0.4f * min_step)
        --n;
      return in.first (n);
    }

    // Emits a C1-continuous midpoint quadratic Bézier spline from a
    // screen-space polyline into `out`, tracking running arc length for
    // seamless dashing.
    void emit_spline_curves (render::CurveList& out,
                             std::span<const ScreenPt> pts,
                             bool closed,
                             DisplayColor fill,
                             opacity_t fill_alpha,
                             const render::CurveClip& clip,
                             points_t width_add,
                             points_t dash_period,
                             points_t dash_on,
                             points_t dash_phase0,
                             DisplayColor casing,
                             opacity_t casing_alpha,
                             points_t casing_extra) {
      const std::size_t n = pts.size ();
      if (n < 2)
        return;
      const float fa = opacity_value (fill_alpha);
      const float ca = opacity_value (casing_alpha);
      const float dp = points_value (dash_period);
      const float don = points_value (dash_on);
      const float cex = points_value (casing_extra);
      points_t along = dash_phase0;

      // A quadratic lies in the convex hull of its three points. The
      // shader clips the same hull after upload. Reject empty instances
      // here too, using its most generous antialias pad (0.5 px per pt).
      const auto* v = clip.v;
      const bool disc = v[3] < 0.f;
      const auto left = (disc ? v[0] - v[2] : v[0]) * u::pt;
      const auto top = (disc ? v[1] - v[2] : v[1]) * u::pt;
      const auto right = (disc ? v[0] + v[2] : v[2]) * u::pt;
      const auto bottom = (disc ? v[1] + v[2] : v[3]) * u::pt;
      const auto fringe =
        7.f * u::pt + width_add + std::max (casing_extra, points_t {});
      const auto stroke =
        [&] (const ScreenPt& a, const ScreenPt& b, const ScreenPt& c) {
          const auto pad = std::max (a.hw, c.hw) + fringe;
          if (std::max ({ a.x, b.x, c.x }) + pad >= left &&
              std::min ({ a.x, b.x, c.x }) - pad <= right &&
              std::max ({ a.y, b.y, c.y }) + pad >= top &&
              std::min ({ a.y, b.y, c.y }) - pad <= bottom)
            out.add_quadratic (points_value (a.x),
                               points_value (a.y),
                               points_value (b.x),
                               points_value (b.y),
                               points_value (c.x),
                               points_value (c.y),
                               points_value (a.hw + width_add),
                               points_value (c.hw + width_add),
                               fill,
                               fa,
                               clip,
                               dp,
                               don,
                               points_value (along),
                               casing,
                               ca,
                               cex);
          // Even a clipped segment carries phase to the next visible dash.
          if (dp > 0.f)
            along += bezier_length (a, b, c);
        };

      if (n == 2) {
        const auto& a = pts[0];
        const auto& b = pts[1];
        stroke (a, { .5f * (a.x + b.x), .5f * (a.y + b.y), {} }, b);
        return;
      }

      if (closed) {
        for (std::size_t i = 0; i < n; ++i) {
          const ScreenPt& prev = pts[(i + n - 1) % n];
          const ScreenPt& cur = pts[i];
          const ScreenPt& next = pts[(i + 1) % n];
          const ScreenPt a { 0.5f * (prev.x + cur.x),
                             0.5f * (prev.y + cur.y),
                             0.5f * (prev.hw + cur.hw) };
          const ScreenPt c { 0.5f * (cur.x + next.x),
                             0.5f * (cur.y + next.y),
                             0.5f * (cur.hw + next.hw) };
          stroke (a, cur, c);
        }
        return;
      }

      for (std::size_t i = 1; i + 1 < n; ++i) {
        const ScreenPt& prev = pts[i - 1];
        const ScreenPt& cur = pts[i];
        const ScreenPt& next = pts[i + 1];
        const ScreenPt a = i == 1 ? prev
                                  : ScreenPt { 0.5f * (prev.x + cur.x),
                                               0.5f * (prev.y + cur.y),
                                               0.5f * (prev.hw + cur.hw) };
        const ScreenPt c = i + 2 == n ? next
                                      : ScreenPt { 0.5f * (cur.x + next.x),
                                                   0.5f * (cur.y + next.y),
                                                   0.5f * (cur.hw + next.hw) };
        stroke (a, cur, c);
      }
    }

    // Projects a continuous world polyline onto the viewport, splitting across
    // torus seams when `whole_world` is true or clipping cleanly to the local
    // viewport bounds when zoomed in.
    template <typename EmitFn>
    void for_each_visible_run (
      MapPath& path,
      const MapViewTransform& v,
      const std::ranges::random_access_range auto& world_pts,
      const std::ranges::random_access_range auto& half_widths,
      bool closed,
      EmitFn&& emit_run,
      std::span<const MapCurveBounds::Box> blocks = {}) {
      if (world_pts.size () < 2)
        return;
      const meters_t period_x = plan_value (v.period).x () * u::m;
      const meters_t period_z = plan_value (v.period).z () * u::m;
      if (period_x <= 0.0f * u::m || period_z <= 0.0f * u::m)
        return;
      const meters_t pad = view_padding (v);
      const meters_t lim_x = 0.5f * v.span_x + pad;
      const meters_t lim_z = 0.5f * v.span_z + pad;

      const auto hw_at = [&] (std::size_t i) {
        return i < half_widths.size () ? half_widths[i]
               : half_widths.empty ()  ? 0.5f * u::pt
                                       : half_widths.back ();
      };

      const auto count = world_pts.size ();
      const auto slots = count + (closed ? 1u : 0u);
      auto run = path.screen (slots);
      if (v.whole_world) {
        // Unwrap continuously from point 0 placed inside [0, period).
        auto line = path.unwrapped (count);
        const auto wrap0 = [] (meters_t val, meters_t p) {
          return val - p * std::floor (ratio (val / p));
        };
        meters_t min_x = wrap0 (x_of (world_pts[0]), period_x);
        meters_t min_z = wrap0 (z_of (world_pts[0]), period_z);
        meters_t max_x = min_x, max_z = min_z;
        line[0] = plan_position (min_x, min_z);
        for (std::size_t i = 1; i < world_pts.size (); ++i) {
          const auto d = wrap_delta (world_pts[i] - world_pts[i - 1], v.period);
          const auto p = line[i - 1] + d;
          line[i] = p;
          min_x = std::min (min_x, x_of (p));
          max_x = std::max (max_x, x_of (p));
          min_z = std::min (min_z, z_of (p));
          max_z = std::max (max_z, z_of (p));
        }
        const int tx0 =
          static_cast<int> (std::floor (ratio (min_x / period_x)));
        const int tx1 =
          static_cast<int> (std::floor (ratio (max_x / period_x)));
        const int tz0 =
          static_cast<int> (std::floor (ratio (min_z / period_z)));
        const int tz1 =
          static_cast<int> (std::floor (ratio (max_z / period_z)));

        for (int tz = tz0; tz <= tz1; ++tz) {
          for (int tx = tx0; tx <= tx1; ++tx) {
            const meters_t ox =
              x_of (v.center) + static_cast<float> (tx) * period_x;
            const meters_t oz =
              z_of (v.center) + static_cast<float> (tz) * period_z;
            for (std::size_t i = 0; i < count; ++i)
              run[i] = project (
                v, x_of (line[i]) - ox, z_of (line[i]) - oz, hw_at (i));
            const bool loop_closed =
              closed && tx0 == tx1 && tz0 == tz1 &&
              hypot (x_of (line.back ()) - x_of (line.front ()),
                     z_of (line.back ()) - z_of (line.front ())) <
                0.25f * std::min (period_x, period_z);
            emit_run (run.first (count), loop_closed);
          }
        }
        return;
      }

      // Zoomed / local view: emit maximal contiguous visible sub-runs.
      const std::size_t segs = closed ? count : count - 1;

      std::size_t used = 0;
      auto flush = [&] (bool is_loop) {
        if (used >= 2)
          emit_run (run.first (used), is_loop);
        used = 0;
      };
      bool all_inside = true;
      meters_t last_bx {};
      meters_t last_bz {};
      for (std::size_t s = 0; s < segs; ++s) {
        constexpr auto step = MapCurveBounds::block_size;
        if (s % step == 0 && s / step < blocks.size () &&
            blocks[s / step].outside (v, pad)) {
          all_inside = false;
          flush (false);
          s += step - 1;
          continue;
        }
        const std::size_t ia = s;
        const std::size_t ib = (s + 1) % count;
        const meters_t dax =
          wrap_delta (x_of (world_pts[ia]) - x_of (v.center), period_x);
        const meters_t daz =
          wrap_delta (z_of (world_pts[ia]) - z_of (v.center), period_z);
        const plan_displacement_t ab =
          wrap_delta (world_pts[ib] - world_pts[ia], v.period);
        const meters_t dbx = dax + x_of (ab);
        const meters_t dbz = daz + z_of (ab);
        const bool vis =
          !((dax < -lim_x && dbx < -lim_x) || (dax > lim_x && dbx > lim_x) ||
            (daz < -lim_z && dbz < -lim_z) || (daz > lim_z && dbz > lim_z));
        if (!vis) {
          all_inside = false;
          flush (false);
          continue;
        }
        // Flush across antipodal torus wrap discontinuities so slightly
        // zoomed views never connect +0.5*period to -0.5*period with a streak.
        if (used && (abs (dax - last_bx) > 0.25f * period_x ||
                     abs (daz - last_bz) > 0.25f * period_z)) {
          all_inside = false;
          flush (false);
        }
        if (!used)
          run[used++] = project (v, dax, daz, hw_at (ia));
        run[used++] = project (v, dbx, dbz, hw_at (ib));
        last_bx = dbx;
        last_bz = dbz;
      }
      if (closed && all_inside && used > 2) {
        --used;
        flush (true);
      } else {
        flush (false);
      }
    }

    // Smooth Catmull-Rom bicubic ground sample (mirrors relief_map.cc).
    SurfaceElevation sample_bicubic (std::span<const SurfaceElevation> heights,
                                     std::size_t width,
                                     std::size_t height,
                                     scale_factor_t gx_q,
                                     scale_factor_t gz_q) {
      auto wrap_i = [] (long i, std::size_t n) {
        const long len = static_cast<long> (n);
        i %= len;
        if (i < 0)
          i += len;
        return static_cast<std::size_t> (i);
      };
      const scale_factor_t fx = std::floor (ratio (gx_q)) * scale_factor[one];
      const scale_factor_t fz = std::floor (ratio (gz_q)) * scale_factor[one];
      const blend_weight_t tx = ratio (gx_q - fx) * blend_weight[one];
      const blend_weight_t tz = ratio (gz_q - fz) * blend_weight[one];
      const long ix = static_cast<long> (ratio (fx));
      const long iz = static_cast<long> (ratio (fz));
      const std::size_t x0 = wrap_i (ix - 1, width);
      const std::size_t x1 = wrap_i (ix, width);
      const std::size_t x2 = wrap_i (ix + 1, width);
      const std::size_t x3 = wrap_i (ix + 2, width);
      const auto cr = [] (SurfaceElevation e0,
                          SurfaceElevation e1,
                          SurfaceElevation e2,
                          SurfaceElevation e3,
                          blend_weight_t w) {
        const float p0 = terrain::surface_elevation_value (e0);
        const float p1 = terrain::surface_elevation_value (e1);
        const float p2 = terrain::surface_elevation_value (e2);
        const float p3 = terrain::surface_elevation_value (e3);
        const float t = ratio (w);
        return terrain::surface_elevation_point (
          0.5f *
          ((2.0f * p1) + (-p0 + p2) * t +
           (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t * t +
           (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t * t * t) *
          u::m);
      };
      const auto row_val = [&] (long r) {
        const std::size_t row = wrap_i (r, height) * width;
        return cr (heights[row + x0],
                   heights[row + x1],
                   heights[row + x2],
                   heights[row + x3],
                   tx);
      };
      return cr (
        row_val (iz - 1), row_val (iz), row_val (iz + 1), row_val (iz + 2), tz);
    }

    // Keep every corner in the same world copy as its centre until
    // projection. A runway with its centre outside the frame can still
    // cross the entire sheet. The ink shares the relief mesh's clipper.
    struct StructureInk {
      using Vertex = map_ground::Vertex;
      render::DrawList& dl;
      const MapViewTransform& view;

      Vertex project_at (const plan_displacement_t& d) const {
        const auto p = view.project (x_of (d), z_of (d));
        return { points_value (p.x), points_value (p.y), 0.f, 0.f };
      }

      void fill (DisplayColor ink, float alpha = 1.f) const {
        dl.color (ink, opacity_value (view.alpha) * alpha);
      }

      void quad (Vertex a, Vertex b, Vertex c, Vertex d) const {
        map_ground::Face f { { a, b, c, d }, 4 };
        const auto& clip = view.clip;
        if (clip.v[3] < 0.f) {
          for (int i = 0; i < f.count; ++i)
            if (std::hypot (f.p[i].x - clip.v[0], f.p[i].y - clip.v[1]) >
                clip.v[2])
              return;
        } else {
          f.crop (clip);
        }
        for (int i = 2; i < f.count; ++i) {
          dl.vertex (f.p[0].x, f.p[0].y);
          dl.vertex (f.p[i - 1].x, f.p[i - 1].y);
          dl.vertex (f.p[i].x, f.p[i].y);
        }
      }

      void stroke (Vertex a, Vertex b, points_t width) const {
        const auto dx = b.x - a.x, dy = b.y - a.y;
        const auto len = std::hypot (dx, dy);
        if (len < .001f)
          return;
        const auto half = .5f * points_value (width) / len;
        const auto edge = [&] (Vertex p, float sign) {
          p.x -= sign * dy * half;
          p.y += sign * dx * half;
          return p;
        };
        quad (edge (a, -1), edge (b, -1), edge (b, 1), edge (a, 1));
      }

      void railway (std::span<const plan_position_t> line,
                    std::span<const std::uint8_t> tunnels,
                    meters_t reach) const {
        if (line.empty ())
          return;
        // A 12 m sample is only a fraction of a point on the country
        // sheet. Skip up to half a point of track between projections.
        const auto stride = MapStructures::rail_step * view.scale;
        const std::size_t skip =
          std::clamp (int (std::ceil (ratio (.5f * u::pt / stride))), 1, 16);
        const auto step_limit =
          float (skip) * (MapStructures::rail_step + 1.f * u::m);
        const auto weight =
          std::clamp (stride * .6f, .95f * u::pt, 2.4f * u::pt);
        const auto beat =
          std::max (1, int (std::ceil (ratio (3.f * u::pt / stride))));
        const bool has_tunnels = tunnels.size () == line.size ();
        const auto is_tun = [&] (std::size_t idx) {
          return has_tunnels && tunnels[idx] != 0;
        };
        auto prev = wrap_delta (line.front () - view.center, view.period);
        for (std::size_t i = 0; i + 1 < line.size ();) {
          const auto from = i;
          const auto start = prev;
          // A stride can shrink the wrapped distance to either axis by
          // at most its arc length (plus 1 m per sample for roundoff).
          // Skip only complete strides so the rail markings stay in phase.
          const auto gap =
            std::max (abs (x_of (start)), abs (z_of (start))) - reach;
          const auto runs =
            gap > step_limit
              ? static_cast<std::size_t> (ratio (gap / step_limit))
              : 1;
          i = std::min (i + skip * runs, line.size () - 1);
          prev = wrap_delta (line[i] - view.center, view.period);
          if (gap > step_limit)
            continue;
          // Use physical intervals. Projected gaps grow with lens tilt.
          const auto step = wrap_delta (line[i] - line[from], view.period);
          const bool under = is_tun (from) && is_tun (i);
          const auto draw = [&] (const plan_displacement_t& d) {
            const auto a = project_at (d);
            const auto b = project_at (d + step);
            if (under) {
              // Dashed dark-teal railway tunnel line matching Scandinavian
              // topo convention so mountain bores read cleanly on the sheet.
              if ((i / std::max (1, beat)) % 2 == 0) {
                fill ({ .08f, .34f, .40f }, .92f);
                stroke (a, b, weight * .88f);
              }
              return;
            }
            fill ({ .41f, .14f, .12f });
            stroke (a, b, weight);
            if (weight > 1.3f * u::pt && (i / beat) % 2) {
              fill (marking_ink);
              stroke (a, b, weight * .47f);
            }
          };
          draw (start);
          // Both ends of a crossing are visible on the country sheet.
          if (view.whole_world && length (prev - start) > step_limit)
            draw (prev - step);
        }
        // Outward-flaring portal chevron brackets `>---<` at each bore mouth.
        if (has_tunnels && weight > .85f * u::pt) {
          const auto bracket = [&] (std::size_t idx, int out_sign) {
            const std::size_t nb = out_sign > 0
                                     ? std::min (idx + 1, line.size () - 1)
                                     : (idx > 0 ? idx - 1 : 0);
            if (nb == idx)
              return;
            const auto d = wrap_delta (line[idx] - view.center, view.period);
            if (std::max (abs (x_of (d)), abs (z_of (d))) > reach)
              return;
            const auto a = project_at (d);
            const auto b =
              project_at (d + wrap_delta (line[nb] - line[idx], view.period));
            const points_t dx = (b.x - a.x) * u::pt;
            const points_t dy = (b.y - a.y) * u::pt;
            const points_t len = hypot (dx, dy);
            if (len < .001f * u::pt)
              return;
            const auto tx = (dx / len).numerical_value_in (one);
            const auto ty = (dy / len).numerical_value_in (one);
            const auto nx = -ty;
            const auto ny = tx;
            const points_t wing =
              std::clamp (weight * 2.1f, 2.8f * u::pt, 5.5f * u::pt);
            const Vertex l {
              a.x + points_value ((tx * .75f + nx * .85f) * wing),
              a.y + points_value ((ty * .75f + ny * .85f) * wing),
              0.f,
              0.f
            };
            const Vertex r {
              a.x + points_value ((tx * .75f - nx * .85f) * wing),
              a.y + points_value ((ty * .75f - ny * .85f) * wing),
              0.f,
              0.f
            };
            fill ({ .06f, .28f, .34f }, .96f);
            stroke (a, l, weight * .72f);
            stroke (a, r, weight * .72f);
          };
          for (std::size_t k = 1; k < line.size (); ++k) {
            if (!tunnels[k - 1] && tunnels[k])
              bracket (k, -1);
            else if (tunnels[k - 1] && !tunnels[k])
              bracket (k - 1, 1);
          }
        }
      }

      void footprint (const MapStructures::Footprint& fp,
                      meters_t reach) const {
        using Kind = MapStructures::Footprint::Kind;
        const auto center = wrap_delta (fp.center - view.center, view.period);
        if (std::max (abs (x_of (center)), abs (z_of (center))) >
            reach + fp.half_width + fp.half_length)
          return;
        const auto mid = view.project (x_of (center), z_of (center));
        const auto scale = view.scale * ratio (mid.magnification);
        const auto f = plan_value (fp.forward);
        const auto right = plan_unit_direction (Vec2 (-f.z (), f.x ()));
        const auto pt = 1.f * u::pt / scale;
        const auto at = [&] (meters_t x, meters_t z) {
          return project_at (center + along (right, x) + along (fp.forward, z));
        };
        const auto panel = [&] (meters_t x0,
                                meters_t z0,
                                meters_t x1,
                                meters_t z1,
                                bool shadow = false) {
          const auto corner = [&] (meters_t x, meters_t z) {
            auto p = at (x, z);
            if (shadow) {
              p.x += .85f;
              p.y += 1.05f;
            }
            return p;
          };
          quad (
            corner (x0, z0), corner (x1, z0), corner (x1, z1), corner (x0, z1));
        };
        const auto hw = fp.half_width, hl = fp.half_length;
        const meters_t zero {};
        switch (fp.kind) {
        case Kind::Paving: {
          const auto shade =
            mix_display (fp.material, marking_ink, .52f * blend_weight[one]);
          const auto fade = std::clamp (
            ratio ((2000.f * u::m - view.span_x) / (1200.f * u::m)), 0.f, 1.f);
          fill (shade, .9f * fade);
          panel (-hw, -hl, hw, hl);
          break;
        }
        case Kind::Town:
        case Kind::Building: {
          // A country house is a useful landmark even as a tiny symbol.
          // Keep the gaps between adjoining townhouses at physical scale.
          const auto town = fp.kind == Kind::Town;
          if (town ? std::min (hw, hl) < .6f * pt
                   : view.span_x > 18000.f * u::m)
            return;
          const auto w = town ? hw : std::max (hw, 1.5f * pt);
          const auto l = town ? hl : std::max (hl, 1.8f * pt);
          if (!town || std::min (w, l) > 2.f * pt) {
            fill (building_shadow_ink, .43f);
            panel (-w, -l, w, l, true);
          }
          fill (town ? scale_display (fp.material, .82f * scale_factor[one])
                     : building_roof_ink);
          panel (-w, -l, w, l);
          if (std::min (w, l) < 3.2f * pt)
            return;
          // One sunlit pitch and a thin ridge along the longer wall.
          const auto x = w - .65f * pt, z = l - .65f * pt;
          const auto roof =
            town ? fp.material : DisplayColor (.77f, .32f, .19f);
          const auto ridge =
            mix_display (roof, marking_ink, .49f * blend_weight[one]);
          fill (roof);
          if (w >= l) {
            panel (-x, f.x () + f.z () > 0.f ? -z : z, x, zero);
            fill (ridge);
            stroke (at (-x, zero), at (x, zero), .65f * u::pt);
          } else {
            panel (f.x () - f.z () > 0.f ? -x : x, -z, zero, z);
            fill (ridge);
            stroke (at (zero, -z), at (zero, z), .65f * u::pt);
          }
          break;
        }
        case Kind::Runway: {
          const auto w = std::max (hw, 2.f * pt);
          const auto l = std::max (hl, 6.5f * pt);
          const auto n = std::clamp (int (ratio (l / (5.f * pt))), 1, 24);
          const auto step = 2.f * l / n;
          for (int i = 0; i < n; ++i) {
            const auto z = -l + step * i;
            fill (tarmac_ink);
            panel (-w, z, w, z + step);
            fill (marking_ink);
            stroke (at (zero, z + step * .22f),
                    at (zero, z + step * .78f),
                    .8f * u::pt);
          }
          if (w >= 6.f * pt)
            for (int end : { -1, 1 })
              for (int i : { -3, -2, -1, 1, 2, 3 })
                panel ((i - .30f) * .22f * w,
                       end * (l - .13f * w),
                       (i + .30f) * .22f * w,
                       end * (l - .66f * w));
          break;
        }
        case Kind::Pad:
        case Kind::Helipad: {
          const auto radius = std::max ({ hw, hl, 2.4f * pt });
          const auto center_point = at (zero, zero);
          auto prev = at (radius, zero);
          auto ring = at (radius * .72f, zero);
          constexpr int sides = 32;
          for (int i = 1; i <= sides; ++i) {
            const auto t = 2.f * std::numbers::pi_v<float> * i / sides;
            const auto x = std::cos (t) * radius, z = std::sin (t) * radius;
            const auto p = at (x, z);
            const auto q = at (.72f * x, .72f * z);
            fill (fp.kind == Kind::Helipad ? tarmac_ink : concrete_pad_ink);
            quad (center_point, prev, p, center_point);
            if (radius >= 3.f * pt) {
              fill (marking_ink);
              stroke (ring, q, .85f * u::pt);
            }
            prev = p;
            ring = q;
          }
          if (fp.kind == Kind::Helipad && radius >= 6.f * pt) {
            for (int side : { -1, 1 })
              panel (side * .19f * radius,
                     -.38f * radius,
                     side * .34f * radius,
                     .38f * radius);
            panel (
              -.20f * radius, -.07f * radius, .20f * radius, .07f * radius);
          }
          break;
        }
        case Kind::Platform:
        case Kind::Pier: {
          if (fp.kind == Kind::Platform && hl < 2.4f * pt)
            return;
          const auto w = std::max (hw, 1.f * pt);
          const auto l = std::max (hl, 2.2f * pt);
          fill (fp.kind == Kind::Platform ? tarmac_ink : pier_ink);
          panel (-w, -l, w, l);
          if (w >= 2.2f * pt) {
            const auto x = w - .75f * pt, z = l - .75f * pt;
            fill (fp.kind == Kind::Platform ? concrete_pad_ink
                                            : DisplayColor (.78f, .58f, .36f));
            panel (-x, -z, x, z);
            if (fp.kind == Kind::Platform) {
              fill ({ 1.f, .82f, .27f });
              panel (x - 1.2f * pt, -z, x, z);
            }
          }
          break;
        }
        }
      }
    };

    void draw_disc (render::DrawList& dl,
                    points_t cx,
                    points_t cy,
                    points_t radius,
                    int sides = 20) {
      dl.begin (render::Prim::Triangles);
      for (int i = 0; i < sides; ++i) {
        const radians_t a = 2.0f * std::numbers::pi_v<float> *
                            static_cast<float> (i) / sides * u::rad;
        const radians_t b = 2.0f * std::numbers::pi_v<float> *
                            static_cast<float> (i + 1) / sides * u::rad;
        dl.vertex (points_value (cx), points_value (cy));
        dl.vertex (points_value (cx + radius * std::cos (radians_value (a))),
                   points_value (cy + radius * std::sin (radians_value (a))));
        dl.vertex (points_value (cx + radius * std::cos (radians_value (b))),
                   points_value (cy + radius * std::sin (radians_value (b))));
      }
      dl.end ();
    }

    void draw_ring (render::DrawList& dl,
                    points_t cx,
                    points_t cy,
                    points_t radius,
                    points_t width,
                    int sides = 24) {
      for (int i = 0; i < sides; ++i) {
        const radians_t a = 2.0f * std::numbers::pi_v<float> *
                            static_cast<float> (i) / sides * u::rad;
        const radians_t b = 2.0f * std::numbers::pi_v<float> *
                            static_cast<float> (i + 1) / sides * u::rad;
        dl.line (points_value (cx + radius * std::cos (radians_value (a))),
                 points_value (cy + radius * std::sin (radians_value (a))),
                 points_value (cx + radius * std::cos (radians_value (b))),
                 points_value (cy + radius * std::sin (radians_value (b))),
                 points_value (width));
      }
    }

  }

  void MapContourCache::clear () noexcept {
    m_span = 0.0f * u::m;
    m_interval = 0.0f * u::m;
    m_had_fine = false;
    m_fine_revision = 0;
    m_lines.clear ();
    m_labels.clear ();
  }

  terrain::ElevationChange MapContourCache::interval_for_span (
    meters_t span, terrain::ElevationChange highest_above_sea) {
    if (span <= 950.0f * u::m)
      return 5.0f * u::m;
    if (span <= 3600.0f * u::m)
      return 10.0f * u::m;
    if (span <= 6500.0f * u::m)
      return 20.0f * u::m;
    if (highest_above_sea > 1100.0f * u::m)
      return 25.0f * u::m;
    if (highest_above_sea > 450.0f * u::m)
      return 20.0f * u::m;
    return 10.0f * u::m;
  }

  void MapContourCache::emit (render::CurveList& curves,
                              std::vector<ContourLabel>& labels,
                              const MapViewTransform& view,
                              const map::SurfaceGeometry& surface,
                              const terrain::WaterView& water,
                              terrain::SurfaceElevation sea_level,
                              terrain::ElevationChange highest_above_sea,
                              const terrain::FineTerrainCache* fine_terrain) {
    using namespace map_vec;
    if (view.whole_world || view.span_x > max_span ||
        view.span_x <= 0.0f * u::m)
      return;

    const ElevationChange interval =
      interval_for_span (view.span_x, highest_above_sea);
    const auto fine = fine_terrain ? fine_terrain->snapshot () : nullptr;
    const bool has_fine = fine != nullptr;
    const std::uint64_t fine_rev = fine ? fine->revision : 0;

    const meters_t drift =
      m_span > 0.0f * u::m
        ? hypot (wrap_delta (x_of (view.center) - x_of (m_center),
                             plan_value (view.period).x () * u::m),
                 wrap_delta (z_of (view.center) - z_of (m_center),
                             plan_value (view.period).z () * u::m))
        : 1e9f * u::m;
    const bool need_extract =
      m_span <= 0.0f * u::m || m_interval != interval ||
      m_had_fine != has_fine || (has_fine && m_fine_revision != fine_rev) ||
      drift > 0.06f * view.span_x ||
      mp_units::abs (view.span_x - m_span) > 0.06f * m_span;

    if (need_extract) {
      const terrain::TerrainDomain& domain = surface.domain ();
      const std::size_t width = domain.width ();
      const std::size_t height = domain.height ();
      const meters_t spacing_x = domain.spacing_x ();
      const meters_t spacing_z = domain.spacing_z ();
      if (width == 0 || height == 0 || spacing_x <= 0.0f * u::m ||
          spacing_z <= 0.0f * u::m)
        return;

      m_lines.clear ();
      m_labels.clear ();
      m_center = view.center;
      m_span = view.span_x;
      m_interval = interval;
      m_had_fine = has_fine;
      m_fine_revision = fine_rev;

      // Sample a 129x129 smooth height field covering 1.18x viewport span so
      // small pans reuse the cache seamlessly without clipping edges.
      constexpr int cells = 128;
      constexpr int verts = cells + 1;
      const meters_t extract_span = 2.36f * view.reach ();
      const meters_t step = extract_span / static_cast<float> (cells);
      const meters_t x0 = x_of (view.center) - 0.5f * extract_span;
      const meters_t z0 = z_of (view.center) - 0.5f * extract_span;

      const auto& ground = spatial::get<terrain::surface_elevation> (surface);
      const ElevationChange relief =
        std::max (ElevationChange (60.0f * u::m), highest_above_sea);

      std::vector<ElevationChange> above (static_cast<std::size_t> (verts) *
                                          verts);
      std::vector<std::uint8_t> dry (static_cast<std::size_t> (verts) * verts,
                                     1);
      ElevationChange min_h = 1e9f * u::m;
      ElevationChange max_h = -1e9f * u::m;

      for (int r = 0; r < verts; ++r) {
        const meters_t zm = z0 + static_cast<float> (r) * step;
        const scale_factor_t gz = ratio (zm / spacing_z) * scale_factor[one];
        for (int c = 0; c < verts; ++c) {
          const meters_t xm = x0 + static_cast<float> (c) * step;
          const plan_position_t at = plan_position (xm, zm);
          SurfaceElevation hm = sea_level;
          if (fine) {
            if (const auto refined = fine->sample_height (at))
              hm = *refined;
            else
              hm = sample_bicubic (ground,
                                   width,
                                   height,
                                   ratio (xm / spacing_x) * scale_factor[one],
                                   gz);
          } else {
            hm = sample_bicubic (ground,
                                 width,
                                 height,
                                 ratio (xm / spacing_x) * scale_factor[one],
                                 gz);
          }
          const ElevationChange ab = hm - sea_level;
          const std::size_t idx =
            static_cast<std::size_t> (r) * verts + static_cast<std::size_t> (c);
          above[idx] = ab;
          bool is_dry = ab > 0.25f * u::m;
          if (is_dry && water) {
            // Compare water elevation against the same coarse lattice ground
            // that water lives on, never against fine-refined terrain (whose
            // sub-cell detail can dip below coarse ground on dry hillsides).
            const position_t pos3 = at_height (at, 0.0f * u::m);
            const SurfaceElevation wl =
              water.sample<terrain::surface_elevation> (pos3);
            const SurfaceElevation coarse_h =
              spatial::sample<terrain::surface_elevation> (surface, pos3);
            if (wl - coarse_h > 0.18f * u::m)
              is_dry = false;
          }
          dry[idx] = is_dry ? 1u : 0u;
          if (is_dry) {
            min_h = std::min (min_h, ab);
            max_h = std::max (max_h, ab);
          }
        }
      }

      const int first_level =
        std::max (1, static_cast<int> (std::ceil (ratio (min_h / interval))));
      const int last_level =
        static_cast<int> (std::floor (ratio (max_h / interval)));
      const int max_levels = 96;
      const int level_stride =
        last_level - first_level > max_levels
          ? std::max (1, (last_level - first_level) / max_levels)
          : 1;

      if (last_level < first_level)
        return;

      // Most cells cross only one or two contours. Bin each cell at
      // the levels it straddles, preserving row order within each band,
      // rather than walking all 16,384 cells again for every level.
      static_assert (verts * verts <= 65536);
      std::vector<std::vector<std::uint16_t>> bands (
        1 + (last_level - first_level) / level_stride);
      const auto below = [&] (ElevationChange h) {
        return static_cast<int> (std::floor (ratio (h / interval)));
      };
      for (int r = 0; r < cells; ++r)
        for (int c = 0; c < cells; ++c) {
          const auto i = r * verts + c;
          const auto j = i + verts;
          if (!(dry[i] | dry[i + 1] | dry[j] | dry[j + 1]))
            continue;
          const auto [low, high] =
            std::minmax ({ above[i], above[i + 1], above[j], above[j + 1] });
          // Equality belongs to the high side of a marching square.
          const auto top = std::min (last_level, below (high));
          const auto start = std::max (0, below (low) + 1 - first_level);
          for (int k = (start + level_stride - 1) / level_stride;
               first_level + k * level_stride <= top;
               ++k)
            bands[k].push_back (static_cast<std::uint16_t> (i));
        }

      // Each lattice vertex owns the edge to its right and below. A
      // level stamp lets adjacent cells share nodes without hashing
      // endpoints or clearing the lookup table for every isoline.
      struct Edge {
        int level = 0;
        int node = 0;
      };
      std::vector<Edge> edges (2 * verts * verts);
      std::vector<plan_position_t> nodes;
      std::vector<std::array<int, 2>> adj;

      for (int lvl = first_level; lvl <= last_level; lvl += level_stride) {
        const ElevationChange iso = static_cast<float> (lvl) * interval;
        const bool is_index = (lvl % 5) == 0;
        const bool on_snow = iso > 0.64f * relief;

        nodes.clear ();
        adj.clear ();

        auto get_edge_node = [&] (int col,
                                  int row,
                                  int dir,
                                  meters_t ax,
                                  meters_t az,
                                  ElevationChange va,
                                  meters_t bx,
                                  meters_t bz,
                                  ElevationChange vb) -> int {
          auto& edge = edges[2 * (row * verts + col) + dir];
          if (edge.level == lvl)
            return edge.node;
          const ElevationChange denom = vb - va;
          const proportion_t t =
            (mp_units::abs (denom) > 1e-6f * u::m
               ? std::clamp (ratio ((iso - va) / denom), 0.02f, 0.98f)
               : 0.5f) *
            proportion[one];
          edge = { lvl, static_cast<int> (nodes.size ()) };
          nodes.push_back (plan_position (ax + (bx - ax) * ratio (t),
                                          az + (bz - az) * ratio (t)));
          adj.push_back ({ -1, -1 });
          return edge.node;
        };

        auto link_nodes = [&] (int a, int b) {
          if (a == b)
            return;
          auto push = [&] (int u, int v) {
            if (adj[u][0] < 0)
              adj[u][0] = v;
            else if (adj[u][1] < 0 && adj[u][0] != v)
              adj[u][1] = v;
          };
          push (a, b);
          push (b, a);
        };

        for (const int i00 : bands[(lvl - first_level) / level_stride]) {
          const int r = i00 / verts, c = i00 % verts;
          const meters_t zr = z0 + static_cast<float> (r) * step;
          const meters_t zr1 = zr + step;
          const int i10 = i00 + 1, i01 = i00 + verts, i11 = i01 + 1;
          const ElevationChange v00 = above[i00];
          const ElevationChange v10 = above[i10];
          const ElevationChange v11 = above[i11];
          const ElevationChange v01 = above[i01];
          const int mask = ((v00 >= iso) ? 1 : 0) | ((v10 >= iso) ? 2 : 0) |
                           ((v11 >= iso) ? 4 : 0) | ((v01 >= iso) ? 8 : 0);
          if (mask == 0 || mask == 15)
            continue;

          const meters_t xc = x0 + static_cast<float> (c) * step;
          const meters_t xc1 = xc + step;
          auto top = [&] () {
            return get_edge_node (c, r, 0, xc, zr, v00, xc1, zr, v10);
          };
          auto right = [&] () {
            return get_edge_node (c + 1, r, 1, xc1, zr, v10, xc1, zr1, v11);
          };
          auto bottom = [&] () {
            return get_edge_node (c, r + 1, 0, xc, zr1, v01, xc1, zr1, v11);
          };
          auto left = [&] () {
            return get_edge_node (c, r, 1, xc, zr, v00, xc, zr1, v01);
          };

          switch (mask) {
          case 1:
          case 14:
            link_nodes (left (), top ());
            break;
          case 2:
          case 13:
            link_nodes (top (), right ());
            break;
          case 3:
          case 12:
            link_nodes (left (), right ());
            break;
          case 4:
          case 11:
            link_nodes (right (), bottom ());
            break;
          case 5: {
            const ElevationChange mid = 0.25f * (v00 + v10 + v11 + v01);
            if (mid >= iso) {
              link_nodes (left (), bottom ());
              link_nodes (top (), right ());
            } else {
              link_nodes (left (), top ());
              link_nodes (right (), bottom ());
            }
            break;
          }
          case 6:
          case 9:
            link_nodes (top (), bottom ());
            break;
          case 7:
          case 8:
            link_nodes (left (), bottom ());
            break;
          case 10: {
            const ElevationChange mid = 0.25f * (v00 + v10 + v11 + v01);
            if (mid >= iso) {
              link_nodes (left (), top ());
              link_nodes (right (), bottom ());
            } else {
              link_nodes (left (), bottom ());
              link_nodes (top (), right ());
            }
            break;
          }
          default:
            break;
          }
        }

        // Trace connected chains (open endpoints first, then closed loops).
        std::vector<std::uint8_t> visited (nodes.size (), 0);
        const auto trace = [&] (int start, bool expect_closed) {
          Polyline line;
          line.metres =
            static_cast<int> (std::lround (iso.numerical_value_in (u::m)));
          line.index = is_index;
          line.on_snow = on_snow;
          line.closed = expect_closed;
          int prev = -1;
          int cur = start;
          while (cur >= 0 && !visited[cur]) {
            visited[cur] = 1;
            line.points.push_back (nodes[cur]);
            int next = -1;
            if (adj[cur][0] >= 0 && adj[cur][0] != prev)
              next = adj[cur][0];
            else if (adj[cur][1] >= 0 && adj[cur][1] != prev)
              next = adj[cur][1];
            prev = cur;
            cur = next;
          }
          if (line.points.size () >= 3) {
            if (is_index && line.points.size () >= 18) {
              const std::size_t mid = line.points.size () / 2;
              m_labels.push_back ({ line.points[mid], line.metres, on_snow });
            }
            m_lines.push_back (std::move (line));
          }
        };

        for (std::size_t i = 0; i < nodes.size (); ++i) {
          if (!visited[i] && adj[i][0] >= 0 && adj[i][1] < 0)
            trace (static_cast<int> (i), false);
        }
        for (std::size_t i = 0; i < nodes.size (); ++i) {
          if (!visited[i] && adj[i][0] >= 0)
            trace (static_cast<int> (i), true);
        }
      }
    }

    // Project cached contour polylines to analytic quadratic Bézier curves.
    const points_t fine_hw = 0.34f * u::pt;
    const points_t index_hw = 0.72f * u::pt;
    const opacity_t fine_alpha = 0.56f * view.alpha;
    const opacity_t index_alpha = 0.84f * view.alpha;

    for (const Polyline& line : m_lines) {
      const points_t hw = line.index ? index_hw : fine_hw;
      const DisplayColor col = line.on_snow ? contour_snow
                               : line.index ? contour_index_sepia
                                            : contour_sepia;
      const opacity_t alpha = line.index ? index_alpha : fine_alpha;
      const std::array<points_t, 1> single_hw { hw };
      for_each_visible_run (
        m_path,
        view,
        line.points,
        single_hw,
        line.closed,
        [&] (std::span<ScreenPt> run, bool closed) {
          auto simp = decimate_screen_polyline (run, closed, 2.4f * u::pt);
          smooth_screen_polyline (simp, closed, 1);
          emit_spline_curves (curves, simp, closed, col, alpha, view.clip);
        });
    }

    labels.insert (labels.end (), m_labels.begin (), m_labels.end ());
  }

  void MapCurveBounds::build (const terrain::RiverNetwork& rivers,
                              const terrain::RoadNetwork& roads,
                              const terrain::TrailNetwork& trails) {
    struct Extent {
      plan_position_t lo, hi;
      void include (plan_position_t p) {
        lo = plan_position (std::min (x_of (lo), x_of (p)),
                            std::min (z_of (lo), z_of (p)));
        hi = plan_position (std::max (x_of (hi), x_of (p)),
                            std::max (z_of (hi), z_of (p)));
      }
      Box box () const {
        const auto half = (hi - lo) * 0.5f;
        return { lo + half, half };
      }
    };
    const auto bounds = [] (const auto& points, auto position) -> Box {
      if (points.empty ())
        return {};
      const auto first = position (points.front ());
      Extent range { first, first };
      for (const auto& point : points)
        range.include (position (point));
      return range.box ();
    };
    const auto& circuit = trails.alignment.points;
    longest_line = circuit.size ();
    for (const auto& run : trails.downhills)
      longest_line = std::max (longest_line, run.points.size ());
    trail_blocks.clear ();
    for (std::size_t i = 0; i < circuit.size (); i += block_size) {
      const auto end = std::min (i + block_size, circuit.size ());
      Extent range { circuit[i], circuit[i] };
      for (auto j = i + 1; j < end; ++j)
        range.include (circuit[j]);
      range.include (end == circuit.size () ? circuit.front () : circuit[end]);
      trail_blocks.push_back (range.box ());
    }

    reaches.clear ();
    reaches.reserve (rivers.reaches.size ());
    for (const auto& reach : rivers.reaches) {
      // At overview scales most tributaries are too small to draw.
      // Reject them without paging through their entire alignments.
      longest_line = std::max (longest_line, reach.alignment.points.size ());
      square_meters_t peak {};
      const auto box = bounds (reach.alignment.points, [&] (const auto& p) {
        peak = std::max (peak, p.contributing_area);
        return p.place;
      });
      reaches.push_back ({ box, peak });
    }
    river_blocks.clear ();
    for (std::size_t i = 0; i < reaches.size (); i += block_size) {
      Extent range { reaches[i].center, reaches[i].center };
      square_meters_t peak {};
      const auto end = std::min (i + block_size, reaches.size ());
      for (auto j = i; j < end; ++j) {
        const auto& reach = reaches[j];
        range.include (reach.center - reach.half);
        range.include (reach.center + reach.half);
        peak = std::max (peak, reach.peak_area);
      }
      river_blocks.push_back ({ range.box (), peak });
    }

    ways.clear ();
    ways.reserve (roads.roads.size ());
    for (const auto& road : roads.roads) {
      longest_line = std::max (longest_line, road.points.size ());
      ways.push_back (bounds (road.points, std::identity {}));
    }
  }

  void MapPen::reserve (const MapCurveBounds& bounds) {
    // A closed circuit can also project its first point at the end.
    m_path.screen (bounds.longest_line + 1);
    m_path.unwrapped (bounds.longest_line);
  }

  bool MapCurveBounds::Box::outside (const MapViewTransform& view) const {
    return outside (view, map_vec::view_padding (view));
  }

  bool MapCurveBounds::Box::outside (const MapViewTransform& view,
                                     meters_t pad) const {
    if (view.whole_world)
      return false;
    const auto d = map_vec::wrap_delta (center - view.center, view.period);
    // Across half a lap the shortest segment can leave the raw bounds.
    // In that axis let the exact per-segment test decide.
    const auto misses =
      [pad] (meters_t offset, meters_t radius, meters_t span, meters_t period) {
        return radius < 0.25f * period &&
               abs (offset) > radius + 0.5f * span + pad + 1.0f * u::m;
      };
    return misses (x_of (d),
                   x_of (half),
                   view.span_x,
                   plan_value (view.period).x () * u::m) ||
           misses (z_of (d),
                   z_of (half),
                   view.span_z,
                   plan_value (view.period).z () * u::m);
  }

  // The colour of the string round a parcel. A thin pale edge
  // holds it clear of the contours, with enough air between stitches
  // that a path, road or bridge can still be read underneath.
  void MapPen::footway (render::CurveList& curves,
                        const MapViewTransform& view,
                        std::span<const plan_position_t> line,
                        DisplayColor ink,
                        meters_t limit) {
    using namespace map_vec;
    if (line.size () < 2 || view.span_x > limit)
      return;
    const std::array half { 1.26f * u::pt };
    for_each_visible_run (
      m_path, view, line, half, false, [&] (std::span<ScreenPt> run, bool) {
        auto thread = decimate_screen_polyline (run, false, .42f * u::pt);
        if (thread.size () < 2)
          return;
        emit_spline_curves (curves,
                            thread,
                            false,
                            DisplayColor (.997f, .955f, .771f),
                            view.alpha,
                            view.clip,
                            .88f * u::pt,
                            11.f * u::pt,
                            6.7f * u::pt);
        emit_spline_curves (curves,
                            thread,
                            false,
                            ink,
                            view.alpha,
                            view.clip,
                            {},
                            11.f * u::pt,
                            6.7f * u::pt);
      });
  }

  // Charted reaches are straight. Smoothing a bend could put the
  // chart over the very point of land the sounding led us around.
  void MapPen::waterway (render::CurveList& curves,
                         const MapViewTransform& view,
                         std::span<const plan_position_t> line) {
    using namespace map_vec;
    if (view.span_x > 6500.f * u::m)
      return;
    const std::array half { .95f * u::pt };
    for_each_visible_run (
      m_path, view, line, half, false, [&] (std::span<ScreenPt> run, bool) {
        for (std::size_t i = 1; i < run.size (); ++i) {
          const auto leg = run.subspan (i - 1, 2);
          emit_spline_curves (curves,
                              leg,
                              false,
                              DisplayColor (.06f, .24f, .32f),
                              .83f * view.alpha,
                              view.clip,
                              .74f * u::pt,
                              10.f * u::pt,
                              4.8f * u::pt);
          emit_spline_curves (curves,
                              leg,
                              false,
                              DisplayColor (.96f, .95f, .77f),
                              view.alpha,
                              view.clip,
                              {},
                              10.f * u::pt,
                              4.8f * u::pt);
        }
      });
  }

  void MapPen::route (render::CurveList& curves,
                      const MapViewTransform& view,
                      const PostedRoute& route) {
    using namespace map_vec;
    const auto& road = route.line.points;
    const auto& legs = route.sections;
    if (road.size () != legs.size () + 1)
      return;
    // The paint stays unbroken on the road, dashed on a walking trail
    // and dotted across a missing or abandoned link. Use the same seam
    // and bezel clipping as the ink underneath.
    enum Stroke { solid, dash, dot };
    const auto stroke = [&] (std::size_t edge) {
      const auto& part = legs[edge];
      return part.abandoned || part.gap ? dot : part.trail ? dash : solid;
    };
    for (std::size_t i = 0; i < legs.size ();) {
      const auto style = stroke (i);
      auto end = i + 1;
      while (end < legs.size () && stroke (end) == style)
        ++end;
      const std::array half { (style == solid ? 1.56f : 1.38f) * u::pt };
      const auto line = std::span (road).subspan (i, end - i + 1);
      for_each_visible_run (
        m_path,
        view,
        line,
        half,
        false,
        [&] (std::span<ScreenPt> visible, bool) {
          auto path = decimate_screen_polyline (visible, false, .48f * u::pt);
          if (path.size () < 2)
            return;
          smooth_screen_polyline (path, false, 1);
          // Lay all the dark ink first. A per-segment casing would
          // cut across the previous segment at every short joint.
          const auto period = (style == solid  ? 0.f
                               : style == dash ? 12.f
                                               : 6.4f) *
                              u::pt;
          const auto on = (style == dash ? 7.f : .55f) * u::pt;
          emit_spline_curves (curves,
                              path,
                              false,
                              DisplayColor (.38f, .12f, .06f),
                              .89f * view.alpha,
                              view.clip,
                              1.03f * u::pt,
                              period,
                              on);
          emit_spline_curves (curves,
                              path,
                              false,
                              style == dot ? DisplayColor (1.f, .61f, .34f)
                                           : DisplayColor (1.f, .82f, .28f),
                              view.alpha,
                              view.clip,
                              {},
                              period,
                              on);
        });
      i = end;
    }
  }

  void MapPen::networks (render::CurveList& curves,
                         const MapViewTransform& view,
                         const terrain::RiverNetwork& rivers,
                         const terrain::TrailNetwork& trails,
                         const terrain::RoadNetwork& roads,
                         bool include_grid,
                         bool include_sightlines,
                         const MapCurveBounds& bounds) {
    MOPPE_PROFILE_ZONE ("hud.emit_map_curves");
    using namespace map_vec;
    const meters_t period_x = plan_value (view.period).x () * u::m;
    const meters_t period_z = plan_value (view.period).z () * u::m;
    if (period_x <= 0.0f * u::m || period_z <= 0.0f * u::m ||
        view.span_x <= 0.0f * u::m)
      return;

    // Visual scale factor relative to a standard 1800 m local sheet so widths
    // stay crisp and balanced across 600 m .. 80 km zoom levels.
    const float zoom_t = std::clamp (
      std::log2 (80000.0f / std::max (meters_value (view.span_x), 500.0f)) /
        7.0f,
      0.0f,
      1.0f);
    const points_t decimate_step = (1.6f - 0.4f * zoom_t) * u::pt;
    const int river_smooth_passes = view.span_x <= 5000.0f * u::m    ? 4
                                    : view.span_x <= 12000.0f * u::m ? 2
                                                                     : 1;
    const int way_smooth_passes = view.span_x <= 5000.0f * u::m ? 3 : 1;

    if (include_grid)
      map_grid::each_line (view,
                           [&] (bool,
                                int,
                                meters_t,
                                const map_grid::Line& line,
                                const map_grid::Line&) {
                             curves.add_line (points_value (line.a.x),
                                              points_value (line.a.y),
                                              points_value (line.b.x),
                                              points_value (line.b.y),
                                              .28f,
                                              grid_ink,
                                              opacity_value (.18f * view.alpha),
                                              view.clip);
                           });

    // 2. Rivers: tapered analytic quadratic Béziers with two-pass bank casing
    // so every confluence blends seamlessly.
    auto& river_banks = curves;
    auto& river_cores = m_cores;
    river_cores.clear ();
    const square_meters_t least_area =
      std::max (square_meters_t (1.0f * u::m2), rivers.minimum_area);
    constexpr square_meters_t ordinary_area = 100.0e6f * u::m2;
    const scale_factor_t area_scale =
      std::max (0.65f, ratio ((view.span_x * view.span_z) / ordinary_area)) *
      scale_factor[one];
    const square_meters_t min_area = least_area * ratio (area_scale);

    // The relief already carries the flooded area. Keep the centreline
    // fine enough to read a crossing even on a compact route preview.
    // Drainage area distinguishes tributaries from the main channel.
    const auto river_half = [&] (square_meters_t area) {
      const auto orders = std::log2 (std::max (1.f, ratio (area / min_area)));
      const auto fine = .42f + .18f * zoom_t;
      const auto broad = 1.18f + .68f * zoom_t;
      return std::min (fine + (.115f + .105f * zoom_t) * orders, broad) * u::pt;
    };

    // Unprojecting the four corners is a property of the lens, shared
    // by the tens of thousands of reaches on a single sheet.
    const auto padding = view_padding (view);
    for (std::size_t k = 0; k < rivers.reaches.size (); ++k) {
      constexpr auto step = MapCurveBounds::block_size;
      if (k % step == 0 && k / step < bounds.river_blocks.size ()) {
        const auto& batch = bounds.river_blocks[k / step];
        if (batch.peak_area < min_area || batch.outside (view, padding)) {
          k += step - 1;
          continue;
        }
      }
      if (k < bounds.reaches.size () &&
          (bounds.reaches[k].peak_area < min_area ||
           bounds.reaches[k].outside (view, padding)))
        continue;
      const auto& reach = rivers.reaches[k];
      const auto& pts = reach.alignment.points;
      if (pts.size () < 2)
        continue;

      // Split reach into sub-runs that meet the area threshold.
      std::size_t i = 0;
      while (i < pts.size ()) {
        while (i < pts.size () && pts[i].contributing_area < min_area)
          ++i;
        if (i >= pts.size ())
          break;
        const auto start = i > 0 ? i - 1 : i;
        while (i < pts.size () && pts[i].contributing_area >= min_area)
          ++i;
        const auto section = std::span (pts).subspan (start, i - start);
        const auto reach_pts =
          section |
          std::views::transform ([] (const auto& p) { return p.place; });
        const auto reach_hw =
          section | std::views::transform ([&] (const auto& p) {
            return river_half (p.contributing_area);
          });
        for_each_visible_run (
          m_path,
          view,
          reach_pts,
          reach_hw,
          false,
          [&] (std::span<ScreenPt> run, bool closed) {
            auto simp = decimate_screen_polyline (run, closed, decimate_step);
            smooth_screen_polyline (simp, closed, river_smooth_passes);
            emit_spline_curves (river_banks,
                                simp,
                                closed,
                                river_bank_ink,
                                .40f * view.alpha,
                                view.clip,
                                (.19f + .10f * zoom_t) * u::pt);
            emit_spline_curves (river_cores,
                                simp,
                                closed,
                                river_ink,
                                (.82f - .12f * zoom_t) * view.alpha,
                                view.clip);
          });
      }
    }

    curves.append (river_cores);

    // 3. Sanctuary intervisibility sightlines (delicate ochre dashes).
    if (include_sightlines) {
      for (const auto& [a_idx, b_idx] : roads.sightlines) {
        if (a_idx >= roads.places.size () || b_idx >= roads.places.size ())
          continue;
        const terrain::RoadPlace& pa = roads.places[a_idx];
        const terrain::RoadPlace& pb = roads.places[b_idx];
        const std::array<plan_position_t, 2> pair { pa.at, pb.at };
        const std::array<points_t, 1> hw { 0.42f * u::pt };
        for_each_visible_run (
          m_path, view, pair, hw, false, [&] (std::span<ScreenPt> run, bool) {
            emit_spline_curves (curves,
                                run,
                                false,
                                sightline_ink,
                                0.48f * view.alpha,
                                view.clip,
                                0.0f * u::pt,
                                9.5f * u::pt,
                                4.5f * u::pt);
          });
      }
    }

    // 4. Roads, forest tracks, trails, footpaths, and abandoned ways
    // (two-pass casing + fill so junctions join cleanly with zero dark caps).
    auto& old_ways = curves;
    m_footpaths.clear ();
    m_trails.clear ();
    m_track_casings.clear ();
    m_track_fills.clear ();
    m_road_casings.clear ();
    m_road_fills.clear ();
    m_highway_casings.clear ();
    m_highway_fills.clear ();
    // Broaden the ink with the real pavement at street scale.
    // The navigator trades the footpath hierarchy for a visible lane.
    const auto weight = view.navigator ? 1.24f : 1.f;
    const auto highway_fill_hw = std::max (
      weight * (1.05f + .92f * zoom_t) * u::pt, 3.65f * u::m * view.scale);
    const auto highway_case_hw =
      highway_fill_hw + (.63f + .26f * zoom_t) * u::pt;
    const auto road_fill_hw = std::max (weight * (.78f + .72f * zoom_t) * u::pt,
                                        2.8f * u::m * view.scale);
    const auto road_case_hw = road_fill_hw + (.54f + .24f * zoom_t) * u::pt;
    const auto track_fill_hw = std::max (
      weight * (.56f + .45f * zoom_t) * u::pt, 1.65f * u::m * view.scale);
    const auto track_case_hw = track_fill_hw + (.38f + .17f * zoom_t) * u::pt;
    const points_t trail_hw = (0.54f + 0.30f * zoom_t) * u::pt;
    const points_t footpath_hw = (0.44f + 0.22f * zoom_t) * u::pt;
    const points_t old_road_hw = (0.65f + 0.35f * zoom_t) * u::pt;

    for (std::size_t k = 0; k < roads.roads.size (); ++k) {
      if (k < bounds.ways.size () && bounds.ways[k].outside (view, padding))
        continue;
      const auto& road = roads.roads[k];
      if (road.points.size () < 2)
        continue;
      const bool abandoned = road.abandoned > age_t {};
      const bool is_road = road.kind == terrain::Road::Kind::Road;
      const bool is_highway = road.tier == terrain::WayTier::Highway;
      const bool is_track = road.tier == terrain::WayTier::ForestTrack;
      const bool is_mountain_trail = road.tier == terrain::WayTier::Trail;
      const points_t base_hw = abandoned ? (is_road ? old_road_hw : footpath_hw)
                               : is_highway        ? highway_fill_hw
                               : is_track          ? track_fill_hw
                               : is_road           ? road_fill_hw
                               : is_mountain_trail ? trail_hw
                                                   : footpath_hw;
      const std::array<points_t, 1> hw { base_hw };
      for_each_visible_run (
        m_path,
        view,
        road.points,
        hw,
        false,
        [&] (std::span<ScreenPt> run, bool closed) {
          auto simp = decimate_screen_polyline (run, closed, decimate_step);
          smooth_screen_polyline (simp, closed, way_smooth_passes);
          if (is_highway && !abandoned) {
            emit_spline_curves (m_highway_casings,
                                simp,
                                closed,
                                road_casing_ink,
                                0.98f * view.alpha,
                                view.clip,
                                highway_case_hw - highway_fill_hw);
            emit_spline_curves (m_highway_fills,
                                simp,
                                closed,
                                highway_fill_ink,
                                0.98f * view.alpha,
                                view.clip);
          } else if (is_track && !abandoned) {
            emit_spline_curves (m_track_casings,
                                simp,
                                closed,
                                road_casing_ink,
                                0.78f * view.alpha,
                                view.clip,
                                track_case_hw - track_fill_hw);
            emit_spline_curves (m_track_fills,
                                simp,
                                closed,
                                forest_track_ink,
                                0.92f * view.alpha,
                                view.clip);
          } else if (is_road && !abandoned) {
            emit_spline_curves (m_road_casings,
                                simp,
                                closed,
                                road_casing_ink,
                                0.96f * view.alpha,
                                view.clip,
                                road_case_hw - road_fill_hw);
            emit_spline_curves (m_road_fills,
                                simp,
                                closed,
                                road_fill_ink,
                                0.98f * view.alpha,
                                view.clip);
          } else if (is_road && abandoned) {
            emit_spline_curves (old_ways,
                                simp,
                                closed,
                                old_way_ink,
                                0.80f * view.alpha,
                                view.clip,
                                0.0f * u::pt,
                                8.0f * u::pt,
                                4.5f * u::pt);
          } else if (abandoned) {
            emit_spline_curves (old_ways,
                                simp,
                                closed,
                                old_way_ink,
                                0.68f * view.alpha,
                                view.clip,
                                0.0f * u::pt,
                                6.0f * u::pt,
                                2.4f * u::pt);
          } else if (is_mountain_trail) {
            emit_spline_curves (m_trails,
                                simp,
                                closed,
                                mountain_trail_ink,
                                0.88f * view.alpha,
                                view.clip,
                                0.0f * u::pt,
                                (5.8f + 1.8f * zoom_t) * u::pt,
                                (2.9f + 0.9f * zoom_t) * u::pt);
          } else {
            // Crisp Nordic dotted footpath / faint path.
            emit_spline_curves (m_footpaths,
                                simp,
                                closed,
                                footpath_ink,
                                0.82f * view.alpha,
                                view.clip,
                                0.0f * u::pt,
                                (3.6f + 1.2f * zoom_t) * u::pt,
                                0.35f * u::pt);
          }
        });
    }

    curves.append (m_footpaths);
    curves.append (m_trails);
    curves.append (m_track_casings);
    curves.append (m_track_fills);
    curves.append (m_road_casings);
    curves.append (m_road_fills);
    curves.append (m_highway_casings);
    curves.append (m_highway_fills);

    // 4b. Rock tunnel symbols: dashed Scandinavian cartographic tunnel lines
    //     plus outward-flaring portal chevron brackets at both mouths.
    {
      const DisplayColor tunnel_ink (0.07f, 0.24f, 0.48f);
      const DisplayColor tunnel_halo (0.96f, 0.94f, 0.89f);
      const points_t bore_hw = (1.15f + 0.65f * zoom_t) * u::pt;
      const points_t tick_len = (4.2f + 2.4f * zoom_t) * u::pt;
      const points_t tick_hw = (0.72f + 0.35f * zoom_t) * u::pt;
      const std::array<points_t, 1> thw { bore_hw };
      const std::array<points_t, 1> bhw { tick_hw };
      std::vector<plan_position_t> seg;
      for (const auto& road : roads.roads) {
        if (road.tunnels.empty ())
          continue;
        for (const terrain::RoadTunnel& t : road.tunnels) {
          if (t.first >= t.last || t.last >= road.points.size ())
            continue;
          seg.assign (road.points.begin () + t.first,
                      road.points.begin () + t.last + 1);
          for_each_visible_run (
            m_path, view, seg, thw, false, [&] (std::span<ScreenPt> run, bool) {
              emit_spline_curves (curves,
                                  run,
                                  false,
                                  tunnel_halo,
                                  0.92f * view.alpha,
                                  view.clip,
                                  0.55f * u::pt);
              emit_spline_curves (curves,
                                  run,
                                  false,
                                  tunnel_ink,
                                  0.98f * view.alpha,
                                  view.clip,
                                  0.0f * u::pt,
                                  (6.5f + 2.5f * zoom_t) * u::pt,
                                  (3.4f + 1.3f * zoom_t) * u::pt);
              if (run.size () >= 2) {
                const auto bracket = [&] (ScreenPt mouth, ScreenPt inside) {
                  const points_t dx = mouth.x - inside.x;
                  const points_t dy = mouth.y - inside.y;
                  const points_t len =
                    std::hypot (points_value (dx), points_value (dy)) * u::pt;
                  if (len < 1e-3f * u::pt)
                    return;
                  const scale_factor_t ux =
                    (dx / len).numerical_value_in (one) * scale_factor[one];
                  const scale_factor_t uy =
                    (dy / len).numerical_value_in (one) * scale_factor[one];
                  const scale_factor_t lx = -uy;
                  const scale_factor_t ly = ux;
                  const std::array<ScreenPt, 3> chev {
                    ScreenPt {
                      mouth.x +
                        (0.65f * ux + 0.85f * lx).numerical_value_in (one) *
                          tick_len,
                      mouth.y +
                        (0.65f * uy + 0.85f * ly).numerical_value_in (one) *
                          tick_len,
                      tick_hw },
                    ScreenPt { mouth.x, mouth.y, tick_hw },
                    ScreenPt {
                      mouth.x +
                        (0.65f * ux - 0.85f * lx).numerical_value_in (one) *
                          tick_len,
                      mouth.y +
                        (0.65f * uy - 0.85f * ly).numerical_value_in (one) *
                          tick_len,
                      tick_hw },
                  };
                  emit_spline_curves (curves,
                                      chev,
                                      false,
                                      tunnel_ink,
                                      0.98f * view.alpha,
                                      view.clip);
                };
                bracket (run.front (), run[1]);
                bracket (run.back (), run[run.size () - 2]);
              }
            });
        }
      }
      (void)bhw;
    }

    // 5. Walking trail circuit: two-pass parchment halo + crisp Swiss crimson
    // dashes so adjacent Bézier joints never notch the red dashes.
    if (trails.alignment.points.size () >= 2) {
      auto& trail_halos = curves;
      auto& trail_cores = m_cores;
      trail_cores.clear ();
      const points_t trail_hw = (0.68f + 0.42f * zoom_t) * u::pt;
      const points_t halo_extra = (0.38f + 0.18f * zoom_t) * u::pt;
      const std::array<points_t, 1> hw { trail_hw };
      const points_t dash_p = (8.8f + 4.4f * zoom_t) * u::pt;
      const points_t dash_on = (4.8f + 2.4f * zoom_t) * u::pt;
      for_each_visible_run (
        m_path,
        view,
        trails.alignment.points,
        hw,
        true,
        [&] (std::span<ScreenPt> run, bool closed) {
          auto simp = decimate_screen_polyline (run, closed, decimate_step);
          smooth_screen_polyline (simp, closed, way_smooth_passes);
          emit_spline_curves (trail_halos,
                              simp,
                              closed,
                              trail_halo_ink,
                              0.82f * view.alpha,
                              view.clip,
                              halo_extra,
                              dash_p,
                              dash_on);
          emit_spline_curves (trail_cores,
                              simp,
                              closed,
                              trail_ink,
                              0.96f * view.alpha,
                              view.clip,
                              0.0f * u::pt,
                              dash_p,
                              dash_on);
        },
        bounds.trail_blocks);
      curves.append (trail_cores);
      // A solid orange descent leaves and rejoins the dashed circuit.
      const std::array<points_t, 1> race_width { 1.5f * trail_hw };
      for (const auto& course : trails.downhills)
        for_each_visible_run (
          m_path,
          view,
          course.points,
          race_width,
          false,
          [&] (std::span<ScreenPt> run, bool closed) {
            auto line = decimate_screen_polyline (run, closed, decimate_step);
            emit_spline_curves (curves,
                                line,
                                closed,
                                trail_halo_ink,
                                .9f * view.alpha,
                                view.clip,
                                halo_extra);
            emit_spline_curves (curves,
                                line,
                                closed,
                                DisplayColor (.96f, .31f, .04f),
                                view.alpha,
                                view.clip);
          });
    }
  }

  void map_vec::draw_paving (render::DrawList& dl,
                             const MapViewTransform& view,
                             const MapStructures& sites) {
    if (view.span_x >= 2000.f * u::m || view.scale <= decltype (view.scale) {})
      return;
    const auto reach = view.reach ();
    const StructureInk ink { dl, view };
    dl.begin (render::Prim::Triangles);
    for (const auto& fp : sites.footprints)
      if (fp.kind == MapStructures::Footprint::Kind::Paving)
        ink.footprint (fp, reach);
    dl.end ();
  }

  void map_vec::draw_sites (render::DrawList& dl,
                            const MapViewTransform& view,
                            const MapStructures& sites) {
    if (view.scale <= decltype (view.scale) {})
      return;
    const auto reach = view.reach () + 10.f * u::pt / view.scale;
    const StructureInk ink { dl, view };
    dl.begin (render::Prim::Triangles);
    ink.railway (sites.railway, sites.railway_tunnel, reach);
    for (const auto& fp : sites.footprints)
      if (fp.kind != MapStructures::Footprint::Kind::Paving)
        ink.footprint (fp, reach);
    dl.end ();
  }

  void draw_map_structures (render::DrawList& dl,
                            const MapViewTransform& view,
                            const MapStructures* structures,
                            const terrain::RoadNetwork& roads,
                            const terrain::RouteGraph* route_graph) {
    using namespace map_vec;
    const meters_t period_x = plan_value (view.period).x () * u::m;
    const meters_t period_z = plan_value (view.period).z () * u::m;
    if (period_x <= 0.0f * u::m || period_z <= 0.0f * u::m ||
        view.span_x <= 0.0f * u::m)
      return;

    const auto place_pt =
      [&] (const plan_position_t& at, points_t& sx, points_t& sy) -> bool {
      meters_t dx {}, dz {};
      if (view.whole_world) {
        dx = x_of (at) - period_x * std::floor (ratio (x_of (at) / period_x)) -
             x_of (view.center);
        dz = z_of (at) - period_z * std::floor (ratio (z_of (at) / period_z)) -
             z_of (view.center);
      } else {
        dx = wrap_delta (x_of (at) - x_of (view.center), period_x);
        dz = wrap_delta (z_of (at) - z_of (view.center), period_z);
      }
      const ScreenPt sp = project (view, dx, dz);
      sx = sp.x;
      sy = sp.y;
      return view.inside_clip (sx, sy, 7.f * u::pt);
    };

    const auto screen_dir = [&] (const plan_direction_t& fwd) {
      const meters_t unit = 1.0f * u::m;
      const points_t sx = plan_value (fwd).x () * unit * view.right_x +
                          plan_value (fwd).z () * unit * view.right_z;
      const points_t sy = plan_value (fwd).x () * unit * view.down_x +
                          plan_value (fwd).z () * unit * view.down_z;
      const points_t len = hypot (sx, sy);
      return len > 1e-6f * u::pt
               ? plan_unit_direction (Vec2 (ratio (sx / len), ratio (sy / len)))
               : plan_unit_direction (Vec2 (0.0f, 1.0f));
    };

    const opacity_t a = view.alpha;

    if (structures)
      draw_sites (dl, view, *structures);

    // Crisp surveyor triangulation triangles for peak sanctuaries.
    const points_t r = (view.span_x <= 4000.0f * u::m ? 5.6f : 4.6f) * u::pt;
    for (const terrain::RoadPlace& place : roads.places) {
      if (place.kind != terrain::RoadPlace::Kind::Sanctuary)
        continue;
      points_t cx {}, cy {};
      if (!place_pt (place.at, cx, cy))
        continue;
      const points_t tx = cx, ty = cy - r;
      const points_t lx = cx - 0.87f * r, ly = cy + 0.5f * r;
      const points_t rx = cx + 0.87f * r, ry = cy + 0.5f * r;
      dl.color (sanctuary_halo_ink, opacity_value (0.82f * a));
      dl.line (points_value (tx),
               points_value (ty),
               points_value (lx),
               points_value (ly),
               2.8f);
      dl.line (points_value (lx),
               points_value (ly),
               points_value (rx),
               points_value (ry),
               2.8f);
      dl.line (points_value (rx),
               points_value (ry),
               points_value (tx),
               points_value (ty),
               2.8f);
      dl.color (sanctuary_ink, opacity_value (0.98f * a));
      dl.line (points_value (tx),
               points_value (ty),
               points_value (lx),
               points_value (ly),
               1.25f);
      dl.line (points_value (lx),
               points_value (ly),
               points_value (rx),
               points_value (ry),
               1.25f);
      dl.line (points_value (rx),
               points_value (ry),
               points_value (tx),
               points_value (ty),
               1.25f);
      draw_disc (dl, cx, cy + 0.2f * u::pt, 1.35f * u::pt, 12);
    }

    // Convivial RouteGraph symbols scaled cleanly by zoom level so the survey
    // sheet stays legible from continental overview down to footpath detail.
    if (route_graph && !route_graph->places.empty ()) {
      const bool show_meso = view.span_x <= 32000.0f * u::m;
      const bool show_micro = view.span_x <= 12000.0f * u::m;
      for (const terrain::RoutePlace& p : route_graph->places) {
        if (p.kind == terrain::PlaceKind::Sanctuary)
          continue;
        if (p.scale == terrain::PlaceScale::Meso && !show_meso)
          continue;
        if (p.scale == terrain::PlaceScale::Micro && !show_micro)
          continue;
        points_t cx {}, cy {};
        if (!place_pt (p.at, cx, cy))
          continue;
        if (p.kind == terrain::PlaceKind::ViewBench && p.has_facing) {
          const auto facing = screen_dir (p.facing);
          draw_place_symbol (dl, p.kind, cx, cy, a, &facing);
        } else
          draw_place_symbol (dl, p.kind, cx, cy, a);
      }
    }
  }

  void draw_place_symbol (render::DrawList& dl,
                          terrain::PlaceKind kind,
                          points_t cx,
                          points_t cy,
                          opacity_t a,
                          const plan_direction_t* facing) {
    using namespace map_vec;
    switch (kind) {
    case terrain::PlaceKind::Harbor:
      dl.color (sanctuary_halo_ink, opacity_value (0.85f * a));
      draw_disc (dl, cx, cy, 4.2f * u::pt, 14);
      dl.color (harbor_ink, opacity_value (0.96f * a));
      draw_ring (dl, cx, cy, 3.2f * u::pt, 1.15f * u::pt);
      draw_disc (dl, cx, cy, 1.1f * u::pt, 10);
      break;
    case terrain::PlaceKind::Village:
    case terrain::PlaceKind::Crossroads: {
      const points_t rad =
        (kind == terrain::PlaceKind::Village ? 3.4f : 2.7f) * u::pt;
      dl.color (sanctuary_halo_ink, opacity_value (0.85f * a));
      draw_disc (dl, cx, cy, rad + 1.0f * u::pt, 14);
      dl.color (village_ink, opacity_value (0.94f * a));
      draw_ring (dl, cx, cy, rad, 1.1f * u::pt);
      break;
    }
    case terrain::PlaceKind::Trailhead:
      dl.color (sanctuary_halo_ink, opacity_value (0.85f * a));
      draw_disc (dl, cx, cy, 3.2f * u::pt, 12);
      dl.color (trailhead_ink, opacity_value (0.95f * a));
      draw_disc (dl, cx, cy, 2.2f * u::pt, 12);
      break;
    case terrain::PlaceKind::Campsite: {
      const points_t s = 3.2f * u::pt;
      dl.color (sanctuary_halo_ink, opacity_value (0.85f * a));
      draw_disc (dl, cx, cy, s + 0.8f * u::pt, 12);
      dl.color (campsite_ink, opacity_value (0.96f * a));
      dl.line (points_value (cx - s),
               points_value (cy + 0.7f * s),
               points_value (cx),
               points_value (cy - 0.8f * s),
               1.35f);
      dl.line (points_value (cx),
               points_value (cy - 0.8f * s),
               points_value (cx + s),
               points_value (cy + 0.7f * s),
               1.35f);
      break;
    }
    case terrain::PlaceKind::Waterfall:
      dl.color (sanctuary_halo_ink, opacity_value (0.80f * a));
      draw_disc (dl, cx, cy, 3.0f * u::pt, 12);
      dl.color (waterfall_ink, opacity_value (0.96f * a));
      draw_disc (dl, cx, cy, 2.0f * u::pt, 12);
      break;
    case terrain::PlaceKind::Garden:
    case terrain::PlaceKind::Fountain:
      dl.color (kind == terrain::PlaceKind::Garden ? garden_ink : waterfall_ink,
                opacity_value (0.90f * a));
      draw_ring (dl, cx, cy, 2.2f * u::pt, 0.9f * u::pt);
      break;
    case terrain::PlaceKind::ViewBench: {
      dl.color (bench_ink, opacity_value (0.90f * a));
      draw_disc (dl, cx, cy, 1.55f * u::pt, 10);
      if (facing) {
        const plan_direction_t sd = *facing;
        const points_t tick = 3.6f * u::pt;
        dl.line (points_value (cx),
                 points_value (cy),
                 points_value (cx + plan_value (sd).x () * tick),
                 points_value (cy + plan_value (sd).z () * tick),
                 1.0f);
      }
      break;
    }
    case terrain::PlaceKind::Pass: {
      const points_t s = 2.8f * u::pt;
      dl.color (road_casing_ink, opacity_value (0.85f * a));
      dl.line (points_value (cx - s),
               points_value (cy - s),
               points_value (cx + s),
               points_value (cy + s),
               1.05f);
      dl.line (points_value (cx - s),
               points_value (cy + s),
               points_value (cx + s),
               points_value (cy - s),
               1.05f);
      break;
    }
    default:
      break;
    }
  }
}
