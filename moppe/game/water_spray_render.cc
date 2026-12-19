#include <moppe/game/water_spray_render.hh>

#include <moppe/game/frame_view.hh>
#include <moppe/game/heli_bucket.hh>
#include <moppe/game/sprite_geometry.hh>
#include <moppe/game/sprites.hh>
#include <moppe/game/water_cannon.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <span>

namespace moppe::game {
  namespace {
    using mesh_primitives::emit_halo;
    using mesh_primitives::emit_ribbon;
    using mesh_primitives::RibbonEnd;

    // Along a stream, the wide veil and denser core share a centre.
    // Evaluate the colour, width and pulse once per particle and reuse
    // both cross sections when joining it to the next particle.
    struct Section {
      RibbonEnd veil;
      RibbonEnd core;
    };

    scale_factor_t spray_light (proportion_t daylight) {
      // Leave some foam visible under moonlight and firelight.
      return (.55f + .45f * daylight.numerical_value_in (one)) *
             scale_factor[one];
    }

    proportion_t flight (seconds_t age, seconds_t span) {
      return std::clamp (scalar_value (age / span), 0.f, 1.f) * proportion[one];
    }

    Section jet (const WaterPacket& p, seconds_t time, scale_factor_t light) {
      const auto t = flight (p.age, 1.5f * u::s).numerical_value_in (one);
      const auto width = p.width_scale.numerical_value_in (one);
      const scale_factor_t pulse =
        (.84f + .16f * std::sin (seconds_value (time) * 42.f -
                                 static_cast<float> (p.seq) * .8f)) *
        scale_factor[one];
      const DisplayColor colour (.64f + .32f * t, .88f + .11f * t, 1.f);
      return { { p.position,
                 (.13f + .78f * t) * width * u::m,
                 scale_display ({ .76f, .92f, 1.f }, light),
                 .46f * (1.f - .42f * t) * pulse.numerical_value_in (one) *
                   proportion[one] },
               { p.position,
                 (.07f + .24f * t) * width * u::m,
                 clamp_display (
                   scale_display (scale_display (colour, light), pulse)),
                 .88f * (1.f - .55f * t) * proportion[one] } };
    }

    Section
    curtain (const BucketWaterDrop& d, seconds_t time, scale_factor_t light) {
      const auto t = flight (d.age, 1.8f * u::s).numerical_value_in (one);
      const scale_factor_t pulse =
        (.86f + .14f * std::sin (seconds_value (time) * 26.f -
                                 static_cast<float> (d.seq) * .7f +
                                 static_cast<float> (d.column) * 1.1f)) *
        scale_factor[one];
      return { { d.position,
                 (.36f + 1.35f * t) * u::m,
                 scale_display ({ .74f, .91f, 1.f }, light),
                 .24f * (1.f - .35f * t) * pulse.numerical_value_in (one) *
                   proportion[one] },
               { d.position,
                 (.18f + .42f * t) * u::m,
                 clamp_display (scale_display (
                   { .60f + .34f * t, .87f + .11f * t, 1.f }, light)),
                 .62f * (1.f - .50f * t) * proportion[one] } };
    }

    void join_sections (render::DrawList& dl,
                        position_t camera,
                        Section a,
                        Section b,
                        proportion_t coherence) {
      const auto strength = coherence.numerical_value_in (one);
      a.veil.opacity *= strength;
      b.veil.opacity *= strength;
      a.core.opacity *= strength;
      b.core.opacity *= strength;
      emit_ribbon (dl, camera, a.veil, b.veil);
      emit_ribbon (dl, camera, a.core, b.core);
    }

    // Foam and steam from a wide falling curtain are more diffuse than
    // the same volume behind a pressurised jet.
    void draw_splashes (render::DrawList& dl,
                        position_t camera,
                        std::span<const WaterSplash> events,
                        SpraySource source,
                        scale_factor_t light) {
      const bool bucket = source == SpraySource::bucket;
      const auto droplet =
        scale_display ({ bucket ? .88f : .86f, .96f, 1.f }, light);
      const auto steam =
        scale_display (bucket ? DisplayColor (.95f, .96f, .98f)
                              : DisplayColor (.94f, .95f, .97f),
                       light);
      const auto mist = scale_display (bucket ? DisplayColor (.82f, .94f, 1.f)
                                              : DisplayColor (.80f, .93f, 1.f),
                                       light);
      for (const auto& event : events) {
        if (!(event.lifetime > seconds_t {}))
          continue;
        const auto p =
          std::clamp (scalar_value (event.age / event.lifetime), 0.f, 1.f);
        switch (event.kind) {
        case WaterSplash::Kind::droplet:
          emit_halo (dl,
                     camera,
                     event.position,
                     event.radius * (1.f - (bucket ? .38f : .40f) * p),
                     droplet,
                     (bucket ? .90f : .92f) * (1.f - p) * proportion[one]);
          break;
        case WaterSplash::Kind::steam:
          emit_halo (dl,
                     camera,
                     event.position,
                     event.radius * ((bucket ? .55f : .60f) +
                                     (bucket ? .85f : 1.45f) * std::sqrt (p)),
                     steam,
                     (bucket ? .34f : .72f) * std::sin (p * PI) *
                       proportion[one]);
          break;
        case WaterSplash::Kind::mist:
          emit_halo (dl,
                     camera,
                     event.position,
                     event.radius *
                       ((bucket ? .65f : .70f) + (bucket ? .85f : 1.15f) * p),
                     mist,
                     (bucket ? .30f : .52f) * (1.f - p) * (1.f - .25f * p) *
                       proportion[one]);
          break;
        }
      }
    }
  }

  void draw_water_spray (render::Renderer& renderer,
                         const FrameView& frame,
                         std::span<const WaterPacket> packets,
                         std::span<const WaterSplash> splashes,
                         std::uint64_t motion_id) {
    if (packets.empty () && splashes.empty ())
      return;
    const auto camera = frame.camera.position;
    const auto daylight = frame.lighting.daylight;
    const auto time = frame.environment.time;
    const scale_factor_t light = spray_light (daylight);
    SpriteBatch batch (renderer, SpriteBatch::Kind::smoke);
    auto& dl = batch.list ();

    Section current {};
    for (std::size_t i = 0; i < packets.size (); ++i) {
      const Section last = current;
      current = jet (packets[i], time, light);
      if (i == 0)
        continue;
      const WaterPacket& a = packets[i - 1];
      const WaterPacket& b = packets[i];
      if (a.stream_id != b.stream_id || b.seq != a.seq + 1)
        continue;
      const displacement_t seg =
        quantity_cast<isq::displacement> (a.position - b.position);
      const meters_t seg_len = seg.magnitude ();
      if (seg_len < 0.01f * u::m || seg_len > 2.60f * u::m)
        continue;
      // When the turret slews, packets tear apart across the direction
      // of travel. Fade such joints into a loose spray.
      const speed_t spd_a =
        length (velocity_value (a.velocity)) * (u::m / u::s);
      const direction_t seg_dir = direction_of (seg);
      const direction_t vel_dir =
        spd_a > 0.1f * (u::m / u::s)
          ? unit_direction (velocity_value (a.velocity) *
                            (1.0f / speed_value (spd_a)))
          : seg_dir;
      const proportion_t align =
        std::clamp ((scalar_product (direction_value (seg_dir),
                                     direction_value (vel_dir)) -
                     0.10f) /
                      0.45f,
                    0.0f,
                    1.0f) *
        proportion[one];
      if (align <= 0.02f * proportion[one])
        continue;

      join_sections (dl, camera, last, current, align);
    }

    const auto spray = scale_display ({ .82f, .94f, 1.f }, light);
    for (std::size_t i = 0; i < packets.size (); i += 2) {
      const WaterPacket& pkt = packets[i];
      if (pkt.age < .04f * u::s)
        continue;
      const auto t = flight (pkt.age, 1.5f * u::s).numerical_value_in (one);
      const meters_t r =
        (.20f + .88f * t) * pkt.width_scale.numerical_value_in (one) * u::m;
      emit_halo (dl,
                 camera,
                 pkt.position,
                 r,
                 spray,
                 .40f * (1.f - .40f * t) * proportion[one]);
    }
    draw_splashes (dl, camera, splashes, SpraySource::cannon, light);
    batch.draw (motion_id);
  }

  void draw_water_spray (render::Renderer& renderer,
                         const FrameView& frame,
                         std::span<const BucketWaterDrop> drops,
                         std::span<const WaterSplash> splashes,
                         std::uint64_t motion_id) {
    if (drops.empty () && splashes.empty ())
      return;
    const auto camera = frame.camera.position;
    const auto daylight = frame.lighting.daylight;
    const auto time = frame.environment.time;

    const scale_factor_t light = spray_light (daylight);
    SpriteBatch batch (renderer, SpriteBatch::Kind::smoke);
    auto& dl = batch.list ();

    // A hit can thin a row unevenly. Keep the last sample in each
    // column so a missing drop cannot interrupt its neighbours.
    struct Column {
      const BucketWaterDrop* end = nullptr;
      Section section {};
    };
    std::array<Column, HeliBucket::drop_columns> columns {};
    for (const auto& b : drops) {
      if (b.column >= columns.size ())
        continue;
      auto& column = columns[b.column];
      const auto* a = column.end;
      const Section row = curtain (b, time, light);
      if (a && a->drop_id == b.drop_id && b.seq == a->seq + 1) {
        const displacement_t seg = a->position - b.position;
        const meters_t distance = seg.magnitude ();
        if (distance >= .02f * u::m && distance <= 3.6f * u::m)
          join_sections (
            dl, camera, column.section, row, 1.f * proportion[one]);
      }
      column = { &b, row };
    }

    const auto sheet = scale_display ({ .80f, .94f, 1.f }, light);
    for (std::size_t i = 0; i < drops.size (); i += 2) {
      const BucketWaterDrop& d = drops[i];
      const auto t = flight (d.age, 2.f * u::s).numerical_value_in (one);
      const meters_t r = d.radius * (.85f + 2.4f * t);
      emit_halo (dl,
                 camera,
                 d.position,
                 r,
                 sheet,
                 .18f * (1.f - .45f * t) * proportion[one]);
    }
    draw_splashes (dl, camera, splashes, SpraySource::bucket, light);
    batch.draw (motion_id);
  }
}
