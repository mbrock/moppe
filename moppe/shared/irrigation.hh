#pragma once

#include <moppe/shared/action_list.hh>
#include <moppe/shared/waterworks.hh>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace moppe::mov {
  class TrunkField;
}

namespace moppe::game {
  class Walker;
  struct WalkerPose;
  struct AvatarSkeleton;

  namespace irrigation {
    enum class Action : std::uint8_t {
      raise_lid,
      lower_lid,
      supply_on,
      supply_off,
      take_coil,
      stow,
      connect,
      disconnect,
      tap_on,
      tap_off,
      put_down,
      pick_up,
      wash,
      drain,
      plug
    };

    struct Control {
      Action action {};
      unsigned tap = 0;
      bool operator== (const Control&) const = default;
      constexpr unsigned id () const {
        return unsigned (action) * Waterworks::max_taps + tap;
      }
      static constexpr Control decode (unsigned id) {
        return { Action (id / Waterworks::max_taps),
                 id % Waterworks::max_taps };
      }
    };

    struct Target {
      Control control;
      position_t at;    // Aim a pointer here.
      position_t stand; // Walk here to reach the fixture.
      meters_t radius;
    };

    struct Input {
      // A point in the world for a low ballistic shot. Without a point
      // the jet follows the walker's facing and the supplied elevation.
      std::optional<position_t> aim;
      bool spray = false;
      radians_t pitch {};
    };

    using Wet = nxt::function_ref<void (position_t, cubic_meters_t)>;

    enum class Place : std::uint8_t { rack, hand, ground };

    // Hose nodes are relative to the tap. Integrating small movements in
    // this frame retains sub-millimetre slack even on the large game map.
    struct Node {
      displacement_t offset, previous;
    };

    // Taps have one independent stream each. The two remaining
    // streams follow the handheld nozzle and the basin's drain.
    inline constexpr unsigned nozzle_stream = Waterworks::max_taps;
    inline constexpr unsigned drain_stream = nozzle_stream + 1;

    struct Drop {
      position_t from;
      velocity_t velocity;
      cubic_meters_t volume;
      seconds_t age {};
      unsigned source = 0;
      std::uint32_t seed = 0;
    };

    struct Splash {
      position_t at;
      std::uint32_t serial;
      seconds_t age {};
      bool basin;
    };

    struct Patch {
      position_t at;
      meters_t radius;
      seconds_t age {};
      direction_t normal;
    };
  }

  // Session state, shared by walking in the game and walking the survey.
  // No pointers into either simulation. The vectors stay empty until use.
  struct Irrigation {
    // The crate overflows through the low hand holes.
    static constexpr auto capacity = .042f * u::m * u::m * u::m;

    bool lid_open = false;
    bool supply_open = false;
    std::array<bool, Waterworks::max_taps> tap_open {};
    bool drain_open = false;
    bool washed = false;
    cubic_meters_t water_in_tub {};
    proportion_t lid {}, valve {}, pressure {};
    std::array<proportion_t, Waterworks::max_taps> handles {};

    irrigation::Place hose = irrigation::Place::rack;
    std::optional<unsigned> fitting;
    SiteFrame grip, coil;
    direction_t aim = unit_direction (Vec3 (0, 0, 1));
    meters_t paid_out {};
    std::vector<irrigation::Node> nodes;

    std::optional<irrigation::Target> gesture;
    seconds_t elapsed {};
    bool spraying = false;
    std::array<seconds_t, irrigation::nozzle_stream + 1> emission {};
    std::vector<irrigation::Drop> drops;
    std::vector<irrigation::Splash> splashes;
    std::vector<irrigation::Patch> patches;
    std::uint32_t serial = 0;

    bool carrying () const {
      return hose == irrigation::Place::hand;
    }
    bool armed () const {
      return carrying () && fitting.has_value ();
    }
  };

  namespace irrigation {
    // The rack or a loose coil, the main and cover, a lever and
    // coupling per tap, and washing and draining at the sink.
    inline constexpr auto max_targets = 1 + 2 + 2 * Waterworks::max_taps + 2;
    using Targets = ActionList<Target, max_targets>;
    using Offers = ActionList<Control, max_targets + 1>; // plus set down

    // Primary action first. The same candidate set is used to validate
    // clicks and key presses, including the state of the container doors.
    Targets
    targets (const Irrigation&, const Waterworks&, bool rack_access = true);
    Offers offers (const Irrigation&,
                   const Waterworks&,
                   position_t feet,
                   plan_extent_t period = {},
                   bool rack_access = true);
    std::optional<Control> offer (const Irrigation&,
                                  const Waterworks&,
                                  position_t feet,
                                  plan_extent_t period = {},
                                  bool rack_access = true);
    bool perform (Irrigation&,
                  const Waterworks&,
                  Control,
                  position_t feet,
                  plan_extent_t period = {},
                  bool rack_access = true);
    void leave (Irrigation&);

    // Impose the hose's reach before moving. Then update the equipment
    // with the new feet position. Ground includes soil in raised beds.
    void tether (Walker&,
                 const Irrigation&,
                 const Waterworks&,
                 plan_extent_t period = {});
    void step (Irrigation&,
               const Waterworks&,
               position_t feet,
               direction_t facing,
               const Input&,
               seconds_t dt,
               WaterGround ground,
               Wet wet,
               plan_extent_t period = {},
               const mov::TrunkField* obstacles = nullptr);

    // Pose the skeleton in walker-local metres, passing the original
    // world WalkerPose. Apply to both the colour and the shadow figures.
    void pose (AvatarSkeleton&,
               const WalkerPose&,
               const Irrigation&,
               const Waterworks&,
               plan_extent_t period = {},
               scale_factor_t stature = 1.f * scale_factor[one]);
    void draw (render::DrawList&,
               const Irrigation&,
               const Waterworks&,
               position_t eye,
               plan_extent_t period = {},
               bool shadows = false);

    std::string_view label (Control,
                            std::optional<unsigned> sink = yard_service.sink);
    std::string hint (const Irrigation&, WaterService service = yard_service);
  }
}
