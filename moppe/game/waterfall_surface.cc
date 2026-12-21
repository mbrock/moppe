#include <moppe/game/waterfall_surface.hh>

#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/river.hh>
#include <moppe/terrain/river_surface.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <iostream>
#include <numbers>
#include <ranges>
#include <vector>

namespace moppe::game {
  namespace {
    using span_coordinate_t = quantity<span_coordinate[one], float>;

    constexpr std::array<span_coordinate_t, 7> cross_positions = {
      -1.0f * span_coordinate[one],  -0.68f * span_coordinate[one],
      -0.34f * span_coordinate[one], 0.0f * span_coordinate[one],
      0.34f * span_coordinate[one],  0.68f * span_coordinate[one],
      1.0f * span_coordinate[one]
    };
    constexpr std::array<proportion_t, 7> cross_opacity = {
      0.0f * proportion[one], 0.72f * proportion[one], 0.94f * proportion[one],
      1.0f * proportion[one], 0.94f * proportion[one], 0.72f * proportion[one],
      0.0f * proportion[one]
    };
    constexpr int vertical_sections = 7;

    position_t cell_position (terrain::CellIndex cell,
                              const map::SurfaceGeometry& surface) {
      const auto& domain = surface.domain ();
      const std::size_t x = cell.value % domain.width ();
      const std::size_t z = cell.value / domain.width ();
      const plan_position_t at =
        plan_position (static_cast<float> (x) * domain.spacing_x (),
                       static_cast<float> (z) * domain.spacing_z ());
      return terrain::at_elevation (
        at,
        spatial::sample<terrain::surface_elevation> (
          surface, at_height (at, 0.0f * u::m)));
    }

    struct CurtainVertex {
      position_t position;
      direction_t normal;
      proportion_t u;     // across, from one edge to the other
      meters_t v;         // down the fall
      proportion_t depth; // the river's, over 2.5 m
      proportion_t opacity;
    };

    void emit (render::DrawList& draw, const CurtainVertex& vertex) {
      draw.color (1.0f,
                  vertex.depth.numerical_value_in (one),
                  1.0f,
                  vertex.opacity.numerical_value_in (one));
      draw.normal (direction_value (vertex.normal));
      draw.uv (vertex.u.numerical_value_in (one), meters_value (vertex.v));
      draw.vertex (position_value (vertex.position));
    }
  }

  render::MeshPtr fountain_water (render::Renderer& renderer, Fountain kind) {
    // The lip and bib positions match tools/figure/{city,wayside}.py.
    const bool city = kind == Fountain::City;
    const int count = city ? 8 : 4;
    const meters_t level = (city ? .58f : .526f) * u::m;
    const meters_t rim = (city ? 1.63f : 1.36f) * u::m;
    const meters_t lip = (city ? .94f : .54f) * u::m;
    const meters_t height = (city ? 1.91f : 1.073f) * u::m;
    const meters_t run = (city ? .39f : .31f) * u::m;
    const meters_t initial = (city ? .04f : .22f) * u::m;
    constexpr radians_t tau = 2 * std::numbers::pi_v<float> * u::rad;
    const direction_t up = unit_direction (Vec3 (0, 1, 0));
    render::DrawList draw;
    render::DrawState state;
    state.blend = true;
    state.depth_write = false;
    state.cull = false;
    draw.state (state);
    draw.lit (false);
    draw.fogged (true);
    draw.begin (render::Prim::Triangles);
    // Each sector measures UV in metres from its nearest splash. Emit
    // the entire pool first so that the jets blend over the surface.
    draw.color (0, 0, 0, 1);
    draw.normal (direction_value (up));
    const auto radial = [] (radians_t a) {
      return unit_direction (Vec3 (libm::cos (a), 0, libm::sin (a)));
    };
    for (int i = 0; i < count; ++i) {
      const displacement_t hit = along (radial (tau * i / count), lip + run);
      const auto pool = [&] (displacement_t p) {
        const auto uv = displacement_value (p - hit);
        draw.uv (uv[0], uv[2]);
        draw.vertex (p + along (up, level));
      };
      for (int j = 0; j < 32 / count; ++j) {
        const int k = (32 / count) * i + j - 16 / count;
        pool (displacement (Vec3 (0, 0, 0)));
        pool (along (radial (tau * (k + 1) / 32), rim));
        pool (along (radial (tau * k / 32), rim));
      }
    }
    draw.end ();
    draw.begin (render::Prim::Quads);
    for (int i = 0; i < count; ++i) {
      const direction_t out = radial (tau * i / count);
      const direction_t side = radial (tau * i / count + tau / 4);
      const auto stream = [&] (int step, int spoke) {
        const auto t = step / 12.f;
        const meters_t gravity = height - level - initial;
        const meters_t drop = t * (initial + t * gravity);
        const direction_t perpendicular = direction_of (
          along (out, initial + 2 * t * gravity) + along (up, run));
        const radians_t angle = tau * spoke / 8;
        const direction_t n =
          unit_direction (direction_value (side) * libm::cos (angle) +
                          direction_value (perpendicular) * libm::sin (angle));
        const meters_t radius =
          (city ? .056f : .029f) * u::m / std::sqrt (1 + 3 * t);
        draw.color (1, 0, 0, .74f);
        draw.normal (direction_value (n));
        draw.uv ((i + spoke / 8.f) * .13f, meters_value (drop));
        draw.vertex (along (out, lip + run * t) + along (up, height - drop) +
                     along (n, radius));
      };
      for (int j = 0; j < 12; ++j)
        for (int k = 0; k < 8; ++k) {
          stream (j, k);
          stream (j + 1, k);
          stream (j + 1, k + 1);
          stream (j, k + 1);
        }
    }
    draw.end ();
    return renderer.create_mesh (draw);
  }

  render::DrawList
  build_waterfall_curtains (const map::SurfaceGeometry& surface,
                            const terrain::RiverNetwork& rivers) {
    render::DrawList draw;
    render::DrawState state;
    state.blend = true;
    state.depth_write = false;
    state.cull = false;
    draw.state (state);
    draw.lit (false);
    draw.fogged (true);

    const plan_extent_t period = plan_extent (surface.domain ().period_x (),
                                              surface.domain ().period_z ());
    draw.begin (render::Prim::Triangles);
    for (const terrain::Waterfall& waterfall : rivers.waterfalls) {
      position_t lip = cell_position (waterfall.lip_cell, surface);
      position_t foot = terrain::nearest_image (
        cell_position (waterfall.foot_cell, surface), lip, period);
      // The fall seen from above.
      const displacement_t fall = foot - lip;
      const displacement_t level_fall =
        displacement (x_of (fall), {}, z_of (fall));
      const meters_t run = level_fall.magnitude ();
      if (run < 1e-4f * u::m || y_of (fall) >= 0.f * u::m)
        continue;
      const direction_t downstream = direction_of (level_fall);
      const direction_t across = -spatial::left_of (downstream);
      // A waterfall pinches at its rock lip. Discharge width remains the
      // upper bound, while the selected nickpoint's physical run prevents a
      // steep one-cell fall from becoming a valley-wide translucent board.
      const meters_t width =
        std::min (terrain::river_width (waterfall.contributing_area),
                  std::max (1.5f * u::m, 2.4f * run));
      const meters_t depth = terrain::waterfall_depth (waterfall);
      position_value (lip)[1] += meters_value (depth);
      position_value (foot)[1] += meters_value (depth);
      const meters_t lip_y =
        static_cast<float> (position_value (lip)[1]) * u::m;
      const meters_t foot_y =
        static_cast<float> (position_value (foot)[1]) * u::m;
      // These are usually rapids on a sloping bed. Only a sheer drop
      // can carry a detached arc. Limit the air beneath the foam even
      // on long runs, where a full parabola floats metres off the rock.
      const meters_t drop = lip_y - foot_y;
      const meters_t lift = std::min (
        .25f * drop,
        .14f * u::m +
          std::clamp (.24f * (drop - .8f * run), 0.f * u::m, 1.1f * u::m));

      std::array<std::array<CurtainVertex, cross_positions.size ()>,
                 vertical_sections>
        rows;
      for (int row = 0; row < vertical_sections; ++row) {
        const blend_weight_t t = static_cast<float> (row) /
                                 static_cast<float> (vertical_sections - 1) *
                                 blend_weight[one];
        const blend_weight_t crest =
          quantity_cast<blend_weight> (4.f * t * (1.f * blend_weight[one] - t));
        position_t center = lip + quantity_cast<isq::position_vector> (
                                    along (downstream, meters_t (run * t)));
        position_value (center)[1] =
          meters_value (lip_y - meters_t (drop * t) + meters_t (lift * crest));
        const meters_t local_width =
          width * std::lerp (1.0f, 1.22f, t.numerical_value_in (one));
        const displacement_t along_fall =
          along (downstream, run) +
          displacement ({},
                        4.f * (1.f - 2.f * t.numerical_value_in (one)) * lift -
                          drop,
                        {});
        const direction_t normal = unit_direction (normalized (
          cross (direction_value (across), displacement_value (along_fall))));
        for (std::size_t column = 0; column < cross_positions.size ();
             ++column) {
          const span_coordinate_t cross = cross_positions[column];
          rows[row][column] = {
            .position =
              center + quantity_cast<isq::position_vector> (
                         along (across, meters_t (0.5f * local_width * cross))),
            .normal = normal,
            .u = (0.5f * (cross + 1.0f * span_coordinate[one]))
                   .numerical_value_in (one) *
                 proportion[one],
            .v = meters_t (t * hypot (run, foot_y - lip_y)),
            .depth = std::clamp (proportion_t (depth / (2.5f * u::m)),
                                 0.06f * proportion[one],
                                 1.0f * proportion[one]),
            .opacity = std::min (1.f, 1.2f * crest.numerical_value_in (one)) *
                       cross_opacity[column]
          };
        }
      }

      for (int row = 0; row + 1 < vertical_sections; ++row)
        for (std::size_t column = 0; column + 1 < cross_positions.size ();
             ++column) {
          emit (draw, rows[row][column]);
          emit (draw, rows[row + 1][column]);
          emit (draw, rows[row + 1][column + 1]);
          emit (draw, rows[row][column]);
          emit (draw, rows[row + 1][column + 1]);
          emit (draw, rows[row][column + 1]);
        }
    }
    draw.end ();
    return draw;
  }

  void WaterfallSurface::rebuild (render::Renderer& renderer,
                                  const map::SurfaceGeometry& surface,
                                  const terrain::RiverNetwork& rivers) {
    // The renderer tests each mesh's bounds against the frustum, including
    // across a world seam. One mesh for the entire island defeats that
    // test, even when the player is in a tunnel or far from any river.
    clear ();
    const auto& grid = surface.domain ();
    const auto count = [] (meters_t period) {
      // Roughly a view distance on foot. Bound the number of draws
      // over all nine images even on very large maps.
      return std::clamp (
        std::size_t (std::ceil (meters_value (period) / 10000.f)),
        std::size_t (1),
        std::size_t (8));
    };
    const auto nx = count (grid.period_x ());
    const auto nz = count (grid.period_z ());
    std::vector<terrain::RiverNetwork> groups (nx * nz);
    for (const auto& fall : rivers.waterfalls) {
      if (fall.lip_cell.value >= surface.size () ||
          fall.foot_cell.value >= surface.size ())
        continue;
      const auto [x, z] = grid.index (fall.lip_cell.value);
      groups[(z * nz / grid.height ()) * nx + x * nx / grid.width ()]
        .waterfalls.push_back (fall);
    }
    for (const auto& group : groups) {
      if (group.waterfalls.empty ())
        continue;
      const auto draw = build_waterfall_curtains (surface, group);
      if (!draw.empty ())
        if (auto mesh = renderer.create_mesh (draw))
          m_groups.push_back (std::move (mesh));
    }
    // Where the tallest falls are, to aim a shot at (docs/features.md).
    std::vector<const terrain::Waterfall*> tallest;
    for (const terrain::Waterfall& waterfall : rivers.waterfalls)
      tallest.push_back (&waterfall);
    std::ranges::sort (tallest, std::greater {}, &terrain::Waterfall::drop);
    std::cerr << "moppe: waterfalls: " << tallest.size () << std::endl;
    for (const terrain::Waterfall* waterfall : tallest | std::views::take (8)) {
      const position_t lip = cell_position (waterfall->lip_cell, surface);
      const position_t foot = cell_position (waterfall->foot_cell, surface);
      std::cerr << "moppe: waterfalls: " << meters_value (waterfall->drop)
                << " m at " << position_value (lip)[0] << " "
                << position_value (lip)[1] << " " << position_value (lip)[2]
                << ", its foot at " << position_value (foot)[0] << " "
                << position_value (foot)[1] << " " << position_value (foot)[2]
                << std::endl;
    }
    m_period = plan_extent (surface.domain ().period_x (),
                            surface.domain ().period_z ());
  }

  void WaterfallSurface::clear () {
    m_groups.clear ();
  }

  void WaterfallSurface::draw (render::Renderer& renderer,
                               const position_t& camera) const {
    if (empty ())
      return;
    const plan_position_t eye = plan (camera);
    const meters_t period_x = plan_value (m_period).x () * u::m;
    const meters_t period_z = plan_value (m_period).z () * u::m;
    const meters_t base_x =
      std::floor ((x_of (eye) / period_x).numerical_value_in (one)) * period_x;
    const meters_t base_z =
      std::floor ((z_of (eye) / period_z).numerical_value_in (one)) * period_z;
    for (int z = -1; z <= 1; ++z)
      for (int x = -1; x <= 1; ++x) {
        const auto model = Mat4::translation (
          Vec3 (meters_value (base_x + static_cast<float> (x) * period_x),
                0.0f,
                meters_value (base_z + static_cast<float> (z) * period_z)));
        for (const auto& group : m_groups)
          renderer.draw_waterfalls (*group, model);
      }
  }
}
