#include <moppe/game/village_plan.hh>

#include <moppe/correct_math.hh>
#include <moppe/shared/place_ground.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <istream>
#include <stdexcept>
#include <string>

namespace moppe::game {
  namespace {
    constexpr int village_limit = 4096;

    [[noreturn]] void refuse (const std::string& why) {
      throw std::runtime_error ("village plan: " + why);
    }

    // The plan's words and numbers, checked as they are read.
    class Survey {
    public:
      Survey (std::istream& in, const PlaceGround& ground)
          : m_in (in), m_ground (ground) {}

      meters_t metres () {
        meters_t value {};
        if (!(m_in >> value.numerical_value_ref_in (u::m)) || !isfinite (value))
          refuse ("invalid measurement");
        return value;
      }

      int count (int least) {
        int n;
        if (!(m_in >> n) || n < least || n > village_limit)
          refuse ("invalid count");
        return n;
      }

      plan_position_t point () {
        const auto x = metres ();
        const auto z = metres ();
        if (x < meters_t {} || z < meters_t {} || x >= x_of (m_ground.period) ||
            z >= z_of (m_ground.period))
          refuse ("point outside the world");
        return plan_position (x, z);
      }

      plan_position_t dry_point () {
        const auto p = point ();
        if (m_ground.water (p) >= m_ground.ground (p))
          refuse ("water where the survey found dry ground");
        return p;
      }

      direction_t facing () {
        // Written as a step taken straight out of the front.
        const auto x = metres ();
        const auto z = metres ();
        if (length (plan_displacement (x, z)) <= .5f * u::m)
          refuse ("invalid facing");
        return unit_direction (
          normalized (Vec3 (meters_value (x), 0.f, meters_value (z))));
      }

      // Unwrapped, so that a way can run across the world's seam.
      SiteTrail way () {
        SiteTrail trail;
        const int n = count (2);
        for (int i = 0; i < n; ++i) {
          const auto p = point ();
          if (trail.points.empty ()) {
            trail.points.push_back (p);
            continue;
          }
          const auto last = trail.points.back ();
          const auto step = terrain::torus_offset (last, p, m_ground.period);
          if (length (step) < .01f * u::m || length (step) > 60.f * u::m)
            refuse ("a way has a gap");
          trail.points.push_back (last + step);
          trail.distance += length (step);
        }
        return trail;
      }

      position_t on_ground (plan_position_t p) const {
        return terrain::at_elevation (p, m_ground.ground (p));
      }

    private:
      std::istream& m_in;
      const PlaceGround& m_ground;
    };

    // Cut as much as is filled, with the sill clear of the nearest water.
    position_t founded (plan_position_t p,
                        const direction_t& forward,
                        Building::Kind kind,
                        const PlaceGround& ground) {
      const auto half = footing_half_size (kind);
      const auto level = terrain::SiteEarthworks::balanced_elevation (
        ground.ground,
        p,
        plan_unit_direction (plan (direction_value (forward))),
        x_of (half),
        z_of (half),
        ground.water (p) + .4f * u::m);
      return terrain::at_elevation (p, level);
    }

    // The built road rounds off the bends of the line it was surveyed
    // along. Carry a lane on until it meets the carriageway itself.
    void meet_road (SiteTrail& lane, const PlaceGround& ground) {
      if (!ground.roads)
        return;
      auto& path = lane.points;
      const auto end = path.back ();
      const auto ahead = direction_of (end - path[path.size () - 2]);
      for (auto d = meters_t {}; d < 24.f * u::m; d += 2.f * u::m) {
        const auto p = end + along (ahead, d);
        const auto road = ground.roads->nearest (p);
        if (!road.found || road.bridge ||
            road.kind != terrain::Road::Kind::Road)
          continue;
        const auto side = spatial::left_of (road.direction);
        const auto a = p + along (side, road.across);
        const auto b = p - along (side, road.across);
        const auto off = [&] (plan_position_t q) {
          const auto there = ground.roads->nearest (q);
          return there.found ? abs (there.across) : 1000.f * u::m;
        };
        const auto foot = off (a) < off (b) ? a : b;
        if (length (foot - end) > .5f * u::m) {
          lane.distance += length (foot - end);
          path.push_back (foot);
        }
        return;
      }
    }

    std::size_t village_at (const terrain::RouteGraph& routes,
                            plan_position_t at,
                            plan_extent_t period) {
      for (std::size_t i = 0; i < routes.places.size (); ++i)
        if (routes.places[i].kind == terrain::PlaceKind::Village &&
            length (terrain::torus_offset (routes.places[i].at, at, period)) <
              1.f * u::m)
          return i;
      refuse ("no village on the route graph at that stop");
    }
  }

  VillageVisit read_village_plan (std::istream& in,
                                  const PlaceGround& ground,
                                  std::uint32_t seed,
                                  int resolution,
                                  const terrain::RouteGraph& routes) {
    Survey survey (in, ground);
    std::string word;
    std::uint32_t expected;
    int size;
    if (!(in >> word >> expected >> size) || word != "village-v1" ||
        expected != seed || size != resolution)
      refuse ("made for another world");
    if (const auto extent = survey.metres ();
        extent != x_of (ground.period) || extent != z_of (ground.period))
      refuse ("made for a world of another size");

    VillageVisit visit;
    visit.place = village_at (routes, survey.point (), ground.period);
    // The village's own history says whether anybody still keeps it.
    const auto left = routes.places[visit.place].abandoned;
    visit.m_left = std::max (left, age_t {});
    const bool kept = left <= age_t {};
    const bool ruined = left > 120.f * age[astronomy::Julian_year];

    while (in >> word) {
      if (word == "field" || word == "clearing") {
        // Disks that together cover the open ground.
        for (int n = survey.count (1); n > 0; --n) {
          const auto at = survey.on_ground (survey.point ());
          const auto radius = survey.metres ();
          if (radius <= meters_t {} || radius > 200.f * u::m)
            refuse ("invalid field");
          (word == "field" ? visit.m_fields : visit.m_rooms)
            .push_back ({ at, radius, true });
        }
      } else if (word == "house" || word == "barn") {
        const auto kind =
          word == "house" ? Building::Kind::house : Building::Kind::barn;
        const auto at = survey.dry_point ();
        const auto forward = survey.facing ();
        if (kind == Building::Kind::house)
          visit.farms.push_back (
            { .kept = kept, .ruined = ruined, .homestead = true });
        else if (visit.farms.empty ())
          refuse ("a barn before any house");
        visit.farms.back ().buildings.push_back (
          { kind, founded (at, forward, kind, ground), forward });
      } else if (word == "lane") {
        visit.lanes.push_back (survey.way ());
        meet_road (visit.lanes.back (), ground);
      } else if (word == "path") {
        visit.paths.push_back (survey.way ());
      } else if (word == "green") {
        const auto at = survey.on_ground (survey.dry_point ());
        const auto radius = survey.metres ();
        if (visit.green || radius <= meters_t {} || radius > 60.f * u::m)
          refuse ("invalid green");
        visit.green = { at, radius, true };
        visit.m_rooms.push_back ({ at, radius, true });
      } else if (word == "tree") {
        const auto at = survey.dry_point ();
        const auto height = survey.metres ();
        if (height < 2.f * u::m || height > 30.f * u::m)
          refuse ("invalid tree");
        visit.m_trees.push_back ({ at, height, height * .23f });
      } else if (word == "bench" || word == "garden") {
        ConvivialProp prop;
        const auto at = survey.dry_point ();
        prop.at = survey.on_ground (at);
        prop.forward = survey.facing ();
        if (word == "garden") {
          // Unweeded beds are grass again within a few summers.
          if (visit.m_left > 5.f * age[astronomy::Julian_year])
            continue;
          prop.kind = ConvivialPropKind::Garden;
          prop.clearing_radius = 6.8f * u::m;
          const auto half = 4.8f * u::m;
          const auto forward =
            plan_unit_direction (plan (direction_value (prop.forward)));
          const auto level = terrain::SiteEarthworks::balanced_elevation (
            ground.ground, at, forward, half, half, ground.water (at));
          prop.at = terrain::at_elevation (at, level);
          visit.gardens.add ({ .center = at,
                               .forward = forward,
                               .half_x = half,
                               .half_z = half,
                               .corner_radius = 1.f * u::m,
                               .elevation = level });
        }
        visit.props.push_back (std::move (prop));
      } else if (word == "berth") {
        // The survey offers the whole bank. Relief finer than its grid
        // decides which of it is dry, so pass over what is not.
        const auto bank = survey.point ();
        const auto water = survey.point ();
        if (ground.water (bank) < ground.ground (bank) &&
            ground.water (water) > ground.ground (water))
          visit.berths.push_back ({ bank, water });
      } else {
        refuse ("unknown word " + word);
      }
    }
    if (!in.eof ())
      refuse ("unreadable");
    if (visit.farms.empty ())
      refuse ("nobody lives here");
    return visit;
  }

  void VillageVisit::claim (PlacesPlan& layout,
                            const PlaceGround& ground) const {
    layout.farms.insert (layout.farms.end (), farms.begin (), farms.end ());
    for (const auto* open : { &m_fields, &m_rooms })
      layout.clearings.insert (
        layout.clearings.end (), open->begin (), open->end ());
    layout.plantings.insert (
      layout.plantings.end (), m_trees.begin (), m_trees.end ());
    for (const auto& farm : farms)
      for (const auto& b : farm.buildings)
        layout.clearings.push_back (
          { b.at,
            (b.kind == Building::Kind::barn ? 10.5f : 8.f) * u::m,
            true });
    for (const auto& prop : props)
      layout.clearings.push_back ({ prop.at, prop.clearing_radius });
    for (const auto& lane : lanes)
      lane.clear_way (layout, ground, 2.6f * u::m);
    for (const auto& path : paths)
      path.clear_way (layout, ground, 1.3f * u::m);
  }

  void VillageVisit::tend (map::SurfaceReadings& readings,
                           plan_extent_t period) const {
    using spatial::get;
    const auto& grid = readings.domain ();
    // What has come back since the last animal was led away.
    constexpr proportion_t full = 1.f * proportion[one];
    const proportion_t back =
      full *
      (1.f -
       cr::exp (-m_left.numerical_value_in (astronomy::Julian_year) / 90.f));
    const auto share = [] (proportion_t a, proportion_t b) {
      return a * b.numerical_value_in (one);
    };
    const bool living = m_left <= age_t {};
    // Kept fully inside RADIUS, not at all past the end of FRINGE.
    const auto keep = [&] (plan_position_t centre,
                           meters_t radius,
                           meters_t fringe,
                           proportion_t grazed,
                           proportion_t trodden) {
      const auto reach = radius + fringe;
      const int nx = int (std::ceil (scalar_value (reach / grid.spacing_x ())));
      const int nz = int (std::ceil (scalar_value (reach / grid.spacing_z ())));
      const auto middle = grid.shifted (
        {},
        int (std::lround (scalar_value (x_of (centre) / grid.spacing_x ()))),
        int (std::lround (scalar_value (z_of (centre) / grid.spacing_z ()))));
      for (int dz = -nz; dz <= nz; ++dz)
        for (int dx = -nx; dx <= nx; ++dx) {
          const auto cell = grid.shifted (middle, dx, dz);
          const auto at =
            plan_position (grid.spacing_x () * float (cell.column),
                           grid.spacing_z () * float (cell.row));
          const auto d = length (terrain::torus_offset (centre, at, period));
          const proportion_t kept =
            std::clamp (scalar_value ((reach - d) / fringe), 0.f, 1.f) *
            (full - back);
          const auto i = grid.offset (cell);
          const auto at_most = [&]<auto Q> (proportion_t share) {
            auto& value = get<Q> (readings)[i];
            value = std::min (value, quantity_cast<Q> (share));
          };
          const auto at_least = [&]<auto Q> (proportion_t share) {
            auto& value = get<Q> (readings)[i];
            value = std::max (value, quantity_cast<Q> (share));
          };
          const proportion_t wild = full - kept;
          at_most.template operator()<map::heather_abundance> (wild);
          at_most.template operator()<map::bilberry_abundance> (wild);
          at_most.template operator()<map::lichen_abundance> (wild);
          at_most.template operator()<map::fireweed_abundance> (wild);
          at_most.template operator()<map::stand_recovery> (full - .64f * kept);
          if (living)
            at_least.template operator()<map::grazing_pressure> (
              share (kept, grazed));
          at_least.template operator()<map::trail_influence> (
            share (kept, trodden));
        }
    };
    for (const auto& farm : farms)
      for (const auto& b : farm.buildings)
        keep (
          plan (b.at), 32.f * u::m, 45.f * u::m, .85f * proportion[one], {});
    for (const auto& f : m_fields)
      keep (plan (f.centre), f.radius, 14.f * u::m, .6f * proportion[one], {});
    for (const auto& r : m_rooms)
      keep (plan (r.centre),
            r.radius,
            18.f * u::m,
            .85f * proportion[one],
            .6f * proportion[one]);
  }
}
