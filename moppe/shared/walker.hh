#ifndef MOPPE_GAME_WALKER_HH
#define MOPPE_GAME_WALKER_HH

#include <moppe/map/surface.hh>
#include <moppe/mov/character.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/shared/game_clock.hh>
#include <moppe/shared/world.hh>
#include <moppe/terrain/sea_waves.hh>
#include <moppe/terrain/water_view.hh>
#include <moppe/terrain/watercourse.hh>

#include <algorithm>
#include <cmath>
#include <memory>

namespace moppe {
  namespace game {
    // The animation and phase counter need the same ground distance
    // per pair of steps, including shorter side and backward steps.
    struct GaitTiming {
      direction_t travel;
      meters_t distance;
      per_second_t rate;
      // The signed and unsigned shares of a climbing gait.
      magnitude_t incline;
      blend_weight_t hill;
    };

    GaitTiming gait_timing (speed_t speed,
                            radians_per_second_t turn,
                            const direction_t& facing,
                            const velocity_t& velocity,
                            const direction_t& ground_normal);

    // `v` turned about the vertical by `angle`, positive toward its right
    // (cross (up, v)).
    inline Vec3 yawed (const Vec3& v, radians_t angle) {
      const Vec3 side (v[2], 0.0f, -v[0]);
      return Vec3 (v[0], 0.0f, v[2]) * std::cos (radians_value (angle)) +
             side * std::sin (radians_value (angle)) + Vec3 (0.0f, v[1], 0.0f);
    }

    // The level angle from `from` round to `to`, positive to the right.
    inline radians_t yaw_between (const direction_t& from,
                                  const direction_t& to) {
      const Vec3& a = direction_value (from);
      const Vec3& b = direction_value (to);
      return std::atan2 (a[2] * b[0] - a[0] * b[2], a[0] * b[0] + a[2] * b[2]) *
             u::rad;
    }

    // The surface of the still water standing or running at a place: a
    // river's or a lake's where the painted sheet stands over the ground
    // there, otherwise the sea's. Without a sheet, the sea's. Where things
    // are placed by the water rather than float on it.
    meters_t still_water_at (const WorldParams& world,
                             const map::SurfaceGeometry& surface,
                             terrain::WaterView water,
                             const position_t& at);

    // The waves at a place at `time` (the game's total time), as the water
    // program draws them: the sea's, a lake's barely, a river's none.
    terrain::SeaWaves water_waves_at (const map::SurfaceGeometry& surface,
                                      terrain::WaterView water,
                                      const position_t& at,
                                      play_time_t time);

    // The water's surface at a place at `time`: the still water with its
    // waves on it, which is what floats, wades, and splashes.
    meters_t water_surface_at (const WorldParams& world,
                               const map::SurfaceGeometry& surface,
                               terrain::WaterView water,
                               const position_t& at,
                               play_time_t time);

    // How fast a body wades through water `depth` deep, at most:
    // unhindered at the ankles, a walk at the shins, two metres a second at
    // the knees, and hardly more than a shuffle at the chest.
    speed_t wading_speed (meters_t depth);

    // A hand slips under a strap, hoists the pack, then lets go.
    proportion_t pack_adjustment (seconds_t idle);

    control_signal_t skate_edge (speed_t speed, radians_per_second_t turn);

    // On foot: the rider parked the bike and walks. The body is a
    // mov::Character capsule; the walker turns controls into its intent,
    // keeps the facing, and counts out the stride the avatar animates.
    class Walker {
    public:
      static constexpr speed_t walk_speed = 2.45f * u::m / u::s;
      static constexpr speed_t run_speed = 5.7f * u::m / u::s;
      static constexpr speed_t wade_speed = 1.55f * u::m / u::s; // knee deep
      static constexpr meters_t eye_height = 1.62f * u::m;

      enum class Swim { none, surface, submerged };
      struct Swing {
        radians_t angle {};
        radians_per_second_t rate {};
      };
      struct Runners {
        enum Kind { boots, skates, skis, board };
        Kind kind = boots;
        proportion_t push {};
        proportion_t brake {};
        bool stop_left = false;

        proportion_t tuck {};
        // Brief gaps in the snow slow the skis but need no gear change.
        seconds_t bare {};
        control_signal_t edge {};

        bool equipped () const {
          return kind != boots;
        }
        bool skiing () const {
          return kind == skis;
        }
        bool skating () const {
          return kind == skates;
        }
        bool boarding () const {
          return kind == board;
        }
        int stop_side () const {
          return stop_left ? -1 : 1;
        }
      };
      struct State {
        mov::Character::State body {};
        direction_t heading = unit_direction (Vec3 (0, 0, 1));
        control_signal_t turn {};
        control_signal_t walk {};
        control_signal_t strafe {};
        bool run {};
        bool jump_request {};
        // Fraction of the current gait cycle; the left foot strikes at
        // zero and the right at one half.
        proportion_t stride_phase {};
        // Smoothed ground speed for stride length and pose.
        speed_t stride_speed {};
        // The way the body faces, which comes round after `heading`, how
        // fast it is turning (smoothed, positive to the right),
        // whether it is stepping round on the spot, and how far it has
        // still to come round, counted the way the look went.
        direction_t facing = unit_direction (Vec3 (0, 0, 1));
        radians_per_second_t turn_speed {};
        bool turning {};
        radians_t lag {};
        // The animated look follows rapid mouse flicks at neck speed.
        // Steering and the camera still read the live heading.
        radians_t glance {};
        Swim swim = Swim::none;
        Swing cloth_pitch {}, cloth_sway {};
        seconds_t idle {};
        proportion_t adjusting_pack {};
        // Fast recruitment and slow release of postural effort.
        proportion_t tension {};
        Runners runners {};
        bool crouching = false;
      };

      Walker ();
      ~Walker ();
      Walker (Walker&&) noexcept;
      Walker& operator= (Walker&&) noexcept;

      State state () const;
      void restore (const State& state);

      void set_scale (scale_factor_t size) {
        m_body.set_scale (size);
        m_size = size;
      }
      scale_factor_t scale () const {
        return m_size;
      }
      void spawn (position_t pos, const direction_t& heading);
      // Let go of something moving: the body keeps that motion until its
      // feet have braked it.
      void
      spawn (position_t pos, const direction_t& heading, velocity_t velocity);

      // Carry a rider's brace through the first step off the bike.
      // The usual on-foot response releases it as the body settles.
      void inherit_brace (proportion_t effort) {
        m_tension = effort;
      }

      bool on_runners () const {
        return m_runners.equipped ();
      }
      bool skating () const {
        return m_runners.skating ();
      }
      bool skiing () const {
        return m_runners.skiing ();
      }
      bool boarding () const {
        return m_runners.boarding ();
      }
      bool put_on_board ();
      bool can_ski (const mov::WalkingGround& ground, proportion_t snow) const;
      bool put_on_skis (const mov::WalkingGround& ground, proportion_t snow);
      bool can_skate (const mov::WalkingGround& ground) const;
      bool put_on_skates (const mov::WalkingGround& ground);
      void stow_runners () {
        m_runners = {};
      }

      void set_turn (control_signal_t t) {
        m_turn = t;
      }
      void set_walk (control_signal_t w) {
        m_walk = w;
      }
      void set_strafe (control_signal_t s) {
        m_strafe = s;
      }
      void set_run (bool run, bool crouching = false) {
        m_run = run;
        m_crouching = crouching;
      }
      // Holding a rope tied at `anchor`: through the next update the
      // walker cannot walk out further than `longest` from it, measured
      // level, nor in nearer than `shortest`, and is drawn back if they
      // are.
      void
      tether (const position_t& anchor, meters_t shortest, meters_t longest) {
        m_tether = anchor;
        m_tether_shortest = shortest;
        m_tether_longest = longest;
        m_tethered = true;
      }
      // Mouse look turns the walker's heading, where it looks and goes,
      // directly; positive is to the right. The body follows at its own
      // pace (`facing`).
      void turn_by (radians_t angle);
      // A press, remembered briefly so a jump asked for just before the
      // feet land still happens.
      void jump () {
        m_jump_request = true;
      }

      // Water slows the body by its depth at the feet and its current
      // carries the body along; a body standing on a stone above it is dry.
      void update (seconds_t dt,
                   const map::SurfaceGeometry& surface,
                   const WorldParams& world,
                   const mov::MoverScene* obstacles = nullptr,
                   terrain::WaterView water = nullptr,
                   play_time_t time = {},
                   control_signal_t swim_lift = {},
                   scale_factor_t gravity_scale = 1.0f * scale_factor[one],
                   proportion_t snow = {});

      // Step on an already sampled world, including a flat water plane
      // when no water sheet is available.
      void advance (seconds_t dt,
                    const mov::WalkingGround& ground,
                    meters_t depth,
                    const mov::MoverScene* obstacles = nullptr,
                    terrain::WaterView water = nullptr,
                    control_signal_t swim_lift = {},
                    scale_factor_t gravity_scale = 1.0f * scale_factor[one],
                    proportion_t snow = {});

      position_t position () const {
        return m_body.position ();
      }
      position_t physical_position () const {
        return m_body.state ().position;
      }
      velocity_t velocity () const {
        return m_body.velocity ();
      }
      // Where the walker looks and walks: the camera's way.
      direction_t heading () const {
        return m_heading;
      }
      // Where the body faces. Under way it comes round after the heading
      // at a pace a body can turn at; standing, the head and chest look
      // round first, and only a look further aside than they can twist
      // steps the feet round on the spot.
      direction_t facing () const {
        return m_facing;
      }
      radians_per_second_t turn_speed () const {
        return m_turn_speed;
      }
      bool grounded () const {
        return !swimming () && m_body.grounded ();
      }
      bool swimming () const {
        return m_swim != Swim::none;
      }
      // Swimming under the surface rather than on it.
      bool submerged () const {
        return m_swim == Swim::submerged;
      }
      proportion_t stride_phase () const {
        return m_phase;
      }

      // How far the body sinks into its knees after a landing.
      meters_t landing_dip () const;
      // The first-person eye: head height, eased over steps, dipped by
      // landings, and bobbing gently with each footfall.
      position_t eye_position () const;

    private:
      void equip_runners (Runners::Kind kind);
      velocity_t skate_velocity (seconds_t dt);
      velocity_t ski_velocity (seconds_t dt, proportion_t snow);
      void swing_cloth (seconds_t dt,
                        const velocity_t& delta,
                        radians_per_second_t turn_change);

      struct Locomotion;
      std::unique_ptr<Locomotion> m_locomotion;
      scale_factor_t m_size = 1.f * scale_factor[one];
      mov::Character m_body;
      direction_t m_heading;
      control_signal_t m_turn, m_walk, m_strafe;
      bool m_run;
      bool m_crouching = false;
      bool m_jump_request;
      proportion_t m_phase;
      speed_t m_stride_speed;
      direction_t m_facing;
      radians_per_second_t m_turn_speed {};
      bool m_turning = false;
      radians_t m_lag {};
      radians_t m_glance {};
      Swim m_swim = Swim::none;
      Swing m_cloth_pitch {}, m_cloth_sway {};
      seconds_t m_idle {};
      proportion_t m_adjusting_pack {};
      proportion_t m_tension {};
      Runners m_runners {};
      position_t m_tether;
      meters_t m_tether_shortest {};
      meters_t m_tether_longest {};
      bool m_tethered = false;
    };
  }
}

#endif
