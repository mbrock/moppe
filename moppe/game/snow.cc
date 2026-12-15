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
                              proportion_t cover,
                              const WalkerPose* walker,
                              position_t* heel = nullptr) {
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
        trail.left = walker && walker->stride_phase >= .5f * proportion[one];
        return meters_t {};
      }
      if (distance < (foot ? .16f : pogo ? .35f : .06f) * u::m)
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
        snow.press (start,
                    end,
                    width,
                    depth * cover.numerical_value_in (one),
                    belt ? trail.distance : -1.0f * u::m);
      };
      const bool sled = driven == Machine::snowmobile;
      if (foot && !walker) {
        // A position-only sample has no phase. Keep the alternating
        // fallback for callers that supply only a heading.
        if (distance < .65f * u::m)
          return {};
        trail.left = !trail.left;
        const auto side = (trail.left ? -.12f : .12f) * u::m;
        snow.press (offset (at, heading, side, -.03f * u::m),
                    offset (at, heading, side, .12f * u::m),
                    .079f * u::m,
                    .078f * u::m * cover.numerical_value_in (one));
      } else if (foot) {
        // The animation plants the left at phase zero and the right
        // halfway through. Sample once as the sole rolls flat. This
        // keeps the prints under the boots when running, backing up
        // and sidestepping, including at a peer's lower update rate.
        if (walker->swimming || !walker->grounded)
          return {};
        const auto phase = walker->stride_phase.numerical_value_in (one);
        const bool left = phase < .5f;
        const auto stance = left ? phase : phase - .5f;
        if (left == trail.left || !(stance >= .035f && stance < .22f))
          return {};
        trail.left = left;
        auto local = *walker;
        local.position = {};
        const auto pose = pose_avatar (local, seconds_t {});
        const int i = left ? 0 : 1;
        const auto rear = at + pose.heel[i].delta_from_zero ();
        const auto sole = pose.toe[i] - pose.heel[i];
        if (heel)
          *heel = rear;
        snow.press (plan (rear + sole * .16f),
                    plan (rear + sole * .78f),
                    .079f * u::m,
                    .078f * u::m * cover.numerical_value_in (one));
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
                          proportion_t cover,
                          const WalkerPose* walker) {
    (void)stamp_snow_step (
      snow, trail, mode, at, heading, contact, cover, walker);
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
    const bool settled = pose.stride_speed < .58f * u::m / u::s;
    const bool planting = landing || (settled && !m_settled);
    m_settled = settled;

    for (int i = 0; i != 2; ++i) {
      // Follow each ski behind the binding. The loaded edge scribes
      // deeper outside the turn and both tails sweep out in a wedge.
      const int side = i ? 1 : -1;
      const auto& foot = feet[i];
      const position_t at = foot.contact - quantity_cast<isq::position_vector> (
                                             along (foot.sole, .43f * u::m));
      auto& last = m_last[i];
      if (!last)
        last = at;
      const meters_t step = length (plan (at) - plan (*last));
      if (!planting && step < .065f * u::m)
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
      // When the skier lands or stops, the running surface under
      // the binding presses too. Avoid stamping every frame at rest.
      const auto end = settled || landing
                         ? foot.contact + quantity_cast<isq::position_vector> (
                                            along (foot.sole, .48f * u::m))
                         : at;
      const auto tail = settled
                          ? foot.contact - quantity_cast<isq::position_vector> (
                                             along (foot.sole, .65f * u::m))
                          : from;
      snow.press (plan (tail),
                  plan (end),
                  (.072f + .046f * load) * u::m,
                  .086f * pressure * u::m,
                  -1.f * u::m,
                  (side * (.28f + .72f * load)) * control_signal[one]);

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
        pressure * (landing ? .94f : pace * (.42f + .58f * load));
      const auto height = powder_layer (cover) (plan (at));
      const auto source =
        at_height (plan (at), y_of (at) + height + .040f * u::m);
      const velocity_t plume =
        velocity (right * (side * (.48f + 3.15f * force)) +
                  Vec3 (0, .86f + 2.44f * force, 0)) +
        pose.velocity * (landing ? .18f : .41f);
      Dust::Style mist;
      mist.powder = true;
      mist.size = (.133f + .292f * force) * u::m;
      mist.spread = (.48f + .92f * force) * one;
      mist.lifetime = (.36f + .28f * force) * u::s;
      mist.downward_acceleration =
        3.6f * isq::acceleration[u::m / pow<2> (u::s)];
      dust->emit (source,
                  plume,
                  landing ? 6 : (force > .33f ? 3 : 1),
                  DisplayColor (.85f, .922f, 1.f),
                  mist);
      if (force > .21f) {
        mist.flake = true;
        mist.size = (.014f + .020f * force) * u::m;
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
    std::optional<WalkerPose> boots;
    if (foot && contact && cover >= .42f * proportion[one])
      boots = walker_pose (session.walker ());
    position_t heel = at;
    const meters_t distance = stamp_snow_step (state.m_snow,
                                               trail,
                                               mode,
                                               at,
                                               heading,
                                               contact,
                                               cover,
                                               boots ? &*boots : nullptr,
                                               &heel);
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
      const auto outlet =
        foot ? heel : at + quantity_cast<isq::position_vector> (back);
      const auto source = at_height (
        plan (outlet),
        y_of (outlet) + powder_layer (cover) (plan (outlet)) + .032f * u::m);
      const auto side =
        (int (meters_value (state.m_snow_distance) * 8.0f) & 1) ? -1.0f : 1.0f;
      Dust::Style mist;
      mist.powder = true;
      mist.size = (0.12f + (sled ? 0.35f : 0.22f) * vigour) * u::m;
      mist.lifetime = (0.37f + 0.43f * vigour) * u::s;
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
        sled ? session.fleet ().snowmobile.velocity () * 0.57f : velocity_t {};
      session.dust ().emit (source,
                            plume + wake,
                            sled ? 3 : 1,
                            DisplayColor (.86f, .935f, 1.0f),
                            mist);
      if (sled) {
        mist.size = .035f * u::m;
        mist.lifetime = .61f * u::s;
        mist.flake = true;
        mist.spread = (0.85f + 1.35f * vigour) * one;
        mist.downward_acceleration =
          9.0f * isq::acceleration[u::m / pow<2> (u::s)];
        session.dust ().emit (source,
                              plume * 1.42f + wake * .74f,
                              5,
                              DisplayColor (1.0f, 1.0f, 1.0f),
                              mist);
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
                        meters_t belt_phase,
                        control_signal_t shear) {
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
        !std::isfinite (shear.numerical_value_in (one)) ||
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
    const meters_t reach = radius + 2.75f * spacing;
    const auto spread = std::clamp (shear.numerical_value_in (one), -1.f, 1.f);
    const auto cut = std::min (sink, depth);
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
        // Compact the centre, shear the edges into soft clods. Pin
        // the fracturing crust to the world texel, so that a resting
        // boot cannot churn it and consecutive strokes meet cleanly.
        const auto grain = unit_hash (lattice_hash (x, z, 0x29386741U));
        const auto clod = unit_hash (lattice_hash (x, z, 0x72636869U));
        const auto r = d.numerical_value_in (one);
        const auto w = width.numerical_value_in (one);
        const auto edge = r - w + .26f * (grain - .5f);
        // The lugs leave a herringbone impression through the belt.
        const scale_factor_t rib =
          (belt_phase < meters_t {}
             ? 1.0f
             : .79f +
                 .21f * std::cos (meters_value (belt_phase + along_m) * 18.8f +
                                  r * .84f)) *
          scale_factor[one];
        const scale_factor_t hollow =
          rib * (1.f - smoothstep (-.47f * w, .46f, edge)) *
          (.96f + .08f * grain);
        // The outside bank takes snow from the inside bank. Limit
        // the spreading to the flanks, not the end of each capsule.
        const auto across = x_of (off) * plan_value (axis).z () -
                            z_of (off) * plan_value (axis).x ();
        const auto bank =
          spread *
          std::clamp (
            scalar_value (across / std::max (spacing, radius)), -1.f, 1.f);
        const auto ridge =
          std::abs (edge - .70f - .28f * bank - .38f * (clod - .5f));
        const auto roll = (1.f - smoothstep (.0f, 1.34f, ridge)) *
                          (.31f + .40f * grain + .22f * clod * clod) *
                          (1.f + .63f * bank);
        const scale_factor_t lip =
          roll * smoothstep (-.38f, .43f, edge) * scale_factor[one];
        const int displacement =
          std::lround ((cut / depth).numerical_value_in (one) * 127 *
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
