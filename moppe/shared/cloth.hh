#ifndef MOPPE_GAME_CLOTH_HH
#define MOPPE_GAME_CLOTH_HH

#include <moppe/color.hh>
#include <moppe/gfx/math.hh>

#include <cstdint>
#include <memory>
#include <span>

namespace moppe::render {
  class DrawList;
  class Texture;
}

namespace moppe::game {
  struct AvatarSkeleton;

  void draw_yule_hat (render::DrawList& dl,
                      const AvatarSkeleton& k,
                      bool elf,
                      DisplayColor skin);

  // Capsule endpoints are in the same frame as the posed figure.
  struct ClothCollider {
    position_t a {}, b {};
    meters_t radius {};
  };

  struct ClothInput {
    seconds_t time {};
    velocity_t wind {}; // air velocity in world axes
    blend_weight_t wetness {};
    bool cloak = false;
    bool backpack = false;
    bool seated = false;
    position_t origin {}; // world position of the pose's local origin
    std::span<const ClothCollider> obstacles {};
    bool submerged = false;
    bool riding = false;
    bool yule = false;
  };

  // One persistent instance per actor. Repeated passes at the same
  // time do not advance the simulation. Reset when reusing an actor slot.
  class Cloth {
  public:
    Cloth ();
    ~Cloth ();
    Cloth (Cloth&&) noexcept;
    Cloth& operator= (Cloth&&) noexcept;
    void reset ();
    void step (const AvatarSkeleton& pose, const ClothInput& input);
    void draw (render::DrawList& dl,
               DisplayColor color,
               const render::Texture* atlas = nullptr,
               const AvatarSkeleton* wearer = nullptr) const;

    // Double-sided cloak, available only while worn. The offsets are
    // relative to the hips and valid until the next step. Indices are
    // shared by all wearers, with permanent storage for the renderer.
    struct Surface {
      position_t root;
      std::span<const displacement_t> offsets;
      std::span<const std::uint16_t> corners;
    };
    Surface surface () const;

    // Displacements from the skinned rest shape, in world axes.
    displacement_t hair () const;
    displacement_t pompom () const;
    displacement_t hem () const;
    displacement_t cuff (int side) const;

    static constexpr int columns = 15;
    static constexpr int rows = 17;
    position_t point (int row, int column) const;

  private:
    struct Simulation;
    std::unique_ptr<Simulation> m_sim;
  };
}

#endif
