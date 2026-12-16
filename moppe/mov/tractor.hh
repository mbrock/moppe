#ifndef MOPPE_MOV_TRACTOR_HH
#define MOPPE_MOV_TRACTOR_HH

#include <moppe/map/surface.hh>
#include <moppe/mov/rigid_bike.hh>
#include <moppe/mov/trunk_field.hh>

#include <array>
#include <memory>

namespace moppe::mov {
  // The tractor, a Box3D assemblage like the jeep: a heavy chassis of
  // box hulls on two big rear wheels and two small front ones, each a
  // sphere on a wheel joint whose short stiff spring stands in for the
  // tyre's give. The rear pair drive it, slowly and with a great deal of
  // pull, its engine governed to a walking pace in the lowest gear and
  // some thirty kilometres an hour at the most; the front pair steer it.
  // It stands in a private world holding a streamed patch of the height
  // field and the trunks near it; one left on its side or back is set on
  // its wheels again, and a parked one locks its wheels and, once still,
  // is not stepped at all.
  //
  // It tows a painted plank trailer (models/trailer.blend) everywhere it
  // goes: a box hull on one axle's two sprung wheels, its drawbar's eye
  // on a ball joint at the tractor's drawbar pin, free to swing some
  // sixty-five degrees either way and to roll well over against it. Its
  // wheels roll free, take the brakes when the tractor brakes, and lock
  // with the tractor's when it is parked.
  //
  // Its frame is the world's: x to the driver's left, y up, z forward;
  // the trailer's likewise, from the ground under its axle. Lengths are
  // metres, times seconds, and angles radians.
  class Tractor {
  public:
    // Front left, front right, rear left, rear right.
    static constexpr int wheel_count = 4;
    // The origin is on the centre line, midway between the axles and
    // level with the ground the tractor stands on; each wheel's centre is
    // its radius above that, this far to the side, and ahead of or
    // behind it. models/tractor.blend agrees.
    static constexpr meters_t rear_radius = 0.66f * u::m;
    static constexpr meters_t rear_track = 0.76f * u::m;
    static constexpr meters_t rear_axle = -0.80f * u::m;
    static constexpr meters_t front_radius = 0.37f * u::m;
    static constexpr meters_t front_track = 0.66f * u::m;
    static constexpr meters_t front_axle = 1.10f * u::m;
    // The one seat, on the centre line over the gearbox.
    static inline const displacement_t seat =
      displacement (Vec3 (0.0f, 1.16f, -1.0f));
    // The mouth of the exhaust stack, on the right.
    static inline const displacement_t exhaust_mouth =
      displacement (Vec3 (-0.17f, 2.06f, 0.92f));

    // The trailer's wheels, either side of its axle; the pin its eye
    // drops over, in the tractor's frame; and the eye, in the trailer's.
    // models/trailer.blend agrees.
    static constexpr int trailer_wheel_count = 2;
    static constexpr meters_t trailer_radius = 0.36f * u::m;
    static constexpr meters_t trailer_track = 0.62f * u::m;
    static inline const displacement_t hitch_pin =
      displacement (Vec3 (0.0f, 0.47f, -1.42f));
    static inline const displacement_t trailer_eye =
      displacement (Vec3 (0.0f, 0.47f, 2.30f));

    static meters_t wheel_radius (int wheel) {
      return wheel < 2 ? front_radius : rear_radius;
    }

    struct State {
      RigidBodyState chassis;
      std::array<RigidBodyState, wheel_count> wheels;
      int ground_column = 0, ground_row = 0;
      std::array<bool, wheel_count> touching {};
      std::array<newtons_t, wheel_count> load {};
      // How far each pair of wheels has rolled round, for drawing them.
      radians_t front_spin {};
      radians_t rear_spin {};
      // The trailer, left wheel then right.
      RigidBodyState trailer;
      std::array<RigidBodyState, trailer_wheel_count> trailer_wheels;
      radians_t trailer_spin {};
      control_signal_t drive {};
      control_signal_t turn {};
      bool brake = false;
      bool parked = true;
      // How long it has stood still, and lain on its side or back.
      seconds_t still {};
      seconds_t overturned {};
      bool asleep = false;
    };

    explicit Tractor (const map::SurfaceGeometry& surface);
    ~Tractor ();
    Tractor (const Tractor&) = delete;
    Tractor& operator= (const Tractor&) = delete;

    State state () const;
    // Rebuilds the assemblage from a snapshot, in one canonical order.
    void restore (const State& state);

    // Stands the tractor on the ground at `at`, facing along `heading`.
    void place (position_t at, direction_t heading);
    // Moves it rigidly in the plane without disturbing its motion or sleep.
    void shift (plan_displacement_t delta);
    // The obstacles its chassis meets; rebuilt into its world when the
    // field changes.
    void set_trunks (const TrunkField* trunks);
    b3WorldId collision_world () const;

    // Forward (positive) or back, -1..1; right (positive) or left.
    void set_drive (control_signal_t drive);
    void set_turn (control_signal_t turn);
    void set_brake (bool brake);
    void set_parked (bool parked);

    void update (seconds_t dt, meters_t water_level);

    position_t position () const;
    direction_t forward () const;
    direction_t up () const;
    direction_t left () const;
    velocity_t velocity () const;
    bool grounded () const;
    bool asleep () const;
    // Its whole weight with the trailer's, and the trailer's alone,
    // kilograms.
    kilograms_t mass () const;
    kilograms_t trailer_mass () const;
    // A blow at `at` in the world, newton-seconds: another machine
    // bumping into it, or someone hauling on it. It lands on the trailer
    // when `at` is nearer the trailer's middle than the tractor's. It
    // wakes one asleep.
    void push (position_t at, const impulse_t& impulse);
    // How hard the engine is asked to work, 0..1: the throttle, or a
    // little at idle while someone sits at the wheel.
    control_signal_t throttle () const;
    // A point given in the tractor's frame, in the world.
    position_t point (const displacement_t& local) const;
    position_t driver_seat () const {
      return point (seat);
    }
    position_t exhaust () const {
      return point (exhaust_mouth);
    }

    // How far a wheel hangs below where it stands; negative when its
    // spring is pressed further.
    meters_t wheel_drop (int wheel) const;
    // The front wheels' turn, positive to the right.
    radians_t steer () const;
    radians_t front_spin () const;
    radians_t rear_spin () const;

    // The trailer: its origin (on the ground under its axle) and frame,
    // a point given in its frame, how far each wheel (left, right) hangs
    // below where it stands, and how far round they have rolled.
    position_t trailer_position () const;
    direction_t trailer_forward () const;
    direction_t trailer_up () const;
    position_t trailer_point (const displacement_t& local) const;
    meters_t trailer_wheel_drop (int wheel) const;
    radians_t trailer_spin () const;

  private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
  };
}

#endif
