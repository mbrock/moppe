#include <moppe/game/market_arcade_render.hh>

#include <moppe/shared/building_render.hh>
#include <moppe/shared/mesh_primitives.hh>

#include <array>

namespace moppe::game::market {
  namespace vault {
    using namespace mesh_primitives;
    using Bent = Arcade::Bent;
    constexpr auto m = u::m;
    constexpr int strips = 20;
    constexpr DisplayColor birch { .94f, .761f, .489f };
    constexpr DisplayColor honey { .855f, .618f, .338f };
    constexpr DisplayColor chestnut { .561f, .301f, .149f };
    constexpr DisplayColor tar { .195f, .151f, .104f };
    constexpr DisplayColor green { .087f, .284f, .242f };
    constexpr DisplayColor brass { .849f, .499f, .168f };
    constexpr DisplayColor zinc { .22f, .346f, .347f };
    constexpr DisplayColor granite { .478f, .456f, .412f };

    // The soffit, front ribs and eave returns use the same cuts,
    // including where the next section widens or turns.
    meters_t width (const Bent& b, int i) {
      return (b.half_span + Arcade::eaves) * (2 * i - strips) / strips;
    }
    meters_t curve (const Bent& b, int i) {
      const auto t = scalar_value (width (b, i) / b.half_span);
      return b.spring + Arcade::crown * (1.f - t * t);
    }

    struct Carpenter {
      render::DrawList& dl;
      const Arcade& street;
      position_t origin;
      BryggaMaterials mat;
      std::vector<render::GroundContact>& contacts;
      std::vector<mov::SolidBox>& solids;
      std::vector<position_t>& lights;

      void lamp (std::size_t i) const {
        const auto bulb = street.pendant (i);
        const auto h = y_of (bulb - street.bents[i].frame.at);
        dl.material (.48f, .43f, .18f);
        emit_cyl_y (dl,
                    {},
                    {},
                    h + .1f * m,
                    h + Arcade::drop,
                    .012f * m,
                    .016f * m,
                    8,
                    tar);
        emit_cyl_y (dl,
                    {},
                    {},
                    h + .03f * m,
                    h + .131f * m,
                    .216f * m,
                    .056f * m,
                    16,
                    green);
        dl.material (.77f, .36f, .13f);
        emit_cyl_y (dl,
                    {},
                    {},
                    h + .017f * m,
                    h + .03f * m,
                    .217f * m,
                    .216f * m,
                    16,
                    brass);
        dl.material (0, .21f, .71f);
        emit_cyl_y (dl,
                    {},
                    {},
                    h - .094f * m,
                    h + .02f * m,
                    .067f * m,
                    .094f * m,
                    12,
                    { 1.f, .887f, .627f });
        dl.material (0, .82f, 0);
        lights.push_back (bulb);
      }

      // The old stone is broadest where it meets the soil. Split a
      // level seat for the iron shoe, retaining the uneven shoulders.
      // Three repeats of the grain around the girth close at the seam.
      void bearing (meters_t x,
                    meters_t floor,
                    meters_t top,
                    std::size_t stone) const {
        constexpr int sides = 12;
        struct Point {
          displacement_t at;
          DisplayColor color;
          proportion_t light;
        };
        using Ring = std::array<Point, sides>;
        Ring root, skirt, flank, cap;
        const auto phase = tau * (float (stone) * .38197f);
        const displacement_t centre = displacement (x, top, {});
        for (int i = 0; i < sides; ++i) {
          const auto a = i * tau / sides;
          const auto scale = 1.f + .055f * moppe::sin (3 * a + phase) +
                             .035f * moppe::cos (5 * a - phase);
          const auto chip = moppe::sin (4 * a + 3 * phase);
          const auto wet = .5f + .5f * moppe::cos (2 * a + phase);
          const auto point = [&] (meters_t y,
                                  meters_t r,
                                  DisplayColor tone,
                                  proportion_t light) {
            return Point { displacement (
                             x + r * moppe::cos (a), y, r * moppe::sin (a)),
                           tone,
                           light };
          };
          const meters_t foot = .246f * m * scale;
          root[i] = point (floor - .259f * m,
                           foot,
                           { .18f, .20f, .12f },
                           .24f * proportion[one]);
          skirt[i] = point (floor + (.028f + .047f * wet) * m,
                            foot,
                            { .37f - .083f * wet, .36f, .31f - .12f * wet },
                            .72f * proportion[one]);
          flank[i] = point (top - (.052f + chip * .028f) * m,
                            (.229f - .01f * chip) * m * scale,
                            granite,
                            .94f * proportion[one]);
          cap[i] = point (top,
                          .194f * m * scale,
                          { .555f, .519f, .46f },
                          1.f * proportion[one]);
        }
        dl.material (0, .79f, 0);
        dl.set_texture (mat.stone, true);
        dl.begin (render::Prim::Triangles);
        constexpr meters_t repeat = .52f * m;
        const auto vertex = [&] (const Point& point, meters_t s, meters_t t) {
          dl.color (point.color);
          dl.occlusion (point.light);
          dl.uv (scalar_value (s / repeat), scalar_value (t / repeat));
          dl.vertex (point.at);
        };
        const auto band = [&] (const Ring& low, const Ring& high) {
          for (int i = 0; i < sides; ++i) {
            const int j = (i + 1) % sides;
            const auto corner = [&] (const Point& point, int k) {
              vertex (point,
                      (.25f * k + .17f * float (stone)) * repeat,
                      y_of (point.at) - floor);
            };
            const auto& a = low[i];
            const auto& b = high[i];
            const auto& c = high[j];
            const auto& d = low[j];
            const auto normal = [&] (const Point& u, const Point& v) {
              dl.normal (unit_direction (
                normalized (cross (displacement_value (u.at - a.at),
                                   displacement_value (v.at - a.at)))));
            };
            normal (b, c);
            corner (a, i);
            corner (b, i);
            corner (c, i + 1);
            normal (c, d);
            corner (a, i);
            corner (c, i + 1);
            corner (d, i + 1);
          }
        };
        band (root, skirt);
        band (skirt, flank);
        band (flank, cap);
        dl.normal (world_up);
        const auto seat = [&] (const Point& p) {
          vertex (p, x_of (p.at), z_of (p.at));
        };
        for (int i = 0; i < sides; ++i) {
          seat (cap[(i + 1) % sides]);
          seat (cap[i]);
          seat ({ centre, { .311f, .294f, .26f }, .32f * proportion[one] });
        }
        dl.end ();
        dl.set_texture (nullptr);
        dl.occlusion (1.f * proportion[one]);
        dl.material (0, .82f, 0);
      }

      void pier (const Bent& b, int i, std::size_t n) const {
        const auto x = i ? b.half_span : -b.half_span;
        const auto g = b.feet[i], base = g + .209f * m;
        const auto h = b.spring;
        const auto block = [&] (meters_t y0,
                                meters_t y1,
                                meters_t half,
                                DisplayColor color,
                                meters_t bevel) {
          building_box (dl,
                        x - half,
                        y0,
                        -half,
                        x + half,
                        y1,
                        half,
                        color,
                        mat.timber,
                        bevel);
        };
        bearing (x, g, base, 2 * n + i);
        block (base, h + .09f * m, .105f * m, chestnut, .008f * m);
        block (base - .007f * m, base + .217f * m, .113f * m, tar, .006f * m);
        dl.material (.73f, .43f, .13f);
        block (base + .207f * m, base + .245f * m, .12f * m, brass, .004f * m);
        dl.material (0, .82f, 0);
        block (h - .208f * m, h - .108f * m, .122f * m, green, .007f * m);
        block (h - .121f * m, h, .152f * m, honey, .012f * m);
        // Paired knees receive the arch and leave the centre open.
        const auto sign = i ? -1 : 1;
        dl.push ();
        dl.translate (displacement (x, h - .647f * m, {}));
        const auto run = .566f * m;
        const auto inset = 1.f - scalar_value (run / b.half_span);
        const auto rise = .72f * m + Arcade::crown * (1.f - inset * inset);
        const auto length = hypot (run, rise);
        dl.rotate (sign * libm::atan2 (rise, run), axis_z);
        building_box (dl,
                      sign < 0 ? -length : meters_t {},
                      -.059f * m,
                      -.077f * m,
                      sign < 0 ? meters_t {} : length,
                      .059f * m,
                      .077f * m,
                      honey,
                      mat.timber,
                      .004f * m);
        dl.pop ();
        for (auto y : { h - .596f * m, h - .169f * m })
          emit_cyl_z (dl,
                      x,
                      y,
                      -.128f * m,
                      .128f * m,
                      .026f * m,
                      .026f * m,
                      8,
                      tar,
                      brass);
        contacts.push_back (
          { render::GroundContact::Kind::stone, b.foot (i), .248f * m });
        const auto solid = [&] (meters_t low, meters_t top, meters_t r) {
          const auto half = (top - low) / 2;
          solids.push_back (
            { .center = b.frame.world (displacement (x, low + half, {})),
              .x_axis = b.frame.across (),
              .y_axis = world_up,
              .z_axis = b.frame.forward,
              .half_extents = spatial_extent_in_metres (Vec3 (
                meters_value (r), meters_value (half), meters_value (r))) });
        };
        solid (g - .13f * m, base, .215f * m);
        solid (base, h + .128f * m, .11f * m);
      }

      void rib (std::size_t n) const {
        const auto& b = street.bents[n];
        dl.push ();
        dl.mult (Mat4::basis (direction_value (b.frame.across ()),
                              direction_value (world_up),
                              direction_value (b.frame.forward),
                              displacement_value (b.frame.at - origin)));
        dl.material (0, .82f, 0);
        pier (b, 0, n);
        pier (b, 1, n);
        // A projecting lower lip catches light along the curve. The
        // recessed web above it sits in the shade of the roof boards.
        dl.set_texture (mat.timber, true);
        for (int i = 0; i < strips; ++i) {
          const auto x = width (b, i), y = curve (b, i);
          const auto u = width (b, i + 1), v = curve (b, i + 1);
          const auto tangent =
            displacement_value (displacement (u - x, v - y, {}));
          for (int side : { -1, 1 }) {
            meters_t z = side * .089f * m, low {};
            const auto cut =
              [&] (meters_t high, meters_t depth, DisplayColor col) {
                const auto next = side * depth;
                const auto edge = displacement ({}, high - low, next - z);
                const auto normal =
                  unit_direction (
                    normalized (cross (tangent, displacement_value (edge)))) *
                  side;
                dl.color (col);
                building_face<4> (dl,
                                  { displacement (x, y + low, z),
                                    displacement (u, v + low, z),
                                    displacement (u, v + high, next),
                                    displacement (x, y + high, next) },
                                  normal);
                z = next;
                low = high;
              };
            cut (.021f * m, .122f * m, birch);
            cut (.059f * m, .122f * m, green);
            cut (.073f * m, .096f * m, chestnut);
            dl.occlusion (.72f * proportion[one]);
            cut (.154f * m, .096f * m, birch);
            cut (.19f * m, .107f * m, chestnut);
            dl.occlusion (1.f * proportion[one]);
          }
          dl.color (honey);
          const auto norm = unit_direction (
            normalized (cross (tangent, direction_value (axis_z))));
          const auto a = -.089f * m, t = .089f * m;
          building_face<4> (dl,
                            { displacement (x, y, a),
                              displacement (u, v, a),
                              displacement (u, v, t),
                              displacement (x, y, t) },
                            norm);
        }
        dl.set_texture (nullptr);
        if (street.lit (n))
          lamp (n);
        dl.pop ();
      }

      void cover (const Bent& a, const Bent& b, bool start, bool end) const {
        // Build a ruled strip between the two frames, even on a bend.
        // Each section is used verbatim at the next joint.
        const auto at = [&] (const Bent& k, int i, meters_t lift) {
          const auto over =
            &k == &a ? (start ? -.107f : 0.f) : (end ? .107f : 0.f);
          return k.frame.at - origin + along (k.frame.across (), width (k, i)) +
                 along (world_up, curve (k, i) + lift) +
                 along (k.frame.forward, over * m);
        };
        constexpr auto open = 1.f * proportion[one];
        constexpr auto joint = .42f * proportion[one];
        const auto face = [&] (displacement_t p,
                               displacement_t q,
                               displacement_t r,
                               displacement_t s,
                               direction_t normal,
                               proportion_t near = 1.f * proportion[one],
                               proportion_t far = 1.f * proportion[one]) {
          // A turn or change of span twists the sheet. Give each
          // triangle its own plane, including on the inside of a bend.
          const auto triangle =
            [&] (displacement_t u, displacement_t v, proportion_t last) {
              auto n = normalized (
                cross (displacement_value (u - p), displacement_value (v - p)));
              const bool flip = dot (n, direction_value (normal)) < 0.f;
              if (flip)
                n = -n;
              dl.normal (n);
              const auto vertex = [&] (displacement_t at, proportion_t light) {
                // Project all the ceiling boards on the same plane so
                // the grain doesn't turn at a triangle or shading cut.
                model_mesh::project_uv (dl, at, normal);
                dl.occlusion (light);
                dl.vertex (at);
              };
              vertex (p, near);
              if (flip)
                vertex (v, last);
              vertex (u, far);
              if (!flip)
                vertex (v, last);
            };
          dl.begin (render::Prim::Triangles);
          triangle (q, r, far);
          triangle (r, s, near);
          dl.end ();
        };
        const auto under = .184f * m, top = .259f * m;
        dl.material (0, .88f, 0);
        dl.set_texture (mat.timber, true);
        for (int i = 0; i < strips; ++i) {
          dl.color (i % 4 == 1 ? honey : birch);
          const auto p = at (a, i, under), q = at (b, i, under);
          const auto r = at (b, i + 1, under), s = at (a, i + 1, under);
          const auto edge = (q - p) / 8, next = (r - s) / 8;
          face (p, p + edge, s + next, s, -world_up, joint, open);
          face (q - edge, q, r, r - next, -world_up, open, joint);
          face (p + edge, q - edge, r - next, s + next, -world_up);
        }
        dl.set_texture (nullptr);
        dl.material (.32f, .54f, 0);
        for (int i = 0; i < strips; ++i) {
          dl.color (zinc);
          face (at (a, i, top),
                at (a, i + 1, top),
                at (b, i + 1, top),
                at (b, i, top),
                world_up);
          dl.color (green);
          if (start)
            face (at (a, i, under),
                  at (a, i + 1, under),
                  at (a, i + 1, top),
                  at (a, i, top),
                  -a.frame.forward);
          if (end)
            face (at (b, i, under),
                  at (b, i + 1, under),
                  at (b, i + 1, top),
                  at (b, i, top),
                  b.frame.forward);
        }
        for (int i : { 0, strips }) {
          const auto side = i ? a.frame.across () : -a.frame.across ();
          dl.color (green);
          face (
            at (a, i, {}), at (a, i, top), at (b, i, top), at (b, i, {}), side);
          dl.color (tar);
          face (at (a, i, {}),
                at (a, i, under),
                at (b, i, under),
                at (b, i, {}),
                -side);
        }
      }
    };
  }

  void draw_arcade (render::DrawList& dl,
                    const Arcade& street,
                    BryggaMaterials mat,
                    std::vector<render::GroundContact>& contacts,
                    std::vector<mov::SolidBox>& solids,
                    std::vector<position_t>& lights) {
    if (street.bents.empty ())
      return;
    const vault::Carpenter shop { dl,    street,   street.bents[0].frame.at,
                                  mat,   contacts, solids,
                                  lights };
    for (std::size_t i = 0; i < street.bents.size (); ++i) {
      shop.rib (i);
      if (i > 0)
        shop.cover (street.bents[i - 1],
                    street.bents[i],
                    i == 1,
                    i + 1 == street.bents.size ());
    }
    dl.material (0, .78f, 0);
  }
}
