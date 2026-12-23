#include <moppe/game/sprites.hh>
#include <moppe/gfx/signal.hh>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace moppe {
  namespace game {
    namespace {
      render::TexturePtr sprite_mask (render::Renderer& r, bool flake) {
        const int N = 64;
        std::vector<unsigned char> img (N * N * 4);
        for (int y = 0; y < N; ++y)
          for (int x = 0; x < N; ++x) {
            // The texel's centre on the disc, in radii from its middle, and
            // how far it is in from the rim.
            const scale_factor_t dx =
              ((x + 0.5f) / N * 2.0f - 1.0f) * scale_factor[one];
            const scale_factor_t dy =
              ((y + 0.5f) / N * 2.0f - 1.0f) * scale_factor[one];
            const proportion_t inside =
              std::max (0.0f,
                        1.0f - std::hypot (dx.numerical_value_in (one),
                                           dy.numerical_value_in (one))) *
              proportion[one];
            // A chip or a leaf keeps a sharp edge as it tumbles. Taper
            // its tip and soften the contour across one texel.
            const auto a = dx.numerical_value_in (one);
            const auto b = dy.numerical_value_in (one);
            const auto half_width = .52f - .22f * b;
            const auto across = a / half_width;
            const proportion_t cover =
              flake ? smoothstep (
                        -.055f, .055f, 1.f - across * across - 1.09f * b * b) *
                        proportion[one]
                    : smoothstep (0.f, 1.f, inside.numerical_value_in (one)) *
                        proportion[one];

            unsigned char* px = &img[(y * N + x) * 4];
            px[0] = px[1] = px[2] = 255;
            px[3] = (unsigned char)(255.0f * cover.numerical_value_in (one));
          }

        render::TextureDesc desc;
        desc.width = N;
        desc.height = N;
        desc.format = render::TextureFormat::RGBA8;
        desc.filter = render::TextureFilter::Linear;
        desc.wrap = render::TextureWrap::Clamp;
        return r.create_texture (desc, &img[0]);
      }

      const render::Texture* flake_texture (render::Renderer& r) {
        static constexpr int key = 0;
        return r.cached_texture (
          &key, [] (auto& renderer) { return sprite_mask (renderer, true); });
      }
    }

    render::TexturePtr make_soft_disc_texture (render::Renderer& r) {
      return sprite_mask (r, false);
    }

    const render::Texture* soft_disc_texture (render::Renderer& r) {
      static constexpr int soft_disc_key = 0;
      return r.cached_texture (&soft_disc_key, make_soft_disc_texture);
    }

    namespace {
      constexpr int steam_strands = 8;
      constexpr int near_sections = 38;
    }

    // A single ribbon carries both the straw-coloured core and its thin
    // copper rim. Flow along V; the periodic tile costs one texture tap.
    const render::Texture* flame_texture (render::Renderer& r) {
      static constexpr int key = 0;
      return r.cached_texture (&key, [] (render::Renderer& renderer) {
        constexpr int n = 128;
        std::vector<std::uint8_t> pixels (n * n * 4);
        for (int j = 0; j < n; ++j)
          for (int i = 0; i < n; ++i) {
            const auto u = (i + .5f) / n;
            const auto v = (j + .5f) / n;
            const auto noise = [=] (int frequency, int seed) {
              return periodic_noise (u * proportion[one],
                                     v * proportion[one],
                                     frequency,
                                     seed)
                       .numerical_value_in (one) -
                     .5f;
            };
            const auto fold = .62f * noise (4, 37) + .26f * noise (9, 51) +
                              .11f * noise (19, 82);
            const auto x = std::abs (2.f * u - 1.f);
            const auto heat = 1.f - x + fold;
            const auto core = smoothstep (.52f, 1.08f, heat);
            auto* rgba = pixels.data () + 4 * (j * n + i);
            rgba[0] = 255;
            rgba[1] = std::uint8_t (83 + 172 * core);
            rgba[2] = std::uint8_t (18 + 237 * core * core);
            rgba[3] = std::uint8_t (255 * smoothstep (.16f, .83f, heat) *
                                    (1.f - smoothstep (.74f, .98f, x)));
          }
        render::TextureDesc desc;
        desc.width = desc.height = n;
        desc.format = render::TextureFormat::RGBA8;
        desc.filter = render::TextureFilter::Linear;
        desc.wrap = render::TextureWrap::Repeat;
        return renderer.create_texture (desc, pixels.data ());
      });
    }

    struct SpriteBatch::Recorder {
      render::DrawList list;
      bool busy = false;

      Recorder () {
        // One full plume of steam also covers the small groups of
        // beacons. A denser village can grow the same buffers once.
        list.reserve_quads (steam_strands * near_sections);
      }
    };

    namespace {
      void begin_sprites (render::DrawList& dl,
                          render::Renderer& renderer,
                          SpriteBatch::Kind kind) {
        using Kind = SpriteBatch::Kind;
        const auto texture = [&] () -> const render::Texture* {
          switch (kind) {
          case Kind::pane:
            return nullptr;
          case Kind::flake:
            return flake_texture (renderer);
          case Kind::flame:
            return flame_texture (renderer);
          case Kind::glow:
          case Kind::smoke:
            return soft_disc_texture (renderer);
          }
          throw std::invalid_argument ("unknown sprite kind");
        };
        render::DrawState state;
        state.sprite = true;
        state.blend = true;
        state.additive =
          kind == Kind::glow || kind == Kind::pane || kind == Kind::flame;
        state.depth_write = state.cull = false;
        dl.state (state);
        dl.lit (false);
        dl.set_texture (texture ());
        dl.begin (render::Prim::Quads);
      }
    }

    SpriteBatch::SpriteBatch (render::Renderer& renderer,
                              Kind kind,
                              position_t origin)
        : m_renderer (renderer) {
      static constexpr int key = 0;
      auto& pen = renderer.cached_resource<Recorder> (
        &key, [] (auto&) { return Recorder {}; });
      if (pen.busy)
        throw std::logic_error ("overlapping sprite batches");
      pen.list.clear (origin);
      begin_sprites (pen.list, renderer, kind);
      m_recorder = &pen;
      pen.busy = true;
    }

    void SpriteBatch::next (Kind kind) {
      auto& dl = list ();
      dl.end ();
      begin_sprites (dl, m_renderer, kind);
    }

    SpriteBatch::~SpriteBatch () {
      if (m_recorder)
        m_recorder->busy = false;
    }

    render::DrawList& SpriteBatch::list () & {
      if (!m_recorder)
        throw std::logic_error ("closed sprite batch");
      return m_recorder->list;
    }

    void SpriteBatch::draw (std::uint64_t motion) {
      auto& dl = list ();
      dl.end ();
      if (!dl.empty ())
        m_renderer.draw_list (dl, motion);
      m_recorder->busy = false;
      m_recorder = nullptr;
    }

    void draw_vapour (render::Renderer& renderer,
                      Vapour kind,
                      const position_t& source,
                      const position_t& camera,
                      direction_t wind,
                      proportion_t daylight,
                      seconds_t time,
                      proportion_t fire) {
      const auto steam = kind == Vapour::steam;
      if (steam && (time < seconds_t {} || time > 4.9f * u::s))
        return;
      const auto eye = camera - source;
      const meters_t distance = eye.magnitude ();
      if (distance > (steam ? 80.f : 420.f) * u::m)
        return;
      const auto& v = eye.numerical_value_in (u::m);
      const auto side = unit_direction (std::hypot (v[0], v[2]) > .001f
                                          ? normalized (Vec3 (v[2], 0, -v[0]))
                                          : Vec3 (1, 0, 0));
      const auto up = unit_direction (Vec3 (0, 1, 0));
      const auto w = direction_value (wind);
      const auto across = unit_direction (Vec3 (-w[2], 0, w[0]));
      const auto day = daylight.numerical_value_in (one);
      const auto tint =
        steam ? DisplayColor (
                  .74f + .24f * day, .69f + .29f * day, .59f + .40f * day)
              : DisplayColor (
                  .26f + .40f * day, .29f + .39f * day, .33f + .39f * day);
      SpriteBatch batch (renderer, SpriteBatch::Kind::smoke, source);
      auto& dl = batch.list ();
      dl.translate (source);

      // Follow a rising parcel back to its time of emission. Its curls,
      // width and density travel up the column with it. Separate strands
      // entrain the breeze at different rates as the plume slows and fans
      // out. A common drift keeps the strands together at the base.
      const auto life = (steam ? 2.45f : 5.2f) * u::s;
      const auto clear = smoothstep (.22f, 1.15f, meters_value (distance));
      const bool lit = fire > proportion_t {};
      const int strands = steam ? steam_strands : (lit ? 3 : 4);
      const int sections = distance > 50.f * u::m ? 14 : near_sections;
      for (int i = 0; i < strands; ++i) {
        const auto phase = hash_lane (i, 801) * PI2 * u::rad;
        const auto drift = .72f + .55f * hash_lane (i, 802);
        const auto scale = .69f + .61f * hash_lane (i, 803);
        const auto velocity = (steam ? 1.88f : .91f) * drift * u::m / u::s;
        struct Slice {
          displacement_t at;
          meters_t radius;
          proportion_t alpha;
          DisplayColor colour;
        };
        const auto slice = [&] (int j) {
          const auto t = static_cast<float> (j) / sections;
          const auto age = t * life;
          const auto born = time - age;
          const auto curl =
            phase + born * ((steam ? 5.6f : 2.7f) * drift * u::rad / u::s);
          const auto bend = born * (1.7f * u::rad / u::s);
          const auto swirl =
            libm::sin (curl + .72f * u::rad * libm::cos (2.31f * curl + phase));
          const auto rise = velocity * age * (1.f - .435f * t);
          // A fast roll at the head of the burst spreads the first
          // vapour out. The last drops leave much narrower filaments.
          const auto head =
            steam ? 1.f - smoothstep (.21f, .84f, seconds_value (born)) : 0.f;
          const auto bloom = head * smoothstep (0.f, .29f, t);
          const auto spread =
            (.018f + .21f * t + .25f * t * t + .145f * bloom) * u::m;
          const auto drifted = (.06f + .27f * t) * u::m / u::s * age;
          const auto at =
            along (up, rise) +
            along (wind,
                   drifted + spread * (.86f * libm::cos (curl) +
                                       .33f * libm::cos (bend))) +
            along (across, spread * (swirl + .47f * libm::sin (bend)));
          // A short, dense exhalation of steam followed by threads from
          // the last trickle. Thin in the stretched parts of each curl.
          const auto soft = .5f + .5f * libm::sin (curl * 1.77f - phase);
          const auto width =
            (steam ? .069f + .36f * t + .076f * bloom : .046f + .24f * t) *
            scale * (.68f + .59f * soft) * u::m;
          const auto birth = seconds_value (born);
          const auto jet =
            steam ? smoothstep (-.02f, .075f, birth) *
                      (1.f - smoothstep (.22f, 2.45f, birth)) *
                      (.42f + .58f * (1.f - smoothstep (.21f, .87f, birth)))
                  : 1.f;
          const auto density = clear * smoothstep (0.f, .058f, t) *
                               (1.f - smoothstep (.08f, .99f, t)) *
                               (.44f + .56f * soft);
          const auto alpha = (steam ? .136f : .043f) * jet * density;
          if (!lit)
            return Slice { at, width, alpha * proportion[one], tint };
          // Fresh smoke catches the fire, then cools into blue air.
          const auto warm = 1.f - smoothstep (.03f, .30f, t);
          return Slice {
            at,
            width * 1.5f,
            fire * (alpha * 2.3f),
            mix_display (tint, { 1.f, .53f, .21f }, warm * blend_weight[one])
          };
        };
        const auto edge = [&] (const Slice& s, int sign) {
          dl.color (s.colour, s.alpha);
          dl.uv (sign > 0 ? 1 : 0, .5f);
          dl.vertex (s.at + along (side, sign * s.radius));
        };
        auto base = slice (0);
        for (int j = 1; j <= sections; ++j) {
          const auto top = slice (j);
          if (base.alpha > proportion_t {} || top.alpha > proportion_t {}) {
            edge (base, -1);
            edge (base, 1);
            edge (top, 1);
            edge (top, -1);
          }
          base = top;
        }
      }
      batch.draw ();
    }
  }
}
