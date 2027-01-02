#include <moppe/game/orchard_coast.hh>

#include <moppe/game/generated_world.hh>
#include <moppe/game/places.hh>
#include <moppe/platform/platform.hh>
#include <moppe/render/surface_detail.hh>
#include <moppe/shared/mesh_primitives.hh>
#include <moppe/terrain/biomes.hh>
#include <moppe/terrain/glacier_tongue.hh>

#include <iostream>
#include <optional>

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

    void cypress (render::DrawList& dl, int seed, meters_t crown) {
      constexpr auto m = u::m;
      emit_cyl_y (
        dl, {}, {}, {}, 2.f * m, .19f * m, .13f * m, 8, { .29f, .17f, .09f });
      for (int k = 0; k < 95; ++k) {
        const auto b = (2.4f * k + seed) * u::rad;
        const auto t = k / 95.f;
        const auto width = (1.f - t * t) * (.8f + .18f * libm::cos (3.f * b));
        dl.push ();
        dl.rotate (b, world_up);
        dl.translate (
          panel_point (.46f * width * m, 1.68f * m + crown * t, {}));
        dl.rotate (-.27f * width * u::rad, axis_z);
        dl.scale (
          .54f * width + .06f, .77f + .41f * width, .44f * width + .05f);
        dl.color (
          DisplayColor (.12f + .05f * t, .24f + .04f * libm::cos (b), .14f));
        dl.sphere (1.f * m, 5, 4);
        dl.pop ();
      }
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
        const auto vigour = libm::sin (seed * 2.17f * u::rad);
        const auto h =
          (1.93f + .13f * k + .38f * vigour + .25f * libm::sin (2.3f * a)) * m;
        const auto reach =
          (1.22f - .09f * k + .18f * vigour + .21f * libm::cos (a)) * m;
        // A pruned scaffold carries sprays of leaves. Keep sky between
        // the shoots and let fruit hang under their tips.
        const auto lift = h - (.93f + .075f * k) * m;
        dl.translate (panel_point ({}, h - lift, {}));
        dl.push ();
        dl.rotate (-libm::atan2 (reach, lift), axis_z);
        emit_cyl_y (dl,
                    {},
                    {},
                    {},
                    length (plan_displacement (reach, lift)),
                    .067f * m,
                    .019f * m,
                    6,
                    { .26f, .19f, .11f });
        dl.pop ();
        dl.translate (panel_point (reach, lift, {}));
        for (int j = 0; j < 17; ++j) {
          const auto b = (j * 2.4f + seed + k) * u::rad;
          const auto span =
            (.68f + .26f * libm::sin (4.f * b) + .13f * libm::cos (a + b)) * m;
          const auto incline = (.92f - .098f * j) * u::rad;
          dl.push ();
          dl.rotate (b, world_up);
          dl.rotate (incline, axis_z);
          dl.push ();
          dl.rotate (-.25f * tau, axis_z);
          emit_cyl_y (dl,
                      {},
                      {},
                      {},
                      span,
                      .018f * m,
                      .006f * m,
                      4,
                      { .29f, .27f, .115f });
          dl.pop ();
          for (int leaf = 0; leaf < 16; ++leaf) {
            const auto t = leaf / 16.f;
            const auto l = (.20f + .047f * libm::sin (leaf * b)) * m;
            dl.push ();
            dl.translate (panel_point (span * t, {}, {}));
            dl.rotate (b + leaf * 2.4f * u::rad, axis_x);
            dl.rotate (.93f * u::rad, world_up);
            const auto sun = .11f * libm::cos (b * leaf) + .06f * vigour;
            dl.color (DisplayColor (.18f + .19f * t + sun,
                                    .31f + .22f * t + sun,
                                    .10f + .035f * (j % 3)));
            dl.begin (render::Prim::Quads);
            for (int side : { -1, 1 }) {
              emit_normal (dl, side > 0 ? world_up : -world_up);
              emit_vertex (dl, {}, {}, {});
              emit_vertex (dl, l * .4f, {}, l * (.29f * side));
              emit_vertex (dl, l, -.13f * l, {});
              emit_vertex (dl, l * .4f, {}, l * (-.29f * side));
            }
            dl.end ();
            dl.pop ();
          }
          if ((j + seed + k) % 5 == 0 && vigour > -.85f) {
            dl.translate (panel_point (span, {}, {}));
            dl.rotate (-incline, axis_z);
            dl.translate (panel_point ({}, -.07f * m, {}));
            dl.scale (1.f, 1.36f, 1.f);
            dl.color (DisplayColor (.99f, .81f, .12f));
            dl.sphere (.052f * m, 6, 4);
          }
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
    if (!terrain::has_provinces (ground.domain ()))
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
    // Convert local mesh coordinates to world-space collision spans.
    const auto collider = [&] (position_t base,
                               meters_t x0,
                               meters_t y0,
                               meters_t z0,
                               meters_t x1,
                               meters_t y1,
                               meters_t z1) {
      terraces.push_back (
        { .center = at_height (plan_position (x_of (base) + (x0 + x1) * .5f,
                                              z_of (base) + (z0 + z1) * .5f),
                               y_of (base) + (y0 + y1) * .5f),
          .half_extents =
            spatial_extent_in_metres (Vec3 (meters_value (x1 - x0),
                                            meters_value (y1 - y0),
                                            meters_value (z1 - z0)) *
                                      .5f),
          .walkable_floor = true });
    };
    const auto free = [&] (plan_position_t p) {
      return !world.road_surface ().nearest (p).found &&
             !cleared (places, site (p));
    };
    // Only name terrain that exists on this seed. Aim for a dry approach,
    // rather than the centre of a district which can fall in a lake.
    const auto& grid = ground.domain ();
    const terrain::GlacierTongue ice (
      world.readings (), ground, world.water_surface ());
    for (const bool alpine : { true, false }) {
      const auto centre = alpine ? plan_position (48936.f * m, 38172.f * m)
                                 : plan_position (64424.f * m, 38400.f * m);
      auto best = 1200.f * m;
      std::optional<plan_position_t> arrival;
      const auto cell = grid.spacing_x ();
      const int reach = int ((best / cell).numerical_value_in (one));
      for (int j = -reach; j <= reach; ++j)
        for (int k = -reach; k <= reach; ++k) {
          const auto x =
            std::size_t ((x_of (centre) / cell).numerical_value_in (one) + k);
          const auto z =
            std::size_t ((z_of (centre) / cell).numerical_value_in (one) + j);
          const auto p = plan_position (float (x) * cell, float (z) * cell);
          const auto distance = length (p - centre);
          if (distance >= best)
            continue;
          const auto i = grid.offset ({ x, z });
          const auto cover =
            alpine ? ice[i]
                   : terrain::provinces (
                       world.readings (), ground, world.water_surface (), i)
                       .desert;
          if (cover < .7f * proportion[one] || !free (p))
            continue;
          if (abs (height (p + plan_displacement (cell, {})) - height (p)) >
                .35f * cell ||
              abs (height (p + plan_displacement ({}, cell)) - height (p)) >
                .35f * cell)
            continue;
          best = distance;
          arrival = p;
        }
      if (arrival)
        visits.push_back (
          { alpine ? "Blåisen glacier" : "Ochre desert", *arrival });
    }
    // A projecting chalk bed against the steep bank. Intersect a wave
    // ellipse with each fractured column. Only add rock outside the
    // height surface: no buried terrain triangles across the opening.
    const auto toe = plan_position (19273.f * m, 9590.f * m);
    const meters_t sea (world.params ().water_level);
    const auto strand = toe + plan_displacement ({}, -25.f * m);
    bool cliff =
      inland (strand) < meters_t {} && abs (height (toe) - sea) < 2.f * m;
    for (int i = -10; i <= 10 && cliff; i += 2) {
      const auto p = toe + plan_displacement (i * m, {});
      cliff = height (p + plan_displacement ({}, 15.f * m)) > sea + 22.f * m &&
              free (p) && free (p + plan_displacement ({}, -10.f * m));
    }
    if (cliff) {
      render::DrawList rock;
      rock.lit (true);
      rock.fogged (true);
      const auto base = at_height (toe, sea);
      // Loft the face through shared samples. Both shoulders and the
      // crown disappear into the bank rather than ending in flat caps.
      constexpr auto step = .25f * m;
      const auto depth = [&] (int i, int j) -> meters_t {
        const auto x = i * step, y = j * step;
        const auto joint = (.22f * i + .034f * j) * u::rad;
        const auto layer =
          (.65f * j - .041f * i + .36f * libm::sin (joint)) * u::rad;
        const auto lip = (1.3f + .49f * libm::sin (joint) - .025f * i) * m;
        const auto cut = length (plan_displacement (x, 1.74f * (y - lip)));
        const auto hollow = std::max (meters_t {}, 7.f * m - cut);
        // Flutes follow the joints, interrupted by harder sloping beds.
        const auto flute =
          libm::sin (joint + .19f * libm::cos (layer) * u::rad);
        const auto relief =
          .88f * flute + .53f * std::abs (libm::sin (2.7f * joint)) +
          .22f * libm::sin (layer) + .11f * libm::cos (4.3f * joint + layer) +
          .057f * libm::sin ((i * 3.71f + j * 7.53f + i * j * .93f) * u::rad);
        return (-11.f + relief + .000009f * i * i * i * i) * m +
               1.43f * hollow + .038f * y * j * .25f +
               1.45f * std::max (meters_t {}, y - 11.f * m);
      };
      rock.begin (render::Prim::Triangles);
      for (int i = -40; i < 40; ++i) {
        for (int j = -8; j < 76; ++j) {
          const auto a = depth (i, j), b = depth (i + 1, j);
          const auto c = depth (i, j + 1), d = depth (i + 1, j + 1);
          const auto face = (a + b + c + d) * .25f;
          if (face < 14.f * m)
            collider (base,
                      i * step,
                      j * step,
                      face,
                      (i + 1) * step,
                      (j + 1) * step,
                      14.f * m);
          const auto p = panel_point (i * step, j * step, a);
          const auto q = panel_point ((i + 1) * step, j * step, b);
          const auto r = panel_point (i * step, (j + 1) * step, c);
          const auto s = panel_point ((i + 1) * step, (j + 1) * step, d);
          for (auto tri : { std::array { p, r, q }, std::array { q, r, s } }) {
            const auto n =
              normalized (cross (displacement_value (tri[1] - tri[0]),
                                 displacement_value (tri[2] - tri[0])));
            const auto stain =
              .069f * libm::sin ((.42f * j - .038f * i) * u::rad) +
              .045f *
                libm::cos ((1.89f * j + .91f * i + i * j * .47f) * u::rad);
            const auto shade = stain + .23f * std::min (0.f, n[1]) -
                               .24f * std::clamp (1.f - .32f * j, 0.f, 1.f);
            rock.color (
              DisplayColor (.66f + shade, .64f + shade, .59f + shade));
            rock.normal (n);
            for (const auto& v : tri)
              rock.vertex (v);
          }
        }
      }
      rock.end ();
      banks.push_back ({ renderer.create_mesh (rock), base });
      visits.push_back (
        { "Chalk cliffs", toe + plan_displacement ({}, 60.f * m) });
    }

    // The river cuts into a much steeper flank than the orchard. Stagger
    // the lanes across the fall line. Keep a stair-width gap between homes.
    const auto bend = plan_position (51035.f * m, 4805.f * m);
    const auto foot = at_height (bend, height (bend));
    if (height (bend + plan_displacement (50.f * m, {})) >
          height (bend) + 8.f * m &&
        inland (bend) < 65.f * m) {
      render::DrawList houses;
      const auto* mineral = render::structural_detail (renderer);
      using Finish = render::SurfaceDetail;
      const auto period = render::surface_period (Finish::Concrete);
      houses.set_texture (mineral);
      houses.lit (true);
      houses.fogged (true);
      std::vector<plan_position_t> plots;
      std::array<std::vector<plan_position_t>, 4> walks;
      for (int row = 0; row < 4; ++row) {
        for (int j = 0; j < 7; ++j) {
          const int n = row * 7 + j;
          if (n % 9 == 2 || n == 21)
            continue;
          const auto phase = (n * 2.4f + row) * u::rad;
          const auto x = (row * 15.f + 2.1f * libm::sin (phase) +
                          1.4f * libm::cos (j * .89f * u::rad)) *
                         m;
          const auto z =
            ((j - 3) * 12.f + (row % 2) * 4.f + .51f * libm::cos (phase)) * m;
          const auto p = bend + plan_displacement (x, z);
          auto lo = height (p), hi = lo;
          bool vacant = true;
          for (int a : { -5, 0, 5 })
            for (int b : { -5, 0, 5 }) {
              const auto q = p + plan_displacement (a * m, b * m);
              vacant &= free (q) && inland (q) > 5.f * m;
              lo = std::min (lo, height (q));
              hi = std::max (hi, height (q));
            }
          if (!vacant || hi - lo > 6.f * m)
            continue;
          plots.push_back (p);
          // Follow the frontages rather than cutting straight across a
          // projecting corner. Keep each doorway connected to the tread.
          for (int end : { -1, 0, 1 })
            walks[row].push_back (
              p + plan_displacement ((end ? -6.f : -5.f) * m, end * 5.f * m));
          const auto sill =
            height (p - plan_displacement (4.f * m, {})) - y_of (foot);
          const int floors =
            n == 17
              ? 6
              : (n % 5 == 0 && hi - lo < 3.f * m ? 1 : 2 + (n * 7 % 11 < 4));
          const auto eave =
            sill + (3.f * floors + .54f + .32f * libm::sin (phase)) * m;
          const auto w =
            (n == 17 ? 2.55f : 4.05f + .72f * libm::cos (phase)) * m;
          const auto face = x - 4.f * m;
          constexpr DisplayColor lime[] = { { .87f, .75f, .58f },
                                            { .91f, .86f, .72f },
                                            { .74f, .46f, .34f },
                                            { .84f, .63f, .36f },
                                            { .77f, .73f, .63f } };
          houses.material (0, .89f, 0);
          const auto back = x + 4.f * m;
          const auto base = lo - y_of (foot) - 1.f * m;
          collider (foot, face, base, z - w, back, eave, z + w);
          // Keep runoff vertical on all four walls. Darken the porous
          // plaster near the footing, below the dry line.
          houses.surface_detail (mineral ? Finish::Concrete : Finish::Solid);
          houses.begin (render::Prim::Quads);
          const auto wall_face = [&] (direction_t normal,
                                      meters_t x0,
                                      meters_t z0,
                                      meters_t x1,
                                      meters_t z1) {
            houses.normal (normal);
            const auto dry = sill + 1.47f * m;
            for (auto [low, high] :
                 { std::pair { base, dry }, std::pair { dry, eave } })
              for (int corner : { 0, 1, 2, 3 }) {
                const auto xx = corner == 1 || corner == 2 ? x1 : x0;
                const auto zz = corner == 1 || corner == 2 ? z1 : z0;
                const auto y = corner < 2 ? low : high;
                houses.uv (scalar_value ((xx + zz) / period),
                           scalar_value (y / period));
                houses.color (scale_display (
                  lime[n % 5], (y == base ? .50f : .92f) * scale_factor[one]));
                emit_vertex (houses, xx, y, zz);
              }
          };
          wall_face (-axis_x, face, z - w, face, z + w);
          wall_face (axis_z, face, z + w, back, z + w);
          wall_face (axis_x, back, z + w, back, z - w);
          wall_face (-axis_z, back, z - w, face, z - w);
          houses.end ();
          houses.surface_detail (Finish::Solid);
          // Damp stone under the limewash. The courses step down with the
          // exposed footing and stop short of the door.
          for (int course = 0; course < 11; ++course) {
            const auto top = sill + (.48f - .28f * course) * m;
            if (top < lo - y_of (foot))
              break;
            const int count = 10 + course % 2;
            for (int k = 0; k < count; ++k) {
              const auto l = z - w + 2.f * w * k / count;
              const auto r = l + 2.f * w / count;
              if (course < 2 && l < z + .5f * m && r > z - .5f * m)
                continue;
              const auto tone = .38f + .035f * ((n + 3 * k + course * 7) % 6);
              emit_box (houses,
                        face - .08f * m,
                        top - .269f * m,
                        l,
                        face,
                        top,
                        r - .014f * m,
                        { tone + .07f, tone + .025f, tone - .04f });
            }
          }
          const auto peak =
            (n == 17 ? 2.7f : 1.28f + .54f * libm::sin (phase)) * m;
          const auto ridge = z + .18f * w * libm::cos (phase);
          const auto gable = [&] (meters_t at) {
            return std::array { panel_point (at, eave, z + w + .32f * m),
                                panel_point (at, eave, z - w - .32f * m),
                                panel_point (at, eave + peak, ridge) };
          };
          houses.material (0, .74f, 0);
          section_mesh (houses,
                        gable (face - .4f * m),
                        gable (x + 4.4f * m),
                        { .42f + .04f * (n % 4), .27f, .20f });
          // Clay courses follow each pitch, even where the
          // ridge has shifted off centre. Leave the ends of the tiles proud.
          for (int side : { -1, 1 }) {
            const auto edge = z + side * (w + .32f * m);
            const auto span = abs (ridge - edge);
            const auto slope = libm::atan2 (peak, span);
            const auto run = length (plan_displacement (peak, span));
            houses.push ();
            houses.translate (panel_point (x, eave, edge));
            houses.rotate (side * slope, axis_x);
            const auto rows = int ((run / (.34f * m)).numerical_value_in (one));
            for (int k = 0; k < rows; ++k) {
              const auto a = -side * k * run / rows;
              const auto b = -side * (k + 1) * run / rows;
              const auto patina = .024f * ((n * 7 + k * 13) % 5);
              emit_box (houses,
                        -4.43f * m,
                        {},
                        std::min (a, b),
                        4.43f * m,
                        (.045f + .012f * (k % 2)) * m,
                        std::max (a, b) - .015f * m,
                        { .43f + .027f * (n % 4) + patina,
                          .24f + patina,
                          .17f + patina });
            }
            houses.pop ();
          }
          houses.material (0, .89f, 0);
          const auto flue = x + (n % 2 ? 2.6f : -2.4f) * m;
          emit_box (houses,
                    flue,
                    eave,
                    z + .8f * m,
                    flue + .55f * m,
                    eave + 2.1f * m,
                    z + 1.43f * m,
                    lime[n % 5]);
          emit_box (houses,
                    flue - .1f * m,
                    eave + 2.1f * m,
                    z + .7f * m,
                    flue + .65f * m,
                    eave + 2.24f * m,
                    z + 1.53f * m,
                    { .38f, .23f, .16f });
          emit_box (houses,
                    face - .27f * m,
                    eave - .23f * m,
                    z - w - .17f * m,
                    x + 4.25f * m,
                    eave,
                    z + w + .17f * m,
                    { .81f, .75f, .64f });
          if (floors > 1 && n % 3 && n != 17) {
            const auto y = sill + 3.f * m;
            constexpr DisplayColor iron { .19f, .18f, .15f };
            collider (foot,
                      face - 1.f * m,
                      y - .2f * m,
                      z - 3.6f * m,
                      face,
                      y,
                      z + 3.6f * m);
            emit_box (houses,
                      face - 1.f * m,
                      y - .2f * m,
                      z - 3.6f * m,
                      face,
                      y,
                      z + 3.6f * m,
                      { .72f, .65f, .54f });
            houses.material (.63f, .53f, 0);
            emit_box (houses,
                      face - 1.f * m,
                      y + .9f * m,
                      z - 3.6f * m,
                      face - .92f * m,
                      y + .97f * m,
                      z + 3.6f * m,
                      iron);
            for (int k = -18; k <= 18; ++k)
              emit_box (houses,
                        face - .98f * m,
                        y,
                        z + .2f * k * m,
                        face - .94f * m,
                        y + .9f * m,
                        z + (.2f * k + .04f) * m,
                        iron);
          }
          for (int floor = 0; floor < floors; ++floor)
            for (int bay = -1; bay <= 1; ++bay) {
              if (n == 17 && bay)
                continue;
              const auto centre = z + bay * w * .64f;
              const auto y = sill + floor * 3.f * m;
              const bool door =
                !bay && (!floor || (floor == 1 && n % 3 && n != 17));
              const auto bottom = y + (door ? 0.f : .86f) * m;
              houses.material (0, .67f, 0);
              emit_box (houses,
                        face - .09f * m,
                        bottom,
                        centre - .036f * m,
                        face,
                        y + 2.44f * m,
                        centre + .036f * m,
                        lime[(n + 1) % 5]);
              emit_box (houses,
                        face - .09f * m,
                        y + 1.88f * m,
                        centre - .5f * m,
                        face,
                        y + 1.94f * m,
                        centre + .5f * m,
                        lime[(n + 1) % 5]);
              houses.material (0, .26f, .19f);
              emit_box (houses,
                        face - .06f * m,
                        bottom,
                        centre - .49f * m,
                        face,
                        y + 2.44f * m,
                        centre + .49f * m,
                        { .1f, .14f, .14f });
              houses.material (0, .76f, 0);
              emit_box (houses,
                        face - .2f * m,
                        bottom - .12f * m,
                        centre - .65f * m,
                        face,
                        bottom,
                        centre + .65f * m,
                        { .89f, .85f, .74f });
              for (int side : { -1, 1 }) {
                const auto hinge = centre + .51f * side * m;
                const auto opening =
                  (n * 11 + floor * 7 + bay * 3 + side + 5) % 13;
                houses.push ();
                houses.translate (panel_point (face - .12f * m, bottom, hinge));
                houses.rotate (-side *
                                 (door          ? .08f
                                  : opening < 3 ? 2.97f
                                                : .055f * (opening - 3)) *
                                 u::rad,
                               world_up);
                emit_box (houses,
                          -.027f * m,
                          {},
                          (.24f * side - .24f) * m,
                          .027f * m,
                          y + 2.44f * m - bottom,
                          (.24f * side + .24f) * m,
                          n % 4 ? DisplayColor (.16f, .29f, .24f)
                                : DisplayColor (.26f, .37f, .43f));
                houses.pop ();
              }
            }
          // The side windows overlook the alleys.
          for (int side : { -1, 1 })
            for (int floor = 1; floor < floors; ++floor) {
              const auto y = sill + (3.f * floor + .9f) * m;
              const auto wall = z + side * w;
              for (int bay : { -1, 1 }) {
                const auto at = x + bay * 1.92f * m;
                emit_box (houses,
                          at - .43f * m,
                          y,
                          wall - .05f * m,
                          at + .43f * m,
                          y + 1.44f * m,
                          wall + .05f * m,
                          { .14f, .19f, .18f });
                emit_box (houses,
                          at - .59f * m,
                          y - .11f * m,
                          wall - .21f * m,
                          at + .59f * m,
                          y,
                          wall + .21f * m,
                          { .72f, .68f, .57f });
              }
            }
        }
      }
      if (!plots.empty ()) {
        houses.bake_ambient_occlusion (
          1.35f * m, platform::cache_path ("ao-river-terraces.bin"));
        houses.set_texture (nullptr);
        houses.plain ();
        // Keep the central lane open. Plant the uphill corners of the
        // plots, behind the balcony line and clear of the next house.
        for (std::size_t i = 0; i < plots.size (); ++i) {
          if (i % 5 == 1)
            continue;
          const auto root = plots[i] + plan_displacement (2.8f * m, 5.55f * m);
          if (!free (root) || inland (root) < 2.f * m)
            continue;
          const auto h = height (root);
          houses.push ();
          houses.translate (at_height (root, h) - foot);
          cypress (houses, int (i), (5.f + (i * 7 % 8)) * m);
          houses.pop ();
          trees.push_back (
            { at_height (root, h), world_up, 2.f * m, .18f * m });
        }
        // A missing plot can be water or a reserved site. Never bridge
        // the gap with an unchecked segment of the lane.
        for (const auto& walk : walks) {
          std::size_t start = 0;
          for (std::size_t i = 0; i < walk.size (); ++i) {
            const bool gap = !free (walk[i]) || inland (walk[i]) < 1.f * m;
            if (gap ||
                (i > start && length (walk[i] - walk[i - 1]) > 8.f * m)) {
              if (i > start + 1)
                world.add_footpath (
                  std::span (walk).subspan (start, i - start));
              start = gap ? i + 1 : i;
            }
          }
          if (walk.size () > start + 1)
            world.add_footpath (std::span (walk).subspan (start));
        }
        for (const auto p : plots)
          places.clearings.push_back ({ site (p), 9.f * m, true });
        places.index_footprints ();
        banks.push_back ({ renderer.create_mesh (houses), foot });
        visits.push_back ({ "River terraces",
                            plots.front () - plan_displacement (6.f * m, {}) });
      }
      std::cerr << "river bend: " << plots.size () << " houses\n";
    }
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
          const int stones = 3 + (i + k * 7 + row + 12) % 3;
          const auto width = 2.f * reach / stones;
          for (int j = 0; j < stones; ++j) {
            const auto z = j * width - reach;
            const auto v = .033f * ((i + 20 + j * 7 + k * 3) % 6) - .033f * k;
            const auto face = rail ? x + w : x;
            const auto lip = (k ? .055f + v * .17f : .09f) * m;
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
            const auto stem =
              libm::cos (.093f * phase) + .44f * libm::sin (phase);
            if (stem < -.12f)
              continue;
            const auto z = reach * (j / 7.f - 1.f);
            dl.push ();
            dl.translate (
              panel_point (x + (.27f + .29f * libm::sin (phase)) * m,
                           top + (.08f + .10f * libm::cos (phase)) * m,
                           z));
            for (int k = 0; k < 8 + 7 * stem; ++k) {
              const auto b = phase + k * 2.4f * u::rad;
              dl.push ();
              dl.translate (
                panel_point (-.04f * k * m,
                             (.11f * libm::sin (b) - .003f * k * k + .12f) * m,
                             .17f * libm::cos (b) * m));
              dl.rotate (b, world_up);
              dl.rotate (b * .4f, axis_z);
              dl.scale (1.f, .12f, .55f);
              dl.color (
                DisplayColor (.19f + .08f * stem, .34f + .12f * stem, .11f));
              dl.sphere ((.12f + .044f * libm::cos (b)) * m, 5, 3);
              if (stem > .21f && k % 3 == 0) {
                dl.translate (panel_point (.08f * m, .12f * m, {}));
                dl.scale (1.f, 4.f, 1.f);
                dl.color (j % 3 ? DisplayColor (.92f, .19f, .39f)
                                : DisplayColor (.96f, .54f, .59f));
                dl.sphere (.063f * m, 5, 3);
              }
              dl.pop ();
            }
            dl.pop ();
          }
        }
        if (rail || (i + row) % 2)
          continue;
        // Leave a salt-wind gap in the lower rows and ease the crowns
        // back from the public tread. Trees finish before the masonry.
        const auto bearing =
          a + .011f * libm::sin ((i * 4.1f + row) * u::rad) * u::rad;
        const auto root = polar (
          bearing, x + (1.75f + .59f * libm::sin (7 * a + row * u::rad)) * m);
        if (std::min (offset (root) - 3.46f * m, inland (root) - 33.f * m) <
            meters_t {})
          continue;
        dl.push ();
        dl.rotate (a - bearing, world_up);
        dl.translate (panel_point (radius + offset (root), top, {}));
        const bool tall =
          (i + 3 * row + 10) % 11 == 0 || (row == 1 && (i == 9 || i == 13));
        if (tall)
          cypress (dl, i, (7.f + 1.7f * libm::sin (a * 5.f)) * m);
        else
          lemon (dl, i + 13 * row);
        trees.push_back (
          { at_height (root, datum + top), world_up, 1.83f * m, .15f * m });
        dl.pop ();
      }
      dl.pop ();
    }
    grove = renderer.create_mesh (dl);
    visits.push_back ({ "Lemon coast", lane ({}) });
    std::cerr << "orchard: " << trees.size () << " trees, " << terraces.size ()
              << " coastal solids, " << visits.size () << " atlas stops\n";
  }

  void OrchardCoast::draw (render::Renderer& renderer, position_t eye) const {
    for (const auto& bank : banks)
      if (length (plan (eye) - plan (bank.origin)) < 1400.f * u::m)
        renderer.draw_mesh_at (*bank.mesh, { Mat4::identity (), bank.origin });
    if (grove && length (plan (eye) - plan (origin)) < 750.f * u::m)
      renderer.draw_mesh_at (*grove, { Mat4::identity (), origin });
  }
}
