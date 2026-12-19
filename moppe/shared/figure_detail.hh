#ifndef MOPPE_GAME_FIGURE_DETAIL_HH
#define MOPPE_GAME_FIGURE_DETAIL_HH

#include <moppe/gfx/signal.hh>
#include <moppe/render/surface_detail.hh>
#include <moppe/shared/figure.hh>

namespace moppe::game::figure {
  struct Detail {
    magnitude_t u {}, v {}; // unwrapped coordinates, in material repeats
    blend_weight_t flush {};
    blend_weight_t root {}; // skin showing through at fine hair roots
    std::uint8_t transmission = 0;
    std::uint8_t oil = 0;
  };

  Detail detail_at (const Vertex& vertex, render::SurfaceDetail kind);

  // One exposure for the whole wearer, including the cloth simulation.
  // Read each patch with its own material and posed normal before relief.
  class SurfaceWater {
  public:
    explicit SurfaceWater (const AvatarSkeleton& pose);
    blend_weight_t on (render::SurfaceDetail kind,
                       const direction_t& normal) const {
      using D = render::SurfaceDetail;
      // Exposed shoulders and the top of a cap collect rain first. Once
      // soaked through, the whole surface carries water, even underneath.
      const auto wet = m_wetness.numerical_value_in (one);
      const auto up = smoothstep (-.65f, .85f, direction_value (normal)[1]);
      const auto drops =
        m_drops * (1.f - m_shelter.numerical_value_in (one) * (1.f - up));
      switch (kind) {
      case D::Skin:
        return drops + (1.f * blend_weight[one] - drops) *
                         m_sweat.numerical_value_in (one);
      case D::Hair:
        // Damp strands stay together after the visible drops have gone.
        return drops + (1.f * blend_weight[one] - drops) * (.63f * wet);
      // Thirsty dry linen takes in the first few drops. Dressed leather
      // and painted steel shed the same shower almost immediately.
      case D::Linen:
        return drops * (.16f + .42f * wet);
      case D::Wood:
        return drops * (.31f + .38f * wet);
      case D::Twill:
        return drops * (.33f + .38f * wet);
      case D::Canvas:
        return drops * (.47f + .31f * wet);
      case D::Leather:
        return drops * (.83f + .14f * wet);
      case D::Metal:
        return drops;
      default:
        return {};
      }
    }

  private:
    blend_weight_t m_wetness, m_drops, m_shelter, m_sweat {};
  };
}

#endif
