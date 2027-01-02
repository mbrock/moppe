#include <moppe/game/companion.hh>
#include <moppe/game/input_frame.hh>
#include <moppe/game/toboggan.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/mov/box3d_vec.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  meters_t Toboggan::line (meters_t z) {
    const auto t = std::clamp (meters_value (z - bend) / 22, 0.f, 1.f);
    return (t * t * (3 - 2 * t) - 1) * 12.f * u::m;
  }
  meters_t Toboggan::bed (meters_t at) const {
    return .75f * u::m + rise * (meters_value (at) / meters_value (start));
  }
  meters_t Toboggan::deck (meters_t at) const {
    // Build the bank up from the low rail. Rotating around the centre
    // drives that rail (and sometimes the inside wheels) into the hill.
    constexpr auto half_width = 2.2f * u::m;
    if (works.bank && at >= -44.f * u::m && at <= -18.f * u::m)
      return bed (at) + half_width * std::abs (libm::sin (tilt (at)));
    if (!works.ramp || at < -5.f * u::m)
      return bed (at);
    const auto t = 1 + meters_value (at) / 5;
    return bed (at) + (works.ramp == 1 ? 1.11f : 2.15f) * t * t * u::m;
  }
  direction_t Toboggan::tangent (meters_t at) const {
    constexpr auto ds = .01f * u::m;
    const auto a = at - ds, b = at + ds;
    return direction_of (
      displacement (line (b) - line (a), deck (b) - deck (a), b - a));
  }

  meters_t Toboggan::ground_at (meters_t at) const {
    const auto s =
      std::clamp (meters_value (at - bend), 0.f, float (runout.size () - 1));
    const auto i = std::min (int (s), int (runout.size ()) - 2);
    return runout[i] + (runout[i + 1] - runout[i]) * (s - i);
  }

  meters_t Toboggan::heave () const {
    const auto wave = .035f * u::m * libm::sin (clock * (2.2f * u::rad / u::s));
    if (phase != Phase::landed)
      return wave;
    return wave + vertical * (.034f * u::s) *
                    std::exp (-3.4f * seconds_value (age)) *
                    libm::sin (age * (12.f * u::rad / u::s));
  }

  radians_t Toboggan::tilt (meters_t at) const {
    // Curvature reverses halfway through the S. Ease each bank back
    // to level there so neither low rail cuts into the hillside.
    const auto t = std::clamp ((meters_value (at) + 31) / 13, -1.f, 1.f);
    const auto banked = std::sin (PI * t);
    return .53f * works.bank * banked * std::abs (banked) * u::rad;
  }
  meters_t Toboggan::landing () const {
    // A shallower hill gives less launch energy. Moor the far raft
    // closer there, leaving room on the deck for the rollout.
    if (works.raft == 2)
      return std::clamp (rise * 1.6f, 15.f * u::m, 22.f * u::m);
    return (works.raft == 1 ? 13.f : 7.f) * u::m;
  }

  std::optional<Toboggan> Toboggan::find (const WorldGround& ground) {
    const auto& grid = ground.surface ().domain ();
    const auto stride = std::max<std::size_t> (1, grid.width () / 400);
    std::optional<Toboggan> best;
    auto cost = 1e6f * u::m;
    // Fit a descending trestle to the bank. Prefer a clear meadow with
    // a long, deep runout and little space between boards and ground.
    for (std::size_t j = 0; j < grid.height (); j += stride)
      for (std::size_t i = 0; i < grid.width (); i += stride) {
        auto p = plan_position (float (i) * grid.spacing_x (),
                                float (j) * grid.spacing_z ());
        auto water = meters_t (ground.still_water (p).delta_from_zero ());
        if (ground.water_depth (p) < .5f * u::m || ground.frozen_water (p))
          continue;
        for (int k = 0; k < 8; ++k) {
          const auto angle = k * PI / 4;
          Toboggan run;
          run.site = { at_height (p, water),
                       unit_direction (
                         Vec3 (std::sin (angle), 0, std::cos (angle))) };
          auto point = [&] (meters_t x, meters_t z) {
            return run.site.ground ().world (x, z);
          };
          auto level = [&] (meters_t x, meters_t z) {
            return meters_t (
                     ground.elevation (point (x, z)).delta_from_zero ()) -
                   water;
          };
          const auto top = level (line (start), start);
          if (top < 4.f * u::m || top > 19.f * u::m ||
              level ({}, -12.f * u::m) < 0.f * u::m ||
              level ({}, 7.f * u::m) > -.5f * u::m ||
              level ({}, 15.f * u::m) > -.5f * u::m ||
              level ({}, 25.f * u::m) > -1.f * u::m)
            continue;
          run.rise = std::max (top, 9.f * u::m);
          auto error = abs (top - 12.f * u::m);
          meters_t extra {};
          for (int s = -64; s <= 0; s += 4) {
            const auto z = float (s) * u::m;
            for (int side : { -2, 0, 2 }) {
              const auto gap =
                run.bed (z) - level (line (z) + float (side) * u::m, z);
              extra = std::max (
                extra, (.35f * u::m - gap) * (64.f / std::max (4, -s)));
              error += .1f * abs (gap);
            }
          }
          for (int x = -21; x <= 1; x += 2)
            for (int s = -72; s <= -64; s += 2) {
              const auto gap =
                run.bed (start) - level (float (x) * u::m, float (s) * u::m);
              extra = std::max (extra, .55f * u::m - gap);
              error += .02f * abs (gap);
            }
          error += 3 * extra;
          if (error >= cost || extra > 6.f * u::m)
            continue;
          run.rise += extra;
          // Distant trees may not have streamed into the trunk field yet.
          for (int s = -64; s <= 0; s += 4) {
            const auto z = float (s) * u::m;
            const auto at =
              run.site.world (displacement (line (z), run.bed (z), z));
            error += 4.f * u::m *
                     ground.generated.reading<map::forest_cover> (at)
                       .numerical_value_in (one);
            if (!ground.trunks.gather (at, 4.f * u::m).empty ())
              error += 6.f * u::m;
          }
          if (error < cost) {
            cost = error;
            best = run;
          }
        }
      }
    if (best) {
      const auto frame = best->site.ground ();
      for (int i = 0; i < int (best->runout.size ()); ++i) {
        const auto p = frame.world (line (bend), bend + float (i) * u::m);
        best->runout[i] = meters_t (ground.elevation (p).delta_from_zero ()) -
                          y_of (best->site.at);
      }
    }
    return best;
  }

  Sheet Toboggan::menu (Action page) {
    using W = WheelAction;
    auto sheet = std::make_shared<ActionSheet> ();
    choices.clear ();
    const auto add = [&] (Action a, W icon, std::string label) {
      choices.push_back (a);
      sheet->options.push_back ({ icon, std::move (label) });
    };
    if (page == build) {
      add (bank,
           W::bank,
           works.bank == 0   ? "Bank"
           : works.bank == 1 ? "Steeper"
                             : "Unbank");
      add (ramp,
           W::jump_ramp,
           !works.ramp       ? "Ramp"
           : works.ramp == 1 ? "Higher"
                             : "Remove ramp");
      add (raft,
           W::raft,
           !works.raft       ? "Raft"
           : works.raft == 1 ? "Farther"
           : works.raft == 2 ? "Closer"
                             : "Remove raft");
      add (lift, W::haul, works.lift ? "Remove tow" : "Tow rope");
      add (queue, W::queue, works.queue ? "Remove queue" : "Queue");
      add (kiosk, W::kiosk, works.kiosk ? "Remove kiosk" : "Ice cream");
      if (undo)
        add (reverse, W::undo, "Undo");
    } else if (page == operate) {
      add (invite, W::station, open ? "Close" : "Open");
      add (lever, W::dispatch, manual ? "Auto" : "Hold gate");
      add (drive, Machine::school_bus, "Bus");
      add (rescue, Machine::boat, "Rescue");
      if (!me)
        add (next, W::queue, "Player " + std::to_string ((player + 1) % 6 + 1));
    } else {
      if (phase == Phase::ready) {
        if (me && (!seat || seat == me))
          add (sit, W::toboggan, seat ? "Get off" : "Take seat");
        if (!seat || seat == me)
          add (ride, W::toboggan, me ? "Ride now" : "Ride");
        if (!seat || seat != me)
          add (send,
               W::dispatch,
               seat                ? "Send friend"
               : visitors.empty () ? "Send another!"
                                   : "Dispatch");
        add (build, W::log, "Build");
      } else if ((me ? seat == me : view == View::ride) &&
                 phase == Phase::running)
        add (brake, W::pause, "Brake");
      else if (!me)
        add (reserve, W::toboggan, reserved ? "Cancel ride" : "Ride next");
      add (operate, W::controls, "Run");
      add (watch,
           W::view,
           view == View::gate   ? "Bend"
           : view == View::bend ? "Lake"
                                : "Start");
      add (leave, W::boots, "Walk");
    }
    return sheet;
  }

  void Toboggan::choose (Action a) {
    if (!me || a == watch || a == leave || a == drive || a == rescue) {
      act (a);
    } else if (host) {
      apply (a, me);
    } else if (request == watch) {
      request = a;
      ++serial;
    }
  }

  void Toboggan::apply (Action a, std::uint64_t who) {
    const auto camera = view;
    if (a == sit && phase == Phase::ready && (!seat || seat == who)) {
      seat = seat ? 0 : who;
      rider = who == me ? 0 : 1;
      view = seat ? View::ride : View::gate;
    } else if (phase == Phase::ready && (a == ride || a == send)) {
      if (a == ride && seat && seat != who)
        return;
      if (a == ride)
        seat = who;
      act (seat ? ride : send);
      if (seat)
        rider = seat == me ? 0 : 1;
      if (seat && seat != me)
        view = camera == View::gate ? View::bend : camera;
    } else if ((a == brake && seat == who && phase == Phase::running) ||
               (a >= bank && a <= reverse && phase == Phase::ready) ||
               a == invite || a == lever) {
      act (a);
    }
    if (who != me && !(a == send && seat == me))
      view = camera;
  }

  void Toboggan::meet (std::uint64_t id,
                       std::span<const CompanionSnapshot> peers) {
    slowing = false;
    bus_input.reset ();
    boat_input.reset ();
    // An established hill wins over a late arrival, then lowest ID wins.
    const CompanionSnapshot* leader = nullptr;
    bool together = false;
    for (const auto& p : peers) {
      if (!p.run)
        continue;
      together = true;
      if ((!leader || p.player < leader->player) && p.run->host &&
          (!host || p.player < id))
        leader = &p;
    }
    if (!id || !active () || !together) {
      if (seat && phase == Phase::ready && view == View::ride)
        view = View::gate;
      me = seat = 0;
      // A fresh arrival must not erase a solo builder's work.
      host =
        id && active () &&
        (undo || open || phase != Phase::ready || works.bank || works.ramp ||
         works.raft || works.lift || works.queue || works.kiosk);
      receipts.clear ();
      request = watch;
      return;
    }
    me = id;
    reserved = false;
    if (leader) {
      host = false;
      const auto previous = seat;
      static_cast<RunState&> (*this) = *leader->run;
      if (seat == me && previous != me)
        view = View::ride;
      if (seat == me && phase == Phase::running && view == View::gate)
        view = View::ride;
      if (previous == me && seat != me && view == View::ride)
        view = phase == Phase::ready ? View::gate : View::shore;
      for (auto ack : receipts)
        if (ack.player == me && ack.serial == serial && request != watch) {
          if (request == bank || (request == send && view == View::gate))
            view = View::bend;
          if (request == ramp || request == raft || request == lift)
            view = View::shore;
          if (request == kiosk || request == queue || request == invite ||
              request == lever)
            view = View::gate;
          request = watch;
        }
      return;
    }
    if (!host && std::ranges::any_of (peers, [id] (const auto& p) {
          return p.run && p.player < id;
        }))
      return;
    host = true;
    request = watch;
    const auto gone = [&] (std::uint64_t who) {
      return std::ranges::none_of (
        peers, [who] (const auto& p) { return p.run && p.player == who; });
    };
    std::erase_if (receipts, [&] (Receipt a) { return gone (a.player); });
    if (seat && seat != me && gone (seat))
      seat = 0;
    for (const auto& p : peers) {
      if (!p.run || p.run->host)
        continue;
      const auto& guest = *p.run;
      if (guest.view == View::bus)
        bus_input = guest.throttle;
      if (guest.view == View::boat)
        boat_input = guest.throttle;
      if (p.player == seat && guest.view == View::ride)
        slowing = guest.throttle < -.2f * control_signal[one];
      if (guest.request == watch)
        continue;
      auto ack = std::ranges::find (receipts, p.player, &Receipt::player);
      if (ack == receipts.end ())
        receipts.push_back ({ p.player, guest.serial });
      else if (ack->serial == guest.serial)
        continue;
      else
        ack->serial = guest.serial;
      apply (guest.request, p.player);
    }
  }

  void Toboggan::act (Action a) {
    if (a >= bank && a <= queue)
      undo = works;
    switch (a) {
    case bank:
      works.bank = (works.bank + 1) % 3;
      view = View::bend;
      break;
    case ramp:
      works.ramp = (works.ramp + 1) % 3;
      view = View::shore;
      break;
    case raft:
      works.raft = (works.raft + 1) % 4;
      view = View::shore;
      break;
    case lift:
      works.lift = !works.lift;
      view = View::shore;
      break;
    case kiosk:
      works.kiosk = !works.kiosk;
      view = View::gate;
      break;
    case queue:
      works.queue = !works.queue;
      view = View::gate;
      break;
    case reverse:
      if (undo) {
        works = *undo;
        undo.reset ();
      }
      break;
    case invite:
      open = !open;
      view = View::gate;
      break;
    case lever:
      manual = !manual;
      view = View::gate;
      break;
    case drive:
      view = View::bus;
      break;
    case rescue:
      view = View::boat;
      break;
    case next:
      player = (player + 1) % 6;
      view = View::gate;
      break;
    case watch:
      view = view == View::gate   ? View::bend
             : view == View::bend ? View::shore
                                  : View::gate;
      break;
    case leave:
      view = View::away;
      reserved = false;
      break;
    case reserve:
      reserved = !reserved;
      break;
    case brake:
      brake_for_turn = z < bend;
      brake_left = brake_for_turn ? seconds_t {} : 1.25f * u::s;
      break;
    case ride:
    case send:
      if (phase != Phase::ready)
        break;
      if (a == ride)
        view = View::ride;
      else if (view == View::gate && visitors.empty ())
        view = View::bend;
      rider = a == ride ? player : 6;
      if (a == send && !visitors.empty ()) {
        rider = visitors.front ().id;
        visitors.erase (visitors.begin ());
      }
      speed = 2.f * u::m / u::s;
      brake_for_turn = false;
      brake_left = {};
      vertical = {};
      age = {};
      z = start;
      offset = {};
      phase = Phase::running;
      break;
    default:
      break;
    }
  }

  displacement_t Toboggan::sled () const {
    if (phase == Phase::hauling)
      return displacement (line (z) + tow_offset, bed (z) + 1.f * u::m, z);
    const bool rolling = phase == Phase::running || phase == Phase::ready;
    const auto y = phase == Phase::landed ? freeboard + heave ()
                   : rolling              ? deck (z)
                                          : height;
    return displacement (line (z) + offset, y, z);
  }

  // Cut out the walks back up the hill, never the ride's consequences.
  void Toboggan::direct (seconds_t dt) {
    const auto before = *trailer;
    *trailer += dt;
    const auto cue = [&] (seconds_t at) {
      return before < at && *trailer >= at;
    };
    const auto advance = [&] (int frames) {
      for (int i = 0; i < frames; ++i)
        step (1.f * u::s / 60, {});
    };
    if (cue (6.5f * u::s)) {
      advance (120);
      act (bank);
      act (send);
      advance (210);
    }
    if (cue (12.75f * u::s)) {
      advance (120);
      for (auto a : { ramp, raft, lift, queue, kiosk, lever, invite })
        act (a);
      advance (219);
    }
    if (cue (15.25f * u::s))
      advance (300);
    if (cue (18.25f * u::s)) {
      act (send);
      act (lever);
      advance (318);
    }
    step (*trailer >= 20.6f * u::s && *trailer < 24.6f * u::s ? dt * .48f : dt,
          {});
  }

  void Toboggan::step (seconds_t dt, const InputFrame& input) {
    throttle = input.drive;
    if (me && !host)
      return;
    const bool braking =
      slowing || ((!me || seat == me) && view == View::ride &&
                  input.drive < -.2f * control_signal[one]);
    mov::in_substeps (dt, [&] (seconds_t h) { advance_sled (h, braking); });
  }

  void Toboggan::advance_sled (seconds_t dt, bool braking) {
    clock += dt;
    age += dt;
    if (view == View::boat || boat_input)
      boat = std::clamp (boat + input_value (boat_input.value_or (throttle)) *
                                  8.f * u::m / u::s * dt,
                         1.f * u::m,
                         30.f * u::m);
    if (open || view == View::bus || bus_input || bus > -36.f * u::m) {
      if (bus < meters_t {}) {
        const auto gas =
          view == View::bus || bus_input
            ? std::max (0.f, input_value (bus_input.value_or (throttle)))
            : 1.f;
        bus = std::min (meters_t {}, bus + gas * 7.f * u::m / u::s * dt);
        if (bus == meters_t {}) {
          buying = works.kiosk;
          arriving =
            std::clamp ((works.queue ? 8 : 4) - int (visitors.size ()), 0, 4);
        }
      } else if (stop < 12.f * u::s) {
        const auto before = stop;
        stop += dt;
        for (int i = 0; i < arriving; ++i) {
          const auto board = (i + (buying ? 7.f : 4.f)) * u::s;
          if (before < board && stop >= board)
            visitors.push_back ({ 7 + (batch * 4 + i) % 6, buying });
        }
      } else {
        bus += 7.f * u::m / u::s * dt;
        if (bus >= 36.f * u::m) {
          bus = -36.f * u::m;
          stop = {};
          arriving = 0;
          ++batch;
        }
      }
    }
    if (phase == Phase::ready) {
      if (reserved) {
        reserved = false;
        act (ride);
      } else if (!seat && open && !manual && !visitors.empty () &&
                 age > 2.f * u::s)
        act (send);
      return;
    }
    constexpr auto gravity = 9.81f * u::m / u::s / u::s;
    if (phase == Phase::running) {
      // Speed is along the planks, not along the map's Z axis. Climbing
      // the ramp spends the same energy the downhill gave us.
      const auto axis = direction_value (tangent (z));
      constexpr auto drag = .028f * gravity;
      constexpr auto brake_force = .56f * gravity;
      // An early wheel selection holds a safe approach speed until the
      // bend. Holding the brake by hand still slows to walking pace.
      const auto decel =
        braking || brake_left > seconds_t {} ? brake_force : 0 * gravity;
      brake_left = std::max (seconds_t {}, brake_left - dt);
      const auto old = speed;
      speed = std::clamp (speed - (gravity * axis[1] + drag + decel) * dt,
                          2.f * u::m / u::s,
                          15.f * u::m / u::s);
      if (brake_for_turn)
        speed = std::min (
          speed, std::max (4.7f * u::m / u::s, old - brake_force * dt));
      const auto before = z;
      z += (old + speed) * .5f * dt * axis[2];
      if (z >= bend)
        brake_for_turn = false;
      if (before < bend && z >= bend &&
          speed > (5.f + 5.f * works.bank) * u::m / u::s) {
        phase = Phase::missed;
        offset = line (bend) - line (z);
        height = bed (z);
        vertical = speed * axis[1];
        speed *= axis[2];
      } else if (z >= meters_t {}) {
        const auto lip = direction_value (tangent ({}));
        vertical = speed * lip[1];
        speed *= lip[2];
        height = deck ({}) + vertical * (z / speed);
        phase = Phase::flying;
      }
    } else if (phase == Phase::missed) {
      // Run straight until the last wheel clears the outside edge, then
      // fall to the actual hillside. The bushes arrest forward travel.
      if (z >= -35.f * u::m)
        speed = std::max (speed_t {}, speed - 1.6f * gravity * dt);
      z += speed * dt;
      offset = line (bend) - line (z);
      if (abs (offset) < 1.9f * u::m) {
        height = bed (z);
      } else {
        height += (vertical - gravity * dt / 2) * dt;
        vertical -= gravity * dt;
        if (height <= ground_at (z)) {
          height = ground_at (z);
          vertical = {};
          if (speed == speed_t {}) {
            phase = Phase::berries;
            age = {};
          }
        }
      }
    } else if (phase == Phase::flying) {
      const auto top = freeboard + heave ();
      const auto fall = (gravity * dt / 2 - vertical) * dt;
      // Test at the crossing, not at the end of the frame. Passing
      // under the near edge must never pull the sled up onto the raft.
      const auto gap = height - top;
      const auto travel = speed * dt;
      if (works.raft && fall > meters_t {} && gap >= meters_t {} &&
          gap <= fall &&
          abs (z + travel * (gap / fall) - landing ()) <= 3.f * u::m) {
        z += travel * (gap / fall);
        vertical -= gravity * dt * (gap / fall);
        phase = Phase::landed;
        height = top;
        age = {};
      } else if (fall >= height && fall > meters_t {}) {
        z += travel * (height / fall);
        phase = Phase::splash;
        height = {};
        splash = z;
        age = {};
      } else {
        z += travel;
        height -= fall;
        vertical -= gravity * dt;
      }
    } else if (phase == Phase::splash && age < 1.f * u::s) {
      const auto drag = std::exp (-9.f * seconds_value (dt));
      z += speed * ((1.f - drag) / 9.f * u::s);
      speed *= drag;
      height = -.33f * u::m *
               (1 - std::exp (-4.f * seconds_value (age)) *
                      libm::cos (age * (13.f * u::rad / u::s)));
    } else if (phase == Phase::landed && speed > speed_t {}) {
      const auto next = std::max (speed_t {}, speed - 3.5f * gravity * dt);
      z = std::min (landing () + 3.f * u::m, z + (speed + next) * dt / 2);
      speed = z == landing () + 3.f * u::m ? speed_t {} : next;
    } else if (phase == Phase::hauling) {
      z -= 12.f * u::m / u::s * dt;
      if (z <= start) {
        phase = Phase::ready;
        z = start;
        offset = {};
        age = {};
      }
    } else if (age > 2.4f * u::s ||
               ((view == View::boat || boat_input) && phase == Phase::splash &&
                abs (boat - z) < 1.5f * u::m)) {
      seat = 0;
      if (view == View::ride)
        view = phase == Phase::berries ? View::bend : View::shore;
      if (rider >= 7 && rider % 2 && phase == Phase::landed &&
          int (visitors.size ()) + arriving < (works.queue ? 8 : 4))
        visitors.push_back ({ rider, false });
      if (works.lift && phase != Phase::berries) {
        phase = Phase::hauling;
        z = {};
      } else {
        phase = Phase::ready;
        z = start;
        offset = {};
      }
      age = {};
    }
  }
}
