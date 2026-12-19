#ifndef MOPPE_GAME_TILED_TEXTURE_HH
#define MOPPE_GAME_TILED_TEXTURE_HH

#include <moppe/gfx/tga.hh>
#include <moppe/platform/platform.hh>
#include <moppe/render/renderer.hh>

#include <span>
#include <stdexcept>
#include <string>

namespace moppe::game {
  // An optional in-place adjustment works on the decoded RGB(A) pixels
  // before making the mip chain. The upload owns no extra copy.
  using TileFilter = void (*) (std::span<std::uint8_t>, int channels);

  inline render::TexturePtr load_tiled_tga (render::Renderer& renderer,
                                            const std::string& relative,
                                            TileFilter filter = nullptr) {
    auto path = platform::asset_path (relative);
    tga_image::TGAImg image;
    if (image.Load (path.data ()) != IMG_OK)
      throw std::runtime_error ("failed to load texture: " + path);
    render::TextureDesc desc;
    desc.width = image.GetWidth ();
    desc.height = image.GetHeight ();
    desc.format = image.GetBPP () == 32 ? render::TextureFormat::RGBA8
                                        : render::TextureFormat::RGB8;
    desc.filter = render::TextureFilter::Mipmap;
    desc.wrap = render::TextureWrap::Repeat;
    desc.max_anisotropy = 8.0f;
    if (filter) {
      auto channels = image.GetBPP () / 8;
      filter (
        { image.GetImg (), std::size_t (desc.width) * desc.height * channels },
        channels);
    }
    return renderer.create_texture (desc, image.GetImg ());
  }
}

#endif
