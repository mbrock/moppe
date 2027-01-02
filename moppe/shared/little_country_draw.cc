#include <moppe/shared/little_country.hh>

#include <moppe/game/k5_castle_model.hh>
#include <moppe/game/k5_flags_model.hh>
#include <moppe/game/k5_hose_model.hh>
#include <moppe/game/k5_house_model.hh>
#include <moppe/game/k5_sand_model.hh>
#include <moppe/game/k5_wood_model.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/tube.hh>
#include <moppe/shared/country_models.hh>
#include <moppe/shared/riga_sites.hh>
#include <moppe/shared/sand_digger.hh>
#include <moppe/shared/tiled_texture.hh>

namespace moppe::game::country {
  namespace {
    using render::DrawList;
    using sand::detail::swing;
    constexpr DisplayColor honey (.98f, .80f, .52f), clay (.86f, .62f, .37f),
      wet (.75f, .51f, .29f), mint (.18f, 1, .69f), foam (.89f, .98f, 1),
      sea (.07f, .61f, .71f);

    displacement_t point (meters_t x, meters_t y, meters_t offset = {}) {
      const auto at = swing (angle (x), radius + offset);
      return displacement (x_of (at), y, z_of (at));
    }

    // Local X follows the road. Local Z faces the viewer.
    void place (DrawList& dl, meters_t x, meters_t y, meters_t offset = {}) {
      dl.push ();
      dl.translate (point (x, y, offset));
      dl.rotate (PI * .5f * u::rad - angle (x), 0, 1, 0);
    }

    void block (DrawList& dl,
                DisplayColor color,
                int x,
                int y,
                int z,
                int w,
                int h,
                int depth) {
      dl.push ();
      dl.translate (displacement (x * mm, y * mm, z * mm));
      dl.color (color);
      dl.scale (w, h, depth);
      dl.cube (mm);
      dl.pop ();
    }

  }

  FrameCameraReading
  camera (const Play& p, const KalnaSite& k, aspect_ratio_t aspect) {
    if (p.age < seconds_t {}) {
      const auto t = 1.f + seconds_value (p.age) / 1.6f;
      // Shrink on the way in, below the wooden rail under the seat.
      const auto at = k.playhouse.world (displacement (
        Vec3 (-.35f, .048f + .73f * (1 - t) * (1 - t), 2.4f - 1.24f * t)));
      const auto forward = unit_direction (normalized (
        -direction_value (k.playhouse.forward) - Vec3 (0, .44f * (1 - t), 0)));
      return { .position = at,
               .forward = forward,
               .view = Mat4::look_at (
                         Vec3 (), direction_value (forward), Vec3 (0, 1, 0)) *
                       Mat4::translation (-position_value (at)),
               .field_of_view = 66.f * u::deg };
    }
    const auto tray = sand::frame (k);
    const bool wide = p.wide || p.driving;
    const auto scale =
      std::clamp (1.55f / aspect.numerical_value_in (one), 1.f, 2.5f);
    const auto x = wide ? 17 * pitch : p.bike.x;
    const auto y = wide ? road : p.follow;
    // Come alongside the bike until the striped post is behind us.
    const auto trail =
      std::min (x, 108 * mm) - (p.bike.aboard ? 188 * mm : 0 * mm);
    const auto eye = wide ? point (x, y + 975 * mm * scale, 252 * mm * scale)
                          : point (x - trail,
                                   y + (p.bike.aboard ? 215 : 93) * mm * scale,
                                   (p.bike.aboard ? 360 : 191) * mm * scale);
    const auto target =
      wide ? point (x, y, -126 * mm) : point (x + 48 * mm, y + 49 * mm);
    const auto world = [&] (displacement_t d) {
      return along (tray.across (), x_of (d)) + along (tray.forward, z_of (d)) +
             displacement ({}, y_of (d), {});
    };
    const auto offset = world (eye);
    const auto at = tray.at + as_move (offset);
    const auto forward =
      unit_direction (normalized (displacement_value (world (target - eye))));
    return { .position = at,
             .forward = forward,
             .view = Mat4::look_at (
                       Vec3 (), direction_value (forward), Vec3 (0, 1, 0)) *
                     Mat4::translation (-position_value (at)),
             .field_of_view = (wide ? 54.f : 53.f) * u::deg,
             .eye_residual = eye_residual (tray.at, offset, at) };
  }

  namespace {
    using Detail = render::SurfaceDetail;
    constexpr auto repeat = 188 * mm;
    // Same two-column layout as the structural sheet. Deep relief for
    // pressed tyre tracks; shallow relief for loose, sun-dried sand.
    constexpr auto pressed = Detail::Concrete, loose = Detail::Zinc;

    const render::Texture* sheet_for (render::Renderer* r, bool digger) {
      if (!r || !render::surface_detail_enabled ())
        return nullptr;
      static constexpr int keys[2] {};
      return r->cached_texture (&keys[digger], [digger] (auto& renderer) {
        const auto path =
          digger ? "textures/k5-digger.tga" : "textures/k5-sand.tga";
        return load_tiled_tga (
          renderer, path, nullptr, render::TextureEncoding::Linear);
      });
    }

    // Keep the tyre line exactly on the simulation samples. Only the
    // shoulders crumble. The castle's footing stays put while players
    // excavate the plug in the middle of its tunnel.
    void trail (DrawList& dl, const Course& c, const render::Texture* sheet) {
      dl.push ();
      dl.set_texture (sheet);
      const bool damp = c.hose || c.crossing == keep;
      dl.material (0, damp ? .55f : .84f, .02f);
      dl.begin (render::Prim::Quads);
      const auto edge = [&] (int i, int lane) {
        const auto rough = sand::detail::speck (i * 17 + lane + 4);
        const auto scatter = 12 * mm * rough.numerical_value_in (one);
        const auto h = floor + c.bed[i] * mm;
        const bool tower = c.crossing == keep && std::abs (i - castle) <= 4;
        // A low berm holds the flood on both sides of the channel.
        const auto lip = tower ? road : std::max (road + scatter, h);
        const auto width = tower ? 145 * mm : 91 * mm + scatter * .32f;
        const int s = lane < 0 ? -1 : 1;
        switch (std::abs (lane)) {
        case 0:
          return point (i * pitch, h);
        case 1:
          return point (i * pitch, h, s * 49 * mm);
        case 2:
          return point (i * pitch, lip, s * width);
        case 3:
          return point (
            i * pitch, lip - 9 * mm - scatter, s * (width + 19 * mm));
        default:
          return point (
            i * pitch, floor - 4 * mm, s * (width + 48 * mm + scatter));
        }
      };
      for (int i = 0; i < last; ++i) {
        for (int lane = -4; lane < 4; ++lane) {
          const auto a = edge (i, lane), b = edge (i + 1, lane);
          const auto d = edge (i, lane + 1), e = edge (i + 1, lane + 1);
          const bool cut = abs (y_of (b - a)) > pitch;
          const bool bank_face = abs (y_of (d - a)) > pitch;
          const bool track = !cut && (lane == -1 || lane == 0);
          dl.surface_detail (!sheet ? Detail::Plain : track ? pressed : loose);
          dl.color (damp ? (track ? wet : clay)
                         : (track ? DisplayColor (.95f, .74f, .46f) : honey));
          dl.normal (normalized (
            cross (displacement_value (d - b), displacement_value (e - a))));
          const auto v = [&] (int j, int side, displacement_t pt) {
            const auto delta = pt - point (j * pitch, floor);
            const auto offset =
              bank_face
                ? y_of (pt)
                : plan_displacement (x_of (delta), z_of (delta)).magnitude ();
            dl.uv (.5f + (side < 0 ? -1 : 1) * scalar_value (offset / repeat),
                   scalar_value ((cut ? y_of (pt) : j * pitch) / repeat));
            dl.vertex (pt);
          };
          v (i, lane + 1, d);
          v (i + 1, lane + 1, e);
          v (i + 1, lane, b);
          v (i, lane, a);
        }
      }
      dl.surface_detail (sheet ? loose : Detail::Plain);
      for (int end : { 0, last }) {
        for (int lane = -4; lane < 4; ++lane) {
          const auto a = edge (end, lane), b = edge (end, lane + 1);
          const auto drop = [&] (displacement_t v) {
            return displacement (x_of (v), floor - 5 * mm, z_of (v));
          };
          dl.normal (normalized (
            displacement_value (point (end * pitch, floor) -
                                point ((end ? last - 1 : 1) * pitch, floor))));
          for (auto v : { a, b, drop (b), drop (a) }) {
            dl.uv (v == a || v == drop (a) ? lane * .25f : (lane + 1) * .25f,
                   scalar_value (y_of (v) / repeat));
            dl.vertex (v);
          }
        }
      }
      dl.end ();
      dl.pop ();
    }

    void flood (DrawList& dl, const Play& p) {
      const auto& c = p.course;
      const auto time = seconds_value (p.age);
      dl.push ();
      dl.state ().blend = true;
      dl.state ().depth_write = false;
      dl.material (.08f, .13f, .74f);
      if (c.water > floor) {
        dl.begin (render::Prim::Quads);
        for (int i = 0; i < last * 2; ++i) {
          for (int j = -6; j < 6; ++j) {
            const auto ripple = [&] (int x, int z) {
              const auto phase = (x * .57f + z * .84f - time * 5) * u::rad;
              const auto wave =
                .63f * libm::sin (phase) +
                .37f * libm::cos ((x * 1.3f - z * .7f - time * 3) * u::rad);
              dl.normal (
                normalized (Vec3 (.14f * libm::cos (phase), 1, .17f * wave)));
              dl.color (wave > .94f ? foam : DisplayColor (.18f, .47f, .49f),
                        .63f);
              dl.vertex (point (
                x * pitch / 2, c.water + wave * 1.3f * mm, z * 15.5f * mm));
            };
            ripple (i, j + 1);
            ripple (i + 1, j + 1);
            ripple (i + 1, j);
            ripple (i, j);
          }
        }
        dl.end ();
      }
      if (c.hose) {
        place (dl, 18 * pitch, road, -132 * mm);
        const auto stream = [] (proportion_t progress) {
          const auto t = progress.numerical_value_in (one);
          return displacement ({}, (73 * t - 173 * t * t) * mm, 145 * t * mm);
        };
        dl.color (sea, .68f);
        render::cord (dl, { 7 * mm, 12, foam }, 22, [&] (std::size_t i) {
          return stream (i / 21.f * proportion[one]);
        });
        for (int i = 0; i < 54; ++i) {
          const auto t = std::fmod (i / 54.f + time * 2.8f, 1.f);
          const auto spread = (4 + 24 * t * t) * mm;
          dl.push ();
          dl.translate (stream (t * proportion[one]) +
                        displacement (spread * libm::sin (i * 2.4f * u::rad),
                                      spread * libm::cos (i * 2.4f * u::rad),
                                      {}));
          dl.scale (1, 1, 1.7f);
          dl.color (i % 3 ? foam : sea, .75f);
          dl.sphere ((1 + i % 3) * mm, 7, 5);
          dl.pop ();
        }
        dl.pop ();
      }
      dl.pop ();
    }
  }

  void model (DrawList& dl, render::Renderer* r, const model_mesh::Mesh& mesh) {
    if (!r) {
      model_mesh::record (dl, mesh);
      return;
    }
    const auto& baked =
      r->cached_resource<render::MeshPtr> (&mesh, [&] (auto& renderer) {
        const bool digger = mesh.model == "k5_digger";
        if (!digger && mesh.model != "k5_castle" && mesh.model != "k5_sand")
          return model_mesh::bake (renderer, mesh);
        auto packed =
          model_mesh::prepare (mesh, nullptr, sheet_for (r, digger));
        // The Blender exporter projects tagged faces along their major axis.
        // Reuse those coordinates, in units of the authored tile.
        for (auto& v : packed.vertices) {
          const auto tag = Detail (v.flutter);
          if (tag == Detail::Wood || tag == Detail::Metal) {
            v.flutter = std::uint8_t (
              digger && tag == Detail::Wood ? Detail::Concrete : Detail::Zinc);
            const auto period = digger ? 160 * mm : repeat;
            v.u *= scalar_value (render::surface_period (tag) / period);
            v.v *= scalar_value (render::surface_period (tag) / period);
          }
        }
        return renderer.create_indexed_mesh (packed);
      });
    if (baked)
      r->draw_mesh_at (*baked, { dl.matrix (), dl.origin () });
  }

  void draw (DrawList& dl, const Play& p, bool casting, render::Renderer* r) {
    namespace marks = k5_flags_model;
    const bool far = casting || p.driving || p.wide;
    const auto flag = [&] (bool passed, int size) {
      dl.push ();
      const auto scale = size / 80.f;
      dl.scale (scale, scale, scale);
      model (dl,
             r,
             passed ? (far ? marks::star_far : marks::star)
                    : (far ? marks::sun_far : marks::sun));
      dl.pop ();
    };
    if (!p.active) {
      model (dl, r, k5_house_model::gate);
      dl.translate (displacement ({}, 170 * mm, 63 * mm));
      flag (false, 94);
      return;
    }
    const auto& c = p.course;
    const auto saved = dl.state ();
    dl.state ().cull = false;
    dl.material (0.f, .94f, .03f);
    trail (dl, c, casting ? nullptr : sheet_for (r, false));
    namespace wood = k5_wood_model;
    const model_mesh::Mesh* decks[] = { far ? &wood::deck_0_far : &wood::deck_0,
                                        far ? &wood::deck_1_far : &wood::deck_1,
                                        far ? &wood::deck_2_far
                                            : &wood::deck_2 };
    for (int i = dock + 1; i <= dock + c.planks; ++i) {
      place (dl, i * pitch, road);
      if (springboard (c) && i == bank - 2) {
        dl.translate (displacement ({}, kick / 2, {}));
        dl.rotate (libm::atan2 (kick, pitch), 0, 0, 1);
      }
      model (dl, r, *decks[i % 3]);
      dl.pop ();
    }
    namespace sandkit = k5_sand_model;
    if (c.crossing < bridge) {
      for (int end : { 1, 34 }) {
        place (dl, end * pitch, floor, -125 * mm);
        model (dl,
               r,
               end == 1 ? (far ? sandkit::heap_far : sandkit::heap)
                        : (far ? sandkit::heap_b_far : sandkit::heap_b));
        dl.pop ();
      }
    }
    if (!casting) {
      for (int i = 0; i < last; ++i) {
        if ((i >= dock && i < dock + c.planks) || !c.bed[i] || !c.bed[i + 1])
          continue;
        const auto x =
          i * pitch +
          (9 + 22 * sand::detail::speck (4 * i + 3).numerical_value_in (one)) *
            mm;
        const auto slope = libm::atan2 ((c.bed[i + 1] - c.bed[i]) * mm, pitch);
        for (int side : { -1, 1 }) {
          const auto sample = sand::detail::speck (i * 4 + side + 1);
          const bool big = sample.numerical_value_in (one) > .56f;
          const bool distant = far || abs (x - p.bike.x) > 405 * mm;
          place (dl,
                 x,
                 height (c, x),
                 side * (50 + 32 * sample.numerical_value_in (one)) * mm);
          dl.rotate (slope, 0, 0, 1);
          dl.rotate (i * 2.94f * u::rad, 0, 1, 0);
          model (dl,
                 r,
                 big ? (distant ? sandkit::gravel_far : sandkit::gravel)
                     : (distant ? sandkit::grit_far : sandkit::grit));
          dl.pop ();
        }
      }
      // Throw a fan of grains off the tyre on contact.
      dl.begin (render::Prim::Triangles);
      const auto& b = p.bike;
      const auto burst =
        p.impact.numerical_value_in (one) *
        (1.f - smoothstep (0.f, .18f, seconds_value (p.landed)));
      const bool wood = on_planks (p);
      const auto rear = b.x - axle * libm::cos (b.tilt);
      const auto bed = height (c, rear);
      if (!p.driving && !b.aboard && p.speed > 40 * mm / u::s &&
          chassis (c, b) - axle * libm::sin (b.tilt) <= bed + mm &&
          (!wood || burst > 0.f))
        for (int i = 0; i < 24; ++i) {
          const auto t = std::fmod (seconds_value (p.age) * 3 + i / 24.f, 1.f);
          const auto at =
            point (rear - 83 * t * mm,
                   bed + (26 + i % 7 * 6 + burst * 98) * t * (1 - t) * mm,
                   (i % 9 - 4) * t * 7 * mm);
          dl.color (bed <= c.water + 2 * mm ? foam : i % 2 ? honey : wet);
          sand::detail::fleck (dl, at, (1.6f + burst - t) * mm, i);
        }
      dl.end ();
    }
    place (dl, -13 * mm, road);
    model (dl,
           r,
           p.wide || p.driving ? k5_house_model::gate
                               : k5_house_model::gate_cutaway);
    dl.pop ();
    if (c.crossing == keep) {
      place (dl, castle * pitch, road);
      namespace fort = k5_castle_model;
      const auto distance = abs (p.bike.x - castle * pitch);
      const bool close = distance < 396 * mm;
      model (dl, r, far ? fort::back_far : close ? fort::back : fort::back_mid);
      if (p.driving || p.wide || distance >= 196 * mm)
        model (dl,
               r,
               far     ? fort::front_far
               : close ? fort::front
                       : fort::front_mid);
      dl.translate (displacement (62 * mm, 165 * mm, -88 * mm));
      flag (false, 78);
      dl.pop ();
    }
    if (c.crossing == bridge) {
      place (dl, 5 * pitch, road, -76 * mm);
      const model_mesh::Mesh* stock[] = {
        far ? &wood::stock_0_far : &wood::stock_0,
        far ? &wood::stock_1_far : &wood::stock_1,
        far ? &wood::stock_2_far : &wood::stock_2
      };
      for (int i = 0; i < bank - dock - 1 - c.planks - int (c.loaded); ++i) {
        dl.push ();
        dl.translate (displacement (i % 3 * 3 * mm, i * 10 * mm, {}));
        model (dl, r, *stock[i % 3]);
        dl.pop ();
      }
      dl.pop ();
    }
    for (int i : { 6, 14, 22, 30, 34 }) {
      place (dl, i * pitch, height (c, i * pitch), -81 * mm);
      flag (c.celebration > seconds_t {} || p.bike.x >= i * pitch,
            i == 34 ? 145 : 80);
      dl.pop ();
    }
    place (dl, finish, height (c, finish));
    model (dl, r, far ? wood::finish_strip_far : wood::finish_strip);
    dl.pop ();
    place (dl, 18 * pitch, road, -159 * mm);
    namespace hose = k5_hose_model;
    model (dl,
           r,
           far                                      ? hose::body_far
           : abs (p.bike.x - 18 * pitch) < 400 * mm ? hose::body
                                                    : hose::body_mid);
    dl.pop ();
    if (!casting) {
      flood (dl, p);
      place (dl, c.bucket, height (c, c.bucket) + 6 * mm);
      model (dl,
             r,
             c.loaded ? (far ? marks::full_far : marks::full)
                      : (far ? marks::empty_far : marks::empty));
      dl.pop ();
      dl.lit (false);
      if (c.crossing == bridge && c.planks < bank - dock - 1) {
        place (dl, (c.loaded ? dock + 1 + c.planks : 5) * pitch, road);
        block (dl, mint, 0, 3, 0, 7, 3, 148);
        dl.pop ();
      }
      if (c.crossing < bridge) {
        // Marks at the two borrow piles match the empty scoop's ring.
        for (int end : { 1, 34 }) {
          place (dl, end * pitch, road, -125 * mm);
          if (!c.loaded) {
            block (dl, mint, 0, 90, 0, 24, 5, 5);
            block (dl, mint, 0, 90, 0, 5, 24, 5);
          }
          dl.pop ();
        }
      }
      dl.lit (true);
    }
    const auto mark = [&] (const Bike& b, int lane) {
      const auto y = chassis (c, b);
      const auto offset = lane * 38 * mm;
      if (!casting && !b.aboard) {
        // A tyre-sized shadow survives even when a garden shadow texel
        // covers the whole bike. Let it fade as each wheel leaves the road.
        dl.push ();
        dl.state ().blend = true;
        dl.state ().depth_write = false;
        dl.lit (false);
        dl.begin (render::Prim::Triangles);
        for (int end : { -1, 0, 1 }) {
          const auto x = b.x + end * axle * libm::cos (b.tilt);
          const auto h = height (c, x);
          const auto gap = y + end * axle * libm::sin (b.tilt) - h;
          if (h < c.water || gap > 32 * mm)
            continue;
          const auto alpha =
            (end ? .68f : .32f) *
            (1.f - smoothstep (0.f, 32.f, scalar_value (gap / mm)));
          for (int i = 0; i < 12; ++i) {
            dl.color (DisplayColor (.09f, .046f, .018f), alpha);
            dl.vertex (point (x, h + .6f * mm, offset));
            dl.color (DisplayColor (), 0.f);
            for (int j : { i, i + 1 }) {
              const auto a = j * 30.f * u::deg;
              const auto edge = x + (end ? 12 : 34) * mm * libm::cos (a);
              dl.vertex (point (edge,
                                height (c, edge) + .6f * mm,
                                offset + (end ? 7 : 14) * mm * libm::sin (a)));
            }
          }
        }
        dl.end ();
        dl.pop ();
      }
      place (dl, b.x, y + 11 * mm, offset);
      dl.rotate (b.tilt, 0, 0, 1);
      dl.translate (displacement (-20 * mm, 16 * mm, {}));
      dl.rotate (.055f * u::rad *
                   libm::sin (seconds_value (p.age) * 13 * u::rad),
                 0,
                 0,
                 1);
      dl.rotate (PI * u::rad, 0, 1, 0);
      flag (b.waiting, b.waiting ? 133 : 39);
      dl.pop ();
    };
    if (!p.driving)
      mark (p.bike, 0);
    for (int i = 0; i < p.count; ++i)
      mark (p.friends[i],
            p.driving && p.count == 1 ? 0
            : i == 0                  ? -1
            : i == 1                  ? 1
                                      : 0);
    dl.state (saved);
  }
}
