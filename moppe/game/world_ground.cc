#include <moppe/game/hiking.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/shared/walker.hh>
#include <moppe/terrain/readings.hh>
#include <moppe/terrain/torus.hh>

#include <cmath>

namespace moppe::game {
  plan_extent_t WorldGround::period () const {
    const terrain::TerrainDomain& domain = surface ().domain ();
    return plan_extent (domain.period_x (), domain.period_z ());
  }

  terrain::SurfaceElevation
  WorldGround::elevation (const plan_position_t& at) const {
    if (const auto* fine = mov::attached_refinement (surface ())) {
      if (const auto refined = fine->sample_height (at))
        return *refined;
    }
    return spatial::sample<terrain::surface_elevation> (
      surface (), at_height (at, 0.0f * u::m));
  }

  position_t WorldGround::on_ground (plan_position_t at, meters_t lift) const {
    const meters_t y =
      mov::ground_under (surface (), at_height (at, 0.f * u::m));
    return at_height (at, y + lift);
  }

  terrain::SurfaceElevation
  WorldGround::still_water (const plan_position_t& at) const {
    return terrain::surface_elevation_point (still_water_at (
      world, surface (), generated.water_view (), at_height (at, 0.0f * u::m)));
  }

  terrain::SurfaceElevation WorldGround::freeze_line () const {
    const auto rise =
      winter ? .001f * u::m : .62f * std::max (1.f * u::m, land_relief);
    return terrain::surface_elevation_point (world.water_level + rise);
  }

  bool WorldGround::frozen_water (const plan_position_t& at) const {
    const terrain::SurfaceElevation ground = elevation (at);
    const terrain::SurfaceElevation level = still_water (at);
    if (level <= ground)
      return false;
    if (level < freeze_line ())
      return false;
    return generated.water_view ().holds_ice (at);
  }

  std::optional<position_t> WorldGround::skating_lake () const {
    const auto& grid = surface ().domain ();
    const auto step = std::max<std::size_t> (1, grid.width () / 768);
    const auto high = freeze_line () - 30.f * u::m;
    const auto& ground = spatial::get<terrain::surface_elevation> (surface ());
    // Probe the same sheet the mover stands on, including its shore
    // and current tests. Give room in every direction priority over depth.
    std::optional<position_t> lake;
    meters_t best {};
    const auto ice = [&] (const plan_position_t& p) {
      return mov::ice_height_at (surface (), at_height (p, meters_t {}));
    };
    for (std::size_t z = 0; z < grid.height (); z += step) {
      for (std::size_t x = 0; x < grid.width (); x += step) {
        if (!winter && ground[z * grid.width () + x] < high)
          continue;
        const auto p =
          plan_position (static_cast<float> (x) * grid.spacing_x (),
                         static_cast<float> (z) * grid.spacing_z ());
        const auto h = ice (p);
        if (!h ||
            *h - meters_t (elevation (p).delta_from_zero ()) < .45f * u::m)
          continue;
        const auto clear = [&] (meters_t radius) {
          for (int i = 0; i < 8; ++i) {
            const auto a = 0.7853981634f * i * u::rad;
            const auto offset = plan_unit_direction (Vec2 (
              std::cos (radians_value (a)), std::sin (radians_value (a))));
            const auto level = ice (p + along (offset, radius));
            if (!level || abs (*level - *h) > .05f * u::m)
              return false;
          }
          return true;
        };
        if (best > meters_t {} && !clear (best))
          continue;
        for (auto r = 12.f * u::m; r <= 300.f * u::m && clear (r);
             r += 12.f * u::m) {
          if (r > best) {
            best = r;
            lake = at_height (p, *h);
          }
        }
        if (best >= 300.f * u::m)
          return lake;
      }
    }
    return lake;
  }

  std::optional<WorldGround::SkiRun>
  WorldGround::ski_run (position_t snowfield) const {
    // The parking search has already found a substantial snowfield.
    // Score lines through it by useful length, fall and room to turn.
    // Keep the search local even on an 80 km map.
    constexpr meters_t step = 18.f * u::m;
    const auto powder = [&] (plan_position_t p) {
      return water_depth (p) <= terrain::ElevationChange {} &&
             snow_cover (p) > .42f * proportion[one];
    };
    std::optional<SkiRun> best;
    meters_t best_score {};
    for (int j = -14; j <= 14; ++j)
      for (int i = -14; i <= 14; ++i) {
        if (!i && !j)
          continue;
        const auto start = plan_position (x_of (snowfield) + (i * 68.f) * u::m,
                                          z_of (snowfield) + (j * 68.f) * u::m);
        if (!powder (start) || !open (start, 3.f * u::m, 1.65f * u::m))
          continue;
        const meters_t top (elevation (start).delta_from_zero ());
        for (int k = 0; k < 12; ++k) {
          const auto angle = k * (PI / 6.f) * u::rad;
          const auto x = libm::cos (angle), z = libm::sin (angle);
          const auto way = plan_unit_direction (Vec2 (x, z));
          const auto side =
            along (plan_unit_direction (Vec2 (z, -x)), 18.f * u::m);
          auto last = top;
          meters_t score {};
          for (int n = 1; n <= 23; ++n) {
            const auto at = start + along (way, n * step);
            if (!powder (at))
              break;
            const meters_t h (elevation (at).delta_from_zero ());
            const auto fall = last - h;
            if (fall < -1.3f * u::m || fall > 9.f * u::m ||
                (n <= 3 && fall < .5f * u::m))
              break;
            if (n <= 5 && !open (at, 2.f * u::m, 1.45f * u::m))
              break;
            last = h;
            const bool broad = powder (at + side) && powder (at - side);
            score += (broad ? 3.2f : 1.2f) * u::m +
                     std::min (5.f * u::m, fall) * (n < 7 ? 2.2f : 1.f);
            if (n >= 5 && score > best_score) {
              best_score = score;
              best = SkiRun { on_ground (start),
                              unit_direction (Vec3 (x, 0, z)),
                              n * step };
            }
          }
        }
      }
    return best;
  }

  proportion_t WorldGround::snow_cover (const plan_position_t& at) const {
    if (water_depth (at) > terrain::ElevationChange {})
      return frozen_water (at) ? 0.90f * proportion[one] : proportion_t {};
    constexpr proportion_t part = 1.0f * proportion[one];
    const position_t where = at_height (at, 0.0f * u::m);
    const meters_t height =
      quantity_cast<isq::length> (elevation (at).delta_from_zero ());
    const meters_t relief = std::max (1.0f * u::m, land_relief);
    const proportion_t rise =
      quantity_cast<proportion> ((height - world.water_level) / relief);
    const map::SurfaceNormal normal = map::ground_normal_at (surface (), where);
    const proportion_t lee = (-0.80f * normal.numerical_value_ref_in (one)[2] +
                              0.60f * normal.numerical_value_ref_in (one)[0]) *
                             part;
    const proportion_t shelter = quantity_cast<proportion> (
      generated.reading<map::deposition_cover> (where));
    const map::SnowSupport support =
      generated.reading<map::snow_support> (where);
    const proportion_t tread =
      band (0.80f * part,
            0.88f * part,
            quantity_cast<proportion> (
              generated.reading<map::trail_influence> (where)));
    // Use the same soft edge as the terrain so boots and skis stop
    // throwing powder when they reach the bare patch.
    auto cover = 1.f - tread.numerical_value_in (one);
    for (std::size_t i = 0; i < snow_melt.count; ++i) {
      const auto& patch = snow_melt.patches[i];
      const auto d =
        length (terrain::torus_offset (at, patch.center, period ()));
      cover = std::min (
        cover,
        band (.72f * patch.radius, patch.radius, d).numerical_value_in (one));
    }
    if (winter)
      return band (.55f * part,
                   .83f * part,
                   normal.numerical_value_ref_in (one)[1] * part) *
             cover;
    return band (
             0.63f * part, 0.79f * part, rise + 0.06f * lee + 0.13f * shelter) *
           band (0.55f * part, 0.78f * part, support).numerical_value_in (one) *
           cover;
  }

  AvatarCustomization Hiking::kit (AvatarCustomization look) {
    look.kind = AvatarKind::Hiker;
    look.preset = preset;
    look.hairstyle = HairStyle::Cap;
    look.cap = 4; // Terracotta
    look.jacket = static_cast<std::size_t> (Outfit::pine_jacket);
    look.trousers = 3; // Sand khaki
    look.pack = 0;     // Olive canvas and a rolled orange blanket
    look.neckerchief = Neckerchief::Honey;
    look.cloak = Cloak::Rust;
    return look;
  }

  void Hiking::step (const WorldGround& ground,
                     position_t feet,
                     velocity_t velocity,
                     seconds_t dt) {
    const auto here = plan (feet);
    const auto relief = std::max (ground.land_relief, 1.f * u::m);
    const auto rise = [&] (plan_position_t p) {
      return quantity_cast<isq::length> (
               ground.elevation (p).delta_from_zero ()) -
             ground.world.water_level;
    };
    // Stay dressed through bare patches, trails and small dips.
    if (m_high) {
      if (rise (here) < .48f * relief) {
        *this = {};
        return;
      }
    } else {
      const auto snowy = [&] (plan_position_t p) {
        return rise (p) >= .60f * relief &&
               ground.water_depth (p) <= terrain::ElevationChange {} &&
               ground.snow_cover (p) > .25f * proportion[one];
      };
      // Look along actual travel, even when backing up or strafing.
      const auto motion = plan (velocity_value (velocity));
      const auto speed = length (motion) * u::m / u::s;
      if (!snowy (here)) {
        if (speed < .1f * u::m / u::s || rise (here) < .48f * relief)
          return;
        const auto way = plan_unit_direction (motion / speed_value (speed));
        const auto ahead =
          std::clamp (speed * 1.6f * u::s, 4.f * u::m, 16.f * u::m);
        if (!snowy (here + along (way, ahead)) &&
            !snowy (here + along (way, ahead * .5f)))
          return;
      }
      m_high = true;
    }
    m_age = std::min (m_age + dt, 1.4f * u::s);
  }

  AvatarCustomization Hiking::worn (const AvatarCustomization& base) const {
    if (m_manual || m_age < .42f * u::s ||
        (!base.tailored () && base.preset == preset))
      return base;
    auto look = kit (base);
    // The jacket and pack land first. The cloak follows the shoulder lift.
    if (m_age < .72f * u::s)
      look.cloak = Cloak::None;
    return look;
  }

  proportion_t Hiking::strap_pull () const {
    if (m_manual)
      return {};
    return std::clamp (
             std::min (scalar_value (m_age / (.6f * u::s)),
                       scalar_value ((1.4f * u::s - m_age) / (.7f * u::s))),
             0.f,
             1.f) *
           proportion[one];
  }

  bool WorldGround::open (const plan_position_t& at,
                          meters_t room,
                          meters_t relief) const {
    const terrain::SurfaceElevation h = elevation (at);
    terrain::SurfaceElevation low = h, high = h;
    for (int i = 0; i < 12; ++i) {
      const radians_t b = 6.2831853f * i / 12.0f * u::rad;
      const plan_position_t p =
        at + along (plan_unit_direction (Vec2 (std::cos (radians_value (b)),
                                               std::sin (radians_value (b)))),
                    room);
      const terrain::SurfaceElevation g = elevation (p);
      if (still_water (p) > g - 0.6f * u::m)
        return false;
      low = std::min (low, g);
      high = std::max (high, g);
    }
    if (high - low > relief)
      return false;
    for (const mov::Trunk& trunk :
         trunks.gather (at_height (at, 0.0f * u::m), room + 2.0f * u::m)) {
      const plan_displacement_t apart = plan (trunk.root) - at;
      const meters_t clear = room + trunk.radius;
      if (length2 (plan_value (apart)) <
          meters_value (clear) * meters_value (clear))
        return false;
    }
    return true;
  }

  plan_position_t WorldGround::open_near (
    const plan_position_t& want,
    meters_t room,
    meters_t relief,
    meters_t search,
    const std::function<bool (plan_position_t)>& accept) const {
    for (meters_t r = 0.0f * u::m; r <= search; r += 1.5f * u::m) {
      // The ring's circumference in steps of a metre and a half.
      const int around =
        std::max (1,
                  static_cast<int> (
                    (6.2831853f * r / (1.5f * u::m)).numerical_value_in (one)));
      for (int k = 0; k < around; ++k) {
        const radians_t a = 6.2831853f * k / around * u::rad;
        const plan_position_t at =
          want +
          along (plan_unit_direction (Vec2 (std::cos (radians_value (a)),
                                            std::sin (radians_value (a)))),
                 r);
        if (open (at, room, relief) && (!accept || accept (at)))
          return at;
      }
    }
    return want;
  }

  bool WorldGround::on_road (const plan_position_t& at,
                             meters_t reach,
                             bool decks) const {
    const terrain::RoadSurface& roads = generated.road_surface ();
    const terrain::RoadSample road = roads.nearest (at);
    const terrain::RoadFormation& formation = roads.formation ();
    if (road.tunnel && !decks && road.to_end >= 12.0f * u::m)
      return false;
    return road.found && road.kind == terrain::Road::Kind::Road &&
           (decks || !road.bridge) &&
           abs (road.across) <
             formation.half_width + formation.shoulder + reach;
  }

  position_t WorldGround::trail_cell (terrain::CellIndex cell) const {
    if (cell == terrain::no_cell)
      return {};
    const terrain::TerrainDomain& grid = generated.trails ().domain;
    const std::size_t width = grid.width ();
    const plan_position_t at = plan_position (
      static_cast<float> (cell.value % width) * grid.spacing_x (),
      static_cast<float> (cell.value / width) * grid.spacing_z ());
    return terrain::at_elevation (at, elevation (at));
  }

  position_t WorldGround::trail_point (const plan_position_t& point) const {
    return terrain::at_elevation (point, elevation (point));
  }

  direction_t WorldGround::trail_heading () const {
    const auto& points = generated.trails ().alignment.points;
    if (points.size () < 2)
      return unit_direction (Vec3 (0, 0, 1));
    // Levelled, then normalized as a vector of the world.
    const plan_displacement_t level = points[1] - points[0];
    return unit_direction (length2 (plan_value (level)) > 1e-5f
                             ? normalized (Vec3 (meters_value (x_of (level)),
                                                 0.0f,
                                                 meters_value (z_of (level))))
                             : Vec3 (0, 0, 1));
  }

  position_t WorldGround::trail_spawn () const {
    const auto home = trail_cell (generated.trails ().plan.home_base);
    const auto spawn = plan (home - quantity_cast<isq::position_vector> (
                                      along (trail_heading (), 8.0f * u::m)));
    return terrain::at_elevation (spawn, elevation (spawn) + bike_spawn_height);
  }

  PlaceGround WorldGround::structure_ground () const {
    auto site = place_ground ();
    if (const auto* cache = mov::attached_refinement (surface ()))
      site.refinement = cache->snapshot ();
    site.ground = [g = *this, fine = site.refinement] (plan_position_t p) {
      const auto vertex = [&] (plan_position_t at) {
        if (fine)
          if (const auto h = fine->sample_height (at))
            return *h;
        return spatial::sample<terrain::surface_elevation> (
          g.surface (), at_height (at, 0.0f * u::m));
      };
      // The near mesh uses a quarter-source-cell lattice. Its vertices read
      // the refined heightfield, but the drawn triangle between three reads
      // can lie well below the bilinear field on a convex summit.
      const auto dx = g.surface ().domain ().spacing_x () / 4;
      const auto dz = g.surface ().domain ().spacing_z () / 4;
      const auto ix = std::floor ((x_of (p) / dx).numerical_value_in (one));
      const auto iz = std::floor ((z_of (p) / dz).numerical_value_in (one));
      const auto x = dx * ix, z = dz * iz;
      const auto fx = ((x_of (p) - x) / dx).numerical_value_in (one);
      const auto fz = ((z_of (p) - z) / dz).numerical_value_in (one);
      const auto h10 = vertex (plan_position (x + dx, z));
      const auto h01 = vertex (plan_position (x, z + dz));
      if (fx + fz <= 1.0f) {
        const auto h00 = vertex (plan_position (x, z));
        return h00 + (h10 - h00) * fx + (h01 - h00) * fz;
      }
      const auto h11 = vertex (plan_position (x + dx, z + dz));
      return h11 + (h10 - h11) * (1 - fz) + (h01 - h11) * (1 - fx);
    };
    return site;
  }

  PlaceGround WorldGround::place_ground () const {
    // PlaceGround is planned in bare metres; each reading crosses into it
    // here, from the typed queries. Each keeps a copy of this view, which
    // may not outlive it.
    const terrain::SurfaceElevation sea =
      terrain::surface_elevation_point (world.water_level);
    // Each reading keeps a copy of this view, which may not outlive it.
    const auto level = [g = *this] (const plan_position_t& at) {
      return g.still_water (at);
    };
    return {
      .ground = elevation_field (),
      .water = level,
      .sea =
        [level, sea] (const plan_position_t& at) {
          return level (at) <= sea + 0.05f * u::m;
        },
      .current =
        [g = *this] (const plan_position_t& at) {
          return g.generated.water_view ().sample<terrain::water_velocity> (
            at_height (at, 0.0f * u::m));
        },
      .forest =
        [g = *this] (const plan_position_t& at) {
          return g.generated.reading<map::forest_cover> (
            at_height (at, 0.0f * u::m));
        },
      .roads = &generated.road_surface (),
      .sea_level = sea,
      .period = period (),
      .opening =
        [g = *this] (plan_position_t at) {
          const auto p = at_height (at, {});
          const auto age = g.generated.reading<map::stand_recovery> (p);
          if (age > .9f * map::stand_recovery[one] ||
              g.generated.reading<map::burn_recency> (p) >
                map::BurnRecency {} ||
              g.generated.reading<map::grazing_pressure> (p) >
                map::GrazingPressure {})
            return proportion_t {};
          return (1.f - age.numerical_value_in (one)) * proportion[one];
        },
    };
  }
}
