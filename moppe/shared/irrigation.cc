#include <moppe/shared/irrigation_audio.hh>
#include <moppe/shared/irrigation_detail.hh>

#include <moppe/shared/walker.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game::irrigation {
  using namespace detail;

  namespace {
    // At a fixture, approach from the same side as the operator. Short
    // allowances for the last stride also work across a periodic seam.
    meters_t distance (position_t a, position_t b, plan_extent_t period) {
      return terrain::torus_offset (plan (a), plan (b), period).magnitude ();
    }

    meters_t resting_height (const Irrigation& p) {
      return (p.fitting ? .17f : .29f) * m;
    }

    bool reachable (const Target& t, position_t feet, plan_extent_t period) {
      const auto rack = t.control.action == Action::take_coil ||
                        t.control.action == Action::stow;
      // The upright lid is picked at its far edge. Moving that edge
      // away during opening must not withdraw Close from the walker
      // who just lifted it or turned the valve underneath.
      const auto limit = rack                                    ? .96f * m
                         : t.control.action == Action::lower_lid ? 1.42f * m
                                                                 : 1.15f * m;
      return abs (y_of (t.stand) - y_of (feet)) < .61f * m &&
             distance (feet, t.stand, period) < (rack ? .57f : .89f) * m &&
             distance (feet, t.at, period) < limit;
    }

    // A real coupling and outlet share one tap. Left loose, the hose
    // never blocks an open tap. With the nozzle attached its trigger
    // closes the line and leaves other taps working.
    void change (Irrigation& p, const Waterworks& w) {
      const auto& t = *p.gesture;
      const auto i = t.control.tap;
      switch (t.control.action) {
      case Action::raise_lid:
      case Action::lower_lid:
        p.lid_open = t.control.action == Action::raise_lid;
        break;
      case Action::supply_on:
      case Action::supply_off:
        p.supply_open = t.control.action == Action::supply_on;
        break;
      case Action::take_coil:
      case Action::pick_up:
        p.hose = Place::hand;
        break;
      case Action::stow:
        p.hose = Place::rack;
        p.grip = w.rack;
        break;
      case Action::connect:
        p.fitting = i;
        break;
      case Action::disconnect:
        p.fitting.reset ();
        p.paid_out = {};
        p.nodes.clear ();
        break;
      case Action::tap_on:
      case Action::tap_off:
        p.tap_open[i] = t.control.action == Action::tap_on;
        break;
      case Action::put_down:
        p.hose = Place::ground;
        p.grip.at = t.at;
        p.aim = p.grip.forward;
        break;
      case Action::wash:
        p.washed = true;
        break;
      case Action::drain:
      case Action::plug:
        p.drain_open = t.control.action == Action::drain;
        break;
      }
    }

    void
    advance (proportion_t& value, bool open, seconds_t dt, seconds_t duration) {
      const auto amount = scalar_value (dt / duration) * full;
      value = open ? std::min (full, value + amount)
                   : std::max (proportion_t {}, value - amount);
    }

    void controls (Irrigation& p,
                   const Waterworks& w,
                   position_t feet,
                   plan_extent_t period,
                   seconds_t dt) {
      if (p.gesture) {
        const auto time = duration (p.gesture->control.action);
        const auto touch = .39f * time;
        if (p.elapsed < touch &&
            distance (feet, p.gesture->stand, period) > 1.32f * m) {
          p.gesture.reset ();
        } else {
          if (p.elapsed < touch && p.elapsed + dt >= touch)
            change (p, w);
          p.elapsed += dt;
          if (p.elapsed >= time)
            p.gesture.reset ();
        }
      }
      advance (p.lid, p.lid_open, dt, .31f * u::s);
      advance (p.valve, p.supply_open, dt, .38f * u::s);
      advance (p.pressure, p.supply_open, dt, .55f * u::s);
      for (std::size_t i = 0; i < p.handles.size (); ++i)
        advance (p.handles[i], p.tap_open[i], dt, .21f * u::s);
    }
  }

  Targets targets (const Irrigation& p, const Waterworks& w, bool rack_access) {
    Targets out;
    if (!w.installed () || p.gesture)
      return out;
    const auto add = [&] (Action action,
                          position_t at,
                          position_t stand,
                          meters_t radius,
                          unsigned tap = 0) {
      out.push_back ({ { action, tap }, at, stand, radius });
    };

    const auto storage = w.service.street_main
                           ? offset (w.rack, {}, -1.233f * m, .5f * m)
                           : offset (w.rack, {}, -.748f * m, .715f * m);
    if (rack_access && !p.fitting && p.hose != Place::ground)
      add (p.carrying () ? Action::stow : Action::take_coil,
           w.rack.at,
           storage,
           .365f * m);

    if (p.hose == Place::ground) {
      const auto y = y_of (p.grip.at) - resting_height (p);
      add (Action::pick_up,
           p.grip.at,
           height (offset (p.grip, {}, {}, -.52f * m), y),
           .31f * m);
    }

    if (w.service.street_main) {
      const auto kneel = offset (w.well, {}, {}, .525f * m);
      if (p.lid_open) {
        add (p.supply_open ? Action::supply_off : Action::supply_on,
             w.valve,
             kneel,
             .19f * m);
        add (Action::lower_lid,
             offset (w.well, {}, .25f * m, -.27f * m),
             kneel,
             .19f * m);
      } else {
        add (Action::raise_lid, w.well.at, kneel, .28f * m);
      }
    }

    for (unsigned i = 0; i < w.taps ().size (); ++i) {
      const auto& tap = w.taps ()[i];
      const auto kitchen = i == w.service.sink;
      const auto forward = z_of (tap.base.local (tap.spout, {}));
      const auto stance = w.service.street_main ? .4f * m : .6f * m;
      const auto stand =
        offset (tap.base, {}, {}, kitchen ? 1.125f * m : forward + stance);
      if (!kitchen && p.carrying () && !p.fitting)
        add (Action::connect, tap.spout, stand, .16f * m, i);
      add (p.tap_open[i] ? Action::tap_off : Action::tap_on,
           tap.handle,
           stand,
           .16f * m,
           i);
      if (p.armed () && p.fitting == i)
        add (Action::disconnect, coupling (tap), stand, .135f * m, i);
      if (!kitchen || p.carrying ())
        continue;
      if (!p.washed && p.water_in_tub >= rinse)
        add (Action::wash,
             offset (w.basin, -.073f * m, -.07f * m, {}),
             stand,
             .162f * m);
      if (p.water_in_tub > cubic_meters_t {} || p.drain_open)
        add (p.drain_open ? Action::plug : Action::drain,
             drain_outlet (w),
             stand,
             .117f * m);
    }
    return out;
  }

  Offers offers (const Irrigation& p,
                 const Waterworks& w,
                 position_t feet,
                 plan_extent_t period,
                 bool rack_access) {
    Offers near;
    if (p.gesture)
      return near;
    // A few reachable controls, usually all on one fixture. Insert in
    // range order, keeping equal ranges in fixture order (valve before
    // lid, tap before tub, disconnect last). Compute each range once.
    std::array<meters_t, max_targets> range;
    for (const auto& target : targets (p, w, rack_access)) {
      if (!reachable (target, feet, period))
        continue;
      auto i = near.size ();
      const auto d = distance (feet, target.stand, period);
      near.push_back (target.control);
      while (i && d < range[i - 1]) {
        range[i] = range[i - 1];
        near[i] = near[i - 1];
        --i;
      }
      range[i] = d;
      near[i] = target.control;
    }
    if (p.carrying ())
      near.push_back ({ Action::put_down });
    return near;
  }

  std::optional<Control> offer (const Irrigation& p,
                                const Waterworks& w,
                                position_t feet,
                                plan_extent_t period,
                                bool rack_access) {
    const auto list = offers (p, w, feet, period, rack_access);
    return list.empty () ? std::nullopt : std::optional (list.front ());
  }

  bool perform (Irrigation& p,
                const Waterworks& w,
                Control control,
                position_t feet,
                plan_extent_t period,
                bool rack_access) {
    if (p.gesture)
      return false;
    if (control == Control { Action::put_down } && p.carrying ()) {
      const auto at = offset (
        { feet, p.grip.forward }, .19f * m, resting_height (p), .49f * m);
      p.gesture = Target { control, at, feet, {} };
    } else {
      for (const auto& t : targets (p, w, rack_access)) {
        if (t.control == control && reachable (t, feet, period)) {
          p.gesture = t;
          break;
        }
      }
      if (!p.gesture)
        return false;
    }
    p.elapsed = {};
    p.spraying = false;
    return true;
  }

  void leave (Irrigation& p) {
    p.gesture.reset ();
    p.spraying = false;
    if (p.carrying ()) {
      p.hose = Place::rack;
      p.fitting.reset ();
      p.nodes.clear ();
      p.paid_out = {};
    }
  }

  void tether (Walker& walker,
               const Irrigation& p,
               const Waterworks& w,
               plan_extent_t period) {
    if (p.armed ()) {
      const auto supply = terrain::nearest_image (
        w.taps ()[*p.fitting].spout, walker.position (), period);
      // Tension first resists the next stride. A runner also needs
      // braking room for the velocity they already have. Project only
      // that component so walking around the tap remains unrestricted.
      const auto reach = w.service.reach ();
      const auto radial =
        delta (walker.position (), height (supply, y_of (walker.position ())));
      const auto radius = radial.magnitude ();
      auto braking = meters_t {};
      if (radius > reach - 3.f * m) {
        const auto out = displacement_value (radial) / meters_value (radius);
        const auto away =
          dot (velocity_value (walker.velocity ()), out) * m / u::s;
        if (away > speed_t {}) {
          constexpr auto deceleration = 12.5f * m / u::s / u::s;
          braking = away * away / (2.f * deceleration);
          if (radius >= reach) {
            // A jump can arrive with forward momentum even when the
            // stick has let go. Catch that last impulse at full payout.
            auto state = walker.state ();
            state.body.velocity -= velocity (out * speed_value (away));
            walker.restore (state);
            braking = {};
          }
        }
      }
      walker.tether (supply, {}, reach - std::min (2.9f * m, braking));
    }
  }

  namespace {
    const auto up = unit_direction (Vec3 (0, 1, 0));
    const auto east = unit_direction (Vec3 (1, 0, 0));

    direction_t level (const displacement_t& d, direction_t fallback) {
      const auto flat = displacement (x_of (d), {}, z_of (d));
      return length2 (displacement_value (flat)) < .001f ? fallback
                                                         : direction_of (flat);
    }

    direction_t elevate (direction_t facing, radians_t pitch) {
      return unit_direction (direction_value (facing) * libm::cos (pitch) +
                             Vec3 (0, libm::sin (pitch), 0));
    }

    // Solve the low arc. Beyond maximum range the stream still leaves
    // the nozzle at its true velocity and falls short of the cursor.
    direction_t
    shoot (position_t from, position_t to, direction_t facing, speed_t speed) {
      const auto d = delta (to, from);
      const auto range = std::max (.04f * m, plan (d).magnitude ());
      const auto slope = scalar_value (y_of (d) / range);
      const auto fall =
        scalar_value (standard_gravity * range / (speed * speed));
      const auto root =
        std::sqrt (std::max (0.f, 1.f - fall * (fall + 2.f * slope)));
      const auto tangent = root == 0.f
                             ? std::tan (PI * .25f + std::atan (slope) * .5f)
                             : (fall + 2.f * slope) / (1.f + root);
      return elevate (level (d, facing),
                      std::clamp (std::atan (tangent), -1.32f, 1.21f) * u::rad);
    }

    speed_t jet_speed (const Irrigation& p) {
      const auto pressure = p.pressure.numerical_value_in (one);
      return (7.4f + 3.2f * pressure) * m / u::s;
    }

    void grip (Irrigation& p,
               const Waterworks& w,
               position_t feet,
               direction_t facing,
               const Input& input,
               WaterGround ground,
               plan_extent_t period) {
      if (p.hose == Place::rack) {
        p.grip = w.rack;
        return;
      }
      if (p.armed ()) {
        feet =
          terrain::nearest_image (feet, w.taps ()[*p.fitting].spout, period);
        if (distance (feet, w.taps ()[*p.fitting].spout, period) >
            w.service.hose_length) {
          // A teleport bypassed normal locomotion. Drop at the last
          // reachable point rather than drawing a line across the map.
          p.hose = Place::ground;
          p.gesture.reset ();
          p.aim = p.grip.forward;
        }
      }
      if (p.hose == Place::ground) {
        p.grip.at =
          height (p.grip.at, ground (plan (p.grip.at)) + resting_height (p));
        return;
      }
      const auto target =
        input.aim ? terrain::nearest_image (*input.aim, feet, period) : feet;
      const auto forward =
        p.armed () ? level (delta (target, feet), facing) : facing;
      const RigaFrame person { feet, forward };
      p.grip.forward = forward;
      p.grip.at = p.armed () ? offset (person, .081f * m, 1.157f * m, .412f * m)
                             : offset (person, {}, 1.023f * m, .446f * m);
      if (p.gesture) {
        // Lift the equipment from the contact point and set it back
        // down along the same short path. Keep the tool in both hands.
        const auto a = p.gesture->control.action;
        const auto t = scalar_value (p.elapsed / duration (a));
        const auto take = a == Action::pick_up || a == Action::take_coil;
        const auto put = a == Action::put_down || a == Action::stow;
        const auto couple = a == Action::connect || a == Action::disconnect;
        if (take || put || couple) {
          auto to = terrain::nearest_image (p.gesture->at, feet, period);
          const auto reach =
            smoothstep (0, .39f, t) * (1.f - smoothstep (.39f, .85f, t));
          if (couple)
            to = moved (to, along (forward, -.19f * m));
          p.grip.at = moved (p.grip.at, delta (to, p.grip.at) * reach);
        }
      }
      if (p.armed () && input.aim) {
        // The barrel advances the launch point as the wrist turns.
        const auto speed = jet_speed (p);
        p.aim = shoot (p.grip.at, target, forward, speed);
        p.aim = shoot (mouth (p), target, forward, speed);
      } else {
        p.aim = elevate (
          forward, std::clamp (input.pitch, -1.32f * u::rad, 1.21f * u::rad));
      }
    }

    void hose (Irrigation& p,
               const Waterworks& w,
               seconds_t dt,
               WaterGround ground) {
      constexpr std::size_t n = 42;
      const auto& tap = w.taps ()[*p.fitting];
      const auto spout = coupling (tap);
      const auto old = anchor (p, w);
      if (p.nodes.empty ()) {
        const auto here = offset (tap.base, -.352f * m, {}, .297f * m);
        p.coil = { height (here, ground (plan (here)) + .019f * m),
                   tap.base.forward };
      }
      const auto end = tail (p);
      const auto distance = delta (end, spout).magnitude ();
      const auto requested = std::clamp (
        distance * 1.055f + 1.62f * m, 2.45f * m, w.service.hose_length);
      p.paid_out = std::max (requested, p.paid_out - 1.13f * m / u::s * dt);
      const auto start = anchor (p, w);
      const auto span = delta (end, start);
      const auto lead = delta (start, spout).magnitude ();
      p.paid_out = std::min (w.service.hose_length,
                             std::max (p.paid_out, span.magnitude () + lead));
      const auto segment = (p.paid_out - lead) / (n - 1.f);
      auto& nodes = p.nodes;
      if (nodes.empty ()) {
        const auto side = tap.base.across ();
        nodes.resize (n);
        for (std::size_t i = 0; i < n; ++i) {
          const auto t = static_cast<float> (i) / (n - 1.f);
          const auto curl = std::sin (PI2 * t);
          const auto d = span * t + along (side, .196f * m * curl);
          nodes[i] = { d, d };
        }
      } else {
        const auto rebase = delta (old, start);
        const auto damping = std::exp (-scalar_value (dt / (.083f * u::s)));
        const auto fall = along (up, standard_gravity * dt * dt);
        for (std::size_t i = 1; i < n - 1; ++i) {
          auto& node = nodes[i];
          const auto v = (node.offset - node.previous) * damping;
          node.previous = node.offset + rebase;
          node.offset = node.previous + v - fall;
        }
      }
      nodes.front () = {};
      nodes.back () = { span, span };

      // Alternate the sweep direction, pinning the two fittings. The
      // bending resistance prevents small folds from turning inside out.
      std::array<meters_t, n> floor;
      for (std::size_t i = 1; i + 1 < n; ++i) {
        const auto at = moved (start, nodes[i].offset);
        floor[i] = ground (plan (at)) + .016f * m - y_of (start);
      }
      for (unsigned pass = 0; pass < 9; ++pass) {
        for (std::size_t j = 1; j < n; ++j) {
          const auto i = pass % 2 ? n - j : j;
          auto& a = nodes[i - 1].offset;
          auto& b = nodes[i].offset;
          const auto d = b - a;
          const auto len = d.magnitude ();
          if (len < .00001f * m)
            continue;
          const auto correction = d * scalar_value ((len - segment) / len);
          if (i > 1)
            a += correction * (i == n - 1 ? 1.f : .5f);
          if (i < n - 1)
            b -= correction * (i == 1 ? 1.f : .5f);
        }
        for (std::size_t i = 1; i < n - 1; ++i) {
          auto& q = nodes[i];
          q.offset +=
            (nodes[i - 1].offset + nodes[i + 1].offset - q.offset * 2.f) *
            (p.spraying ? .087f : .048f);
          if (y_of (q.offset) < floor[i]) {
            q.offset =
              displacement (x_of (q.offset), floor[i], z_of (q.offset));
            q.previous += (q.offset - q.previous) * .37f;
          }
        }
      }
    }
    // Collect the ground normal only when a new patch appears. Repeated
    // drops at a single tap deepen one wet mark rather than drawing a
    // growing stack of coincident polygons.
    void soak (Irrigation& p,
               position_t where,
               cubic_meters_t volume,
               WaterGround ground,
               Wet wet) {
      wet (where, volume);
      for (auto& patch : p.patches) {
        const auto d = delta (where, patch.at);
        if (abs (y_of (d)) > .075f * m ||
            plan (d).magnitude () > .061f * m + patch.radius * .46f)
          continue;
        patch.age = {};
        const auto gain = scalar_value (volume / litre);
        patch.radius = std::min (.412f * m, patch.radius + .557f * m * gain);
        return;
      }
      const auto step = .087f * m;
      const auto slope = [&] (direction_t side) {
        const auto d = plan (along (side, step));
        const auto v = ground (plan (where) + d) - ground (plan (where) - d);
        return std::clamp (scalar_value (v / (2.f * step)), -.36f, .36f);
      };
      const auto normal = unit_direction (normalized (
        Vec3 (-slope (east), 1, -slope (unit_direction (Vec3 (0, 0, 1))))));
      Patch patch { where, .126f * m, {}, normal };
      if (p.patches.size () < 112)
        p.patches.push_back (patch);
      else
        *std::max_element (p.patches.begin (),
                           p.patches.end (),
                           [] (const Patch& a, const Patch& b) {
                             return a.age < b.age;
                           }) = patch;
    }

    void splash (Irrigation& p, position_t at, bool basin) {
      // A few adjacent impacts share a crown and, on standing water,
      // one expanding ripple.
      for (const auto& s : p.splashes) {
        if (s.age < .048f * u::s && s.basin == basin &&
            delta (at, s.at).magnitude () < .128f * m)
          return;
      }
      p.splashes.push_back ({ at, ++p.serial, {}, basin });
    }

    bool in_basin (const Waterworks& w, position_t at) {
      const auto d = w.basin.local (at, {});
      const auto x = scalar_value (x_of (d) / Waterworks::basin_width);
      const auto z = scalar_value (z_of (d) / Waterworks::basin_depth);
      if (std::abs (x) > .5f || std::abs (z) > .5f)
        return false;
      return std::pow (x * 2.f, 8.f) + std::pow (z * 2.f, 8.f) < 1.f &&
             y_of (d) > -Waterworks::basin_height - .093f * m;
    }

    // Only water actually intercepted by the rim goes into the tub.
    // The handheld nozzle can fill it too. Extra water escapes over
    // the low edge and wets the earth where it lands.
    void collect (Irrigation& p,
                  const Waterworks& w,
                  cubic_meters_t amount,
                  WaterGround ground,
                  Wet wet) {
      const auto room = Irrigation::capacity - p.water_in_tub;
      p.water_in_tub += std::min (amount, room);
      if (amount > room) {
        const auto at = offset (w.basin, .109f * m, {}, .317f * m);
        const auto below = height (at, ground (plan (at)));
        soak (p, below, amount - room, ground, wet);
        splash (p, below, false);
      }
    }

    // A packet's entire ballistic history lives in its launch point and
    // velocity. Measuring age instead of stepping absolute coordinates
    // avoids a hovering mist at large world coordinates.
    bool fly (Irrigation& p,
              const Waterworks& w,
              Drop& d,
              seconds_t dt,
              WaterGround ground,
              Wet wet,
              const mov::TrunkField* obstacles) {
      const auto from = at (d, std::max (d.age, seconds_t {}));
      d.age += dt;
      const auto end = at (d, d.age);
      const auto reach = delta (end, from);
      if (w.service.sink && d.source != drain_stream && in_basin (w, end)) {
        const auto level = surface (p, w);
        if (y_of (end) > level)
          return false;
        collect (p, w, d.volume, ground, wet);
        splash (p, height (end, level), true);
        return true;
      }
      const auto floor = ground (plan (end));
      if (y_of (end) <= floor) {
        // Trim the last segment to the surface. Hits can be level with
        // or below the floor in the first tick of a high-sided bed.
        const auto t =
          y_of (reach) < -.001f * m
            ? std::clamp (
                scalar_value ((floor - y_of (from)) / y_of (reach)), 0.f, 1.f)
            : 1.f;
        const auto impact = height (moved (from, reach * t), floor);
        soak (p, impact, d.volume, ground, wet);
        splash (p, impact, false);
        return true;
      }
      if (d.source == nozzle_stream && obstacles &&
          reach.magnitude () > .003f * m) {
        const auto t = obstacles->cast_mover (from, {}, {}, .009f * m, reach);
        if (t < full) {
          const auto impact = moved (from, reach * t.numerical_value_in (one));
          splash (p, impact, false);
          const auto below = ground (plan (impact));
          // A bed collider spans the wooden rim, about 9 cm over
          // the soil. Count drops reaching that surface as landed.
          if (y_of (impact) - below < .139f * m)
            soak (p, height (impact, below), d.volume, ground, wet);
          return true;
        }
      }
      return d.age > 4.f * u::s;
    }

    void emit (Irrigation& p,
               const Waterworks& w,
               unsigned source,
               cubic_meters_t volume,
               seconds_t age) {
      const auto serial = ++p.serial;
      const auto random = [&] {
        return wave (++p.serial).numerical_value_in (one) - .5f;
      };
      auto origin = position_t {};
      auto v = velocity_t {};
      if (source == nozzle_stream) {
        origin = mouth (p);
        const auto outside = mist (serial);
        const auto fan = outside ? .083f : .0021f;
        const auto jitter = Vec3 { random (), random (), random () } * fan;
        const auto aim = normalized (direction_value (p.aim) + jitter);
        const auto spread = outside ? .094f : .0041f;
        const auto speed = jet_speed (p) * (1.f - spread * (.27f + random ()));
        v = velocity (aim * speed_value (speed));
      } else if (source == drain_stream) {
        origin = drain_outlet (w);
        v = velocity (direction_value (w.basin.forward) * .63f -
                      Vec3 (0, .51f, 0));
      } else {
        origin = w.taps ()[source].spout;
        v = velocity (Vec3 { .027f * random (), -1.65f, .027f * random () });
      }
      p.drops.push_back ({ origin, v, volume, age, source, serial });
    }

    void run (Irrigation& p, const Waterworks& w, seconds_t dt) {
      for (unsigned i = 0; i < p.emission.size (); ++i) {
        const auto nozzle = i == nozzle_stream;
        const auto active =
          nozzle ? p.spraying : p.tap_open[i] && p.fitting != i;
        if (!p.supply_open || !active) {
          p.emission[i] = {};
          continue;
        }
        auto& accumulated = p.emission[i];
        accumulated += dt;
        while (accumulated >= packet) {
          accumulated -= packet;
          const auto handle = p.handles[nozzle ? *p.fitting : i];
          const auto pressure = p.pressure.numerical_value_in (one);
          const auto flow = (nozzle                ? .32f
                             : i == w.service.sink ? .46f
                                                   : .405f) *
                            pressure * handle.numerical_value_in (one);
          emit (p, w, i, flow * litre * packet / u::s, accumulated - dt);
        }
      }
      if (p.drain_open && p.water_in_tub > cubic_meters_t {}) {
        const auto volume = std::min (p.water_in_tub, .85f * litre * dt / u::s);
        p.water_in_tub -= volume;
        emit (p, w, drain_stream, volume, {});
      }
    }
  }

  void step (Irrigation& p,
             const Waterworks& w,
             position_t feet,
             direction_t facing,
             const Input& input,
             seconds_t dt,
             WaterGround ground,
             Wet wet,
             plan_extent_t period,
             const mov::TrunkField* obstacles) {
    if (!w.installed () || dt <= seconds_t {})
      return;
    if (!w.service.street_main) {
      p.supply_open = true;
      p.pressure = full;
    }
    if (!p.gesture && p.hose == Place::rack && !p.supply_open &&
        !p.drain_open && p.drops.empty () && p.splashes.empty () &&
        p.patches.empty () && p.pressure == proportion_t {})
      return;

    // Reach down to the actual landing spot. The walker's feet can
    // be on a different level a half metre away.
    if (p.gesture && p.gesture->control.action == Action::put_down) {
      auto& at = p.gesture->at;
      at = height (at, ground (plan (at)) + resting_height (p));
    }
    for (auto& s : p.splashes)
      s.age += dt;
    for (auto& patch : p.patches)
      patch.age += dt;
    std::erase_if (p.splashes,
                   [] (const Splash& s) { return s.age >= fade_time; });
    std::erase_if (p.patches,
                   [] (const Patch& patch) { return patch.age >= dry_time; });

    // A parked nozzle still shuts the flow at the fitting. Once the
    // walker has left the site there is no moving endpoint to solve.
    // Other taps, the drain, falling drops and drying ground keep time.
    const auto resting = p.hose == Place::ground && !p.gesture &&
                         distance (feet, p.grip.at, period) > 82.f * m;
    const auto count =
      std::max (1, static_cast<int> (std::ceil (seconds_value (dt) * 120.f)));
    const auto sub = dt / static_cast<float> (count);
    for (int i = 0; i < count; ++i) {
      controls (p, w, feet, period, sub);
      if (!resting)
        grip (p, w, feet, facing, input, ground, period);
      p.spraying = p.armed () && !p.gesture && input.spray && p.supply_open &&
                   p.tap_open[*p.fitting];
      if (p.fitting && !resting)
        hose (p, w, sub, ground);
      run (p, w, sub);
      std::erase_if (p.drops, [&] (Drop& d) {
        return fly (p, w, d, sub, ground, wet, obstacles);
      });
    }
  }

  void listen (Soundscape& scene,
               const Irrigation& water,
               const Waterworks& w,
               nxt::function_ref<Sound (position_t, meters_t)> source) {
    auto& cue = scene.yard;
    auto& running = scene.watering;
    if (water.spraying)
      running.nozzle = source (water.grip.at, 9.f * u::m);
    if (water.supply_open) {
      for (unsigned i = 0; i < w.taps ().size (); ++i) {
        if (!water.tap_open[i] || water.fitting == i)
          continue;
        auto flow = source (w.taps ()[i].spout, 10.f * u::m);
        flow.gain *= water.handles[i].numerical_value_in (one);
        if (flow.gain > running.tap.gain) {
          running.tap = flow;
          running.basin = i == w.service.sink
                            ? std::max (.08f,
                                        scalar_value (water.water_in_tub /
                                                      Irrigation::capacity)) *
                                full
                            : proportion_t {};
        }
      }
    }
    if (water.drain_open && water.water_in_tub > cubic_meters_t {}) {
      auto flow = source (drain_outlet (w), 7.f * m);
      flow.gain *= .69f;
      if (flow.gain > running.tap.gain) {
        running.tap = flow;
        running.basin = .06f * full;
      }
    }
    for (const auto& hit : water.splashes) {
      auto splash = source (hit.at, 13.f * u::m);
      splash.gain *= 1.f - smoothstep (.026f, .22f, seconds_value (hit.age));
      if (splash.gain > running.splash.gain)
        running.splash = splash;
    }
    if (water.gesture) {
      const auto action = water.gesture->control.action;
      const auto cover =
        action == Action::raise_lid || action == Action::lower_lid;
      cue.source = source (water.gesture->at, 8.f * u::m);
      const auto t = scalar_value (water.elapsed / detail::duration (action));
      if (cover)
        cue.hinge = .27f * full * smoothstep (.33f, .45f, t) *
                    (1.f - smoothstep (.58f, .76f, t));
      cue.impact = (cover ? .76f : .32f) * full *
                   (std::exp (-41.f * std::abs (t - .39f)) +
                    .58f * std::exp (-52.f * std::abs (t - .65f)));
      if (action == Action::wash)
        running.splash = cue.source;
    }
  }

  std::string_view label (Control c, std::optional<unsigned> sink) {
    switch (c.action) {
    case Action::raise_lid:
      return "Lift the water cover";
    case Action::lower_lid:
      return "Close the water cover";
    case Action::supply_on:
      return "Turn on the water main";
    case Action::supply_off:
      return "Turn off the water main";
    case Action::take_coil:
      return "Take the hose";
    case Action::stow:
      return "Hang up the hose";
    case Action::connect:
      return "Connect the hose";
    case Action::disconnect:
      return "Disconnect and coil";
    case Action::tap_on:
      return c.tap == sink ? "Fill the wash tub" : "Open the tap";
    case Action::tap_off:
      return "Close the tap";
    case Action::put_down:
      return "Set down the hose";
    case Action::pick_up:
      return "Pick up the hose";
    case Action::wash:
      return "Wash the plate";
    case Action::drain:
      return "Drain the tub";
    case Action::plug:
      return "Plug the drain";
    }
    return {};
  }

  std::string hint (const Irrigation& p, WaterService service) {
    if (p.gesture)
      return std::string (label (p.gesture->control, service.sink));
    if (p.carrying ()) {
      if (!p.fitting)
        return std::to_string (
                 std::lround (meters_value (service.hose_length))) +
               (service.street_main
                  ? " m hose  ·  Connect at the beds or workbench"
                  : " m hose  ·  Connect at a tap");
      if (!p.supply_open)
        return "Water off  ·  Open the main by the street";
      if (!p.tap_open[*p.fitting])
        return "Open the tap to spray";
      const auto remaining = meters_value (service.hose_length - p.paid_out);
      return remaining < .25f
               ? "Hose fully extended"
               : std::to_string (std::lround (remaining)) + " m of hose left";
    }
    if (service.sink &&
        (p.tap_open[*service.sink] || p.water_in_tub > cubic_meters_t {}))
      return "Wash tub  ·  " +
             std::to_string (
               std::lround (scalar_value (p.water_in_tub / litre))) +
             " / 42 L";
    return p.supply_open ? "Water on" : "Water off";
  }
}
