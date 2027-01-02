#include <moppe/shared/sand_play.hh>

#include <moppe/game/k5_sand_model.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/tube.hh>
#include <moppe/shared/country_models.hh>
#include <moppe/shared/model_mesh.hh>
#include <moppe/shared/riga_sites.hh>
#include <moppe/shared/sand_digger.hh>
#include <moppe/shared/sand_play_detail.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game::sand {
  namespace detail {
    using render::DrawList;
    using render::Prim;
    constexpr auto mm = .001f * m;
    constexpr DisplayColor sand_gold (.87f, .714f, .448f);
    constexpr DisplayColor wet (.623f, .43f, .25f);
    constexpr DisplayColor cream (.995f, .902f, .728f);
    constexpr DisplayColor blue (.051f, .459f, .683f);
    constexpr DisplayColor aqua (.069f, .723f, .813f);
    constexpr DisplayColor coral (.947f, .203f, .074f);
    constexpr DisplayColor yellow (1.f, .656f, .099f);
    constexpr DisplayColor mint (.262f, .988f, .733f);

    // Low dark pockets at the timber edge and under each tool, thinning
    // out as the hand lifts away. The real moving shadows fall on top.
    scale_factor_t
    contact (const SandPlay& play, plan_position_t at, meters_t y) {
      const auto under = [&] (const SandUtensil& tool, meters_t radius) {
        const auto d = tool.at - at;
        const auto r2 = scalar_value (dot (d, d) / (radius * radius));
        const auto h = std::max (meters_t {}, tool.height - y);
        return std::max (0.f, 1.f - r2) *
               std::max (0.f, 1.f - scalar_value (h / (.23f * m)));
      };
      const auto border =
        std::min (half_x - abs (x_of (at)), half_z - abs (z_of (at)));
      const auto edge =
        std::max (0.f, 1.f - scalar_value (border / (.08f * m)));
      return (1.f - .39f * under (play.bucket, .145f * m) -
              .32f * under (play.spoon, .129f * m) - .21f * edge * edge) *
             scale_factor[one];
    }

    void bed (DrawList& dl, const SandPlay& p, bool close) {
      const auto& d = surface (p);
      const auto& initial = surface (SandPlay {});
      const auto stride = close ? 1 : 5;
      const auto w = (columns - 2) / stride + 2;
      const auto h = (rows - 2) / stride + 2;
      std::vector<render::Vertex> verts;
      std::vector<std::uint16_t> tris;
      verts.reserve (w * h);
      tris.reserve ((w - 1) * (h - 1) * 6);
      dl.material (0.f, .96f, .02f);
      const auto writer = dl.vertex_writer ();
      const auto at = [&] (int i, int j) {
        return d[index (std::clamp (i, 0, columns - 1),
                        std::clamp (j, 0, rows - 1))];
      };
      for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i) {
          const int col = std::min (i * stride, columns - 1);
          const int row = std::min (j * stride, rows - 1);
          const auto k = index (col, row);
          const auto centre = location (col, row);
          const auto x = i == 0       ? -half_x - 2 * mm
                         : i == w - 1 ? half_x + 2 * mm
                                      : x_of (centre);
          const auto z = j == 0       ? -half_z - 2 * mm
                         : j == h - 1 ? half_z + 2 * mm
                                      : z_of (centre);
          const auto y = d[k];
          const auto nx = at (col - 1, row) - at (col + 1, row);
          const auto nz = at (col, row - 1) - at (col, row + 1);
          const auto n = unit_direction (
            normalized (displacement_value (displacement (nx, 2 * cell, nz))));
          const auto dug = std::clamp (
            scalar_value ((initial[k] - y) / (.040f * m)), 0.f, 1.f);
          const auto piled = std::clamp (
            scalar_value ((y - initial[k]) / (.052f * m)), 0.f, 1.f);
          const auto shade =
            (.914f + .144f * speck (k + 313u).numerical_value_in (one));
          const auto color = scale_display (
            mix_display (mix_display (sand_gold, wet, dug * blend_weight[one]),
                         DisplayColor (.92f, .673f, .326f),
                         piled * blend_weight[one]),
            contact (p, centre, y) * shade);
          verts.push_back (writer.pack (
            displacement (x, y, z), n, { color.red, color.green, color.blue }));
          if (i && j) {
            const int a = j * w + i;
            for (int t : { a - w - 1, a - 1, a - w, a - w, a - 1, a })
              tris.push_back (static_cast<std::uint16_t> (t));
          }
        }
      dl.append_triangles (verts, tris);
    }

    // One small asymmetric stone or airborne group of grains. The tiny
    // facets turn bright and dark as the grains tumble past the rim.
    void fleck (DrawList& dl, displacement_t at, meters_t size, int seed) {
      const auto x = displacement (size, {}, {});
      const auto z = displacement ({}, {}, .72f * size);
      const auto y = displacement ({}, (seed & 1 ? .81f : 1.07f) * size, {});
      const std::array r { x, -z, -x, z };
      for (int i = 0; i < 4; ++i) {
        dl.normal (unit_direction (
          normalized (displacement_value (r[i] + r[(i + 1) % 4] + y))));
        dl.vertex (at + y);
        dl.vertex (at + r[i]);
        dl.vertex (at + r[(i + 1) % 4]);
      }
    }

    void gravel (DrawList& dl, const SandPlay& play) {
      dl.begin (Prim::Triangles);
      for (int i = 0; i < 1130; ++i) {
        const auto sample = [i] (int lane) {
          return speck (i * 4 + lane).numerical_value_in (one);
        };
        const auto x = half_x * (1.98f * sample (0) - .99f);
        const auto z = half_z * (1.98f * sample (1) - .99f);
        const auto y = level (play, plan_position (x, z));
        const auto s = sample (2);
        dl.color (s > .71f ? cream : s > .15f ? wet : sand_gold);
        fleck (dl, displacement (x, y, z), (1.7f + 4.7f * sample (3)) * mm, i);
      }
      dl.end ();
    }

    // Run a bevelled profile around local Y. The return profile gives
    // the toys a real inside surface and a bottom visible when tipped.
    void
    shell (DrawList& dl, meters_t a, meters_t y, meters_t b, meters_t top) {
      constexpr int count = 32;
      dl.begin (Prim::Quads);
      auto edge = [&] (int i, bool ascending) {
        const auto theta = (PI2 * i / count) * u::rad;
        const auto c = libm::cos (theta), s = libm::sin (theta);
        dl.normal (unit_direction (normalized (displacement_value (
          displacement (c * (top - y), a - b, s * (top - y))))));
        const auto first = displacement (a * c, y, a * s);
        const auto last = displacement (b * c, top, b * s);
        dl.vertex (ascending ? first : last);
        dl.vertex (ascending ? last : first);
      };
      for (int i = 0; i < count; ++i) {
        edge (i, true);
        edge (i + 1, false);
      }
      dl.end ();
    }

    void band (DrawList& dl,
               meters_t radius,
               meters_t y,
               meters_t gauge,
               DisplayColor color) {
      dl.push ();
      dl.translate (displacement ({}, y, {}));
      dl.rotate (.5f * PI * u::rad, 1, 0, 0);
      dl.color (color);
      dl.torus (gauge, radius, 7, 32);
      dl.pop ();
    }

    void bar (DrawList& dl, position_t a, position_t b, meters_t radius) {
      dl.begin (Prim::Triangles);
      render::tube (dl, a, b, radius, 12);
      dl.end ();
    }

    void contents (DrawList& dl, const SandUtensil& tool, bool spoon) {
      if (tool.load <= cubic_meters_t {})
        return;
      const auto f = scalar_value (tool.load / (spoon ? scoop : capacity));
      const auto surface =
        spoon ? (-.027f + .046f * std::sqrt (f)) * m : (.012f + .156f * f) * m;
      const auto edge =
        spoon ? (.033f + .059f * std::sqrt (f)) * m : (.069f + .027f * f) * m;
      const auto mound = (.007f + .014f * f) * m;
      dl.material (0.f, .96f, .01f);
      dl.color (.753f, .522f, .288f);
      shell (dl, edge, surface - 9 * mm, edge, surface);
      dl.color (sand_gold);
      shell (dl, edge, surface, edge * .47f, surface + .88f * mound);
      shell (dl, edge * .47f, surface + .88f * mound, {}, surface + mound);
      dl.begin (Prim::Triangles);
      for (int i = 0; i < 35; ++i) {
        const auto t = speck (i + 327u).numerical_value_in (one);
        const auto a = 2.4f * i * u::rad;
        const auto r = edge * .9f * t;
        dl.color (i % 3 == 0 ? cream : wet);
        fleck (dl,
               displacement (libm::cos (a) * r,
                             surface + mound * (1.f - .81f * t * t),
                             libm::sin (a) * r),
               3.8f * mm,
               i);
      }
      dl.end ();
    }

    void spoon (DrawList& dl, const SandUtensil& s, bool highlight) {
      dl.push ();
      dl.translate (at_height (s.at, s.height));
      dl.rotate (-s.tip, 0, 0, 1);
      dl.material (.015f, .34f, .36f);
      // A stiffened handle with a soft ribbed grip and a hanging eye.
      dl.color (coral);
      const auto a = position (Vec3 (-.075f, .009f, 0));
      const auto b = position (Vec3 (-.222f, .077f, 0));
      const auto c = position (Vec3 (-.335f, .084f, 0));
      bar (dl, a, b, 13 * mm);
      dl.color (yellow);
      bar (dl, b, c, .023f * m);
      dl.color (coral);
      for (int i = 0; i < 6; ++i) {
        dl.push ();
        dl.translate (
          displacement ((-.323f + .018f * i) * m, (.083f - .001f * i) * m, {}));
        dl.rotate (PI * .5f * u::rad, 0, 1, 0);
        dl.torus (2.1f * mm, 23 * mm, 5, 14);
        dl.pop ();
      }
      dl.push ();
      dl.translate (displacement (-grip_end, .085f * m, {}));
      dl.rotate (PI * .5f * u::rad, 1, 0, 0);
      dl.torus (8.5f * mm, 27 * mm, 8, 24);
      dl.pop ();
      dl.scale (1.f, 1.f, .81f);
      dl.color (.76f, .112f, .043f);
      shell (dl, {}, -41 * mm, 48 * mm, -35 * mm);
      shell (dl, 48 * mm, -35 * mm, 82 * mm, -13 * mm);
      dl.color (coral);
      shell (dl, 82 * mm, -13 * mm, bowl, 18 * mm);
      band (dl, bowl, 18 * mm, 5 * mm, highlight ? cream : yellow);
      dl.color (1.f, .281f, .069f);
      shell (dl, bowl, 18 * mm, 75 * mm, -10 * mm);
      shell (dl, 75 * mm, -10 * mm, 44 * mm, -27 * mm);
      shell (dl, 44 * mm, -27 * mm, {}, -32 * mm);
      contents (dl, s, true);
      dl.pop ();
    }

    void pail (DrawList& dl, const SandUtensil& b, bool highlight) {
      dl.push ();
      dl.translate (at_height (b.at, b.height));
      dl.rotate (b.tip, 0, 0, 1);
      dl.material (.01f, .3f, .29f);
      dl.color (blue);
      shell (dl, {}, 2 * mm, 74 * mm, 2 * mm);
      shell (dl, 74 * mm, 2 * mm, 83 * mm, .062f * m);
      dl.color (aqua);
      shell (dl, 83 * mm, .062f * m, 103 * mm, rim);
      band (dl, 75 * mm, 5 * mm, 4 * mm, blue);
      band (dl, 84 * mm, 65 * mm, 4 * mm, cream);
      band (dl, 98 * mm, 151 * mm, 3 * mm, cream);
      band (dl, 101 * mm, rim, 8 * mm, highlight ? mint : yellow);
      dl.color (.027f, .367f, .539f);
      shell (dl, opening, rim, 69 * mm, 12 * mm);
      dl.color (.021f, .257f, .37f);
      shell (dl, 69 * mm, 12 * mm, {}, 12 * mm);
      for (int sign : { -1, 1 }) {
        dl.color (yellow);
        bar (dl,
             position (Vec3 (.089f * sign, .154f, 0)),
             position (Vec3 (.118f * sign, .154f, 0)),
             .014f * m);
      }
      // A hinged bail falls back from the mouth when the bucket rests.
      const auto raised = std::clamp (
        scalar_value ((b.height - .135f * m) / (.226f * m)), 0.f, 1.f);
      auto handle = [&] (int i) {
        const auto a = (PI * i / 16) * u::rad;
        const auto angle = (.48f + 1.02f * raised) * u::rad;
        const auto span = .113f * m * libm::sin (a);
        return at_height (
          plan_position (.112f * m * libm::cos (a), -span * libm::cos (angle)),
          .154f * m + span * libm::sin (angle));
      };
      for (int i = 0; i < 16; ++i) {
        const bool grip = i >= 6 && i < 10;
        dl.color (grip ? coral : cream);
        bar (dl, handle (i), handle (i + 1), (grip ? 11 : 6) * mm);
      }
      contents (dl, b, false);
      dl.pop ();
    }

    void castle (DrawList& dl, const SandPlay& p) {
      for (int i = 0; i < 3; ++i) {
        const auto at = tower (i);
        dl.push ();
        dl.translate (at_height (at, level (p, at)));
        if (i >= p.castle.towers) {
          if (p.active && (p.digger.riding || p.crew.catching))
            band (
              dl, 97 * mm, 9 * mm, 6 * mm, i == p.castle.towers ? mint : cream);
        } else {
          const auto h = (i == 1 ? 205 : 138) * mm;
          dl.material (0.f, .96f, .01f);
          dl.color (wet);
          shell (dl, 107 * mm, -18 * mm, 95 * mm, 35 * mm);
          dl.color (sand_gold);
          shell (dl, 95 * mm, 35 * mm, 76 * mm, h);
          shell (dl, 76 * mm, h, {}, h);
          for (int n = 0; n < 8; ++n) {
            dl.rotate (PI2 / 8 * u::rad, 0, 1, 0);
            dl.push ();
            dl.translate (displacement (62 * mm, h + 12 * mm, {}));
            dl.cube (31 * mm);
            dl.pop ();
          }
          if (i == 1 && p.castle.towers == 3) {
            dl.color (cream);
            bar (dl, at_height ({}, h), at_height ({}, h + 185 * mm), 6 * mm);
            dl.translate (displacement (60 * mm, h + 148 * mm, {}));
            dl.color (coral);
            dl.scale (1.2f, .7f, .05f);
            dl.cube (100 * mm);
          }
        }
        dl.pop ();
      }
    }

    void grains (DrawList& dl, const SandPlay& play) {
      if (play.falling.empty ())
        return;
      dl.material (0.f, .94f, .01f);
      dl.begin (Prim::Triangles);
      int i = 0;
      for (const auto& g : play.falling) {
        const auto centre = displacement (x_of (g.at), g.height, z_of (g.at));
        const auto volume = scalar_value (g.volume / (.0045f * litre));
        const auto digger = play.digger.riding || play.natural;
        dl.color (digger && i % 3 == 0 ? wet : sand_gold);
        fleck (dl, centre, ((digger ? 6.f : 4.f) + 5.5f * volume) * mm, i);
        const auto side = (i & 1 ? -1.f : 1.f);
        dl.color (i & 2 ? cream : wet);
        fleck (dl,
               centre + displacement (side * 8 * mm, 8 * mm, {}),
               4.3f * mm,
               i++);
      }
      dl.end ();
    }

    // Follow the surface beneath the raised bowl. The colour changes
    // only when the projected lip is inside the mouth of the pail.
    void cursor (DrawList& dl, const SandPlay& p) {
      if (!p.active || !p.has_cursor || p.releasing)
        return;
      const bool lifted = p.held == SandTool::spoon && p.lifted;
      const bool ready = lifted && over_pail (p);
      const auto lip = p.spoon.at + plan_displacement (.049f * m, {});
      const auto target = ready ? p.bucket.at : lifted ? lip : p.cursor;
      if (abs (x_of (target)) > half_x || abs (z_of (target)) > half_z)
        return;
      const auto r = (ready ? .116f : lifted ? .072f : .024f) * m;
      const auto point = [&] (int i, meters_t radius) {
        const auto a = PI2 * i / 36 * u::rad;
        const auto at = target + plan_displacement (radius * libm::cos (a),
                                                    radius * libm::sin (a));
        return at_height (
          at, ready ? p.bucket.height + rim + 7 * mm : level (p, at) + 6 * mm);
      };
      dl.plain ();
      dl.lit (false);
      dl.color (ready ? mint : cream);
      dl.begin (Prim::Quads);
      dl.normal (Vec3 (0, 1, 0));
      for (int i = 0; i < 36; ++i) {
        if (lifted && !ready && i % 3 == 2)
          continue;
        dl.vertex (point (i, r));
        dl.vertex (point (i, r - 6 * mm));
        dl.vertex (point (i + 1, r - 6 * mm));
        dl.vertex (point (i + 1, r));
      }
      dl.end ();
      dl.lit (true);
    }
  }

  void draw (render::DrawList& dl,
             const SandPlay& p,
             const KalnaSite& k,
             plan_extent_t period,
             bool casting,
             render::Renderer* renderer) {
    auto tray = frame (k);
    tray.at = terrain::nearest_image (tray.at, dl.origin (), period);
    const auto distance = (tray.at - dl.origin ()).magnitude ();
    if (!p.natural && distance > 72.f * u::m)
      return;
    const auto saved = dl.state ();
    if (!p.natural &&
        k.playhouse.local (dl.origin (), period).magnitude () < 24.f * u::m) {
      // The same striped lintel marks both ends of the crawl space.
      dl.push ();
      dl.mult (model_mesh::body_frame (
        terrain::nearest_image (k.playhouse.at, dl.origin (), period),
        k.playhouse.forward,
        unit_direction (Vec3 (0, 1, 0))));
      dl.translate (displacement (Vec3 (-.35f, 0, 1.23f)));
      dl.rotate (PI * .5f * u::rad, 0, 1, 0);
      dl.scale (4, 4, 4);
      country::draw (dl, {}, casting, renderer);
      dl.pop ();
    }
    dl.push ();
    dl.mult (model_mesh::body_frame (
      tray.at, tray.forward, unit_direction (Vec3 (0, 1, 0))));
    dl.lit (true);
    dl.set_texture (nullptr);
    dl.state (render::DrawState {});
    if (p.country.active) {
      dl.push ();
      dl.translate (displacement ({}, country::floor, {}));
      country::model (dl,
                      renderer,
                      casting || p.country.wide || p.country.driving
                        ? k5_sand_model::pit_far
                        : k5_sand_model::pit);
      dl.pop ();
      country::draw (dl, p.country, casting, renderer);
    } else if (p.natural) {
      detail::ground_patch (dl, p, distance < 12.f * u::m);
    } else {
      detail::bed (dl, p, distance < 9.f * u::m);
      if (!casting && distance < 7.f * u::m)
        detail::gravel (dl, p);
      detail::castle (dl, p);
      const auto hover =
        p.active && !p.digger.riding ? detail::hover (p) : SandTool::none;
      auto spoon = p.spoon, bucket = p.bucket;
      if (p.depth.empty ())
        detail::rest_tools (spoon, bucket, p);
      detail::pail (
        dl,
        bucket,
        ((p.crew.catching || p.digger.riding) && detail::lined_up (p)) ||
          hover == SandTool::bucket ||
          (p.held == SandTool::spoon && detail::over_pail (p)));
      if (!p.crew.paired)
        detail::spoon (dl, spoon, hover == SandTool::spoon);
    }
    if (!p.active || p.digger.riding || p.crew.catching)
      detail::draw_digger (dl, p, casting, renderer);
    if (!casting && !p.country.active) {
      detail::grains (dl, p);
      if (!p.digger.riding && !p.crew.catching)
        detail::cursor (dl, p);
    }
    dl.plain ();
    dl.state (saved);
    dl.pop ();
  }
}
