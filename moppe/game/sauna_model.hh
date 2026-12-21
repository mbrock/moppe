#ifndef MOPPE_GAME_SAUNA_MODEL_HH
#define MOPPE_GAME_SAUNA_MODEL_HH

#include <moppe/game/sauna.hh>
#include <moppe/game/sauna_stove.hh>
#include <moppe/gfx/math.hh>
#include <moppe/render/text.hh>
#include <moppe/render/types.hh>

#include <array>
#include <cstdint>

namespace moppe::render {
  struct MeshTransform;
  class Renderer;
}

namespace moppe::game {
  class StructureShading;

  // Local to the floor centre. The lake, window and seated view face +Z.
  namespace sauna_layout {
    inline constexpr meters_t half_width = 2.40f * u::m;
    inline constexpr meters_t half_depth = 1.90f * u::m;
    inline constexpr meters_t vestibule_width = 2.16f * u::m;
    inline constexpr meters_t east = half_width + vestibule_width;
    inline constexpr meters_t partition = 2.35f * u::m;
    inline constexpr meters_t loft_level = 2.46f * u::m;
    inline constexpr meters_t ridge = .85f * u::m;
    inline constexpr meters_t peak = 4.98f * u::m;
    inline constexpr meters_t wall_plate = 3.12f * u::m;
    inline meters_t gable_top (meters_t x) {
      const auto run = x < ridge ? ridge + half_width : east - ridge;
      return peak - (peak - wall_plate) * scalar_value (abs (x - ridge) / run);
    }

    // A lens in the room sees the roof from underneath. Looking down
    // from above the gable still calls for the normal cutaway.
    inline bool indoors (displacement_t eye) {
      const auto x = x_of (eye);
      return x > -half_width && x < east && abs (z_of (eye)) < half_depth &&
             y_of (eye) > meters_t {} && y_of (eye) < gable_top (x);
    }
    inline constexpr meters_t entry_x = 3.38f * u::m;
    inline const auto shift_entry =
      displacement (entry_x - 1.50f * u::m, 0 * u::m, 0 * u::m);
    inline const auto shift_hooks =
      displacement (vestibule_width, 0 * u::m, -.11f * u::m);
    inline const auto inner_sill =
      displacement (partition, 0 * u::m, 1.f * u::m);
    inline const auto inner_hinge =
      displacement (2.426f * u::m, 0 * u::m, 1.458f * u::m);
    inline const auto loft_lamp =
      displacement (-.80f * u::m, 2.855f * u::m, -1.438f * u::m);
    inline const auto entry_lamp =
      displacement (4.265f * u::m, 1.939f * u::m, .630f * u::m);
    inline constexpr meters_t porch_left = -4.55f * u::m;
    inline constexpr meters_t porch_front = 3.98f * u::m;
    inline constexpr meters_t porch_right = 4.74f * u::m;
    inline constexpr meters_t porch_break = -.40f * u::m;
    // Fire bed above the graded yard, on the west end of the worktop.
    inline const auto grill =
      displacement (-5.9f * u::m, .34f * u::m, 0 * u::m);
    struct Window {
      meters_t left, right, low, high;
    };
    constexpr Window lake {
      -1.82f * u::m, .23f * u::m, 1.24f * u::m, 1.89f * u::m
    };
    constexpr Window grove {
      -1.94f * u::m, -.20f * u::m, 1.55f * u::m, 2.15f * u::m
    };
    inline constexpr meters_t deck_end = 3.55f * u::m;
    inline constexpr meters_t landing_x = .65f * u::m;
    inline constexpr meters_t landing_half_width = .75f * u::m;
    inline constexpr meters_t landing_step = 2.f * u::m;
    inline constexpr meters_t seat_height = .91f * u::m;
    inline constexpr meters_t step_height = .455f * u::m;
    inline constexpr meters_t water_low = .492f * u::m;
    inline constexpr meters_t water_high = .692f * u::m;

    inline const auto bench =
      displacement (-.69f * u::m, seat_height, -1.34f * u::m);
    inline const auto bench_low =
      displacement (-.69f * u::m, step_height, -.70f * u::m);
    inline const auto stove =
      displacement (1.69f * u::m, 0 * u::m, -1.12f * u::m);
    inline const auto hearth_stance =
      displacement (1.29f * u::m, 0 * u::m, .135f * u::m);
    inline const auto hearth_aim =
      displacement (1.68f * u::m, 0 * u::m, -.73f * u::m);
    inline const auto hatch_hinge =
      stove + displacement (.28f * u::m, 0 * u::m, .374f * u::m);
    inline const auto tinder_tip =
      displacement (.067f * u::m, -.075f * u::m, -.204f * u::m);
    inline const auto stones =
      displacement (1.69f * u::m, .97f * u::m, -1.12f * u::m);
    inline const auto firebox =
      displacement (1.69f * u::m, .36f * u::m, -.73f * u::m);
    inline const auto flue =
      displacement (1.69f * u::m, 5.68f * u::m, -1.35f * u::m);
    inline const auto thermometer =
      displacement (.35f * u::m, 1.86f * u::m, -1.65f * u::m);
    inline const auto wood =
      displacement (1.95f * u::m, .36f * u::m, .22f * u::m);
    // Horizontal offsets from each tier's origin, shared by the retained
    // models and the hand path. The cut face rests on the tier's plane.
    inline displacement_t split_slot (int i) {
      return displacement (
        (16 * i - 8) * .001f * u::m, 0 * u::m, (156 * i - 78) * .001f * u::m);
    }
    inline displacement_t fire_slot (int i) {
      return displacement (
        (16 * i - 8) * .001f * u::m, 0 * u::m, (136 * i + 98) * .001f * u::m);
    }
    inline const auto stack =
      displacement (-1.42f * u::m, .37f * u::m, 2.17f * u::m);
    inline const auto block =
      displacement (-.54f * u::m, .48f * u::m, 2.57f * u::m);
    inline const auto bucket =
      displacement (.48f * u::m, step_height, -.70f * u::m);
    inline const auto stance =
      displacement (.53f * u::m, 0 * u::m, .04f * u::m);
    inline const auto water_strike =
      displacement (1.62f * u::m, .98f * u::m, -1.10f * u::m);
    inline const auto aim =
      displacement (1.14f * u::m, 0 * u::m, -1.18f * u::m);
    inline const auto dipper =
      displacement (.16f * u::m, .75f * u::m, -.70f * u::m);
    // Offset from the grip, in the ladle's own frame.
    inline const auto bowl =
      displacement (0 * u::m, -.035f * u::m, .32f * u::m);
    inline const auto lamp =
      displacement (.824f * u::m, 1.92f * u::m, -1.533f * u::m);
    inline const auto sconce =
      displacement (.84f * u::m, 1.66f * u::m, 2.04f * u::m) + shift_entry;
    inline const auto porch_light =
      displacement (-2.79f * u::m, 1.935f * u::m, 3.433f * u::m);
    inline const auto threshold = displacement (entry_x, 0 * u::m, half_depth);
    inline const auto hinge =
      displacement (1.99f * u::m, 0 * u::m, 1.94f * u::m) + shift_entry;
    inline const auto handle =
      displacement (1.15f * u::m, 1.02f * u::m, 2.0f * u::m) + shift_entry;
    inline constexpr radians_t swing = 100.0f * u::deg;
  }

  struct SaunaPose {
    proportion_t door {}, entry {}, foyer {}, upstairs {};
    proportion_t water = 1.0f * proportion[one];
    int splits = 2;
    int rounds = 12;
    int logs = 2;
    bool dipper = true;
    bool lamp = true;
    bool draft = true;
    StoveGesture stove {};
    meters_t landing {}; // Zero or up to four two-metre sections.
    sauna_temperature_t temperature = sauna_celsius (5.f);
    // Look in over the lake wall and the nearer side of the room.
    bool cutaway = false;
    proportion_t uncover {}; // Kept solid for shadows and reflections.
    proportion_t partition_fade {};
    std::array<proportion_t, 2> sleeping {};
    std::array<bool, 4> occupied {}; // guest packs on the coat hooks
  };

  class SaunaModel {
  public:
    void rebuild (render::Renderer&, StructureShading* batch = nullptr);

    // One instance occupies 64 motion IDs. Pass zero for the shadow pass.
    void draw (render::Renderer&,
               const render::MeshTransform& frame,
               const SaunaPose& pose,
               meters_t distance,
               std::uint64_t motion_base = 0) const;
    // A filled ladle uses the following motion ID for its free surface.
    void draw_dipper (render::Renderer&,
                      const render::MeshTransform& grip,
                      std::uint64_t motion_id = 0,
                      proportion_t fill = {}) const;

  private:
    render::TexturePtr m_pine, m_spruce, m_end, m_metal;
    render::MeshPtr m_room, m_exterior, m_door, m_lights, m_draft;
    render::MeshPtr m_shell, m_cut_door;
    render::MeshPtr m_cap, m_linen;
    render::MeshPtr m_hatch, m_tinder;
    render::MeshPtr m_carrier, m_carrier_far;
    render::MeshPtr m_reveal, m_upper, m_divider, m_inner;
    render::MeshPtr m_dry_gear, m_dry_gear_mid;
    render::MeshPtr m_stair, m_bedding, m_middle, m_port, m_brass;
    std::array<std::array<render::MeshPtr, 2>, 2> m_covers;
    render::MeshPtr m_dipper, m_water, m_needle;
    render::TextList m_scale;
    render::MeshPtr m_landing, m_landing_far, m_landing_first, m_ladder;
    std::array<render::MeshPtr, 4> m_rounds, m_rounds_far;
    std::array<render::MeshPtr, 2> m_charge, m_charge_far, m_held;
    std::array<render::MeshPtr, 2> m_splits, m_reversed, m_splits_far;
  };
}

#endif
