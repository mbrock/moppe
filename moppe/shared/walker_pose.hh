#pragma once

#include <moppe/shared/fishing_state.hh>
#include <moppe/shared/physiology.hh>
#include <moppe/shared/walker.hh>

namespace moppe::game {
  enum class Load : std::uint8_t { none, pail, log, stone, pot, companion };

  struct Carry {
    Load load = Load::none;
    std::uint64_t peer = 0;
    displacement_t centre {};
    std::uint64_t carried_by = 0;
  };

  // Handheld forestry fire hose nozzle carried on foot or on the pogo stick.
  struct HosePose {
    direction_t aim = unit_direction (Vec3 (0, 0, 1));
    bool spraying = false;
  };

  // Backcountry water canteen & pocket filter carried, pumped, or drunk from.
  struct CanteenPose {
    enum class Mode : std::uint8_t { carrying, filtering, drinking };
    Mode mode = Mode::carrying;
    bool filtered = false;
    proportion_t progress = 0.0f * proportion[one];
  };

  // Everything the avatar's procedural animation reads: where the feet
  // are and how the body is moving over the ground, not its controls.
  struct WalkerPose {
    position_t position {}; // the feet, eased over steps
    // The way the body faces.
    direction_t heading = unit_direction (Vec3 (0, 0, 1));
    // How far round to the right the look is from the body, and how fast
    // the body turns after it.
    radians_t look_aside = 0.0f * u::rad;
    radians_per_second_t turn_speed = 0.0f * u::rad / u::s;
    velocity_t velocity {};
    direction_t ground_normal = unit_direction (Vec3 (0, 1, 0));
    // How far through the gait cycle; the left foot strikes at zero and
    // the right at one half.
    proportion_t stride_phase = 0.0f * proportion[one];
    speed_t stride_speed = 0.0f * u::m / u::s;
    bool grounded = true;
    bool swimming = false;
    seconds_t airborne = 0.0f * u::s;
    // Up positive.
    speed_t vertical_speed = 0.0f * u::m / u::s;
    meters_t landing_dip = 0.0f * u::m;
    meters_t crouch_drop {};
    radians_t cloth_pitch {}, cloth_sway {};
    proportion_t adjusting_pack {};
    proportion_t tension {};
    // The last cap travels from its patch via the picking hand to the
    // basket. The inventory itself transfers on the button press.
    static constexpr seconds_t pick_time = .83f * u::s;
    seconds_t pick_age = pick_time;
    // From the walker's feet to the centre of the moving pan grip.
    displacement_t pan_grip {};
    proportion_t tending {}, bite {};
    Walker::Runners runners {};
    inclination_t look_pitch = 0.0f * inclination[u::rad];
    // Hauling: where the rope in the right hand is tied.
    std::optional<position_t> rope_end;
    // Fishing: the rod in the right hand and its line.
    std::optional<RodPose> rod;
    // Firefighting: the handheld fire hose nozzle braced in both hands.
    std::optional<HosePose> hose;
    // Hydration: backcountry canteen and portable water filter.
    std::optional<CanteenPose> canteen;
    // Holding and viewing the smartphone to chat with a friend.
    bool holding_phone = false;
    proportion_t sitting {};
    bool flashlight = false;
    // Voluntary gestures (right = 0, left = 1): 0 at rest, 1 extended.
    std::array<proportion_t, 2> point_hand {};
    std::array<bool, 2> waving {};
    std::array<std::optional<direction_t>, 2> point_dir {};
    // A two-handed lift drawn locally. Keep networked loads and the
    // mushroom basket independent of the reaching motion.
    struct Lift {
      displacement_t centre {};
      seconds_t age = pick_time;
      meters_t span {};
    };
    std::optional<Lift> lift;
    Carry carry;
    BodyPose body {};

    direction_t beam () const {
      const auto gaze = yawed (direction_value (heading), look_aside);
      const auto pitch = std::clamp (radians_t (look_pitch) - .17f * u::rad,
                                     -1.44f * u::rad,
                                     1.35f * u::rad);
      return unit_direction (gaze * libm::cos (pitch) +
                             Vec3 (0, libm::sin (pitch), 0));
    }
  };

  WalkerPose walker_pose (const Walker& walker,
                          inclination_t look_pitch = 0.0f *
                                                     inclination[u::rad]);
  WalkerPose local_walker (WalkerPose walker, position_t origin);
}
