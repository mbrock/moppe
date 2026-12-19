#include <moppe/game/tiled_texture.hh>

#include <moppe/gfx/tga.hh>
#include <moppe/platform/platform.hh>

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <vector>

namespace moppe::game {
  namespace {
    struct TileUpload {
      std::string name;
      TileFilter filter;
      std::weak_ptr<render::Texture> texture;
    };

    render::TexturePtr decode (render::Renderer& renderer,
                               const std::string& relative,
                               TileFilter filter) {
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
        filter ({ image.GetImg (),
                  std::size_t (desc.width) * desc.height * channels },
                channels);
      }
      return renderer.create_texture (desc, image.GetImg ());
    }
  }

  render::TexturePtr load_tiled_tga (render::Renderer& renderer,
                                     const std::string& relative,
                                     TileFilter filter) {
    // Bridge planks, buildings, stations and garden sessions can all
    // borrow a tile. The last user still determines the GPU lifetime.
    static constexpr int key = 0;
    auto& tiles = renderer.cached_resource<std::vector<TileUpload>> (
      &key, [] (auto&) { return std::vector<TileUpload> {}; });
    auto it = std::ranges::find_if (tiles, [&] (const TileUpload& tile) {
      return tile.name == relative && tile.filter == filter;
    });
    if (it != tiles.end ())
      if (auto existing = it->texture.lock ())
        return existing;
    auto value = decode (renderer, relative, filter);
    if (it != tiles.end ())
      it->texture = value;
    else if (value)
      tiles.push_back ({ relative, filter, value });
    return value;
  }
}
