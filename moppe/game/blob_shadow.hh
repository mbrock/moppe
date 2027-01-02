#ifndef MOPPE_GAME_BLOB_SHADOW_HH
#define MOPPE_GAME_BLOB_SHADOW_HH

#include <moppe/map/surface.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/renderer.hh>

namespace moppe {
  namespace game {
    struct AvatarSkeleton;

    // A soft dark disc projected on the ground under a vehicle: the
    // classic cheap stand-in for a real cast shadow, and it reads
    // wonderfully -- especially while boosting, when it shrinks and
    // fades below you.
    class BlobShadow {
    public:
      void load (render::Renderer& r);

      // The disc on the ground under `pos`, of `radius` while it is low.
      void draw (render::DrawList& dl,
                 const map::SurfaceGeometry& surface,
                 const position_t& pos,
                 meters_t radius);

      // A tight patch where the tread meets the road.
      void under_tyre (render::DrawList& dl,
                       const map::SurfaceGeometry& surface,
                       const position_t& hub,
                       meters_t radius,
                       proportion_t weight);

      // Diffuse shade under the body, tight contact at each end of
      // the boot. All five discs share one texture and one draw run.
      void under_walker (render::DrawList& dl,
                         const map::SurfaceGeometry& surface,
                         const AvatarSkeleton& pose,
                         position_t origin = {},
                         proportion_t snow = {},
                         scale_factor_t size = 1.f * scale_factor[one]);

    private:
      void disc (render::DrawList& dl,
                 const map::SurfaceGeometry& surface,
                 const position_t& pos,
                 meters_t radius,
                 meters_t reach,
                 meters_t lift,
                 proportion_t shade,
                 bool on_mesh = false,
                 proportion_t snow = {},
                 const direction_t* ski = nullptr);

      const render::Texture* m_tex = nullptr;
    };
  }
}

#endif
