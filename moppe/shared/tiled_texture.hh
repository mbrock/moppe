#ifndef MOPPE_GAME_TILED_TEXTURE_HH
#define MOPPE_GAME_TILED_TEXTURE_HH

#include <moppe/render/renderer.hh>

#include <cstdint>
#include <span>
#include <string>

namespace moppe::game {
  // An optional in-place adjustment works on the decoded RGB(A) pixels
  // before making the mip chain. The upload owns no extra copy.
  using TileFilter = void (*) (std::span<std::uint8_t>, int channels);

  render::TexturePtr load_tiled_tga (
    render::Renderer& renderer,
    const std::string& relative,
    TileFilter filter = nullptr,
    render::TextureEncoding encoding = render::TextureEncoding::SRGB);
}

#endif
