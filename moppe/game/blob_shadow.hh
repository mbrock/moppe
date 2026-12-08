#ifndef MOPPE_GAME_BLOB_SHADOW_HH
#define MOPPE_GAME_BLOB_SHADOW_HH

#include <moppe/map/surface.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/renderer.hh>

namespace moppe {
  namespace game {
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

    private:
      const render::Texture* m_tex = nullptr;
    };
  }
}

#endif
