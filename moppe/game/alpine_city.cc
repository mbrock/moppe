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
      constexpr std::size_t hotel = 5, hall = 6;
      constexpr Design designs[] = {
        { city_model::saffron, city_model::saffron_far, 13.f * u::m },
        { city_model::rose, city_model::rose_far, 16.f * u::m },
        { city_model::sea, city_model::sea_far, 10.f * u::m },
        { city_model::brick, city_model::brick_far, 19.f * u::m },
        { city_model::cream, city_model::cream_far, 13.f * u::m },
        { city_model::hotel, city_model::hotel_far, 31.f * u::m },
        { city_model::hall, city_model::hall_far, 13.f * u::m },
      };

      struct Site {
        plan_position_t center;
        direction_t front;
        meters_t distance;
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
              sites.push_back ({ p, front, length (p - origin) });
            }
          }
        std::stable_sort (
          sites.begin (), sites.end (), [] (const Site& a, const Site& b) {
            return a.distance < b.distance;
          });
        return sites;
      }

      Mat4 lamp_at (meters_t grade) {
        return Mat4::translation (Vec3 (5, meters_value (grade), 7));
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
      for (meters_t d {}; d < rail.length (); d += 4.f * u::m) {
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
            (limit > meters_t {} && site.distance + 13.f * u::m > limit))
          break;
        const auto near = [&] (const auto& p, meters_t r) {
          return length (terrain::torus_offset (site.center, p, m_period)) < r;
        };
        if (std::ranges::any_of (
              track, [&] (const auto& p) { return near (p, 16.f * u::m); }) ||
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
        // Keep the two skyline markers near the station. The two towns
        // have different heights and colours on the rest of their plots.
        std::size_t design = rng () % hotel;
        if (count == 0)
          design = hall;
        else if (count == 4 || (station && count % 19 == 7))
          design = hotel;
        else if (station && design == 2 && rng () % 2)
          design = 3;
        // Avoid a run of the same shop on the same side of a street.
        for (const Plot& neighbor : std::span (m_plots).subspan (first))
          if (design < hotel && neighbor.design == design &&
              near (moppe::plan (neighbor.at), 15.f * u::m))
            design = (design + 1) % hotel;
        const auto at = terrain::at_elevation (site.center, door);
        auto& plot =
          m_plots.emplace_back (Plot { at, site.front, design, {}, {} });
        for (int z = 0; z <= 5; ++z)
          for (int x = 0; x <= 14; ++x)
            plot.grades[z][x] = quantity_cast<isq::height> (
              ground.elevation (point (x - 7, z + 5)) - door);
        // The forest visits the clearing list for every candidate tree.
        // Share one clearing between a row and its nearest neighbours.
        if (std::ranges::none_of (
              std::span (layout.clearings).subspan (reserved),
              [&] (const PlacesPlan::Clearing& c) {
                return near (moppe::plan (c.centre), c.radius - 13.f * u::m);
              }))
          layout.clearings.push_back ({ at, 45.f * u::m });

        // Overlapping upright capsules around the facade, leaving the
        // two metre passages between houses open even to a bike.
        const auto frame = model_mesh::body_frame (at, site.front, up);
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
        m_colliders.push_back (
          { position ((frame * lamp_at (plot.grades[2][12]))
                        .transform_point (Vec3 (0, 0, 0))),
            up,
            4.1f * u::m,
            .16f * u::m });
        if (design == hall)
          m_colliders.push_back ({ at, up, 26.f * u::m, 3.3f * u::m });
      }
      std::cerr << "moppe: " << stop.name << ": " << m_plots.size () - first
                << " buildings\n";
    }
  }

  void AlpineCity::rebuild (render::Renderer& renderer) {
    m_designs.clear ();
    if (m_plots.empty ())
      return;
    for (const auto& d : quarters::designs)
      m_designs.push_back ({ model_mesh::bake (renderer, d.full),
                             model_mesh::bake (renderer, d.distant) });
    m_lamp = model_mesh::bake (renderer, city_model::lamp);
    for (auto& plot : m_plots) {
      render::DrawList dl;
      dl.lit (true);
      dl.fogged (true);
      dl.begin (render::Prim::Quads);
      dl.normal (quarters::up);
      // Granite flags and a darker carriageway, draped over the actual
      // walking surface. Each house owns half the street.
      for (int z = 0; z < 5; ++z)
        for (int x = 0; x < 14; ++x) {
          dl.color (z >= 2        ? DisplayColor (.34f, .33f, .32f)
                    : (x + z) % 3 ? DisplayColor (.62f, .59f, .54f)
                                  : DisplayColor (.56f, .54f, .5f));
          const auto corner = [&] (int i, int j) {
            dl.vertex (displacement (
              (i - 7) * u::m, plot.grades[j][i] + .18f * u::m, (j + 5) * u::m));
          };
          corner (x, z);
          corner (x, z + 1);
          corner (x + 1, z + 1);
          corner (x + 1, z);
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
      const auto& facade = m_designs[plot.design];
      renderer.draw_mesh (d < detail ? *facade.near : *facade.far, model);
      if (d < 320.f * u::m) {
        renderer.draw_mesh (*plot.paving, model);
        renderer.draw_mesh (*m_lamp,
                            model * quarters::lamp_at (plot.grades[2][12]));
      }
    }
  }
}
