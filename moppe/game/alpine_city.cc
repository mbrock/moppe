#include <moppe/game/alpine_city.hh>

#include <moppe/game/bus.hh>
#include <moppe/game/caddy_render.hh>
#include <moppe/game/city_model.hh>
#include <moppe/game/companion.hh>
#include <moppe/game/machine_controls.hh>
#include <moppe/game/scene_lights.hh>
#include <moppe/game/soccer_model.hh>
#include <moppe/game/walker_render.hh>
#include <moppe/game/waterfall_surface.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/render/surface_detail.hh>
#include <moppe/shared/figure.hh>
#include <moppe/shared/tiled_texture.hh>

#include <algorithm>
#include <array>
#include <cmath>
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
        pitch,
        skatepark,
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
      static_assert (std::size (designs) == pitch);

      // Dimensions in the cut list are in metres in the local bay frame.
      struct Dimensions {
        displacement_t value;
        Dimensions (auto x, auto y, auto z)
            : value (displacement (Vec3 (x, y, z))) {}
      };

      // First floor inside the tower shell. The two doors flank a low
      // ventilation trunk that comes out between the twin beds.
      void guest_floor (auto box) {
        constexpr DisplayColor oak (.42f, .24f, .15f), linen (.96f, .88f, .72f),
          navy (.12f, .24f, .31f), brass (.89f, .62f, .29f),
          zinc (.38f, .47f, .50f);
        box ({ 0, 4.3f, 0 }, { 8.8f, .2f, 6.8f }, oak, true);
        box ({ 0, 7.4f, 0 }, { 8.8f, .2f, 6.8f }, linen);
        for (int s : { -1, 1 }) {
          box (
            { 0, 5.85f, s * 3.3f }, { 8.8f, 2.9f, .2f }, s > 0 ? navy : linen);
          box ({ s * 4.3f, 5.85f, 0 }, { .2f, 2.9f, 6.4f }, linen);
          box ({ s * 3.7f, 5.85f, 1 }, { 1, 2.9f, .2f }, navy);
          box ({ s * 1.25f, 5.85f, 1 }, { 1, 2.9f, .2f }, navy);
          box ({ s * 2.48f, 7.0f, 1 }, { 1.46f, .6f, .2f }, navy);
          for (meters_t x : { 1.75f * u::m, 3.2f * u::m })
            box (
              { s * meters_value (x), 5.55f, 1 }, { .07f, 2.3f, .26f }, brass);
          box ({ s * .82f, 5.85f, -.15f }, { .16f, 2.9f, 2.5f }, zinc);
          box ({ s * 3.46f, 4.64f, -1.98f }, { 1.4f, .48f, 2.24f }, oak);
          box ({ s * 3.46f, 4.98f, -1.98f }, { 1.4f, .2f, 2.24f }, linen);
          box ({ s * 3.46f, 5.11f, -1.63f },
               { 1.42f, .08f, 1.58f },
               s > 0 ? navy : DisplayColor (.68f, .23f, .17f));
          box ({ s * 3.46f, 5.16f, -2.76f }, { 1.05f, .16f, .48f }, linen);
          box ({ s * 3.46f, 5.33f, -3.12f }, { 1.46f, 1.86f, .13f }, oak);
          box ({ s * 2.4f, 6.45f, -3.06f }, { .64f, .82f, .08f }, brass);
          box ({ s * 2.4f, 6.45f, -3.f }, { .56f, .74f, .05f }, navy);
          box ({ s * 2.4f, 7.22f, 0 }, { .92f, .15f, .92f }, linen);
        }
        box ({ 0, 6.58f, -.15f }, { 1.5f, 1.44f, 2.5f }, zinc);
        for (int i = 0; i < 6; ++i) {
          box ({ 0, 5.9f, 1.f - i * .46f }, { 1.5f, .12f, .056f }, navy);
          box ({ 0, 6.1f + i * .16f, 1.13f }, { 1.41f, .07f, .08f }, navy);
        }
      }

      // Two adjacent 14 m bays. Use the same cut list for the model and
      // collision boxes, including the changing pitch of the half-pipe.
      void sports_hall (bool park, auto box) {
        constexpr DisplayColor steel (.12f, .23f, .29f),
          wood (.83f, .57f, .32f), orange (.94f, .32f, .095f),
          sea (.1f, .51f, .53f);
        const auto end = park ? 1.f : -1.f;
        box ({ 0, -.13f, 0 },
             { 14, .42f, 10 },
             park ? DisplayColor (.52f, .54f, .55f)
                  : DisplayColor (.09f, .45f, .31f),
             true);
        box ({ 0, 7, 0 }, { 14, .28f, 10.5f }, steel);
        box ({ 6.86f * end, 3.3f, 0 }, { .28f, 7, 10 }, wood);
        box ({ 0, 3.3f, -4.9f }, { 14, 7, .2f }, steel);
        for (int side : { -1, 1 }) {
          box ({ side * 4.2f, 1.45f, 4.9f }, { 5.6f, 3.3f, .2f }, steel);
          box ({ side * 1.42f, 1.48f, 5.04f }, { .12f, 3, .21f }, orange);
        }
        box ({ 0, 3.53f, 4.9f }, { 14, 1.16f, .24f }, park ? orange : sea);
        box ({ 0, 3, 5.38f }, { 4, .14f, 1.14f }, steel);
        for (int i = -3; i <= 3; ++i) {
          box ({ i * 2.f, 6.61f, 0 }, { .16f, .5f, 10.2f }, wood);
          for (int side : { -1, 1 }) {
            box ({ i * 2.f, 5.52f, side * 4.91f },
                 { 2, 2.84f, .12f },
                 { .39f, .59f, .67f });
            box (
              { i * 2.f, 5.52f, side * 5.01f }, { .12f, 2.84f, .14f }, steel);
            box (
              { i * 2.f, 5.52f, side * 4.78f }, { .12f, 2.84f, .14f }, steel);
          }
        }
        if (!park) {
          for (int side : { -1, 1 }) {
            const auto team =
              side > 0 ? DisplayColor (.05f, .95f, .85f) : orange;
            box ({ side * 5.5f, 1.55f, 0 }, { .08f, .08f, 2.3f }, team);
            for (int j : { -1, 1 })
              box (
                { side * 5.5f, .81f, j * 1.12f }, { .08f, 1.5f, .08f }, team);
          }
          return;
        }
        for (int side : { -1, 1 }) {
          // Tangent panels rise from the flat to the coping.
          for (int i = 0; i < 6; ++i) {
            const auto slope = (2 * i + 1) * .075f;
            const auto a = std::atan (slope);
            const auto y = .08f + .0375f * (i * i + i + .5f);
            box ({ side * (2.25f + i * .5f) + .09f * side * std::sin (a),
                   y - .09f * std::cos (a),
                   -2 },
                 { .51f / std::cos (a), .18f, 4 },
                 wood,
                 true,
                 side * a * u::rad);
          }
          box ({ side * 5.75f, .7f, -2 }, { 1.5f, 1.46f, 4 }, sea, true);
          box ({ side * 5.f, 1.45f, -2 }, { .07f, .07f, 4 }, steel, true);
          box ({ side * 1.2f, .3f, 1.92f }, { .08f, .46f, .08f }, orange);
        }
        box ({ 0, .55f, 1.92f }, { 3, .08f, .08f }, steel, true);
        box ({ 4, .26f, 2.7f }, { 2.7f, .36f, 1.3f }, sea, true);
      }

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
    m_neighbour.reset ();
    m_chat_time = {};
    m_reply = nullptr;
    m_plots.clear ();
    m_hotel.reset ();
    m_guest = false;
    m_hunt = Hunt::idle;
    m_pitch.reset ();
    reset_pitch ();
    m_blocks.clear ();
    m_rooms.clear ();
    m_cars.clear ();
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
      // A forest track, a footpath and a highway do not reserve the same
      // width. Keep the existing formation, including its shoulders, intact.
      const auto way = [&] (plan_position_t p, meters_t margin) {
        const auto road = ground.generated.road_surface ().nearest (p);
        return road.found &&
               abs (road.across) < road.half_width + road.shoulder + margin;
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
        quarters::Building design;
      };
      std::vector<Pending> pending;
      std::vector<plan_position_t> built;
      for (const Site& site : survey (rail, stop)) {
        if (built.size () >= 110 ||
            (limit > meters_t {} && site.distance + 15.f * u::m > limit))
          break;
        const auto count = built.size ();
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
        // Survey the full pad, including the cross street at a corner.
        // A narrow stream between samples would otherwise be graded
        // before the paving pass had a chance to leave the water open.
        else
          for (int z = site.row % 2 ? -7 : -6; use == builds && z <= 10; ++z)
            for (int x = site.bay < 0 ? -10 : -7; x <= (site.bay > 0 ? 10 : 7);
                 ++x) {
              const auto p = point (float (x) * u::m, float (z) * u::m);
              const auto h = height (p);
              if (ground.still_water (p) >= h - .24f * u::m ||
                  way (p, 2.3f * u::m) || h < door - 2.9f * u::m ||
                  h > door + 2.2f * u::m ||
                  (z == 5 && abs (x) <= 7 && abs (h - door) > 1.2f * u::m)) {
                use = green;
                break;
              }
            }
        if (use == kept)
          continue;
        auto design = quarters::green;
        if (use == builds) {
          built.push_back (site.center);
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
            const auto repeats = [&] (const Pending& neighbor) {
              return neighbor.design == design &&
                     near (neighbor.site.center, 20.5f * u::m);
            };
            for (unsigned i = 1;
                 i < palette.size () && std::ranges::any_of (pending, repeats);
                 ++i)
              design = palette[++choice % palette.size ()];
          }
        }
        pending.push_back ({ 0, site, door, count, design });
      }
      // Keep a pocket green beside a terrace or across its street, never
      // extend a chain of rejected sites up a mountain or into a lake.
      // Decide before grading or clearing trees, independent of survey order.
      std::erase_if (pending, [&] (const Pending& lot) {
        return lot.design == quarters::green &&
               std::ranges::none_of (built, [&] (plan_position_t p) {
                 return length (p - lot.site.center) <= 20.1f * u::m;
               });
      });
      // Borrow only ordinary terraces with a common threshold. Never
      // bridge a cross street or take a landmark or the pizza counter.
      const auto ordinary = [] (const Pending& p) {
        return p.design < pitch && p.design != cream && p.count > 4;
      };
      auto rise_limit = 1.2f * u::m;
      Pending *court = nullptr, *park = nullptr;
      for (auto& lot : pending) {
        if (m_pitch || !ordinary (lot) || lot.site.bay > 0)
          continue;
        const auto axis = unit_direction (
          cross (direction_value (up), direction_value (lot.site.front)));
        const auto next =
          lot.site.center + moppe::plan (along (axis, 14.f * u::m));
        auto other = std::ranges::find_if (pending, [&] (const Pending& p) {
          return ordinary (p) && length (p.site.center - next) < .1f * u::m &&
                 abs (p.door - lot.door) < rise_limit;
        });
        if (other == pending.end ())
          continue;
        court = &lot;
        park = &*other;
        rise_limit = meters_t (abs (other->door - lot.door));
      }
      if (court) {
        court->design = pitch;
        park->design = skatepark;
        court->door = park->door = std::max (court->door, park->door);
        std::cerr << "moppe: sports centre at " << stop.name << ", rise "
                  << meters_value (rise_limit) << " m\n";
      }
      for (auto& lot : pending) {
        lot.index = m_plots.size ();
        if (lot.design == pitch)
          m_pitch = lot.index;
        if (lot.design == hotel)
          m_hotel = lot.index;
        // Level each threshold and its half of the street only once both
        // wings of the hall have agreed on a shared finished floor.
        if (lot.design != quarters::green) {
          const auto& site = lot.site;
          const int west = site.bay < 0 ? -10 : -7;
          const int east = site.bay > 0 ? 10 : 7;
          const int back = site.row % 2 ? -7 : -6;
          const auto& f = direction_value (site.front);
          const auto left = unit_direction (cross (direction_value (up), f));
          m_earthworks.add (
            { .center =
                site.center +
                moppe::plan (along (left, (west + east) / 2.f * u::m)) +
                moppe::plan (along (site.front, (back + 10) / 2.f * u::m)),
              .forward = plan_unit_direction (Vec2 (f[0], f[2])),
              .half_x = (east - west) / 2.f * u::m,
              .half_z = (10 - back) / 2.f * u::m,
              .elevation = lot.door,
              .min_batter = 1.5f * u::m,
              .max_batter = 3.f * u::m });
        }
        const auto at = terrain::at_elevation (lot.site.center, lot.door);
        m_plots.push_back (
          { at, lot.site.front, lot.design, station != 0, {}, {}, {} });
        // Clear just the surveyed footprint and the street corners. Keep
        // the forest immediately beyond the last row of houses.
        layout.clearings.push_back (
          { at, (lot.site.bay ? 15.f : 13.f) * u::m });
      }
      // A dry green is levelled over its paved cells like a building's
      // plot, short of the railway's corridor. One with a road or water
      // on it keeps the ground as it is.
      for (const auto& [index, site, door, count, design] : pending) {
        if (design != quarters::green)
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
        bool keep_grade = false;
        for (int z = site.row % 2 ? -7 : -6; z < 10 && !keep_grade; ++z)
          for (int x = site.bay < 0 ? -10 : -7; x < (site.bay > 0 ? 10 : 7);
               ++x) {
            const auto middle = point (x, z, .5f * u::m);
            if (corridor (middle, 10.8f * u::m) &&
                (corridor (point (x, z), 9.99f * u::m) ||
                 corridor (point (x + 1, z), 9.99f * u::m) ||
                 corridor (point (x, z + 1), 9.99f * u::m) ||
                 corridor (point (x + 1, z + 1), 9.99f * u::m)))
              continue;
            const auto natural = height (middle);
            if (way (middle, .75f * u::m) ||
                ground.still_water (middle) > natural + .1f * u::m ||
                abs (natural - door) > 2.f * u::m) {
              keep_grade = true;
              break;
            }
            west = std::min (west, x), east = std::max (east, x + 1);
            back = std::min (back, z), front = std::max (front, z + 1);
          }
        if (keep_grade || west > east)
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
      // Give facing terraces a shared road bed. Without this the last
      // foundation owns the crown, leaving a step in the other lane. Fit
      // the longitudinal grade to the natural bank, with room for the
      // batter to meet both thresholds before reaching either doorway.
      for (const auto& lot : pending) {
        const auto& site = lot.site;
        if (site.row % 2 == 0 || lot.design == quarters::green)
          continue;
        const auto mid =
          site.center + moppe::plan (along (site.front, 10.f * u::m));
        const auto across = mid + moppe::plan (along (site.front, 10.f * u::m));
        const auto other =
          std::ranges::find_if (pending, [&] (const Pending& p) {
            return p.design != quarters::green &&
                   length (p.site.center - across) < .1f * u::m;
          });
        if (other == pending.end ())
          continue;
        const auto axis = plan_unit_direction (Vec2 (
          direction_value (site.front)[2], -direction_value (site.front)[0]));
        const auto end = along (axis, 7.f * u::m);
        const auto rise =
          std::clamp (meters_t (height (mid + end) - height (mid - end)),
                      -.84f * u::m,
                      .84f * u::m);
        m_earthworks.add (
          { .center = mid,
            .forward = axis,
            .half_x = 2.f * u::m,
            .half_z = 7.f * u::m,
            .elevation = lot.door + (other->door - lot.door) / 2,
            .along_grade =
              (rise / (14.f * u::m)).numerical_value_in (one) * grade[one],
            .min_batter = 2.5f * u::m,
            .max_batter = 2.5f * u::m });
        if (!site.bay && lot.design < square && other->design < square &&
            abs (other->door - lot.door) < .6f * u::m)
          m_plots[lot.index].crossing = m_plots[other->index].crossing = true;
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
      for (const auto& [index, site, door, count, design] : pending) {
        auto& plot = m_plots[index];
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
                 corridor (point (x1, z1), 9.99f * u::m))) {
              if (lane (x, z))
                plot.complete_lane = false;
              continue;
            }
            // A saturated meadow reports its water table at the surface;
            // pave over it and give way only to standing water.
            if (way (middle, .75f * u::m) ||
                ground.still_water (middle) > height (middle) + .1f * u::m) {
              if (lane (x, z))
                plot.complete_lane = false;
              continue;
            }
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
          if (corridor (p, 10.1f * u::m + room) || way (p, room) ||
              ground.still_water (p) > height (p) + .1f * u::m)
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
          if ((item == linden || item == maple) && z == 6.25f * u::m)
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
        place (lamp, 5.f * m, 6.25f * m, .5f * u::m);
        place (tree, -4.f * m, 6.25f * m, 1.85f * u::m);
        if (design == pitch || design == skatepark || design == hotel) {
          const auto solid = [&] (Dimensions center,
                                  Dimensions size,
                                  DisplayColor,
                                  bool floor = false,
                                  radians_t angle = {}) {
            const auto c = std::cos (radians_value (angle)),
                       s = std::sin (radians_value (angle));
            m_rooms.push_back ({ position (frame.transform_point (
                                   displacement_value (center.value))),
                                 unit_direction (direction_value (left) * c +
                                                 direction_value (up) * s),
                                 unit_direction (direction_value (up) * c -
                                                 direction_value (left) * s),
                                 site.front,
                                 spatial_extent_in_metres (
                                   displacement_value (size.value) * .5f),
                                 floor });
          };
          if (design == hotel)
            guest_floor (solid);
          else {
            sports_hall (design == skatepark, solid);
            continue;
          }
        }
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
        const bool planters = design != church && chance (2);
        if (planters)
          for (meters_t x : { -1.75f * m, 1.75f * m })
            place (planter, x, 5.62f * m, .4f * u::m);
        if (tables) {
          place (cafe, 2.6f * m, 6.2f * m, 1.2f * u::m);
          place (chance (2) ? folk_seated : folk_reader,
                 (2.6f + (chance (2) ? .75f : -.75f)) * m,
                 5.72f * m,
                 .4f * u::m);
        }
        constexpr Item standing[] = {
          folk_coat, folk_dress, folk_jacket, folk_mac
        };
        for (unsigned i = 0, n = life () % 3; i < n; ++i) {
          const auto x = (-5.f + (life () % 100) * .1f) * u::m;
          const auto z = (6.f + (life () % 6) * .1f) * u::m;
          if (abs (x) < 1.35f * m ||
              (planters && abs (x) < 2.8f * m && z < 6.45f * m))
            continue;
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
          place (bicycle, -2.f * m, 6.45f * m, .6f * u::m);
        // Overlapping upright capsules around the facade, leaving the
        // two metre passages between houses open even to a bike.
        for (int x = -5; x <= 5; ++x)
          for (int z = -4; z <= 4; ++z) {
            if ((std::abs (x) < 5 && std::abs (z) < 4) ||
                (z == 4 && std::abs (x) <= 1))
              continue;
            m_colliders.push_back (
              { position (frame.transform_point (Vec3 (
                  x * (design == church ? .8f : 1.05f), -2.5f, z * 1.06f))),
                up,
                designs[design].cornice + 2.f * u::m,
                .87f * u::m });
          }
        // The two banks of counters or pews leave a clear central aisle.
        const auto furniture = design == church ? 2.1f : 2.8f;
        for (auto x : { -furniture, furniture })
          m_rooms.push_back (
            { position (frame.transform_point (Vec3 (x, 1, 0))),
              left,
              up,
              site.front,
              spatial_extent_in_metres (Vec3 (.7f, 1, 2)) });
        m_rooms.push_back (
          { position (frame.transform_point (Vec3 (0, 3.6f, 0))),
            left,
            up,
            site.front,
            spatial_extent_in_metres (
              Vec3 (design == church ? 4 : 6, .35f, 5)) });
        if (design == hall) {
          for (auto x : { -5.5f, -1.5f, 1.5f, 5.5f })
            m_colliders.push_back (
              { position (frame.transform_point (Vec3 (x, -1.3f, 5.65f))),
                up,
                5.f * u::m,
                .3f * u::m });
        }
      }
      // Only complete, paved blocks carry traffic. The rear terrace is
      // 13 metres behind the first, with its own shops facing away.
      for (const auto& lot : pending) {
        const auto& site = lot.site;
        if (site.bay || site.row % 2 || m_plots[lot.index].design >= square)
          continue;
        const auto left = unit_direction (
          cross (direction_value (up), direction_value (site.front)));
        bool paved = true;
        Block block { .shop = lot.index, .drivers = {}, .walkers = {} };
        for (int row : { 0, 1 })
          for (int col : { -1, 0, 1 }) {
            const auto expected =
              site.center + moppe::plan (along (left, col * 14.f * u::m)) -
              moppe::plan (along (site.front, row * 13.f * u::m));
            const auto found =
              std::ranges::find_if (pending, [&] (const auto& candidate) {
                return length (candidate.site.center - expected) < .1f * u::m;
              });
            if (found == pending.end () ||
                abs (found->door - lot.door) > 2.f * u::m ||
                !m_plots[found->index].complete_lane)
              paved = false;
            else if (col == 0)
              block.crossings[row] = m_plots[found->index].crossing;
          }
        if (paved) {
          block.drivers[0].distance = (lot.index % 18) * 1.f * u::m;
          block.drivers[1].distance = (59 + lot.index % 45) * 1.f * u::m;
          for (int i = 0; i < 4; ++i)
            block.walkers[i].distance =
              (9 + 32 * i + lot.index % 18) * 1.f * u::m;
          m_blocks.push_back (block);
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

  std::optional<AlpineCity::Entrance> AlpineCity::arrival () const {
    const auto cafe =
      std::ranges::find (m_plots, quarters::cream, &Plot::design);
    if (cafe == m_plots.end () && m_blocks.empty ())
      return {};
    const auto& shop =
      cafe != m_plots.end () ? *cafe : m_plots[m_blocks.front ().shop];
    return Entrance { moppe::plan (shop.at) +
                        moppe::plan (along (shop.front, 7.4f * u::m)),
                      -shop.front };
  }

  std::optional<AlpineCity::Entrance> AlpineCity::sports_entrance () const {
    if (!m_pitch)
      return {};
    const auto& hall = m_plots[*m_pitch];
    return Entrance { moppe::plan (hall.at) +
                        moppe::plan (along (hall.front, 7.4f * u::m)),
                      -hall.front };
  }

  std::optional<AlpineCity::Entrance> AlpineCity::hotel_entrance () const {
    if (!m_hotel)
      return {};
    const auto& h = m_plots[*m_hotel];
    return Entrance {
      moppe::plan (h.at) + moppe::plan (along (h.front, 7.4f * u::m)), -h.front
    };
  }

  void AlpineCity::hotel_lift (Walker& player, bool sneak) {
    const auto here = room (player.position ());
    if (here != Room::lobby && here != Room::landing && here != Room::vent &&
        here != Room::suite)
      return;
    const auto& h = m_plots[*m_hotel];
    const auto at = terrain::nearest_image (h.at, player.position (), m_period);
    const auto model = model_mesh::body_frame (at, h.front, quarters::up);
    m_hunt = Hunt::idle;
    if (here != Room::lobby) {
      player.spawn (position (model.transform_point (Vec3 (0, .08f, 2.5f))),
                    h.front);
      return;
    }
    if (sneak) {
      m_hunt = Hunt::counting;
      m_search = -8.f * u::s;
      m_seeker = position (model.transform_point (Vec3 (-2.4f, 4.4f, 2.3f)));
      m_seeker_heading = h.front;
    } else
      m_guest = true;
    player.spawn (position (model.transform_point (Vec3 (0, 4.41f, 2.55f))),
                  -h.front);
  }

  std::string AlpineCity::hotel_hint (Room here) const {
    if (here == Room::lobby)
      return m_guest ? "E  My room  /  Shift+E  Hide & seek"
                     : "E  Check in  /  Shift+E  Hide & seek";
    if (m_hunt == Hunt::found || m_hunt == Hunt::hidden)
      return m_hunt == Hunt::found ? "Liv found you!  E  Lobby"
                                   : "You win!  E  Lobby";
    if (m_hunt == Hunt::counting)
      return "Hide!  " +
             std::to_string (int (std::ceil (-seconds_value (m_search)))) +
             "   /   Ctrl + W  Crawl";
    if (m_hunt == Hunt::seeking)
      return (here == Room::vent ? "In vent  /  " : "Liv is looking  /  ") +
             std::to_string (
               int (std::ceil (16.f - seconds_value (m_search)))) +
             " s";
    if (here == Room::landing)
      return "Ctrl + W  Vent   /   E  Lobby";
    if (here == Room::vent)
      return "Crawling   /   W or S";
    return "E  Sleep 8 hours   /   Lift in hall";
  }

  bool AlpineCity::paved (plan_position_t at) const {
    for (const auto& plot : m_plots) {
      const auto center = moppe::plan (plot.at);
      const auto delta = terrain::nearest_image (at, center, m_period) - center;
      if (abs (x_of (delta)) > 15.f * u::m || abs (z_of (delta)) > 15.f * u::m)
        continue;
      const auto f = direction_value (plot.front);
      const auto x = x_of (delta) * f[2] - z_of (delta) * f[0];
      const auto z = x_of (delta) * f[0] + z_of (delta) * f[2];
      if (std::ranges::any_of (plot.flags, [&] (const Flag& tile) {
            return x >= tile.x * u::m && x < (tile.x + 1) * u::m &&
                   z >= tile.z * u::m && z < (tile.z + 1) * u::m;
          }))
        return true;
    }
    return false;
  }

  position_t AlpineCity::sports_camera (position_t feet,
                                        direction_t heading) const {
    const auto& hall = m_plots[*m_pitch];
    const auto at = terrain::nearest_image (hall.at, feet, m_period);
    if (paired ())
      return at_height (moppe::plan (at) +
                          moppe::plan (along (hall.front, 4.35f * u::m)),
                        y_of (at) + 6.f * u::m);
    const auto left = unit_direction (
      cross (direction_value (quarters::up), direction_value (hall.front)));
    // Clip the chase arm against the four outer walls, never the open
    // seam between the bays. Keep its full height through a jump.
    auto distance = 3.f * u::m;
    const auto clip = [&] (direction_t axis, meters_t lo, meters_t hi) {
      const auto v = dot (direction_value (heading), direction_value (axis));
      const meters_t p = quantity_cast<isq::length> (dot (feet - at, axis));
      if (std::abs (v) > .001f)
        distance = std::min (distance, (p - (v > 0 ? lo : hi)) / v);
    };
    clip (left, -6.4f * u::m, 20.4f * u::m);
    clip (hall.front, -4.45f * u::m, 4.45f * u::m);
    return at_height (
      moppe::plan (feet) -
        moppe::plan (along (heading, std::max (distance, meters_t {}))),
      std::min (y_of (feet) + 2.55f * u::m, y_of (at) + 6.f * u::m));
  }

  AlpineCity::Room AlpineCity::room (position_t feet) const {
    for (const auto& shop : m_plots) {
      if (shop.design >= quarters::square ||
          abs (y_of (feet) - y_of (shop.at)) >
            (shop.design == quarters::hotel ? 7.3f : 3.5f) * u::m)
        continue;
      const auto delta =
        terrain::nearest_image (feet, shop.at, m_period) - shop.at;
      if (dot (delta, delta) > 85.f * u::m2)
        continue;
      const auto left = unit_direction (
        cross (direction_value (quarters::up), direction_value (shop.front)));
      const auto z = dot (delta, shop.front);
      const auto x = abs (dot (delta, left));
      if (shop.design == quarters::hotel && x < 4.5f * u::m &&
          abs (z) < 4.f * u::m) {
        if (y_of (delta) < 4.f * u::m)
          return Room::lobby;
        if (z > 1.1f * u::m)
          return Room::landing;
        if (x < .8f * u::m && z > -1.4f * u::m)
          return Room::vent;
        return Room::suite;
      }
      if (x <= 7.f * u::m && abs (z) <= 5.f * u::m) {
        if (shop.design == quarters::pitch)
          return Room::pitch;
        if (shop.design == quarters::skatepark)
          return Room::skatepark;
      }
      if (z >= -5.f * u::m && z < 5.3f * u::m && x < 5.9f * u::m)
        return shop.design == quarters::cream && z < 3.8f * u::m
                 ? Room::pizzeria
                 : Room::shop;
      if (z >= 5.3f * u::m && z < 6.4f * u::m && x < 1.1f * u::m)
        return Room::shop;
    }
    return Room::outside;
  }

  namespace {
    // The two straight runs of a half-block joined by quarter circles.
    // A smaller turn radius traces the pavement inside the same kerb.
    struct Circuit {
      meters_t radius;
      static constexpr auto wide = 40.f * u::m, short_side = 25.f * u::m;
      meters_t half () const {
        return wide + short_side + radius * std::numbers::pi_v<float>;
      }
      struct Place {
        position_t at;
        direction_t forward;
        bool turning;
      };
      Place sample (position_t shop, direction_t front, meters_t s) const {
        if (s >= 2 * half ())
          s -= 2 * half ();
        const auto left = unit_direction (
          cross (direction_value (quarters::up), direction_value (front)));
        const auto turn = .5f * std::numbers::pi_v<float> * radius;
        const int sign = s < half () ? 1 : -1;
        if (sign < 0)
          s -= half ();
        auto x = wide / 2, z = short_side / 2;
        radians_t angle {};
        bool corner = false;
        if (s < wide)
          x -= s;
        else if (s < wide + turn) {
          x = -x;
          angle = meters_value (s - wide) / meters_value (radius) * u::rad;
          corner = true;
        } else {
          x = -x;
          const auto along_side = s - wide - turn;
          z -= std::min (short_side, along_side);
          angle = 90.f * u::deg;
          if (along_side > short_side) {
            angle += meters_value (along_side - short_side) /
                     meters_value (radius) * u::rad;
            corner = true;
          }
        }
        const auto c = libm::cos (angle), t = libm::sin (angle);
        const auto offset =
          along (left, sign * (x - radius * t)) +
          along (front, sign * (z + radius * c) - 6.5f * u::m);
        return { shop + quantity_cast<isq::position_vector> (offset),
                 unit_direction (
                   (direction_value (left) * c + direction_value (front) * t) *
                   float (-sign)),
                 corner };
      }
    };
    constexpr Circuit street { 3.f * u::m }, pavement { 1.45f * u::m };

    CarPose street_car (const WorldGround& ground,
                        const Circuit::Place& p,
                        meters_t distance,
                        bool jeep) {
      const auto radius = (jeep ? .39f : .33f) * u::m;
      const auto axle = [&] (meters_t d) {
        return ground.on_ground (moppe::plan (p.at) +
                                   moppe::plan (along (p.forward, d)),
                                 radius + .11f * u::m);
      };
      const auto front = axle (1.25f * u::m), back = axle (-1.25f * u::m);
      CarPose car;
      car.position = back + (front - back) * .5f;
      car.forward =
        direction_of (quantity_cast<isq::displacement> (front - back));
      car.wheel_spin = meters_value (distance) / meters_value (radius) * u::rad;
      car.steer = (p.turning ? .53f : 0.f) * u::rad;
      return car;
    }
  }

  const char* AlpineCity::conversation () const {
    if (!m_neighbour)
      return nullptr;
    return m_chat_time > seconds_t {} ? m_reply : "E   Say hello";
  }

  void AlpineCity::talk () {
    if (!m_neighbour)
      return;
    if (m_chat_time > seconds_t {}) {
      const auto& plot = m_plots[m_neighbour->plot];
      m_reply = plot.design == quarters::cream ? "Try the mushroom pizza!"
                : plot.alstad                  ? "Take the train to Sundköping."
                                               : "The train stops in Ålstad.";
    }
    m_chat_time = 5.f * u::s;
  }

  bool AlpineCity::in_reach (position_t feet) const {
    if (!m_pitch || scored () || room (feet) != Room::pitch)
      return false;
    const auto& hall = m_plots[*m_pitch];
    const auto left = unit_direction (
      cross (direction_value (quarters::up), direction_value (hall.front)));
    const auto delta =
      terrain::nearest_image (feet, hall.at, m_period) - hall.at;
    const meters_t dx =
      quantity_cast<isq::length> (dot (delta, left)) - m_ball_x;
    const meters_t dz =
      quantity_cast<isq::length> (dot (delta, hall.front)) - m_ball_z;
    return hypot (dx, dz) <= 1.35f * u::m && abs (y_of (delta)) <= .65f * u::m;
  }

  namespace {
    constexpr auto pass_buffer = .28f * u::s;
    constexpr auto goal_time = 1.4f * u::s;
    constexpr auto leaf_time = 5.f * u::s;
  }

  void AlpineCity::reset_pitch () {
    m_ball_x = m_ball_z = {};
    m_roll_x = m_roll_z = {};
    m_rival = {};
    m_pair = {};
    m_goals = m_conceded = 0;
    m_goal_time = {};
  }

  PitchSignal
  AlpineCity::share_pitch (std::uint64_t me,
                           position_t feet,
                           std::span<const CompanionSnapshot> peers) {
    // Both machines pick the same two boots regardless of arrival order.
    const CompanionSnapshot* other = nullptr;
    int ahead = 0;
    if (m_pitch && room (feet) == Room::pitch)
      for (const auto& peer : peers) {
        if (peer.run || !peer.walker || peer.mode != Doing::on_foot () ||
            room (peer.walker->position) != Room::pitch)
          continue;
        ahead += peer.player < me;
        if (!other || peer.player < other->player)
          other = &peer;
      }
    if (ahead > 1)
      other = nullptr;
    const auto partner = other ? other->player : 0;
    if (partner != m_pair.partner) {
      reset_pitch ();
      m_pair.active = partner != 0;
      m_pair.partner = partner;
      m_pair.guest = partner && partner < me;
    }
    if (!other)
      return {};
    const auto& signal = other->pitch;
    if (m_pair.guest) {
      if (signal.partner == me) {
        m_ball_x = signal.x;
        m_ball_z = signal.z;
        m_goals = signal.goals;
        m_goal_time = signal.goal;
        m_pair.leaves = signal.leaves;
      }
      return { .partner = partner, .kicks = m_pair.kicks };
    }
    const auto& hall = m_plots[*m_pitch];
    const auto left = unit_direction (
      cross (direction_value (quarters::up), direction_value (hall.front)));
    const auto delta =
      terrain::nearest_image (other->walker->position, hall.at, m_period) -
      hall.at;
    m_rival.x = quantity_cast<isq::length> (dot (delta, left));
    m_rival.z = quantity_cast<isq::length> (dot (delta, hall.front));
    // Repeated packets carry the same kick until the next press.
    if (signal.partner == me && signal.kicks != m_pair.kicks) {
      m_pair.kicks = signal.kicks;
      if (!scored ())
        m_pair.second = pass_buffer;
    }
    return { .partner = partner,
             .goals = std::uint32_t (m_goals),
             .x = m_ball_x,
             .z = m_ball_z,
             .goal = m_goal_time,
             .leaves = m_pair.leaves };
  }

  bool AlpineCity::partner_key (platform::Key key, bool down) {
    using platform::Key;
    if (online ())
      return false;
    if (!paired ()) {
      if (!m_pitch || key != Key::Enter || !down)
        return false;
      m_pair.active = true;
      return true;
    }
    switch (key) {
    case Key::Backspace:
      if (down)
        m_pair = {};
      break;
    case Key::Left:
      m_pair.left = down;
      break;
    case Key::Right:
      m_pair.right = down;
      break;
    case Key::Up:
      m_pair.up = down;
      break;
    case Key::Down:
      m_pair.down = down;
      break;
    case Key::Enter:
      if (down && !scored ())
        m_pair.second = pass_buffer;
      break;
    default:
      return false;
    }
    return true;
  }

  bool AlpineCity::kick (position_t feet, direction_t heading) {
    if (paired () && !scored () && room (feet) == Room::pitch) {
      if (m_pair.guest)
        ++m_pair.kicks;
      else
        m_pair.first = pass_buffer;
      return true;
    }
    if (!in_reach (feet))
      return false;
    const auto& hall = m_plots[*m_pitch];
    const auto left = unit_direction (
      cross (direction_value (quarters::up), direction_value (hall.front)));
    m_roll_x = dot (direction_value (heading), direction_value (left)) * 9.f *
               u::m / u::s;
    m_roll_z = dot (direction_value (heading), direction_value (hall.front)) *
               9.f * u::m / u::s;
    m_rival.kickoff = {};
    m_rival.reaction = .24f * u::s;
    m_rival.touch = {};
    return true;
  }

  void AlpineCity::step_pitch (seconds_t dt, position_t traveller, Room where) {
    auto& rival = m_rival;
    rival.speed = {};
    m_pair.leaves = std::max (seconds_t {}, m_pair.leaves - dt);
    if (paired ()) {
      auto& pair = m_pair;
      const auto x = pair.right - pair.left, z = pair.down - pair.up;
      if (x || z) {
        const auto stride =
          3.6f * u::m / u::s * dt / std::hypot (float (x), float (z));
        const auto tx =
          std::clamp (rival.x + stride * x, -5.f * u::m, 5.f * u::m);
        const auto tz =
          std::clamp (rival.z + stride * z, -3.4f * u::m, 3.4f * u::m);
        const auto travel = hypot (tx - rival.x, tz - rival.z);
        rival.speed = travel / dt;
        rival.travel += travel;
        rival.x = tx;
        rival.z = tz;
        rival.facing = std::atan2 (float (z), -float (x)) * u::rad;
      } else
        rival.facing = std::atan2 (meters_value (m_ball_z - rival.z),
                                   meters_value (rival.x - m_ball_x)) *
                       u::rad;

      const auto& hall = m_plots[*m_pitch];
      const auto left = unit_direction (
        cross (direction_value (quarters::up), direction_value (hall.front)));
      const auto delta =
        terrain::nearest_image (traveller, hall.at, m_period) - hall.at;
      const meters_t px = quantity_cast<isq::length> (dot (delta, left));
      const meters_t pz = quantity_cast<isq::length> (dot (delta, hall.front));
      const auto a = hypot (px - m_ball_x, pz - m_ball_z);
      const auto b = hypot (rival.x - m_ball_x, rival.z - m_ball_z);
      // A soft trap leaves time to look up. Either boot can start the
      // move; the other gets the finish, even on a first-time volley.
      if (!pair.shot && pair.passer != Pair::none) {
        const auto gap = pair.passer == Pair::player ? b : a;
        constexpr auto toes = .4f * u::m;
        constexpr auto cushion = .85f * u::m;
        if (gap <= toes)
          m_roll_x = m_roll_z = {};
        else if (gap < cushion) {
          // Receive a pass at the boot, not at the edge of a reach
          // circle. Keep its direction and never accelerate a slow pass.
          const auto roll = libm::hypot (m_roll_x, m_roll_z);
          const auto limit = (gap - toes) * (14.f / u::s) + .45f * u::m / u::s;
          if (roll > limit) {
            m_roll_x *= scalar_value (limit / roll);
            m_roll_z *= scalar_value (limit / roll);
          }
        }
      }
      const bool first = pair.first > seconds_t {} && a <= 1.35f * u::m;
      const bool second = pair.second > seconds_t {} && b <= 1.35f * u::m;
      if (!scored () && (first || second)) {
        const bool you = first && (!second || a <= b);
        const auto boot = you ? Pair::player : Pair::alex;
        pair.shot = pair.passer != Pair::none && pair.passer != boot;
        const auto dx = (pair.shot ? 5.6f * u::m
                         : you     ? rival.x
                                   : px) -
                        m_ball_x;
        const auto dz = (pair.shot ? meters_t {}
                         : you     ? rival.z
                                   : pz) -
                        m_ball_z;
        const auto rate = (pair.shot ? 11.f : 8.f) * u::m / u::s /
                          std::max (.01f * u::m, hypot (dx, dz));
        m_roll_x = dx * rate;
        m_roll_z = dz * rate;
        pair.passer = boot;
        (you ? pair.first : pair.second) = {};
      }
      pair.first = std::max (seconds_t {}, pair.first - dt);
      pair.second = std::max (seconds_t {}, pair.second - dt);
    } else if (where == Room::pitch && !scored ()) {
      const auto& hall = m_plots[*m_pitch];
      const auto left = unit_direction (
        cross (direction_value (quarters::up), direction_value (hall.front)));
      const auto player =
        terrain::nearest_image (traveller, hall.at, m_period) - hall.at;
      const meters_t px = quantity_cast<isq::length> (dot (player, left));
      const meters_t pz = quantity_cast<isq::length> (dot (player, hall.front));
      rival.kickoff -= dt;
      rival.touch -= dt;
      rival.reaction -= dt;
      const auto gap = hypot (m_ball_x - rival.x, m_ball_z - rival.z);
      const auto pressure = hypot (m_ball_x - px, m_ball_z - pz);
      // Guard the shooting lane while the player controls the ball. Cut
      // across a loose ball's path rather than following it from behind.
      const bool waiting =
        rival.kickoff > seconds_t {} || rival.reaction > seconds_t {};
      const bool guard = pressure < 1.35f * u::m && m_roll_x == speed_t {} &&
                         m_roll_z == speed_t {};
      const auto lead = std::min (.38f * u::s, gap / (5.f * u::m / u::s));
      const auto tx =
        std::clamp (m_ball_x + (guard ? 1.75f * u::m : m_roll_x * lead),
                    -5.f * u::m,
                    5.f * u::m);
      const auto tz =
        std::clamp (guard ? m_ball_z * .6f : m_ball_z + m_roll_z * lead,
                    -3.4f * u::m,
                    3.4f * u::m);
      const auto distance = hypot (tx - rival.x, tz - rival.z);
      if (!waiting && distance > .05f * u::m) {
        rival.speed =
          std::min (distance / dt, (guard ? 2.4f : 3.65f) * u::m / u::s);
        const auto stride = rival.speed * dt;
        rival.travel += stride;
        rival.facing = std::atan2 (meters_value (tz - rival.z),
                                   meters_value (rival.x - tx)) *
                       u::rad;
        rival.x +=
          (tx - rival.x) * (stride / distance).numerical_value_in (one);
        rival.z +=
          (tz - rival.z) * (stride / distance).numerical_value_in (one);
      } else if (gap > .05f * u::m)
        rival.facing = std::atan2 (meters_value (m_ball_z - rival.z),
                                   meters_value (rival.x - m_ball_x)) *
                       u::rad;
      if (!waiting && rival.touch <= seconds_t {} && gap < .72f * u::m) {
        // Push into space away from the defender, then pick the open
        // corner. Each touch commits the striker for half a second.
        const auto side = pz >= m_ball_z ? -1.f : 1.f;
        const bool shoot = m_ball_x < -.8f * u::m;
        const auto dx = shoot ? -5.5f * u::m - m_ball_x : -1.7f * u::m;
        const auto dz = shoot ? side * .68f * u::m - m_ball_z
                              : std::clamp (m_ball_z + side * 1.1f * u::m,
                                            -2.4f * u::m,
                                            2.4f * u::m) -
                                  m_ball_z;
        const auto rate = (shoot ? 8.4f : 3.8f) * u::m / u::s /
                          std::max (.01f * u::m, hypot (dx, dz));
        m_roll_x = dx * rate;
        m_roll_z = dz * rate;
        rival.touch = .55f * u::s;
      }
    }
    if (scored ()) {
      m_goal_time = std::max (seconds_t {}, m_goal_time - dt);
      if (!scored ()) {
        m_ball_x = m_ball_z = {};
        if (!paired ())
          rival = {};
        m_pair.passer = Pair::none;
        m_pair.shot = false;
      }
    } else if (m_roll_x != speed_t {} || m_roll_z != speed_t {}) {
      constexpr damping_t drag = .82f / u::s;
      constexpr auto rebound = .68f * proportion[one];
      constexpr auto stop = .03f * u::m / u::s;
      constexpr auto end = 5.5f * u::m;
      constexpr auto mouth = .98f * u::m;
      // Integrate the decaying speed. Both axes lose the same fraction,
      // so the line to the end wall is straight until the first bounce.
      const auto keep = decay (drag, dt);
      const seconds_t travel = (1.f - keep.numerical_value_in (one)) / drag;
      const auto x = m_ball_x + m_roll_x * travel;
      if (abs (x) >= end && m_roll_x != speed_t {} &&
          (!paired () || m_pair.shot)) {
        const auto line = x > meters_t {} ? end : -end;
        const auto z = m_ball_z + m_roll_z * ((line - m_ball_x) / m_roll_x);
        if (abs (z) < mouth) {
          m_ball_x = line;
          m_ball_z = z;
          if (m_ball_x > meters_t {}) {
            m_pair.leaves = leaf_time;
            ++m_goals;
          } else
            ++m_conceded;
          m_roll_x = m_roll_z = {};
          m_goal_time = goal_time;
          return;
        }
      }
      // A substep covers at most 10 cm. Reflect the unused distance
      // on each axis, including both axes at a corner.
      const auto advance = [&] (meters_t& p, speed_t& v, meters_t limit) {
        p += v * travel;
        v = portion (v, keep);
        if (abs (p) >= limit) {
          const auto wall = p > meters_t {} ? limit : -limit;
          p = wall - portion (p - wall, rebound);
          v = -portion (v, rebound);
        }
        if (abs (v) < stop)
          v = {};
      };
      advance (m_ball_x, m_roll_x, end);
      advance (m_ball_z, m_roll_z, 3.55f * u::m);
    }
  }

  void AlpineCity::step (seconds_t dt,
                         const WorldGround& ground,
                         position_t traveller,
                         hours_t hour,
                         proportion_t wetness,
                         bool on_foot) {
    m_cars.clear ();
    const auto where = on_foot ? room (traveller) : Room::outside;
    if (m_hunt != Hunt::idle && on_foot) {
      if (where != Room::suite && where != Room::landing && where != Room::vent)
        m_hunt = Hunt::idle;
      else if (m_hunt == Hunt::counting || m_hunt == Hunt::seeking) {
        m_search += dt;
        if (m_search >= seconds_t {}) {
          m_hunt = Hunt::seeking;
          const auto& h = m_plots[*m_hotel];
          const auto at = terrain::nearest_image (h.at, traveller, m_period);
          const auto model = model_mesh::body_frame (at, h.front, quarters::up);
          // Walk the hall and check both beds through the side doors.
          // The duct is too low for the seeker. Walls block the sight line.
          const bool left = m_search < 8.f * u::s;
          const seconds_t phase =
            left ? m_search : std::min (8.f * u::s, m_search - 8.f * u::s);
          const meters_t x =
            (left ? -1 : 1) *
            (2.4f * u::m -
             2.4f * u::m / u::s * std::max (seconds_t {}, phase - 6.f * u::s));
          const meters_t z =
            2.3f * u::m -
            1.4f * u::m / u::s *
              std::max (seconds_t {}, 3.f * u::s - abs (phase - 3.f * u::s));
          const auto next = position (model.transform_point (
            Vec3 (meters_value (x), 4.4f, meters_value (z))));
          if ((next - m_seeker).magnitude () > .001f * u::m)
            m_seeker_heading = unit_direction (
              normalized (displacement_value (next - m_seeker)));
          m_seeker = next;
          const auto delta =
            terrain::nearest_image (traveller, next, m_period) - next;
          const auto range = delta.magnitude ();
          const auto eye = displacement (Vec3 (0, 1.48f, 0));
          if (where != Room::vent && range < 5.f * u::m &&
              (range < 1.1f * u::m ||
               dot (delta, m_seeker_heading) > range * .38f) &&
              ground.trunks.cast_mover (next, eye, eye, .025f * u::m, delta) >=
                1.f * proportion[one])
            m_hunt = Hunt::found;
          else if (m_search >= 16.f * u::s)
            m_hunt = Hunt::hidden;
        }
      }
    }
    on_foot = on_foot && where == Room::outside;
    if (where != Room::pitch) {
      if (online ())
        reset_pitch ();
      else
        m_pair = {};
    }
    if (!m_pair.guest && (where == Room::pitch || scored () ||
                          m_roll_x != speed_t {} || m_roll_z != speed_t {}))
      mov::in_substeps (
        dt, [&] (seconds_t h) { step_pitch (h, traveller, where); });
    else
      m_rival.speed = {};
    m_chat_time = std::max (seconds_t {}, m_chat_time - dt);
    std::optional<Neighbour> nearest;
    auto reach = 2.3f * u::m;
    const auto consider = [&] (Neighbour who, position_t feet) {
      const auto distance = (feet - traveller).magnitude ();
      if (m_chat_time > seconds_t {} && m_neighbour == who &&
          distance < 3.f * u::m) {
        nearest = who;
        reach = {};
      } else if (distance < reach) {
        nearest = who;
        reach = distance;
      }
    };
    if (on_foot) {
      for (std::size_t i = 0; i < m_plots.size (); ++i) {
        const auto& plot = m_plots[i];
        const auto at = terrain::nearest_image (plot.at, traveller, m_period);
        if ((at - traveller).magnitude () > 13.f * u::m)
          continue;
        const auto frame =
          model_mesh::body_frame (at, plot.front, quarters::up);
        for (std::size_t j = 0; j < plot.fixtures.size (); ++j) {
          const auto& f = plot.fixtures[j];
          if (f.item >= folk_coat && f.item <= folk_reader)
            consider (
              { i, int (j) },
              position ((frame * f.pose).transform_point (Vec3 (0, 0, 0))));
        }
      }
    }
    for (auto& block : m_blocks) {
      const auto& shop = m_plots[block.shop];
      const auto at = terrain::nearest_image (shop.at, traveller, m_period);
      if (length (moppe::plan (at) - moppe::plan (traveller)) > 220.f * u::m)
        continue;
      const auto start = (6.f + (block.shop % 5) * .3f) * u::h;
      block.outside =
        hour < start || hour > start + 15.f * u::h                        ? 0
        : wetness > .65f * proportion[one]                                ? 1
        : hour < 9.f * u::h || (hour > 16.f * u::h && hour < 19.f * u::h) ? 4
                                                                          : 3;
      const auto advance = [&] (Driver& actor,
                                const Circuit& route,
                                speed_t pace) {
        const auto p = route.sample (at, shop.front, actor.distance);
        const auto delta = traveller - p.at;
        const meters_t ahead =
          quantity_cast<isq::length> (dot (delta, p.forward));
        const auto across = unit_direction (
          cross (direction_value (quarters::up), direction_value (p.forward)));
        const meters_t side = quantity_cast<isq::length> (dot (delta, across));
        const bool car = &route == &street;
        // Yield from either lane while a traveller is on the zebra,
        // without stopping for someone walking parallel on the kerb.
        const bool rear = actor.distance >= route.half ();
        const auto run = rear ? actor.distance - route.half () : actor.distance;
        const bool zebra = car && block.crossings[rear] &&
                           run <= Circuit::wide / 2 &&
                           abs (run + ahead - Circuit::wide / 2) <= 1.f * u::m;
        if (!car) {
          radians_t look {};
          if (ahead > -.4f * u::m && ahead < 4.f * u::m &&
              abs (side) < 3.f * u::m && abs (y_of (delta)) < 2.f * u::m)
            look =
              std::clamp (libm::atan2 (side, std::max (.25f * u::m, ahead)),
                          -.95f * u::rad,
                          .95f * u::rad);
          actor.glance +=
            (look - actor.glance) *
            smoothing_alpha (6.f / u::s, dt).numerical_value_in (one);
        }
        if (ahead >= meters_t {} &&
            (abs (side) < (car ? 1.6f : .65f) * u::m ||
             (zebra && abs (side - 1.f * u::m) < 2.f * u::m)) &&
            abs (y_of (traveller) - y_of (at)) < 6.f * u::m)
          pace = std::min (
            pace,
            std::max (meters_t {}, ahead - (car ? 3.6f : .9f) * u::m) /
              (1.f * u::s));
        if (car && (p.turning ||
                    route.sample (at, shop.front, actor.distance + 4.f * u::m)
                      .turning))
          pace = std::min (pace, 2.3f * u::m / u::s);
        actor.braking = pace < actor.speed || pace < .1f * u::m / u::s;
        actor.speed += std::clamp (pace - actor.speed,
                                   -5.f * u::m / u::s / u::s * dt,
                                   1.8f * u::m / u::s / u::s * dt);
        actor.distance += actor.speed * dt;
        if (actor.distance >= 2 * route.half ())
          actor.distance -= 2 * route.half ();
      };
      for (int i = 0; i < 2; ++i) {
        auto& car = block.drivers[i];
        auto gap = block.drivers[1 - i].distance - car.distance;
        if (gap < meters_t {})
          gap += 2 * street.half ();
        const auto desired = (i ? 5.6f : 6.6f) *
                             (1.f - .32f * wetness.numerical_value_in (one)) *
                             u::m / u::s;
        advance (
          car,
          street,
          std::min (desired,
                    std::max (meters_t {}, gap - 6.f * u::m) / (1.4f * u::s)));
        const auto p = street.sample (at, shop.front, car.distance);
        if (length (moppe::plan (p.at) - moppe::plan (traveller)) <
            60.f * u::m) {
          const bool jeep = (block.shop + i) % 2;
          const auto kind = jeep ? Machine::jeep : Machine::caddy;
          const auto pose = street_car (ground, p, car.distance, jeep);
          m_cars.push_back (
            { .machine = kind,
              .position = pose.position,
              .forward = pose.forward,
              .velocity = velocity (direction_value (pose.forward) *
                                    car.speed.numerical_value_in (u::m / u::s)),
              .mass = 1450.f * u::kg,
              .bumpers = machine_kind (kind).bumpers });
        }
      }
      for (int i = 0; i < block.outside; ++i) {
        auto& walker = block.walkers[i];
        const Neighbour who { block.shop, -1 - i };
        if (on_foot) {
          const auto p = pavement.sample (at, shop.front, walker.distance);
          if (length (moppe::plan (p.at) - moppe::plan (traveller)) <
              3.f * u::m)
            consider (who, ground.on_ground (moppe::plan (p.at), .11f * u::m));
        }
        if (m_chat_time > seconds_t {} && nearest == who &&
            m_neighbour == who) {
          walker.speed = {};
          continue;
        }
        auto gap =
          block.walkers[(i + 1) % block.outside].distance - walker.distance;
        if (gap <= meters_t {})
          gap += 2 * pavement.half ();
        advance (
          walker,
          pavement,
          std::min ((1.16f + .1f * i) * u::m / u::s,
                    std::max (meters_t {}, gap - 1.1f * u::m) / (1.f * u::s)));
      }
    }
    if (nearest != m_neighbour)
      m_chat_time = {};
    m_neighbour = nearest;
    if (nearest && m_chat_time == seconds_t {}) {
      m_reply = wetness > .65f * proportion[one]
                  ? "Hej! Found shelter?   E   Tips"
                : hour < 10.f * u::h  ? "Morning!   E   Local tips"
                : hour >= 18.f * u::h ? "Evening!   E   Local tips"
                : nearest->slot < 0   ? "Hej! Out walking?   E   Tips"
                                      : "Hej! New here?   E   Tips";
    }
  }

  void AlpineCity::illuminate (SceneLights& lights,
                               const FrameView& frame,
                               const WorldGround& ground,
                               const CityStyle& style) const {
    const auto eye = frame.camera.position;
    if (m_hotel) {
      const auto& h = m_plots[*m_hotel];
      const auto at = terrain::nearest_image (h.at, eye, m_period);
      if ((at - eye).magnitude () < 12.f * u::m) {
        const auto model = model_mesh::body_frame (at, h.front, quarters::up);
        for (meters_t x : { -2.4f * u::m, 2.4f * u::m })
          lights.add ({ .source = position (model.transform_point (
                          Vec3 (meters_value (x), 7.f, 0))),
                        .axis = -quarters::up,
                        .reach = 5.f * u::m,
                        .color = { 1.f, .82f, .64f },
                        .shape = render::LocalLight::Shape::pendant,
                        .intensity = 4.f * scale_factor[one],
                        .lens = false });
      }
    }
    const auto dusk =
      1.f -
      smoothstep (.16f, .55f, frame.lighting.daylight.numerical_value_in (one));
    if (m_pitch) {
      const auto& hall = m_plots[*m_pitch];
      const auto at = terrain::nearest_image (hall.at, eye, m_period);
      if ((at - eye).magnitude () < 38.f * u::m) {
        const auto model =
          model_mesh::body_frame (at, hall.front, quarters::up);
        const auto amber =
          std::sin (std::numbers::pi_v<float> *
                    (m_pair.leaves / leaf_time).numerical_value_in (one));
        for (int x : { -3, 3, 11, 17 })
          lights.add (
            { .source = position (model.transform_point (Vec3 (x, 5.7f, 0))),
              .axis = -quarters::up,
              .reach = 10.f * u::m,
              .color = { 1.f, .94f - .42f * amber, .84f - .7f * amber },
              .shape = render::LocalLight::Shape::pendant,
              .intensity =
                ((paired () ? 19.f : 5.f) + 16.f * amber) * scale_factor[one],
              .lens = false });
      }
    }
    if (dusk > 0.f) {
      for (const auto& plot : m_plots) {
        const auto at = terrain::nearest_image (plot.at, eye, m_period);
        const auto distance = (at - eye).magnitude ();
        if (distance > 85.f * u::m)
          continue;
        const auto model =
          model_mesh::body_frame (at, plot.front, quarters::up);
        const auto fade =
          dusk * (1.f - smoothstep (60.f, 85.f, meters_value (distance)));
        for (const auto& fixture : plot.fixtures) {
          if (fixture.item != lamp)
            continue;
          const auto bulb =
            (model * fixture.pose).transform_point (Vec3 (0, 3.8f, 0));
          lights.add ({ .source = position (bulb),
                        .axis = -quarters::up,
                        .reach = 10.f * u::m,
                        .color = style.active[CityStyle::lights]
                                   ? DisplayColor (.44f, .79f, 1.f)
                                   : DisplayColor (1.f, .79f, .51f),
                        .shape = render::LocalLight::Shape::pendant,
                        .intensity = 4.5f * fade * scale_factor[one],
                        .lens = false });
        }
        if (plot.design >= quarters::pitch || distance > 30.f * u::m)
          continue;
        // Hang the light at the same four shades as the shop model.
        const auto aisle =
          (plot.design == quarters::church ? 2.1f : 2.8f) * u::m;
        for (auto x : { -aisle, aisle })
          for (auto z : { -1.5f * u::m, 1.5f * u::m })
            lights.add (
              { .source = position (model.transform_point (
                  Vec3 (meters_value (x), 2.68f, meters_value (z)))),
                .axis = -quarters::up,
                .reach = 4.4f * u::m,
                .color = { 2.f, 1.6f, 1.12f },
                .shape = render::LocalLight::Shape::pendant,
                .intensity =
                  dusk *
                  (1.f - smoothstep (20.f, 30.f, meters_value (distance))) *
                  scale_factor[one],
                .lens = false });
      }
    }
    for (const auto& block : m_blocks) {
      const auto& shop = m_plots[block.shop];
      const auto at = terrain::nearest_image (shop.at, eye, m_period);
      if (length (moppe::plan (at) - moppe::plan (eye)) > 88.f * u::m)
        continue;
      for (int i = 0; i < 2; ++i) {
        const auto& driver = block.drivers[i];
        const auto p = street.sample (at, shop.front, driver.distance);
        const bool jeep = (block.shop + i) % 2;
        const bool turn =
          p.turning ||
          street.sample (at, shop.front, driver.distance + 4.f * u::m).turning;
        const auto phase =
          seconds_value (frame.environment.time) + .13f * (block.shop % 5 + i);
        lights.add_city_car (
          jeep ? Machine::jeep : Machine::caddy,
          street_car (ground, p, driver.distance, jeep),
          { .brake = driver.braking,
            .right = turn && std::fmod (phase, .68f) < .34f });
      }
    }
  }

  void AlpineCity::draw_streets (render::Renderer& r,
                                 render::DrawList& dl,
                                 const WorldGround& ground,
                                 const Walker* player,
                                 position_t camera,
                                 seconds_t time) const {
    if (m_hunt != Hunt::idle &&
        (camera - m_seeker).magnitude () < 12.f * u::m) {
      WalkerPose liv;
      liv.position = m_seeker;
      liv.heading = m_seeker_heading;
      if (m_hunt == Hunt::seeking) {
        liv.stride_speed = 1.4f * u::m / u::s;
        liv.stride_phase =
          std::fmod (seconds_value (m_search), 1.f) * proportion[one];
      }
      const figure::ScopedStream seeker (r, 0x89ff0001u, time);
      render_walker (dl, liv, time, {}, Outfit::berry_jacket);
    }
    if (m_pitch) {
      const auto& hall = m_plots[*m_pitch];
      const auto at = terrain::nearest_image (hall.at, camera, m_period);
      if ((at - camera).magnitude () < 45.f * u::m) {
        const auto model =
          model_mesh::body_frame (at, hall.front, quarters::up);
        const auto axis =
          cross (direction_value (quarters::up), direction_value (hall.front));
        const auto yaw = radians_value (m_rival.facing);
        WalkerPose opponent;
        opponent.position = position (model.transform_point (
          Vec3 (meters_value (m_rival.x), .08f, meters_value (m_rival.z))));
        opponent.heading =
          unit_direction (direction_value (hall.front) * std::sin (yaw) -
                          axis * std::cos (yaw));
        opponent.stride_speed = m_rival.speed;
        opponent.velocity = velocity (direction_value (opponent.heading) *
                                      speed_value (m_rival.speed));
        opponent.stride_phase =
          std::fmod (meters_value (m_rival.travel) / 1.65f, 1.f) *
          proportion[one];
        const figure::ScopedStream striker (r, 0x89ff0000u, time);
        if (!online ())
          render_walker (dl, opponent, time, {}, Outfit::ochre_jacket);
        dl.push ();
        dl.mult (model);
        const auto ball_height = paired () ? .25f * u::m : .19f * u::m;
        dl.translate (displacement (m_ball_x, ball_height, m_ball_z));
        if (!paired () && player && !player->boarding () &&
            in_reach (player->position ())) {
          const auto f = direction_value (hall.front);
          const auto heading = direction_value (player->heading ());
          const auto dx =
            dot (heading, cross (direction_value (quarters::up), f));
          const auto dz = dot (heading, f);
          dl.color (1, .81f, .15f);
          for (int i = 1; i <= 14; ++i) {
            const auto d = .32f * i * u::m;
            if (abs (m_ball_x + dx * d) > 5.5f * u::m ||
                abs (m_ball_z + dz * d) > 3.55f * u::m)
              break;
            dl.push ();
            dl.translate (displacement (dx * d, -.09f * u::m, dz * d));
            dl.sphere (.042f * u::m, 8, 5);
            dl.pop ();
          }
        }
        dl.pop ();
        if (m_items[football]) {
          // Keep the crossing on the wire. Both players see the same
          // run into the net and short rebound from the shared clock.
          auto x = m_ball_x;
          if (scored ()) {
            const auto t = goal_time - m_goal_time;
            const auto depth = .39f * u::m *
                               (1 - std::exp (-10.f * seconds_value (t)) *
                                      libm::cos (t * (15.f * u::rad / u::s)));
            x += x > meters_t {} ? depth : -depth;
          }
          // Give the moving panels their own history, or the temporal
          // resolve blends a fast pass into the stationary green floor.
          const auto scale = paired () ? 1.55f : 1.f;
          r.draw_mesh (
            *m_items[football],
            model *
              Mat4::translation ({ meters_value (x),
                                   meters_value (ball_height),
                                   meters_value (m_ball_z) }) *
              Mat4::rotation (meters_value (x) * -9.f * u::rad, { 0, 0, 1 }) *
              Mat4::rotation (meters_value (m_ball_z) * 9.f * u::rad,
                              { 1, 0, 0 }) *
              Mat4::scaling ({ scale, scale, scale }),
            0x89ff0002u);
        }
        if (autumn () && m_items[leaf]) {
          // A draught from the door turns the leaves once before they land.
          const auto age = leaf_time - m_pair.leaves;
          for (int i = 0; i < 88; ++i) {
            const auto t = age - (i * 17 % 43) * .027f * u::s;
            if (t <= seconds_t {})
              continue;
            const auto duration = (2.7f + (i % 9) * .11f) * u::s;
            const auto fall = std::min (t, duration);
            const auto phase = i * 2.4f * u::rad + fall * (3.f * u::rad / u::s);
            const auto size =
              smoothstep (0.f, .3f, seconds_value (t)) *
              smoothstep (0.f, .6f, seconds_value (m_pair.leaves));
            const meters_t height =
              (duration - fall) * (4.6f * u::m / duration);
            const auto sway = std::sin (radians_value (phase));
            const auto p =
              displacement (((i * 37 % 89) * .125f - 6.f + .4f * sway) * u::m +
                              .35f * u::m / u::s * fall,
                            .104f * u::m + height,
                            ((i * 13 % 71) * .092f - 3.f +
                             .4f * std::cos (radians_value (phase))) *
                              u::m);
            r.draw_mesh (
              *m_items[leaf],
              model * Mat4::translation (displacement_value (p)) *
                Mat4::rotation (phase, { 0, 1, 0 }) *
                Mat4::rotation (sway * std::min (meters_value (height), 1.f) *
                                  u::rad,
                                { 1, 0, 0 }) *
                Mat4::scaling ({ size, size, size }),
              0x89ff0100u + i);
          }
        }
      }
    }
    for (const auto& block : m_blocks) {
      const auto& shop = m_plots[block.shop];
      const auto at = terrain::nearest_image (shop.at, camera, m_period);
      if (length (moppe::plan (at) - moppe::plan (camera)) > 88.f * u::m)
        continue;
      const auto slot = 0x89000000u + 8 * std::uint32_t (block.shop);
      for (int i = 0; i < 2; ++i) {
        const auto& driver = block.drivers[i];
        const auto p = street.sample (at, shop.front, driver.distance);
        if (!r.in_scene (p.at, 5.f * u::m))
          continue;
        const bool jeep = (block.shop + i) % 2;
        const auto car = street_car (ground, p, driver.distance, jeep);
        const auto draw = jeep ? render_jeep : render_caddy;
        const figure::ScopedStream seated (r, slot + i, time);
        draw (r,
              dl,
              car,
              { .driver = length (moppe::plan (p.at) - moppe::plan (camera)) <
                          28.f * u::m,
                .driver_outfit = Outfit ((block.shop + i) % outfit_count) },
              0xC1700000ull + 128 * block.shop + 64 * i);
      }
      for (int i = 0; i < block.outside; ++i) {
        const auto& person = block.walkers[i];
        const auto p = pavement.sample (at, shop.front, person.distance);
        if (!r.in_scene (p.at, 3.f * u::m) ||
            length (moppe::plan (p.at) - moppe::plan (camera)) > 38.f * u::m)
          continue;
        WalkerPose w;
        w.position = ground.on_ground (moppe::plan (p.at), .11f * u::m);
        w.heading = p.forward;
        w.look_aside = person.glance;
        w.stride_speed = person.speed;
        w.velocity = velocity (direction_value (p.forward) *
                               person.speed.numerical_value_in (u::m / u::s));
        w.stride_phase =
          std::fmod (meters_value (person.distance) / 1.44f, 1.f) *
          proportion[one];
        const figure::ScopedStream walking (r, slot + 2 + i, time);
        render_walker (
          dl, w, time, {}, Outfit ((block.shop + 3 * i) % outfit_count));
      }
    }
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
      const auto half = plan_extent ((i == church  ? 4.f
                                      : i >= pitch ? 7.f
                                                   : 6.f) *
                                       u::m,
                                     5.f * u::m);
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
    m_materials.load (renderer, true);
    m_asphalt = load_tiled_tga (renderer, "textures/tunnel-road.tga");
    m_pavement = load_tiled_tga (renderer, "textures/apron-concrete.tga");
    const auto* mineral = m_materials.aggregate.get ();
    const model_mesh::ReliefPaint finishes[] {
      { city_model::paint_stone, mineral },
      { city_model::paint_granite, mineral },
      { city_model::paint_ochre, mineral },
      { city_model::paint_rose, mineral },
      { city_model::paint_sea, mineral },
      { city_model::paint_brick, mineral },
      { city_model::paint_cream, mineral },
      { city_model::paint_umber, mineral },
      { city_model::paint_sage, mineral },
      { city_model::paint_honey, mineral },
      { city_model::paint_ivory, mineral },
      { city_model::paint_peach, mineral },
      { city_model::paint_stucco, mineral },
      { city_model::paint_oxblood, mineral },
      { city_model::paint_sand, mineral },
      { city_model::paint_oak, m_materials.boards.get () },
      { city_model::paint_cane, m_materials.boards.get () },
      { city_model::paint_slate, m_materials.slate.get () },
      { city_model::paint_tile, m_materials.shingle.get () },
      { city_model::paint_copper, m_materials.folded_sheet.get () },
    };
    const auto* atlas = render::surface_detail (renderer);
    for (const auto& d : quarters::designs) {
      render::DrawList facade;
      model_mesh::record (facade, d.full, false, nullptr, finishes, atlas);
      auto distant = d.distant;
      distant.surfaces = nullptr;
      m_designs.push_back ({ renderer.create_mesh (facade),
                             model_mesh::bake (renderer, distant) });
    }
    const model_mesh::Mesh meshes[] = {
      city_model::lamp,        city_model::linden,      city_model::maple,
      city_model::linden_far,  city_model::maple_far,   city_model::bench,
      city_model::fountain,    city_model::cafe,        city_model::planter,
      city_model::kiosk,       city_model::bicycle,     city_model::folk_coat,
      city_model::folk_dress,  city_model::folk_jacket, city_model::folk_mac,
      city_model::folk_seated, city_model::folk_reader, soccer_model::football,
      soccer_model::leaf,
    };
    static_assert (std::size (meshes) == items);
    for (std::size_t i = 0; i < items; ++i)
      m_items[i] = model_mesh::bake (renderer, meshes[i]);
    for (auto& plot : m_plots) {
      render::DrawList dl;
      dl.lit (true);
      dl.fogged (true);
      const auto stone = quarters::stone (plot.alstad);
      const auto inlay = plot.alstad ? DisplayColor (.33f, .38f, .43f)
                                     : DisplayColor (.55f, .34f, .27f);
      // Drain the lower end of each frontage, clear of the zebra.
      const Flag* drain = nullptr;
      for (const auto& flag : plot.flags)
        if (flag.z == 8 && (flag.x == -5 || flag.x == 4) &&
            (!drain || flag.levels[0] + flag.levels[3] <
                         drain->levels[0] + drain->levels[3]))
          drain = &flag;
      // Two runs per plot. A marking replaces part of the deck, so it
      // cannot float above a bend or flicker against the asphalt.
      for (bool road : { false, true }) {
        dl.set_texture (road ? m_asphalt.get () : m_pavement.get (), true);
        dl.begin (render::Prim::Quads);
        for (const auto& [x, z, levels] : plot.flags) {
          if (quarters::lane (x, z) != road)
            continue;
          const auto& [a, b, c, d] = levels;
          dl.normal (normalized (Vec3 (
            meters_value (a + b - c - d), 2, meters_value (a + d - b - c))));
          const int side = x < 0 ? -x - 1 : x;
          const int depth = z < 0 ? -z - 1 : z;
          const bool transverse = side >= 7 && z < 8;
          const bool straight = road && (side < 8 || transverse);
          const bool gutter = straight && (transverse ? side : z) == 8;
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
                                  meters_t end,
                                  meters_t lo = {},
                                  meters_t hi = 1.f * u::m) {
            const auto edge = [&] (meters_t t, meters_t h, bool reverse) {
              // The cars run a metre from the kerb. Polish two paths
              // either side of that line, leaving the centre dusty.
              if (straight && (!gutter || t > .22f * u::m)) {
                const auto track = gutter ? .32f * u::m : .68f * u::m;
                const auto wear =
                  1.f - smoothstep (.04f, .29f, meters_value (abs (t - track)));
                dl.color (mix_display (colour,
                                       { .19f, .18f, .17f },
                                       .38f * wear * blend_weight[one]));
              } else
                dl.color (colour);
              for (bool right : { reverse, !reverse }) {
                auto u0 = meters_value (right ? hi : lo), v0 = meters_value (t);
                if (transverse) {
                  std::swap (u0, v0);
                  if (x < 0)
                    u0 = 1.f - u0;
                  else
                    v0 = 1.f - v0;
                }
                const auto y0 = a + (d - a) * u0, y1 = b + (c - b) * u0;
                const auto px = x + u0, pz = z + v0;
                const auto repeat =
                  road ? meters_value (model_mesh::material_repeat) : 1.f;
                dl.uv (px / repeat, pz / repeat);
                dl.vertex (
                  displacement (px * u::m, y0 + (y1 - y0) * v0 + h, pz * u::m));
              }
            };
            edge (from, start, true);
            edge (to, end, false);
          };
          const auto level = .11f * u::m;
          const auto slab = road || (x * 13 + z * 17) % 5
                              ? surface
                              : DisplayColor (surface.red - .025f,
                                              surface.green - .025f,
                                              surface.blue - .025f);
          const bool crossing = plot.crossing && side == 0;
          if (crossing && road) {
            strip (surface, {}, .25f * u::m, level, level);
            strip (
              { .85f, .83f, .75f }, .25f * u::m, .75f * u::m, level, level);
            strip (surface, .75f * u::m, 1.f * u::m, level, level);
          } else if (gutter) {
            // Set the channel into the same graded patch as the road.
            // Crossbars replace the stone rather than lying on top.
            const auto bed = .07f * u::m;
            const auto lip = .083f * u::m;
            const auto channel = .22f * u::m;
            const DisplayColor granite (.48f, .46f, .42f);
            const DisplayColor joint (.22f, .21f, .20f);
            if (drain && drain->x == x && drain->z == z) {
              const DisplayColor iron (.27f, .26f, .24f);
              strip (granite, {}, channel, bed, lip, {}, .25f * u::m);
              strip (granite, {}, channel, bed, lip, .75f * u::m, 1.f * u::m);
              strip (iron, {}, .03f * u::m, bed, bed, .25f * u::m, .75f * u::m);
              strip (
                iron, .19f * u::m, channel, lip, lip, .25f * u::m, .75f * u::m);
              for (int i = 0; i < 17; ++i) {
                const auto width = .5f * u::m / 17;
                strip (i % 2 ? DisplayColor (.055f, .048f, .04f) : iron,
                       .03f * u::m,
                       .19f * u::m,
                       bed,
                       lip,
                       .25f * u::m + i * width,
                       .25f * u::m + (i + 1) * width);
              }
            } else {
              strip (joint, {}, channel, bed, lip, {}, .018f * u::m);
              strip (granite, {}, channel, bed, lip, .018f * u::m, 1.f * u::m);
            }
            strip (surface, channel, .32f * u::m, lip, .09f * u::m);
            strip (surface, .32f * u::m, .61f * u::m, .09f * u::m, level);
            strip (surface, .61f * u::m, 1.f * u::m, level, level);
          } else if (straight) {
            strip (surface, {}, .68f * u::m, level, level);
            strip (surface, .68f * u::m, 1.f * u::m, level, level);
          } else if ((z == 7 || side == 7) && !road && !crossing) {
            strip (slab, {}, .73f * u::m, level, level);
            strip (DisplayColor (.76f, .72f, .65f),
                   .73f * u::m,
                   .92f * u::m,
                   level,
                   level);
            strip (inlay, .92f * u::m, 1.f * u::m, level, .07f * u::m);
          } else
            strip (slab, {}, 1.f * u::m, level, level);
        }
        dl.end ();
      }
      if (plot.design == quarters::hotel || plot.design == quarters::pitch ||
          plot.design == quarters::skatepark) {
        dl.set_texture (nullptr, false);
        const auto box = [&] (quarters::Dimensions p,
                              quarters::Dimensions size,
                              DisplayColor color,
                              bool = false,
                              radians_t tilt = {}) {
          dl.push ();
          dl.translate (p.value);
          dl.rotate (tilt, 0, 0, 1);
          dl.scale (displacement_value (size.value));
          dl.color (color);
          dl.cube (1.f * u::m);
          dl.pop ();
        };
        if (plot.design == quarters::hotel) {
          quarters::guest_floor (box);
          plot.paving = renderer.create_mesh (dl);
          continue;
        }
        quarters::sports_hall (plot.design == quarters::skatepark, box);
        constexpr DisplayColor chalk (.99f, .98f, .88f);
        const auto accent = plot.design == quarters::pitch
                              ? DisplayColor (.14f, .68f, .68f)
                              : DisplayColor (.98f, .37f, .13f);
        for (int side : { -1, 1 }) {
          box ({ side * 3.f, 5.96f, 0 },
               { .52f, .16f, 4.2f },
               { .22f, .26f, .28f });
          dl.lit (false);
          box ({ side * 3.f, 5.86f, 0 }, { .42f, .055f, 4.f }, chalk);
          dl.lit (true);
          for (int j : { -1, 1 })
            box (
              { side * 3.f, 6.45f, j * 1.8f }, { .034f, .86f, .034f }, chalk);
        }
        // Padded wall panels, a white kick strip and team pennants.
        for (int i = -5; i <= 5; ++i) {
          box ({ i * 1.26f, .79f, -4.74f }, { 1.23f, 1.4f, .11f }, accent);
          if (i % 2 == 0) {
            box ({ i * 1.26f, 3.45f, -4.76f },
                 { .93f, 1.68f, .11f },
                 i % 4 ? accent : chalk);
            box ({ i * 1.26f, 3.45f, -4.68f },
                 { .13f, 1.68f, .06f },
                 i % 4 ? chalk : accent);
          }
        }
        box ({ 0, .18f, -4.66f }, { 13.5f, .15f, .055f }, chalk);
        if (plot.design == quarters::pitch) {
          for (int side : { -1, 1 }) {
            box ({ 0, .083f, side * 3.55f }, { 11, .005f, .07f }, chalk);
            box ({ side * 5.5f, .083f, 0 }, { .07f, .005f, 7.1f }, chalk);
            box ({ side * 4.f, .083f, 0 }, { .06f, .005f, 3.6f }, chalk);
            for (int j : { -1, 1 }) {
              box ({ side * 5.82f, 1.53f, j * 1.12f },
                   { .65f, .05f, .05f },
                   chalk);
              box (
                { side * 5.82f, .11f, j * 1.12f }, { .65f, .05f, .05f }, chalk);
              for (int k = 1; k <= 4; ++k)
                box ({ side * (5.5f + .15f * k), .82f, j * 1.12f },
                     { .016f, 1.42f, .016f },
                     chalk);
            }
            for (int j : { -1, 1 })
              box ({ side * 4.75f, .083f, j * 1.8f },
                   { 1.5f, .005f, .06f },
                   chalk);
            for (int j = -7; j <= 7; ++j)
              box ({ side * 6.13f, .8f, j * .16f },
                   { .018f, 1.44f, .018f },
                   chalk);
            for (int j = 0; j <= 9; ++j)
              box ({ side * 6.13f, .1f + j * .16f, 0 },
                   { .018f, .018f, 2.24f },
                   chalk);
          }
          box ({ 0, .083f, 0 }, { .06f, .005f, 7.1f }, chalk);
          dl.push ();
          dl.translate (0, .083f, 0);
          dl.rotate (1.5707963f * u::rad, 1, 0, 0);
          dl.color (chalk);
          dl.torus (.027f * u::m, 1.12f * u::m, 6, 48);
          dl.pop ();
        }
      }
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
                         const position_t& camera,
                         const CityStyle& style) const {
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
      if (plot.design < quarters::pitch) {
        const auto& facade = m_designs[plot.design];
        renderer.draw_mesh (d < detail ? *facade.near : *facade.far, model);
        // The three middle sills on the second floor are clear of the
        // balconies and the built-in flower boxes on the first floor.
        if (style.active[CityStyle::flowers] && d < detail &&
            plot.design != quarters::church)
          for (int bay : { -1, 0, 1 })
            renderer.draw_mesh (
              *m_items[planter],
              model * Mat4::translation (Vec3 (bay * 2.34f, 7.58f, 5.32f)) *
                Mat4::scaling (Vec3 (.86f, .64f, .54f)));
      }
      // The paving and the trees still read from a passing train; the
      // street furniture and the people only up close.
      if (d > 700.f * u::m)
        continue;
      renderer.draw_mesh (*plot.paving, model);
      for (const auto& fixture : plot.fixtures) {
        auto item = fixture.item;
        if (item == linden || item == maple) {
          if (style.active[CityStyle::maples])
            item = maple;
          if (d > 140.f * u::m)
            item = Item (item + 2);
        } else if (d > (item >= cafe ? 150.f : 320.f) * u::m)
          continue;
        renderer.draw_mesh (*m_items[item], model * fixture.pose);
      }
    }
  }
}
