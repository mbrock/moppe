#ifndef MOPPE_GAME_SPRITES_HH
#define MOPPE_GAME_SPRITES_HH

#include <moppe/render/renderer.hh>

#include <cstdint>

namespace moppe {
  namespace game {
    // The soft round sprite shared by Dust, BlobShadow, lights, spray, and
    // smoke: white with a smooth radial alpha falloff, so puffs read as smoke
    // and blob shadows as shade instead of hard-edged squares.
    render::TexturePtr make_soft_disc_texture (render::Renderer& r);

    // Shared renderer-owned copy of the soft disc sprite (uploaded once per
    // renderer and released before the backend device tears down).
    const render::Texture* soft_disc_texture (render::Renderer& r);
    const render::Texture* flame_texture (render::Renderer& r);

    // A renderer lends its sprite recorder to one batch at a time.
    // Submission consumes the loan. Unwinding drops unfinished geometry.
    class SpriteBatch {
    public:
      enum class Kind { glow, smoke, pane, flake, flame };
      explicit SpriteBatch (render::Renderer& renderer,
                            Kind kind = Kind::glow,
                            position_t origin = {});
      ~SpriteBatch ();
      SpriteBatch (const SpriteBatch&) = delete;
      SpriteBatch& operator= (const SpriteBatch&) = delete;

      render::DrawList& list () &;
      // Start another run without losing the batch's transform,
      // accumulated vertices or fog override.
      void next (Kind);
      void draw (std::uint64_t motion = 0);

    private:
      struct Recorder;
      render::Renderer& m_renderer;
      Recorder* m_recorder;
    };

    // Woodsmoke drifts continuously. For the shorter, brighter plume
    // of steam, time starts as the first drop lands on the stones.
    enum class Vapour { smoke, steam };
    void draw_vapour (render::Renderer& renderer,
                      Vapour kind,
                      const position_t& source,
                      const position_t& camera,
                      direction_t wind,
                      proportion_t daylight,
                      seconds_t time,
                      proportion_t fire = {});
  }
}

#endif
