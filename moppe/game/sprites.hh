#ifndef MOPPE_GAME_SPRITES_HH
#define MOPPE_GAME_SPRITES_HH

#include <moppe/render/renderer.hh>

namespace moppe {
  namespace game {
    // The soft round sprite shared by Dust, BlobShadow, lights, spray, and
    // smoke: white with a smooth radial alpha falloff, so puffs read as smoke
    // and blob shadows as shade instead of hard-edged squares.
    render::TexturePtr make_soft_disc_texture (render::Renderer& r);

    // Shared renderer-owned copy of the soft disc sprite (uploaded once per
    // renderer and released before the backend device tears down).
    const render::Texture* soft_disc_texture (render::Renderer& r);
  }
}

#endif
