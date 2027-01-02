#include <moppe/game/companion.hh>

#include <moppe/game/bus.hh>
#include <moppe/game/game_session.hh>
#include <moppe/mov/boat.hh>
#include <moppe/mov/car.hh>
#include <moppe/terrain/local_evolution.hh>
#include <moppe/terrain/world_recipe.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <utility>

namespace moppe::game {
  namespace {
    // Farther than this between two snapshots was not travelled: a
    // restart, or a new world's spawn.
    constexpr meters_t leap_metres = 40.0f * si::metre;
    // Past the newest snapshot the last known motion is carried on,
    // dying away, over about this much time's worth of travel.
    constexpr duration_t carry_seconds = 0.2 * si::second;
    // The playback clock is drawn toward where it should be at this
    // rate a second, learns a sender whose clock runs fast or slow at
    // this one (its rate moving by this much a second for every second
    // it is out), and beyond this far out simply jumps.
    constexpr quantity<one / si::second, double> chase_gain = 2.0 / si::second;
    constexpr quantity<one / pow<2> (si::second), double> rate_gain =
      0.5 / pow<2> (si::second);
    constexpr duration_t resync_seconds = 0.5 * si::second;
    using ease_t = quantity<blend_weight[one], double>;
    constexpr ease_t offset_ease = 0.1 * blend_weight[one];
    constexpr ease_t gap_ease = 0.01 * blend_weight[one];
    constexpr duration_t usual_gap = 0.05 * si::second;
    constexpr duration_t longest_gap = 0.3 * si::second;
    // What late word shows was drawn wrong is put right over this long,
    // unless it is farther than a slide would cover.
    constexpr duration_t slip_seconds = 0.15 * si::second;
    constexpr meters_t slip_metres = 3.0f * si::metre;
    constexpr std::size_t track_length = 32;

    // Partway from `a` to `b`: a number, a vector, or a quantity.
    template <class Value>
    Value mix (const Value& a, const Value& b, blend_weight_t t) {
      return a + (b - a) * t.numerical_value_in (one);
    }

    direction_t mix_direction (const direction_t& a,
                               const direction_t& b,
                               blend_weight_t t) {
      if (!std::isfinite (t.numerical_value_in (one)))
        return b;
      const blend_weight_t clamped =
        std::clamp (t, 0.0f * blend_weight[one], 1.0f * blend_weight[one]);
      const displacement_t between =
        displacement (mix (direction_value (a), direction_value (b), clamped));
      return between.magnitude () > 1e-3f * u::m ? direction_of (between) : b;
    }

    velocity_t
    mix (const velocity_t& a, const velocity_t& b, blend_weight_t t) {
      return velocity (mix (velocity_value (a), velocity_value (b), t));
    }

    position_t
    mix_position (const position_t& a, const position_t& b, blend_weight_t t) {
      return a + quantity_cast<isq::position_vector> (
                   quantity_cast<isq::displacement> (b - a) *
                   t.numerical_value_in (one));
    }

    // Between two fractions of a cycle, the short way round.
    proportion_t mix_phase (proportion_t a, proportion_t b, blend_weight_t t) {
      const proportion_t step =
        b - a - std::round ((b - a).numerical_value_in (one)) * proportion[one];
      const proportion_t phase = a + step * t.numerical_value_in (one);
      return phase -
             std::floor (phase.numerical_value_in (one)) * proportion[one];
    }

    // Between two angles, the short way round.
    radians_t mix_angle (radians_t a, radians_t b, blend_weight_t t) {
      return a + std::remainder (radians_value (b - a), PI2) * u::rad *
                   t.numerical_value_in (one);
    }

    bool leapt (const position_t& a, const position_t& b) {
      const displacement_t apart = quantity_cast<isq::displacement> (b - a);
      return !(apart.magnitude () <= leap_metres);
    }

    // The curve from `p1` (at zero) to `p2` (at one) that leaves with
    // velocity `m1` and arrives with `m2`.
    position_t curve (const position_t& p1,
                      const position_t& p2,
                      const displacement_t& m1,
                      const displacement_t& m2,
                      blend_weight_t along) {
      const scale_factor_t s =
        along.numerical_value_in (one) * scale_factor[one];
      const float sv = s.numerical_value_in (one);
      const float s2 = sv * sv;
      const float s3 = s2 * sv;
      const displacement_t span = quantity_cast<isq::displacement> (p2 - p1);
      return p1 + quantity_cast<isq::position_vector> (
                    span * (3.0f * s2 - 2.0f * s3) +
                    m1 * (s3 - 2.0f * s2 + sv) + m2 * (s3 - s2));
    }

    struct Moments {
      const CompanionSnapshot* before;
      const CompanionSnapshot& a;
      const CompanionSnapshot& b;
      const CompanionSnapshot* after;
      blend_weight_t t;
      blend_weight_t within;
    };

    position_t travel (const Moments& w,
                       const position_t* p0,
                       const position_t& p1,
                       const position_t& p2,
                       const position_t* p3) {
      const blend_weight_t t = w.t;
      const duration_t span = w.b.sent - w.a.sent;
      if (t <= 0.0f * blend_weight[one] || t >= 1.0f * blend_weight[one] ||
          !(span > 0.0 * si::second))
        return mix_position (p1, p2, t);
      displacement_t m1 = quantity_cast<isq::displacement> (p2 - p1);
      displacement_t m2 = m1;
      if (p0 && w.before->sent < w.a.sent && !leapt (*p0, p1))
        m1 = quantity_cast<isq::displacement> (p2 - *p0) *
             static_cast<float> (
               (span / (w.b.sent - w.before->sent)).numerical_value_in (one));
      if (p3 && w.after->sent > w.b.sent && !leapt (p2, *p3))
        m2 = quantity_cast<isq::displacement> (*p3 - p1) *
             static_cast<float> (
               (span / (w.after->sent - w.a.sent)).numerical_value_in (one));
      return curve (p1, p2, m1, m2, t);
    }

    template <class Pose>
    struct Around {
      const Pose* p0;
      const Pose& p1;
      const Pose& p2;
      const Pose* p3;

      position_t travel (const Moments& w, position_t Pose::* place) const {
        return game::travel (w,
                             p0 ? &(p0->*place) : nullptr,
                             p1.*place,
                             p2.*place,
                             p3 ? &(p3->*place) : nullptr);
      }
    };

    void mix (Machine machine,
              VehiclePose& out,
              const Around<VehiclePose>& by,
              const Moments& w) {
      const VehiclePose& from = by.p1;
      const VehiclePose& to = by.p2;
      out.position = by.travel (w, &VehiclePose::position);
      out.render_orientation =
        mix_direction (from.render_orientation, to.render_orientation, w.t);
      out.render_normal =
        mix_direction (from.render_normal, to.render_normal, w.t);
      out.rear_wheel_drop =
        mix (from.rear_wheel_drop, to.rear_wheel_drop, w.within);
      out.front_wheel_drop =
        mix (from.front_wheel_drop, to.front_wheel_drop, w.within);
      out.fork = mix (from.fork, to.fork, w.within);
      if (machine_kind (machine).pedalled) {
        out.wheel_spin = mix_angle (from.wheel_spin, to.wheel_spin, w.t);
        out.crank = mix_angle (from.crank, to.crank, w.t);
        return;
      }
      out.lean = mix (from.lean, to.lean, w.within);
      out.wheel_spin = mix (from.wheel_spin, to.wheel_spin, w.t);
      out.rider_lean = mix (from.rider_lean, to.rider_lean, w.within);
    }

    void
    mix (Machine, CarPose& out, const Around<CarPose>& by, const Moments& w) {
      const CarPose& from = by.p1;
      const CarPose& to = by.p2;
      out.position = by.travel (w, &CarPose::position);
      out.forward = mix_direction (from.forward, to.forward, w.t);
      out.up = mix_direction (from.up, to.up, w.t);
      for (std::size_t i = 0; i < out.wheel_drop.size (); ++i)
        out.wheel_drop[i] =
          mix (from.wheel_drop[i], to.wheel_drop[i], w.within);
      out.steer = mix (from.steer, to.steer, w.within);
      out.wheel_spin = mix_angle (from.wheel_spin, to.wheel_spin, w.t);
      out.velocity = mix (from.velocity, to.velocity, w.within);
    }

    void mix (Machine,
              HelicopterPose& out,
              const Around<HelicopterPose>& by,
              const Moments& w) {
      const HelicopterPose& from = by.p1;
      const HelicopterPose& to = by.p2;
      out.position = by.travel (w, &HelicopterPose::position);
      out.forward = mix_direction (from.forward, to.forward, w.t);
      out.up = mix_direction (from.up, to.up, w.t);
      out.rotor = mix_angle (from.rotor, to.rotor, w.t);
      out.tail = mix_angle (from.tail, to.tail, w.t);
    }

    void mix (Machine,
              TractorPose& out,
              const Around<TractorPose>& by,
              const Moments& w) {
      const TractorPose& from = by.p1;
      const TractorPose& to = by.p2;
      out.position = by.travel (w, &TractorPose::position);
      out.forward = mix_direction (from.forward, to.forward, w.t);
      out.up = mix_direction (from.up, to.up, w.t);
      for (std::size_t i = 0; i < out.wheel_drop.size (); ++i)
        out.wheel_drop[i] =
          mix (from.wheel_drop[i], to.wheel_drop[i], w.within);
      out.steer = mix (from.steer, to.steer, w.within);
      out.front_spin = mix_angle (from.front_spin, to.front_spin, w.t);
      out.rear_spin = mix_angle (from.rear_spin, to.rear_spin, w.t);
      if (!leapt (from.trailer_position, to.trailer_position)) {
        out.trailer_position = by.travel (w, &TractorPose::trailer_position);
        out.trailer_forward =
          mix_direction (from.trailer_forward, to.trailer_forward, w.t);
        out.trailer_up = mix_direction (from.trailer_up, to.trailer_up, w.t);
        for (std::size_t i = 0; i < out.trailer_wheel_drop.size (); ++i)
          out.trailer_wheel_drop[i] = mix (
            from.trailer_wheel_drop[i], to.trailer_wheel_drop[i], w.within);
        out.trailer_spin = mix_angle (from.trailer_spin, to.trailer_spin, w.t);
      }
    }

    void
    mix (Machine, BoatPose& out, const Around<BoatPose>& by, const Moments& w) {
      const BoatPose& from = by.p1;
      const BoatPose& to = by.p2;
      out.position = by.travel (w, &BoatPose::position);
      out.forward = mix_direction (from.forward, to.forward, w.t);
      out.up = mix_direction (from.up, to.up, w.t);
      out.swing = mix (from.swing, to.swing, w.within);
      out.tilt = mix (from.tilt, to.tilt, w.within);
      out.propeller = mix_angle (from.propeller, to.propeller, w.t);
      out.rpm = mix (from.rpm, to.rpm, w.within);
      out.velocity = mix (from.velocity, to.velocity, w.within);
    }

    void mix (Machine,
              JetSkiPose& out,
              const Around<JetSkiPose>& by,
              const Moments& w) {
      const JetSkiPose& from = by.p1;
      const JetSkiPose& to = by.p2;
      out.position = by.travel (w, &JetSkiPose::position);
      out.forward = mix_direction (from.forward, to.forward, w.t);
      out.up = mix_direction (from.up, to.up, w.t);
      out.steer = mix (from.steer, to.steer, w.within);
      out.lean = mix (from.lean, to.lean, w.within);
      out.rpm = mix (from.rpm, to.rpm, w.within);
      out.velocity = mix (from.velocity, to.velocity, w.within);
    }

    void mix_rod (RodPose& out,
                  const RodPose& a,
                  const RodPose& b,
                  blend_weight_t within) {
      out.raise = mix (a.raise, b.raise, within);
      out.bend = mix (a.bend, b.bend, within);
      if (!leapt (a.water, b.water))
        out.water = position (
          mix (position_value (a.water), position_value (b.water), within));
      out.out = mix (a.out, b.out, within);
      out.arc = mix (a.arc, b.arc, within);
      out.tight = mix (a.tight, b.tight, within);
      if (a.fish_on && b.fish_on)
        out.wriggle = mix (a.wriggle, b.wriggle, within);
    }
  }

  std::uint32_t companion_pick_window_start (std::size_t picked,
                                             std::uint32_t sequence) {
    if (picked <= companion_pick_window)
      return 0;
    const std::size_t latest = picked - companion_pick_window;
    if (sequence % 2 == 0)
      return static_cast<std::uint32_t> (latest);
    const std::size_t stride = companion_pick_window / 2;
    const std::size_t stops = latest / stride + 1;
    return static_cast<std::uint32_t> (
      std::min (latest, ((sequence / 2) % stops) * stride));
  }

  std::uint32_t companion_felled_window_start (std::size_t felled,
                                               std::uint32_t sequence) {
    if (felled <= companion_felled_window)
      return 0;
    const std::size_t latest = felled - companion_felled_window;
    if (sequence % 2 == 0)
      return static_cast<std::uint32_t> (latest);
    const std::size_t stride =
      std::max<std::size_t> (1, companion_felled_window / 2);
    const std::size_t stops = latest / stride + 1;
    return static_cast<std::uint32_t> (
      std::min (latest, ((sequence / 2) % stops) * stride));
  }

  std::uint32_t world_tag (std::string_view identity) {
    std::uint32_t tag = 2166136261U;
    for (const char c : identity) {
      tag ^= static_cast<std::uint8_t> (c);
      tag *= 16777619U;
    }
    return tag;
  }

  namespace {
    std::string_view summary_profile_name (std::uint8_t encoded) noexcept {
      if (encoded == 0)
        return "unknown";
      switch (static_cast<terrain::TerrainGenerationProfile> (encoded - 1)) {
      case terrain::TerrainGenerationProfile::Smoke:
      case terrain::TerrainGenerationProfile::Fast:
      case terrain::TerrainGenerationProfile::Play:
      case terrain::TerrainGenerationProfile::Research:
        return terrain::profile_id (
          static_cast<terrain::TerrainGenerationProfile> (encoded - 1));
      }
      return "unknown";
    }

    const char* summary_backend_name (std::uint8_t encoded) noexcept {
      if (encoded == 0)
        return "unknown";
      switch (static_cast<terrain::EvolutionBackend> (encoded - 1)) {
      case terrain::EvolutionBackend::Cpu:
        return "cpu";
      case terrain::EvolutionBackend::Gpu:
        return "gpu";
      case terrain::EvolutionBackend::GpuMultigrid:
        return "gpu-multigrid";
      }
      return "unknown";
    }

    bool summary_backend_is_gpu (std::uint8_t encoded) noexcept {
      return encoded ==
               static_cast<std::uint8_t> (terrain::EvolutionBackend::Gpu) + 1 ||
             encoded == static_cast<std::uint8_t> (
                          terrain::EvolutionBackend::GpuMultigrid) +
                          1;
    }
  }

  std::string describe_world_mismatch (const WorldSummary& ours,
                                       const WorldSummary& theirs) {
    const std::uint8_t wire_version = companion_wire_version ();
    if (theirs.protocol_version != 0 &&
        theirs.protocol_version != wire_version) {
      std::ostringstream out;
      out << "Someone is running a different Moppe build (protocol v"
          << static_cast<unsigned> (theirs.protocol_version) << ", yours is v"
          << static_cast<unsigned> (wire_version) << ")";
      return out.str ();
    }
    if (theirs.seed == 0 && theirs.resolution == 0)
      return "Someone is playing in another world";
    std::ostringstream out;
    if (theirs.seed != ours.seed) {
      out << "Someone is playing seed " << theirs.seed << " (you are on seed "
          << ours.seed << ")";
      return out.str ();
    }
    if (theirs.profile != 0 && ours.profile != 0 &&
        theirs.profile != ours.profile) {
      out << "Someone is on the " << summary_profile_name (theirs.profile)
          << " profile (yours is " << summary_profile_name (ours.profile)
          << ")";
      return out.str ();
    }
    if (theirs.resolution != ours.resolution) {
      out << "Someone is on a " << theirs.resolution
          << "-sample world (yours is " << ours.resolution << ")";
      return out.str ();
    }
    if (theirs.extent_hm != ours.extent_hm) {
      out << "Someone is on a " << (theirs.extent_hm / 10) << "."
          << (theirs.extent_hm % 10) << " km world (yours is "
          << (ours.extent_hm / 10) << "." << (ours.extent_hm % 10) << " km)";
      return out.str ();
    }
    if ((theirs.land_version != 0 && ours.land_version != 0 &&
         theirs.land_version != ours.land_version) ||
        (theirs.cache_version != 0 && ours.cache_version != 0 &&
         theirs.cache_version != ours.cache_version)) {
      out << "Someone is on a different terrain version (land v"
          << theirs.land_version << "/cache v" << theirs.cache_version
          << ", yours is v" << ours.land_version << "/v" << ours.cache_version
          << ")";
      return out.str ();
    }
    if (theirs.backend != 0 && ours.backend != 0 &&
        theirs.backend != ours.backend) {
      if (summary_backend_is_gpu (ours.backend) &&
          !summary_backend_is_gpu (theirs.backend)) {
        out << "Someone has canonical " << summary_backend_name (theirs.backend)
            << " terrain for seed " << ours.seed << " (yours used "
            << summary_backend_name (ours.backend)
            << "; run tools/fetch-land or MOPPE_OROGENY=cpu)";
      } else if (!summary_backend_is_gpu (ours.backend) &&
                 summary_backend_is_gpu (theirs.backend)) {
        out << "Someone used local " << summary_backend_name (theirs.backend)
            << " terrain for seed " << ours.seed << " (yours is "
            << summary_backend_name (ours.backend)
            << "; they need tools/fetch-land or MOPPE_OROGENY=cpu)";
      } else {
        out << "Someone used " << summary_backend_name (theirs.backend)
            << " terrain for seed " << ours.seed << " (yours used "
            << summary_backend_name (ours.backend)
            << "; run tools/fetch-land or MOPPE_OROGENY=cpu)";
      }
      return out.str ();
    }
    if (summary_backend_is_gpu (ours.backend) &&
        summary_backend_is_gpu (theirs.backend)) {
      out << "Both sides used local " << summary_backend_name (ours.backend)
          << " terrain for seed " << ours.seed << ", but their builds differ"
          << " (tag 0x" << std::hex << std::setw (8) << std::setfill ('0')
          << theirs.tag << " vs yours 0x" << std::setw (8) << ours.tag
          << std::dec << "; run tools/fetch-land or MOPPE_OROGENY=cpu)";
      return out.str ();
    }
    out << "Someone has a different terrain build for seed " << ours.seed
        << " (tag 0x" << std::hex << std::setw (8) << std::setfill ('0')
        << theirs.tag << " vs yours 0x" << std::setw (8) << ours.tag << std::dec
        << "; use a shared baked land or MOPPE_OROGENY=cpu)";
    return out.str ();
  }

  void merge_fleet_poses (FleetPoses& target,
                          const FleetPoses& incoming,
                          std::uint32_t mask) {
    for_each_machine_across (
      [mask] (Machine m, auto& dst, const auto& src) {
        if (mask & (1u << static_cast<unsigned> (m)))
          dst = src;
      },
      target,
      incoming);
  }

  void merge_fleet_equip (FleetEquip& target,
                          const FleetEquip& incoming,
                          std::uint32_t mask) {
    if (mask & (1u << static_cast<unsigned> (Machine::fire_truck)))
      target.fire_truck = incoming.fire_truck;
    if (mask & (1u << static_cast<unsigned> (Machine::harvester)))
      target.harvester = incoming.harvester;
    if (mask & (1u << static_cast<unsigned> (Machine::rally_car)))
      target.rally_car = incoming.rally_car;
    if (mask & (1u << static_cast<unsigned> (Machine::garbage_truck)))
      target.garbage_truck = incoming.garbage_truck;
    if (mask & (1u << static_cast<unsigned> (Machine::timber_truck)))
      target.timber_truck = incoming.timber_truck;
    if (mask & (1u << static_cast<unsigned> (Machine::plane)))
      target.plane = incoming.plane;
    if (mask & (1u << static_cast<unsigned> (Machine::monster_truck)))
      target.monster_truck = incoming.monster_truck;
    if (mask & (1u << static_cast<unsigned> (Machine::ice_cream_truck)))
      target.ice_cream_truck = incoming.ice_cream_truck;
    if (mask & (1u << static_cast<unsigned> (Machine::nasa_shuttle)))
      target.nasa_shuttle = incoming.nasa_shuttle;
    if (mask & (1u << static_cast<unsigned> (Machine::police_car)))
      target.police_car = incoming.police_car;
    if (mask & (1u << static_cast<unsigned> (Machine::school_bus))) {
      target.school_bus_lights = incoming.school_bus_lights;
      target.water_cargo = incoming.water_cargo;
    }
    if (mask & (1u << static_cast<unsigned> (Machine::crane_truck)))
      target.crane_truck = incoming.crane_truck;
  }

  std::uint32_t changed_equip_mask (const FleetEquip& a, const FleetEquip& b) {
    const auto bit = [] (Machine m) { return 1u << static_cast<unsigned> (m); };
    const auto angle_diff = [] (radians_t x, radians_t y) {
      return abs (x - y) > 1e-3f * u::rad;
    };
    const auto prop_diff = [] (proportion_t x, proportion_t y) {
      return abs (x - y) > 1e-3f * proportion[one];
    };
    std::uint32_t mask = 0;
    if (a.fire_truck.spraying != b.fire_truck.spraying ||
        a.fire_truck.lights_on != b.fire_truck.lights_on ||
        angle_diff (a.fire_truck.cannon_yaw, b.fire_truck.cannon_yaw) ||
        abs (a.fire_truck.cannon_pitch - b.fire_truck.cannon_pitch) >
          1e-3f * inclination[u::rad])
      mask |= bit (Machine::fire_truck);
    if (a.harvester.cutting != b.harvester.cutting ||
        a.harvester.lights_on != b.harvester.lights_on ||
        a.harvester.held_tree.has_value () !=
          b.harvester.held_tree.has_value () ||
        a.harvester.bunk_logs.size () != b.harvester.bunk_logs.size () ||
        angle_diff (a.harvester.crane_yaw, b.harvester.crane_yaw) ||
        angle_diff (a.harvester.boom_pitch, b.harvester.boom_pitch) ||
        angle_diff (a.harvester.stick_pitch, b.harvester.stick_pitch) ||
        angle_diff (a.harvester.head_spin, b.harvester.head_spin))
      mask |= bit (Machine::harvester);
    if (a.rally_car.lights_on != b.rally_car.lights_on ||
        a.rally_car.turbo != b.rally_car.turbo)
      mask |= bit (Machine::rally_car);
    if (a.garbage_truck.lights_on != b.garbage_truck.lights_on ||
        a.garbage_truck.compacting != b.garbage_truck.compacting ||
        prop_diff (a.garbage_truck.compactor_phase,
                   b.garbage_truck.compactor_phase))
      mask |= bit (Machine::garbage_truck);
    if (a.timber_truck.lights_on != b.timber_truck.lights_on ||
        a.timber_truck.crane_active != b.timber_truck.crane_active ||
        a.timber_truck.log_count != b.timber_truck.log_count ||
        angle_diff (a.timber_truck.crane_yaw, b.timber_truck.crane_yaw) ||
        angle_diff (a.timber_truck.boom_pitch, b.timber_truck.boom_pitch))
      mask |= bit (Machine::timber_truck);
    if (a.plane.lights_on != b.plane.lights_on ||
        a.plane.smoke_on != b.plane.smoke_on ||
        angle_diff (a.plane.prop_angle, b.plane.prop_angle) ||
        prop_diff (a.plane.prop_blur, b.plane.prop_blur))
      mask |= bit (Machine::plane);
    if (a.monster_truck.lights_on != b.monster_truck.lights_on ||
        a.monster_truck.nitro != b.monster_truck.nitro)
      mask |= bit (Machine::monster_truck);
    if (a.ice_cream_truck.lights_on != b.ice_cream_truck.lights_on ||
        a.ice_cream_truck.party_on != b.ice_cream_truck.party_on ||
        angle_diff (a.ice_cream_truck.cone_spin, b.ice_cream_truck.cone_spin))
      mask |= bit (Machine::ice_cream_truck);
    if (a.nasa_shuttle.bay_doors_open != b.nasa_shuttle.bay_doors_open ||
        a.nasa_shuttle.main_burn != b.nasa_shuttle.main_burn ||
        a.nasa_shuttle.lights_on != b.nasa_shuttle.lights_on ||
        prop_diff (a.nasa_shuttle.bay_doors, b.nasa_shuttle.bay_doors) ||
        prop_diff (a.nasa_shuttle.gear_down, b.nasa_shuttle.gear_down) ||
        prop_diff (a.nasa_shuttle.throttle, b.nasa_shuttle.throttle) ||
        prop_diff (a.nasa_shuttle.speedbrake, b.nasa_shuttle.speedbrake) ||
        angle_diff (a.nasa_shuttle.elevon_pitch, b.nasa_shuttle.elevon_pitch) ||
        angle_diff (a.nasa_shuttle.elevon_roll, b.nasa_shuttle.elevon_roll))
      mask |= bit (Machine::nasa_shuttle);
    if (a.police_car.lights_on != b.police_car.lights_on ||
        a.police_car.beacons != b.police_car.beacons)
      mask |= bit (Machine::police_car);
    if (a.school_bus_lights != b.school_bus_lights ||
        a.water_cargo != b.water_cargo)
      mask |= bit (Machine::school_bus);
    if (a.crane_truck.lights_on != b.crane_truck.lights_on ||
        a.crane_truck.rigged != b.crane_truck.rigged ||
        a.crane_truck.load != b.crane_truck.load ||
        prop_diff (a.crane_truck.raised, b.crane_truck.raised) ||
        prop_diff (a.crane_truck.reach, b.crane_truck.reach) ||
        angle_diff (a.crane_truck.slew, b.crane_truck.slew) ||
        abs (a.crane_truck.line - b.crane_truck.line) > 1e-3f * u::m)
      mask |= bit (Machine::crane_truck);
    return mask;
  }

  void rebase_snapshot (CompanionSnapshot& snapshot,
                        const position_t& near,
                        plan_extent_t period) {
    if (!(plan_value (period).x () > 0.0f) ||
        !(plan_value (period).z () > 0.0f))
      return;
    snapshot.camera.eye =
      terrain::nearest_image (snapshot.camera.eye, near, period);
    for_each_machine (snapshot.fleet, [&] (Machine, auto& pose) {
      pose.position = terrain::nearest_image (pose.position, near, period);
      if constexpr (requires { pose.trailer_position; })
        pose.trailer_position =
          terrain::nearest_image (pose.trailer_position, pose.position, period);
    });
    if (snapshot.heli_bucket)
      snapshot.heli_bucket->bucket_position =
        terrain::nearest_image (snapshot.heli_bucket->bucket_position,
                                snapshot.fleet.helicopter.position,
                                period);
    if (snapshot.helm_rod)
      snapshot.helm_rod->water = terrain::nearest_image (
        snapshot.helm_rod->water, snapshot.fleet.boat.position, period);
    if (snapshot.glider)
      snapshot.glider->position =
        terrain::nearest_image (snapshot.glider->position, near, period);
    if (snapshot.pogo)
      snapshot.pogo->position =
        terrain::nearest_image (snapshot.pogo->position, near, period);
    if (snapshot.parachute)
      snapshot.parachute->position =
        terrain::nearest_image (snapshot.parachute->position, near, period);
    if (snapshot.walker) {
      snapshot.walker->position =
        terrain::nearest_image (snapshot.walker->position, near, period);
      if (snapshot.walker->rope_end)
        *snapshot.walker->rope_end = terrain::nearest_image (
          *snapshot.walker->rope_end, snapshot.walker->position, period);
      if (snapshot.walker->rod)
        snapshot.walker->rod->water = terrain::nearest_image (
          snapshot.walker->rod->water, snapshot.walker->position, period);
    }
    if (snapshot.hung) {
      snapshot.hammock.strap[0] =
        terrain::nearest_image (snapshot.hammock.strap[0], near, period);
      snapshot.hammock.strap[1] = terrain::nearest_image (
        snapshot.hammock.strap[1], snapshot.hammock.strap[0], period);
    }
    if (snapshot.hearth_laid)
      snapshot.hearth = terrain::nearest_image (snapshot.hearth, near, period);
    if (snapshot.place_rest.kind != PlaceRest::Kind::none)
      snapshot.place_rest.seat =
        terrain::nearest_image (snapshot.place_rest.seat, near, period);
    if (snapshot.pan_on)
      snapshot.pan_place =
        terrain::nearest_image (snapshot.pan_place, near, period);
    for (FelledTree& ft : snapshot.felled)
      ft.stump.root = terrain::nearest_image (ft.stump.root, near, period);
    for (WildfireTreeSnapshot& wf : snapshot.wildfires)
      wf.root = terrain::nearest_image (wf.root, near, period);
  }

  CompanionSnapshot blend (const CompanionSnapshot& a,
                           const CompanionSnapshot& b,
                           blend_weight_t t) {
    return blend (nullptr, a, b, nullptr, t);
  }

  CompanionSnapshot blend (const CompanionSnapshot* before,
                           const CompanionSnapshot& a,
                           const CompanionSnapshot& b,
                           const CompanionSnapshot* after,
                           blend_weight_t t) {
    CompanionSnapshot result = b;
    result.bus_clock =
      play_time (std::lerp (seconds_into_play (a.bus_clock),
                            seconds_into_play (b.bus_clock),
                            double (t.numerical_value_in (one))));
    const Moments w {
      before, a,
      b,      after,
      t,      std::clamp (t, 0.0f * blend_weight[one], 1.0f * blend_weight[one])
    };
    const blend_weight_t within = w.within;
    if (b.pitch.partner && a.pitch.partner == b.pitch.partner &&
        (a.pitch.goal > seconds_t {}) == (b.pitch.goal > seconds_t {})) {
      result.pitch.x = mix (a.pitch.x, b.pitch.x, within);
      result.pitch.z = mix (a.pitch.z, b.pitch.z, within);
    }
    if (a.run && b.run && a.run->host && b.run->host) {
      auto& hill = *result.run;
      const auto& old = *a.run;
      // Don't fly backwards to the start when the sled resets.
      if (old.phase == hill.phase && old.seat == hill.seat &&
          abs (old.z - hill.z) < 5.f * u::m) {
        hill.z = mix (old.z, hill.z, within);
        hill.height = mix (old.height, hill.height, within);
        hill.offset = mix (old.offset, hill.offset, within);
        hill.age = mix (old.age, hill.age, within);
      }
      if (old.batch == hill.batch)
        hill.bus = mix (old.bus, hill.bus, within);
      hill.boat = mix (old.boat, hill.boat, within);
    }
    if (a.country.active && b.country.active &&
        a.country.driving == b.country.driving &&
        a.country.course.round == b.country.course.round) {
      auto& p = result.country;
      const auto& old = a.country;
      p.course.bucket = mix (old.course.bucket, p.course.bucket, within);
      if (abs (old.bike.x - p.bike.x) < .12f * u::m &&
          old.bike.aboard == p.bike.aboard) {
        p.bike.x = mix (old.bike.x, p.bike.x, within);
        p.bike.y = mix (old.bike.y, p.bike.y, within);
        p.bike.tilt = mix (old.bike.tilt, p.bike.tilt, within);
      }
    }
    if (a.camera.lens > degrees_t {} && b.camera.lens > degrees_t {} &&
        a.camera.helmet == b.camera.helmet &&
        !leapt (a.camera.eye, b.camera.eye)) {
      result.camera.eye = travel (w,
                                  before ? &before->camera.eye : nullptr,
                                  a.camera.eye,
                                  b.camera.eye,
                                  after ? &after->camera.eye : nullptr);
      result.camera.forward =
        mix_direction (a.camera.forward, b.camera.forward, t);
      result.camera.up = mix_direction (a.camera.up, b.camera.up, t);
      result.camera.lens = mix (a.camera.lens, b.camera.lens, within);
    }
    // Each machine moves on independently unless it has leapt.
    for_each_machine_across (
      [&] (Machine m,
           auto& out,
           const auto& p0,
           const auto& p1,
           const auto& p2,
           const auto& p3) {
        const auto bit = 1u << static_cast<unsigned> (m);
        const auto parked = [bit] (const CompanionSnapshot& from,
                                   const CompanionSnapshot& to) {
          return ((from.parking_marks ^ to.parking_marks) & bit) != 0;
        };
        if (parked (a, b) || leapt (p1.position, p2.position))
          return;
        mix (m,
             out,
             Around<std::remove_cvref_t<decltype (out)>> {
               before && !parked (*before, a) ? &p0 : nullptr,
               p1,
               p2,
               after && !parked (b, *after) ? &p3 : nullptr },
             w);
      },
      result.fleet,
      (before ? *before : a).fleet,
      a.fleet,
      b.fleet,
      (after ? *after : b).fleet);
    if (a.helm_rod && b.helm_rod)
      mix_rod (*result.helm_rod, *a.helm_rod, *b.helm_rod, within);
    if (a.glider && b.glider &&
        !leapt (a.glider->position, b.glider->position)) {
      GliderPose& glider = *result.glider;
      glider.position =
        travel (w,
                before && before->glider ? &before->glider->position : nullptr,
                a.glider->position,
                b.glider->position,
                after && after->glider ? &after->glider->position : nullptr);
      glider.heading = mix_direction (a.glider->heading, b.glider->heading, t);
      glider.bank = mix (a.glider->bank, b.glider->bank, within);
    }
    if (a.pogo && b.pogo && !leapt (a.pogo->position, b.pogo->position)) {
      PogoPose& pogo = *result.pogo;
      pogo.position =
        travel (w,
                before && before->pogo ? &before->pogo->position : nullptr,
                a.pogo->position,
                b.pogo->position,
                after && after->pogo ? &after->pogo->position : nullptr);
      pogo.heading = mix_direction (a.pogo->heading, b.pogo->heading, t);
      pogo.compression = mix (a.pogo->compression, b.pogo->compression, within);
      pogo.charge = mix (a.pogo->charge, b.pogo->charge, within);
      pogo.pitch = mix (a.pogo->pitch, b.pogo->pitch, within);
      pogo.roll = mix (a.pogo->roll, b.pogo->roll, within);
      pogo.look_pitch = mix (a.pogo->look_pitch, b.pogo->look_pitch, within);
    }
    if (a.parachute && b.parachute &&
        !leapt (a.parachute->position, b.parachute->position)) {
      ParachutePose& chute = *result.parachute;
      chute.position = travel (
        w,
        before && before->parachute ? &before->parachute->position : nullptr,
        a.parachute->position,
        b.parachute->position,
        after && after->parachute ? &after->parachute->position : nullptr);
      chute.heading =
        mix_direction (a.parachute->heading, b.parachute->heading, t);
      chute.opening = mix (a.parachute->opening, b.parachute->opening, within);
      chute.sway_roll =
        mix (a.parachute->sway_roll, b.parachute->sway_roll, within);
      chute.sway_pitch =
        mix (a.parachute->sway_pitch, b.parachute->sway_pitch, within);
      chute.turn = mix (a.parachute->turn, b.parachute->turn, within);
    }
    if (a.walker && b.walker &&
        !leapt (a.walker->position, b.walker->position)) {
      WalkerPose& walker = *result.walker;
      walker.position =
        travel (w,
                before && before->walker ? &before->walker->position : nullptr,
                a.walker->position,
                b.walker->position,
                after && after->walker ? &after->walker->position : nullptr);
      walker.heading = mix_direction (a.walker->heading, b.walker->heading, t);
      walker.ground_normal =
        mix_direction (a.walker->ground_normal, b.walker->ground_normal, t);
      // The hands and the load share a feet-relative grip. Never sweep
      // from one object to another, or from empty hands on pickup.
      if (walker.carry.load != Load::none &&
          a.walker->carry.load == walker.carry.load &&
          a.walker->carry.peer == walker.carry.peer)
        walker.carry.centre =
          mix (a.walker->carry.centre, b.walker->carry.centre, within);
      walker.velocity = mix (a.walker->velocity, b.walker->velocity, within);
      walker.stride_speed =
        mix (a.walker->stride_speed, b.walker->stride_speed, within);
      if (!a.walker->grounded && !b.walker->grounded) {
        walker.airborne = mix (a.walker->airborne, b.walker->airborne, within);
        walker.vertical_speed =
          mix (a.walker->vertical_speed, b.walker->vertical_speed, within);
      }
      walker.stride_phase =
        mix_phase (a.walker->stride_phase, b.walker->stride_phase, t);
      walker.landing_dip =
        mix (a.walker->landing_dip, b.walker->landing_dip, within);
      walker.cloth_pitch =
        mix (a.walker->cloth_pitch, b.walker->cloth_pitch, within);
      walker.cloth_sway =
        mix (a.walker->cloth_sway, b.walker->cloth_sway, within);
      walker.adjusting_pack =
        mix (a.walker->adjusting_pack, b.walker->adjusting_pack, within);
      walker.sitting = mix (a.walker->sitting, b.walker->sitting, within);
      walker.tension = mix (a.walker->tension, b.walker->tension, within);
      walker.bite = mix (a.walker->bite, b.walker->bite, within);
      if (a.pick_count == b.pick_count &&
          a.walker->pick_age <= b.walker->pick_age)
        walker.pick_age = mix (a.walker->pick_age, b.walker->pick_age, within);
      if (a.walker->runners.equipped () &&
          a.walker->runners.kind == b.walker->runners.kind) {
        walker.runners.tuck =
          mix (a.walker->runners.tuck, b.walker->runners.tuck, within);
        walker.runners.push =
          mix (a.walker->runners.push, b.walker->runners.push, within);
        // Blend signed pressure through zero across opposite stops.
        const auto& from = a.walker->runners;
        const auto& to = b.walker->runners;
        const auto pressure = mix (
          from.stop_side () * from.brake, to.stop_side () * to.brake, within);
        walker.runners.brake = abs (pressure);
        walker.runners.stop_left = pressure < proportion_t {};
      }
      walker.look_pitch =
        mix (a.walker->look_pitch, b.walker->look_pitch, within);
      walker.look_aside =
        mix (a.walker->look_aside, b.walker->look_aside, within);
      walker.turn_speed =
        mix (a.walker->turn_speed, b.walker->turn_speed, within);
      if (a.walker->rope_end && b.walker->rope_end &&
          !leapt (*a.walker->rope_end, *b.walker->rope_end))
        *walker.rope_end = position (mix (position_value (*a.walker->rope_end),
                                          position_value (*b.walker->rope_end),
                                          within));
      if (a.walker->canteen && b.walker->canteen &&
          a.walker->canteen->mode == b.walker->canteen->mode)
        walker.canteen->progress = mix (
          a.walker->canteen->progress, b.walker->canteen->progress, within);
      if (a.walker->rod && b.walker->rod)
        mix_rod (*walker.rod, *a.walker->rod, *b.walker->rod, within);
      for (int i = 0; i < 2; ++i) {
        walker.point_hand[i] =
          mix (a.walker->point_hand[i], b.walker->point_hand[i], within);
        if (a.walker->point_dir[i] && b.walker->point_dir[i])
          walker.point_dir[i] =
            mix_direction (*a.walker->point_dir[i], *b.walker->point_dir[i], t);
      }
    }
    if (a.pan_on && b.pan_on && a.pan_place == b.pan_place &&
        a.pan_cooked <= b.pan_cooked)
      result.pan_cooked = mix (a.pan_cooked, b.pan_cooked, within);
    const bool at_rest = a.place_rest.kind != PlaceRest::Kind::none &&
                         a.place_rest.kind == b.place_rest.kind;
    if (at_rest)
      result.place_rest_load =
        mix (a.place_rest_load, b.place_rest_load, within);
    if (a.hung && b.hung) {
      result.hammock_load = mix (a.hammock_load, b.hammock_load, within);
      result.swing = mix (a.swing, b.swing, within);
    }
    if (at_rest || (a.hung && b.hung)) {
      result.gaze_yaw = mix_angle (a.gaze_yaw, b.gaze_yaw, within);
      result.gaze_pitch = mix (a.gaze_pitch, b.gaze_pitch, within);
    }
    if (a.hearth_laid && b.hearth_laid)
      result.fire_burn = mix (a.fire_burn, b.fire_burn, within);
    result.equip.fire_truck.cannon_yaw = mix (
      a.equip.fire_truck.cannon_yaw, b.equip.fire_truck.cannon_yaw, within);
    result.equip.fire_truck.cannon_pitch = mix (
      a.equip.fire_truck.cannon_pitch, b.equip.fire_truck.cannon_pitch, within);
    result.equip.harvester.crane_yaw =
      mix (a.equip.harvester.crane_yaw, b.equip.harvester.crane_yaw, within);
    result.equip.harvester.boom_pitch =
      mix (a.equip.harvester.boom_pitch, b.equip.harvester.boom_pitch, within);
    result.equip.harvester.stick_pitch = mix (
      a.equip.harvester.stick_pitch, b.equip.harvester.stick_pitch, within);
    result.equip.harvester.head_spin =
      mix (a.equip.harvester.head_spin, b.equip.harvester.head_spin, within);
    result.equip.garbage_truck.compactor_phase =
      mix (a.equip.garbage_truck.compactor_phase,
           b.equip.garbage_truck.compactor_phase,
           within);
    result.equip.timber_truck.crane_yaw = mix (
      a.equip.timber_truck.crane_yaw, b.equip.timber_truck.crane_yaw, within);
    result.equip.timber_truck.boom_pitch = mix (
      a.equip.timber_truck.boom_pitch, b.equip.timber_truck.boom_pitch, within);
    const CraneTruckEquip& crane_a = a.equip.crane_truck;
    const CraneTruckEquip& crane_b = b.equip.crane_truck;
    CraneTruckEquip& crane = result.equip.crane_truck;
    crane.raised = mix (crane_a.raised, crane_b.raised, within);
    crane.reach = mix (crane_a.reach, crane_b.reach, within);
    crane.slew = mix_angle (crane_a.slew, crane_b.slew, within);
    crane.line = mix (crane_a.line, crane_b.line, within);
    result.equip.plane.prop_angle =
      mix_angle (a.equip.plane.prop_angle, b.equip.plane.prop_angle, t);
    result.equip.plane.prop_blur =
      mix (a.equip.plane.prop_blur, b.equip.plane.prop_blur, within);
    result.equip.ice_cream_truck.cone_spin = mix_angle (
      a.equip.ice_cream_truck.cone_spin, b.equip.ice_cream_truck.cone_spin, t);
    result.equip.nasa_shuttle.bay_doors = mix (
      a.equip.nasa_shuttle.bay_doors, b.equip.nasa_shuttle.bay_doors, within);
    result.equip.nasa_shuttle.gear_down = mix (
      a.equip.nasa_shuttle.gear_down, b.equip.nasa_shuttle.gear_down, within);
    result.equip.nasa_shuttle.throttle = mix (
      a.equip.nasa_shuttle.throttle, b.equip.nasa_shuttle.throttle, within);
    result.equip.nasa_shuttle.speedbrake = mix (
      a.equip.nasa_shuttle.speedbrake, b.equip.nasa_shuttle.speedbrake, within);
    result.equip.nasa_shuttle.elevon_pitch =
      mix (a.equip.nasa_shuttle.elevon_pitch,
           b.equip.nasa_shuttle.elevon_pitch,
           within);
    result.equip.nasa_shuttle.elevon_roll =
      mix (a.equip.nasa_shuttle.elevon_roll,
           b.equip.nasa_shuttle.elevon_roll,
           within);
    if (a.walker && b.walker && a.walker->hose && b.walker->hose)
      result.walker->hose->aim =
        mix_direction (a.walker->hose->aim, b.walker->hose->aim, within);
    if (a.pogo && b.pogo && a.pogo->hose && b.pogo->hose)
      result.pogo->hose->aim =
        mix_direction (a.pogo->hose->aim, b.pogo->hose->aim, within);
    if (a.heli_bucket && b.heli_bucket &&
        !leapt (a.heli_bucket->bucket_position,
                b.heli_bucket->bucket_position)) {
      result.heli_bucket->bucket_position =
        position (mix (position_value (a.heli_bucket->bucket_position),
                       position_value (b.heli_bucket->bucket_position),
                       within));
      result.heli_bucket->fill =
        mix (a.heli_bucket->fill, b.heli_bucket->fill, within);
      result.heli_bucket->hang =
        mix (a.heli_bucket->hang, b.heli_bucket->hang, within);
    }
    return result;
  }

  void CompanionTrack::push (CompanionSnapshot snapshot, link_time_t now) {
    if (!std::isfinite (seconds_on_link (snapshot.sent)) ||
        !std::isfinite (seconds_on_link (now)))
      return;
    if (!m_snapshots.empty () &&
        (snapshot.player != m_snapshots.back ().player || !present (now)))
      clear ();
    const duration_t offset = snapshot.sent - now;
    if (m_snapshots.empty ())
      m_offset = offset;
    else if (snapshot.sent == m_snapshots.back ().sent) {
      // The parts of a fleet update have the same timestamp. The link
      // fills in more machines with each part. Keep the final assembly
      // without mistaking the parts for successive animation samples.
      if (static_cast<std::int32_t> (snapshot.sequence -
                                     m_snapshots.back ().sequence) > 0) {
        m_snapshots.back () = std::move (snapshot);
        m_heard = now;
      }
      return;
    } else if (snapshot.sent < m_snapshots.back ().sent)
      return;
    else {
      if (abs (offset - m_offset) > resync_seconds)
        m_offset = offset;
      else
        m_offset += (offset - m_offset) * offset_ease.numerical_value_in (one);
      const duration_t gap =
        std::clamp (now - m_heard, 0.0 * si::second, longest_gap);
      if (gap > m_gap)
        m_gap = gap;
      else if (gap > 1e-4 * si::second)
        m_gap += (gap - m_gap) * gap_ease.numerical_value_in (one);
    }
    m_heard = now;
    m_snapshots.push_back (std::move (snapshot));
    ++m_fresh;
    while (m_snapshots.size () > track_length)
      m_snapshots.pop_front ();
  }

  bool CompanionTrack::present (link_time_t now) const {
    return !m_snapshots.empty () && now - m_heard < patience;
  }

  duration_t CompanionTrack::delay () const {
    return std::clamp (
      1.5 * m_gap + 0.01 * si::second, 0.05 * si::second, 0.3 * si::second);
  }

  CompanionSnapshot CompanionTrack::look (std::size_t count,
                                          link_time_t at) const {
    if (count == 1 || at <= m_snapshots.front ().sent)
      return m_snapshots.front ();
    for (std::size_t i = 1; i < count; ++i) {
      const CompanionSnapshot& a = m_snapshots[i - 1];
      const CompanionSnapshot& b = m_snapshots[i];
      if (at > b.sent)
        continue;
      return blend (
        i >= 2 ? &m_snapshots[i - 2] : nullptr,
        a,
        b,
        i + 1 < count ? &m_snapshots[i + 1] : nullptr,
        static_cast<float> (
          ((at - a.sent) / (b.sent - a.sent)).numerical_value_in (one)) *
          blend_weight[one]);
    }
    const CompanionSnapshot& a = m_snapshots[count - 2];
    const CompanionSnapshot& b = m_snapshots[count - 1];
    const duration_t reach =
      carry_seconds *
      (1.0 -
       std::exp ((-(at - b.sent) / carry_seconds).numerical_value_in (one)));
    const duration_t span = std::max (b.sent - a.sent, 0.01 * si::second);
    return blend (
      a,
      b,
      static_cast<float> (1.0 + (reach / span).numerical_value_in (one)) *
        blend_weight[one]);
  }

  std::optional<CompanionSnapshot>
  CompanionTrack::advance (link_time_t now, duration_t elapsed) {
    if (!std::isfinite (seconds_on_link (now)) || !present (now)) {
      m_playing = false;
      return std::nullopt;
    }
    if (!std::isfinite (elapsed.numerical_value_in (si::second)))
      elapsed = 0.0 * si::second;
    elapsed = std::clamp (elapsed, 0.0 * si::second, 0.25 * si::second);
    const link_time_t target = now + m_offset - delay ();
    m_play += elapsed * m_rate.numerical_value_in (one);
    const duration_t ahead = target - m_play;
    if (!m_playing || abs (ahead) > resync_seconds) {
      m_playing = true;
      m_play = target;
      m_rate = 1.0 * scale_factor[one];
      m_slip = {};
    } else {
      m_play += std::clamp (
        ahead *
          (1.0 - std::exp ((-chase_gain * elapsed).numerical_value_in (one))),
        -0.5 * elapsed,
        0.5 * elapsed);
      m_rate = std::clamp (m_rate + ahead * rate_gain * elapsed,
                           0.5 * scale_factor[one],
                           2.0 * scale_factor[one]);
    }

    CompanionSnapshot seen = look (m_snapshots.size (), m_play);
    const auto places = [] (CompanionSnapshot& each) {
      std::array<position_t*, slip_count> spots {};
      for_each_machine (each.fleet, [&] (Machine m, auto& pose) {
        spots[static_cast<std::size_t> (m)] = &pose.position;
      });
      spots[machine_count + 0] = &each.fleet.tractor.trailer_position;
      spots[machine_count + 1] = each.walker ? &each.walker->position : nullptr;
      spots[machine_count + 2] = each.glider ? &each.glider->position : nullptr;
      spots[machine_count + 3] = each.pogo ? &each.pogo->position : nullptr;
      spots[machine_count + 4] =
        each.parachute ? &each.parachute->position : nullptr;
      return spots;
    };
    if (m_fresh > 0 && m_fresh < m_snapshots.size ()) {
      const std::size_t had = m_snapshots.size () - m_fresh;
      if (m_play > m_snapshots[had - 1].sent) {
        CompanionSnapshot guessed = look (had, m_play);
        const std::array<position_t*, slip_count> was = places (guessed);
        const std::array<position_t*, slip_count> is = places (seen);
        for (std::size_t i = 0; i < m_slip.size (); ++i)
          if (was[i] && is[i])
            m_slip[i] += quantity_cast<isq::displacement> (*was[i] - *is[i]);
      }
    }
    m_fresh = 0;
    const proportion_t keep =
      static_cast<float> (
        std::exp ((-elapsed / slip_seconds).numerical_value_in (one))) *
      proportion[one];
    const std::array<position_t*, slip_count> shown = places (seen);
    for (std::size_t i = 0; i < m_slip.size (); ++i) {
      const square_meters_t slid =
        length2 (displacement_value (m_slip[i])) * (si::metre * si::metre);
      m_slip[i] = !(slid <= slip_metres * slip_metres)
                    ? displacement (Vec3 ())
                    : m_slip[i] * keep.numerical_value_in (one);
      if (shown[i])
        *shown[i] += quantity_cast<isq::position_vector> (m_slip[i]);
    }
    return seen;
  }

  void CompanionTrack::clear () {
    m_snapshots.clear ();
    m_heard = link_time (-1e9);
    m_gap = usual_gap;
    m_fresh = 0;
    m_playing = false;
    m_rate = 1.0 * scale_factor[one];
    m_slip = {};
  }

  namespace {
    template <class Pose>
    std::pair<direction_t, direction_t> lie_of (const Pose& pose) {
      if constexpr (requires { pose.render_orientation; })
        return { pose.render_orientation, pose.render_normal };
      else
        return { pose.forward, pose.up };
    }
  }

  position_t passenger_seat (const CompanionSnapshot& theirs, Machine machine) {
    const displacement_t seat = machine_kind (machine).passenger_seat.value_or (
      displacement (Vec3 (0, 1, 0)));
    return visit (theirs.fleet, machine, [&] (Machine, const auto& pose) {
      const auto [heading, normal] = lie_of (pose);
      const direction_t raw_left = unit_direction (
        cross (direction_value (normal), direction_value (heading)));
      const direction_t fallback_left = unit_direction (
        cross (Vec3 (0.0f, 1.0f, 0.0f), direction_value (heading)));
      const direction_t left =
        length2 (direction_value (raw_left)) > 1e-6f
          ? unit_direction (normalized (direction_value (raw_left)))
          : (length2 (direction_value (fallback_left)) > 1e-6f
               ? unit_direction (normalized (direction_value (fallback_left)))
               : unit_direction (Vec3 (1.0f, 0.0f, 0.0f)));
      return pose.position +
             quantity_cast<isq::position_vector> (along (left, x_of (seat)) +
                                                  along (normal, y_of (seat)) +
                                                  along (heading, z_of (seat)));
    });
  }

  void keep_seat (GameLogicState& state, const CompanionSnapshot& theirs) {
    const Machine machine = state.m_doing.machine;
    state.m_seat_position = passenger_seat (theirs, machine);
    visit (theirs.fleet, machine, [&] (Machine, const auto& pose) {
      const auto [forward, up] = lie_of (pose);
      state.m_seat_heading = forward;
      state.m_seat_up = up;
      if constexpr (requires { pose.velocity; })
        state.m_seat_velocity = pose.velocity;
      else
        state.m_seat_velocity = velocity (Vec3 ());
    });
  }

  namespace {
    bool carries_passenger (const CompanionSnapshot& host, Machine machine) {
      const auto& kind = machine_kind (machine);
      return kind.passenger_seat &&
             !(machine == Machine::jeep && host.jeep_in_pickup) &&
             !host.slung (machine) &&
             (kind.medium != Medium::water ||
              host.mode == Doing::driving (machine));
    }

    bool claims (const CompanionSnapshot& peer,
                 std::uint64_t host,
                 Machine machine) {
      return peer.ride_target == host && passenger_in (peer.mode) == machine;
    }
  }

  bool seat_available (const CompanionSnapshot& host,
                       Machine machine,
                       std::span<const CompanionSnapshot> companions) {
    return carries_passenger (host, machine) &&
           std::ranges::none_of (companions,
                                 [&] (const CompanionSnapshot& peer) {
                                   return claims (peer, host.player, machine);
                                 });
  }

  bool resolve_seats (GameLogicState& state,
                      std::uint64_t player,
                      std::span<const CompanionSnapshot> companions) {
    if (const auto machine = passenger_in (state.m_doing)) {
      for (const auto& peer : companions) {
        if (peer.player == state.m_ride_peer &&
            !carries_passenger (peer, *machine))
          return false;
        if (peer.player < player && claims (peer, state.m_ride_peer, *machine))
          return false;
      }
    } else if (state.m_doing == Doing::on_the_bus ()) {
      // Each seat stays with its lowest player ID. Every duplicate among
      // lower IDs puts one displaced rider ahead of us in the aisle.
      std::array<bool, bus_passenger_seats> occupied {};
      std::array<bool, bus_passenger_seats> claimed_before_us {};
      std::size_t ahead = 0;
      for (const auto& peer : companions) {
        if (peer.mode != Doing::on_the_bus () || peer.bus != state.m_bus ||
            peer.bus_seat >= occupied.size ())
          continue;
        occupied[peer.bus_seat] = true;
        if (peer.player < player) {
          if (claimed_before_us[peer.bus_seat])
            ++ahead;
          claimed_before_us[peer.bus_seat] = true;
        }
      }
      if (state.m_bus_seat < occupied.size () &&
          claimed_before_us[state.m_bus_seat]) {
        for (std::size_t i = 0; i < occupied.size (); ++i) {
          if (occupied[i])
            continue;
          if (ahead == 0) {
            state.m_bus_seat = static_cast<std::uint8_t> (i);
            break;
          }
          --ahead;
        }
      }
    }
    return true;
  }

  std::optional<SeatTarget>
  seat_within_reach (const GameSession& session,
                     std::span<const CompanionSnapshot> companions) {
    if (companions.empty () || session.logic ().m_doing != Doing::on_foot ())
      return std::nullopt;
    const position_t feet = session.walker ().position ();
    // Anything of one's own nearer wins.
    meters_t nearest = 1e15f * u::m;
    for_each_machine (session.fleet (), [&] (Machine m, const auto& body) {
      if (session.logic ().m_equip.water_cargo.carries (m) ||
          (session.logic ().m_jeep_in_pickup && m == Machine::jeep))
        return;
      nearest =
        std::min (nearest,
                  quantity_cast<isq::displacement> (feet - body.position ())
                    .magnitude ());
    });
    constexpr meters_t reach = 4.0f * si::metre;
    std::optional<SeatTarget> found;
    for (const CompanionSnapshot& peer : companions) {
      for (int i = 0; i < machine_count; ++i) {
        const Machine m = static_cast<Machine> (i);
        if (!seat_available (peer, m, companions))
          continue;
        const meters_t d =
          quantity_cast<isq::displacement> (feet - passenger_seat (peer, m))
            .magnitude ();
        if (d < reach && d < nearest) {
          nearest = d;
          found = SeatTarget { .player = peer.player, .machine = m };
        }
      }
    }
    return found;
  }

  void take_seat (GameSession& session,
                  const CompanionSnapshot& theirs,
                  Machine machine) {
    session.clear_controls ();
    session.logic ().m_ride_peer = theirs.player;
    session.set_mode (Doing::riding_along (machine));
    keep_seat (session.logic (), theirs);
  }

  void keep_bus_time (GameLogicState& state,
                      const CompanionSnapshot& theirs,
                      duration_t behind,
                      std::uint64_t player) {
    const duration_t gap = theirs.bus_clock + behind - bus_time (state);
    if (!std::isfinite (gap.numerical_value_in (si::second)))
      return;
    if (gap > 1.0 * si::second)
      state.m_bus_lead += gap;
    else if (player < theirs.player)
      state.m_bus_lead += 0.05 * gap;
  }
}
