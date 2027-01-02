#include <moppe/shared/building_materials.hh>
#include <moppe/shared/tiled_texture.hh>

#include <tests/recording_renderer.hh>
#include <tests/test.hh>

namespace moppe::game {
  namespace {
    struct MaterialRecorder : test::RecordingRenderer {
      int uploads = 0;
      render::TextureEncoding encoding {};
      render::TexturePtr create_texture (const render::TextureDesc& desc,
                                         const void*) override {
        ++uploads;
        encoding = desc.encoding;
        return std::make_shared<render::Texture> ();
      }
    };

    MOPPE_TEST (tiled_textures_share_a_live_material_within_one_renderer) {
      MaterialRecorder a, b;
      std::weak_ptr<render::Texture> resource;
      {
        BuildingMaterials farm, shed;
        farm.load (a, false);
        MOPPE_CHECK (a.uploads == 4 && !farm.folded_sheet);
        shed.load (a, true);
        MOPPE_CHECK (a.uploads == 5 && shed.folded_sheet);
        MOPPE_CHECK (farm.boards == shed.boards && farm.slate == shed.slate);
        constexpr auto path = "textures/sawn-boards.tga";
        resource = farm.boards;
        MOPPE_CHECK (load_tiled_tga (a, path) == farm.boards);
        MOPPE_CHECK (load_tiled_tga (b, path) != farm.boards);
        MOPPE_CHECK (a.uploads == 5 && b.uploads == 1);
        auto adjust = [] (std::span<std::uint8_t> pixels, int) {
          pixels[0] = 128;
        };
        auto custom = load_tiled_tga (a, path, adjust);
        MOPPE_CHECK (load_tiled_tga (a, path, adjust) == custom);
        MOPPE_CHECK (custom != farm.boards && a.uploads == 6);
        using render::TextureEncoding;
        MOPPE_CHECK (a.encoding == TextureEncoding::SRGB);
        const auto linear =
          load_tiled_tga (a, path, nullptr, TextureEncoding::Linear);
        MOPPE_CHECK (linear != farm.boards);
        MOPPE_CHECK (a.encoding == TextureEncoding::Linear);
      }
      MOPPE_CHECK (resource.expired ());
      BuildingMaterials later;
      later.load (a, false);
      MOPPE_CHECK (a.uploads == 11);
    }
  }
}
