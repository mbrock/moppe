#ifndef MOPPE_GAME_FIGURE_HH
#define MOPPE_GAME_FIGURE_HH

#include <moppe/color.hh>
#include <moppe/gfx/math.hh>
#include <moppe/render/draw.hh>
#include <moppe/shared/avatar.hh>
#include <moppe/shared/outfit.hh>

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace moppe::render {
  class Renderer;
}

namespace moppe::game {
  struct AvatarCustomization;
  struct ClothCollider;
  class Cloth;
}

namespace moppe::game::figure {
  // The machine owns the capsule geometry. Keep it alive for this scope.
  struct ScopedSeat {
    explicit ScopedSeat (std::span<const ClothCollider> obstacles,
                         bool riding = true) noexcept;
    ~ScopedSeat ();
    ScopedSeat (const ScopedSeat&) = delete;
    ScopedSeat& operator= (const ScopedSeat&) = delete;

    std::span<const ClothCollider> obstacles;
    bool riding;

  private:
    const ScopedSeat* m_previous;
  };

  // The deployed cloak is borrowed until this wearer's next step.
  const Cloth* apply_garments (render::DrawList& dl,
                               AvatarSkeleton& k,
                               const AvatarCustomization& style,
                               std::uint64_t id,
                               bool headless,
                               const render::Texture* atlas = nullptr);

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

  // During a player draw the renderer can stream each posed vertex
  // once and reuse the rig's triangle indices. Keep each player's
  // motion history independent of the surrounding world draw list.
  struct ScopedStream {
    ScopedStream (render::Renderer& renderer,
                  std::uint32_t slot,
                  seconds_t time = {});
    ScopedStream (render::DeformedRenderer& renderer,
                  std::uint32_t slot,
                  seconds_t time = {}) noexcept;
    ~ScopedStream ();
    ScopedStream (const ScopedStream&) = delete;
    ScopedStream& operator= (const ScopedStream&) = delete;

  private:
    friend void draw (render::DrawList&, const AvatarSkeleton&, Outfit);
    render::DeformedRenderer& m_renderer;
    const render::Texture* m_detail = nullptr;
    std::uint64_t m_base;
    std::uint32_t m_next = 1;
    bool m_primary = false;
    seconds_t m_clock;
    ScopedStream* m_previous;
  };

  // Draw this player's build, hair and outfit for the duration of a
  // local or companion pass. Pass null to use the figure's own outfit.
  struct ScopedAvatar {
    explicit ScopedAvatar (const AvatarCustomization* style) noexcept;
    ~ScopedAvatar () noexcept;
    ScopedAvatar (const ScopedAvatar&) = delete;
    ScopedAvatar& operator= (const ScopedAvatar&) = delete;

    // Query the wearer for this local or companion draw. The gardener's
    // belt bag stays on through a transfer, without a pack to put down.
    static bool has_backpack () noexcept;
    static const AvatarCustomization& wearer () noexcept;

  private:
    const AvatarCustomization* m_previous;
  };

  // Keep the local player's sleeves, hands and lap in first person.
  // Omit everything the eye camera can pass through, including the
  // shirt collar, harness, pack and neckerchief.
  struct ScopedHeadless {
    explicit ScopedHeadless (bool headless) noexcept;
    ~ScopedHeadless () noexcept;
    ScopedHeadless (const ScopedHeadless&) = delete;
    ScopedHeadless& operator= (const ScopedHeadless&) = delete;

  private:
    bool m_previous;
  };

  // Articulated sun occluders for the near shadow cascade.
  // Keep the joints in the same local frame as the skin. The renderer
  // subtracts the cascade focus before adding the limb translations.
  void cast_shadow (render::Renderer& renderer,
                    const AvatarSkeleton& local,
                    position_t origin,
                    seconds_t time = {},
                    const Mat4& basis = {});

  // Skins the figure to `k` and draws it as smooth-shaded triangles,
  // dressed in `outfit` (or the active ScopedAvatar when set).
  void draw (render::DrawList& dl,
             const AvatarSkeleton& k,
             Outfit outfit = Outfit::blue_jacket);
}

#endif
