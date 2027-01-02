#include <moppe/game/orchard_coast.hh>

#include <moppe/game/generated_world.hh>
#include <moppe/game/places.hh>
#include <moppe/shared/mesh_primitives.hh>
#include <moppe/terrain/biome_study.hh>

#include <iostream>

namespace moppe::game {
  namespace orchard {
    using namespace mesh_primitives;
    constexpr auto east = 45796.f * u::m, south = 9430.f * u::m;
    constexpr auto radius = 34.f * u::m;
    constexpr auto pitch = .05f * u::rad;

    plan_position_t polar (radians_t a, meters_t r) {
      return plan_position (east + r * libm::cos (a),
                            south + r * libm::sin (a));
    }

    // Positive toward the cultivated bank. Offset curves share the
    // lane's normal even on the inside of the bend.
    meters_t offset (plan_position_t p) {
      return length (p - plan_position (east, south)) - radius;
    }

    void lemon (render::DrawList& dl, int seed) {
      constexpr auto m = u::m;
      emit_cyl_y (dl,
                  {},
                  {},
                  {},
                  1.83f * m,
                  .15f * m,
                  .075f * m,
                  8,
                  { .32f, .18f, .085f });
      for (int k = 0; k < 9; ++k) {
        const auto a = (k * 2.4f + seed) * u::rad;
        dl.push ();
        dl.rotate (a, world_up);
        const auto h = (1.94f + .13f * k) * m;
        const auto reach = (1.22f - .09f * k) * m;
        dl.translate (panel_point (reach, h, {}));
        dl.color (DisplayColor (.18f + .02f * k, .34f + .027f * k, .075f));
        dl.sphere (.89f * m, 8, 5);
        for (int j = 0; j < 10; ++j) {
          const auto b = (j * 2.4f + seed) * u::rad;
          const auto c = libm::cos (b), s = libm::sin (b);
          dl.push ();
          dl.translate (
            panel_point (.79f * m * c, (j % 3 - 1) * .33f * m, .79f * m * s));
          dl.rotate (b, world_up);
          dl.scale (1.f, .66f, 1.2f);
          dl.color (DisplayColor (
            .22f + .036f * (j % 4), .38f + .053f * (j % 5), .07f));
          dl.sphere (.34f * m, 5, 3);
          dl.pop ();
          if (j % 3 == 2)
            continue;
          dl.push ();
          dl.translate (
            panel_point (1.04f * m * c, (j % 3 - 2) * .35f * m, 1.04f * m * s));
          dl.scale (1.f, 1.33f, 1.f);
          dl.color (DisplayColor (1.5f, 1.04f, .035f));
          dl.sphere (.097f * m, 6, 4);
          dl.pop ();
        }
        dl.pop ();
      }
    }
  }

  plan_position_t OrchardCoast::lane (radians_t angle) {
    return orchard::polar (angle, orchard::radius);
  }

  plan_position_t OrchardCoast::ahead (position_t feet) {
    return lane (
      libm::atan2 (z_of (feet) - orchard::south, x_of (feet) - orchard::east) +
      .10f * u::rad);
  }

  void OrchardCoast::build (render::Renderer& renderer,
                            GeneratedWorld& world,
                            PlacesPlan& places) {
    using namespace orchard;
    *this = {};
    const auto& ground = world.surface ();
    if (!terrain::biome_study (ground.domain ()))
      return;
    constexpr auto m = u::m;
    const auto site = [] (plan_position_t p) {
      return at_height (p, meters_t {});
    };
    const auto height = [&] (plan_position_t p) {
      return meters_t (
        spatial::sample<terrain::surface_elevation> (ground, site (p))
          .delta_from_zero ());
    };
    const auto inland = [&] (plan_position_t p) -> meters_t {
      const auto water = spatial::sample<terrain::surface_elevation> (
        world.water_surface (), site (p));
      const auto shore = spatial::sample<terrain::waterline_distance> (
        world.readings (), site (p));
      // Dry cells carry the terrain height in the water sheet too.
      return meters_t (water.delta_from_zero () > height (p) ? -shore : shore);
    };
    const auto datum = height (lane ({}));
    origin = at_height (plan_position (east, south), datum);
    // No excavation. Reject a flooded allotment or an occupied approach
    // before registering any tread, forest clearings or solid geometry.
    std::vector<plan_position_t> drive;
    for (int i = -10; i <= 24; ++i) {
      const auto a = i * pitch;
      for (int j = -1; j <= 4; ++j) {
        const auto p = polar (a, radius + j * 5.f * m);
        // The first bed is 1.15 m high and its foundation is 1.5 m deep.
        // A steeper plot on another seed needs a different wall section.
        if (abs (height (p) - datum) > 1.f * m || inland (p) < 8.f * m ||
            world.road_surface ().nearest (p).found ||
            cleared (places, site (p))) {
          std::cerr << "orchard: reserved ground at " << plan_value (p)[0]
                    << ' ' << plan_value (p)[1] << ", inland "
                    << meters_value (inland (p)) << " m\n";
          return;
        }
      }
      drive.push_back (lane (a));
    }
    world.add_driveway (drive);
    for (int i = -10; i <= 24; i += 4)
      places.clearings.push_back (
        { site (polar (i * pitch, radius + 7.f * m)), 21.f * m, true });
    places.index_footprints ();
    render::DrawList dl;
    dl.lit (true);
    dl.fogged (true);
    for (int i = -9; i < 24; ++i) {
      const auto a = i * pitch;
      const auto c = libm::cos (a), s = libm::sin (a);
      dl.push ();
      dl.rotate (-a, world_up);
      for (int row = -1; row < 3; ++row) {
        const bool rail = row < 0;
        if (rail && (i < -5 || i > 15 || i == 7 || i == 8))
          continue;
        const auto x = radius + (rail ? -2.56f : 2.12f + 5.f * row) * m;
        const auto w = (rail ? .43f : 5.f) * m;
        const auto top = rail ? height (polar (a, x)) - datum + .51f * m
                              : (1.15f + 1.38f * row) * m;
        const auto bottom = -1.5f * m;
        const auto reach = (x + w) * .0251f;
        const auto centre = polar (a, x + w * .5f);
        terraces.push_back (
          { .center = at_height (centre, datum + (top + bottom) * .5f),
            .x_axis = unit_direction (Vec3 (c, 0, s)),
            .z_axis = unit_direction (Vec3 (-s, 0, c)),
            .half_extents = spatial_extent_in_metres (
              Vec3 (meters_value (w * .5f),
                    meters_value ((top - bottom) * .5f),
                    meters_value (reach))),
            .walkable_floor = true });
        emit_box (dl,
                  x,
                  bottom,
                  -reach,
                  x + w,
                  top,
                  reach,
                  rail ? DisplayColor (.82f, .69f, .53f)
                       : DisplayColor (.45f, .45f, .17f));
        // Stagger limestone courses and pick out the lip in pale coping.
        for (int k = 0; k < 7; ++k) {
          const auto y = top - k * .26f * m;
          const int stones = k % 2 ? 3 : 4;
          const auto width = 2.f * reach / stones;
          for (int j = 0; j < stones; ++j) {
            const auto z = j * width - reach;
            const auto v = .027f * ((i + 20 + j * 7 + k * 3) % 5);
            const auto face = rail ? x + w : x;
            const auto lip = (k ? .036f + v * .14f : .07f) * m;
            emit_box (dl,
                      rail ? face - .01f * m : face - lip,
                      y - .25f * m,
                      z,
                      rail ? face + lip : face + .01f * m,
                      y,
                      z + width - .012f * m,
                      DisplayColor (.74f + v, .64f + v, .51f + v));
          }
        }
        // Flowering vines trail over the first two walls in patches.
        if (!rail && row < 2) {
          for (int j = 0; j < 14; ++j) {
            const auto phase = (i * 14 + j + 23 * row) * u::rad;
            const auto stem = libm::cos (.16f * phase);
            if (stem < -.63f)
              continue;
            const auto z = reach * (j / 7.f - 1.f);
            dl.push ();
            dl.translate (
              panel_point (x + (.27f + .29f * libm::sin (phase)) * m,
                           top + (.08f + .10f * libm::cos (phase)) * m,
                           z));
            dl.color (
              DisplayColor (.27f + .08f * stem, .43f + .12f * stem, .115f));
            dl.sphere ((.21f + .09f * stem) * m, 6, 4);
            if (stem > .21f) {
              dl.translate (panel_point (-.17f * m, .17f * m, {}));
              dl.color (j % 3 ? DisplayColor (1.13f, .19f, .43f)
                              : DisplayColor (1.2f, .54f, .59f));
              dl.sphere (.105f * m, 5, 3);
            }
            dl.pop ();
          }
        }
        if (rail || (i + row) % 2)
          continue;
        // Leave a salt-wind gap in the lower rows and ease the crowns
        // back from the public tread. Trees finish before the masonry.
        const auto root = polar (a, x + (1.65f + .45f * libm::sin (7 * a)) * m);
        if (std::min (offset (root) - 3.46f * m, inland (root) - 33.f * m) <
            meters_t {})
          continue;
        dl.push ();
        dl.translate (panel_point (radius + offset (root), top, {}));
        const bool tall =
          (i + 3 * row + 10) % 11 == 0 || (row == 1 && (i == 9 || i == 13));
        if (tall) {
          emit_cyl_y (dl,
                      {},
                      {},
                      {},
                      2.f * m,
                      .19f * m,
                      .13f * m,
                      8,
                      { .29f, .17f, .09f });
          dl.translate (panel_point ({}, 5.1f * m, {}));
          dl.scale (1.f, 4.4f, 1.f);
          dl.color (DisplayColor (.10f, .245f, .135f));
          dl.sphere (.96f * m, 9, 9);
        } else
          lemon (dl, i + row);
        trees.push_back (
          { at_height (root, datum + top), world_up, 1.83f * m, .15f * m });
        dl.pop ();
      }
      dl.pop ();
    }
    grove = renderer.create_mesh (dl);
    std::cerr << "orchard: " << trees.size () << " trees, " << terraces.size ()
              << " stone beds and parapets\n";
  }

  void OrchardCoast::draw (render::Renderer& renderer, position_t eye) const {
    if (grove && length (plan (eye) - plan (origin)) < 750.f * u::m)
      renderer.draw_mesh_at (*grove, { Mat4::identity (), origin });
  }
}
