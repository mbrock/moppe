#include <moppe/game/effects_render.hh>

#include <moppe/game/dust.hh>
#include <moppe/game/sprites.hh>
#include <moppe/game/world.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/render/draw.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game {
  namespace {
    // Limit a plume passing a chase camera. A screen-filling translucent
    // disc would obscure the rider before its centre crossed the near plane.
    proportion_t visibility (meters_t depth, meters_t size) {
      return smoothstep (.12f, .40f, meters_value (depth)) *
             smoothstep (2.25f, 5.85f, scalar_value (depth / size)) *
             proportion[one];
    }

    using Sprite = SpriteBatch::Kind;
    Sprite spray_kind (const Dust::Style& style) {
      return style.flake      ? Sprite::flake
             : style.additive ? Sprite::glow
                              : Sprite::smoke;
    }

    void spray (render::DrawList& dl,
                const Dust::Emission& e,
                seconds_t age,
                const FrameEnv& env,
                plan_extent_t period) {
      // The counter and its lanes are fixed. Returning to a checkpoint
      // reconstructs the same arc without advancing any simulation RNG.
      const auto from =
        terrain::nearest_image (e.position, env.camera_pos, period);
      const auto spread = e.style.spread.numerical_value_in (one);
      const auto fall = .5f * e.style.downward_acceleration * age * age;
      for (unsigned i = 0; i < e.particle_count; ++i) {
        const auto random = [&] (unsigned lane) {
          return unit_hash (lattice_hash (i, lane, std::uint32_t (e.id)));
        };
        const auto scatter = [&] (unsigned lane) {
          return 2.f * random (lane) - 1.f;
        };
        const seconds_t lifetime = (.5f + .4f * random (6)) * e.style.lifetime;
        if (age <= seconds_t {} || age >= lifetime)
          continue;
        const auto phase = scalar_value (age / lifetime);
        const auto offset = displacement (
          Vec3 (scatter (0), .4f * scatter (1), scatter (2)) * (.7f * spread));
        const auto impulse = velocity (Vec3 (3.f * scatter (3),
                                             2.5f + 2.f * scatter (4),
                                             3.f * scatter (5)) *
                                       spread);
        const auto travel =
          quantity_cast<isq::displacement> ((e.velocity + impulse) * age);
        const auto centre =
          from + as_move (offset + travel - displacement ({}, fall, {}));
        const meters_t size = e.style.size * (.3f + .8f * random (7)) *
                              (e.style.flake ? 1.f : 1.f + .7f * phase);
        const meters_t depth = quantity_cast<isq::length> (
          dot (env.cam_forward, centre - env.camera_pos));
        const auto clear = visibility (depth, size);
        if (!(clear > proportion_t {}))
          continue;
        // For debris the size describes a chip's length. Show its edge
        // as it tumbles. Even a chip passing the lens stays a small fleck.
        const auto radius = e.style.flake
                              ? std::min (.44f * size, .014f * depth)
                              : std::min (size, .11f * depth);
        const radians_t angle = scatter (8) * PI * u::rad +
                                scatter (9) * (2.2f * u::rad / u::s) * age;
        const auto c = libm::cos (angle), s = libm::sin (angle);
        const auto width =
          e.style.flake
            ? radius * (.26f + .74f * std::abs (libm::cos (
                                        angle + 8.f * u::rad / u::s * age)))
            : radius;
        const auto x = along (env.cam_right * c + env.cam_up * s, width);
        const auto y = along (env.cam_up * c - env.cam_right * s, radius);
        const auto fade =
          e.style.flake ? smoothstep (0.f, .25f, 1.f - phase) : 1.f - phase;
        dl.color (scale_display (
                    e.color, (.88f + .16f * random (10)) * scale_factor[one]),
                  clear * fade * std::min (1.f, 8.f * phase) *
                    (e.style.additive ? 1.f
                     : e.style.flake  ? .88f
                                      : .56f));
        dl.uv (0, 0);
        dl.vertex (centre - as_move (x + y));
        dl.uv (1, 0);
        dl.vertex (centre + as_move (x - y));
        dl.uv (1, 1);
        dl.vertex (centre + as_move (x + y));
        dl.uv (0, 1);
        dl.vertex (centre + as_move (y - x));
      }
    }

    void draw_powder (render::DrawList& dl,
                      const Dust& dust,
                      const FrameEnv& env,
                      plan_extent_t period) {
      // A cloudlet is a lit dome in the camera plane. Its optical depth
      // falls to zero at the rim. The chips are smaller, sharp facets and
      // fall much faster. Both move in world space, not with the camera.
      render::DrawState draw;
      draw.blend = true;
      draw.depth_write = false;
      draw.cull = false;
      dl.state (draw);
      dl.begin (render::Prim::Triangles);
      for (const auto& e : dust.emissions ()) {
        if (!e.style.powder)
          continue;
        const auto from =
          terrain::nearest_image (e.position, env.camera_pos, period);
        const seconds_t age = dust.time () - e.birth_time;
        const auto phase = std::clamp (
          (age / (0.9f * e.style.lifetime)).numerical_value_in (one),
          0.0f,
          1.0f);
        const bool chip = e.style.flake;
        for (unsigned i = 0; i < e.particle_count; ++i) {
          const auto n = std::uint32_t (e.id * 67 + i);
          const velocity_t scatter =
            velocity (Vec3 (hash_lane (n, 0) - 0.5f,
                            hash_lane (n, 1) - 0.35f,
                            hash_lane (n, 2) - 0.5f) *
                      (3.0f * e.style.spread.numerical_value_in (one)));
          // Chips follow a ballistic arc. The cloud entrains still air,
          // losing most of its horizontal motion as it opens out.
          const auto drift = chip ? age : age * (1.f - .39f * phase);
          const displacement_t travel =
            quantity_cast<isq::displacement> ((e.velocity + scatter) * drift);
          const meters_t fall =
            0.5f * e.style.downward_acceleration * age * age;
          const position_t centre =
            from +
            as_move (travel - along (unit_direction (Vec3 (0, 1, 0)), fall));
          const auto camera = centre - env.camera_pos;
          const meters_t size = e.style.size *
                                (.72f + .56f * hash_lane (n, 3)) *
                                (chip ? 1.f : .53f + phase * 1.21f);
          const meters_t depth =
            quantity_cast<isq::length> (dot (env.cam_forward, camera));
          const auto clear = visibility (depth, size);
          if (!(clear > proportion_t {}))
            continue;
          const meters_t radius = std::min (size, .17f * depth);
          const auto spin = hash_lane (n, 4);
          const radians_t angle =
            (spin * 6.28f + phase * (chip ? 5.2f : .45f)) * u::rad;
          const auto up = Vec3 (0, 1, 0);
          const auto sun = direction_value (env.sun_dir);
          if (chip) {
            // A tumbling shard catches the sun with its broad face. One
            // scalene triangle per chip keeps large landings inexpensive.
            const auto axis = env.cam_right * libm::cos (angle) +
                              env.cam_up * libm::sin (angle);
            const auto cross = env.cam_up * libm::cos (angle) -
                               env.cam_right * libm::sin (angle);
            const auto width = .20f + .65f * std::abs (libm::cos (2.f * angle));
            dl.normal (unit_direction (normalized (
              .58f * up + .16f * sun + .78f * direction_value (axis))));
            dl.color (e.color, clear * (1.f - phase * phase));
            const auto point = [&] (meters_t x, meters_t y) {
              dl.vertex (centre +
                         as_move (along (axis, x) + along (cross, width * y)));
            };
            point (1.2f * radius, {});
            point (-.44f * radius, .72f * radius);
            point (-.82f * radius, -.62f * radius);
            continue;
          }
          // Keep a cool, dense core in the lee of each puff, and grade
          // towards a sunlit rim. Break up the outline as it expands.
          const auto lit = normalized (up + .47f * sun);
          const auto inner = unit_direction (normalized (
            .74f * up - .45f * sun +
            .34f * direction_value (env.cam_right) * (2.f * spin - 1.f)));
          const auto alpha = (.49f + .20f * spin) * clear * (1.f - phase);
          struct Edge {
            position_t at;
            direction_t normal;
          };
          std::array<Edge, 7> rim;
          for (size_t j = 0; j < rim.size (); ++j) {
            const auto a = angle + (2.f * PI * j / rim.size ()) * u::rad;
            const auto ray =
              env.cam_right * libm::cos (a) + env.cam_up * libm::sin (a);
            const auto reach = radius * (.86f + .35f * hash_lane (n, j + 5));
            rim[j] = { centre + as_move (along (ray, reach)),
                       unit_direction (
                         normalized (lit + .62f * direction_value (ray))) };
          }
          for (size_t j = 0; j < rim.size (); ++j) {
            dl.normal (inner);
            dl.color (e.color, alpha);
            dl.vertex (centre);
            dl.color (DisplayColor (1.f, 1.f, 1.f), proportion_t {});
            for (auto k : { j, (j + 1) % rim.size () }) {
              dl.normal (rim[k].normal);
              dl.vertex (rim[k].at);
            }
          }
        }
      }
      dl.end ();
    }
  }

  void draw_dust (render::Renderer& renderer,
                  render::DrawList& scratch,
                  const Dust& dust,
                  const FrameEnv& env,
                  plan_extent_t period) {
    if (std::ranges::any_of (dust.emissions (),
                             [] (const auto& e) { return e.style.powder; })) {
      scratch.clear (env.camera_pos);
      draw_powder (scratch, dust, env, period);
      if (!scratch.empty ())
        renderer.draw_list (scratch);
    }

    // One submission per shape and blend mode, regardless of how many
    // wheels or separate events contributed to the trail.
    for (auto kind : { Sprite::smoke, Sprite::flake, Sprite::glow }) {
      const auto matches = [kind] (const Dust::Emission& e) {
        return !e.style.powder && spray_kind (e.style) == kind;
      };
      if (!std::ranges::any_of (dust.emissions (), matches))
        continue;
      SpriteBatch batch (renderer, kind, env.camera_pos);
      for (const auto& e : dust.emissions ())
        if (matches (e))
          spray (batch.list (), e, dust.time () - e.birth_time, env, period);
      batch.draw ();
    }
  }
}
