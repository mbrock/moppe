#include <moppe/game/alpine_city.hh>

#include <moppe/game/bus.hh>
#include <moppe/game/city_model.hh>
#include <moppe/game/world_ground.hh>

#include <algorithm>
#include <iostream>
#include <random>
#include <span>

namespace moppe::game {
  namespace {
    namespace quarters {
      const auto up = unit_direction (Vec3 (0, 1, 0));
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
        square
      };
      constexpr Building sundkoping[] = { sea,   saffron, cream,
                                          flora, rose,    guild };
      constexpr Building alstad[] = {
        brick, rose, guild, cream, saffron, brick
      };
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
                         PlacesPlan& layout) {
    using namespace quarters;
    m_period = ground.period ();
    m_plots.clear ();
    m_designs.clear ();
    m_colliders.clear ();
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
      const auto reserved = layout.clearings.size ();
      const auto first = m_plots.size ();
      const auto limit = std::min (x_of (m_period), z_of (m_period)) / 2;
      std::minstd_rand rng (807 + station);
      for (const Site& site : survey (rail, stop)) {
        const auto count = m_plots.size () - first;
        if (count >= 110 ||
            (limit > meters_t {} && site.distance + 15.f * u::m > limit))
          break;
        const auto near = [&] (const auto& p, meters_t r) {
          return length (terrain::torus_offset (site.center, p, m_period)) < r;
        };
        if (std::ranges::any_of (
              track, [&] (const auto& p) { return near (p, 19.f * u::m); }) ||
            std::ranges::any_of (rail.stops (),
                                 [&] (const BusStop& s) {
                                   return near (terrain::plan (s.sign),
                                                13.f * u::m);
                                 }) ||
            std::ranges::any_of (std::span (layout.clearings).first (reserved),
                                 [&] (const PlacesPlan::Clearing& c) {
                                   return near (moppe::plan (c.centre),
                                                c.radius + 10.f * u::m);
                                 }))
          continue;
        const auto left = unit_direction (
          cross (direction_value (up), direction_value (site.front)));
        const auto point = [&] (int x, int z) {
          return site.center + moppe::plan (along (left, x * u::m)) +
                 moppe::plan (along (site.front, z * u::m));
        };
        // Set each threshold independently. The shopfront must stay
        // above grade, but a deeper basement can face the alley.
        const auto door = ground.elevation (point (0, 5));
        const auto fits = [&] {
          for (int z : { 5, -5, 0, 8, 10 })
            for (int x : { -7, -4, 0, 4, 7 }) {
              const auto p = point (x, z);
              const auto h = ground.elevation (p);
              if (ground.still_water (p) >= h - .24f * u::m ||
                  ground.on_road (p, 1.5f * u::m, true) ||
                  h < door - 2.9f * u::m || h > door + 2.2f * u::m ||
                  (z == 5 && abs (h - door) > 1.2f * u::m))
                return false;
            }
          return true;
        };
        if (!fits ())
          continue;
        // Sundköping's lower market roofs and Ålstad's brick terraces.
        const auto& palette = station ? alstad : sundkoping;
        auto choice = rng () % std::size (palette);
        auto design = palette[choice];
        if (count == 0)
          design = hall;
        else if (count == 1 || count == 21 || count == 48 || count == 83)
          design = square;
        else if (count == 4)
          design = hotel;
        else if (station && count == 2)
          design = cinema;
        else {
          const auto repeats = [&] (const Plot& neighbor) {
            return neighbor.design == design &&
                   near (moppe::plan (neighbor.at), 20.5f * u::m);
          };
          for (unsigned i = 1; i < std::size (palette) &&
                               std::ranges::any_of (
                                 std::span (m_plots).subspan (first), repeats);
               ++i)
            design = palette[++choice % std::size (palette)];
        }
        const auto at = terrain::at_elevation (site.center, door);
        auto& plot = m_plots.emplace_back (
          Plot { at, site.front, design, station != 0, {}, {}, {} });
        // The forest visits the clearing list for every candidate tree.
        // Share one clearing between a row and its nearest neighbours.
        if (std::ranges::none_of (
              std::span (layout.clearings).subspan (reserved),
              [&] (const PlacesPlan::Clearing& c) {
                return near (moppe::plan (c.centre), c.radius - 15.f * u::m);
              }))
          layout.clearings.push_back ({ at, 45.f * u::m });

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
        const auto grade = [&] (int x, int z) {
          return quantity_cast<isq::height> (ground.elevation (point (x, z)) -
                                             door);
        };
        for (int z = site.row % 2 ? -7 : -6; z < 10; ++z)
          for (int x = site.bay < 0 ? -10 : -7; x < (site.bay > 0 ? 10 : 7);
               ++x) {
            if (design != square && x >= -6 && x < 6 && z >= -5 && z < 5)
              continue;
            const auto p = point (x, z);
            const auto middle = p + (point (x + 1, z + 1) - p) / 2;
            // Check the corners only at the boundary: a circle around a
            // whole flag would leave a metre of grass along the platform.
            if (corridor (middle, 10.8f * u::m) &&
                (corridor (p, 9.99f * u::m) ||
                 corridor (point (x + 1, z), 9.99f * u::m) ||
                 corridor (point (x, z + 1), 9.99f * u::m) ||
                 corridor (point (x + 1, z + 1), 9.99f * u::m)))
              continue;
            if (ground.on_road (middle, .75f * u::m, true) ||
                ground.still_water (middle) >= ground.elevation (middle))
              continue;
            plot.flags.push_back ({ x,
                                    z,
                                    { grade (x, z),
                                      grade (x, z + 1),
                                      grade (x + 1, z + 1),
                                      grade (x + 1, z) } });
          }

        // Furniture and its collision proxies share the same footings.
        const auto place = [&] (Item item, int x, int z, meters_t room) {
          const auto p = point (x, z);
          if (corridor (p, 10.1f * u::m + room) ||
              ground.on_road (p, room, true))
            return;
          const auto h = grade (x, z);
          if (item == fountain || item == bench) {
            const int reach = item == bench ? 1 : 2;
            for (int s : { -reach, reach })
              if (abs (grade (x + s, z) - h) > .3f * u::m ||
                  abs (grade (x, z + s) - h) > .3f * u::m)
                return;
          }
          auto pose = Mat4::translation (Vec3 (x, meters_value (h), z));
          // Street crowns are pleached flat along the kerb, unlike those
          // left to spread across the open squares.
          if ((item == linden || item == maple) && z == 8)
            pose = pose * Mat4::scaling (Vec3 (1, 1, .72f));
          plot.fixtures.push_back ({ item, pose });
          const auto obstacle =
            [&] (meters_t offset, meters_t height, meters_t radius) {
              m_colliders.push_back (
                { position (
                    (frame * pose)
                      .transform_point (Vec3 (meters_value (offset), 0, 0))),
                  up,
                  height,
                  radius });
            };
          if (item == bench) {
            for (int i : { -1, 0, 1 })
              obstacle (i * .62f * u::m, .73f * u::m, .32f * u::m);
          } else if (item == fountain) {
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
          } else
            obstacle ({}, 4.1f * u::m, .18f * u::m);
        };
        const auto tree = station ? maple : linden;
        place (lamp, 5, 8, .5f * u::m);
        place (tree, -4, 8, 1.85f * u::m);
        if (design == square) {
          for (int x : { -4, 4 }) {
            for (int z : { -3, 3 })
              place (tree, x, z, 2.55f * u::m);
            place (bench, x, 0, 1.f * u::m);
          }
          place (bench, 0, -4, 1.f * u::m);
          place (fountain, 0, 0, 1.9f * u::m);
          continue;
        }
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
      std::cerr << "moppe: " << stop.name << ": " << m_plots.size () - first
                << " plots\n";
    }
    for (auto& collider : m_colliders)
      collider.root = position (terrain::torus_position_value (
        collider.root.point_for (terrain::torus_origin, m_period)));
  }

  void AlpineCity::rebuild (render::Renderer& renderer) {
    m_designs.clear ();
    if (m_plots.empty ())
      return;
    for (const auto& d : quarters::designs)
      m_designs.push_back ({ model_mesh::bake (renderer, d.full),
                             model_mesh::bake (renderer, d.distant) });
    m_items[lamp] = model_mesh::bake (renderer, city_model::lamp);
    m_items[linden] = model_mesh::bake (renderer, city_model::linden);
    m_items[maple] = model_mesh::bake (renderer, city_model::maple);
    m_items[bench] = model_mesh::bake (renderer, city_model::bench);
    m_items[fountain] = model_mesh::bake (renderer, city_model::fountain);
    for (auto& plot : m_plots) {
      render::DrawList dl;
      dl.lit (true);
      dl.fogged (true);
      dl.begin (render::Prim::Quads);
      const auto stone = plot.alstad ? DisplayColor (.56f, .57f, .59f)
                                     : DisplayColor (.65f, .59f, .51f);
      const auto inlay = plot.alstad ? DisplayColor (.33f, .38f, .43f)
                                     : DisplayColor (.55f, .34f, .27f);
      for (const auto& [x, z, levels] : plot.flags) {
        const auto& [a, b, c, d] = levels;
        dl.normal (normalized (Vec3 (
          meters_value (a + b - c - d), 2, meters_value (a + d - b - c))));
        const int side = x < 0 ? -x - 1 : x;
        const int depth = z < 0 ? -z - 1 : z;
        const bool road = side >= 8 || z >= 8;
        const bool border =
          plot.design == quarters::square && std::max (side, depth) == 5;
        const bool diamond =
          plot.design == quarters::square && side + depth == 3;
        const auto surface = road ? DisplayColor (.33f, .33f, .34f)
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
      if (plot.design != quarters::square) {
        const auto& facade = m_designs[plot.design];
        renderer.draw_mesh (d < detail ? *facade.near : *facade.far, model);
      }
      if (d < 320.f * u::m) {
        renderer.draw_mesh (*plot.paving, model);
        for (const auto& fixture : plot.fixtures)
          renderer.draw_mesh (*m_items[fixture.item], model * fixture.pose);
      }
    }
  }
}
