#include <moppe/shared/sand_digger.hh>

#include <moppe/mov/trunk_field.hh>
#include <moppe/shared/atmosphere.hh>
#include <moppe/shared/avatar.hh>
#include <moppe/shared/riga_sites.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game::sand {
  namespace detail {
    namespace {
      constexpr auto rad = u::rad;
      constexpr auto sec = u::s;
      constexpr auto floor_angle = -.48f * rad;
      constexpr auto high = .81f * rad;
      constexpr auto travel = .237f * rad;
      constexpr auto carry = -.93f * rad;
      constexpr auto bite = .74f * rad;
      constexpr auto pour = 1.37f * rad;
      constexpr auto stop = .022f * rad;

      // Duplicate the survey's uneven, trampled edge. Only the interior
      // columns move. The skirt disappears just below the surrounding turf.
      SandSkin skin (int i, int j) {
        const auto at = location (i, j);
        const auto x = meters_value (x_of (at)), z = meters_value (z_of (at));
        const auto a =
          std::copysign (std::pow (std::abs (x) / 1.16f, 1.f / .739f), x);
        const auto b =
          std::copysign (std::pow (std::abs (z) / .965f, 1.f / .759f), z);
        const auto t = std::atan2 (b, a);
        const auto r = std::hypot (a, b) /
                       (1.f + .052f * std::cos (5 * t) +
                        .042f * std::sin (7 * t) + .014f * std::cos (11 * t));
        const auto fade = std::clamp ((r - .7f) * 3.f, 0.f, 1.f);
        const auto pit = [&] (plan_position_t centre, meters_t radius) {
          const auto d = scalar_value (length (at - centre) / radius);
          return (.052f * std::exp (-6.f * (d - 1) * (d - 1)) -
                  .044f * std::exp (-4.f * d * d)) *
                 m;
        };
        const auto noise = speck (sample (i, j)).numerical_value_in (one);
        const auto y =
          (.056f + .009f * std::cos (16 * x + z) +
           .009f * std::sin (18 * z + 4 * x) + .010f * (noise - .5f) -
           std::pow (r, 7.f) * (.061f - .027f * std::sin (6 * t))) *
            m +
          pit (plan_position (.243f, .097f), .221f * m) +
          pit (plan_position (-.093f, .436f), .167f * m) +
          pit (plan_position (.557f, -.306f), .123f * m);
        return { std::max (-.035f * m, y), fade * proportion[one] };
      }

      struct Lens {
        displacement_t eye;
        direction_t forward;
        degrees_t field;
      };
      Lens camera_mount (const SandPlay& play, aspect_ratio_t aspect) {
        const auto a = std::max (.25f, aspect.numerical_value_in (one));
        const auto d = std::max (2.81f, .85f + 2.45f / a) * m +
                       (play.crew.paired ? .28f * m : meters_t {});
        const auto sight =
          unit_direction (normalized (Vec3 (-.26f, -.58f, -.82f)));
        const auto centre =
          displacement (-.092f * m, spindle (play) + .428f * m, -.038f * m);
        return { centre - along (sight, d), sight, 46.f * u::deg };
      }

      void phase (SandDigger& d, DigStroke next) {
        d.stroke = next;
        d.elapsed = {};
      }
      void dig (SandDigger& d) {
        if (d.stroke != DigStroke::idle || d.load > cubic_meters_t {})
          return;
        d.cut = d.bearing;
        d.dump = false;
        phase (d, DigStroke::approach);
      }
      void empty (SandDigger& d) {
        if (d.stroke == DigStroke::tip || d.stroke == DigStroke::recover)
          return;
        if (d.stroke == DigStroke::idle) {
          if (d.load == cubic_meters_t {})
            return;
          phase (d, DigStroke::swing);
        }
        d.dump = true;
      }
      void bearing (SandPlay& p, plan_position_t at) {
        const auto delta = at - axle;
        // A quick drag can finish before the teeth even reach the sand.
        // Hold the chosen drop until the arm catches up. Moving away to
        // watch the grains should not redirect the scoop.
        if (length (delta) < .09f * m || (p.digger.dump && !p.primary))
          return;
        p.has_cursor = true;
        p.cursor = at;
        auto& d = p.digger;
        d.bearing =
          std::clamp (libm::atan2 (z_of (delta), x_of (delta)), left, right);
        if (p.primary && abs (d.start - d.bearing) > .086f * rad)
          d.dragged = true;
      }

      radians_t move (radians_t& value, radians_t target, radians_t speed) {
        const auto by = std::clamp (target - value, -speed, speed);
        value += by;
        return abs (by);
      }

      radians_t depth_angle (const SandPlay& p,
                             radians_t yaw,
                             radians_t curl,
                             meters_t depth) {
        const auto at = swing (yaw, .792f * m);
        const auto bed = level (p, at) - spindle (p);
        const auto offset = Link { -.048f * m, -.114f * m }.rotated (curl);
        return std::clamp (
          libm::asin (std::clamp (
            scalar_value ((bed - depth - .196f * m - offset.y) / (.479f * m)),
            -.92f,
            .92f)),
          floor_angle,
          high);
      }

      void cut_soil (SandPlay& p, Link from, Link to) {
        auto& d = p.digger;
        const auto at = swing (d.yaw, (to.x + from.x) * .5f);
        const auto drop = level (p, at) - spindle (p) - to.y;
        const auto bite = std::clamp (drop, meters_t {}, .077f * m);
        const auto area = abs (to.x - from.x) * (.157f * m);
        const auto volume = std::min (shovel - d.load, area * bite);
        if (volume > cubic_meters_t {})
          d.load += brush (p, at, volume, true);
      }

      void empty_shovel (SandPlay& p, seconds_t dt) {
        auto& d = p.digger;
        const auto lip = mechanism (d.boom, d.curl).teeth ();
        const auto c = libm::cos (d.yaw), s = libm::sin (d.yaw);
        auto flow = std::min (d.load, 2.05f * litre / sec * dt);
        d.load -= flow;
        d.tipped += flow;
        while (flow > cubic_meters_t {}) {
          const auto serial = ++p.serial;
          const auto scatter = [serial] (int lane) {
            return speck (serial * 11u + lane).numerical_value_in (one) - .5f;
          };
          const auto packet = std::min (flow, .0056f * litre);
          flow -= packet;
          const auto across = scatter (0) * .134f * m;
          const auto radius = lip.x + scatter (1) * .017f * m;
          const auto forward = (-.118f + scatter (2) * .17f) * m / sec;
          const auto side = scatter (3) * .21f * m / sec;
          p.falling.push_back (
            { .at = swing (d.yaw, radius) +
                    plan_displacement (-s * across, c * across),
              .height = spindle (p) + lip.y + .008f * m,
              .vx = forward * c - side * s,
              .vy = -.15f * m / sec,
              .vz = forward * s + side * c,
              .volume = packet,
              .from_spoon = !p.natural });
        }
      }
    }

    SandSkin patch (int i, int j) {
      static const auto profile = [] {
        std::array<SandSkin, width * height_rows> grid {};
        for (int j = -apron; j < rows + apron; ++j)
          for (int i = -apron; i < columns + apron; ++i)
            grid[sample (i, j)] = skin (i, j);
        return grid;
      }();
      return profile[sample (i, j)];
    }

    meters_t spindle (const SandPlay& p) {
      return (p.natural ? .049f : .127f) * m;
    }

    plan_position_t swing (radians_t a, meters_t radius) {
      return axle +
             plan_displacement (radius * libm::cos (a), radius * libm::sin (a));
    }

    Mechanism mechanism (radians_t boom, radians_t curl) {
      // The lower arm and bucket drive a closed four-bar. Find the upper
      // elbow as the intersection of two circles. Their radii are fixed,
      // so every rod keeps its length even at the ends of the stroke.
      const Link pin { .312f * m, .196f * m };
      const auto nose = pin + Link { .47871f * m, {} }.rotated (boom);
      const auto rocker = nose + Link { -.023f * m, .09f * m }.rotated (curl);
      const auto span = rocker - pin;
      const auto d = std::hypot (meters_value (span.x), meters_value (span.y));
      const auto upper = .49142f, lever = .17673f;
      const auto cosine =
        (lever * lever + d * d - upper * upper) / (2.f * lever * d);
      const auto angle = libm::atan2 (span.y, span.x) +
                         std::acos (std::clamp (cosine, -1.f, 1.f)) * rad;
      const auto elbow = pin + Link { lever * m, {} }.rotated (angle);
      const auto bearing = nose + Link { .067f * m, -.051f * m }.rotated (curl);
      // The short lever rocks forward as its pivot travels back toward
      // the saddle. The rider's wrist stays ahead of the ribs at full tip.
      const auto a = (1.6615f * rad - angle) * .58f;
      const auto b = (boom + .14f * rad) * .58f;
      const auto handle =
        pin + Link { .075f * m, -.010f * m }.rotated (boom + .14f * rad);
      return { .pin = pin,
               .elbow = elbow,
               .nose = nose,
               .rocker = rocker,
               .bearing = bearing,
               .handle = { elbow, handle },
               .grip = { elbow + Link { -.022f * m, .171f * m }.rotated (a),
                         handle + Link { .126f * m, .296f * m }.rotated (b) },
               .curl = curl };
    }

    void digger_step (SandPlay& p, seconds_t dt) {
      auto& d = p.digger;
      const auto held = [&] (SandLever key) {
        return int (d.levers[static_cast<unsigned> (key)]);
      };
      const auto t = seconds_value (dt);
      d.elapsed += dt;
      if (p.primary)
        d.held += dt;
      const int turn = held (SandLever::left) - held (SandLever::right);
      const int boom_input = held (SandLever::raise) - held (SandLever::lower);
      d.bearing = std::clamp (d.bearing + turn * 1.63f * t * rad, left, right);
      d.lift =
        std::clamp (d.lift + boom_input * 1.32f * t * rad, floor_angle, high);
      const auto empty_bite = d.load == cubic_meters_t {};
      const auto close = [] (radians_t a, radians_t b) {
        return abs (a - b) < stop;
      };
      using enum DigStroke;
      const auto cutting = d.stroke == approach || d.stroke == lower ||
                           d.stroke == curl ||
                           (d.stroke == lift && d.boom < travel);
      const auto yaw = cutting ? d.cut : d.bearing;
      const auto slew = move (d.yaw, yaw, 2.47f * t * rad);
      const auto old_boom = d.boom, old_curl = d.curl;
      auto raise_to = [&] (radians_t a) {
        move (d.boom, a, 1.98f * t * rad);
        return close (a, d.boom);
      };
      auto curl_to = [&] (radians_t a) {
        move (d.curl, a, 4.52f * t * rad);
        return close (a, d.curl);
      };
      switch (d.stroke) {
      case idle: {
        const auto floor = depth_angle (p, d.yaw, d.curl, .013f * m);
        const auto sweep = slew > radians_t {} && empty_bite;
        raise_to (std::max (d.lift, sweep ? travel : floor));
        curl_to (empty_bite ? radians_t {} : carry);
        break;
      }
      case approach: {
        const bool arm = raise_to (travel);
        if (curl_to (bite) && arm && close (d.cut, d.yaw))
          phase (d, lower);
        break;
      }
      case lower:
        if (raise_to (depth_angle (p, d.cut, bite, .062f * m)))
          phase (d, curl);
        break;
      case curl: {
        const auto from = mechanism (d.boom, d.curl).teeth ();
        const auto done = curl_to (carry);
        const auto to = mechanism (d.boom, d.curl).teeth ();
        cut_soil (p, from, to);
        if (done)
          phase (d, lift);
        break;
      }
      case lift:
        if (raise_to (high)) {
          d.lift = high;
          if (empty_bite)
            d.dump = false;
          phase (d, d.dump ? swing : idle);
        }
        break;
      case swing:
        if (raise_to (high) && close (d.yaw, d.bearing))
          phase (d, tip);
        break;
      case tip:
        curl_to (pour);
        if (d.curl > .54f * rad)
          empty_shovel (p, dt);
        if (d.load <= cubic_meters_t {})
          phase (d, recover);
        break;
      case recover: {
        const auto empty = curl_to ({});
        if (raise_to (travel) && empty) {
          d.dump = false;
          d.lift = travel;
          phase (d, idle);
        }
        break;
      }
      }
      d.idle = (slew > radians_t {} || d.boom != old_boom || d.curl != old_curl)
                 ? seconds_t {}
                 : d.idle + dt;
    }
  }

  void survey (SandPlay& p,
               const KalnaSite& k,
               const std::function<meters_t (plan_position_t)>& ground) {
    using namespace detail;
    p.natural = true;
    const auto tray = frame (k);
    const auto fresh = p.depth.empty ();
    if (fresh)
      p.depth.resize (columns * rows);
    p.turf.resize (width * height_rows);
    for (int j = -apron; j < rows + apron; ++j)
      for (int i = -apron; i < columns + apron; ++i) {
        const auto at = location (i, j);
        const auto world = tray.world (displacement (x_of (at), {}, z_of (at)));
        const auto offset = ground (plan (world)) - y_of (tray.at);
        const auto a = sample (i, j);
        if (i >= 0 && j >= 0 && i < columns && j < rows) {
          auto& depth = p.depth[index (i, j)];
          depth =
            fresh ? offset + patch (i, j).height : depth + offset - p.turf[a];
        }
        p.turf[a] = offset;
      }
  }

  meters_t height (const SandPlay& p, const KalnaSite& k, plan_position_t at) {
    const auto tray = frame (k);
    return y_of (tray.at) +
           detail::level (p,
                          plan (tray.local (at_height (at, {}), {})) +
                            plan_position_t {});
  }

  void mount (SandPlay& p) {
    const bool fresh = p.depth.empty ();
    begin (p);
    if (!p.natural && p.held == SandTool::none) {
      // Make room for both feet. A pail deliberately left within reach
      // of the bucket stays there and can catch the falling sand.
      if (fresh || length (p.bucket.at - detail::axle) < .49f * u::m)
        p.bucket.at = detail::swing (p.crew.aim, detail::catch_radius);
      const auto handle = p.spoon.at - plan_displacement (detail::grip_end, {});
      if (length (p.spoon.at - detail::axle) < .67f * u::m ||
          length (handle - detail::axle) < .62f * u::m) {
        const auto side = z_of (p.bucket.at) > .14f * u::m ? -.55f : .52f;
        p.spoon.at = plan_position (.715f, side);
      }
      detail::rest_tools (p.spoon, p.bucket, p);
    }
    p.digger.riding = true;
    p.digger.levers = {};
    p.digger.bearing = p.digger.yaw;
    p.digger.idle = {};
    p.primary = p.secondary = false;
    p.digger.dragged = false;
    p.digger.held = {};
  }

  void drive (SandPlay& p, SandLever lever, bool down) {
    using namespace detail;
    auto& d = p.digger;
    if (p.crew.catching) {
      if (lever == SandLever::left)
        p.crew.left = down;
      if (lever == SandLever::right)
        p.crew.right = down;
      if (down && lever == SandLever::scoop)
        build_tower (p);
      return;
    }
    if (!d.riding)
      return;
    auto& pressed = d.levers[static_cast<unsigned> (lever)];
    if (pressed == down)
      return;
    pressed = down;
    if (!down)
      return;
    p.has_cursor = false;
    using enum SandLever;
    switch (lever) {
    case left:
    case right:
      d.bearing =
        std::clamp (d.bearing + (lever == left ? .061f : -.061f) * u::rad,
                    detail::left,
                    detail::right);
      break;
    case lower:
    case raise:
      d.lift = std::clamp (
        d.lift + (lever == raise ? .07f : -.07f) * u::rad, floor_angle, high);
      break;
    case scoop:
      if (d.load > cubic_meters_t {})
        empty (d);
      else
        dig (d);
      break;
    case dump:
      if (!p.natural && !p.crew.paired) {
        if (p.castle.towers == 3 || p.bucket.load >= SandCastle::mould) {
          build_tower (p);
          break;
        }
        if (d.load > cubic_meters_t {} && fill_pail (p) &&
            p.castle.trip == seconds_t {}) {
          const auto delta = p.bucket.at - axle;
          d.bearing = std::clamp (libm::atan2 (z_of (delta), x_of (delta)),
                                  detail::left,
                                  detail::right);
          if (!lined_up (p))
            p.bucket.at = swing (d.bearing, catch_radius);
          rest_tools (p.spoon, p.bucket, p);
        }
      }
      empty (d);
      break;
    }
  }

  void aim (SandPlay& p, position_t point, const KalnaSite& k) {
    if (!p.digger.riding)
      return;
    const auto delta = frame (k).local (point, {});
    detail::bearing (p, plan_position (x_of (delta), z_of (delta)));
  }

  void detail::trigger (SandPlay& p, bool primary, bool down) {
    auto& d = p.digger;
    if (!primary) {
      p.secondary = down;
      if (down)
        empty (d);
      return;
    }
    if (down == p.primary)
      return;
    p.primary = down;
    if (down) {
      d.held = {};
      d.start = d.bearing;
      d.dragged = d.load > cubic_meters_t {};
      if (!d.dragged)
        dig (d);
    } else if (d.dragged || d.held >= .33f * u::s)
      empty (d);
  }

  void detail::wheel (SandPlay& p, WheelTravel ticks) {
    auto& d = p.digger;
    d.lift = std::clamp (
      d.lift + ticks.numerical_value_in (one) * .133f * rad, floor_angle, high);
  }

  void
  detail::steer (SandPlay& p, points_t x, points_t y, points_t w, points_t h) {
    const auto lens = camera_mount (p, quantity_cast<aspect_ratio> (w / h));
    const auto fore = direction_value (lens.forward);
    const auto side = normalized (cross (fore, Vec3 (0, 1, 0)));
    const auto up = cross (side, fore);
    const auto falloff =
      2.f * std::tan (.5f * lens.field.numerical_value_in (u::rad));
    const auto ray = fore + side * scalar_value ((x - w / 2) / h) * falloff +
                     up * scalar_value ((h / 2 - y) / h) * falloff;
    if (ray[1] > -.03f)
      return;
    auto ground = spindle (p);
    for (int i = 0; i < 3; ++i) {
      const auto hit =
        lens.eye + displacement (ray) *
                     scalar_value ((y_of (lens.eye) - ground) / (-ray[1] * m));
      const auto at = plan_position (x_of (hit), z_of (hit));
      if (i == 2)
        bearing (p, at);
      else
        ground = level (p, at);
    }
  }

  FrameCameraReading
  digger_camera (const SandPlay& p, const KalnaSite& k, aspect_ratio_t aspect) {
    const auto tray = frame (k);
    const auto lens = detail::camera_mount (p, aspect);
    const auto at = tray.world (lens.eye);
    const auto d = direction_value (lens.forward);
    const auto fore = direction_value (tray.across ()) * d[0] +
                      direction_value (tray.forward) * d[2] + Vec3 (0, d[1], 0);
    const auto view = Mat4::look_at (Vec3 (), fore, Vec3 (0, 1, 0));
    const auto offset = along (tray.across (), x_of (lens.eye)) +
                        along (tray.forward, z_of (lens.eye)) +
                        displacement ({}, y_of (lens.eye), {});
    return { .position = at,
             .forward = unit_direction (fore),
             .view = view * Mat4::translation (-position_value (at)),
             .field_of_view = lens.field,
             .eye_residual = eye_residual (tray.at, offset, at) };
  }

  RigaFrame seat (const SandPlay& p, const KalnaSite& k) {
    using namespace detail;
    const auto tray = frame (k);
    const auto f = direction_value (tray.across ()) * libm::cos (p.digger.yaw) +
                   direction_value (tray.forward) * libm::sin (p.digger.yaw);
    return { tray.world (
               displacement (x_of (axle), spindle (p) + saddle, z_of (axle))),
             unit_direction (f) };
  }

  ObstacleState obstacle_state (const SandPlay& p) {
    // Hand tools hide the digger. While riding it the walker is absent too.
    if (p.active)
      return ObstacleState::playing;
    return p.digger.stroke == DigStroke::idle ? ObstacleState::parked
                                              : ObstacleState::finishing;
  }

  void obstacles (mov::TrunkField& field,
                  std::uint64_t key,
                  const KalnaSite& k,
                  const SandPlay& p) {
    using namespace detail;
    std::vector<mov::SolidBox> boxes;
    if (!p.natural) {
      // The four 80 mm boards in k5_wood surround a walkable mean surface,
      // not the individual columns moved by the spoon and shovel.
      const auto tray = frame (k);
      const auto slab =
        [&] (meters_t x, meters_t z, meters_t w, meters_t d, meters_t top) {
          boxes.push_back (
            { .center = tray.world (displacement (x, top / 2, z)),
              .x_axis = tray.across (),
              .z_axis = tray.forward,
              .half_extents = spatial_extent_in_metres (
                { meters_value (w), meters_value (top / 2), meters_value (d) }),
              .walkable_floor = true });
        };
      slab ({}, {}, half_x, half_z, datum);
      constexpr auto edge = .04f * m, top = .175f * m;
      for (int s : { -1, 1 }) {
        slab (s * (half_x + edge), {}, edge, half_z, top);
        slab ({}, s * (half_z + edge), half_x + 2 * edge, edge, top);
      }
    }
    if (!p.active) {
      const auto pivot = seat (p, k);
      const auto arm = mechanism (p.digger.boom, p.digger.curl);
      // Link x runs along the seat's forward axis. Rotate the boom and
      // scoop in that vertical plane rather than blocking their sweep.
      const auto part =
        [&] (Link at, spatial_extent_t half, radians_t tilt = {}) {
          const auto f = direction_value (pivot.forward), up = Vec3 (0, 1, 0);
          const auto c = libm::cos (tilt), s = libm::sin (tilt);
          boxes.push_back ({
            .center = pivot.world (displacement ({}, at.y - saddle, at.x)),
            .x_axis = pivot.across (),
            .y_axis = unit_direction (up * c - f * s),
            .z_axis = unit_direction (f * c + up * s),
            .half_extents = half,
          });
        };
      part ({ -.015f * m, .17f * m },
            spatial_extent_in_metres ({ .14f, .17f, .14f }));
      const auto grip = std::max (arm.grip[0].y, arm.grip[1].y);
      part ({ .315f * m, (grip + .15f * m) / 2 },
            spatial_extent_in_metres (
              { .112f, meters_value ((grip - .15f * m) / 2), .16f }));
      part (arm.pin + Link { .24f * m, .05f * m }.rotated (p.digger.boom),
            spatial_extent_in_metres ({ .045f, .08f, .24f }),
            p.digger.boom);
      part (arm.bearing,
            spatial_extent_in_metres ({ .08f, .08f, .095f }),
            arm.curl);
    }
    field.set_tile_boxes (key, boxes);
  }

  std::array<position_t, 4> detail::targets (const SandPlay& p,
                                             const KalnaSite& k) {
    const auto frame = seat (p, k);
    const auto arm = mechanism (p.digger.boom, p.digger.curl);
    const auto on_arm = [&] (Link link, meters_t side = {}) {
      return frame.world (displacement (side, link.y - saddle, link.x));
    };
    return { frame.at,
             on_arm (arm.grip[0], -.10f * m),
             on_arm (arm.grip[1], .10f * m),
             on_arm (arm.bucket ({ .821f * m, .083f * m })) };
  }

  AvatarSkeleton rider (const SandPlay& p, const KalnaSite& k) {
    using namespace detail;
    auto rider = seat (p, k);
    rider.at = {};
    const auto& d = p.digger;
    const auto a = mechanism (d.boom, d.curl);
    const auto f = direction_value (rider.forward);
    const auto side = direction_value (rider.across ());
    HoldPose h;
    h.facing = h.sole = rider.forward;
    h.pelvis = rider.world (displacement ({}, .101f * m, -.025f * m));
    h.lean = (.35f + .10f * libm::cos (d.boom + .6f * rad) -
              .10f * std::max (0.f, libm::sin (d.curl)) *
                std::max (0.f, libm::sin (d.boom))) *
             rad;
    h.gaze = f - Vec3 (0, .64f - .22f * libm::sin (d.boom), 0);
    h.wearing_pack = false;
    for (int i = 0; i < 2; ++i) {
      const auto sign = i ? 1.f : -1.f;
      const auto& q = a.grip[i];
      const auto grip =
        rider.world (displacement (sign * .1f * m, q.y - saddle, q.x));
      h.grasp (i,
               grip,
               { .fingers = unit_direction (normalized (f - Vec3 (0, .42f, 0))),
                 .knuckles = unit_direction (side * sign) });
      h.elbow_pole[i] = -f + side * (sign * .79f) - Vec3 (0, .5f, 0);
      h.knee_pole[i] = f + side * (sign * .52f) + Vec3 (0, .32f, 0);
      // Both soles follow the local slope. Sand under the far foot can
      // easily be six centimetres higher as the seat sweeps a mound.
      const auto lateral = sign * .282f * m;
      const auto soil = [&] (meters_t forward) {
        const auto at = swing (d.yaw, forward) +
                        plan_displacement (lateral * libm::sin (d.yaw),
                                           -lateral * libm::cos (d.yaw));
        return level (p, at) - spindle (p) - saddle;
      };
      const auto heel = soil (.205f * m);
      const auto toe = soil (.465f * m);
      const auto pitch = std::clamp (
        libm::atan2 (toe - heel, .26f * m), -.29f * rad, .29f * rad);
      h.foot_pitch[i] = pitch;
      const auto foot = std::max ({ heel + .07f * m * libm::sin (pitch),
                                    toe - .19f * m * libm::sin (pitch),
                                    soil (.275f * m) });
      h.ankle[i] = rider.world (
        displacement (lateral, foot + avatar_size::ankle_height, .275f * m));
    }
    return pose_holding (h);
  }

  AvatarSkeleton
  detail::catcher (const SandPlay& p, const KalnaSite& k, RigaFrame& place) {
    const auto tray = frame (k);
    // Kneel outside the right rail. Follow the pail with the near hand
    // and raise both arms as the last mould comes off.
    place = { tray.world (displacement (1.22f * m, {}, -.05f * m)),
              -tray.across () };
    const RigaFrame body { {}, place.forward };
    const auto front = direction_value (body.forward);
    const auto side = direction_value (body.across ());
    const auto reach = std::clamp (z_of (p.bucket.at), -.38f * m, .38f * m);
    const bool cheer = p.castle.cheer > seconds_t {};
    HoldPose h;
    h.facing = h.sole = place.forward;
    h.wearing_pack = false;
    h.pelvis = body.world (displacement ({}, .42f * m, {}));
    h.lean = (cheer ? -.08f : .48f) * rad;
    h.gaze = front + direction_value (tray.forward) * meters_value (reach) -
             Vec3 (0, cheer ? .35f : .72f, 0);
    for (int i = 0; i < 2; ++i) {
      const auto sign = i ? 1.f : -1.f;
      h.ankle[i] = body.world (
        displacement (sign * .17f * m, avatar_size::ankle_height, -.22f * m));
      h.knee_pole[i] = front + side * (sign * .36f) - Vec3 (0, .32f, 0);
      h.elbow_pole[i] = side * sign - Vec3 (0, .6f, 0);
      h.wrist[i] =
        body.world (cheer ? displacement (sign * .43f * m, 1.39f * m, .12f * m)
                          : displacement (sign * .19f * m, .4f * m, .57f * m)) +
        as_move (along (tray.forward, cheer ? meters_t {} : reach));
    }
    return pose_holding (h);
  }

  void listen (Soundscape& scene, const SandPlay& p, Sound source) {
    if (!p.active && p.falling.empty ())
      return;
    auto& cue = scene.yard;
    cue.source = source;
    constexpr auto full = 1.f * proportion[one];
    const auto& d = p.digger;
    if (!p.falling.empty ())
      cue.grains = full;
    else if (d.riding && d.stroke == DigStroke::curl)
      cue.grains = .89f * full;
    else if (p.held == SandTool::spoon && !p.lifted &&
             length (p.target - p.spoon.at) > .005f * u::m)
      cue.grains = .61f * full;
    if (d.riding) {
      cue.hinge = .27f * full * std::exp (-21.f * seconds_value (d.idle));
      if (d.stroke == DigStroke::curl || d.stroke == DigStroke::recover)
        cue.impact = .38f * full * std::exp (-32.f * seconds_value (d.elapsed));
    }
  }

  std::string_view detail::digger_hint (const SandPlay& p) {
    switch (p.digger.stroke) {
    case DigStroke::approach:
    case DigStroke::lower:
    case DigStroke::curl:
      if (p.crew.paired)
        return "Digging  ·  Your friend moves the pail";
      if (fill_pail (p))
        return "Digging for the castle";
      return "Digging  ·  Drag to the drop spot";
    case DigStroke::lift:
    case DigStroke::swing:
      if (p.crew.paired || fill_pail (p))
        return "Lifting the scoop";
      return "Lifting  ·  Swing the scoop to a new spot";
    case DigStroke::tip:
    case DigStroke::recover:
      return "Pouring sand";
    case DigStroke::idle:
      if (!p.natural && p.castle.towers < 3) {
        if (p.bucket.load >= SandCastle::mould)
          return p.crew.paired ? "Pail ready!  ·  Your friend builds"
                               : "Pail ready!  ·  R to build a tower";
        if (p.digger.load > cubic_meters_t {}) {
          if (p.crew.paired)
            return lined_up (p) ? "Pail in place!  ·  Space to pour"
                                : "Wait for your friend’s pail";
          return fill_pail (p) ? "R to fill the blue pail"
                               : "Aim at the blue pail  ·  Space to tip";
        }
        return "Build a castle  ·  Space to dig";
      }
      if (p.digger.load > cubic_meters_t {})
        return p.primary ? "Release to drop"
                         : "Choose a spot  ·  Click to drop";
      return "Drag to scoop sand  ·  Release to drop";
    }
    return {};
  }
}
