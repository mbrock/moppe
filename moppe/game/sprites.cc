#include <moppe/game/sprites.hh>

#include <algorithm>
#include <cmath>
#include <vector>

namespace moppe {
  namespace game {
    render::TexturePtr make_soft_disc_texture (render::Renderer& r) {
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
          // The disc's cover there, under a smooth shoulder.
          const proportion_t cover =
            (inside.numerical_value_in (one) * inside.numerical_value_in (one) *
             (3.0f - 2.0f * inside.numerical_value_in (one))) *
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

    const render::Texture* soft_disc_texture (render::Renderer& r) {
      static constexpr int soft_disc_key = 0;
      return r.cached_texture (&soft_disc_key, make_soft_disc_texture);
    }
  }
}
