#include <moppe/shared/sand_play.hh>

#include <moppe/shared/riga_sites.hh>
#include <moppe/shared/sand_digger.hh>
#include <moppe/shared/sand_play_detail.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game::sand {
  namespace detail {
    // At the close camera, a ray through the cursor intersects a fixed
    // working plane. The mark below a lifted tool stays at that intersection.
    constexpr auto lens = 44.f * u::deg;
    constexpr auto up = .743145f;
    constexpr auto back = .669131f;
    constexpr auto focus_z = .115f * m;
    constexpr auto focus_y = .162f * m;

    meters_t distance (aspect_ratio_t aspect, bool catching = false) {
      const auto a = std::max (.25f, aspect.numerical_value_in (one));
      return std::max (catching ? 3.38f : 2.56f,
                       .64f + (catching ? 3.92f : 2.92f) / a) *
             m;
    }

    points_t focal (points_t height) {
      return .5f * height / std::tan (.5f * lens.numerical_value_in (u::rad));
    }

    plan_position_t
    on_plane (plan_position_t p, meters_t y, aspect_ratio_t aspect) {
      const auto d = distance (aspect);
      const auto ey = d * up + focus_y, ez = d * back + focus_z;
      const auto t = scalar_value ((ey - datum) / (ey - y));
      return plan_position (x_of (p) * t, ez + (z_of (p) - ez) * t);
    }

    std::pair<points_t, points_t>
    project (plan_position_t at, meters_t y, points_t width, points_t height) {
      const auto d = distance (quantity_cast<aspect_ratio> (width / height));
      const auto z = z_of (at) - focus_z;
      const auto depth = d - (y - focus_y) * up - z * back;
      const auto f = focal (height);
      return { width / 2 + f * scalar_value (x_of (at) / depth),
               height / 2 +
                 f * scalar_value ((z * up - (y - focus_y) * back) / depth) };
    }

    const std::vector<meters_t>& surface (const SandPlay& play) {
      if (!play.depth.empty ())
        return play.depth;
      static const auto fresh = [] {
        std::vector<meters_t> depth (rows * columns);
        for (int j = 0; j < rows; ++j)
          for (int i = 0; i < columns; ++i) {
            const auto p = location (i, j);
            const auto hump = [&] (plan_position_t centre, meters_t radius) {
              const auto d = p - centre;
              const auto t = std::max (
                0.f, 1.f - scalar_value (dot (d, d) / (radius * radius)));
              return t * t;
            };
            const auto noise = speck (index (i, j)).numerical_value_in (one);
            depth[index (i, j)] =
              .121f * m + noise * .006f * m +
              .079f * m * hump (plan_position (-.205f, -.072f), .405f * m) +
              .048f * m * hump (plan_position (.17f, .42f), .312f * m) -
              .042f * m * hump (plan_position (.29f, .24f), .229f * m) +
              .029f * m * hump (plan_position (-.61f, -.53f), .214f * m);
          }
        return depth;
      }();
      return fresh;
    }

    meters_t level (const SandPlay& play, plan_position_t at) {
      const auto& d = surface (play);
      const auto x = std::clamp (
        scalar_value ((x_of (at) + half_x) / cell) - .5f, 0.f, columns - 1.f);
      const auto z = std::clamp (
        scalar_value ((z_of (at) + half_z) / cell) - .5f, 0.f, rows - 1.f);
      const int i = std::min (columns - 2, static_cast<int> (x));
      const int j = std::min (rows - 2, static_cast<int> (z));
      const auto row = [&] (int k) {
        const auto a = d[index (i, k)];
        return a + (d[index (i + 1, k)] - a) * (x - i);
      };
      return row (j) + (row (j + 1) - row (j)) * (z - j);
    }

    SandTool hover (const SandPlay& p) {
      if (!p.has_cursor)
        return SandTool::none;
      const auto& b = p.bucket;
      const auto top = on_plane (b.at, b.height + rim, p.aspect);
      const auto bottom = on_plane (b.at, b.height, p.aspect);
      const auto z = std::clamp (z_of (p.cursor),
                                 std::min (z_of (top), z_of (bottom)),
                                 std::max (z_of (top), z_of (bottom)));
      if (length (p.cursor - plan_position (x_of (top), z)) < .137f * m)
        return SandTool::bucket;
      const auto& s = p.spoon;
      const auto bowl_at = on_plane (s.at, s.height, p.aspect);
      const auto handle = on_plane (s.at - plan_displacement (grip_end, {}),
                                    s.height + .085f * m,
                                    p.aspect);
      const auto span = handle - bowl_at;
      const auto t = std::clamp (
        scalar_value (dot (p.cursor - bowl_at, span) / dot (span, span)),
        0.f,
        1.f);
      if (length (p.cursor - (bowl_at + span * t)) < .067f * m ||
          length (p.cursor - bowl_at) < .121f * m)
        return SandTool::spoon;
      return SandTool::none;
    }

    bool over_pail (const SandPlay& p) {
      const auto lip = p.spoon.at + plan_displacement (.049f * m, {});
      return length (lip - p.bucket.at) < opening;
    }

    // The top of the pail is closer to the camera than the sand. Across
    // its silhouette, carry the pointer's ray up to the open rim. Keep
    // the sideways miss distance so a glancing pour can spill.
    plan_position_t pour_at (const SandPlay& p) {
      // The bowl or the end of the handle can start a scoop. In the
      // air the pointer aims the lip, regardless of the initial grip.
      const auto target = p.cursor - plan_displacement (.049f * m, {});
      const auto& b = p.bucket;
      const auto edge = on_plane (b.at, b.height + rim, p.aspect) - b.at;
      const auto lip = p.cursor;
      if (length (edge) < .001f * m)
        return target;
      const auto t = std::clamp (
        scalar_value (dot (lip - b.at, edge) / dot (edge, edge)), 0.f, 1.f);
      const auto r = length (lip - (b.at + edge * t));
      const auto blend = std::clamp (
        scalar_value ((.182f * m - r) / (.182f * m - opening)), 0.f, 1.f);
      return target - edge * (t * blend);
    }

    meters_t rest (const SandPlay& p, plan_position_t at) {
      // The bowl rests against a slope on its shoulders, not only its keel.
      auto h = level (p, at) + .043f * m;
      for (int sign : { -1, 1 }) {
        const auto side = at + plan_displacement (sign * .052f * m, {});
        h = std::max (h, level (p, side) + .034f * m);
      }
      return h;
    }

    void
    rest_tools (SandUtensil& spoon, SandUtensil& bucket, const SandPlay& p) {
      if (p.held != SandTool::spoon)
        spoon.height = rest (p, spoon.at);
      if (p.held != SandTool::bucket)
        bucket.height = level (p, bucket.at) - .006f * m;
    }

    // One compact patch of columns accepts or gives up a measured volume.
    // Normalize the kernel again at a wall so material never vanishes there.
    cubic_meters_t brush (SandPlay& p,
                          plan_position_t centre,
                          cubic_meters_t amount,
                          bool dig) {
      const int x =
        static_cast<int> (scalar_value ((x_of (centre) + half_x) / cell));
      const int z =
        static_cast<int> (scalar_value ((z_of (centre) + half_z) / cell));
      const auto radius = dig ? .085f * m : .048f * m;
      std::array<std::pair<std::size_t, proportion_t>, 49> cells;
      int count = 0;
      proportion_t sum {};
      for (int j = std::max (0, z - 3); j <= std::min (z + 3, rows - 1); ++j)
        for (int i = std::max (0, x - 3); i <= std::min (x + 3, columns - 1);
             ++i) {
          const auto dist = location (i, j) - centre;
          const auto w =
            1.f - scalar_value (dot (dist, dist) / (radius * radius));
          if (w <= 0.f)
            continue;
          const auto weight = w * proportion[one];
          sum += weight;
          cells[count++] = { index (i, j), weight };
        }
      cubic_meters_t moved {};
      for (int n = 0; n < count; ++n) {
        const auto [k, w] = cells[n];
        auto& d = p.depth[k];
        const auto layer = amount * scalar_value (w / sum) / (cell * cell);
        const auto free = std::max (d - floor (p, k), meters_t {});
        const auto take = dig ? std::min (free, layer) : layer;
        d += dig ? -take : take;
        moved += take * cell * cell;
      }
      p.settling = .22f * u::s;
      return moved;
    }

    // Dry grains slip when neighbouring columns exceed a 34 degree
    // angle of repose. Exchanges only move volume between two cells.
    void settle (SandPlay& p, seconds_t dt) {
      if (p.settling <= seconds_t {})
        return;
      p.settling -= dt;
      const auto slip = [&] (std::size_t a, std::size_t b) {
        auto& left = p.depth[a];
        auto& right = p.depth[b];
        const auto slope = left - right;
        const auto excess = abs (slope) - .675f * cell;
        if (excess > meters_t {}) {
          const auto k = slope > meters_t {} ? a : b;
          const auto available =
            std::max (meters_t {}, p.depth[k] - floor (p, k));
          const auto move = std::min (available, excess * .42f) *
                            (slope > meters_t {} ? 1.f : -1.f);
          left -= move;
          right += move;
        }
      };
      for (int j = 0; j < rows; ++j)
        for (int i = 0; i < columns; ++i) {
          const auto k = index (i, j);
          if (i + 1 < columns)
            slip (k, k + 1);
          if (j + 1 < rows)
            slip (k, k + columns);
        }
      if (!p.natural)
        rest_tools (p.spoon, p.bucket, p);
    }

    void spill (SandPlay& p, SandUtensil& tool, bool spoon, seconds_t dt) {
      // The grains leave the actual moving lip, not a bucket target.
      const auto theta = tool.tip;
      const auto c = libm::cos (theta), s = libm::sin (theta);
      const auto x = spoon ? bowl : opening;
      const auto y = spoon ? .018f * m : rim;
      const int sign = spoon ? 1 : -1;
      const auto lip = tool.at + plan_displacement (sign * (x * c + y * s), {});
      const auto h = tool.height + y * c - x * s;
      const auto flux = (spoon ? 1.68f : 2.75f) * litre / u::s;
      auto flow = std::min (tool.load, flux * dt);
      tool.load -= flow;
      while (flow > cubic_meters_t {}) {
        const auto seed = ++p.serial;
        const auto scatter = [seed] (int lane) {
          return speck (seed * 7u + lane).numerical_value_in (one) - .5f;
        };
        const auto packet = std::min (flow, .0045f * litre);
        flow -= packet;
        p.falling.push_back ({
          .at = lip + plan_displacement (scatter (0) * .014f * m,
                                         scatter (1) * .06f * m),
          .height = h,
          // In the pail the sand slides along the tipped wall before
          // leaving it. A shallow spoon empties nearly straight down.
          .vx = (scatter (2) * .15f + (spoon ? .048f : -.32f)) * m / u::s,
          .vy = (scatter (3) * .12f - .15f) * m / u::s,
          .vz = scatter (4) * .11f * m / u::s,
          .volume = packet,
          .from_spoon = spoon,
        });
      }
    }

    void fall (SandPlay& p, seconds_t dt) {
      auto& b = p.bucket;
      const auto landed = [&] (SandGrains& g) {
        const auto before = g.height;
        g.vy -= 9.81f * m / (u::s * u::s) * dt;
        g.height += g.vy * dt;
        g.at += plan_displacement (g.vx * dt, g.vz * dt);
        // Confine the grains to the inside faces of the timber rim.
        g.at = plan_position (std::clamp (x_of (g.at), -half_x, half_x),
                              std::clamp (z_of (g.at), -half_z, half_z));
        if (g.from_spoon && b.tip < .18f * u::rad && before > b.height + rim &&
            g.height <= b.height + rim && length (g.at - b.at) < opening) {
          if (p.crew.catching || p.crew.watching)
            return true;
          const auto caught = std::min (g.volume, capacity - b.load);
          b.load += caught;
          g.volume -= caught;
          if (g.volume <= cubic_meters_t {})
            return true;
          // A full pail sheds the excess over its rim.
          g.at = b.at + plan_displacement (-.128f * m, {});
          g.vx = -.16f * m / u::s;
        }
        if (g.height > level (p, g.at))
          return false;
        if (!p.crew.catching && !p.crew.watching)
          brush (p, g.at, g.volume, false);
        return true;
      };
      std::size_t kept = 0;
      for (auto& g : p.falling)
        if (!landed (g))
          p.falling[kept++] = g;
      p.falling.resize (kept);
    }

    plan_position_t
    inside (plan_position_t at, bool spoon, bool lifted = false) {
      // A raised handle can pass over the timber rail so the lip can
      // reach a pail in the far corner. Set it back down inside the rim.
      const auto left = (spoon ? (lifted ? .102f : .40f) : .155f) * m;
      return plan_position (
        std::clamp (x_of (at), -half_x + left, half_x - .143f * m),
        std::clamp (z_of (at), -half_z + .135f * m, half_z - .135f * m));
    }

    // The spoon can pass over the pail, but cannot come to rest inside
    // it. Keep its long handle clear when setting either utensil down.
    plan_position_t
    landing (const SandPlay& play, plan_position_t at, bool spoon) {
      at = inside (at, spoon);
      const auto s = spoon ? at : play.spoon.at;
      const auto b = spoon ? play.bucket.at : at;
      const auto dx = x_of (s) - x_of (b);
      const auto dz = z_of (s) - z_of (b);
      if (abs (dz) > .212f * m || dx < -.239f * m || dx > .52f * m)
        return at;
      const auto side = spoon ? x_of (b) - .249f * m : x_of (s) + .249f * m;
      const auto next = plan_position (side, z_of (at));
      if (inside (next, spoon) == next)
        return next;
      const auto other = z_of (spoon ? b : s);
      return plan_position (x_of (at),
                            other + (other > meters_t {} ? -.25f : .25f) * m);
    }

    void manipulate (SandPlay& p, seconds_t dt) {
      const bool spoon = p.held == SandTool::spoon;
      auto& tool = spoon ? p.spoon : p.bucket;
      const bool loaded = tool.load > cubic_meters_t {};
      if (spoon && p.lifted && !p.releasing)
        p.target = inside (pour_at (p), true, true);
      // A quick drag can start and finish between two physics ticks.
      // Complete the stroke before setting the utensil back down.
      const bool stroke =
        spoon && !p.lifted && length (p.target - tool.at) > .001f * m;
      const bool replacing = p.releasing && !stroke && (!spoon || !loaded);
      const auto goal = replacing ? landing (p, p.target, spoon) : p.target;
      const auto delta = goal - tool.at;
      const auto dist = length (delta);
      const auto reach = 2.45f * m / u::s * dt;
      const auto move = std::min (dist, reach);
      if (dist > reach)
        tool.at += delta * scalar_value (reach / dist);
      else
        tool.at = goal;
      p.still = !loaded || move > .00001f * m ? seconds_t {} : p.still + dt;
      const auto soil = level (p, tool.at);
      const bool near = spoon && length (tool.at - p.bucket.at) < .247f * m;
      if (near || p.secondary || !spoon || (p.releasing && loaded && !stroke))
        p.lifted = true;
      if (spoon && !p.lifted && !replacing && move > meters_t {}) {
        // The size of the bite depends on distance drawn through sand.
        // Pulling through an empty trough or sitting still collects nothing.
        const auto bite = std::min (scoop - tool.load, move * .0039f * m * m);
        tool.load += brush (p, tool.at, bite, true);
      }
      if (spoon && (tool.load >= scoop * .995f ||
                    (tool.load > scoop * .035f && p.still > .14f * u::s)))
        p.lifted = true;

      const auto floor = spoon ? rest (p, tool.at) : soil - .006f * m;
      const bool down = replacing && dist < .029f * m;
      const auto high = (spoon ? .57f : p.secondary ? .67f : .55f) * m + p.lift;
      const auto clear =
        near ? p.bucket.height + rim + .158f * m : soil + .229f * m;
      const auto lift = std::max (high, clear);
      const auto aim = p.lifted ? lift : soil - .013f * m;
      if (down && tool.tip < .18f * u::rad) {
        tool.fall += 8.f * m / (u::s * u::s) * dt;
        tool.height = std::max (floor, tool.height - dt * tool.fall);
      } else {
        const auto change = 1.84f * m / u::s * dt;
        tool.height += std::clamp (aim - tool.height, -change, change);
        tool.fall = {};
      }
      const bool pour =
        p.secondary || (p.releasing && spoon && loaded && dist < .025f * m);
      const auto tip = pour && tool.height >= clear - .012f * m
                         ? (spoon ? 1.20f : 1.90f) * u::rad
                         : radians_t {};
      const auto turn = 6.5f * u::rad / u::s * dt;
      tool.tip += std::clamp (tip - tool.tip, -turn, turn);
      if (loaded && tool.tip > (spoon ? .79f : 1.48f) * u::rad)
        spill (p, tool, spoon, dt);
      if (down && tool.height <= floor && tool.tip == radians_t {}) {
        tool.fall = {};
        p.held = SandTool::none;
        p.releasing = false;
      }
    }
  }

  RigaFrame frame (const KalnaSite& k) {
    constexpr auto angle = .177f * u::rad;
    const auto f = direction_value (k.sand.forward) * libm::cos (angle) +
                   direction_value (k.sand.across ()) * libm::sin (angle);
    return { k.sand.at, unit_direction (f) };
  }

  FrameCameraReading
  camera (const KalnaSite& k, aspect_ratio_t aspect, bool catching) {
    using namespace detail;
    const auto tray = frame (k);
    const auto look = unit_direction (
      normalized (-back * direction_value (tray.forward) - Vec3 (0, up, 0)));
    const auto d = distance (aspect, catching);
    const auto offset = along (tray.forward, focus_z + d * back) +
                        displacement ({}, focus_y + up * d, {});
    const auto at = tray.at + quantity_cast<isq::position_vector> (offset);
    const auto rotation =
      Mat4::look_at (Vec3 (), direction_value (look), Vec3 (0, 1, 0));
    return { .position = at,
             .forward = look,
             .view = rotation * Mat4::translation (-position_value (at)),
             .field_of_view = lens,
             .eye_residual = eye_residual (tray.at, offset, at) };
  }

  void build_tower (SandPlay& p) {
    auto& c = p.castle;
    if (c.trip > seconds_t {} || c.cheer > seconds_t {} ||
        p.held != SandTool::none)
      return;
    if (c.towers < 3 && p.bucket.load < SandCastle::mould) {
      if (p.crew.catching)
        p.crew.aim = p.digger.bearing;
      return;
    }
    if (p.crew.catching) {
      ++p.crew.deliveries;
      return;
    }
    if (c.towers == 3) {
      // Knock the towers back into the pit without erasing any other work.
      for (int i = 0; i < 3; ++i)
        detail::brush (p, detail::tower (i), SandCastle::mould, false);
      c = {};
      return;
    }
    c.dock = p.bucket.at;
    c.trip = detail::journey;
  }

  void begin (SandPlay& p) {
    if (p.depth.empty ()) {
      p.depth = detail::surface (p);
      detail::rest_tools (p.spoon, p.bucket, p);
    }
    p.active = true;
    p.digger.riding = false;
    p.demo_time = {};
    p.has_cursor = false;
  }

  void end (SandPlay& p) {
    auto& outing = p.country;
    if (outing.active) {
      outing.active = outing.visitor = outing.driving = false;
      outing.yielding = outing.wide = false;
      outing.left = outing.right = outing.go = outing.back = false;
      outing.count = 0;
      outing.course.lifting = outing.course.hose = false;
      p.digger = p.parked;
    }
    p.active = p.primary = p.secondary = p.has_cursor = false;
    p.crew = {};
    p.releasing = p.held != SandTool::none;
    p.digger.riding = false;
    p.digger.levers = {};
    p.digger.dragged = false;
  }

  void pointer (
    SandPlay& p, points_t x, points_t y, points_t width, points_t height) {
    using namespace detail;
    if (!p.active || width < 1.f * u::pt || height < 1.f * u::pt)
      return;
    p.aspect = quantity_cast<aspect_ratio> (width / height);
    if (p.digger.riding)
      return detail::steer (p, x, y, width, height);
    const auto d = distance (p.aspect, p.crew.catching);
    const auto f = focal (height);
    const auto dx = scalar_value ((x - width / 2) / f);
    const auto dy = scalar_value ((height / 2 - y) / f);
    const auto t = (focus_y + d * up - datum) / std::max (.1f, up - back * dy);
    p.cursor =
      plan_position (dx * t, focus_z + d * back - t * (back + dy * up));
    p.has_cursor = true;
    if (p.crew.catching && p.primary) {
      const auto delta = p.cursor - axle;
      p.crew.aim =
        std::clamp (libm::atan2 (z_of (delta), x_of (delta)), left, right);
    }
    if (p.held != SandTool::none && !p.releasing) {
      const bool spoon = p.held == SandTool::spoon;
      p.target = inside (
        spoon && p.lifted ? pour_at (p) : p.cursor + p.grip, spoon, p.lifted);
    }
  }

  void button (SandPlay& p, bool primary, bool down) {
    if (p.digger.riding)
      return detail::trigger (p, primary, down);
    if (p.crew.catching) {
      p.primary = primary && down;
      if (p.primary) {
        const auto delta = p.cursor - detail::axle;
        p.crew.aim = std::clamp (libm::atan2 (z_of (delta), x_of (delta)),
                                 detail::left,
                                 detail::right);
      } else if (!primary && down)
        build_tower (p);
      return;
    }
    if (p.castle.trip > seconds_t {})
      return;
    if (!p.active || p.releasing)
      return;
    if (down && p.held == SandTool::none) {
      p.held = detail::hover (p);
      if (p.held == SandTool::none)
        return;
      const auto& tool = p.held == SandTool::spoon ? p.spoon : p.bucket;
      p.target = tool.at;
      p.grip = tool.at - p.cursor;
      p.lift = {};
      p.lifted = false;
      p.still = {};
    }
    (primary ? p.primary : p.secondary) = down;
    if (!p.primary && !p.secondary) {
      if (p.held == SandTool::spoon &&
          (p.spoon.load > cubic_meters_t {} ||
           length (p.target - p.spoon.at) > .01f * u::m))
        p.target = detail::inside (detail::pour_at (p), true, true);
      p.releasing = p.held != SandTool::none;
    }
  }

  void scroll (SandPlay& p, WheelTravel ticks) {
    if (p.digger.riding)
      return detail::wheel (p, ticks);
    if (!p.active || p.held == SandTool::none || p.releasing)
      return;
    p.lift = std::clamp (p.lift + ticks.numerical_value_in (one) * .045f * u::m,
                         -.19f * u::m,
                         .23f * u::m);
    p.lifted = ticks > WheelTravel {} || p.lifted;
  }

  void step (SandPlay& p, seconds_t dt) {
    if ((p.crew.catching || p.crew.watching) && !p.country.active) {
      auto& crew = p.crew;
      const auto turn = int (crew.left) - int (crew.right);
      crew.aim = std::clamp (crew.aim + turn * 1.63f * u::rad / u::s * dt,
                             detail::left,
                             detail::right);
      // Recreate the stream from the moving lip. Only the driver settles
      // grains into the shared bed and credits the pail.
      if (p.digger.stroke == DigStroke::tip) {
        const auto pose = p.digger;
        detail::digger_step (p, std::min (dt, .05f * u::s));
        p.digger = pose;
      }
      detail::fall (p, dt);
      return;
    }
    const bool moving = p.digger.riding || p.digger.stroke != DigStroke::idle;
    if (dt <= seconds_t {} ||
        (!moving && p.castle.trip <= seconds_t {} && p.held == SandTool::none &&
         p.falling.empty () && p.settling <= seconds_t {}))
      return;
    // Bound a single cut to less than the column width even on a slow frame.
    const auto duration = std::min (dt, .25f * u::s);
    const int count = std::max (
      1, static_cast<int> (std::ceil (seconds_value (duration) * 120.f)));
    for (int i = 0; i < count; ++i) {
      const auto h = duration / count;
      if (p.country.active) {
        country::step (p, h);
        continue;
      }
      if (moving)
        detail::digger_step (p, h);
      if (p.held != SandTool::none)
        detail::manipulate (p, h);
      detail::fall (p, h);
      detail::settle (p, h);
      auto& b = p.bucket;
      auto& c = p.castle;
      c.cheer = std::max (seconds_t {}, c.cheer - h);
      if (c.trip > seconds_t {}) {
        const auto half = detail::journey / 2;
        const bool returning = c.trip <= half;
        const auto site = detail::tower (c.towers - int (returning));
        c.trip = std::max (seconds_t {}, c.trip - h);
        const auto t = 1.f - scalar_value (abs (c.trip - half) / half);
        b.at = c.dock + (site - c.dock) * std::clamp (1.5f * t, 0.f, 1.f);
        b.height =
          detail::level (p, b.at) + .44f * u::m * std::min (1.f, t * 4.f);
        b.tip = PI * u::rad * std::clamp (3.f * t - 2.f, 0.f, 1.f);
        if (!returning && c.trip <= half) {
          b.load -= SandCastle::mould;
          ++c.towers;
          if (c.towers == 3)
            c.cheer = 3.f * u::s;
          // Leave the last hole clear. The next bite starts on fresh sand.
          if (c.towers < 3 && p.digger.stroke == DigStroke::idle &&
              p.digger.load == cubic_meters_t {} && !p.primary)
            p.digger.bearing = (c.towers == 1 ? 1.02f : .06f) * u::rad;
        }
      } else if (p.crew.paired) {
        const auto goal = detail::swing (p.crew.aim, detail::catch_radius);
        const auto delta = goal - b.at;
        const auto reach = 2.4f * u::m / u::s * h;
        if (length (delta) > reach)
          b.at += delta * scalar_value (reach / length (delta));
        else
          b.at = goal;
        b.height = detail::level (p, b.at);
      }
    }
  }

  std::string_view hint (const SandPlay& p) {
    if (p.castle.cheer > seconds_t {} && (p.crew.paired || p.digger.riding))
      return p.crew.paired ? "We built a castle!" : "Castle complete!";
    if (p.castle.trip > seconds_t {})
      return "Building a tower!";
    if (p.castle.towers == 3 && (p.crew.paired || p.digger.riding))
      return p.crew.catching ? "Castle complete!  ·  Space to knock it down"
             : p.crew.paired ? "Castle complete!  ·  Tab to trade places"
                             : "Castle complete!  ·  R to knock it down";
    if (p.crew.catching) {
      if (p.bucket.load >= SandCastle::mould)
        return "Pail ready  ·  Space to build a tower";
      return detail::lined_up (p)
               ? "Pail in place!  ·  Wait for the pour"
               : "Pail  ·  A / D to slide  ·  Space to line up";
    }
    if (p.digger.riding)
      return detail::digger_hint (p);
    if (p.held == SandTool::bucket)
      return "Drag to carry   ·   Hold right to tip   ·   Scroll to lift";
    if (p.held == SandTool::spoon) {
      if (p.releasing)
        return "Pouring sand";
      if (p.lifted)
        return detail::over_pail (p)
                 ? "Release to fill the bucket"
                 : "Move over the bucket   ·   Release to pour";
      return "Draw the spoon through sand   ·   Pause to lift";
    }
    if (detail::hover (p) == SandTool::bucket)
      return "Drag the bucket to move it   ·   Hold right to tip";
    return "Drag the spoon through sand   ·   Release over the bucket";
  }

  void demo (SandPlay& p, seconds_t elapsed, points_t width, points_t height) {
    // All coordinates are hand destinations. No grains, fill state or
    // tool transforms are authored by the recording.
    const auto mark = [&] (seconds_t t) {
      return p.demo_time < t && elapsed >= t;
    };
    const auto move = [&] (plan_position_t a,
                           plan_position_t b,
                           seconds_t t,
                           seconds_t length) {
      auto u = std::clamp (scalar_value ((elapsed - t) / length), 0.f, 1.f);
      return a + (b - a) * (u * u * (3.f - 2.f * u));
    };
    const auto aim = [&] (plan_position_t point) {
      const auto [x, y] = detail::project (point, detail::datum, width, height);
      pointer (p, x, y, width, height);
    };
    constexpr auto s = u::s;
    const auto pail = plan_position (.43f, -.16f);
    const auto above = pail;
    const auto first = plan_position (-.39f, -.06f);
    const auto second = plan_position (.181f, -.16f);
    if (elapsed < 8.65f * s) {
      const auto repeat = elapsed > 4.38f * s;
      const auto t = repeat ? 4.8f * s : .68f * s;
      const auto start = repeat ? second : first;
      const auto cut =
        repeat ? plan_position (-.19f, .145f) : plan_position (-.09f, -.045f);
      aim (elapsed < t + 1.06f * s
             ? move (start, cut, t + .13f * s, .73f * s)
             : move (cut, above, t + 1.06f * s, 1.07f * s));
      if (mark (t))
        button (p, true, true);
      if (mark (t + 1.52f * s))
        scroll (p, 2.f * wheel_travel[one]);
      if (mark (t + 2.34f * s))
        button (p, true, false);
    } else {
      const auto out = plan_position (.37f, .315f);
      aim (elapsed < 11.6f * s
             ? move (pail, out, 9.10f * s, .96f * s)
             : move (out, plan_position (.594f, .14f), 11.6f * s, .83f * s));
      if (mark (8.95f * s))
        button (p, true, true);
      if (mark (9.74f * s))
        scroll (p, 2.f * wheel_travel[one]);
      if (mark (10.13f * s))
        button (p, false, true);
      if (mark (11.26f * s))
        button (p, false, false);
      if (mark (12.50f * s))
        button (p, true, false);
    }
    p.demo_time = elapsed;
  }
}
