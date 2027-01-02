#include <moppe/shared/tiled_texture.hh>

#include <moppe/gfx/tga.hh>
#include <moppe/platform/platform.hh>
#include <moppe/render/shared_texture.hh>

#include <stdexcept>

namespace moppe::game {
  namespace {
    struct TileKey {
      std::string name;
      TileFilter filter;
      render::TextureEncoding encoding;
      bool operator== (const TileKey&) const = default;
    };

    render::TexturePtr decode (render::Renderer& renderer, const TileKey& key) {
      auto path = platform::asset_path (key.name);
      tga_image::TGAImg image;
      if (image.Load (path.data ()) != IMG_OK)
        throw std::runtime_error ("failed to load texture: " + path);
      render::TextureDesc desc;
      desc.width = image.GetWidth ();
      desc.height = image.GetHeight ();
      desc.encoding = key.encoding;
      desc.format = image.GetBPP () == 32 ? render::TextureFormat::RGBA8
                                          : render::TextureFormat::RGB8;
      desc.filter = render::TextureFilter::Mipmap;
      desc.wrap = render::TextureWrap::Repeat;
      desc.max_anisotropy = 8.0f;
      if (auto filter = key.filter) {
        auto channels = image.GetBPP () / 8;
        filter ({ image.GetImg (),
                  std::size_t (desc.width) * desc.height * channels },
                channels);
      }
      return renderer.create_texture (desc, image.GetImg ());
    }
  }

  render::TexturePtr load_tiled_tga (render::Renderer& renderer,
                                     const std::string& relative,
                                     TileFilter filter,
                                     render::TextureEncoding encoding) {
    const TileKey key { relative, filter, encoding };
    return render::shared_texture (
      renderer, key, [&] { return decode (renderer, key); });
  }
}
