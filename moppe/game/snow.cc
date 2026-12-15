#include <moppe/game/avatar.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/snow.hh>
#include <moppe/gfx/signal.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace {
    // Unit horizontal direction of `way`, falling back to +z if nearly
    // vertical.
    plan_direction_t flat_heading (const direction_t& way) {
      const plan_displacement_t raw =
        plan_displacement (plan (direction_value (way)));
      return length (raw) > 1e-4f * u::m
               ? direction_of (raw)
               : plan_unit_direction (Vec2 (0.0f, 1.0f));
    }

    // Presses one actor's tracks into `snow`, returning the distance stepped
    // (zero when not yet far enough to stamp).
    meters_t stamp_snow_step (SnowPack& snow,
                              SnowTrail& trail,
                              Doing mode,
                              const position_t& at,
                              direction_t heading,
                              bool contact,
                              proportion_t cover) {
      if (!contact || !(cover >= 0.42f * proportion[one]) ||
          !std::isfinite (cover.numerical_value_in (one)) ||
          !std::isfinite (position_value (at)[0]) ||
          !std::isfinite (position_value (at)[1]) ||
          !std::isfinite (position_value (at)[2])) {
        trail.last.reset ();
        return meters_t {};
      }
      const auto driven = driven_machine (mode);
      const bool foot = mode == Doing::on_foot ();
      const bool pogo = mode == Doing::pogoing ();
      const auto distance =
        trail.last ? length (plan (at) - plan (*trail.last)) : meters_t {};
      if (!trail.last || trail.mode != mode ||
          !std::isfinite (meters_value (distance)) || distance > 4.0f * u::m) {
        trail.mode = mode;
        trail.last = at;
        trail.heading = heading;
        return meters_t {};
      }
      if (distance < (foot ? 0.65f : pogo ? 0.35f : 0.06f) * u::m)
        return meters_t {};
      const auto offset =
        [] (position_t p, direction_t way, meters_t side, meters_t front) {
          const plan_direction_t f = flat_heading (way);
          const plan_direction_t right = plan_unit_direction (
            Vec2 (plan_value (f).z (), -plan_value (f).x ()));
          return plan (p) + along (f, front) + along (right, side);
        };
      const auto stamp = [&] (meters_t side,
                              meters_t front,
                              meters_t width,
                              meters_t depth,
                              bool belt = false) {
        const auto start = offset (*trail.last, trail.heading, side, front);
        const auto end = offset (at, heading, side, front);
        snow.press (foot ? offset (at, heading, side, front - 0.15f * u::m)
                         : start,
                    end,
                    width,
                    depth * cover.numerical_value_in (one),
                    belt ? trail.distance : -1.0f * u::m);
      };
      const bool sled = driven == Machine::snowmobile;
      if (foot) {
        trail.left = !trail.left;
        stamp ((trail.left ? 0.12f : -0.12f) * u::m,
               0.12f * u::m,
               0.085f * u::m,
               0.075f * u::m);
      } else if (pogo) {
        stamp (meters_t {}, meters_t {}, 0.09f * u::m, 0.11f * u::m);
      } else if (sled) {
        const SnowFootprint& fp = machine_kind (*driven).snow;
        for (const int sign : { -1, 1 })
          stamp (
            sign * 0.48f * u::m, 0.90f * u::m, 0.085f * u::m, 0.095f * u::m);
        stamp (
          meters_t {}, fp.rear_axle_z, fp.rut_width, fp.rut_depth, fp.tracked);
      } else if (driven) {
        const SnowFootprint& fp = machine_kind (*driven).snow;
        if (fp.track_half_width > meters_t {}) {
          for (const int sign : { -1, 1 })
            stamp (sign * fp.track_half_width,
                   fp.rear_axle_z,
                   fp.rut_width,
                   fp.rut_depth,
                   fp.tracked);
        } else {
          stamp (meters_t {},
                 fp.rear_axle_z,
                 fp.rut_width,
                 fp.rut_depth,
                 fp.tracked);
        }
      }
      trail.distance += distance;
      trail.heading = heading;
      trail.last = at;
      return distance;
    }
  }

  void press_snow_tracks (SnowPack& snow,
                          SnowTrail& trail,
                          Doing mode,
                          const position_t& at,
                          direction_t heading,
                          bool contact,
                          proportion_t cover) {
    (void)stamp_snow_step (snow, trail, mode, at, heading, contact, cover);
  }

  void SkiTrail::cut (const WalkerPose& pose,
                      SnowPack& snow,
                      proportion_t cover,
                      Dust* dust) {
    if (!pose.grounded || pose.swimming || !pose.runners.skiing () ||
        !(cover >= .36f * proportion[one])) {
      lift ();
      if (pose.runners.skiing () && !pose.swimming &&
          pose.airborne > .16f * u::s)
        m_air = plan (pose.position);
      return;
    }
    const auto feet = ski_contacts (pose);
    const bool landing =
      m_air && length (*m_air - plan (pose.position)) < 3.8f * u::m;
    m_air.reset ();
    const auto edge =
      skate_edge (pose.stride_speed, pose.turn_speed).numerical_value_in (one);
    const auto brake = pose.runners.brake.numerical_value_in (one);
    const auto pace = std::clamp (
      scalar_value (pose.stride_speed / (11.f * u::m / u::s)), 0.f, 1.f);
    const auto& way = direction_value (pose.heading);
    const auto right = cross (Vec3 (0, 1, 0), way);

    for (int i = 0; i != 2; ++i) {
      // Follow each ski behind the binding. The loaded edge scribes
      // deeper outside the turn and both tails sweep out in a wedge.
      const int side = i ? 1 : -1;
      const auto& foot = feet[i];
      const position_t at = foot.contact - quantity_cast<isq::position_vector> (
                                             along (foot.sole, .43f * u::m));
      auto& last = m_last[i];
      if (!last) {
        last = at;
        if (!landing)
          continue;
      }
      const meters_t step = length (plan (at) - plan (*last));
      if (!landing && step < .065f * u::m)
        continue;
      const position_t from = *last;
      last = at;
      if (!(step < 3.8f * u::m)) {
        m_spray[i] = {};
        continue;
      }
      const auto load =
        landing ? 1.f : std::clamp (-side * edge + brake, 0.f, 1.f);
      const auto pressure =
        cover.numerical_value_in (one) * (.59f + .41f * load);
      snow.press (plan (from),
                  landing ? plan (foot.contact) : plan (at),
                  (.074f + .054f * load) * u::m,
                  .093f * pressure * u::m);

      // Trigger by distance, independent of the simulation frequency.
      // No clouds while shuffling or on the other side of the map.
      m_spray[i] += step;
      // Space the plume out at speed as well. A braking pair should
      // leave room in the shared particle pool for a second skier.
      const meters_t spacing = std::max ((.43f - .23f * load) * u::m,
                                         pose.stride_speed * .043f * u::s);
      if (!dust || (!landing && (pace < .13f || m_spray[i] < spacing)))
        continue;
      m_spray[i] =
        std::clamp (m_spray[i] - spacing, meters_t {}, .5f * spacing);
      const auto force =
        pressure * (landing ? .94f : pace * (.32f + .68f * load));
      const auto height = powder_layer (cover) (plan (at));
      const auto source =
        at_height (plan (at), y_of (at) + height + .024f * u::m);
      const velocity_t plume =
        velocity (right * (side * (.57f + 3.25f * force)) +
                  way * (3.15f * pace - 1.45f * brake) +
                  Vec3 (0, .76f + 2.37f * force, 0));
      Dust::Style mist;
      mist.powder = true;
      mist.size = (.115f + .278f * force) * u::m;
      mist.spread = (.48f + .92f * force) * one;
      mist.lifetime = (.38f + .37f * force) * u::s;
      mist.downward_acceleration =
        3.6f * isq::acceleration[u::m / pow<2> (u::s)];
      dust->emit (source,
                  plume,
                  landing        ? 5
                  : force > .52f ? 2
                                 : 1,
                  DisplayColor (.94f, .974f, 1.f),
                  mist);
      if (force > .21f) {
        mist.flake = true;
        mist.size = (.011f + .019f * force) * u::m;
        mist.downward_acceleration =
          9.81f * isq::acceleration[u::m / pow<2> (u::s)];
        mist.spread *= 1.45f;
        dust->emit (source,
                    1.25f * plume,
                    landing ? 9 : int (2 + 3 * force),
                    DisplayColor (1.f, 1.f, 1.f),
                    mist);
      }
    }
  }

  void disturb_snow (GameSession& session, proportion_t cover) {
    auto& state = session.logic ();
    const auto mode = state.m_doing;
    const auto driven = driven_machine (mode);
    const bool foot = mode == Doing::on_foot ();
    const bool pogo = mode == Doing::pogoing ();
    if (foot && session.walker ().skiing ()) {
      state.m_snow_last.reset ();
      state.m_ice_trail.lift ();
      state.m_ski_trail.cut (
        walker_pose (session.walker ()), state.m_snow, cover, &session.dust ());
      return;
    }
    state.m_ski_trail.lift ();
    if (foot && session.walker ().skating ()) {
      state.m_snow_last.reset ();
      state.m_ice_trail.cut (
        walker_pose (session.walker ()), state.m_total_time, session.dust ());
      return;
    }
    state.m_ice_trail.lift ();
    const bool contact =
      foot ? session.walker ().grounded ()
      : pogo
        ? session.pogo ().grounded ()
        : driven && machine_kind (*driven).medium == Medium::land &&
            visit (session.fleet (), *driven, [] (Machine, const auto& body) {
              if constexpr (requires { body.grounded (); })
                return body.grounded ();
              else
                return false;
            });
    const auto at = session.subject_position ();
    const auto heading = session.subject_heading ();
    SnowTrail trail {
      .last = state.m_snow_last,
      .heading = state.m_snow_heading,
      .mode = state.m_snow_mode,
      .distance = state.m_snow_distance,
      .left = state.m_snow_left,
    };
    const meters_t distance =
      stamp_snow_step (state.m_snow, trail, mode, at, heading, contact, cover);
    state.m_snow_last = trail.last;
    state.m_snow_heading = trail.heading;
    state.m_snow_mode = trail.mode;
    state.m_snow_distance = trail.distance;
    state.m_snow_left = trail.left;
    if (!(distance > meters_t {}))
      return;
    const bool sled = driven == Machine::snowmobile;

    const speed_t speed = foot ? session.walker ().state ().stride_speed
                               : speed_t (session.subject_speed_kmh ());
    if (speed > (foot ? 2.6f : 1.5f) * u::m / u::s) {
      const auto vigour =
        std::clamp (speed_value (speed) / 14.0f, 0.12f, 1.0f) *
        cover.numerical_value_in (one);
      const plan_direction_t flat = flat_heading (heading);
      const direction_t left = unit_direction (
        Vec3 (plan_value (flat).z (), 0.0f, -plan_value (flat).x ()));
      const meters_t tail =
        driven ? machine_kind (*driven).snow.tail_z : -0.55f * u::m;
      const displacement_t back = along (heading, tail);
      const position_t source = at + quantity_cast<isq::position_vector> (back);
      const auto side =
        (int (meters_value (state.m_snow_distance) * 8.0f) & 1) ? -1.0f : 1.0f;
      Dust::Style mist;
      mist.powder = true;
      mist.size = (0.09f + (sled ? 0.30f : 0.22f) * vigour) * u::m;
      mist.lifetime = (0.45f + 0.50f * vigour) * u::s;
      mist.spread = (0.55f + 0.85f * vigour) * one;
      mist.downward_acceleration =
        3.2f * isq::acceleration[u::m / pow<2> (u::s)];
      const velocity_t plume =
        velocity ((direction_value (left) * side * (sled ? 4.2f : 1.7f) -
                   direction_value (heading) * (sled ? 2.6f : 1.0f)) *
                    vigour +
                  Vec3 (0, 0.65f + (sled ? 3.2f : 2.5f) * vigour, 0));
      // The turbulent air behind the tunnel fans fine powder outward, leaving
      // the twin ski ruts and chevron belt track sharp behind the sled.
      const velocity_t wake =
        sled ? session.fleet ().snowmobile.velocity () * 0.35f : velocity_t {};
      session.dust ().emit (source,
                            plume + wake,
                            sled ? 3 : 1,
                            DisplayColor (1.0f, 1.0f, 1.0f),
                            mist);
      if (sled) {
        mist.size = 0.048f * u::m;
        mist.lifetime = 0.75f * u::s;
        mist.flake = true;
        mist.spread = (0.85f + 1.35f * vigour) * one;
        mist.downward_acceleration =
          9.0f * isq::acceleration[u::m / pow<2> (u::s)];
        session.dust ().emit (
          source, plume * 1.55f, 6, DisplayColor (1.0f, 1.0f, 1.0f), mist);
      }
    }
  }

  mov::GroundOffset powder_layer (proportion_t cover) {
    if (!(cover > proportion_t {}))
      return {};
    return [cover] (plan_position_t at) -> meters_t {
      // Match drift-profile in terrain-snow.lisp at the actual mesh vertices.
      const auto x = meters_value (x_of (at));
      const auto z = meters_value (z_of (at));
      const auto phase =
        .86f * x + .32f * z + 1.65f * std::sin (-.14f * x + .31f * z);
      const auto crest =
        .50f + .34f * std::sin (phase) + .16f * std::sin (.18f * x - .09f * z);
      return (.035f + .14f * crest * crest) * u::m *
             cover.numerical_value_in (one);
    };
  }

  SnowPack::Key SnowPack::tile_at (plan_position_t at) {
    const auto index = [] (meters_t x) {
      if (!std::isfinite (meters_value (x)))
        return 0;
      return int (std::floor (std::clamp (
        double (meters_value (x)) / (double (tile) * meters_value (spacing)),
        -1e8,
        1e8)));
    };
    return { index (x_of (at)), index (z_of (at)) };
  }

  void SnowPack::press (plan_position_t from,
                        plan_position_t to,
                        meters_t radius,
                        meters_t sink,
                        meters_t belt_phase) {
    // Work in metres against texel centres, caching the current tile page so
    // a stamp crossing hundreds of texels hits the map once per touched page.
    constexpr meters_t max_coord = 1.0e6f * u::m;
    constexpr meters_t max_radius = 8.0f * u::m;
    constexpr meters_t max_len = 32.0f * u::m;
    if (!std::isfinite (meters_value (x_of (from))) ||
        !std::isfinite (meters_value (z_of (from))) ||
        !std::isfinite (meters_value (x_of (to))) ||
        !std::isfinite (meters_value (z_of (to))) ||
        !std::isfinite (meters_value (radius)) ||
        !std::isfinite (meters_value (sink)) ||
        !std::isfinite (meters_value (belt_phase)) ||
        !(radius >= 0.0f * u::m) || !(radius <= max_radius) ||
        !(sink > 0.0f * u::m) ||
        std::abs (meters_value (x_of (from))) > meters_value (max_coord) ||
        std::abs (meters_value (z_of (from))) > meters_value (max_coord) ||
        std::abs (meters_value (x_of (to))) > meters_value (max_coord) ||
        std::abs (meters_value (z_of (to))) > meters_value (max_coord))
      return;
    const plan_displacement_t delta = to - from;
    const meters_t len = length (delta);
    if (!std::isfinite (meters_value (len)) || len > max_len)
      return;
    const plan_direction_t axis = len > 0.0f * u::m
                                    ? direction_of (delta)
                                    : plan_unit_direction (Vec2 (0.0f, 1.0f));
    const meters_t reach = radius + 1.6f * spacing;
    const scale_factor_t width =
      (radius / spacing).numerical_value_in (one) * scale_factor[one];
    const scale_factor_t spacing_inv =
      (1.0f / meters_value (spacing)) * scale_factor[one];
    const int min_x = static_cast<int> (
      std::floor (meters_value (std::min (x_of (from), x_of (to)) - reach) *
                  spacing_inv.numerical_value_in (one)));
    const int min_z = static_cast<int> (
      std::floor (meters_value (std::min (z_of (from), z_of (to)) - reach) *
                  spacing_inv.numerical_value_in (one)));
    const int max_x = static_cast<int> (
      std::ceil (meters_value (std::max (x_of (from), x_of (to)) + reach) *
                 spacing_inv.numerical_value_in (one)));
    const int max_z = static_cast<int> (
      std::ceil (meters_value (std::max (z_of (from), z_of (to)) + reach) *
                 spacing_inv.numerical_value_in (one)));
    ++m_revision;
    std::optional<Key> last_key;
    Tile* last_page = nullptr;
    for (int z = min_z; z < max_z; ++z)
      for (int x = min_x; x < max_x; ++x) {
        const plan_position_t cell =
          plan_position ((static_cast<float> (x) + 0.5f) * spacing,
                         (static_cast<float> (z) + 0.5f) * spacing);
        const plan_displacement_t off = cell - from;
        const meters_t along_m =
          std::clamp (x_of (off) * plan_value (axis).x () +
                        z_of (off) * plan_value (axis).z (),
                      0.0f * u::m,
                      len);
        const meters_t dist_m = length (off - along (axis, along_m));
        if (dist_m >= reach)
          continue;
        const scale_factor_t d =
          (dist_m / spacing).numerical_value_in (one) * scale_factor[one];
        // A hollow with rolled lips. Track cleats bite slightly deeper than
        // the belt between them at a wavelength the texel grid resolves
        // cleanly without temporal aliasing.
        const scale_factor_t rib =
          (belt_phase < meters_t {}
             ? 1.0f
             : 0.82f +
                 0.18f * std::cos (meters_value (belt_phase + along_m) * 18.8f +
                                   d.numerical_value_in (one) * 0.45f)) *
          scale_factor[one];
        const scale_factor_t hollow =
          rib * (1.0f - smoothstep (0.50f * width.numerical_value_in (one),
                                    width.numerical_value_in (one) + 0.55f,
                                    d.numerical_value_in (one)));
        const scale_factor_t lip =
          (0.56f *
           (1.0f -
            smoothstep (0.0f,
                        1.35f,
                        std::abs (d.numerical_value_in (one) -
                                  width.numerical_value_in (one) - 0.55f)))) *
          scale_factor[one];
        const int displacement =
          std::lround ((sink / depth).numerical_value_in (one) * 127 *
                       (lip - hollow).numerical_value_in (one));
        if (!displacement)
          continue;
        const Key key { int (std::floor (double (x) / tile)),
                        int (std::floor (double (z) / tile)) };
        if (!last_key || *last_key != key) {
          last_key = key;
          last_page = &m_tiles[key];
          last_page->touched = m_revision;
        }
        auto& h =
          last_page->height[(z - key[1] * tile) * tile + x - key[0] * tile];
        const auto level =
          std::uint8_t (std::clamp (128 + displacement, 0, 255));
        if (displacement < 0)
          h = std::min (h, level);
        else if (h >= 120)
          h = std::max (h, level);
      }
    while (m_tiles.size () > 512)
      m_tiles.erase (std::ranges::min_element (
        m_tiles, {}, [] (const auto& page) { return page.second.touched; }));
  }

  bool SnowPack::read (Key origin, std::vector<std::uint8_t>& image) const {
    bool any = false;
    for (int z = 0; z < window; ++z)
      for (int x = 0; x < window; ++x) {
        const auto found = m_tiles.find ({ origin[0] + x, origin[1] + z });
        if (found == m_tiles.end ())
          continue;
        if (!any)
          image.assign (pixels * pixels, 128);
        any = true;
        for (int row = 0; row < tile; ++row)
          std::copy_n (found->second.height.begin () + row * tile,
                       tile,
                       image.begin () + (z * tile + row) * pixels + x * tile);
      }
    return any;
  }
}
