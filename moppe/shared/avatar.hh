#ifndef MOPPE_GAME_AVATAR_HH
#define MOPPE_GAME_AVATAR_HH

#include <moppe/gfx/math.hh>
#include <moppe/map/surface.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/shared/walker_pose.hh>

#include <array>
#include <optional>

namespace moppe::game {
  // When grasping a bar, the fingers and the back of the hand follow
  // its turning frame. Free hands follow the forearm.
  struct HandPose {
    direction_t fingers;
    direction_t knuckles;
  };

  // A short double blink among longer intervals. The renderer offsets
  // the clock per hiker, including drivers and passengers.
  blend_weight_t eye_blink (seconds_t time, blend_weight_t fatigue = {});

  // The same phase drives the gaze and the follow-through in a relaxed
  // hand. Torso deformation uses the actual excursion, including depth.
  // Standalone poses (e.g. the dressing mirror) have no live session.
  magnitude_t breathing_wave (const BodyPose& body, seconds_t time);

  // The bottle and pocket filter share an axis, from base to spout.
  struct CanteenFrame {
    position_t base;
    direction_t axis;
    direction_t front;
    std::optional<position_t> cartridge;
    bool flowing = false;

    static constexpr meters_t spout = .195f * u::m;
    static constexpr meters_t filter = .28f * u::m;
  };

  // The axis runs from the right hand to the bowl of a camp spoon.
  struct SpoonFrame {
    direction_t axis;
    static constexpr meters_t reach = .133f * u::m;
  };

  // The joints of the walking figure in world space, solved once per frame
  // from the walker's motion. Left and right index 0 and 1.
  struct AvatarSkeleton {
    // The body's frame: facing, its right hand, and up.
    direction_t forward = unit_direction (Vec3 (0, 0, 1));
    direction_t right = unit_direction (Vec3 (1, 0, 0));
    direction_t up = unit_direction (Vec3 (0, 1, 0));
    // The chest's frame, twisted and leaned relative to the hips.
    direction_t chest_forward = unit_direction (Vec3 (0, 0, 1));
    direction_t chest_up = unit_direction (Vec3 (0, 1, 0));
    // The head's gaze and its up.
    direction_t head_forward = unit_direction (Vec3 (0, 0, 1));
    direction_t head_up = unit_direction (Vec3 (0, 1, 0));

    // Secondary motion in the chest and head frames.
    meters_t pack_lift {};
    radians_t pack_roll {};
    radians_t strap_swing {};
    meters_t strap_pull {};
    blend_weight_t strap_hold {};
    radians_t scarf_pitch {}, scarf_sway {};
    meters_t eyes_aside {};
    blend_weight_t focus {};
    blend_weight_t eyes_closed {};
    // Part the lips and lower the jaw as food or the spout approaches.
    blend_weight_t mouth_open {};
    // Dynamics of the outer layers, in the skeleton's local frame.
    blend_weight_t wetness {};
    blend_weight_t surface_water {}; // short-lived drops on the outside
    displacement_t hair_trail {}, hem_sway {}, sleeve_sway[2] {};
    displacement_t pompom_sway {};
    // Zero for a closed grip, one for an open swimming stroke.
    blend_weight_t relax[2] {};
    // Voluntary index-finger point (left = 0, right = 1).
    blend_weight_t point[2] {};
    // Only set when the right hand was actually free to wave.
    blend_weight_t wave {};

    position_t pelvis {};
    position_t waist {};
    position_t chest {};
    position_t neck {};
    position_t head {};
    position_t hip[2] {};
    position_t knee[2] {};
    position_t ankle[2] {};
    position_t heel[2] {};
    position_t toe[2] {};
    position_t shoulder[2] {};
    position_t elbow[2] {};
    position_t wrist[2] {};
    std::optional<HandPose> hand[2];
    std::optional<CanteenFrame> canteen;
    std::optional<SpoonFrame> spoon;
    // A pack being lifted off the shoulders or standing on its roll.
    struct Pack {
      position_t centre {};
      direction_t forward;
      direction_t up;

      // Centre of the leather grab loop above the lid, measured
      // from the pack pivot in tools/figure/build.py.
      position_t handle () const {
        return centre +
               quantity_cast<isq::position_vector> (
                 along (up, .288f * u::m) + along (forward, .010f * u::m));
      }
    };
    std::optional<Pack> loose_pack;
    bool wearing_pack = true;
    bool skates = false;
    bool skis = false;
    struct Board {
      position_t deck;
      direction_t forward, up;
    };
    std::optional<Board> board;
    std::optional<direction_t> ski_pole[2];
    bool full_face_helmet = false;
    BodyPose body {};

    // The leather bows away from the shirt as the shoulder takes
    // the weight. The palm and the shoulder webbing share this motion.
    displacement_t strap_travel () const {
      return displacement (.25f * strap_pull, -strap_pull, strap_pull);
    }
  };

  // The distance from the boot sole to the rocker in the hiker mesh.
  inline constexpr meters_t ski_base = .042f * u::m;
  inline constexpr meters_t skate_runner = .077f * u::m;
  struct RunnerContact {
    position_t contact {};
    direction_t sole {}, instep {};
    bool down = false;
  };
  using RunnerContacts = std::array<RunnerContact, 2>;
  inline constexpr meters_t pole_reach = 1.16f * u::m;
  RunnerContacts ski_contacts (const WalkerPose& walker);
  RunnerContacts skate_blades (const WalkerPose& walker);

  // Inside the curled fingers, even when IK limits the arm's reach.
  position_t hand_grip (const AvatarSkeleton& k, int i);

  // Two foot-local poses. Leave both waves alone unless the palms can meet.
  bool high_five (AvatarSkeleton& a,
                  scale_factor_t size_a,
                  AvatarSkeleton& b,
                  scale_factor_t size_b,
                  displacement_t to_b);

  // Keep the grasp on the right strap when tailoring and breathing
  // shift its anchor relative to the rig's neutral chest.
  void fit_strap_grip (AvatarSkeleton& k, const displacement_t& offset);

  // Body measurements shared by the pose solver and the mesh.
  namespace avatar_size {
    inline constexpr meters_t thigh = 0.45f * u::m;
    inline constexpr meters_t shin = 0.43f * u::m;
    inline constexpr meters_t ankle_height = 0.08f * u::m;
    inline constexpr meters_t hip_width = 0.10f * u::m;
    inline constexpr meters_t upper_arm = 0.29f * u::m;
    inline constexpr meters_t forearm = 0.27f * u::m;
    inline constexpr meters_t shoulder_width = 0.22f * u::m;
  }

  // A body holding on to something -- a bike's bars and pegs, a glider's
  // control bar -- given as its trunk's frame and where its hands and feet
  // must go. Elbows and knees bend toward their poles; a target out of
  // reach is pulled in to what the limb can touch.
  struct HoldPose {
    // The way the belly faces, and head-ward along the spine before lean.
    direction_t facing = unit_direction (Vec3 (0, 0, 1));
    direction_t up = unit_direction (Vec3 (0, 1, 0));
    position_t pelvis {};
    // The trunk's tilt from `up` toward `facing`.
    radians_t lean = 0.0f * u::rad;
    // Where the head looks, and roughly which way is up for it (neither
    // need be of unit length).
    Vec3 gaze { 0, 0, 1 };
    Vec3 head_up { 0, 1, 0 };
    position_t wrist[2] {};
    std::optional<HandPose> hand[2];
    blend_weight_t relax[2] {};
    bool wearing_pack = true;

    // Locate the wrist from the centre of a handhold.
    void grasp (int i, position_t grip, HandPose pose);

    position_t ankle[2] {};
    // The ways the elbows and knees bend toward: leanings, of no
    // particular length.
    Vec3 elbow_pole[2];
    Vec3 knee_pole[2];
    // The feet's heel-to-toe and instep directions.
    direction_t sole = unit_direction (Vec3 (0, 0, 1));
    direction_t instep = unit_direction (Vec3 (0, 1, 0));
    radians_t foot_pitch[2] {};
    BodyPose body {};
  };

  // Centre the curled hands on a pair of grips and find the least
  // forward lean that keeps both elbows softly bent.
  void hold_handlebars (HoldPose& hold,
                        const position_t (&grip)[2],
                        radians_t min_lean = 0.0f * u::rad);

  // Follow a wheel with the thumbs inward. Near full lock let the rim
  // slip through the hands so the arms do not cross through one another.
  void hold_steering_wheel (HoldPose& hold,
                            position_t hub,
                            direction_t column,
                            meters_t radius,
                            radians_t turn);

  // The sole and the pedal cage turn together under the ball of the foot.
  radians_t pedal_pitch (radians_t crank, int side);
  void foot_on_pedal (HoldPose& hold, int i, position_t pedal, radians_t crank);

  AvatarSkeleton pose_holding (const HoldPose& hold);

  // Hand off a free walker's arm and clavicle motion to a held pose.
  void release_shoulders (AvatarSkeleton& held,
                          const AvatarSkeleton& free,
                          proportion_t remaining);

  // The shoulder the posed trunk would carry, for choosing a lean that
  // lets the hands reach.
  position_t held_shoulder (const HoldPose& hold, int side);

  // The animation can also run without terrain, using the single
  // support plane in a WalkerPose (e.g. a disembodied hand grip).
  struct Footing {
    const map::SurfaceGeometry* surface = nullptr;
    const mov::TrunkField* obstacles = nullptr;
    // The animation can be solved in a frame centred on the walker.
    // Probe the terrain in world space and bring the support back.
    position_t origin {};
    proportion_t snow {};
    // Depth of the swimmer's feet below still water, before localising.
    meters_t immersion {};
    scale_factor_t scale = 1.f * scale_factor[one];
  };

  // Procedural animation: idle breathing, a walk that becomes a run with
  // ground speed, a tucked jump, and knees that take a landing. Feet in
  // stance stay where they were planted, because the stride phase advances
  // by the ground the walker actually covered. `time` drives idle
  // gestures. A live walker brings the body's own respiratory clock.
  AvatarSkeleton pose_on_ground (const WalkerPose& walker,
                                 seconds_t time,
                                 bool carrying_basket,
                                 const mov::WalkingGround* terrain,
                                 position_t origin = {},
                                 const mov::TrunkField* obstacles = nullptr,
                                 meters_t immersion = {},
                                 scale_factor_t stature = 1.f *
                                                          scale_factor[one]);

  AvatarSkeleton pose_avatar (const WalkerPose& walker,
                              seconds_t time,
                              bool carrying_basket = false,
                              Footing footing = {});
}

#endif
