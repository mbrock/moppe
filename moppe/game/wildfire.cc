#include <moppe/game/wildfire.hh>

#include <moppe/game/sprites.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/render/texture_pixels.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <iostream>

namespace moppe::game {
  namespace {
    namespace wildfire_parts {
      const direction_t world_up = unit_direction (Vec3 (0, 1, 0));

      std::uint32_t mix_hash (std::uint32_t v) noexcept {
        v ^= v >> 16;
        v *= 0x7feb352du;
        v ^= v >> 15;
        v *= 0x846ca68bu;
        v ^= v >> 16;
        return v;
      }

      proportion_t hash_share (std::uint32_t seed,
                               std::uint32_t lane) noexcept {
        return (static_cast<float> (mix_hash (seed ^ (lane * 0x9e3779b9u)) &
                                    0x00ffffffu) /
                static_cast<float> (0x01000000u)) *
               proportion[one];
      }

      proportion_t clamp_share (proportion_t v) noexcept {
        if (!std::isfinite (v.numerical_value_in (one)))
          return 0.0f * proportion[one];
        return std::clamp (v, 0.0f * proportion[one], 1.0f * proportion[one]);
      }

      proportion_t wrap_phase (scale_factor_t value) noexcept {
        return clamp_share ((value.numerical_value_in (one) -
                             std::floor (value.numerical_value_in (one))) *
                            proportion[one]);
      }

      position_t shift (const position_t& p, const displacement_t& d) {
        return p + quantity_cast<isq::position_vector> (d);
      }

      // Procedural 64x64 flame-tongue texture: bright dense teardrop core at
      // the base narrowing into jagged, wispy dancing flame licks at the tip.
      render::TexturePtr make_flame_texture (render::Renderer& r) {
        constexpr int n = 64;
        std::vector<std::uint8_t> px (static_cast<std::size_t> (n) * n * 4u, 0);
        for (int y = 0; y < n; ++y) {
          // v = 0 at base, 1 at tip.
          const proportion_t v = (static_cast<float> (y) + 0.5f) /
                                 static_cast<float> (n) * proportion[one];
          const scale_factor_t vs =
            v.numerical_value_in (one) * scale_factor[one];
          // Teardrop half-width with subtle wavy licks.
          const scale_factor_t sway =
            0.09f * std::sin (vs.numerical_value_in (one) * 9.5f) *
            vs.numerical_value_in (one) * scale_factor[one];
          const scale_factor_t half_w =
            (0.42f *
               std::pow (std::max (0.0f, 1.0f - vs.numerical_value_in (one)),
                         0.72f) *
               std::min (1.0f, vs.numerical_value_in (one) * 4.5f + 0.25f) +
             0.04f * std::sin (vs.numerical_value_in (one) * 18.0f)) *
            scale_factor[one];
          for (int x = 0; x < n; ++x) {
            const scale_factor_t u =
              ((static_cast<float> (x) + 0.5f) / static_cast<float> (n) - 0.5f -
               sway.numerical_value_in (one)) *
              scale_factor[one];
            const scale_factor_t nx =
              std::abs (u.numerical_value_in (one)) /
              std::max (0.04f, half_w.numerical_value_in (one)) *
              scale_factor[one];
            // Side wisps & forked flame tips.
            const scale_factor_t rib =
              (0.82f + 0.18f * std::cos (u.numerical_value_in (one) * 26.0f +
                                         vs.numerical_value_in (one) * 11.0f)) *
              scale_factor[one];
            const scale_factor_t radial =
              std::max (0.0f,
                        1.0f - nx.numerical_value_in (one) *
                                 nx.numerical_value_in (one)) *
              scale_factor[one];
            const scale_factor_t tip_fade =
              std::max (0.0f,
                        1.0f - vs.numerical_value_in (one) *
                                 vs.numerical_value_in (one)) *
              scale_factor[one];
            const scale_factor_t base_fade =
              std::min (1.0f, vs.numerical_value_in (one) * 7.0f) *
              scale_factor[one];
            const proportion_t alpha =
              clamp_share ((std::pow (radial.numerical_value_in (one), 1.35f) *
                            rib.numerical_value_in (one) *
                            tip_fade.numerical_value_in (one) *
                            base_fade.numerical_value_in (one) * 1.25f) *
                           proportion[one]);
            const std::size_t idx = (static_cast<std::size_t> (y) * n +
                                     static_cast<std::size_t> (x)) *
                                    4u;
            px[idx + 0] = 255;
            px[idx + 1] = 255;
            px[idx + 2] = 255;
            px[idx + 3] = static_cast<std::uint8_t> (
              std::lround (alpha.numerical_value_in (one) * 255.0f));
          }
        }
        render::TextureDesc desc;
        desc.width = n;
        desc.height = n;
        desc.format = render::TextureFormat::RGBA8;
        desc.filter = render::TextureFilter::Linear;
        desc.wrap = render::TextureWrap::Clamp;
        return r.create_texture (desc, px.data ());
      }

      // Emits a camera-facing billboard quad oriented along `up_axis` of size
      // `half_w` x `half_h`.
      void emit_billboard (render::DrawList& dl,
                           const position_t& camera,
                           const position_t& center,
                           const direction_t& up_axis,
                           meters_t half_w,
                           meters_t half_h,
                           DisplayColor color,
                           proportion_t alpha) {
        const displacement_t to_cam =
          quantity_cast<isq::displacement> (camera - center);
        const meters_t dist = to_cam.magnitude ();
        if (dist < 0.01f * u::m || alpha <= 0.002f * proportion[one])
          return;
        const Vec3 view =
          displacement_value (to_cam) * (1.0f / meters_value (dist));
        const Vec3 u_raw = direction_value (up_axis);
        Vec3 right = cross (u_raw, view);
        if (length2 (right) < 1e-5f)
          right = cross (Vec3 (1, 0, 0), view);
        if (length2 (right) < 1e-5f)
          right = Vec3 (0, 0, 1);
        else
          right = normalized (right);
        const Vec3 up = normalized (cross (view, right));
        const Vec3 r_vec = right * meters_value (half_w);
        const Vec3 u_vec = up * meters_value (half_h);
        const Vec3 c = position_value (center);
        dl.color (color, alpha);
        dl.uv (0.0f, 0.0f);
        dl.vertex (c - r_vec - u_vec);
        dl.uv (1.0f, 0.0f);
        dl.vertex (c + r_vec - u_vec);
        dl.uv (1.0f, 1.0f);
        dl.vertex (c + r_vec + u_vec);
        dl.uv (0.0f, 1.0f);
        dl.vertex (c - r_vec + u_vec);
      }

      bool dry_forest_spot (const WorldGround& ground, const position_t& at) {
        const plan_position_t p = plan (at);
        if (ground.water_depth (p) > terrain::ElevationChange {})
          return false;
        if (ground.snow_cover (p) > 0.35f * proportion[one])
          return false;
        return true;
      }

      std::uint32_t tree_seed_for (const position_t& root) {
        const Vec3& p = position_value (root);
        const auto ix = static_cast<std::uint32_t> (std::lround (p[0] * 10.0f));
        const auto iz = static_cast<std::uint32_t> (std::lround (p[2] * 10.0f));
        return mix_hash (ix * 73856093u ^ iz * 19349663u ^ 0xf12ef12eu);
      }

      int day_number_of (clock_time_t day_hours) noexcept {
        const double days =
          std::floor (hours_since_midnight (day_hours) / 24.0);
        return std::isfinite (days) && days > 0.0 ? static_cast<int> (days) : 0;
      }

      meters_t max_ring_reach (const plan_extent_t& period) noexcept {
        const meters_t span = std::min (x_of (period), z_of (period));
        return std::max (40.0f * u::m, span * 0.44f);
      }
    }
  }

  direction_t WildfireSystem::wind_direction (seconds_t time) const {
    const radians_t angle =
      (0.42f + 0.18f * std::sin (seconds_value (time) * 0.09f) +
       0.08f * std::sin (seconds_value (time) * 0.27f)) *
      u::rad;
    return unit_direction (Vec3 (libm::cos (angle), 0.0f, libm::sin (angle)));
  }

  bool WildfireSystem::already_tracked (const position_t& root,
                                        const plan_extent_t& period) const {
    constexpr square_meters_t dup_r2 = (2.2f * u::m) * (2.2f * u::m);
    const plan_position_t p = plan (root);
    for (const BurningTree& t : m_trees) {
      const plan_displacement_t d =
        terrain::torus_offset (p, plan (t.root), period);
      if (dot (d, d) < dup_r2)
        return true;
    }
    return false;
  }

  std::size_t WildfireSystem::ignite_trunks_only (const WorldGround& ground,
                                                  const mov::TrunkField& trunks,
                                                  const position_t& near_at,
                                                  meters_t search_radius,
                                                  std::size_t count) {
    using namespace wildfire_parts;
    const plan_extent_t period = ground.period ();
    std::vector<mov::Trunk> candidates = trunks.gather (near_at, search_radius);
    std::erase_if (candidates, [&] (const mov::Trunk& trunk) {
      return trunk.height < 6.0f * u::m || trunk.radius > 0.85f * u::m ||
             !dry_forest_spot (ground, trunk.root);
    });
    const plan_position_t origin = plan (near_at);
    std::ranges::sort (
      candidates, [&] (const mov::Trunk& a, const mov::Trunk& b) {
        const plan_displacement_t da =
          terrain::torus_offset (plan (a.root), origin, period);
        const plan_displacement_t db =
          terrain::torus_offset (plan (b.root), origin, period);
        return dot (da, da) < dot (db, db);
      });

    std::size_t ignited = 0;
    for (const mov::Trunk& trunk : candidates) {
      if (ignited >= count || m_trees.size () >= max_trees)
        break;
      if (already_tracked (trunk.root, period))
        continue;
      const std::uint32_t seed = tree_seed_for (trunk.root);
      const proportion_t initial =
        0.68f * proportion[one] + 0.28f * hash_share (seed, 1u);
      m_trees.push_back ({
        .root = trunk.root,
        .axis = trunk.axis,
        .height = trunk.height,
        .clear = std::clamp (trunk.clear, 1.8f * u::m, trunk.height * 0.55f),
        .radius = std::clamp (trunk.radius, 0.16f * u::m, 0.55f * u::m),
        .intensity = initial,
        .fuel = 1.0f * proportion[one],
        .wetness = 0.0f * proportion[one],
        .steam = 0.0f * proportion[one],
        .char_mark = 0.35f * proportion[one] + 0.35f * initial,
        .seed = seed,
      });
      ++ignited;
    }
    return ignited;
  }

  std::size_t WildfireSystem::ignite_near (const WorldGround& ground,
                                           const mov::TrunkField& trunks,
                                           const position_t& near_at,
                                           meters_t search_radius,
                                           std::size_t count) {
    using namespace wildfire_parts;
    const plan_extent_t period = ground.period ();
    std::size_t ignited =
      ignite_trunks_only (ground, trunks, near_at, search_radius, count);

    if (ignited == 0 && m_trees.size () < max_trees) {
      const std::size_t spots = std::min (count, max_trees - m_trees.size ());
      for (std::size_t i = 0; i < spots; ++i) {
        const radians_t a =
          (PI2 * static_cast<float> (i) / std::max<std::size_t> (1, spots)) *
          u::rad;
        const meters_t r = (i == 0 ? 0.0f : 4.2f) * u::m;
        const plan_position_t p =
          plan (near_at) +
          plan_displacement (r * libm::cos (a), r * libm::sin (a));
        const position_t root = terrain::at_elevation (p, ground.elevation (p));
        if (!dry_forest_spot (ground, root) || already_tracked (root, period))
          continue;
        const std::uint32_t seed = tree_seed_for (root);
        m_trees.push_back ({
          .root = root,
          .axis = world_up,
          .height = 11.0f * u::m,
          .clear = 2.6f * u::m,
          .radius = 0.24f * u::m,
          .intensity = 0.82f * proportion[one],
          .fuel = 1.0f * proportion[one],
          .char_mark = 0.55f * proportion[one],
          .seed = seed,
        });
        ++ignited;
      }
    }
    return ignited;
  }

  void WildfireSystem::prune_extinguished (std::size_t slots_needed) {
    if (m_trees.size () + slots_needed <= max_trees)
      return;
    std::size_t to_free = (m_trees.size () + slots_needed) - max_trees;
    std::erase_if (m_trees, [&to_free] (const BurningTree& t) {
      if (to_free == 0)
        return false;
      if (t.intensity <= 0.02f * proportion[one] &&
          t.steam <= 0.02f * proportion[one]) {
        --to_free;
        return true;
      }
      return false;
    });
  }

  bool WildfireSystem::seed_ring_outbreak (const WorldGround& ground,
                                           const mov::TrunkField& trunks,
                                           const position_t& center,
                                           meters_t min_dist,
                                           meters_t max_dist,
                                           meters_t min_separation,
                                           std::size_t target_trees,
                                           std::size_t min_trees,
                                           std::uint32_t seed_salt,
                                           meters_t* out_dist,
                                           std::size_t* out_ignited) {
    using namespace wildfire_parts;
    const plan_extent_t period = ground.period ();
    const meters_t cap = max_ring_reach (period);
    const meters_t hi = std::min (max_dist, cap);
    const meters_t lo = std::min (min_dist, hi * 0.72f);
    const meters_t sep = std::min (min_separation, cap * 0.45f);
    const std::vector<WildfireCluster> existing = active_clusters (period);
    const auto far_enough = [&] (const position_t& p, meters_t required) {
      for (const WildfireCluster& c : existing) {
        const plan_displacement_t d =
          terrain::torus_offset (plan (p), plan (c.center), period);
        if (length (d) < required)
          return false;
      }
      return true;
    };

    const meters_t search_r = std::min (36.0f * u::m, cap * 0.35f);
    const meters_t wide_lo = std::min (140.0f * u::m, cap * 0.20f);
    for (int pass = 0; pass < 3; ++pass) {
      const meters_t band_lo = pass < 2 ? lo : wide_lo;
      const meters_t band_hi = pass < 2 ? hi : cap;
      const meters_t req_sep =
        pass == 0 ? sep
                  : (pass == 1 ? sep * 0.45f : std::min (95.0f * u::m, sep));
      const int probes = pass < 2 ? 24 : 48;
      for (int k = 0; k < probes; ++k) {
        const std::uint32_t lane =
          seed_salt * 97u + static_cast<std::uint32_t> (pass * 67 + k);
        const radians_t a =
          (PI2 *
           (static_cast<float> (k) +
            hash_share (m_world_seed, lane).numerical_value_in (one)) /
           static_cast<float> (probes)) *
          u::rad;
        const meters_t dist =
          band_lo +
          (band_hi - band_lo) *
            hash_share (m_world_seed, lane + 503u).numerical_value_in (one);
        const plan_position_t p =
          plan (center) +
          plan_displacement (dist * libm::cos (a), dist * libm::sin (a));
        const position_t probe =
          terrain::at_elevation (p, ground.elevation (p));
        if (!dry_forest_spot (ground, probe) || !far_enough (probe, req_sep))
          continue;
        const std::size_t before = m_trees.size ();
        const std::size_t got =
          ignite_trunks_only (ground, trunks, probe, search_r, target_trees);
        if (got >= min_trees) {
          if (out_dist)
            *out_dist = dist;
          if (out_ignited)
            *out_ignited = got;
          return true;
        }
        // Roll back sparse 1-2 tree probes on the first pass so we prefer real
        // dense stands; accept them on later passes.
        if (pass == 0 && got > 0)
          m_trees.resize (before);
        else if (got > 0) {
          if (out_dist)
            *out_dist = dist;
          if (out_ignited)
            *out_ignited = got;
          return true;
        }
      }
    }
    return false;
  }

  void WildfireSystem::seed_outbreaks (const WorldGround& ground,
                                       const mov::TrunkField& trunks,
                                       const position_t& spawn,
                                       std::uint32_t world_seed,
                                       clock_time_t day_hours) {
    using namespace wildfire_parts;
    clear ();
    m_anchor = spawn;
    m_world_seed = world_seed;
    m_current_day = day_number_of (day_hours);
    m_days_elapsed = 0;
    m_daily_outbreaks = true;

    struct RingSpec {
      meters_t min_dist;
      meters_t max_dist;
      meters_t min_sep;
      std::size_t target_trees;
      std::size_t min_trees;
      const char* label;
    };
    const RingSpec rings[initial_outbreaks] = {
      { 145.0f * u::m, 260.0f * u::m, 160.0f * u::m, 5, 3, "near trailhead" },
      { 250.0f * u::m, 440.0f * u::m, 200.0f * u::m, 5, 3, "nearby ridge" },
      { 500.0f * u::m, 860.0f * u::m, 280.0f * u::m, 6, 3, "mid-valley" },
      { 720.0f * u::m, 1200.0f * u::m, 340.0f * u::m, 6, 3, "valley" },
      { 1150.0f * u::m, 1850.0f * u::m, 420.0f * u::m, 6, 3, "backcountry" },
      { 1650.0f * u::m, 2550.0f * u::m, 500.0f * u::m, 6, 3, "far woods" },
    };

    std::size_t seeded = 0;
    for (std::size_t r = 0; r < initial_outbreaks; ++r) {
      meters_t dist = 0.0f * u::m;
      std::size_t got = 0;
      if (seed_ring_outbreak (ground,
                              trunks,
                              spawn,
                              rings[r].min_dist,
                              rings[r].max_dist,
                              rings[r].min_sep,
                              rings[r].target_trees,
                              rings[r].min_trees,
                              10u + static_cast<std::uint32_t> (r),
                              &dist,
                              &got)) {
        ++seeded;
        std::cerr << "moppe: wildfire: " << rings[r].label << " fire "
                  << std::lround (meters_value (dist)) << " m from trailhead ("
                  << got << " trees)\n";
      }
    }
    if (seeded > 0)
      std::cerr << "moppe: wildfire: day 0 — " << seeded
                << " forest fires burning (" << active_count () << " trees)\n";
  }

  std::size_t WildfireSystem::advance_day (clock_time_t day_hours,
                                           const WorldGround& ground,
                                           const mov::TrunkField& trunks,
                                           const position_t& focus) {
    using namespace wildfire_parts;
    if (!m_daily_outbreaks)
      return 0;
    const int target_day = day_number_of (day_hours);
    if (target_day <= m_current_day)
      return 0;

    std::size_t total_new = 0;
    for (int guard = 0; m_current_day < target_day && guard < 14; ++guard) {
      ++m_current_day;
      ++m_days_elapsed;
      const std::size_t planned = daily_outbreak_count (m_days_elapsed);
      const std::size_t trees_per_fire =
        5u + std::min<std::size_t> (
               4u, static_cast<std::size_t> (m_days_elapsed / 2));
      prune_extinguished (planned * trees_per_fire);

      std::size_t started_today = 0;
      for (std::size_t k = 0; k < planned; ++k) {
        if (m_trees.size () >= max_trees)
          break;
        // First outbreak each day lights up within sight of the player; later
        // ones fan across the valley and backcountry.
        const bool near_player = (k == 0);
        const position_t origin = near_player ? focus : m_anchor;
        const meters_t lo =
          near_player ? 180.0f * u::m
                      : (260.0f + 220.0f * static_cast<float> (k % 5)) * u::m;
        const meters_t hi =
          near_player ? 620.0f * u::m
                      : (680.0f + 460.0f * static_cast<float> (k % 5)) * u::m;
        const meters_t sep = near_player ? 150.0f * u::m : 220.0f * u::m;
        const std::uint32_t salt =
          1000u + static_cast<std::uint32_t> (m_days_elapsed * 37) +
          static_cast<std::uint32_t> (k);
        if (seed_ring_outbreak (
              ground, trunks, origin, lo, hi, sep, trees_per_fire, 2, salt)) {
          ++started_today;
        }
      }
      total_new += started_today;
      if (started_today > 0) {
        const std::size_t clusters = active_clusters (ground.period ()).size ();
        std::cerr << "moppe: wildfire: day " << m_days_elapsed << " — "
                  << started_today
                  << (started_today == 1 ? " new forest fire broke out ("
                                         : " new forest fires broke out (")
                  << clusters << " active fires, " << active_count ()
                  << " burning trees)\n";
      }
    }
    m_current_day = target_day;
    m_daily_outbreak_notice += total_new;
    return total_new;
  }

  void WildfireSystem::step (seconds_t dt,
                             seconds_t time,
                             const WorldGround& ground,
                             const mov::TrunkField& trunks) {
    using namespace wildfire_parts;
    if (m_trees.empty () || !std::isfinite (seconds_value (dt)) ||
        dt <= 0.0f * u::s)
      return;
    const std::size_t active_before = active_count ();
    const plan_extent_t period = ground.period ();
    const scale_factor_t dt_s = seconds_value (dt) * scale_factor[one];

    for (BurningTree& tree : m_trees) {
      const proportion_t inten = tree.intensity;
      const proportion_t wet = tree.wetness;
      const proportion_t fuel = tree.fuel;

      if (inten > 0.005f * proportion[one]) {
        if (wet > 0.22f * proportion[one]) {
          const proportion_t cool =
            (0.35f + 1.45f * wet.numerical_value_in (one)) *
            dt_s.numerical_value_in (one) * proportion[one];
          tree.intensity = clamp_share (inten - cool);
          const proportion_t steam_add =
            std::min (0.9f,
                      inten.numerical_value_in (one) *
                        wet.numerical_value_in (one) * 2.4f *
                        dt_s.numerical_value_in (one)) *
            proportion[one];
          tree.steam = clamp_share (tree.steam + steam_add);
        } else if (fuel > 0.03f * proportion[one]) {
          const proportion_t target = clamp_share (
            std::min (1.0f, fuel.numerical_value_in (one) * 1.15f) *
            (1.0f - 1.4f * wet.numerical_value_in (one)) * proportion[one]);
          const scale_factor_t rate =
            (inten < target ? 0.14f : 0.08f) * scale_factor[one];
          tree.intensity = clamp_share (
            inten + (target - inten) * rate.numerical_value_in (one) *
                      dt_s.numerical_value_in (one));
          tree.fuel = clamp_share (fuel - 0.0014f * inten *
                                            dt_s.numerical_value_in (one));
        } else {
          tree.intensity = clamp_share (
            inten - 0.12f * dt_s.numerical_value_in (one) * proportion[one]);
        }
        tree.char_mark = clamp_share (std::max (
          tree.char_mark, 0.30f * proportion[one] + 0.70f * tree.intensity));
        if (tree.intensity <= 0.02f * proportion[one]) {
          tree.intensity = 0.0f * proportion[one];
          ++m_extinguished_total;
        }
      }

      const proportion_t evap =
        (0.015f + 0.08f * inten.numerical_value_in (one)) *
        dt_s.numerical_value_in (one) * proportion[one];
      tree.wetness = clamp_share (wet - evap);
      tree.steam = clamp_share (
        tree.steam - 0.22f * dt_s.numerical_value_in (one) * proportion[one]);
    }

    m_spread_clock += dt;
    if (m_spread_clock >= 3.5f * u::s && m_trees.size () < max_trees) {
      m_spread_clock = 0.0f * u::s;
      const direction_t wind = wind_direction (time);
      const Vec3& wv = direction_value (wind);
      const std::size_t current_n = m_trees.size ();
      const std::size_t checks = std::min<std::size_t> (current_n, 20u);
      std::size_t spread_added = 0;
      for (std::size_t step = 0;
           step < checks && spread_added < 4u && m_trees.size () < max_trees;
           ++step) {
        const std::size_t idx = (m_spread_cursor + step) % current_n;
        const BurningTree& src = m_trees[idx];
        if (src.intensity < 0.55f * proportion[one] ||
            src.wetness > 0.15f * proportion[one])
          continue;
        const std::vector<mov::Trunk> near =
          trunks.gather (src.root, 15.0f * u::m);
        for (const mov::Trunk& cand : near) {
          if (cand.height < 6.0f * u::m || cand.radius > 0.85f * u::m)
            continue;
          if (!dry_forest_spot (ground, cand.root) ||
              already_tracked (cand.root, period))
            continue;
          const plan_displacement_t offset =
            terrain::torus_offset (plan (src.root), plan (cand.root), period);
          const meters_t dist = length (offset);
          if (dist < 2.2f * u::m || dist > 15.0f * u::m)
            continue;
          const Vec2 ov = plan_value (offset);
          const scale_factor_t downwind =
            ((ov.x () * wv[0] + ov.z () * wv[2]) / meters_value (dist)) *
            scale_factor[one];
          const meters_t reach =
            (downwind > 0.0f * scale_factor[one] ? 14.5f : 8.5f) * u::m *
            src.intensity.numerical_value_in (one);
          if (dist > reach)
            continue;
          const std::uint32_t seed = tree_seed_for (cand.root);
          m_trees.push_back ({
            .root = cand.root,
            .axis = cand.axis,
            .height = cand.height,
            .clear = std::clamp (cand.clear, 1.8f * u::m, cand.height * 0.55f),
            .radius = std::clamp (cand.radius, 0.16f * u::m, 0.55f * u::m),
            .intensity = 0.14f * proportion[one],
            .fuel = 1.0f * proportion[one],
            .wetness = 0.0f * proportion[one],
            .steam = 0.0f * proportion[one],
            .char_mark = 0.18f * proportion[one],
            .seed = seed,
          });
          ++spread_added;
          break;
        }
      }
      if (current_n > 0)
        m_spread_cursor = (m_spread_cursor + checks) % current_n;
    }

    if (active_before > 0 && active_count () == 0)
      m_just_extinguished = true;
  }

  proportion_t WildfireSystem::douse (const position_t& impact,
                                      meters_t radius,
                                      proportion_t amount,
                                      const plan_extent_t& period) {
    using namespace wildfire_parts;
    proportion_t peak_steam = 0.0f * proportion[one];
    if (!std::isfinite (meters_value (radius)) || radius <= 0.0f * u::m ||
        !std::isfinite (amount.numerical_value_in (one)) ||
        amount <= 0.0f * proportion[one] ||
        !std::isfinite (position_value (impact)[0]) ||
        !std::isfinite (position_value (impact)[1]) ||
        !std::isfinite (position_value (impact)[2]))
      return peak_steam;
    const plan_position_t imp_plan = plan (impact);
    const meters_t imp_y = position_value (impact)[1] * u::m;
    for (BurningTree& tree : m_trees) {
      const plan_displacement_t d =
        terrain::torus_offset (imp_plan, plan (tree.root), period);
      const meters_t horiz = length (d);
      if (horiz > radius)
        continue;
      const meters_t base_y =
        static_cast<float> (position_value (tree.root)[1]) * u::m;
      const meters_t top_y = base_y + tree.height + 2.0f * u::m;
      if (imp_y < base_y - 2.0f * u::m || imp_y > top_y + radius)
        continue;
      const proportion_t falloff =
        (1.0f - (horiz / radius).numerical_value_in (one) * 0.65f) *
        proportion[one];
      const proportion_t wet_add =
        (amount.numerical_value_in (one) * falloff.numerical_value_in (one)) *
        proportion[one];
      const proportion_t was_hot = tree.intensity;
      tree.wetness = clamp_share (tree.wetness + wet_add);
      if (was_hot > 0.02f * proportion[one]) {
        tree.intensity = clamp_share (was_hot - 1.15f * wet_add);
        const proportion_t burst = clamp_share (
          was_hot * (0.55f + 1.6f * wet_add.numerical_value_in (one)));
        tree.steam = std::max (tree.steam, burst);
        peak_steam = std::max (peak_steam, burst);
        if (tree.intensity <= 0.02f * proportion[one]) {
          tree.intensity = 0.0f * proportion[one];
          ++m_extinguished_total;
        }
      }
    }
    return peak_steam;
  }

  std::size_t WildfireSystem::active_count () const noexcept {
    std::size_t count = 0;
    for (const BurningTree& tree : m_trees)
      if (tree.intensity > 0.02f * proportion[one])
        ++count;
    return count;
  }

  std::vector<WildfireCluster>
  WildfireSystem::active_clusters (const plan_extent_t& period) const {
    std::vector<WildfireCluster> clusters;
    constexpr meters_t merge_radius = 90.0f * u::m;
    constexpr square_meters_t merge_r2 = merge_radius * merge_radius;
    for (const BurningTree& tree : m_trees) {
      if (tree.intensity <= 0.02f * proportion[one])
        continue;
      bool merged = false;
      for (WildfireCluster& c : clusters) {
        const plan_displacement_t d =
          terrain::torus_offset (plan (tree.root), plan (c.center), period);
        if (dot (d, d) < merge_r2) {
          const scale_factor_t n =
            static_cast<float> (c.burning_trees) * scale_factor[one];
          const position_t near =
            terrain::nearest_image (tree.root, c.center, period);
          c.center =
            position ((position_value (c.center) * n.numerical_value_in (one) +
                       position_value (near)) *
                      (1.0f / (n.numerical_value_in (one) + 1.0f)));
          c.peak_intensity = std::max (c.peak_intensity, tree.intensity);
          ++c.burning_trees;
          merged = true;
          break;
        }
      }
      if (!merged) {
        clusters.push_back ({
          .anchor_seed = tree.seed,
          .center = tree.root,
          .peak_intensity = tree.intensity,
          .burning_trees = 1,
        });
      }
    }
    return clusters;
  }

  std::vector<WildfireTreeSnapshot> WildfireSystem::snapshot () const {
    std::vector<WildfireTreeSnapshot> out;
    out.reserve (m_trees.size ());
    for (const BurningTree& tree : m_trees) {
      const bool extinguished = tree.intensity <= 0.02f * proportion[one];
      out.push_back (WildfireTreeSnapshot {
        .root = tree.root,
        .height = tree.height,
        .intensity = extinguished ? 0.0f * proportion[one] : tree.intensity,
        .fuel = tree.fuel,
        .wetness = tree.wetness,
        .char_mark = tree.char_mark,
        .extinguished = extinguished,
      });
    }
    return out;
  }

  void
  WildfireSystem::merge_remote (std::span<const WildfireTreeSnapshot> remote,
                                const plan_extent_t& period,
                                const mov::TrunkField* trunks) {
    using namespace wildfire_parts;
    if (remote.empty ())
      return;
    const std::size_t active_before = active_count ();
    constexpr square_meters_t match_r2 = (2.2f * u::m) * (2.2f * u::m);

    for (const WildfireTreeSnapshot& incoming : remote) {
      if (!std::isfinite (position_value (incoming.root)[0]) ||
          !std::isfinite (position_value (incoming.root)[1]) ||
          !std::isfinite (position_value (incoming.root)[2]))
        continue;
      const plan_position_t inc_plan = plan (incoming.root);
      BurningTree* match = nullptr;
      for (BurningTree& local : m_trees) {
        const plan_displacement_t d =
          terrain::torus_offset (inc_plan, plan (local.root), period);
        if (dot (d, d) < match_r2) {
          match = &local;
          break;
        }
      }

      const bool remote_ext =
        incoming.extinguished || incoming.intensity <= 0.02f * proportion[one];
      const proportion_t remote_fuel = clamp_share (incoming.fuel);
      const proportion_t remote_wet = clamp_share (incoming.wetness);
      const proportion_t remote_char = clamp_share (incoming.char_mark);
      const proportion_t remote_inten =
        remote_ext ? 0.0f * proportion[one] : clamp_share (incoming.intensity);

      if (match) {
        const bool local_ext = match->intensity <= 0.02f * proportion[one];
        const proportion_t prev_wet = match->wetness;
        match->fuel = clamp_share (std::min (match->fuel, remote_fuel));
        match->wetness = clamp_share (std::max (match->wetness, remote_wet));
        match->char_mark =
          clamp_share (std::max (match->char_mark, remote_char));
        if (local_ext || remote_ext) {
          if (!local_ext) {
            match->intensity = 0.0f * proportion[one];
            if (remote_wet > 0.10f * proportion[one]) {
              match->steam = std::max (
                match->steam,
                clamp_share (0.55f * proportion[one] + 0.45f * remote_wet));
            }
            ++m_extinguished_total;
          } else {
            match->intensity = 0.0f * proportion[one];
          }
        } else {
          match->intensity =
            clamp_share (std::min (match->intensity, remote_inten));
          if (remote_wet > prev_wet + 0.08f * proportion[one]) {
            const proportion_t burst = clamp_share (
              match->intensity * remote_wet.numerical_value_in (one));
            match->steam = std::max (match->steam, burst);
          }
        }
        continue;
      }

      if (m_trees.size () >= max_trees)
        continue;

      position_t root = incoming.root;
      direction_t axis = world_up;
      meters_t height =
        std::isfinite (meters_value (incoming.height))
          ? std::clamp (incoming.height, 4.0f * u::m, 40.0f * u::m)
          : 11.0f * u::m;
      meters_t clear = std::clamp (height * 0.25f, 1.8f * u::m, height * 0.55f);
      meters_t radius = 0.22f * u::m;

      if (trunks) {
        const std::vector<mov::Trunk> near =
          trunks->gather (incoming.root, 2.2f * u::m);
        square_meters_t best_d2 = match_r2;
        for (const mov::Trunk& cand : near) {
          const plan_displacement_t d =
            terrain::torus_offset (inc_plan, plan (cand.root), period);
          const square_meters_t d2 = dot (d, d);
          if (d2 < best_d2) {
            best_d2 = d2;
            root = cand.root;
            axis = cand.axis;
            height = cand.height;
            clear = std::clamp (cand.clear, 1.8f * u::m, cand.height * 0.55f);
            radius = std::clamp (cand.radius, 0.16f * u::m, 0.55f * u::m);
          }
        }
      }

      m_trees.push_back (BurningTree {
        .root = root,
        .axis = axis,
        .height = height,
        .clear = clear,
        .radius = radius,
        .intensity = remote_inten,
        .fuel = remote_fuel,
        .wetness = remote_wet,
        .steam = 0.0f * proportion[one],
        .char_mark = remote_char,
        .seed = tree_seed_for (root),
      });
    }

    if (active_before > 0 && active_count () == 0)
      m_just_extinguished = true;
  }

  void WildfireSystem::light_scene (FrameView& frame,
                                    seconds_t time,
                                    const plan_extent_t& period) const {
    using namespace wildfire_parts;
    const position_t& cam = frame.camera.position;
    scale_factor_t best_score = 0.0f * scale_factor[one];
    position_t best_pos {};
    proportion_t best_power = 0.0f * proportion[one];
    for (const BurningTree& tree : m_trees) {
      if (tree.intensity < 0.05f * proportion[one])
        continue;
      const position_t at = terrain::nearest_image (tree.root, cam, period);
      const meters_t dist =
        quantity_cast<isq::displacement> (at - cam).magnitude ();
      if (dist > 110.0f * u::m)
        continue;
      const scale_factor_t score = (tree.intensity.numerical_value_in (one) /
                                    (12.0f + meters_value (dist))) *
                                   scale_factor[one];
      if (score > best_score) {
        best_score = score;
        best_pos =
          shift (at, along (tree.axis, 2.2f * u::m + 0.25f * tree.height));
        best_power = tree.intensity;
      }
    }
    if (best_score <= 0.0f * scale_factor[one])
      return;
    const scale_factor_t flicker =
      (0.86f + 0.10f * std::sin (seconds_value (time) * 11.3f) +
       0.06f * std::sin (seconds_value (time) * 23.7f)) *
      scale_factor[one];
    const meters_t reach = 46.0f * u::m * best_power.numerical_value_in (one) *
                           flicker.numerical_value_in (one);
    if (reach > frame.lighting.lamp_reach) {
      frame.lighting.lamp_position = best_pos;
      frame.lighting.lamp_color = DisplayColor (1.0f, 0.44f, 0.12f);
      frame.lighting.lamp_reach = reach;
    }
  }

  void
  WildfireSystem::draw_char_and_embers (render::DrawList& dl,
                                        const position_t& camera,
                                        seconds_t time,
                                        const plan_extent_t& period) const {
    using namespace wildfire_parts;
    if (m_trees.empty ())
      return;
    dl.state (render::DrawState ());
    dl.lit (true);
    dl.fogged (true);
    dl.begin (render::Prim::Triangles);

    for (const BurningTree& tree : m_trees) {
      if (tree.char_mark < 0.04f * proportion[one] &&
          tree.intensity < 0.04f * proportion[one])
        continue;
      const position_t base =
        terrain::nearest_image (tree.root, camera, period);
      if (quantity_cast<isq::displacement> (base - camera).magnitude () >
          240.0f * u::m)
        continue;

      // Irregular charred soot & ash ring around the trunk base.
      constexpr int rim = 12;
      const meters_t soot_r =
        (1.4f + 1.5f * tree.char_mark.numerical_value_in (one)) * u::m +
        tree.radius * 2.2f;
      const position_t center = shift (base, along (world_up, 0.045f * u::m));
      dl.normal (world_up);
      dl.color (DisplayColor (0.045f, 0.042f, 0.040f));
      for (int i = 0; i < rim; ++i) {
        const radians_t a0 = (PI2 * i / rim) * u::rad;
        const radians_t a1 = (PI2 * (i + 1) / rim) * u::rad;
        const meters_t r0 =
          soot_r *
          (0.68f +
           0.55f * hash_share (tree.seed, 100u + i).numerical_value_in (one));
        const meters_t r1 =
          soot_r *
          (0.68f + 0.55f * hash_share (tree.seed, 100u + ((i + 1) % rim))
                             .numerical_value_in (one));
        const displacement_t p0 =
          displacement (Vec3 (meters_value (r0) * libm::cos (a0),
                              0.0f,
                              meters_value (r0) * libm::sin (a0)));
        const displacement_t p1 =
          displacement (Vec3 (meters_value (r1) * libm::cos (a1),
                              0.0f,
                              meters_value (r1) * libm::sin (a1)));
        dl.vertex (center);
        dl.vertex (shift (center, p1));
        dl.vertex (shift (center, p0));
      }

      // Charred black bark collar wrapping the lower trunk.
      const meters_t char_h = std::min (
        tree.height * 0.55f,
        (2.2f + 5.0f * tree.char_mark.numerical_value_in (one)) * u::m);
      const meters_t r_trunk = tree.radius + 0.025f * u::m;
      const Vec3 ax = direction_value (tree.axis);
      Vec3 u_raw = cross (ax, Vec3 (1, 0, 0));
      if (length2 (u_raw) < 1e-4f)
        u_raw = cross (ax, Vec3 (0, 0, 1));
      const Vec3 tu = normalized (u_raw);
      const Vec3 tv = cross (ax, tu);
      constexpr int sides = 8;
      for (int s = 0; s < sides; ++s) {
        const radians_t a0 = (PI2 * s / sides) * u::rad;
        const radians_t a1 = (PI2 * (s + 1) / sides) * u::rad;
        const direction_t n0 =
          unit_direction (tu * libm::cos (a0) + tv * libm::sin (a0));
        const direction_t n1 =
          unit_direction (tu * libm::cos (a1) + tv * libm::sin (a1));
        const position_t b0 = shift (base, along (n0, r_trunk));
        const position_t b1 = shift (base, along (n1, r_trunk));
        const position_t t0 = shift (shift (base, along (tree.axis, char_h)),
                                     along (n0, r_trunk * 0.72f));
        const position_t t1 = shift (shift (base, along (tree.axis, char_h)),
                                     along (n1, r_trunk * 0.72f));
        dl.normal (n0);
        dl.vertex (b0);
        dl.vertex (t0);
        dl.normal (n1);
        dl.vertex (t1);
        dl.normal (n0);
        dl.vertex (b0);
        dl.normal (n1);
        dl.vertex (t1);
        dl.vertex (b1);
      }
    }
    dl.end ();

    // Unlit incandescent glowing coal beds.
    dl.lit (false);
    dl.begin (render::Prim::Triangles);
    for (const BurningTree& tree : m_trees) {
      if (tree.intensity < 0.04f * proportion[one])
        continue;
      const position_t base =
        terrain::nearest_image (tree.root, camera, period);
      if (quantity_cast<isq::displacement> (base - camera).magnitude () >
          240.0f * u::m)
        continue;
      const scale_factor_t pulse =
        (0.78f +
         0.22f * std::sin (seconds_value (time) * 6.4f +
                           hash_share (tree.seed, 2u).numerical_value_in (one) *
                             PI2)) *
        scale_factor[one];
      const proportion_t glow =
        clamp_share (tree.intensity * pulse.numerical_value_in (one));
      const position_t coal = shift (base, along (world_up, 0.065f * u::m));
      const meters_t coal_r =
        (0.75f + 1.05f * tree.intensity.numerical_value_in (one)) * u::m;
      dl.normal (world_up);
      const scale_factor_t g =
        glow.numerical_value_in (one) * scale_factor[one];
      dl.color (DisplayColor (
        std::min (1.0f, 1.15f * g.numerical_value_in (one)),
        0.28f * g.numerical_value_in (one) * g.numerical_value_in (one),
        0.03f * g.numerical_value_in (one) * g.numerical_value_in (one)));
      constexpr int rim = 10;
      for (int i = 0; i < rim; ++i) {
        const radians_t a0 = (PI2 * i / rim) * u::rad;
        const radians_t a1 = (PI2 * (i + 1) / rim) * u::rad;
        const meters_t r0 =
          coal_r *
          (0.65f +
           0.55f * hash_share (tree.seed, 200u + i).numerical_value_in (one));
        const meters_t r1 =
          coal_r *
          (0.65f + 0.55f * hash_share (tree.seed, 200u + ((i + 1) % rim))
                             .numerical_value_in (one));
        dl.vertex (coal);
        dl.vertex (
          shift (coal,
                 displacement (Vec3 (meters_value (r1) * libm::cos (a1),
                                     0.0f,
                                     meters_value (r1) * libm::sin (a1)))));
        dl.vertex (
          shift (coal,
                 displacement (Vec3 (meters_value (r0) * libm::cos (a0),
                                     0.0f,
                                     meters_value (r0) * libm::sin (a0)))));
      }
    }
    dl.end ();
    dl.lit (true);
  }

  void
  WildfireSystem::draw_flames_and_smoke (render::Renderer& renderer,
                                         const position_t& camera,
                                         proportion_t daylight,
                                         seconds_t time,
                                         const plan_extent_t& period) const {
    using namespace wildfire_parts;
    if (m_trees.empty ())
      return;
    const direction_t wind = wind_direction (time);
    const Vec3 wv = direction_value (wind);

    static constexpr int flame_texture_key = 0;
    const render::Texture* disc = soft_disc_texture (renderer);
    const render::Texture* flame_tex =
      renderer.cached_texture (&flame_texture_key, make_flame_texture);
    static render::DrawList smoke_dl;
    static render::DrawList flame_dl;
    smoke_dl.clear ();
    flame_dl.clear ();

    // --- Pass 1: Dense dark convective smoke plumes & white steam -----------
    render::DrawState alpha_state;
    alpha_state.blend = true;
    alpha_state.depth_write = false;
    alpha_state.cull = false;
    smoke_dl.state (alpha_state);
    smoke_dl.lit (false);
    smoke_dl.fogged (true);
    smoke_dl.set_texture (disc);
    smoke_dl.begin (render::Prim::Quads);

    const std::vector<WildfireCluster> clusters = active_clusters (period);
    for (std::size_t ci = 0; ci < clusters.size (); ++ci) {
      const WildfireCluster& c = clusters[ci];
      const position_t origin =
        terrain::nearest_image (c.center, camera, period);
      const meters_t dist =
        quantity_cast<isq::displacement> (origin - camera).magnitude ();
      if (dist > 3600.0f * u::m)
        continue;
      const proportion_t inten = c.peak_intensity;
      const scale_factor_t scale =
        std::min (1.65f, 0.78f + 0.14f * static_cast<float> (c.burning_trees)) *
        scale_factor[one];
      const int puffs = dist < 900.0f * u::m ? 28 : 16;
      for (int i = 0; i < puffs; ++i) {
        const proportion_t phase =
          wrap_phase ((seconds_value (time) * 0.036f +
                       (static_cast<float> (i) + 0.5f) / puffs) *
                      scale_factor[one]);
        const scale_factor_t ph =
          phase.numerical_value_in (one) * scale_factor[one];
        const meters_t rise = (5.0f + 145.0f * ph.numerical_value_in (one) *
                                        scale.numerical_value_in (one)) *
                              u::m;
        const meters_t curl_x =
          (1.8f + 9.5f * ph.numerical_value_in (one)) *
          std::sin (static_cast<float> (i) * 2.1f +
                    seconds_value (time) * 0.45f + ci * 1.7f) *
          u::m;
        const meters_t curl_z =
          (1.8f + 9.5f * ph.numerical_value_in (one)) *
          std::cos (static_cast<float> (i) * 1.7f +
                    seconds_value (time) * 0.38f + ci * 2.3f) *
          u::m;
        const meters_t drift =
          rise * (0.26f + 0.58f * ph.numerical_value_in (one));
        const position_t pos =
          shift (origin,
                 displacement (Vec3 (
                   wv[0] * meters_value (drift) + meters_value (curl_x),
                   meters_value (rise),
                   wv[2] * meters_value (drift) + meters_value (curl_z))));
        const meters_t radius =
          (3.6f + 23.0f * std::sqrt (ph.numerical_value_in (one))) *
          scale.numerical_value_in (one) * u::m;
        const proportion_t underglow = clamp_share (
          std::max (0.0f, 1.0f - ph.numerical_value_in (one) * 4.2f) * inten);
        const proportion_t shade = 0.06f * proportion[one] + 0.20f * daylight;
        const DisplayColor col (
          std::min (1.0f,
                    shade.numerical_value_in (one) * 1.05f +
                      0.62f * underglow.numerical_value_in (one)),
          std::min (1.0f,
                    shade.numerical_value_in (one) * 0.98f +
                      0.24f * underglow.numerical_value_in (one)),
          std::min (1.0f,
                    shade.numerical_value_in (one) * 0.95f +
                      0.05f * underglow.numerical_value_in (one)));
        const proportion_t fade_in = clamp_share (phase / 0.08f);
        const proportion_t fade_out = ((1.0f - ph.numerical_value_in (one)) *
                                       (1.0f - ph.numerical_value_in (one))) *
                                      proportion[one];
        const proportion_t alpha =
          clamp_share (0.74f * inten * fade_in.numerical_value_in (one) *
                       fade_out.numerical_value_in (one));
        emit_billboard (
          smoke_dl, camera, pos, world_up, radius, radius * 0.88f, col, alpha);
      }
    }

    for (const BurningTree& tree : m_trees) {
      if (tree.intensity < 0.03f * proportion[one] &&
          tree.steam < 0.03f * proportion[one])
        continue;
      const position_t base =
        terrain::nearest_image (tree.root, camera, period);
      if (quantity_cast<isq::displacement> (base - camera).magnitude () >
          440.0f * u::m)
        continue;

      if (tree.intensity > 0.05f * proportion[one]) {
        constexpr int canopy_puffs = 8;
        const proportion_t shade = 0.05f * proportion[one] + 0.16f * daylight;
        for (int i = 0; i < canopy_puffs; ++i) {
          const proportion_t phase = wrap_phase (
            (seconds_value (time) * 0.16f +
             hash_share (tree.seed, 300u + i).numerical_value_in (one)) *
            scale_factor[one]);
          const scale_factor_t ph =
            phase.numerical_value_in (one) * scale_factor[one];
          const meters_t rise =
            tree.height * (0.38f + 0.90f * ph.numerical_value_in (one)) +
            3.2f * u::m * ph.numerical_value_in (one);
          const meters_t drift =
            (0.8f + 7.2f * ph.numerical_value_in (one)) * u::m;
          const meters_t sw = 1.4f * u::m * ph.numerical_value_in (one) *
                              std::sin (seconds_value (time) * 1.5f +
                                        static_cast<float> (i) * 2.4f);
          const position_t pos =
            shift (base,
                   displacement (Vec3 (
                     wv[0] * meters_value (drift) + meters_value (sw),
                     meters_value (rise),
                     wv[2] * meters_value (drift) - meters_value (sw) * 0.7f)));
          const meters_t rad = (2.0f + 4.8f * ph.numerical_value_in (one)) *
                               tree.intensity.numerical_value_in (one) * u::m;
          const proportion_t underglow = clamp_share (
            std::max (0.0f, 1.0f - ph.numerical_value_in (one) * 2.4f) *
            tree.intensity);
          const DisplayColor col (
            std::min (1.0f,
                      shade.numerical_value_in (one) +
                        0.52f * underglow.numerical_value_in (one)),
            std::min (1.0f,
                      shade.numerical_value_in (one) * 0.96f +
                        0.19f * underglow.numerical_value_in (one)),
            std::min (1.0f,
                      shade.numerical_value_in (one) * 0.92f +
                        0.04f * underglow.numerical_value_in (one)));
          const proportion_t alpha =
            clamp_share (0.62f * tree.intensity *
                         std::sin (ph.numerical_value_in (one) * PI));
          emit_billboard (
            smoke_dl, camera, pos, world_up, rad, rad, col, alpha);
        }
      }

      if (tree.steam > 0.03f * proportion[one]) {
        constexpr int steam_puffs = 10;
        const proportion_t bright = 0.52f * proportion[one] + 0.44f * daylight;
        const DisplayColor steam_col (bright.numerical_value_in (one) * 0.96f,
                                      bright.numerical_value_in (one) * 0.98f,
                                      bright.numerical_value_in (one));
        for (int i = 0; i < steam_puffs; ++i) {
          const proportion_t phase = wrap_phase (
            (seconds_value (time) * 0.30f +
             hash_share (tree.seed, 400u + i).numerical_value_in (one)) *
            scale_factor[one]);
          const scale_factor_t ph =
            phase.numerical_value_in (one) * scale_factor[one];
          const radians_t ang =
            (hash_share (tree.seed, 420u + i).numerical_value_in (one) * PI2) *
            u::rad;
          const meters_t spread =
            (0.6f + 3.2f * ph.numerical_value_in (one)) * u::m;
          const meters_t rise =
            (0.9f + 12.5f * ph.numerical_value_in (one)) * u::m +
            tree.height * (0.38f * ph.numerical_value_in (one));
          const position_t pos = shift (
            base,
            displacement (Vec3 (meters_value (spread) * libm::cos (ang) +
                                  wv[0] * 3.8f * ph.numerical_value_in (one),
                                meters_value (rise),
                                meters_value (spread) * libm::sin (ang) +
                                  wv[2] * 3.8f * ph.numerical_value_in (one))));
          const meters_t rad =
            (1.3f + 4.0f * std::sqrt (ph.numerical_value_in (one))) * u::m;
          const proportion_t alpha = clamp_share (
            0.70f * tree.steam * std::sin (ph.numerical_value_in (one) * PI));
          emit_billboard (smoke_dl,
                          camera,
                          pos,
                          world_up,
                          rad,
                          rad * 0.92f,
                          steam_col,
                          alpha);
        }
      }
    }
    smoke_dl.end ();
    smoke_dl.set_texture (nullptr);
    smoke_dl.state (render::DrawState ());
    if (!smoke_dl.empty ())
      renderer.draw_list (smoke_dl, 0x3200);

    // --- Pass 2: Sharp organic flame tongues, heat glow, and sparks ---------
    render::DrawState glow_state;
    glow_state.blend = true;
    glow_state.additive = true;
    glow_state.depth_write = false;
    glow_state.cull = false;
    flame_dl.state (glow_state);
    flame_dl.lit (false);
    flame_dl.fogged (true);

    // Subtle soft atmospheric fire-glow halo + flying sparks using soft disc.
    flame_dl.set_texture (disc);
    flame_dl.begin (render::Prim::Quads);
    for (const BurningTree& tree : m_trees) {
      if (tree.intensity < 0.03f * proportion[one])
        continue;
      const position_t base =
        terrain::nearest_image (tree.root, camera, period);
      const meters_t dist =
        quantity_cast<isq::displacement> (base - camera).magnitude ();
      if (dist > 650.0f * u::m)
        continue;

      const scale_factor_t iv =
        tree.intensity.numerical_value_in (one) * scale_factor[one];
      emit_billboard (
        flame_dl,
        camera,
        shift (base,
               along (world_up,
                      1.5f * u::m +
                        tree.height * (0.28f * iv.numerical_value_in (one)))),
        world_up,
        (3.0f + 3.4f * iv.numerical_value_in (one)) * u::m,
        (3.2f + 4.4f * iv.numerical_value_in (one)) * u::m,
        DisplayColor (1.0f, 0.34f, 0.06f),
        0.095f * tree.intensity);

      // Abundant spiraling golden-orange embers & sparks rising in the draft.
      if (dist < 220.0f * u::m) {
        constexpr int embers = 20;
        for (int e = 0; e < embers; ++e) {
          const proportion_t life = wrap_phase (
            (seconds_value (time) *
               (0.32f +
                0.22f *
                  hash_share (tree.seed, 700u + e).numerical_value_in (one)) +
             hash_share (tree.seed, 740u + e).numerical_value_in (one)) *
            scale_factor[one]);
          const scale_factor_t lf =
            life.numerical_value_in (one) * scale_factor[one];
          const radians_t ang =
            (hash_share (tree.seed, 780u + e).numerical_value_in (one) * PI2 +
             lf.numerical_value_in (one) * 5.2f) *
            u::rad;
          const meters_t rad =
            (0.45f + 3.1f * lf.numerical_value_in (one)) * u::m;
          const meters_t rise =
            0.7f * u::m +
            (tree.height * 1.05f + 12.0f * u::m) * lf.numerical_value_in (one);
          const meters_t drift = 7.5f * u::m * lf.numerical_value_in (one) *
                                 lf.numerical_value_in (one);
          const position_t ep =
            shift (base,
                   displacement (Vec3 (meters_value (rad) * libm::cos (ang) +
                                         wv[0] * meters_value (drift),
                                       meters_value (rise),
                                       meters_value (rad) * libm::sin (ang) +
                                         wv[2] * meters_value (drift))));
          const scale_factor_t blink =
            (0.55f + 0.45f * std::sin (seconds_value (time) * 21.0f +
                                       static_cast<float> (e) * 3.7f)) *
            scale_factor[one];
          const meters_t er =
            (0.055f + 0.065f * (1.0f - lf.numerical_value_in (one))) * u::m;
          emit_billboard (flame_dl,
                          camera,
                          ep,
                          world_up,
                          er,
                          er * 1.5f,
                          DisplayColor (1.0f, 0.76f, 0.24f),
                          clamp_share (0.98f * blink.numerical_value_in (one) *
                                       (1.0f - lf.numerical_value_in (one)) *
                                       tree.intensity));
        }
      }
    }
    flame_dl.end ();

    // Multi-tiered crisp licking flame tongues using the flame-tongue texture!
    flame_dl.set_texture (flame_tex);
    flame_dl.begin (render::Prim::Quads);
    for (const BurningTree& tree : m_trees) {
      if (tree.intensity < 0.03f * proportion[one])
        continue;
      const position_t base =
        terrain::nearest_image (tree.root, camera, period);
      const meters_t dist =
        quantity_cast<isq::displacement> (base - camera).magnitude ();
      if (dist > 650.0f * u::m)
        continue;

      const scale_factor_t iv =
        tree.intensity.numerical_value_in (one) * scale_factor[one];
      const radians_t seed_ph =
        (hash_share (tree.seed, 5u).numerical_value_in (one) * PI2) * u::rad;
      const int tongues =
        dist < 160.0f * u::m ? 18 : (dist < 340.0f * u::m ? 9 : 4);
      for (int t = 0; t < tongues; ++t) {
        const proportion_t u0 = hash_share (tree.seed, 500u + t);
        const proportion_t u1 = hash_share (tree.seed, 540u + t);
        const proportion_t u2 = hash_share (tree.seed, 580u + t);
        const radians_t ang = (u0.numerical_value_in (one) * PI2) * u::rad;
        const bool crown =
          (t >= tongues / 2) && (tree.intensity > 0.25f * proportion[one]);
        const bool inner_core = (t % 3 == 0);
        const meters_t foot_r =
          (crown ? (0.25f + 1.55f * u1.numerical_value_in (one))
                 : (0.12f + 1.30f * u1.numerical_value_in (one))) *
          u::m;
        const meters_t foot_y =
          crown ? (tree.clear * 0.55f +
                   tree.height * (0.48f * u2.numerical_value_in (one) *
                                  iv.numerical_value_in (one)))
                : (0.08f + 1.65f * u2.numerical_value_in (one)) * u::m;
        const radians_t tongue_ph =
          seed_ph + (static_cast<float> (t) * 1.63f) * u::rad;
        const scale_factor_t lick =
          (0.74f + 0.26f *
                     std::sin (seconds_value (time) * (6.4f + 1.3f * (t % 4)) +
                               radians_value (tongue_ph)) *
                     std::sin (seconds_value (time) * 3.7f +
                               2.0f * radians_value (tongue_ph))) *
          scale_factor[one];
        const meters_t flame_h =
          (crown ? (2.6f * u::m + tree.height * 0.42f)
                 : (2.0f + 2.4f * iv.numerical_value_in (one)) * u::m) *
          iv.numerical_value_in (one) * lick.numerical_value_in (one);
        const meters_t flame_w = (inner_core ? 0.28f : 0.46f) * flame_h *
                                 (0.65f + 0.45f * u2.numerical_value_in (one));
        const meters_t swirl_x =
          0.42f * u::m *
          std::sin (seconds_value (time) * (5.6f + 1.1f * (t % 3)) +
                    radians_value (tongue_ph));
        const meters_t swirl_z =
          0.42f * u::m *
          std::cos (seconds_value (time) * (4.9f + 0.9f * (t % 3)) +
                    radians_value (tongue_ph));
        const meters_t wind_lean =
          (0.45f + 0.85f * iv.numerical_value_in (one)) * u::m;
        const position_t p = shift (
          base,
          displacement (Vec3 (
            meters_value (foot_r) * libm::cos (ang) +
              wv[0] * meters_value (wind_lean) + meters_value (swirl_x),
            meters_value (foot_y + flame_h * 0.48f),
            meters_value (foot_r) * libm::sin (ang) +
              wv[2] * meters_value (wind_lean) + meters_value (swirl_z))));
        const direction_t tilt = unit_direction (
          normalized (Vec3 (wv[0] * 0.42f + meters_value (swirl_x) * 0.35f,
                            1.0f,
                            wv[2] * 0.42f + meters_value (swirl_z) * 0.35f)));
        // Layer crimson outer tongues, orange mid licks, and pale yellow core.
        const DisplayColor col = inner_core ? DisplayColor (1.00f, 0.86f, 0.48f)
                                 : (t % 3 == 1)
                                   ? DisplayColor (1.00f, 0.46f, 0.09f)
                                   : DisplayColor (0.90f, 0.17f, 0.03f);
        const proportion_t alpha =
          clamp_share ((inner_core ? 0.72f : 0.56f) * tree.intensity);
        emit_billboard (flame_dl,
                        camera,
                        p,
                        tilt,
                        flame_w * 0.5f,
                        flame_h * 0.52f,
                        col,
                        alpha);
      }
    }

    flame_dl.end ();
    flame_dl.set_texture (nullptr);
    flame_dl.state (render::DrawState ());
    if (!flame_dl.empty ())
      renderer.draw_list (flame_dl, 0x3300);
  }
}
