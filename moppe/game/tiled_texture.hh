#ifndef MOPPE_GAME_TILED_TEXTURE_HH
#define MOPPE_GAME_TILED_TEXTURE_HH

#include <moppe/gfx/tga.hh>
#include <moppe/platform/platform.hh>
#include <moppe/render/renderer.hh>

#include <stdexcept>
#include <string>

namespace moppe::game {
  inline render::TexturePtr load_tiled_tga (render::Renderer& renderer,
                                            const std::string& relative) {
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
    return renderer.create_texture (desc, image.GetImg ());
  }
}

#endif
