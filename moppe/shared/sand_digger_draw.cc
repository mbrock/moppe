#include <moppe/shared/sand_digger.hh>

#include <moppe/game/k5_digger_model.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/tube.hh>
#include <moppe/shared/country_models.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game::sand::detail {
  namespace {
    using render::DrawList;
    using render::Prim;
    constexpr auto mm = .001f * m;
    constexpr DisplayColor ochre (.852f, .625f, .254f);
    constexpr DisplayColor enamel (.941f, .709f, .322f);
    constexpr DisplayColor rubber (.157f, .159f, .166f);
    constexpr DisplayColor lip (.257f, .249f, .244f);
    constexpr DisplayColor steel (.541f, .545f, .526f);
    constexpr DisplayColor dark (.21f, .206f, .199f);
    constexpr DisplayColor black (.091f, .091f, .095f);

    displacement_t point (Link p, meters_t z = {}) {
      return displacement (p.x, p.y, z);
    }

    void tube (DrawList& dl,
               displacement_t a,
               displacement_t b,
               meters_t r,
               DisplayColor color,
               int sides = 9) {
      dl.begin (Prim::Triangles);
      dl.color (color);
      render::tube (dl,
                    position_t {} + quantity_cast<isq::position_vector> (a),
                    position_t {} + quantity_cast<isq::position_vector> (b),
                    r,
                    sides);
      dl.end ();
    }

    void block (DrawList& dl,
                displacement_t at,
                displacement_t size,
                DisplayColor color,
                radians_t angle = {}) {
      dl.push ();
      dl.translate (at);
      if (angle != radians_t {})
        dl.rotate (angle, 0, 0, 1);
      dl.scale (displacement_value (size));
      dl.color (color);
      dl.cube (1.f);
      dl.pop ();
    }

    void face (DrawList& dl,
               displacement_t a,
               displacement_t b,
               displacement_t c,
               DisplayColor color) {
      const auto n =
        cross (displacement_value (b - a), displacement_value (c - a));
      if (length2 (n) < 1e-14f)
        return;
      dl.normal (normalized (n));
      dl.color (color);
      dl.vertex (a);
      dl.vertex (b);
      dl.vertex (c);
    }

    void quad (DrawList& dl,
               displacement_t a,
               displacement_t b,
               displacement_t c,
               displacement_t d,
               DisplayColor color) {
      face (dl, a, b, c, color);
      face (dl, a, c, d, color);
    }

    void base_cross (DrawList& dl) {
      dl.material (.21f, .46f, .26f);
      for (int i = 0; i < 2; ++i) {
        dl.push ();
        if (i)
          dl.rotate (.5f * PI * u::rad, 0, 1, 0);
        tube (dl,
              displacement (-274 * mm, 32 * mm, {}),
              displacement (274 * mm, 32 * mm, {}),
              17 * mm,
              ochre,
              12);
        for (auto s : { -1, 1 }) {
          tube (dl,
                displacement (s * 267 * mm, 32 * mm, {}),
                displacement (s * 291 * mm, 32 * mm, {}),
                21 * mm,
                rubber);
          tube (dl,
                displacement (s * 286 * mm, 32 * mm, {}),
                displacement (s * 289 * mm, 32 * mm, {}),
                22 * mm,
                black);
        }
        dl.pop ();
      }
      const auto stem = [&] (int a, int b, int r, DisplayColor c) {
        tube (dl,
              displacement ({}, a * mm, {}),
              displacement ({}, b * mm, {}),
              r * mm,
              c,
              14);
      };
      stem (29, 284, 23, ochre);
      stem (106, 180, 35, ochre);
      stem (92, 105, 30, steel);
      stem (178, 184, 37, enamel);
      stem (253, 270, 54, dark);
    }

    void saddle_shell (DrawList& dl) {
      struct Line {
        int x, y, w;
      };
      constexpr Line profile[] = { { -146, 324, 88 }, { -108, 288, 133 },
                                   { -24, 274, 134 }, { 39, 272, 107 },
                                   { 95, 294, 64 },   { 117, 299, 47 } };
      const auto grid = [&] (int i, int j) {
        const auto [x, y, w] = profile[i];
        const auto a = (j - 4) * .25f;
        return displacement (x * mm, (y + 18 * a * a) * mm, w * a * mm);
      };
      dl.material (.02f, .71f, .21f);
      dl.begin (Prim::Triangles);
      for (int i = 0; i < 5; ++i)
        for (int j = 0; j < 8; ++j)
          quad (dl,
                grid (i, j),
                grid (i, j + 1),
                grid (i + 1, j + 1),
                grid (i + 1, j),
                j == 0 || j == 7 ? dark : rubber);
      dl.end ();
      for (int j : { 0, 8 })
        for (int i = 0; i < 5; ++i)
          tube (dl, grid (i, j), grid (i + 1, j), 9 * mm, lip);
      for (int i : { 0, 5 })
        for (int j = 0; j < 8; ++j)
          tube (dl, grid (i, j), grid (i, j + 1), 9 * mm, rubber);
      for (int s : { -1, 1 })
        tube (dl,
              displacement (-141 * mm, 329 * mm, s * 81 * mm),
              displacement (-163 * mm, 397 * mm, s * 62 * mm),
              12 * mm,
              rubber);
      tube (dl,
            displacement (-163 * mm, 397 * mm, -62 * mm),
            displacement (-163 * mm, 397 * mm, 62 * mm),
            12 * mm,
            dark);
    }

    void arm (DrawList& dl, const Mechanism& a) {
      dl.material (.24f, .50f, .32f);
      tube (dl, displacement ({}, 153 * mm, {}), point (a.pin), 19 * mm, ochre);
      for (int s : { -1, 1 }) {
        const auto z = s * 22 * mm;
        auto bar = [&] (Link start, Link end, DisplayColor color) {
          const auto axis = end - start;
          const auto centre = (start + end) * (.5f * scale_factor[one]);
          const auto len =
            std::hypot (meters_value (axis.x), meters_value (axis.y)) * m;
          block (dl,
                 point (centre, z),
                 displacement (len + 8 * mm, 22 * mm, 13 * mm),
                 color,
                 libm::atan2 (axis.y, axis.x));
        };
        bar (a.pin, a.nose, ochre);
        bar (a.nose, a.rocker, enamel);
        bar (a.elbow, a.rocker, enamel);
        bar (a.elbow, a.pin, ochre);
        bar (a.rocker, a.bearing, ochre);
      }
      for (auto bolt : { a.pin, a.nose, a.elbow, a.rocker, a.bearing }) {
        tube (dl, point (bolt, -34 * mm), point (bolt, 34 * mm), 9 * mm, steel);
        for (int s : { -1, 1 }) {
          tube (dl,
                point (bolt, s * 29 * mm),
                point (bolt, s * 32 * mm),
                14 * mm,
                lip);
          tube (dl,
                point (bolt, s * 32 * mm),
                point (bolt, s * 37 * mm),
                9 * mm,
                steel,
                6);
        }
      }
      for (int i = 0; i < 2; ++i) {
        const auto z = (i ? -1 : 1) * 100 * mm;
        const auto a0 = point (a.handle[i], z * .32f);
        const auto centre = point (a.grip[i], z);
        const auto axis = along (direction_of (centre - a0), 56 * mm);
        tube (dl, a0, centre - axis, 11 * mm, enamel);
        tube (dl, centre - axis, centre + axis, 18 * mm, rubber, 12);
        tube (dl, centre + axis, centre + axis * 1.11f, 20 * mm, black);
        tube (dl, centre - axis, centre - axis * .87f, 20 * mm, black);
        for (int j = -3; j <= 3; ++j) {
          const auto rib = centre + axis * (j * .225f);
          tube (dl, rib, rib + axis * .045f, 19 * mm, dark);
        }
      }
    }

    void shovel_shell (DrawList& dl, const Mechanism& a) {
      constexpr Link profile[] = {
        { 773 * mm, 12 * mm }, { 841 * mm, 9 * mm },  { 889 * mm, 22 * mm },
        { 916 * mm, 49 * mm }, { 919 * mm, 99 * mm }, { 871 * mm, 156 * mm }
      };
      const auto v = [&] (int i, int s) {
        return point (a.bucket (profile[i]), s * 72 * mm);
      };
      dl.material (.31f, .59f, .27f);
      dl.begin (Prim::Triangles);
      for (int i = 0; i < 5; ++i)
        quad (dl,
              v (i, -1),
              v (i, 1),
              v (i + 1, 1),
              v (i + 1, -1),
              i == 0 ? lip : dark);
      for (int i = 1; i < 5; ++i) {
        face (dl, v (0, 1), v (i, 1), v (i + 1, 1), rubber);
        face (dl, v (0, -1), v (i + 1, -1), v (i, -1), rubber);
      }
      dl.end ();
      for (int s : { -1, 1 }) {
        tube (dl, v (0, s), v (5, s), 4 * mm, lip);
        for (int i = 0; i < 5; ++i)
          tube (dl, v (i, s), v (i + 1, s), 3 * mm, dark);
        tube (dl,
              point (a.bearing, s * 72 * mm),
              point (a.bearing, s * 77 * mm),
              9 * mm,
              steel,
              6);
      }
      tube (dl, v (0, -1), v (0, 1), 8 * mm, black);
      for (int z : { -57, -21, 21, 57 })
        block (dl,
               point (a.bucket ({ 764 * mm, 15 * mm }), z * mm),
               displacement (52 * mm, 17 * mm, 17 * mm),
               black,
               a.curl);
    }

    void sand_load (DrawList& dl, const Mechanism& a, cubic_meters_t load) {
      if (load <= cubic_meters_t {})
        return;
      const auto filled = scalar_value (load / shovel);
      const auto rim = [&] (int i, int j) {
        const auto t = i * .125f;
        const auto z = (j - 3) * .333333f;
        const auto x =
          869.f + (t - .5f) * 136.f * (.35f + .65f * filled) - 33.f * filled;
        const auto h = 24.f + filled * (16.f + 88.f * t +
                                        28.f * (1.f - z * z) *
                                          (1.f - 4.f * (t - .5f) * (t - .5f)));
        return point (a.bucket ({ x * mm, h * mm }), z * 68.f * mm);
      };
      dl.material (0.f, .97f, .01f);
      dl.begin (Prim::Triangles);
      for (int i = 0; i < 8; ++i)
        for (int j = 0; j < 6; ++j) {
          const auto b = speck (i * 23 + j).numerical_value_in (one);
          quad (
            dl,
            rim (i, j),
            rim (i, j + 1),
            rim (i + 1, j + 1),
            rim (i + 1, j),
            DisplayColor (.744f + .15f * b, .57f + .14f * b, .369f + .09f * b));
        }
      dl.end ();
    }

    void country_digger (DrawList& dl,
                         const SandPlay& p,
                         const Mechanism& a,
                         render::Renderer* r) {
      namespace kit = k5_digger_model;
      const auto far =
        displacement (dl.matrix ().transform_point ({})).magnitude () > 4 * m;
      auto place = [&] (const model_mesh::Mesh& assembly,
                        Link at = {},
                        radians_t angle = {}) {
        dl.push ();
        dl.translate (point (at));
        dl.rotate (angle, 0, 0, 1);
        country::model (dl, r, assembly);
        dl.pop ();
      };
      auto angle = [] (Link v) { return libm::atan2 (v.y, v.x); };
      place (far ? kit::pedestal_far : kit::pedestal);
      dl.rotate (-p.digger.yaw, 0, 1, 0);
      place (far ? kit::turntable_far : kit::turntable);
      place (far ? kit::lever_far : kit::lever, a.pin, angle (a.elbow - a.pin));
      place (far ? kit::short_grip_far : kit::short_grip,
             a.handle[0],
             angle (a.grip[0] - a.handle[0]) - angle ({ -22 * mm, 171 * mm }));
      place (far ? kit::long_grip_far : kit::long_grip,
             a.handle[1],
             angle (a.grip[1] - a.handle[1]) - angle ({ 126 * mm, 296 * mm }));

      const auto& c = p.country.course;
      if (p.country.active && (c.crossing == country::ferry || c.lifting)) {
        // The bike rides at nose height + 5 mm. Terminate both telescoping
        // links on the inboard yoke so neither cuts through the bike.
        const Link deck { country::radius, a.nose.y };
        place (far ? kit::fork_far : kit::fork, deck);
        place (far ? kit::yoke_far : kit::yoke, deck);
        auto slide = [&] (Link from, Link to) {
          place (far ? kit::sleeve_far : kit::sleeve, from, angle (to - from));
          place (far ? kit::piston_far : kit::piston, to, angle (from - to));
        };
        slide (a.pin, deck + Link { -105 * mm, {} });
        slide (a.elbow, deck + Link { -105 * mm, 90 * mm });
        return;
      }
      place (far ? kit::boom_far : kit::boom, a.pin, p.digger.boom);
      place (
        far ? kit::tie_far : kit::tie, a.elbow, angle (a.rocker - a.elbow));
      place (far ? kit::knuckle_far : kit::knuckle, a.nose, a.curl);
      place (far ? kit::scoop_far : kit::scoop, a.nose, a.curl);
      if (p.country.active && c.crossing == country::bridge && c.loaded)
        place (far ? kit::plank_far : kit::plank, a.nose);
      sand_load (dl,
                 a,
                 p.country.active && c.loaded && c.crossing != country::bridge
                   ? shovel
                   : p.digger.load);
    }

    void landing_mark (DrawList& dl, const SandPlay& play) {
      const auto& d = play.digger;
      const auto pouring = d.load > cubic_meters_t {} || d.dump;
      const auto at = swing (d.bearing, (pouring ? .692f : .747f) * m);
      const auto tint = pouring ? DisplayColor (.41f, .936f, .738f)
                                : DisplayColor (1.f, .774f, .329f);
      dl.lit (false);
      for (int i = 0; i < 26; ++i) {
        const auto arc = [&] (int j) {
          const auto a = (PI2 * j / 26.f) * u::rad;
          const auto q = at + plan_displacement (.097f * m * libm::cos (a),
                                                 .097f * m * libm::sin (a));
          return displacement (x_of (q), level (play, q) + .008f * m, z_of (q));
        };
        const auto v = displacement ({}, 6 * mm, {});
        tube (dl,
              arc (i),
              arc (i + 1),
              6 * mm,
              pouring ? DisplayColor (.129f, .379f, .294f)
                      : DisplayColor (.605f, .324f, .062f),
              5);
        tube (dl, arc (i) + v, arc (i + 1) + v, 4 * mm, tint, 5);
      }
      dl.lit (true);
    }
  }

  void draw_digger (DrawList& dl,
                    const SandPlay& p,
                    bool casting,
                    render::Renderer* r) {
    const auto& d = p.digger;
    const auto a = mechanism (d.boom, d.curl);
    if (!casting && (d.riding || p.crew.catching) && !p.country.active)
      landing_mark (dl, p);
    const auto saved = dl.state ();
    dl.state ().cull = false;
    dl.push ();
    dl.translate (displacement (x_of (axle), spindle (p), z_of (axle)));
    if (!p.natural && r) {
      country_digger (dl, p, a, r);
    } else {
      base_cross (dl);
      dl.rotate (-d.yaw, 0, 1, 0);
      saddle_shell (dl);
      arm (dl, a);
      shovel_shell (dl, a);
      sand_load (dl, a, d.load);
    }
    dl.pop ();
    dl.state (saved);
  }

  void ground_patch (DrawList& dl, const SandPlay& p, bool close) {
    if (p.turf.empty () || p.depth.empty ())
      return;
    const auto stride = close ? 1 : 3;
    const auto count = (width - 1) / stride + 1;
    const auto rows_drawn = (height_rows - 1) / stride + 1;
    std::vector<render::Vertex> verts;
    std::vector<std::uint16_t> tris;
    verts.reserve (count * rows_drawn);
    tris.reserve ((count - 1) * (rows_drawn - 1) * 6);
    dl.material (0.f, .965f, .016f);
    const auto writer = dl.vertex_writer ();
    const auto level_at = [&] (int i, int j) {
      if (i >= 0 && j >= 0 && i < columns && j < rows)
        return p.depth[index (i, j)];
      i = std::clamp (i, -apron, columns + apron - 1);
      j = std::clamp (j, -apron, rows + apron - 1);
      return p.turf[sample (i, j)] + patch (i, j).height;
    };
    for (int j = 0; j < rows_drawn; ++j)
      for (int i = 0; i < count; ++i) {
        const auto u = i * stride - apron, v = j * stride - apron;
        const auto skin = patch (u, v);
        const auto at = location (u, v);
        const auto y = level_at (u, v);
        const auto nx = level_at (u - 1, v) - level_at (u + 1, v);
        const auto nz = level_at (u, v - 1) - level_at (u, v + 1);
        const auto n = unit_direction (
          normalized (displacement_value (displacement (nx, cell * 2, nz))));
        const auto k = sample (u, v);
        const auto warm =
          .91f + .85f * meters_value (skin.height) -
          .22f * skin.fade.numerical_value_in (one) +
          .128f * (speck (k + 371).numerical_value_in (one) - .5f);
        const auto delta = meters_value (y - p.turf[k] - skin.height);
        const auto damp = std::clamp (-delta / .038f, 0.f, 1.f);
        const auto shade = warm * (1.f - .26f * damp);
        verts.push_back (writer.pack (displacement (x_of (at), y, z_of (at)),
                                      n,
                                      { shade * .811f,
                                        shade * (.69f - .045f * damp),
                                        shade * (.513f - .078f * damp) }));
        if (i && j) {
          const int a = j * count + i;
          for (int t : { a - count - 1, a - 1, a - count, a - count, a - 1, a })
            tris.push_back (static_cast<std::uint16_t> (t));
        }
      }
    dl.append_triangles (verts, tris);
  }
}
