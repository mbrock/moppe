#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/glider.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/spatial/finite.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::mov {
  namespace {
    // The speed at which a loading of one carries the pilot alone, and the
    // speeds the bar can ask the wing to settle at. A heavier load flies
    // the same loadings faster, by the root of the weight.
    constexpr airspeed_t reference_speed = 15.0f * airspeed[u::m / u::s];
    constexpr airspeed_t trim_speed = 16.0f * airspeed[u::m / u::s];
    constexpr airspeed_t minimum_speed = 10.5f * airspeed[u::m / u::s];
    constexpr airspeed_t maximum_speed = 28.0f * airspeed[u::m / u::s];
    constexpr airspeed_t speed_range = 8.0f * airspeed[u::m / u::s];
    constexpr airspeed_t stall_speed = 9.5f * airspeed[u::m / u::s];
    constexpr airspeed_t least_speed = 1.0f * airspeed[u::m / u::s];

    // One airspeed as a share of another.
    constexpr scale_factor_t share (airspeed_t speed, airspeed_t of) {
      return quantity_cast<scale_factor> (speed / of);
    }

    // A path's climb is an angle; holding it, the pilot pushes the bar
    // out by so much loading per radian it is off.
    using per_radian_t = quantity<one / si::radian, float>;

    constexpr scale_factor_t stall_loading =
      quantity_cast<scale_factor> (share (reference_speed, stall_speed) *
                                   share (reference_speed, stall_speed));
    constexpr scale_factor_t least_loading = 0.2f * scale_factor[one];
    // The drag polar, in the lift's own units: parasitic drag, drag induced
    // by lift, and the separated flow of a wing pushed toward its stall.
    // The first two give a best glide of sixteen to one at the reference
    // speed; the third is the cost of flying near the stall.
    constexpr drag_coefficient_t parasitic_drag =
      1.0f / 32.0f * isq::drag_coefficient[one];
    constexpr drag_coefficient_t induced_drag =
      1.0f / 32.0f * isq::drag_coefficient[one];
    constexpr scale_factor_t separation_onset = 1.8f * scale_factor[one];
    constexpr drag_coefficient_t separation_drag =
      0.5f * isq::drag_coefficient[one];
    // A flaring pilot swings upright and the wing mushes: an air brake.
    constexpr drag_coefficient_t flare_drag =
      0.25f * isq::drag_coefficient[one];
    // A flare rounds the path out to the shallowest of descents and holds
    // it there.
    constexpr radians_t flare_climb = -0.02f * u::rad;
    constexpr per_radian_t flare_hold = 4.0f / u::rad;
    // A Trail 90 hanging in the airstream is no fairing.
    constexpr drag_coefficient_t bike_drag = 0.02f * isq::drag_coefficient[one];
    // Rider and wing are the unloaded reference mass. Carrying the 175 kg
    // Trail 90 and its rider raises total weight to roughly 2.5 times
    // that baseline.
    constexpr scale_factor_t loaded_weight_ratio = 2.5f * scale_factor[one];
    constexpr radians_t full_bank = 0.8378f * u::rad; // 48 degrees
    // How strongly the pilot holds the flight path against the phugoid,
    // the slow swapping of speed and height a fixed bar would fall into:
    // about half of critical damping.
    constexpr per_radian_t path_hold = 1.4f / u::rad;

    // A persistent, readable prevailing wind. The wing flies in it, it
    // slackens toward the ground, and its encounter with windward slopes
    // makes the ridge lift.
    const velocity_t wind_velocity = velocity (Vec3 (3.2f, 0, 1.4f));
    const direction_t wind_direction =
      unit_direction (normalized (velocity_value (wind_velocity)));
    constexpr meters_t wind_gradient_height = 25.0f * u::m;
    // Ridge lift at its strongest, into the steepest windward slope, and
    // the height over the ground it has faded out by.
    constexpr rate_of_climb_t ridge_lift_peak =
      8.0f * rate_of_climb_speed[u::m / u::s];
    constexpr meters_t ridge_band = 110.0f * u::m;
    constexpr proportion_t surface_wind_share = 0.3f * proportion[one];

    drag_coefficient_t drag_of (scale_factor_t loading, bool bike) {
      const scale_factor_t separated =
        std::max (scale_factor_t {}, loading - separation_onset);
      return parasitic_drag + (bike ? bike_drag : drag_coefficient_t {}) +
             quantity_cast<isq::drag_coefficient> (induced_drag * loading *
                                                   loading) +
             quantity_cast<isq::drag_coefficient> (separation_drag * separated *
                                                   separated);
    }

    // The loading that carries the weight in level flight at an airspeed
    // given for the pilot alone.
    scale_factor_t loading_at (airspeed_t unloaded_speed) {
      const airspeed_t safe =
        std::isfinite (unloaded_speed.numerical_value_in (u::m / u::s))
          ? std::max (unloaded_speed, least_speed)
          : least_speed;
      const scale_factor_t ratio = share (reference_speed, safe);
      return std::clamp (quantity_cast<scale_factor> (ratio * ratio),
                         least_loading,
                         stall_loading);
    }
  }

  Glider::Glider (const map::SurfaceGeometry& surface) : m_surface (surface) {}

  void Glider::launch (position_t position,
                       velocity_t inherited_velocity,
                       direction_t heading,
                       bool bike_attached) {
    const position_t safe_pos =
      spatial::finite (position) ? position : moppe::position (Vec3 ());
    const velocity_t safe_vel = spatial::finite (inherited_velocity)
                                  ? inherited_velocity
                                  : moppe::velocity (Vec3 ());
    m_position = safe_pos;
    m_velocity = safe_vel;
    m_bike_attached = bike_attached;
    const Vec3& inherited = velocity_value (safe_vel);
    const velocity_t horizontal =
      moppe::velocity (Vec3 (inherited[0], 0, inherited[2]));
    const speed_t inherited_speed =
      length (velocity_value (horizontal)) * u::m / u::s;

    const Vec3& heading_v = direction_value (heading);
    const displacement_t flat_heading =
      std::isfinite (heading_v[0]) && std::isfinite (heading_v[2])
        ? displacement (Vec3 (heading_v[0], 0.0f, heading_v[2]))
        : displacement (Vec3 ());
    if (inherited_speed > 2.0f * u::m / u::s)
      m_heading = unit_direction (velocity_value (horizontal) /
                                  speed_value (inherited_speed));
    else if (length2 (displacement_value (flat_heading)) > 0.0001f)
      m_heading =
        unit_direction (normalized (displacement_value (flat_heading)));
    else
      m_heading = unit_direction (Vec3 (0, 0, 1));

    m_airspeed = length (inherited) * moppe::airspeed[u::m / u::s];
    m_vertical_speed = inherited[1] * rate_of_climb_speed[u::m / u::s];
    m_air_mass_lift = 0.0f * rate_of_climb_speed[u::m / u::s];
    m_loading = loading_at (trim_speed);
    m_bank = 0.0f * u::rad;
    m_turn = {};
    m_speed_control = {};
    m_flare = false;
    m_landed = false;
  }

  // The weight the wing carries, against the pilot alone's.
  scale_factor_t Glider::load () const {
    return m_bike_attached ? loaded_weight_ratio : 1.0f * scale_factor[one];
  }

  rate_of_climb_t Glider::polar_sink (airspeed_t airspeed) {
    const airspeed_t safe =
      std::isfinite (airspeed.numerical_value_in (u::m / u::s))
        ? std::max (airspeed, least_speed)
        : least_speed;
    // Steady flight: lift carries the weight, and the glide slope is the
    // drag over the lift.
    const scale_factor_t loading = loading_at (safe);
    const magnitude_t slope =
      (drag_of (loading, false) / loading).numerical_value_in (one) * one;
    return quantity_cast<rate_of_climb_speed> (
      quantity_cast<isq::speed> (-safe) * slope / sqrt (1.0f + slope * slope));
  }

  glide_ratio_t Glider::glide_ratio_at (airspeed_t airspeed) {
    const airspeed_t clamped =
      std::isfinite (airspeed.numerical_value_in (u::m / u::s))
        ? std::max (airspeed, least_speed)
        : least_speed;
    return quantity_cast<glide_ratio> (clamped / -polar_sink (clamped));
  }

  meters_t Glider::height_above_ground () const {
    // Over a bridge, the deck: not the river under it.
    const Vec3& p = position_value (m_position);
    return (p[1] - ground_height (m_surface, p[0], p[2])) * u::m;
  }

  rate_of_climb_t Glider::ridge_lift (meters_t agl) const {
    const direction_t n = unit_direction (normalized (
      map::ground_normal_at (m_surface, m_position).numerical_value_in (one)));

    // -n.xz is the uphill gradient direction.  Wind into that gradient
    // rises; the useful band fades above the terrain instead of becoming an
    // infinite elevator over every windward mountain.
    const proportion_t upslope =
      std::max (0.0f, -dot (n, wind_direction).numerical_value_in (one)) *
      proportion[one];
    const proportion_t height_fade =
      std::clamp (
        1.0f -
          (std::max (0.0f * u::m, agl) / ridge_band).numerical_value_in (one),
        0.0f,
        1.0f) *
      proportion[one];
    return ridge_lift_peak * upslope.numerical_value_in (one) *
           height_fade.numerical_value_in (one);
  }

  // The air's own motion where the wing is, with the lift last read.
  velocity_t Glider::air_velocity () const {
    const proportion_t share = std::clamp (
      quantity_cast<proportion> (height_above_ground () / wind_gradient_height),
      surface_wind_share,
      1.0f * proportion[one]);
    velocity_t air = wind_velocity * share.numerical_value_in (one);
    velocity_value (air)[1] = m_air_mass_lift.numerical_value_in (u::m / u::s);
    return air;
  }

  direction_t Glider::up () const {
    return unit_direction (Quaternion::rotate (
      Vec3 (0, 1, 0), direction_value (m_heading), -m_bank));
  }

  direction_t Glider::nose () const {
    const velocity_t through = m_velocity - air_velocity ();
    const Vec3& through_v = velocity_value (through);
    direction_t path = m_heading;
    if (length2 (through_v) > 4.0f) {
      Vec3 dir = normalized (through_v);
      // A wing falling out of the sky still hangs nose-forward.
      dir[1] = std::clamp<float> (dir[1], -0.75f, 0.75f);
      const scale_factor_t flat =
        std::sqrt (std::max (0.0f, 1.0f - float (dir[1] * dir[1]))) *
        scale_factor[one];
      path = unit_direction (direction_value (m_heading) *
                               flat.numerical_value_in (one) +
                             Vec3 (0, dir[1], 0));
    }
    // The bar pushed out raises the nose to the air.
    const scale_factor_t attack =
      0.09f * (m_loading - 1.0f * scale_factor[one]);
    return unit_direction (normalized (
      direction_value (path) + Vec3 (0, attack.numerical_value_in (one), 0)));
  }

  acceleration_t
  Glider::fly (seconds_t dt, position_t position, velocity_t velocity) {
    if (!spatial::finite (position) || !spatial::finite (velocity))
      return Vec3 () * isq::acceleration[u::m / pow<2> (u::s)];
    m_position = position;
    m_velocity = velocity;
    const seconds_t step =
      std::isfinite (seconds_value (dt)) && dt > seconds_t {} ? dt
                                                              : seconds_t {};

    const control_signal_t turn = clamp_control (m_turn);
    const control_signal_t speed_control = clamp_control (m_speed_control);
    const radians_t bank_target = turn.numerical_value_in (one) * full_bank;
    m_bank +=
      radians_t ((bank_target - m_bank) * smoothing_alpha (3.2f / u::s, step));

    m_air_mass_lift = ridge_lift (height_above_ground ());
    const velocity_t through = m_velocity - air_velocity ();
    const Vec3& through_v = velocity_value (through);
    const speed_t speed = length (through_v) * u::m / u::s;
    m_airspeed = quantity_cast<moppe::airspeed> (speed);
    const scale_factor_t against_reference =
      share (reference_speed, std::max (m_airspeed, least_speed));
    m_vertical_speed =
      float (velocity_value (m_velocity)[1]) * rate_of_climb_speed[u::m / u::s];

    const velocity_t flat =
      moppe::velocity (Vec3 (through_v[0], 0, through_v[2]));
    if (length2 (velocity_value (flat)) > 4.0f)
      m_heading = unit_direction (normalized (velocity_value (flat)));
    const direction_t path =
      speed > 1.0f * u::m / u::s
        ? unit_direction (through_v / speed_value (speed))
        : m_heading;

    // The bar. The stick picks the airspeed the wing should settle at; a
    // banked wing is pushed out to carry the turn; and the pilot leans
    // against a path steeper or shallower than that speed's own glide, so
    // a dive is neither frozen nor left to porpoise. A flare rounds the
    // path out level and holds it there, pushing further out as the speed
    // bleeds away, until the wing has no more to give and settles.
    const radians_t climb =
      libm::asin (std::clamp<float> (direction_value (path)[1], -1.0f, 1.0f));
    scale_factor_t wanted;
    if (m_flare) {
      const scale_factor_t level = quantity_cast<scale_factor> (
        load () * against_reference * against_reference);
      wanted =
        level *
        std::clamp (
          scalar_value (1.0f - flare_hold * (climb - flare_climb)), 0.4f, 1.8f);
    } else {
      const airspeed_t asked = std::clamp (
        trim_speed + speed_control.numerical_value_in (one) * speed_range,
        minimum_speed,
        maximum_speed);
      const scale_factor_t settled = loading_at (asked);
      const radians_t glide =
        -std::atan ((drag_of (settled, m_bike_attached) / settled)
                      .numerical_value_in (one)) *
        u::rad;
      wanted = settled *
               std::clamp (
                 scalar_value (1.0f - path_hold * (climb - glide)), 0.4f, 1.8f);
    }
    wanted = std::clamp (wanted / std::max (0.6f, libm::cos (m_bank)),
                         least_loading,
                         stall_loading);
    const damping_t bar = m_flare ? 5.0f / u::s : 4.0f / u::s;
    m_loading += (wanted - m_loading) *
                 smoothing_alpha (bar, step).numerical_value_in (one);

    // Lift acts across the path through the air, in the plane the bank
    // tilts; drag acts back along it.
    const direction_t world_up = unit_direction (Vec3 (0, 1, 0));
    const Vec3& up_v = direction_value (world_up);
    const Vec3& path_v = direction_value (path);
    Vec3 across_v = up_v - path_v * dot (up_v, path_v);
    if (length2 (across_v) < 1e-6f) {
      const Vec3& head_v = direction_value (m_heading);
      across_v = path_v[1] < 0.0f ? head_v : -head_v;
    }
    const direction_t across = unit_direction (normalized (across_v));
    const direction_t lift = unit_direction (
      Quaternion::rotate (direction_value (across), path_v, -m_bank));
    const metres_per_second_squared_t pressure =
      quantity_cast<isq::acceleration> (
        standard_gravity * share (m_airspeed, reference_speed) *
        share (m_airspeed, reference_speed) / load ());
    const drag_coefficient_t drag =
      drag_of (m_loading, m_bike_attached) +
      (m_flare ? flare_drag : drag_coefficient_t {});
    const metres_per_second_squared_t carried =
      quantity_cast<isq::acceleration> (pressure * m_loading);
    const metres_per_second_squared_t held_back =
      quantity_cast<isq::acceleration> (pressure * drag);
    return quantity_cast<isq::acceleration> (
      direction_value (lift) * carried - direction_value (path) * held_back);
  }

  void Glider::follow (position_t position, velocity_t velocity) {
    if (!spatial::finite (position) || !spatial::finite (velocity))
      return;
    m_position = position;
    m_velocity = velocity;
    m_vertical_speed =
      float (velocity_value (velocity)[1]) * rate_of_climb_speed[u::m / u::s];
  }

  void Glider::sweep (position_t from,
                      const MoverScene& scene,
                      scale_factor_t size) {
    const displacement_t move = m_position - from;
    const auto k = size.numerical_value_in (one);
    const auto forward = direction_value (nose ());
    const auto across = Quaternion::rotate (
      normalized (cross (Vec3 (0, 1, 0), forward)), forward, -m_bank);
    const auto vertical = cross (forward, across);
    // The wires tie the tips to the king post and basebar. Sweep the
    // space they enclose too, so a roof can't pass under the sail and
    // through the frame. Dimensions from tools/figure/glider.py.
    const auto local = [&] (meters_t x, meters_t y, meters_t z) {
      return (along (unit_direction (across), x) +
              along (unit_direction (vertical), y) +
              along (unit_direction (forward), z)) *
             k;
    };
    const std::array sail { local ({}, .12f * u::m, 1.8f * u::m),
                            local ({}, .08f * u::m, -2.f * u::m),
                            local (4.6f * u::m, .12f * u::m, -.8f * u::m),
                            local (-4.6f * u::m, .12f * u::m, -.8f * u::m),
                            local (2.3f * u::m, .18f * u::m, .68f * u::m),
                            local (-2.3f * u::m, .18f * u::m, .68f * u::m),
                            local ({}, .9f * u::m, -.25f * u::m),
                            local (.75f * u::m, -1.38f * u::m, .42f * u::m),
                            local (-.75f * u::m, -1.38f * u::m, .42f * u::m) };
    const std::array pilot { local ({}, -1.2f * u::m, -1.4f * u::m),
                             local ({}, -1.2f * u::m, .4f * u::m) };
    const auto free =
      std::min (scene.cast_solid (from, sail, .08f * u::m * k, move),
                scene.cast_solid (from, pilot, .3f * u::m * k, move));
    if (free < 1.f * proportion[one]) {
      // Fold at contact. The bike owns its own motion; a solo pilot
      // takes the remaining velocity into the walker's collision solver.
      if (!m_bike_attached)
        m_position = from + as_move (move * free.numerical_value_in (one));
      land ();
    }
  }

  bool Glider::update (seconds_t dt, scale_factor_t size) {
    if (m_landed || !std::isfinite (seconds_value (dt)) || dt <= seconds_t {})
      return m_landed;

    const acceleration_t weight =
      Vec3 (0, standard_gravity.numerical_value_in (u::m / pow<2> (u::s)), 0) *
      isq::acceleration[u::m / pow<2> (u::s)];
    const acceleration_t air = fly (dt, m_position, m_velocity);
    m_velocity += quantity_cast<isq::velocity> ((air - weight) * dt);
    m_position += quantity_cast<isq::position_vector> (m_velocity * dt);

    const meters_t clearance =
      pilot_clearance +
      (m_bike_attached ? bike_hang + 0.25f * u::m : 0.0f * u::m);
    const meters_t sunk =
      clearance * size.numerical_value_in (one) - height_above_ground ();
    if (sunk >= 0.0f * u::m) {
      position_value (m_position)[1] += meters_value (sunk);
      m_landed = true;
    }
    return m_landed;
  }

  Glider::State Glider::state () const {
    return { m_position, m_velocity,       m_heading,       m_bank,
             m_airspeed, m_vertical_speed, m_air_mass_lift, m_loading,
             m_turn,     m_speed_control,  m_flare,         m_bike_attached,
             m_landed };
  }

  void Glider::restore (const State& state) {
    m_position = state.position;
    m_velocity = state.velocity;
    m_heading = state.heading;
    m_bank = state.bank;
    m_airspeed = state.airspeed;
    m_vertical_speed = state.vertical_speed;
    m_air_mass_lift = state.air_mass_lift;
    m_loading = state.loading;
    m_turn = state.turn;
    m_speed_control = state.speed_control;
    m_flare = state.flare;
    m_bike_attached = state.bike_attached;
    m_landed = state.landed;
  }
}
