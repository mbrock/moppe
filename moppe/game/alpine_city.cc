#include <moppe/game/alpine_city.hh>

#include <moppe/game/bus.hh>
#include <moppe/game/city_model.hh>
#include <moppe/game/waterfall_surface.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/mov/box3d_vec.hh>

#include <algorithm>
#include <array>
#include <iostream>
#include <numbers>
#include <optional>
#include <random>
#include <span>

namespace moppe::game {
  namespace {
    namespace quarters {
      const auto up = unit_direction (Vec3 (0, 1, 0));
      constexpr bool lane (int x, int z) {
        return x < -8 || x >= 8 || z >= 8;
      }

      constexpr DisplayColor stone (bool alstad) {
        return alstad ? DisplayColor (.56f, .57f, .59f)
                      : DisplayColor (.65f, .59f, .51f);
      }
      constexpr DisplayColor asphalt (.33f, .33f, .34f);

      struct Design {
        model_mesh::Mesh full, distant;
        meters_t cornice;
      };
      enum Building : std::size_t {
        saffron,
        rose,
        sea,
        brick,
        cream,
        guild,
        flora,
        cinema,
        hotel,
        hall,
        mansard,
        jugend,
        warehouse,
        grand,
        church,
        square,
        green
      };
      // Sundköping is a pastel market town of low plastered houses and
      // mansards; Ålstad is a brick mill town of tall terraces and gables.
      constexpr Building sundkoping[] = { sea,  saffron, cream,  flora, mansard,
                                          rose, guild,   jugend, sea,   cream };
      constexpr Building alstad[] = { brick,   warehouse, guild,
                                      mansard, rose,      warehouse,
                                      jugend,  brick,     saffron };
      constexpr Design designs[] = {
        { city_model::saffron, city_model::saffron_far, 13.f * u::m },
        { city_model::rose, city_model::rose_far, 16.f * u::m },
        { city_model::sea, city_model::sea_far, 10.f * u::m },
        { city_model::brick, city_model::brick_far, 19.f * u::m },
        { city_model::cream, city_model::cream_far, 13.f * u::m },
        { city_model::guild, city_model::guild_far, 13.f * u::m },
        { city_model::flora, city_model::flora_far, 10.f * u::m },
        { city_model::cinema, city_model::cinema_far, 16.f * u::m },
        { city_model::hotel, city_model::hotel_far, 31.f * u::m },
        { city_model::hall, city_model::hall_far, 13.f * u::m },
        { city_model::mansard, city_model::mansard_far, 13.f * u::m },
        { city_model::jugend, city_model::jugend_far, 16.f * u::m },
        { city_model::warehouse, city_model::warehouse_far, 19.f * u::m },
        { city_model::grand, city_model::grand_far, 22.f * u::m },
        { city_model::church, city_model::church_far, 9.5f * u::m },
      };
      static_assert (std::size (designs) == square);

      struct Site {
        plan_position_t center;
        direction_t front;
        meters_t distance;
        int row, bay;
      };

      // A boulevard against the railway on either side. Behind it pairs
      // of streetside terraces stand back to back with a service alley.
      // Every third plot gives onto a wider cross street.
      std::vector<Site> survey (const BusLine& rail, const BusStop& stop) {
        const auto origin = plan (rail.point (stop.along));
        const auto axis = rail.direction (stop.along);
        const auto left =
          unit_direction (cross (direction_value (up), direction_value (axis)));
        std::vector<Site> sites;
        for (int side : { 1, -1 })
          for (int row = 0; row < 8; ++row) {
            const auto depth = (20 + 33 * (row / 2) + 13 * (row % 2)) * u::m;
            const auto front = row % 2 ? left * side : -left * side;
            for (int col = -9; col <= 9; ++col) {
              const auto x =
                (14 * col + 6 * ((col + (col < 0 ? -1 : 1)) / 3)) * u::m;
              const auto p = origin + plan (along (axis, x)) +
                             plan (along (left, side * depth));
              // Bay in facade coordinates: -1 and +1 are corners.
              const int bay = (col + 10) % 3 - 1;
              sites.push_back ({ p,
                                 front,
                                 length (p - origin),
                                 row,
                                 bay * (row % 2 ? -side : side) });
            }
          }
        std::stable_sort (
          sites.begin (), sites.end (), [] (const Site& a, const Site& b) {
            return a.distance < b.distance;
          });
        return sites;
      }
    }
  }

  void AlpineCity::plan (const WorldGround& ground,
                         const BusLine& rail,
                         PlacesPlan& layout,
                         const terrain::SiteEarthworks& graded) {
    using namespace quarters;
    m_period = ground.period ();
    m_plots.clear ();
    m_designs.clear ();
    m_colliders.clear ();
    m_earthworks = terrain::SiteEarthworks (m_period);
    if (rail.empty ())
      return;

    for (std::size_t station : { 0u, 2u }) {
      if (station >= rail.stops ().size ())
        break;
      const auto& stop = rail.stops ()[station];
      const auto center = moppe::plan (rail.point (stop.along));
      // Reserve the entire railway, including bends back into town.
      std::vector<plan_position_t> track;
      for (meters_t d {}; d < rail.length (); d += 2.f * u::m) {
        const auto p = terrain::nearest_image (
          moppe::plan (rail.point (d)), center, m_period);
        if (length (p - center) < 240.f * u::m)
          track.push_back (p);
      }
      const auto before =
        graded.overlapping (center, 300.f * u::m, 300.f * u::m);
      const auto height = [&] (plan_position_t p) {
        return before.ground (p, ground.elevation (p));
      };
      const auto reserved = layout.clearings.size ();
      const auto first = m_plots.size ();
      const auto limit = std::min (x_of (m_period), z_of (m_period)) / 2;
      std::minstd_rand rng (807 + station);
      struct Pending {
        std::size_t index;
        Site site;
        terrain::SurfaceElevation door;
        std::size_t count;
      };
      std::vector<Pending> pending;
      std::size_t built = 0;
      for (const Site& site : survey (rail, stop)) {
        if (built >= 110 ||
            (limit > meters_t {} && site.distance + 15.f * u::m > limit))
          break;
        const auto count = built;
        const auto near = [&] (const auto& p, meters_t r) {
          return length (terrain::torus_offset (site.center, p, m_period)) < r;
        };
        const auto left = unit_direction (
          cross (direction_value (up), direction_value (site.front)));
        const auto point = [&] (meters_t x, meters_t z) {
          return site.center + moppe::plan (along (left, x)) +
                 moppe::plan (along (site.front, z));
        };
        // Set each threshold independently. The shopfront must stay
        // above grade, but a deeper basement can face the alley.
        const auto door = height (point (0.f * u::m, 5.f * u::m));
        enum { builds, green, kept } use = builds;
        // A station's own ground and other places' clearings stay as
        // they are. Where only the railway, a road, water or a slope
        // rules out a house, its streets go on round a pocket green.
        if (std::ranges::any_of (rail.stops (),
                                 [&] (const BusStop& s) {
                                   return near (terrain::plan (s.sign),
                                                13.f * u::m);
                                 }) ||
            std::ranges::any_of (std::span (layout.clearings).first (reserved),
                                 [&] (const PlacesPlan::Clearing& c) {
                                   return near (moppe::plan (c.centre),
                                                c.radius + 10.f * u::m);
                                 }))
          use = kept;
        else if (std::ranges::any_of (track, [&] (const auto& p) {
                   return near (p, 19.f * u::m);
                 }))
          use = green;
        else
          for (int z : { 5, -5, 0, 8, 10 })
            for (int x : { -7, -4, 0, 4, 7 }) {
              const auto p = point (float (x) * u::m, float (z) * u::m);
              const auto h = height (p);
              if (ground.still_water (p) >= h - .24f * u::m ||
                  ground.on_road (p, 1.5f * u::m, true) ||
                  h < door - 2.9f * u::m || h > door + 2.2f * u::m ||
                  (z == 5 && abs (h - door) > 1.2f * u::m))
                use = green;
            }
        if (use == kept)
          continue;
        auto design = quarters::green;
        if (use == builds) {
          ++built;
          // Sundköping's lower market roofs and Ålstad's brick terraces.
          const auto palette =
            station ? std::span<const quarters::Building> (alstad)
                    : std::span<const quarters::Building> (sundkoping);
          auto choice = rng () % palette.size ();
          design = palette[choice];
          // Sundköping's town hall and tower hotel face the platform;
          // Ålstad answers with its church spire, the Grand and a cinema.
          if (count == 0)
            design = station ? church : hall;
          else if (count == 1 || count == 21 || count == 48 || count == 83)
            design = square;
          else if (count == 4)
            design = station ? grand : hotel;
          else if (count == 2)
            design = station ? cinema : jugend;
          else {
            const auto repeats = [&] (const Plot& neighbor) {
              return neighbor.design == design &&
                     near (moppe::plan (neighbor.at), 20.5f * u::m);
            };
            for (unsigned i = 1;
                 i < palette.size () &&
                 std::ranges::any_of (std::span (m_plots).subspan (first),
                                      repeats);
                 ++i)
              design = palette[++choice % palette.size ()];
          }
        }
        const auto at = terrain::at_elevation (site.center, door);
        m_plots.push_back (
          Plot { at, site.front, design, station != 0, {}, {}, {} });
        // The forest visits the clearing list for every candidate tree.
        // Share one clearing between a row and its nearest neighbours.
        if (std::ranges::none_of (
              std::span (layout.clearings).subspan (reserved),
              [&] (const PlacesPlan::Clearing& c) {
                return near (moppe::plan (c.centre), c.radius - 15.f * u::m);
              }))
          layout.clearings.push_back ({ at, 45.f * u::m });

        // Level the plot and its half of each street; the refined terrain,
        // the physics and the paving all read the same pad. A green's
        // paving follows the ground, so no road, pond or viaduct footing
        // is regraded under it.
        if (use == builds) {
          const int west = site.bay < 0 ? -10 : -7;
          const int east = site.bay > 0 ? 10 : 7;
          const int back = site.row % 2 ? -7 : -6;
          const auto& f = direction_value (site.front);
          m_earthworks.add (
            { .center =
                point ((west + east) / 2.f * u::m, (back + 10) / 2.f * u::m),
              .forward = plan_unit_direction (Vec2 (f[0], f[2])),
              .half_x = (east - west) / 2.f * u::m,
              .half_z = (10 - back) / 2.f * u::m,
              .elevation = door,
              .min_batter = 1.5f * u::m,
              .max_batter = 3.f * u::m });
        }
        pending.push_back ({ m_plots.size () - 1, site, door, count });
      }
      // A dry green is levelled over its paved cells like a building's
      // plot, short of the railway's corridor. One with a road or water
      // on it keeps the ground as it is.
      for (const auto& [index, site, door, count] : pending) {
        if (m_plots[index].design != quarters::green)
          continue;
        const auto left = unit_direction (
          cross (direction_value (up), direction_value (site.front)));
        const auto point = [&] (int x, int z, meters_t inset = {}) {
          return site.center +
                 moppe::plan (along (left, float (x) * u::m + inset)) +
                 moppe::plan (along (site.front, float (z) * u::m + inset));
        };
        const auto corridor = [&] (plan_position_t p, meters_t clearance) {
          return std::ranges::any_of (track, [&] (const auto& q) {
            return length (terrain::torus_offset (p, q, m_period)) < clearance;
          });
        };
        int west = 99, east = -99, back = 99, front = -99;
        bool wet = false;
        for (int z = site.row % 2 ? -7 : -6; z < 10 && !wet; ++z)
          for (int x = site.bay < 0 ? -10 : -7; x < (site.bay > 0 ? 10 : 7);
               ++x) {
            const auto middle = point (x, z, .5f * u::m);
            if (corridor (middle, 10.8f * u::m) &&
                (corridor (point (x, z), 9.99f * u::m) ||
                 corridor (point (x + 1, z), 9.99f * u::m) ||
                 corridor (point (x, z + 1), 9.99f * u::m) ||
                 corridor (point (x + 1, z + 1), 9.99f * u::m)))
              continue;
            if (ground.on_road (middle, .75f * u::m, true) ||
                ground.still_water (middle) > height (middle) + .1f * u::m) {
              wet = true;
              break;
            }
            west = std::min (west, x), east = std::max (east, x + 1);
            back = std::min (back, z), front = std::max (front, z + 1);
          }
        if (wet || west > east)
          continue;
        const auto& f = direction_value (site.front);
        m_earthworks.add (
          { .center =
              site.center +
              moppe::plan (along (left, (west + east) / 2.f * u::m)) +
              moppe::plan (along (site.front, (back + front) / 2.f * u::m)),
            .forward = plan_unit_direction (Vec2 (f[0], f[2])),
            .half_x = (east - west) / 2.f * u::m,
            .half_z = (front - back) / 2.f * u::m,
            .elevation = door,
            .min_batter = 1.5f * u::m,
            .max_batter = 3.f * u::m });
      }
      // The terrain is drawn and walked as a bilinear patch between graded
      // samples, four per cell along each axis when refined. Lay the paving
      // on that patch so it follows the ground across a batter.
      const auto& domain = ground.surface ().domain ();
      const int sub = mov::attached_refinement (ground.surface ()) ? 4 : 1;
      const meters_t step_x = domain.spacing_x () / float (sub);
      const meters_t step_z = domain.spacing_z () / float (sub);
      // Sample i lies (sub - 1) / 2 steps before i steps from the origin.
      const meters_t shift_x = (sub - 1) / 2.f * step_x;
      const meters_t shift_z = (sub - 1) / 2.f * step_z;
      // Paving and furniture share many of the same lattice points.
      // A 16 by 16 window fits a typical plot. Check both indices so a
      // finer grid or a plot across the world seam stays exact.
      struct Sample {
        int x, z;
        terrain::SurfaceElevation level;
      };
      constexpr unsigned side = 16;
      using Samples = std::array<std::optional<Sample>, side * side>;
      const auto drawn = [&] (const terrain::SiteEarthworks& pads,
                              Samples& samples,
                              plan_position_t p) {
        const meters_t ux = x_of (p) + shift_x, uz = z_of (p) + shift_z;
        const int ix =
          int (std::floor ((ux / step_x).numerical_value_in (one)));
        const int iz =
          int (std::floor ((uz / step_z).numerical_value_in (one)));
        const proportion_t tx =
          ((ux - float (ix) * step_x) / step_x).numerical_value_in (one) *
          proportion[one];
        const proportion_t tz =
          ((uz - float (iz) * step_z) / step_z).numerical_value_in (one) *
          proportion[one];
        const auto at = [&] (int i, int k) {
          const auto row = unsigned (k) % side;
          auto& slot = samples[row * side + unsigned (i) % side];
          if (!slot || slot->x != i || slot->z != k) {
            const auto q = plan_position (float (i) * step_x - shift_x,
                                          float (k) * step_z - shift_z);
            slot = Sample { i, k, pads.ground (q, height (q)) };
          }
          return slot->level;
        };
        const auto a = at (ix, iz), b = at (ix, iz + 1);
        const auto h0 = a + (at (ix + 1, iz) - a) * tx.numerical_value_in (one);
        const auto h1 =
          b + (at (ix + 1, iz + 1) - b) * tx.numerical_value_in (one);
        return h0 + (h1 - h0) * tz.numerical_value_in (one);
      };
      for (const auto& [index, site, door, count] : pending) {
        auto& plot = m_plots[index];
        const auto design = quarters::Building (plot.design);
        const auto at = plot.at;
        const auto near = [&] (const auto& p, meters_t r) {
          return length (terrain::torus_offset (site.center, p, m_period)) < r;
        };
        const auto left = unit_direction (
          cross (direction_value (up), direction_value (site.front)));
        const auto point = [&] (meters_t x, meters_t z) {
          return site.center + moppe::plan (along (left, x)) +
                 moppe::plan (along (site.front, z));
        };
        const auto pads =
          m_earthworks.overlapping (site.center, 14.f * u::m, 14.f * u::m);
        const auto frame = model_mesh::body_frame (at, site.front, up);
        std::vector<plan_position_t> bends;
        for (const auto& p : track)
          if (near (p, 27.f * u::m))
            bends.push_back (p);
        const auto corridor = [&] (plan_position_t p, meters_t clearance) {
          return std::ranges::any_of (bends, [&] (const auto& q) {
            return length (terrain::torus_offset (p, q, m_period)) < clearance;
          });
        };
        // Meet the opposite front at z=10, the rear neighbour on the
        // 6+7 split, and the next terrace midway across the cross street.
        // The overlapping pads change from plot to plot.
        Samples samples {};
        const auto grade = [&] (meters_t x, meters_t z) {
          const auto h = drawn (pads, samples, point (x, z));
          return quantity_cast<isq::height> (h - door);
        };
        for (int z = site.row % 2 ? -7 : -6; z < 10; ++z)
          for (int x = site.bay < 0 ? -10 : -7; x < (site.bay > 0 ? 10 : 7);
               ++x) {
            if (design != square && x >= -6 && x < 6 && z >= -5 && z < 5)
              continue;
            const meters_t x0 = float (x) * u::m, z0 = float (z) * u::m;
            const meters_t x1 = x0 + 1.f * u::m, z1 = z0 + 1.f * u::m;
            const auto p = point (x0, z0);
            const auto middle = p + (point (x1, z1) - p) / 2;
            // Check the corners only at the boundary: a circle around a
            // whole flag would leave a metre of grass along the platform.
            if (corridor (middle, 10.8f * u::m) &&
                (corridor (p, 9.99f * u::m) ||
                 corridor (point (x1, z0), 9.99f * u::m) ||
                 corridor (point (x0, z1), 9.99f * u::m) ||
                 corridor (point (x1, z1), 9.99f * u::m)))
              continue;
            // A saturated meadow reports its water table at the surface;
            // pave over it and give way only to standing water.
            if (ground.on_road (middle, .75f * u::m, true) ||
                ground.still_water (middle) > height (middle) + .1f * u::m)
              continue;
            plot.flags.push_back ({ x,
                                    z,
                                    { grade (x0, z0),
                                      grade (x0, z1),
                                      grade (x1, z1),
                                      grade (x1, z0) } });
          }

        // Furniture and its collision proxies share the same footings,
        // placed in the plot's frame: x across the front, z out of it.
        const auto place = [&] (Item item,
                                meters_t x,
                                meters_t z,
                                meters_t room,
                                radians_t turn = {}) {
          const auto p = point (x, z);
          if (corridor (p, 10.1f * u::m + room) ||
              ground.on_road (p, room, true))
            return;
          const auto h = grade (x, z);
          if (item == fountain || item == bench || item == cafe ||
              item == kiosk) {
            const meters_t reach = (item == fountain ? 2.f : 1.f) * u::m;
            for (meters_t s : { -reach, reach })
              if (abs (grade (x + s, z) - h) > .3f * u::m ||
                  abs (grade (x, z + s) - h) > .3f * u::m)
                return;
          }
          auto pose =
            Mat4::translation (displacement_value (displacement (x, h, z))) *
            Mat4::rotation (turn, Vec3 (0, 1, 0));
          // Street crowns are pleached flat along the kerb, unlike those
          // left to spread across the open squares.
          if ((item == linden || item == maple) && z == 8.f * u::m)
            pose = pose * Mat4::scaling (Vec3 (1, 1, .72f));
          plot.fixtures.push_back ({ item, pose });
          const auto obstacle =
            [&] (meters_t across, meters_t height, meters_t radius) {
              m_colliders.push_back (
                { position ((frame * pose)
                              .transform_point (displacement_value (
                                displacement (across, {}, {})))),
                  up,
                  height,
                  radius });
            };
          const auto row = [&] (std::initializer_list<meters_t> offsets,
                                meters_t height,
                                meters_t radius) {
            for (meters_t t : offsets)
              obstacle (t, height, radius);
          };
          switch (item) {
          case bench:
            row ({ -.62f * u::m, 0.f * u::m, .62f * u::m },
                 .73f * u::m,
                 .32f * u::m);
            break;
          case fountain:
            obstacle ({}, 3.f * u::m, .34f * u::m);
            for (int i = -2; i <= 2; ++i)
              for (int j = -2; j <= 2; ++j)
                if (i * i + j * j <= 5)
                  m_colliders.push_back (
                    { position (
                        (frame * pose)
                          .transform_point (Vec3 (i * .63f, 0, j * .63f))),
                      up,
                      .25f * u::m,
                      .43f * u::m });
            break;
          case cafe:
            row ({ -.75f * u::m, .75f * u::m }, .8f * u::m, .7f * u::m);
            break;
          case planter:
            row (
              { -.5f * u::m, 0.f * u::m, .5f * u::m }, .9f * u::m, .38f * u::m);
            break;
          case kiosk:
            obstacle ({}, 3.1f * u::m, .66f * u::m);
            break;
          case bicycle:
            row ({ -.45f * u::m, .45f * u::m }, 1.f * u::m, .3f * u::m);
            break;
          case folk_coat:
          case folk_dress:
          case folk_jacket:
          case folk_mac:
          case folk_seated:
          case folk_reader:
            obstacle ({}, 1.75f * u::m, .26f * u::m);
            break;
          default:
            obstacle ({}, 4.1f * u::m, .18f * u::m);
          }
        };
        constexpr auto m = u::m;
        const radians_t half_turn = std::numbers::pi_v<float> * u::rad;
        const auto tree = station ? maple : linden;
        place (lamp, 5.f * m, 8.f * m, .5f * u::m);
        place (tree, -4.f * m, 8.f * m, 1.85f * u::m);
        if (design == square) {
          for (int x : { -4, 4 }) {
            for (int z : { -3, 3 })
              place (tree, float (x) * m, float (z) * m, 2.55f * u::m);
            place (bench, float (x) * m, 0.f * m, 1.f * u::m);
          }
          place (folk_seated, -4.f * m, .05f * m, .4f * u::m);
          place (fountain, 0.f * m, 0.f * m, 1.9f * u::m);
          place (cafe, 0.f * m, -3.6f * m, 1.6f * u::m);
          place (folk_reader, -.75f * m, -4.08f * m, .4f * u::m);
          place (folk_seated, .75f * m, -3.12f * m, .4f * u::m, half_turn);
          place (kiosk, 1.5f * m, 6.6f * m, .7f * u::m);
          place (folk_coat, 2.3f * m, 1.9f * m, .3f * u::m, -2.3f * u::rad);
          place (folk_dress, 2.85f * m, 1.45f * m, .3f * u::m, .8f * u::rad);
          continue;
        }
        if (design == green) {
          // A lawn with a pair of trees and a bench facing the street.
          place (tree, -3.f * m, -1.5f * m, 2.2f * u::m);
          place (tree, 3.f * m, -.5f * m, 2.2f * u::m);
          place (bench, 0.f * m, 2.5f * m, 1.f * u::m);
          continue;
        }
        // Street life: planters at the doors, cafés under the canvas
        // awnings, people at the windows and bicycles at the kerb.
        std::minstd_rand life (count * 7919 + station * 31 + 5);
        const auto chance = [&] (unsigned in) { return life () % in == 0; };
        const bool canvas =
          design == saffron || design == cream || design == guild;
        const bool tables = canvas && !chance (3);
        if (design != church && chance (2))
          for (meters_t x : { -1.75f * m, 1.75f * m })
            place (planter, x, 5.62f * m, .4f * u::m);
        if (tables) {
          place (cafe, 2.6f * m, 7.f * m, 1.2f * u::m);
          place (chance (2) ? folk_seated : folk_reader,
                 (2.6f + (chance (2) ? .75f : -.75f)) * m,
                 6.52f * m,
                 .4f * u::m);
        }
        constexpr Item standing[] = {
          folk_coat, folk_dress, folk_jacket, folk_mac
        };
        for (unsigned i = 0, n = life () % 3; i < n; ++i) {
          const auto x = (-5.f + (life () % 100) * .1f) * u::m;
          const auto z = (6.f + (life () % 14) * .1f) * u::m;
          if (tables && x > .8f * u::m && x < 4.6f * u::m)
            continue;
          // Facing the street, the window, or either way along it.
          const auto facing = int (life () % 4);
          const radians_t turn = half_turn * (facing == 1 ? 1.f
                                              : facing    ? (facing - 2.5f)
                                                          : 0.f) +
                                 ((life () % 40) * .01f - .2f) * u::rad;
          place (standing[life () % 4], x, z, .3f * u::m, turn);
        }
        if (chance (4))
          place (bicycle, -2.f * m, 7.55f * m, .6f * u::m);
        if (design == church)
          m_colliders.push_back (
            { position (frame.transform_point (Vec3 (0, -1.5f, 3.4f))),
              up,
              40.f * u::m,
              2.5f * u::m });
        // Overlapping upright capsules around the facade, leaving the
        // two metre passages between houses open even to a bike.
        for (int x = -5; x <= 5; ++x)
          for (int z = -4; z <= 4; ++z) {
            if (std::abs (x) < 5 && std::abs (z) < 4)
              continue;
            m_colliders.push_back ({ position (frame.transform_point (
                                       Vec3 (x * 1.05f, -2.5f, z * 1.06f))),
                                     up,
                                     designs[design].cornice + 2.f * u::m,
                                     .87f * u::m });
          }
        if (design == hall) {
          m_colliders.push_back ({ at, up, 26.f * u::m, 3.3f * u::m });
          for (auto x : { -5.5f, -1.3f, 1.3f, 5.5f })
            m_colliders.push_back (
              { position (frame.transform_point (Vec3 (x, -1.3f, 5.65f))),
                up,
                5.f * u::m,
                .3f * u::m });
        }
      }
      std::size_t fixtures = 0;
      for (const auto& plot : std::span (m_plots).subspan (first))
        fixtures += plot.fixtures.size ();
      std::cerr << "moppe: " << stop.name << ": " << m_plots.size () - first
                << " plots, " << fixtures << " fixtures\n";
    }
    for (auto& collider : m_colliders)
      collider.root = position (terrain::torus_position_value (
        collider.root.point_for (terrain::torus_origin, m_period)));
  }

  std::vector<AlpineCity::Footprint> AlpineCity::footprints () const {
    using namespace quarters;
    // The tiles, copper and slate of tools/figure/city.py. The church
    // has a narrower nave. Every other house fills a 12 by 10 m lot.
    constexpr DisplayColor tile (.710f, .325f, .212f);
    constexpr DisplayColor copper (.282f, .580f, .545f);
    constexpr DisplayColor slate (.302f, .325f, .380f);
    std::vector<Footprint> result;
    result.reserve (8 * m_plots.size ());
    // The survey lays one-metre stones in row order, leaving holes
    // for the railway, water and roads. Join identical horizontal runs
    // in successive rows once so the atlas draws a few panels per lot.
    struct Course {
      int x0, x1, z0, z1;
      bool road;
    };
    std::vector<Course> pavement;
    for (const auto& plot : m_plots) {
      pavement.clear ();
      const auto& flags = plot.flags;
      for (std::size_t n = 0; n < flags.size ();) {
        const auto x0 = flags[n].x, z = flags[n].z;
        const auto road = lane (x0, z);
        auto x1 = x0;
        do {
          ++x1;
          ++n;
        } while (n < flags.size () && flags[n].z == z && flags[n].x == x1 &&
                 lane (x1, z) == road);
        const auto above =
          std::ranges::find_if (pavement, [&] (const Course& p) {
            return p.z1 == z && p.x0 == x0 && p.x1 == x1 && p.road == road;
          });
        if (above != pavement.end ())
          ++above->z1;
        else
          pavement.push_back ({ x0, x1, z, z + 1, road });
      }
      const auto left = unit_direction (
        cross (direction_value (up), direction_value (plot.front)));
      for (const auto& p : pavement) {
        const auto at =
          moppe::plan (plot.at) +
          moppe::plan (along (left, .5f * (p.x0 + p.x1) * u::m)) +
          moppe::plan (along (plot.front, .5f * (p.z0 + p.z1) * u::m));
        result.push_back ({ at,
                            plot.front,
                            plan_extent (.5f * (p.x1 - p.x0) * u::m,
                                         .5f * (p.z1 - p.z0) * u::m),
                            p.road ? asphalt : stone (plot.alstad),
                            true });
      }
    }
    for (const auto& plot : m_plots) {
      const auto i = plot.design;
      if (i >= square)
        continue;
      const auto material =
        i == saffron || i == sea || i == cream || i == guild          ? tile
        : i == brick || i == mansard || i == jugend || i == warehouse ? slate
                                                                      : copper;
      const auto half =
        plan_extent ((i == church ? 4.f : 6.f) * u::m, 5.f * u::m);
      result.push_back (
        { moppe::plan (plot.at), plot.front, half, material, false });
    }
    return result;
  }

  void AlpineCity::rebuild (render::Renderer& renderer) {
    m_designs.clear ();
    if (m_plots.empty ())
      return;
    m_water = fountain_water (renderer, Fountain::City);
    for (const auto& d : quarters::designs)
      m_designs.push_back ({ model_mesh::bake (renderer, d.full),
                             model_mesh::bake (renderer, d.distant) });
    const model_mesh::Mesh meshes[] = {
      city_model::lamp,        city_model::linden,      city_model::maple,
      city_model::linden_far,  city_model::maple_far,   city_model::bench,
      city_model::fountain,    city_model::cafe,        city_model::planter,
      city_model::kiosk,       city_model::bicycle,     city_model::folk_coat,
      city_model::folk_dress,  city_model::folk_jacket, city_model::folk_mac,
      city_model::folk_seated, city_model::folk_reader,
    };
    static_assert (std::size (meshes) == items);
    for (std::size_t i = 0; i < items; ++i)
      m_items[i] = model_mesh::bake (renderer, meshes[i]);
    for (auto& plot : m_plots) {
      render::DrawList dl;
      dl.lit (true);
      dl.fogged (true);
      dl.begin (render::Prim::Quads);
      const auto stone = quarters::stone (plot.alstad);
      const auto inlay = plot.alstad ? DisplayColor (.33f, .38f, .43f)
                                     : DisplayColor (.55f, .34f, .27f);
      for (const auto& [x, z, levels] : plot.flags) {
        const auto& [a, b, c, d] = levels;
        dl.normal (normalized (Vec3 (
          meters_value (a + b - c - d), 2, meters_value (a + d - b - c))));
        const int side = x < 0 ? -x - 1 : x;
        const int depth = z < 0 ? -z - 1 : z;
        const bool road = quarters::lane (x, z);
        const bool border =
          plot.design == quarters::square && std::max (side, depth) == 5;
        const bool diamond =
          plot.design == quarters::square && side + depth == 3;
        const auto surface = road                ? quarters::asphalt
                             : border || diamond ? inlay
                                                 : stone;
        // Bevel the gutter down to the lane rather than drawing a raised
        // kerb that the ground probe would not know about.
        const auto strip = [&] (DisplayColor colour,
                                meters_t from,
                                meters_t to,
                                meters_t start,
                                meters_t end) {
          dl.color (colour);
          const auto edge = [&] (meters_t t, meters_t h, bool reverse) {
            const auto v = z * u::m + t;
            const auto l =
              displacement (x * u::m, a + (b - a) * meters_value (t) + h, v);
            const auto r = displacement (
              (x + 1) * u::m, d + (c - d) * meters_value (t) + h, v);
            dl.vertex (reverse ? r : l);
            dl.vertex (reverse ? l : r);
          };
          edge (from, start, true);
          edge (to, end, false);
        };
        const auto level = .11f * u::m;
        const auto slab = (x * 13 + z * 17) % 5
                            ? surface
                            : DisplayColor (surface.red - .025f,
                                            surface.green - .025f,
                                            surface.blue - .025f);
        if (z == 7 && !road) {
          strip (slab, {}, .73f * u::m, level, level);
          strip (DisplayColor (.76f, .72f, .65f),
                 .73f * u::m,
                 .92f * u::m,
                 level,
                 level);
          strip (inlay, .92f * u::m, 1.f * u::m, level, .07f * u::m);
        } else
          strip (slab,
                 {},
                 1.f * u::m,
                 z == 8 && side < 8 ? .07f * u::m : level,
                 level);
      }
      dl.end ();
      plot.paving = renderer.create_mesh (dl);
    }
  }

  void AlpineCity::draw_water (render::Renderer& renderer,
                               const position_t& camera) const {
    if (m_designs.empty ())
      return;
    for (const auto& plot : m_plots) {
      if (plot.design != quarters::square)
        continue;
      const auto at = terrain::nearest_image (plot.at, camera, m_period);
      const displacement_t delta = at - camera;
      if (dot (delta, delta) > (90.f * u::m) * (90.f * u::m) ||
          !renderer.in_scene (at, 3.f * u::m))
        continue;
      for (const auto& fixture : plot.fixtures)
        if (fixture.item == fountain)
          renderer.draw_waterfalls (
            *m_water,
            model_mesh::body_frame (at, plot.front, quarters::up) *
              fixture.pose);
    }
  }

  void AlpineCity::draw (render::Renderer& renderer,
                         const position_t& camera) const {
    if (m_designs.empty ())
      return;
    const auto detail = std::clamp (
      renderer.scene_focal_pixels () * .16f * u::m, 65.f * u::m, 160.f * u::m);
    for (const auto& plot : m_plots) {
      const auto at = terrain::nearest_image (plot.at, camera, m_period);
      const auto d = hypot (length (moppe::plan (at) - moppe::plan (camera)),
                            y_of (at) - y_of (camera));
      if (d > 2200.f * u::m)
        continue;
      const auto model = model_mesh::body_frame (at, plot.front, quarters::up);
      if (plot.design < quarters::square) {
        const auto& facade = m_designs[plot.design];
        renderer.draw_mesh (d < detail ? *facade.near : *facade.far, model);
      }
      // The paving and the trees still read from a passing train; the
      // street furniture and the people only up close.
      if (d > 700.f * u::m)
        continue;
      renderer.draw_mesh (*plot.paving, model);
      for (const auto& fixture : plot.fixtures) {
        auto item = fixture.item;
        if (item == linden || item == maple) {
          if (d > 140.f * u::m)
            item = Item (item + 2);
        } else if (d > (item >= cafe ? 150.f : 320.f) * u::m)
          continue;
        renderer.draw_mesh (*m_items[item], model * fixture.pose);
      }
    }
  }
}
