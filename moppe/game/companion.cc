#include <moppe/game/companion.hh>

#include <moppe/game/bus.hh>
#include <moppe/game/game_session.hh>
#include <moppe/mov/boat.hh>
#include <moppe/mov/car.hh>
#include <moppe/terrain/local_evolution.hh>
#include <moppe/terrain/world_recipe.hh>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <tuple>
#include <utility>

namespace moppe::game {
  namespace {
    // "MOPC", then the version of everything after it.
    constexpr std::uint32_t wire_magic = 0x43504f4dU;
    constexpr std::uint8_t wire_version = 28;

    constexpr std::uint32_t has_glider = 1u << 0;
    constexpr std::uint32_t has_walker = 1u << 1;
    constexpr std::uint32_t is_hung = 1u << 2;
    constexpr std::uint32_t has_hearth = 1u << 3;
    constexpr std::uint32_t glider_carries_bike = 1u << 4;
    constexpr std::uint32_t walker_grounded = 1u << 5;
    constexpr std::uint32_t has_pan = 1u << 6;
    constexpr std::uint32_t walker_swimming = 1u << 7;
    constexpr std::uint32_t walker_has_rope = 1u << 8;
    constexpr std::uint32_t walker_has_rod = 1u << 9;
    constexpr std::uint32_t has_helm_rod = 1u << 10;
    constexpr std::uint32_t has_sling = 1u << 11;
    constexpr std::uint32_t sling_is_taut = 1u << 12;
    constexpr std::uint32_t pan_has_fish_flag = 1u << 13;
    constexpr std::uint32_t has_ride_target = 1u << 14;
    constexpr std::uint32_t has_pogo = 1u << 15;
    constexpr std::uint32_t has_parachute = 1u << 16;
    constexpr std::uint32_t parachute_flaring = 1u << 17;
    constexpr std::uint32_t jeep_stowed = 1u << 18;
    constexpr std::uint32_t walker_has_hose = 1u << 19;
    constexpr std::uint32_t walker_has_canteen = 1u << 20;
    constexpr std::uint32_t pogo_has_hose = 1u << 21;
    constexpr std::uint32_t hose_is_spraying = 1u << 22;
    constexpr std::uint32_t has_heli_bucket = 1u << 23;
    constexpr std::uint32_t has_customization = 1u << 24;
    constexpr std::uint32_t has_felled = 1u << 25;
    constexpr std::uint32_t has_wildfires = 1u << 26;

    // What the player is doing, one byte on the wire.
    constexpr Doing doing_bytes[] = {
      Doing::driving (Machine::bike),
      Doing::on_foot (),
      Doing::gliding (),
      Doing::driving (Machine::jeep),
      Doing::riding_along (Machine::jeep),
      Doing::driving (Machine::helicopter),
      Doing::driving (Machine::tractor),
      Doing::driving (Machine::caddy),
      Doing::driving (Machine::mountain_bike),
      Doing::driving (Machine::boat),
      Doing::driving (Machine::long_john),
      Doing::driving (Machine::jet_ski),
      Doing::on_the_bus (),
      Doing::riding_along (Machine::bike),
      Doing::riding_along (Machine::tractor),
      Doing::riding_along (Machine::caddy),
      Doing::riding_along (Machine::helicopter),
      Doing::riding_along (Machine::mountain_bike),
      Doing::riding_along (Machine::boat),
      Doing::riding_along (Machine::long_john),
      Doing::riding_along (Machine::jet_ski),
      Doing::driving (Machine::snowmobile),
      Doing::riding_along (Machine::snowmobile),
      Doing::pogoing (),
      Doing::parachuting (),
      Doing::driving (Machine::fire_truck),
      Doing::riding_along (Machine::fire_truck),
      Doing::driving (Machine::pickup),
      Doing::riding_along (Machine::pickup),
      Doing::driving (Machine::harvester),
      Doing::riding_along (Machine::harvester),
      Doing::driving (Machine::rally_car),
      Doing::riding_along (Machine::rally_car),
    };

    std::uint8_t doing_byte (Doing doing) {
      for (std::size_t i = 0; i < std::size (doing_bytes); ++i)
        if (doing_bytes[i] == doing)
          return static_cast<std::uint8_t> (i);
      return 0;
    }

    std::optional<Doing> doing_of (std::uint8_t byte) {
      if (byte >= std::size (doing_bytes))
        return std::nullopt;
      return doing_bytes[byte];
    }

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

    class Writer {
    public:
      explicit Writer (std::vector<std::uint8_t>& bytes) : m_bytes (bytes) {}

      template <typename T>
      void put (T value) {
        std::uint8_t raw[sizeof (T)];
        std::memcpy (raw, &value, sizeof (T));
        if constexpr (std::endian::native == std::endian::big)
          std::reverse (raw, raw + sizeof (T));
        m_bytes.insert (m_bytes.end (), raw, raw + sizeof (T));
      }

      void put (const Vec3& value) {
        for (std::size_t i = 0; i < 3; ++i)
          put (static_cast<float> (value[i]));
      }

      // Typed values go on the wire as the floats behind them, in the
      // units the poses keep them in.
      template <Quantity Q>
        requires std::same_as<typename Q::rep, float>
      void put (Q value) {
        put (value.numerical_value_in (Q::unit));
      }
      void put (const position_t& value) {
        put (position_value (value));
      }
      void put (const direction_t& value) {
        put (direction_value (value));
      }
      void put (const velocity_t& value) {
        put (velocity_value (value));
      }

    private:
      std::vector<std::uint8_t>& m_bytes;
    };

    // Reads what Writer wrote. Running off the end or meeting a number
    // that is not one spoils the whole reading.
    class Reader {
    public:
      explicit Reader (std::span<const std::uint8_t> bytes) : m_bytes (bytes) {}

      template <typename T>
      T get () {
        T value {};
        if (m_bytes.size () - m_at < sizeof (T)) {
          m_good = false;
          m_at = m_bytes.size ();
          return value;
        }
        std::uint8_t raw[sizeof (T)];
        std::memcpy (raw, m_bytes.data () + m_at, sizeof (T));
        m_at += sizeof (T);
        if constexpr (std::endian::native == std::endian::big)
          std::reverse (raw, raw + sizeof (T));
        std::memcpy (&value, raw, sizeof (T));
        return value;
      }

      float number () {
        const float value = get<float> ();
        if (!std::isfinite (value))
          m_good = false;
        return m_good ? value : 0.0f;
      }

      double long_number () {
        const double value = get<double> ();
        if (!std::isfinite (value))
          m_good = false;
        return m_good ? value : 0.0;
      }

      Vec3 point () {
        const float x = number ();
        const float y = number ();
        const float z = number ();
        return Vec3 (x, y, z);
      }

      Vec3 direction (const Vec3& otherwise) {
        const Vec3 value = point ();
        const float size = length (value);
        if (size < 1e-3f || size > 1e3f)
          return otherwise;
        return value * (1.0f / size);
      }

      position_t place () {
        return position (point ());
      }

      direction_t way (const Vec3& otherwise) {
        return unit_direction (direction (otherwise));
      }

      velocity_t motion () {
        return velocity (point ());
      }

      void spoil () {
        m_good = false;
      }

      bool good () const {
        return m_good;
      }
      bool finished () const {
        return m_good && m_at == m_bytes.size ();
      }

    private:
      std::span<const std::uint8_t> m_bytes;
      std::size_t m_at = 0;
      bool m_good = true;
    };

    // Partway from `a` to `b`: a number, a vector, or a quantity.
    template <class Value>
    Value mix (const Value& a, const Value& b, blend_weight_t t) {
      return a + (b - a) * t.numerical_value_in (one);
    }

    Vec3 mix_direction (const Vec3& a, const Vec3& b, blend_weight_t t) {
      const Vec3 between = mix (
        a,
        b,
        std::clamp (t, 0.0f * blend_weight[one], 1.0f * blend_weight[one]));
      return length2 (between) > 1e-6f ? normalized (between) : b;
    }

    velocity_t
    mix (const velocity_t& a, const velocity_t& b, blend_weight_t t) {
      return velocity (mix (velocity_value (a), velocity_value (b), t));
    }

    direction_t mix_direction (const direction_t& a,
                               const direction_t& b,
                               blend_weight_t t) {
      return unit_direction (
        mix_direction (direction_value (a), direction_value (b), t));
    }

    // Between two fractions of a cycle, the short way round.
    proportion_t mix_phase (proportion_t a, proportion_t b, blend_weight_t t) {
      const float from = a.numerical_value_in (one);
      float step = b.numerical_value_in (one) - from;
      step -= std::round (step);
      const float phase = from + step * t.numerical_value_in (one);
      return (phase - std::floor (phase)) * proportion[one];
    }

    // Between two angles, the short way round.
    radians_t mix_angle (radians_t a, radians_t b, blend_weight_t t) {
      return a + std::remainder (radians_value (b) - radians_value (a),
                                 6.2831853f) *
                   u::rad * t.numerical_value_in (one);
    }

    bool leapt (const Vec3& a, const Vec3& b) {
      const square_meters_t apart = length2 (b - a) * (si::metre * si::metre);
      return apart > leap_metres * leap_metres;
    }

    bool leapt (const position_t& a, const position_t& b) {
      return leapt (position_value (a), position_value (b));
    }

    // The curve from `p1` (at zero) to `p2` (at one) that leaves with
    // velocity `m1` and arrives with `m2`.
    Vec3 curve (const Vec3& p1,
                const Vec3& p2,
                const Vec3& m1,
                const Vec3& m2,
                blend_weight_t along) {
      const float s = along.numerical_value_in (one);
      const float s2 = s * s;
      const float s3 = s2 * s;
      return p1 * (2 * s3 - 3 * s2 + 1) + m1 * (s3 - 2 * s2 + s) +
             p2 * (3 * s2 - 2 * s3) + m2 * (s3 - s2);
    }

    void put_fish (Writer& out, const Fish& fish) {
      out.put (static_cast<std::uint8_t> (fish.kind));
      out.put (fish.length);
      out.put (fish.seed);
    }

    Fish get_fish (Reader& in) {
      Fish fish;
      const std::uint8_t kind = in.get<std::uint8_t> ();
      if (kind >= fish_kind_count)
        in.spoil ();
      else
        fish.kind = static_cast<FishKind> (kind);
      fish.length = std::clamp (in.number (), 0.05f, 2.0f) * u::m;
      fish.seed = in.get<std::uint32_t> ();
      return fish;
    }

    void put_rod (Writer& out, const RodPose& rod) {
      out.put (rod.raise);
      out.put (rod.bend);
      out.put (rod.water);
      out.put (rod.out);
      out.put (rod.arc);
      out.put (rod.tight);
      out.put (static_cast<std::uint8_t> (rod.fish_on ? 1 : 0));
      if (rod.fish_on) {
        put_fish (out, rod.fish);
        out.put (rod.wriggle);
      }
    }

    RodPose get_rod (Reader& in) {
      RodPose rod;
      rod.raise = in.number () * inclination[u::rad];
      rod.bend = std::clamp (in.number (), 0.0f, 1.0f) * proportion[one];
      rod.water = in.place ();
      rod.out = std::clamp (in.number (), 0.0f, 1.0f) * proportion[one];
      rod.arc = std::clamp (in.number (), -2.0f, 8.0f) * u::m;
      rod.tight = std::clamp (in.number (), 0.0f, 1.0f) * proportion[one];
      rod.fish_on = in.get<std::uint8_t> () != 0;
      if (rod.fish_on) {
        rod.fish = get_fish (in);
        rod.wriggle = in.number () * game::wriggle[one];
      }
      return rod;
    }

    void put (Writer& out, Machine machine, const VehiclePose& bike) {
      out.put (bike.position);
      out.put (bike.render_orientation);
      out.put (bike.render_normal);
      out.put (bike.rear_wheel_drop);
      out.put (bike.front_wheel_drop);
      out.put (bike.wheel_spin);
      out.put (bike.fork);
      if (machine_kind (machine).pedalled) {
        out.put (bike.crank);
        return;
      }
      out.put (bike.lean);
      out.put (bike.thrust);
      out.put (bike.boost_level);
      out.put (bike.boost_drive);
      out.put (bike.rider_lean);
    }

    std::int16_t pack_i16 (scale_factor_t scaled) {
      return static_cast<std::int16_t> (std::clamp (
        std::lround (scaled.numerical_value_in (one)), -32767L, 32767L));
    }

    void put_dir_i16 (Writer& out, const direction_t& dir) {
      for (int i = 0; i < 3; ++i)
        out.put (
          pack_i16 ((static_cast<float> (direction_value (dir)[i]) * 32767.0f) *
                    scale_factor[one]));
    }

    direction_t get_dir_i16 (Reader& in, const direction_t& otherwise) {
      const auto unpack = [&in] () {
        return (static_cast<float> (in.get<std::int16_t> ()) / 32767.0f) *
               scale_factor[one];
      };
      const scale_factor_t x = unpack ();
      const scale_factor_t y = unpack ();
      const scale_factor_t z = unpack ();
      const direction_t raw =
        unit_direction (Vec3 (x.numerical_value_in (one),
                              y.numerical_value_in (one),
                              z.numerical_value_in (one)));
      const scale_factor_t size =
        length (direction_value (raw)) * scale_factor[one];
      if (size < 1e-3f * scale_factor[one])
        return otherwise;
      return unit_direction (direction_value (raw) *
                             (1.0f / size.numerical_value_in (one)));
    }

    void put (Writer& out, Machine, const CarPose& car) {
      out.put (car.position);
      put_dir_i16 (out, car.forward);
      put_dir_i16 (out, car.up);
      for (const meters_t drop : car.wheel_drop)
        out.put (
          pack_i16 ((meters_value (drop) * 10000.0f) * scale_factor[one]));
      out.put (
        pack_i16 ((radians_value (car.steer) * 10000.0f) * scale_factor[one]));
      out.put (
        pack_i16 ((std::remainder (radians_value (car.wheel_spin), 6.2831853f) *
                   (32767.0f / 3.14159265f)) *
                  scale_factor[one]));
      for (int i = 0; i < 3; ++i)
        out.put (pack_i16 ((velocity_value (car.velocity)[i] * 100.0f) *
                           scale_factor[one]));
    }

    void put (Writer& out, Machine, const HelicopterPose& heli) {
      out.put (heli.position);
      out.put (heli.forward);
      out.put (heli.up);
      out.put (heli.rotor);
      out.put (heli.tail);
    }

    void put (Writer& out, Machine, const TractorPose& tractor) {
      out.put (tractor.position);
      out.put (tractor.forward);
      out.put (tractor.up);
      for (const meters_t drop : tractor.wheel_drop)
        out.put (drop);
      out.put (tractor.steer);
      out.put (tractor.front_spin);
      out.put (tractor.rear_spin);
      out.put (tractor.trailer_position);
      out.put (tractor.trailer_forward);
      out.put (tractor.trailer_up);
      for (const meters_t drop : tractor.trailer_wheel_drop)
        out.put (drop);
      out.put (tractor.trailer_spin);
    }

    void put (Writer& out, Machine, const BoatPose& boat) {
      out.put (boat.position);
      out.put (boat.forward);
      out.put (boat.up);
      out.put (boat.swing);
      out.put (boat.tilt);
      out.put (boat.propeller);
      out.put (boat.rpm);
      out.put (boat.velocity);
    }

    void put (Writer& out, Machine, const JetSkiPose& ski) {
      out.put (ski.position);
      out.put (ski.forward);
      out.put (ski.up);
      out.put (ski.steer);
      out.put (ski.lean);
      out.put (ski.rpm);
      out.put (ski.velocity);
    }

    void get (Reader& in, Machine machine, VehiclePose& bike) {
      bike.position = in.place ();
      bike.render_orientation = in.way (Vec3 (0, 0, 1));
      bike.render_normal = in.way (Vec3 (0, 1, 0));
      bike.rear_wheel_drop = in.number () * u::m;
      bike.front_wheel_drop = in.number () * u::m;
      bike.wheel_spin = in.number () * u::rad;
      bike.fork = in.number () * u::rad;
      if (machine_kind (machine).pedalled) {
        bike.rear_wheel_drop =
          std::clamp (bike.rear_wheel_drop, -0.2f * u::m, 0.2f * u::m);
        bike.front_wheel_drop =
          std::clamp (bike.front_wheel_drop, -0.2f * u::m, 0.2f * u::m);
        bike.crank = in.number () * u::rad;
        return;
      }
      bike.lean = in.number () * u::rad;
      bike.thrust = in.number () * control_signal[one];
      bike.boost_level = in.number () * proportion[one];
      bike.boost_drive = in.number () * control_signal[one];
      bike.rider_lean = in.number () * control_signal[one];
    }

    void get (Reader& in, Machine, CarPose& car) {
      car.position = in.place ();
      car.forward = get_dir_i16 (in, unit_direction (Vec3 (0, 0, 1)));
      car.up = get_dir_i16 (in, unit_direction (Vec3 (0, 1, 0)));
      for (meters_t& drop : car.wheel_drop)
        drop = std::clamp (static_cast<float> (in.get<std::int16_t> ()) * 1e-4f,
                           -0.5f,
                           0.5f) *
               u::m;
      car.steer =
        (static_cast<float> (in.get<std::int16_t> ()) * 1e-4f) * u::rad;
      car.wheel_spin = (static_cast<float> (in.get<std::int16_t> ()) *
                        (3.14159265f / 32767.0f)) *
                       u::rad;
      const speed_t vx =
        (static_cast<float> (in.get<std::int16_t> ()) * 1e-2f) * (u::m / u::s);
      const speed_t vy =
        (static_cast<float> (in.get<std::int16_t> ()) * 1e-2f) * (u::m / u::s);
      const speed_t vz =
        (static_cast<float> (in.get<std::int16_t> ()) * 1e-2f) * (u::m / u::s);
      car.velocity =
        velocity (Vec3 (speed_value (vx), speed_value (vy), speed_value (vz)));
    }

    void get (Reader& in, Machine, HelicopterPose& heli) {
      heli.position = in.place ();
      heli.forward = in.way (Vec3 (0, 0, 1));
      heli.up = in.way (Vec3 (0, 1, 0));
      heli.rotor = in.number () * u::rad;
      heli.tail = in.number () * u::rad;
    }

    void get (Reader& in, Machine, TractorPose& tractor) {
      tractor.position = in.place ();
      tractor.forward = in.way (Vec3 (0, 0, 1));
      tractor.up = in.way (Vec3 (0, 1, 0));
      for (meters_t& drop : tractor.wheel_drop)
        drop = std::clamp (in.number (), -0.5f, 0.5f) * u::m;
      tractor.steer = in.number () * u::rad;
      tractor.front_spin = in.number () * u::rad;
      tractor.rear_spin = in.number () * u::rad;
      tractor.trailer_position = in.place ();
      tractor.trailer_forward = in.way (Vec3 (0, 0, 1));
      tractor.trailer_up = in.way (Vec3 (0, 1, 0));
      for (meters_t& drop : tractor.trailer_wheel_drop)
        drop = std::clamp (in.number (), -0.5f, 0.5f) * u::m;
      tractor.trailer_spin = in.number () * u::rad;
    }

    void get (Reader& in, Machine, BoatPose& boat) {
      boat.position = in.place ();
      boat.forward = in.way (Vec3 (0, 0, 1));
      boat.up = in.way (Vec3 (0, 1, 0));
      boat.swing = in.number () * u::rad;
      boat.tilt = in.number () * u::rad;
      boat.propeller = in.number () * u::rad;
      boat.rpm = in.number () * proportion[one];
      boat.velocity = in.motion ();
    }

    void get (Reader& in, Machine, JetSkiPose& ski) {
      ski.position = in.place ();
      ski.forward = in.way (Vec3 (0, 0, 1));
      ski.up = in.way (Vec3 (0, 1, 0));
      ski.steer = in.number () * u::rad;
      ski.lean = in.number () * u::rad;
      ski.rpm = in.number () * proportion[one];
      ski.velocity = in.motion ();
    }

    struct Moments {
      const CompanionSnapshot* before;
      const CompanionSnapshot& a;
      const CompanionSnapshot& b;
      const CompanionSnapshot* after;
      blend_weight_t t;
      blend_weight_t within;
    };

    Vec3 travel (const Moments& w,
                 const Vec3* p0,
                 const Vec3& p1,
                 const Vec3& p2,
                 const Vec3* p3) {
      const blend_weight_t t = w.t;
      const duration_t span = w.b.sent - w.a.sent;
      if (t <= 0.0f * blend_weight[one] || t >= 1.0f * blend_weight[one] ||
          !(span > 0.0 * si::second))
        return mix (p1, p2, t);
      Vec3 m1 = p2 - p1;
      Vec3 m2 = m1;
      if (p0 && w.before->sent < w.a.sent && !leapt (*p0, p1))
        m1 = (p2 - *p0) *
             static_cast<float> (
               (span / (w.b.sent - w.before->sent)).numerical_value_in (one));
      if (p3 && w.after->sent > w.b.sent && !leapt (p2, *p3))
        m2 = (*p3 - p1) *
             static_cast<float> (
               (span / (w.after->sent - w.a.sent)).numerical_value_in (one));
      return curve (p1, p2, m1, m2, t);
    }

    position_t travel (const Moments& w,
                       const position_t* p0,
                       const position_t& p1,
                       const position_t& p2,
                       const position_t* p3) {
      return position (travel (w,
                               p0 ? &position_value (*p0) : nullptr,
                               position_value (p1),
                               position_value (p2),
                               p3 ? &position_value (*p3) : nullptr));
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

    std::uint8_t pack_u8_unit (proportion_t v) {
      return static_cast<std::uint8_t> (std::clamp (
        std::lround (v.numerical_value_in (one) * 255.0f), 0L, 255L));
    }

    proportion_t unpack_u8_unit (std::uint8_t b) {
      return (static_cast<float> (b) / 255.0f) * proportion[one];
    }

    void put_carried_tree (Writer& out, const CarriedTree& tree) {
      out.put (static_cast<std::uint8_t> (std::clamp (
        std::lround (meters_value (tree.length) * 10.0f), 0L, 255L)));
      out.put (static_cast<std::uint8_t> (std::clamp (
        std::lround (meters_value (tree.radius) * 500.0f), 0L, 255L)));
      out.put (tree.species);
    }

    CarriedTree get_carried_tree (Reader& in) {
      const std::uint8_t len_dm = in.get<std::uint8_t> ();
      const std::uint8_t rad_2mm = in.get<std::uint8_t> ();
      const std::uint8_t sp = in.get<std::uint8_t> ();
      return CarriedTree {
        .length = (static_cast<float> (len_dm) * 0.1f) * u::m,
        .radius = (static_cast<float> (rad_2mm) * 0.002f) * u::m,
        .species = sp,
      };
    }

    void
    put_fleet_equip (Writer& out, const FleetEquip& equip, std::uint16_t mask) {
      if (mask & (1u << static_cast<unsigned> (Machine::fire_truck))) {
        const FireTruckEquip& ft = equip.fire_truck;
        out.put (pack_i16 ((radians_value (ft.cannon_yaw) * 4000.0f) *
                           scale_factor[one]));
        out.put (
          pack_i16 ((ft.cannon_pitch.numerical_value_in (u::rad) * 4000.0f) *
                    scale_factor[one]));
        const std::uint8_t bits =
          (ft.spraying ? 1u : 0u) | (ft.lights_on ? 2u : 0u);
        out.put (bits);
      }
      if (mask & (1u << static_cast<unsigned> (Machine::harvester))) {
        const HarvesterEquip& hv = equip.harvester;
        out.put (pack_i16 ((radians_value (hv.crane_yaw) * 4000.0f) *
                           scale_factor[one]));
        out.put (pack_i16 ((radians_value (hv.boom_pitch) * 4000.0f) *
                           scale_factor[one]));
        out.put (pack_i16 ((radians_value (hv.stick_pitch) * 4000.0f) *
                           scale_factor[one]));
        out.put (pack_i16 ((radians_value (hv.head_spin) * 4000.0f) *
                           scale_factor[one]));
        const std::size_t bunk_n =
          std::min (hv.bunk_logs.size (), HarvesterEquip::max_bunk_logs);
        const std::uint8_t bits =
          (hv.cutting ? 1u : 0u) | (hv.lights_on ? 2u : 0u) |
          (hv.held_tree ? 4u : 0u) |
          static_cast<std::uint8_t> ((bunk_n & 0x0Fu) << 4);
        out.put (bits);
        if (hv.held_tree)
          put_carried_tree (out, *hv.held_tree);
        for (std::size_t i = 0; i < bunk_n; ++i)
          put_carried_tree (out, hv.bunk_logs[i]);
      }
      if (mask & (1u << static_cast<unsigned> (Machine::rally_car))) {
        const RallyCarEquip& rc = equip.rally_car;
        const std::uint8_t bits =
          (rc.lights_on ? 1u : 0u) | (rc.turbo ? 2u : 0u);
        out.put (bits);
      }
    }

    bool get_fleet_equip (Reader& in, FleetEquip& equip, std::uint16_t mask) {
      if (mask & (1u << static_cast<unsigned> (Machine::fire_truck))) {
        FireTruckEquip& ft = equip.fire_truck;
        ft.cannon_yaw =
          (static_cast<float> (in.get<std::int16_t> ()) / 4000.0f) * u::rad;
        ft.cannon_pitch =
          (static_cast<float> (in.get<std::int16_t> ()) / 4000.0f) *
          inclination[u::rad];
        const std::uint8_t bits = in.get<std::uint8_t> ();
        ft.spraying = (bits & 1u) != 0;
        ft.lights_on = (bits & 2u) != 0;
      }
      if (mask & (1u << static_cast<unsigned> (Machine::harvester))) {
        HarvesterEquip& hv = equip.harvester;
        hv.crane_yaw =
          (static_cast<float> (in.get<std::int16_t> ()) / 4000.0f) * u::rad;
        hv.boom_pitch =
          (static_cast<float> (in.get<std::int16_t> ()) / 4000.0f) * u::rad;
        hv.stick_pitch =
          (static_cast<float> (in.get<std::int16_t> ()) / 4000.0f) * u::rad;
        hv.head_spin =
          (static_cast<float> (in.get<std::int16_t> ()) / 4000.0f) * u::rad;
        const std::uint8_t bits = in.get<std::uint8_t> ();
        hv.cutting = (bits & 1u) != 0;
        hv.lights_on = (bits & 2u) != 0;
        if (bits & 4u)
          hv.held_tree = get_carried_tree (in);
        else
          hv.held_tree.reset ();
        const std::size_t bunk_n = (bits >> 4) & 0x0Fu;
        if (bunk_n > HarvesterEquip::max_bunk_logs)
          return false;
        hv.bunk_logs.clear ();
        hv.bunk_logs.reserve (bunk_n);
        for (std::size_t i = 0; i < bunk_n; ++i)
          hv.bunk_logs.push_back (get_carried_tree (in));
      }
      if (mask & (1u << static_cast<unsigned> (Machine::rally_car))) {
        RallyCarEquip& rc = equip.rally_car;
        const std::uint8_t bits = in.get<std::uint8_t> ();
        rc.lights_on = (bits & 1u) != 0;
        rc.turbo = (bits & 2u) != 0;
      }
      return true;
    }

    void put_canteen (Writer& out, const CanteenPose& c) {
      const std::uint8_t bits =
        static_cast<std::uint8_t> (static_cast<std::uint8_t> (c.mode) & 0x0Fu) |
        (c.filtered ? 0x10u : 0u);
      out.put (bits);
      out.put (pack_u8_unit (c.progress));
    }

    std::optional<CanteenPose> get_canteen (Reader& in) {
      const std::uint8_t bits = in.get<std::uint8_t> ();
      const std::uint8_t mode_raw = bits & 0x0Fu;
      if (mode_raw > static_cast<std::uint8_t> (CanteenPose::Mode::drinking))
        return std::nullopt;
      return CanteenPose {
        .mode = static_cast<CanteenPose::Mode> (mode_raw),
        .filtered = (bits & 0x10u) != 0,
        .progress = unpack_u8_unit (in.get<std::uint8_t> ()),
      };
    }

    void put_customization (Writer& out, const PlayerCustomization& custom) {
      out.put (static_cast<std::uint8_t> (custom.avatar.skin));
      out.put (static_cast<std::uint8_t> (custom.avatar.hair));
      out.put (static_cast<std::uint8_t> (custom.avatar.cap));
      out.put (static_cast<std::uint8_t> (custom.avatar.jacket));
      out.put (static_cast<std::uint8_t> (custom.avatar.trousers));
      out.put (static_cast<std::uint8_t> (custom.avatar.pack));
      std::uint8_t count = 0;
      for (int i = 0; i < machine_count; ++i)
        if (custom.vehicle.paints[i].has_visual_override ())
          ++count;
      out.put (count);
      for (int i = 0; i < machine_count; ++i) {
        const VehiclePaint& vp = custom.vehicle.paints[i];
        if (!vp.has_visual_override ())
          continue;
        out.put (static_cast<std::uint8_t> (i));
        out.put (static_cast<std::uint8_t> (vp.paint));
        const std::uint8_t fr = static_cast<std::uint8_t> (
          (static_cast<std::uint8_t> (vp.finish) << 4) |
          (static_cast<std::uint8_t> (vp.rims) & 0x0Fu));
        out.put (fr);
      }
    }

    std::optional<PlayerCustomization> get_customization (Reader& in) {
      PlayerCustomization custom {};
      const auto clamp_idx = [] (std::uint8_t raw, std::size_t n) {
        return n > 0 ? std::min<std::size_t> (raw, n - 1) : 0u;
      };
      custom.avatar.skin = clamp_idx (in.get<std::uint8_t> (),
                                      customization_palettes::skins ().size ());
      custom.avatar.hair = clamp_idx (in.get<std::uint8_t> (),
                                      customization_palettes::hairs ().size ());
      custom.avatar.cap = clamp_idx (in.get<std::uint8_t> (),
                                     customization_palettes::caps ().size ());
      custom.avatar.jacket = clamp_idx (
        in.get<std::uint8_t> (), customization_palettes::jackets ().size ());
      custom.avatar.trousers = clamp_idx (
        in.get<std::uint8_t> (), customization_palettes::trousers ().size ());
      custom.avatar.pack = clamp_idx (in.get<std::uint8_t> (),
                                      customization_palettes::packs ().size ());
      const std::uint8_t count = in.get<std::uint8_t> ();
      if (count > machine_count)
        return std::nullopt;
      const std::size_t max_paint =
        customization_palettes::vehicle_paints ().size ();
      for (std::uint8_t i = 0; i < count; ++i) {
        const std::uint8_t m = in.get<std::uint8_t> ();
        const std::uint8_t paint = in.get<std::uint8_t> ();
        const std::uint8_t fr = in.get<std::uint8_t> ();
        if (m >= machine_count)
          return std::nullopt;
        const std::uint8_t fin = (fr >> 4) & 0x0Fu;
        const std::uint8_t rim = fr & 0x0Fu;
        if (fin >= paint_finish_count || rim >= rim_style_count)
          return std::nullopt;
        VehiclePaint& vp = custom.vehicle.paints[m];
        vp.paint =
          max_paint > 0 ? std::min<std::size_t> (paint, max_paint - 1) : 0u;
        vp.finish = static_cast<PaintFinish> (fin);
        vp.rims = static_cast<RimStyle> (rim);
        vp.revision = 1;
      }
      return custom;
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
      case terrain::EvolutionBackend::Metal:
        return "metal";
      case terrain::EvolutionBackend::MetalMultigrid:
        return "metal-multigrid";
      }
      return "unknown";
    }

    bool summary_backend_is_gpu (std::uint8_t encoded) noexcept {
      return encoded ==
               static_cast<std::uint8_t> (terrain::EvolutionBackend::Metal) +
                 1 ||
             encoded == static_cast<std::uint8_t> (
                          terrain::EvolutionBackend::MetalMultigrid) +
                          1;
    }
  }

  std::string describe_world_mismatch (const WorldSummary& ours,
                                       const WorldSummary& theirs) {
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
                          std::uint16_t mask) {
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
                          std::uint16_t mask) {
    if (mask & (1u << static_cast<unsigned> (Machine::fire_truck)))
      target.fire_truck = incoming.fire_truck;
    if (mask & (1u << static_cast<unsigned> (Machine::harvester)))
      target.harvester = incoming.harvester;
    if (mask & (1u << static_cast<unsigned> (Machine::rally_car)))
      target.rally_car = incoming.rally_car;
  }

  void rebase_snapshot (CompanionSnapshot& snapshot,
                        const position_t& near,
                        plan_extent_t period) {
    if (!(plan_value (period).x () > 0.0f) ||
        !(plan_value (period).z () > 0.0f))
      return;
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
    if (snapshot.pan_on)
      snapshot.pan_place =
        terrain::nearest_image (snapshot.pan_place, near, period);
    for (FelledTree& ft : snapshot.felled)
      ft.stump.root = terrain::nearest_image (ft.stump.root, near, period);
    for (WildfireTreeSnapshot& wf : snapshot.wildfires)
      wf.root = terrain::nearest_image (wf.root, near, period);
  }

  std::vector<std::uint8_t> encode (const CompanionSnapshot& snapshot) {
    std::vector<std::uint8_t> bytes;
    bytes.reserve (512);
    Writer out (bytes);
    out.put (wire_magic);
    out.put (wire_version);
    out.put (snapshot.player);
    out.put (snapshot.sequence);
    out.put (seconds_on_link (snapshot.sent));
    out.put (seconds_into_play (snapshot.play_time));
    out.put (snapshot.world);
    out.put (snapshot.world_info.seed);
    out.put (snapshot.world_info.resolution);
    out.put (snapshot.world_info.extent_hm);
    out.put (snapshot.world_info.land_version);
    out.put (snapshot.world_info.cache_version);
    out.put (snapshot.world_info.profile);
    out.put (snapshot.world_info.backend);
    out.put (hours_since_midnight (snapshot.day_hours));
    out.put (seconds_into_play (snapshot.bus_clock));
    out.put (doing_byte (snapshot.mode));
    out.put (snapshot.bus);
    out.put (snapshot.bus_seat);

    const std::uint16_t mask = snapshot.fleet_mask & all_machines_mask;
    std::uint32_t flags = 0;
    if (snapshot.glider)
      flags |= has_glider;
    if (snapshot.glider && snapshot.glider->bike_attached)
      flags |= glider_carries_bike;
    if (snapshot.pogo)
      flags |= has_pogo;
    if (snapshot.parachute)
      flags |= has_parachute;
    if (snapshot.parachute && snapshot.parachute->flare)
      flags |= parachute_flaring;
    if (snapshot.walker)
      flags |= has_walker;
    if (snapshot.walker && snapshot.walker->grounded)
      flags |= walker_grounded;
    if (snapshot.walker && snapshot.walker->swimming)
      flags |= walker_swimming;
    if (snapshot.walker && snapshot.walker->rope_end)
      flags |= walker_has_rope;
    if (snapshot.walker && snapshot.walker->rod)
      flags |= walker_has_rod;
    if (snapshot.helm_rod)
      flags |= has_helm_rod;
    if (snapshot.hung)
      flags |= is_hung;
    if (snapshot.hearth_laid)
      flags |= has_hearth;
    if (snapshot.pan_on)
      flags |= has_pan;
    if (snapshot.pan_on && snapshot.pan_has_fish)
      flags |= pan_has_fish_flag;
    if (snapshot.sling_hooked)
      flags |= has_sling;
    if (snapshot.sling_hooked && snapshot.sling_taut)
      flags |= sling_is_taut;
    if (snapshot.ride_target != 0)
      flags |= has_ride_target;
    if (snapshot.jeep_in_pickup)
      flags |= jeep_stowed;
    if (snapshot.walker && snapshot.walker->hose) {
      flags |= walker_has_hose;
      if (snapshot.walker->hose->spraying)
        flags |= hose_is_spraying;
    }
    if (snapshot.walker && snapshot.walker->canteen)
      flags |= walker_has_canteen;
    if (snapshot.pogo && snapshot.pogo->hose) {
      flags |= pogo_has_hose;
      if (snapshot.pogo->hose->spraying)
        flags |= hose_is_spraying;
    }
    if (snapshot.heli_bucket)
      flags |= has_heli_bucket;
    if (snapshot.customization)
      flags |= has_customization;
    if (snapshot.felled_count > 0 || !snapshot.felled.empty ())
      flags |= has_felled;
    if (!snapshot.wildfires.empty ())
      flags |= has_wildfires;
    out.put (flags);
    out.put (mask);

    if (flags & has_ride_target)
      out.put (snapshot.ride_target);
    if (flags & has_sling)
      out.put (static_cast<std::uint8_t> (snapshot.sling_load));

    for_each_machine (snapshot.fleet, [&] (Machine m, const auto& pose) {
      if (mask & (1u << static_cast<unsigned> (m)))
        put (out, m, pose);
    });
    put_fleet_equip (out, snapshot.equip, mask);

    if (snapshot.heli_bucket) {
      const HeliBucketSnapshot& hb = *snapshot.heli_bucket;
      const std::uint8_t bits =
        (hb.dumping ? 1u : 0u) | (hb.scooping ? 2u : 0u);
      out.put (bits);
      out.put (pack_u8_unit (hb.fill));
      out.put (hb.bucket_position);
      out.put (static_cast<std::uint16_t> (std::clamp (
        std::lround (meters_value (hb.hang) * 100.0f), 0L, 65535L)));
    }

    if (snapshot.helm_rod)
      put_rod (out, *snapshot.helm_rod);

    if (snapshot.glider) {
      out.put (snapshot.glider->position);
      out.put (snapshot.glider->heading);
      out.put (snapshot.glider->bank);
    }
    if (snapshot.pogo) {
      out.put (snapshot.pogo->position);
      out.put (snapshot.pogo->heading);
      out.put (snapshot.pogo->compression);
      out.put (snapshot.pogo->charge);
      out.put (snapshot.pogo->pitch);
      out.put (snapshot.pogo->roll);
      out.put (snapshot.pogo->look_pitch);
      if (snapshot.pogo->hose)
        put_dir_i16 (out, snapshot.pogo->hose->aim);
    }
    if (snapshot.parachute) {
      out.put (snapshot.parachute->position);
      out.put (snapshot.parachute->heading);
      out.put (snapshot.parachute->opening);
      out.put (snapshot.parachute->sway_roll);
      out.put (snapshot.parachute->sway_pitch);
      out.put (snapshot.parachute->turn);
    }
    if (snapshot.walker) {
      const WalkerPose& walker = *snapshot.walker;
      out.put (walker.position);
      out.put (walker.heading);
      out.put (walker.velocity);
      out.put (walker.ground_normal);
      out.put (walker.stride_phase);
      out.put (walker.stride_speed);
      out.put (walker.airborne);
      out.put (walker.vertical_speed);
      out.put (walker.landing_dip);
      out.put (walker.look_pitch);
      out.put (walker.look_aside);
      out.put (walker.turn_speed);
      if (walker.rope_end)
        out.put (*walker.rope_end);
      if (walker.rod)
        put_rod (out, *walker.rod);
      if (walker.hose)
        put_dir_i16 (out, walker.hose->aim);
      if (walker.canteen)
        put_canteen (out, *walker.canteen);
    }
    if (snapshot.hung) {
      for (int end = 0; end < 2; ++end) {
        out.put (position_value (snapshot.hammock.strap[end]));
        out.put (meters_value (snapshot.hammock.girth[end]));
      }
      out.put (snapshot.hammock_load.numerical_value_in (one));
      out.put (radians_value (snapshot.swing));
      out.put (radians_value (snapshot.gaze_yaw));
      out.put (snapshot.gaze_pitch.numerical_value_in (si::radian));
    }
    if (snapshot.hearth_laid) {
      out.put (position_value (snapshot.hearth));
      out.put (snapshot.fire_burn.numerical_value_in (one));
    }
    out.put (snapshot.beacons);

    if (snapshot.pan_on) {
      out.put (position_value (snapshot.pan_place));
      out.put (snapshot.pan_yaw.numerical_value_in (si::radian));
      out.put (snapshot.pan_cooked.numerical_value_in (one));
      out.put (snapshot.pan_count);
      out.put (snapshot.pan_eggs);
      for (const std::uint32_t mushroom : snapshot.pan_mushrooms)
        out.put (mushroom);
      if (snapshot.pan_has_fish)
        put_fish (out, snapshot.pan_fish);
    }

    const std::size_t carried =
      std::min (snapshot.picks.size (), companion_pick_window);
    out.put (snapshot.pick_used);
    out.put (snapshot.pick_count);
    out.put (snapshot.picks_from);
    out.put (static_cast<std::uint8_t> (carried));
    for (std::size_t i = 0; i < carried; ++i)
      out.put (snapshot.picks[i]);

    if (flags & has_felled) {
      const std::size_t carried_felled =
        std::min (snapshot.felled.size (), companion_felled_window);
      out.put (snapshot.felled_count);
      out.put (snapshot.felled_from);
      out.put (static_cast<std::uint8_t> (carried_felled));
      for (std::size_t i = 0; i < carried_felled; ++i) {
        const FelledTree& ft = snapshot.felled[i];
        out.put (ft.tree_index);
        out.put (ft.stump.root);
        out.put (static_cast<std::uint16_t> (std::clamp (
          std::lround (meters_value (ft.stump.radius) * 1000.0f), 0L, 65535L)));
        out.put (ft.stump.species);
      }
    }
    if (flags & has_customization)
      put_customization (out, *snapshot.customization);
    if (flags & has_wildfires) {
      const std::size_t carried_wf =
        std::min (snapshot.wildfires.size (), companion_wildfire_window);
      out.put (static_cast<std::uint8_t> (carried_wf));
      for (std::size_t i = 0; i < carried_wf; ++i) {
        const WildfireTreeSnapshot& wf = snapshot.wildfires[i];
        out.put (wf.root);
        out.put (static_cast<std::uint8_t> (std::clamp (
          std::lround (meters_value (wf.height) * 5.0f), 0L, 255L)));
        out.put (pack_u8_unit (wf.intensity));
        out.put (pack_u8_unit (wf.fuel));
        out.put (pack_u8_unit (wf.wetness));
        out.put (pack_u8_unit (wf.char_mark));
        out.put (static_cast<std::uint8_t> (wf.extinguished ? 1u : 0u));
      }
    }
    return bytes;
  }

  std::uint8_t companion_wire_version () noexcept {
    return wire_version;
  }

  std::optional<std::uint8_t>
  foreign_wire_version (std::span<const std::uint8_t> bytes) noexcept {
    if (bytes.size () < sizeof (wire_magic) + sizeof (wire_version))
      return std::nullopt;
    std::uint32_t magic = 0;
    std::memcpy (&magic, bytes.data (), sizeof (magic));
    if (magic != wire_magic)
      return std::nullopt;
    const std::uint8_t peer_version = bytes[sizeof (wire_magic)];
    if (peer_version == wire_version)
      return std::nullopt;
    return peer_version;
  }

  std::optional<CompanionSnapshot>
  decode (std::span<const std::uint8_t> bytes) {
    Reader in (bytes);
    if (in.get<std::uint32_t> () != wire_magic ||
        in.get<std::uint8_t> () != wire_version)
      return std::nullopt;
    CompanionSnapshot snapshot;
    snapshot.player = in.get<std::uint64_t> ();
    snapshot.sequence = in.get<std::uint32_t> ();
    snapshot.sent = link_time (in.long_number ());
    snapshot.play_time = play_time (in.long_number ());
    snapshot.world = in.get<std::uint32_t> ();
    snapshot.world_info.tag = snapshot.world;
    snapshot.world_info.seed = in.get<std::uint32_t> ();
    snapshot.world_info.resolution = in.get<std::uint16_t> ();
    snapshot.world_info.extent_hm = in.get<std::uint16_t> ();
    snapshot.world_info.land_version = in.get<std::uint16_t> ();
    snapshot.world_info.cache_version = in.get<std::uint16_t> ();
    snapshot.world_info.profile = in.get<std::uint8_t> ();
    snapshot.world_info.backend = in.get<std::uint8_t> ();
    snapshot.day_hours = clock_time (in.long_number ());
    snapshot.bus_clock = play_time (in.long_number ());
    const std::optional<Doing> mode = doing_of (in.get<std::uint8_t> ());
    if (!mode)
      return std::nullopt;
    snapshot.mode = *mode;
    snapshot.bus = in.get<std::uint8_t> ();
    snapshot.bus_seat = in.get<std::uint8_t> ();
    if (snapshot.bus_seat >= bus_passenger_seats)
      return std::nullopt;
    const std::uint32_t flags = in.get<std::uint32_t> ();
    snapshot.fleet_mask = in.get<std::uint16_t> ();
    if (snapshot.fleet_mask & ~all_machines_mask)
      return std::nullopt;

    snapshot.jeep_in_pickup = (flags & jeep_stowed) != 0;
    if (flags & has_ride_target)
      snapshot.ride_target = in.get<std::uint64_t> ();
    if (flags & has_sling) {
      snapshot.sling_hooked = true;
      snapshot.sling_taut = (flags & sling_is_taut) != 0;
      const std::uint8_t load = in.get<std::uint8_t> ();
      if (load >= machine_count)
        return std::nullopt;
      snapshot.sling_load = static_cast<Machine> (load);
    }

    for_each_machine (snapshot.fleet, [&] (Machine m, auto& pose) {
      if (snapshot.fleet_mask & (1u << static_cast<unsigned> (m)))
        get (in, m, pose);
    });
    if (snapshot.jeep_in_pickup)
      snapshot.fleet.jeep.scale = pickup_bed_jeep_scale;
    if (!get_fleet_equip (in, snapshot.equip, snapshot.fleet_mask))
      return std::nullopt;

    if (flags & has_heli_bucket) {
      HeliBucketSnapshot hb;
      const std::uint8_t bits = in.get<std::uint8_t> ();
      hb.dumping = (bits & 1u) != 0;
      hb.scooping = (bits & 2u) != 0;
      hb.fill = unpack_u8_unit (in.get<std::uint8_t> ());
      hb.bucket_position = in.place ();
      hb.hang = (static_cast<float> (in.get<std::uint16_t> ()) * 0.01f) * u::m;
      snapshot.heli_bucket = hb;
    }

    if (flags & has_helm_rod)
      snapshot.helm_rod = get_rod (in);

    if (flags & has_glider) {
      GliderPose glider;
      glider.position = in.place ();
      glider.heading = in.way (Vec3 (0, 0, 1));
      glider.bank = in.number () * u::rad;
      glider.bike_attached = (flags & glider_carries_bike) != 0;
      snapshot.glider = glider;
    }
    if (flags & has_pogo) {
      PogoPose pogo;
      pogo.position = in.place ();
      pogo.heading = in.way (Vec3 (0, 0, 1));
      pogo.compression =
        std::clamp (in.number (), 0.0f, 1.0f) * proportion[one];
      pogo.charge = std::clamp (in.number (), 0.0f, 1.0f) * proportion[one];
      pogo.pitch = in.number () * u::rad;
      pogo.roll = in.number () * u::rad;
      pogo.look_pitch = in.number () * inclination[u::rad];
      if (flags & pogo_has_hose) {
        pogo.hose = HosePose {
          .aim = get_dir_i16 (in, pogo.heading),
          .spraying = (flags & hose_is_spraying) != 0,
        };
      }
      snapshot.pogo = pogo;
    }
    if (flags & has_parachute) {
      ParachutePose chute;
      chute.position = in.place ();
      chute.heading = in.way (Vec3 (0, 0, 1));
      chute.opening = std::clamp (in.number (), 0.0f, 1.0f) * proportion[one];
      chute.sway_roll = in.number () * u::rad;
      chute.sway_pitch = in.number () * u::rad;
      chute.turn = std::clamp (in.number (), -1.0f, 1.0f) * control_signal[one];
      chute.flare = (flags & parachute_flaring) != 0;
      snapshot.parachute = chute;
    }
    if (flags & has_walker) {
      WalkerPose walker;
      walker.position = in.place ();
      walker.heading = in.way (Vec3 (0, 0, 1));
      walker.velocity = in.motion ();
      walker.ground_normal = in.way (Vec3 (0, 1, 0));
      walker.stride_phase = in.number () * proportion[one];
      walker.stride_speed = in.number () * u::m / u::s;
      walker.airborne = in.number () * u::s;
      walker.vertical_speed = in.number () * u::m / u::s;
      walker.landing_dip = in.number () * u::m;
      walker.look_pitch = in.number () * inclination[u::rad];
      walker.look_aside = in.number () * u::rad;
      walker.turn_speed = in.number () * u::rad / u::s;
      walker.grounded = (flags & walker_grounded) != 0;
      walker.swimming = (flags & walker_swimming) != 0;
      if (flags & walker_has_rope)
        walker.rope_end = in.place ();
      if (flags & walker_has_rod)
        walker.rod = get_rod (in);
      if (flags & walker_has_hose) {
        walker.hose = HosePose {
          .aim = get_dir_i16 (in, walker.heading),
          .spraying = (flags & hose_is_spraying) != 0,
        };
      }
      if (flags & walker_has_canteen) {
        walker.canteen = get_canteen (in);
        if (!walker.canteen)
          return std::nullopt;
      }
      snapshot.walker = walker;
    }
    if (flags & is_hung) {
      snapshot.hung = true;
      for (int end = 0; end < 2; ++end) {
        snapshot.hammock.strap[end] = position (in.point ());
        snapshot.hammock.girth[end] = in.number () * u::m;
      }
      snapshot.hammock_load =
        std::clamp (in.number (), 0.0f, 1.0f) * proportion[one];
      snapshot.swing = in.number () * si::radian;
      snapshot.gaze_yaw = in.number () * si::radian;
      snapshot.gaze_pitch = in.number () * inclination[si::radian];
      if (length2 (position_value (snapshot.hammock.strap[1]) -
                   position_value (snapshot.hammock.strap[0])) < 0.25f)
        return std::nullopt;
    }
    if (flags & has_hearth) {
      snapshot.hearth_laid = true;
      snapshot.hearth = position (in.point ());
      snapshot.fire_burn =
        std::clamp (in.number (), 0.0f, 1.0f) * proportion[one];
    }
    snapshot.beacons = in.get<std::uint32_t> ();

    if (flags & has_pan) {
      snapshot.pan_on = true;
      snapshot.pan_place = position (in.point ());
      snapshot.pan_yaw = in.number () * heading[si::radian];
      snapshot.pan_cooked =
        std::clamp (in.number (), 0.0f, 2.0f) * proportion[one];
      snapshot.pan_count = in.get<std::uint8_t> ();
      snapshot.pan_eggs = in.get<std::uint8_t> ();
      if (snapshot.pan_count > Pan::room || snapshot.pan_eggs > Pan::room)
        return std::nullopt;
      for (std::uint32_t& mushroom : snapshot.pan_mushrooms)
        mushroom = in.get<std::uint32_t> ();
      if (flags & pan_has_fish_flag) {
        snapshot.pan_has_fish = true;
        snapshot.pan_fish = get_fish (in);
      }
    }

    snapshot.pick_used = in.get<std::uint32_t> ();
    snapshot.pick_count = in.get<std::uint32_t> ();
    snapshot.picks_from = in.get<std::uint32_t> ();
    const std::size_t carried = in.get<std::uint8_t> ();
    if (carried > companion_pick_window)
      return std::nullopt;
    snapshot.picks.reserve (carried);
    for (std::size_t i = 0; i < carried; ++i)
      snapshot.picks.push_back (in.get<std::uint32_t> ());

    if (flags & has_felled) {
      snapshot.felled_count = in.get<std::uint32_t> ();
      snapshot.felled_from = in.get<std::uint32_t> ();
      const std::size_t carried_felled = in.get<std::uint8_t> ();
      if (carried_felled > companion_felled_window)
        return std::nullopt;
      snapshot.felled.reserve (carried_felled);
      for (std::size_t i = 0; i < carried_felled; ++i) {
        FelledTree ft;
        ft.tree_index = in.get<std::uint32_t> ();
        ft.stump.root = in.place ();
        ft.stump.radius =
          (static_cast<float> (in.get<std::uint16_t> ()) * 0.001f) * u::m;
        ft.stump.species = in.get<std::uint8_t> ();
        snapshot.felled.push_back (ft);
      }
    }
    if (flags & has_customization) {
      snapshot.customization = get_customization (in);
      if (!snapshot.customization)
        return std::nullopt;
    }
    if (flags & has_wildfires) {
      const std::size_t carried_wf = in.get<std::uint8_t> ();
      if (carried_wf > companion_wildfire_window)
        return std::nullopt;
      snapshot.wildfires.reserve (carried_wf);
      for (std::size_t i = 0; i < carried_wf; ++i) {
        WildfireTreeSnapshot wf;
        wf.root = in.place ();
        wf.height =
          (static_cast<float> (in.get<std::uint8_t> ()) * 0.2f) * u::m;
        wf.intensity = unpack_u8_unit (in.get<std::uint8_t> ());
        wf.fuel = unpack_u8_unit (in.get<std::uint8_t> ());
        wf.wetness = unpack_u8_unit (in.get<std::uint8_t> ());
        wf.char_mark = unpack_u8_unit (in.get<std::uint8_t> ());
        wf.extinguished = (in.get<std::uint8_t> () & 1u) != 0;
        snapshot.wildfires.push_back (wf);
      }
    }
    if (!in.finished ())
      return std::nullopt;
    return snapshot;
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
    // Each machine moves on independently unless it has leapt.
    for_each_machine_across (
      [&] (Machine m,
           auto& out,
           const auto& p0,
           const auto& p1,
           const auto& p2,
           const auto& p3) {
        if (leapt (p1.position, p2.position))
          return;
        mix (m,
             out,
             Around<std::remove_cvref_t<decltype (out)>> {
               before ? &p0 : nullptr, p1, p2, after ? &p3 : nullptr },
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
      walker.stride_phase =
        mix_phase (a.walker->stride_phase, b.walker->stride_phase, t);
      walker.landing_dip =
        mix (a.walker->landing_dip, b.walker->landing_dip, within);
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
      if (a.walker->rod && b.walker->rod)
        mix_rod (*walker.rod, *a.walker->rod, *b.walker->rod, within);
    }
    if (a.hung && b.hung) {
      result.hammock_load = mix (a.hammock_load, b.hammock_load, within);
      result.swing = mix (a.swing, b.swing, within);
      result.gaze_yaw = mix (a.gaze_yaw, b.gaze_yaw, within);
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
    if (!m_snapshots.empty () &&
        (snapshot.player != m_snapshots.back ().player || !present (now)))
      clear ();
    const duration_t offset = snapshot.sent - now;
    if (m_snapshots.empty ())
      m_offset = offset;
    else if (snapshot.sent <= m_snapshots.back ().sent)
      return;
    else {
      if (abs (offset - m_offset) > resync_seconds)
        m_offset = offset;
      else
        m_offset += (offset - m_offset) * offset_ease.numerical_value_in (one);
      const duration_t gap = std::min (now - m_heard, longest_gap);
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
    return blend (
      a,
      b,
      static_cast<float> (
        1.0 + (reach / (b.sent - a.sent)).numerical_value_in (one)) *
        blend_weight[one]);
  }

  std::optional<CompanionSnapshot>
  CompanionTrack::advance (link_time_t now, duration_t elapsed) {
    if (!present (now)) {
      m_playing = false;
      return std::nullopt;
    }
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
      m_slip[i] = slid > slip_metres * slip_metres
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
    const Vec3 seat =
      displacement_value (machine_kind (machine).passenger_seat.value_or (
        displacement (Vec3 (0, 1, 0))));
    return position (
      visit (theirs.fleet, machine, [&] (Machine, const auto& pose) {
        const auto [heading, normal] = lie_of (pose);
        const Vec3& forward = direction_value (heading);
        const Vec3& up = direction_value (normal);
        const Vec3 left = normalized (cross (up, forward));
        return position_value (pose.position) + left * seat[0] + up * seat[1] +
               forward * seat[2];
      }));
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

  std::optional<SeatTarget>
  seat_within_reach (const GameSession& session,
                     std::span<const CompanionSnapshot> companions) {
    if (companions.empty () || session.logic ().m_doing != Doing::on_foot ())
      return std::nullopt;
    const Vec3 feet = position_value (session.walker ().position ());
    // Anything of one's own nearer wins.
    constexpr auto square_metre = si::metre * si::metre;
    square_meters_t nearest = 1e30f * square_metre;
    for_each_machine (session.fleet (), [&] (Machine, const auto& body) {
      nearest = std::min (nearest,
                          length2 (feet - position_value (body.position ())) *
                            square_metre);
    });
    constexpr meters_t reach = 4.0f * si::metre;
    std::optional<SeatTarget> found;
    for (const CompanionSnapshot& peer : companions) {
      for (int i = 0; i < machine_count; ++i) {
        const Machine m = static_cast<Machine> (i);
        const MachineKind& kind = machine_kind (m);
        if (!kind.passenger_seat ||
            (kind.medium == Medium::water && peer.mode != Doing::driving (m)))
          continue;
        const bool occupied =
          std::ranges::any_of (companions, [&] (const CompanionSnapshot& o) {
            return o.player != peer.player && o.ride_target == peer.player &&
                   passenger_in (o.mode) == m;
          });
        if (occupied)
          continue;
        const square_meters_t d =
          length2 (feet - position_value (passenger_seat (peer, m))) *
          square_metre;
        if (d < reach * reach && d < nearest) {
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
    if (gap > 1.0 * si::second)
      state.m_bus_lead += gap;
    else if (player < theirs.player)
      state.m_bus_lead += 0.05 * gap;
  }
}
