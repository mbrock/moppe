#ifndef MOPPE_GAME_FIGURE_HH
#define MOPPE_GAME_FIGURE_HH

#include <moppe/color.hh>
#include <moppe/game/avatar.hh>
#include <moppe/game/outfit.hh>
#include <moppe/gfx/math.hh>
#include <moppe/render/draw.hh>

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace moppe::game {
  struct AvatarCustomization;
}

namespace moppe::game::figure {
  // The hiker, modelled and rigged in models/hiker.blend and exported by
  // tools/figure/export.py to compressed Arrow bundles under
  // data/models/hiker/ plus metadata in hiker_model.hh. Pairs are left then
  // right, matching AvatarSkeleton's indices.
  enum Bone : std::uint8_t {
    pelvis,
    spine,
    chest,
    head,
    thigh,
    shin = thigh + 2,
    foot = shin + 2,
    upper_arm = foot + 2,
    forearm = upper_arm + 2,
    hand = forearm + 2,
    bone_count = hand + 2
  };

  // A bone's frame: its origin, and its axes -- y along the bone, z toward
  // the reference the bone is rolled to, x = y cross z.
  struct Frame {
    std::array<float, 3> origin;
    std::array<float, 3> x, y, z;
  };

  // A vertex of the rest mesh with its smooth normal and up to four bones,
  // whose weights sum to one.
  struct Vertex {
    std::array<float, 3> position;
    std::array<float, 3> normal;
    std::uint8_t bone[4];
    float weight[4];
  };

  struct Triangle {
    std::uint16_t vertex[3];
    std::uint8_t colour;
  };

  std::span<const Frame, bone_count> rest () noexcept;
  std::span<const DisplayColor> colours ();
  // Each colour's name in the model: jacket, cap, scarf, and so on.
  std::span<const char* const> colour_names () noexcept;
  std::span<const Vertex> vertices ();
  std::span<const Triangle> triangles ();

  // Each bone's frame in the posed skeleton.
  std::array<Frame, bone_count> pose (const AvatarSkeleton& k);

  // The rest mesh's vertices and normals carried to the pose `k`, by
  // linear blend skinning; the normals take the blended rotation.
  void skin (const AvatarSkeleton& k,
             std::vector<Vec3>& points,
             std::vector<Vec3>& normals);

  // The colour a paint of the model takes in an outfit.
  DisplayColor outfit_colour (std::size_t colour, Outfit outfit);

  // The jacket paint of `outfit`, or `fallback` if the model has none.
  DisplayColor jacket_colour (Outfit outfit,
                              DisplayColor fallback = { 0.24f, 0.72f, 0.44f });

  // Temporarily overrides figure::draw on the current thread with a custom
  // avatar palette (used when drawing the local player, cleared for peers).
  struct ScopedAvatar {
    explicit ScopedAvatar (const AvatarCustomization* style) noexcept;
    ~ScopedAvatar () noexcept;
    ScopedAvatar (const ScopedAvatar&) = delete;
    ScopedAvatar& operator= (const ScopedAvatar&) = delete;

  private:
    const AvatarCustomization* m_previous;
  };

  // Temporarily omits head/cap/hair/face triangles on the current thread so
  // the local player's own torso, arms, hands, and legs remain visible in
  // first-person (CAM_HELMET) without clipping the eye camera.
  struct ScopedHeadless {
    explicit ScopedHeadless (bool headless) noexcept;
    ~ScopedHeadless () noexcept;
    ScopedHeadless (const ScopedHeadless&) = delete;
    ScopedHeadless& operator= (const ScopedHeadless&) = delete;

  private:
    bool m_previous;
  };

  // Skins the figure to `k` and draws it as smooth-shaded triangles,
  // dressed in `outfit` (or the active ScopedAvatar when set).
  void draw (render::DrawList& dl,
             const AvatarSkeleton& k,
             Outfit outfit = Outfit::blue_jacket);
}

#endif
