#include <moppe/game/frame_view.hh>
#include <moppe/game/heli_bucket.hh>
#include <moppe/game/water_cannon.hh>
#include <moppe/game/water_spray.hh>
#include <moppe/game/water_spray_render.hh>
#include <moppe/shared/random.hh>

#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace moppe::game {
  MOPPE_TEST (water_ribbons_join_only_surviving_samples_in_the_same_column) {
    struct Display : test::RecordingRenderer {
      std::size_t ribbons = 0, halos = 0;
      int calls = 0;

      render::TexturePtr create_texture (const render::TextureDesc&,
                                         const void*) override {
        return std::make_shared<render::Texture> ();
      }
      void draw_list (const render::DrawList& dl, std::uint64_t id) override {
        ++calls;
        MOPPE_CHECK (id == 81 && dl.runs ().size () == 1);
        const auto& run = dl.runs ().front ();
        MOPPE_CHECK (run.texture && run.state.blend && !run.state.additive);
        MOPPE_CHECK (run.state.depth_test && !run.state.depth_write);
        const auto& vs = dl.vertices ();
        for (const auto& v : vs) {
          MOPPE_CHECK (std::isfinite (v.px) && std::isfinite (v.py) &&
                       std::isfinite (v.pz));
          if (v.v == .5f) {
            // End-on, an arbitrary camera-facing axis can collapse the
            // stream. Both sides must still have non-zero width.
            MOPPE_CHECK (v.px != 0.f || v.pz != 0.f);
            ++ribbons;
          } else {
            ++halos;
          }
        }
      }
    } display;
    FrameView frame {};
    frame.camera.position = position (Vec3 (0, 20, 0));
    frame.lighting.daylight = 1.f * proportion[one];
    const auto down = position (Vec3 (0, 4, 0));
    const auto up = position (Vec3 (0, 5, 0));
    const BucketWaterDrop drops[] = {
      { .position = down, .column = 0, .seq = 1 },
      { .position = down, .column = 2, .seq = 1 },
      { .position = down, .column = 3, .seq = 1 },
      { .position = down, .column = 4, .seq = 1 },
      { .position = up, .column = 0, .seq = 2 },
      { .position = up, .column = 1, .seq = 2 },
      { .position = up, .drop_id = 1, .column = 2, .seq = 2 },
      { .position = up, .column = 3, .seq = 3 },
      { .position = down, .column = 4, .seq = 2 }
    };
    draw_water_spray (display, frame, drops, {}, 81);
    MOPPE_CHECK (display.calls == 1);
    // Only column zero joins. Six vertices per quad, two layers.
    MOPPE_CHECK (display.ribbons == 12 && display.halos == 5 * 6);
    const WaterPacket packets[] = {
      { .position = up, .seq = 9 },
      { .position = down, .seq = 10 },
      { .position = up, .stream_id = 1, .seq = 11 }
    };
    draw_water_spray (display, frame, packets, {}, 81);
    MOPPE_CHECK (display.calls == 2);
    MOPPE_CHECK (display.ribbons == 24 && display.halos == 5 * 6);
  }

  MOPPE_TEST (the_spray_clock_preserves_packet_order_and_fractional_time) {
    for (bool bucket : { false, true }) {
      const auto interval = (bucket ? .016f : .0075f) * u::s;
      const std::size_t columns = bucket ? 6 : 1;
      const std::size_t limit = bucket ? 360 : 280;
      std::vector<std::size_t> live;
      seconds_t clock = interval, reference = interval;
      std::size_t next = 0;
      // Mix long steps, frames shorter than one pulse and exact boundaries.
      for (int step = 0; step < 300; ++step) {
        const auto dt = std::array {
          .1f * u::s, .003f * u::s, interval, (1.f / 120.f) * u::s
        }[step % 4];
        reference += dt;
        std::size_t expected = 0;
        while (reference >= interval) {
          reference -= interval;
          ++expected;
        }
        const auto count =
          prepare_spray (live, limit, columns, clock, dt, interval);
        MOPPE_CHECK (count == expected && clock == reference);
        for (std::size_t i = 0; i < count * columns; ++i)
          live.push_back (next++);
        MOPPE_CHECK (live.size () == std::min (next, limit));
        for (std::size_t i = 0; i < live.size (); ++i)
          MOPPE_CHECK (live[i] == next - live.size () + i);
      }
    }
  }

  MOPPE_TEST (one_step_only_moves_the_surviving_water_curtain_once) {
    struct Packet {
      int moves = 0;
      Packet () = default;
      Packet (Packet&&) = default;
      Packet& operator= (Packet&&) noexcept {
        ++moves;
        return *this;
      }
    };
    std::vector<Packet> full (360);
    seconds_t elapsed {};
    auto pulses =
      prepare_spray (full, 360, 6, elapsed, .1f * u::s, .016f * u::s);
    MOPPE_CHECK (pulses == 6 && full.size () == 324);
    for (const auto& packet : full)
      MOPPE_CHECK (packet.moves == 1);
  }

  MOPPE_TEST (cannon_and_bucket_keep_their_steam_mist_and_droplet_motion) {
    const auto wind = unit_direction (Vec3 (.6f, 0, -.8f));
    const auto dt = .025f * u::s;
    using Kind = WaterSplash::Kind;
    for (auto source : { SpraySource::cannon, SpraySource::bucket }) {
      const bool bucket = source == SpraySource::bucket;
      std::vector<WaterSplash> water;
      const auto initial = velocity (Vec3 (-.3f, 1.4f, 2.f));
      for (auto material : { Kind::mist, Kind::droplet, Kind::steam }) {
        water.push_back ({ .lifetime = dt, .kind = material });
        water.push_back (
          { .velocity = initial, .lifetime = .5f * u::s, .kind = material });
      }
      advance_splashes (water, source, dt, wind);
      MOPPE_CHECK (water.size () == 3);
      MOPPE_CHECK (water[0].kind == Kind::mist &&
                   water[1].kind == Kind::droplet &&
                   water[2].kind == Kind::steam);
      for (const auto& p : water) {
        const bool steam = p.kind == Kind::steam;
        const bool drop = p.kind == Kind::droplet;
        const auto t = seconds_value (dt);
        const auto drift = steam ? (bucket ? 2.f : 1.8f) : 0.f;
        const auto up = steam  ? (bucket ? 1.8f : 1.5f)
                        : drop ? -9.81f
                               : (bucket ? -1.4f : -1.1f);
        const auto drag = steam  ? (bucket ? .68f : .72f)
                          : drop ? .55f
                                 : (bucket ? 1.20f : 1.35f);
        const auto expected = (velocity_value (initial) +
                               Vec3 (.6f * drift, up, -.8f * drift) * t) *
                              (1.f - drag * t);
        MOPPE_CHECK (p.velocity == velocity (expected));
        MOPPE_CHECK (p.position == position (expected * t));
        MOPPE_CHECK (p.age == dt);
      }
    }
  }

  MOPPE_TEST (local_effects_use_the_top_24_bits_of_the_same_sequence) {
    std::uint32_t a = 0x51a54a11, b = a;
    for (int i = 0; i < 2048; ++i) {
      a = a * 1664525u + 1013904223u;
      const auto share = next_share (b);
      MOPPE_CHECK (a == b);
      MOPPE_CHECK (share.numerical_value_in (one) ==
                   static_cast<float> (a >> 8) / 16777216.f);
    }
  }
}
