#include <moppe/game/kiosk_map.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game {
  render::TexturePtr kiosk_map (render::Renderer& renderer,
                                plan_position_t here,
                                const PlaceGround& ground,
                                const terrain::RouteGraph& routes) {
    // At 10.7 m per texel the 146 mm scale on the 1.6 m panel spans 250 m.
    constexpr int width = 256, height = 128, step = 4;
    constexpr meters_t texel = 10.7f * u::m;
    constexpr int stride = width / step + 1;
    struct Sample {
      meters_t level, water;
    };
    std::array<Sample, stride*(height / step + 1)> survey;
    for (int j = 0; j <= height / step; ++j) {
      for (int i = 0; i < stride; ++i) {
        const auto at =
          here + plan_displacement ((i * step - width / 2) * texel,
                                    (j * step - height / 2) * texel);
        auto& s = survey[j * stride + i];
        s.level = terrain::surface_elevation_value (ground.ground (at)) * u::m;
        s.water = terrain::surface_elevation_value (ground.water (at)) * u::m;
      }
    }
    using Ink = std::array<std::uint8_t, 4>;
    std::vector<Ink> pixels (width * height);
    for (int y = 0; y < height; ++y) {
      for (int x = 0; x < width; ++x) {
        const int i = y / step * stride + x / step;
        const blend_weight_t u = ((x % step + 0.5f) / step) * blend_weight[one];
        const blend_weight_t v = ((y % step + 0.5f) / step) * blend_weight[one];
        const auto reading = [&] (meters_t Sample::* member) {
          const meters_t a = survey[i].*member, b = survey[i + 1].*member;
          const meters_t c = survey[i + stride].*member;
          const meters_t d = survey[i + stride + 1].*member;
          const meters_t north = a + (b - a) * u.numerical_value_in (one);
          const meters_t south = c + (d - c) * u.numerical_value_in (one);
          return north + (south - north) * v.numerical_value_in (one);
        };
        auto& ink = pixels[y * width + x];
        const meters_t h = reading (&Sample::level);
        if (reading (&Sample::water) > h) {
          ink = { 146, 190, 188, 255 };
          continue;
        }
        const meters_t interval = 10 * u::m;
        const magnitude_t contour = h / interval;
        const meters_t dh = abs (survey[i + 1].level - survey[i].level) +
                            abs (survey[i + stride].level - survey[i].level);
        const bool line = std::abs (scalar_value (contour) -
                                    std::round (scalar_value (contour))) *
                            interval <
                          std::min (2.1f * u::m, dh * (0.50f / step));
        ink =
          line
            ? Ink { 158, 158, 126, 255 }
            : (static_cast<int> (std::floor (scalar_value (contour))) % 2 == 0
                 ? Ink { 213, 214, 181, 255 }
                 : Ink { 223, 222, 193, 255 });
      }
    }
    using MapPixels = quantity<pixel, Vec2>;
    const auto pixel_offset = [&] (plan_displacement_t d) {
      return (plan_value (d) / meters_value (texel)) * u::px;
    };
    for (const auto& way : routes.ways) {
      Ink ink { 174, 87, 47, 255 };
      auto radius2 = 0.85f * u::px * u::px;
      switch (way.tier) {
      case terrain::WayTier::Highway:
        ink = Ink { 188, 62, 42, 255 };
        radius2 = 2.65f * u::px * u::px;
        break;
      case terrain::WayTier::CountryRoad:
        ink = Ink { 156, 118, 46, 255 };
        radius2 = 1.85f * u::px * u::px;
        break;
      case terrain::WayTier::ForestTrack:
        ink = Ink { 106, 98, 66, 255 };
        radius2 = 1.25f * u::px * u::px;
        break;
      case terrain::WayTier::Trail:
        ink = Ink { 174, 72, 44, 255 };
        radius2 = 0.90f * u::px * u::px;
        break;
      case terrain::WayTier::FaintPath:
      case terrain::WayTier::Count:
        ink = Ink { 152, 118, 86, 255 };
        radius2 = 0.65f * u::px * u::px;
        break;
      }
      for (std::size_t k = 1; k < way.points.size (); ++k) {
        const MapPixels a = pixel_offset (terrain::torus_offset (
                              here, way.points[k - 1], ground.period)) +
                            Vec2 (width / 2, height / 2) * u::px;
        // Keep both ends on the same lap of the unwrapped way.
        const MapPixels delta =
          pixel_offset (way.points[k] - way.points[k - 1]);
        const auto& start = a.numerical_value_ref_in (u::px);
        const Vec2 end = (a + delta).numerical_value_in (u::px);
        const int x0 =
          std::max (0, int (std::floor (std::min (start[0], end[0]) - 2)));
        const int x1 = std::min (
          width - 1, int (std::ceil (std::max (start[0], end[0]) + 2)));
        const int y0 =
          std::max (0, int (std::floor (std::min (start[1], end[1]) - 2)));
        const int y1 = std::min (
          height - 1, int (std::ceil (std::max (start[1], end[1]) + 2)));
        for (int y = y0; y <= y1; ++y) {
          for (int x = x0; x <= x1; ++x) {
            const MapPixels p = Vec2 (x + .5f, y + .5f) * u::px - a;
            const auto length2 = dot (delta, delta);
            const proportion_t t =
              length2 > 0 * u::px * u::px
                ? std::clamp (
                    (dot (p, delta) / length2).numerical_value_in (one),
                    0.f,
                    1.f) *
                    proportion[one]
                : 0.f * proportion[one];
            const MapPixels d = p - delta * t.numerical_value_in (one);
            if (dot (d, d) < radius2)
              pixels[y * width + x] = ink;
          }
        }
      }
    }
    // Landmark dots for nearby convivial places on the local kiosk survey.
    for (const terrain::RoutePlace& place : routes.places) {
      using PK = terrain::PlaceKind;
      Ink dot_ink { 0, 0, 0, 0 };
      int rad = 2;
      switch (place.kind) {
      case PK::Village:
      case PK::Crossroads:
        dot_ink = Ink { 164, 52, 38, 255 };
        rad = 3;
        break;
      case PK::Harbor:
      case PK::Beach:
      case PK::Waterfall:
        dot_ink = Ink { 42, 114, 158, 255 };
        rad = 2;
        break;
      case PK::Campsite:
      case PK::Garden:
        dot_ink = Ink { 66, 118, 56, 255 };
        rad = 2;
        break;
      default:
        continue;
      }
      const MapPixels pt =
        pixel_offset (terrain::torus_offset (here, place.at, ground.period)) +
        Vec2 (width / 2, height / 2) * u::px;
      const int cx =
        static_cast<int> (std::lround (pt.numerical_value_ref_in (u::px)[0]));
      const int cy =
        static_cast<int> (std::lround (pt.numerical_value_ref_in (u::px)[1]));
      if (cx < rad + 1 || cx >= width - rad - 1 || cy < rad + 1 ||
          cy >= height - rad - 1)
        continue;
      for (int dy = -rad; dy <= rad; ++dy)
        for (int dx = -rad; dx <= rad; ++dx)
          if (dx * dx + dy * dy <= rad * rad)
            pixels[(cy + dy) * width + (cx + dx)] = dot_ink;
    }
    for (int y = -4; y <= 4; ++y)
      for (int x = -4; x <= 4; ++x) {
        const int r2 = x * x + y * y;
        if (r2 <= 16)
          pixels[(height / 2 + y) * width + width / 2 + x] =
            r2 > 7 ? Ink { 253, 242, 211, 255 } : Ink { 194, 64, 37, 255 };
      }
    return renderer.create_texture ({ width,
                                      height,
                                      render::TextureFormat::RGBA8,
                                      render::TextureFilter::Mipmap,
                                      render::TextureWrap::Clamp,
                                      8.0f },
                                    pixels.data ());
  }
}
