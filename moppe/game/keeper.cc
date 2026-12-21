#include <moppe/game/keeper.hh>

#include <moppe/game/market.hh>
#include <moppe/game/market_freight.hh>
#include <moppe/game/market_motion.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game::market {
  namespace wayside {
    using namespace company;

    // In the usual course of things the keeper turns at the counter.
    // If met on the path, the keeper finishes the step already taken,
    // accepts the parcel and retraces just the part walked so far.
    struct Turn {
      meters_t distance {};
      seconds_t stop {}, leave {}, home {};
      const Welcome* handoff = nullptr;
      Progress out;
    };

    Turn journey (const Provisions& p, const Welcome* gift, seconds_t now) {
      const auto length = p.walk.distance;
      const auto duration = p.at_table - p.leave_fire;
      const auto outward = [&] (seconds_t t) {
        return walk (length, duration, t - p.leave_fire);
      };
      Turn trip { length, p.at_table, p.leave_table,
                  p.home, nullptr,    outward (now) };
      if (!gift)
        return trip;
      if (gift->started)
        return Turn { .home = phase (*gift->started) };
      if (!gift->meeting) {
        // The keeper is still at home. If everything came down with
        // this visitor there is no reason to walk to town today.
        const auto when = phase (gift->given);
        if (when < p.leave_fire - 3.37f * s &&
            (!p.second || phase (gift->collected) >= p.second_ready))
          return Turn { .home = when };
        return trip;
      }
      const auto met =
        gift->put_down && p.cupboard ? p.cupboard->meet : phase (gift->given);
      if (met < p.leave_fire + 2.f * s || met > p.at_table - 4.f * s)
        return trip;
      const auto before = outward (met);
      constexpr auto coast = .58f * s;
      const auto f = std::clamp (scalar_value ((now - met) / coast), 0.f, 1.f);
      const auto step = before.speed * coast / 2;
      trip.distance = before.distance + step;
      if (now >= met) {
        trip.out.distance = before.distance + step * (2.f - f) * f;
        trip.out.speed = before.speed * (1.f - f);
      }
      trip.stop = met + coast;
      trip.leave = met + 3.64f * s;
      trip.home = trip.leave + trip.distance / (1.3f * m / s);
      trip.handoff = gift;
      return trip;
    }

    seconds_t together (const Turn& trip, const Welcome* gift) {
      // If the walker took the long way, wait for their part too.
      return gift && !gift->meeting ? std::max (trip.home, phase (gift->given))
                                    : trip.home;
    }

    SiteFrame in_arms (const WalkerPose& w) {
      const auto pace = std::min (1.f, speed_value (w.stride_speed));
      const auto step = w.stride_phase.numerical_value_in (one);
      const auto sway = .016f * pace * std::sin (12.56637f * step) * m;
      return {
        moved (moved (w.position, w.heading, .365f * m), up, .984f * m + sway),
        w.heading
      };
    }

    void grip (WalkerPose& w, const SiteFrame& bundle, proportion_t reach) {
      const auto target =
        displacement_t (bundle.at - w.position) + along (up, .065f * m);
      const auto rest = along (up, .91f * m) + along (w.heading, .177f * m);
      const auto f = reach.numerical_value_in (one);
      w.lift = WalkerPose::Lift { .centre = rest + (target - rest) * f,
                                  .span = (.223f - .033f * f) * m };
    }

    SiteFrame between (const SiteFrame& a,
                       const SiteFrame& b,
                       plan_extent_t period,
                       blend_weight_t weight) {
      const auto v = terrain::nearest_image (b.at, a.at, period) - a.at;
      return { moved (a.at,
                      displacement_t (v) * weight.numerical_value_in (one)),
               turn (a.forward, b.forward, weight) };
    }

    Progress returning (const Turn& trip, seconds_t now) {
      if (trip.distance == meters_t {})
        return {};
      return walk (trip.distance, trip.home - trip.leave, now - trip.leave);
    }

    void follow (Homecoming& scene,
                 const Provisions& p,
                 const Turn& trip,
                 seconds_t now,
                 plan_extent_t period,
                 const GroundLevel& ground,
                 std::optional<position_t> passer) {
      auto& w = scene.walker;
      const Track line { p.walk, p.stations, p.table.forward };
      const bool stayed = trip.distance == meters_t {};
      const auto back = returning (trip, now);
      const auto d = p.walk.distance - trip.out.distance + back.distance;
      auto target = line.point (d);
      const auto end = p.walk.points.back ();
      const auto home = at_height (end, ground (end));
      const auto hearth = terrain::nearest_image (p.fire.at, home, period);
      const auto face = spatial::level_dir (hearth - home);
      const auto stool = end - plan (along (face, .345f * m));
      scene.stool = { at_height (stool, ground (stool) + 2 * crate_height),
                      face };
      const auto tray = end + plan (along (face, .468f * m)) +
                        plan (along (p.fire.forward, .425f * m));
      scene.tray = { at_height (tray, ground (tray) + 2 * crate_height), face };

      const auto sit =
        std::max (ease (p.leave_fire - .94f * s, p.leave_fire - 3.37f * s, now),
                  ease (trip.home + 3.08f * s, trip.home + 5.61f * s, now));
      scene.sitting = (stayed ? 1.f : sit) * proportion[one];
      const auto road =
        line.tangent (std::clamp (d, .41f * m, p.walk.distance - .41f * m));
      // Make room for a walker coming the other way. Stay on the
      // tread at either end and on abrupt banks. Once someone hands
      // over a parcel, finish the turn where the meeting took place.
      const bool stored = trip.handoff && trip.handoff->put_down && p.cupboard;
      if (trip.handoff) {
        const auto& hands = *trip.handoff->meeting;
        passer = moved (hands.at, -hands.forward, .365f * m);
      }
      plan_displacement_t aside {};
      if (stored) {
        const auto shift =
          ease (4.24f * m, .47f * m, abs (p.cupboard->station - d));
        aside = plan (along (p.cupboard->shelf.forward, .796f * m * shift));
        target += aside;
      } else if (passer && now > p.leave_fire && now < trip.home) {
        const auto gap =
          length (terrain::torus_offset (target, plan (*passer), period));
        const auto space =
          ease (13.7f * m, 3.2f * m, gap) *
          ease (1.43f * m, 4.2f * m, std::min (d, p.walk.distance - d));
        if (space > 0.f) {
          const auto step = plan (along (spatial::left_of (road), .708f * m));
          const auto rise = abs (ground (target + step) - ground (target));
          aside = step * (space * ease (.23f * m, .083f * m, rise));
          target += aside;
        }
      }
      auto at_stop = p.table.forward;
      if (trip.handoff) {
        const auto here =
          at_height (line.point (p.walk.distance - trip.distance) + aside, {});
        const auto v =
          terrain::nearest_image (trip.handoff->meeting->at, here, period) -
          here;
        at_stop = length (plan (v)) > .05f * m ? spatial::level_dir (v) : -road;
      }
      const auto look =
        [&] (direction_t a, direction_t b, seconds_t start, seconds_t finish) {
          return turn (a, b, ease (start, finish, now) * blend_weight[one]);
        };
      auto heading = look (face, -road, p.leave_fire - .86f * s, p.leave_fire);
      heading = look (heading, at_stop, trip.stop, trip.stop + .74f * s);
      heading = look (heading, road, trip.leave - .99f * s, trip.leave);
      heading = look (heading, face, trip.home, trip.home + .84f * s);

      const auto speed = trip.out.speed + back.speed;
      const auto chord =
        plan (along (road, std::min (.31f * m, speed * .27f * s)));
      const auto level =
        ground (target) * .5f +
        (ground (target - chord) + ground (target + chord)) * .25f;
      w.position = at_height (target, level);
      w.heading = stayed ? face : heading;
      w.stride_speed = speed;
      const auto cycles = scalar_value (trip.out.distance / (1.51f * m)) +
                          scalar_value (back.distance / (1.43f * m));
      w.stride_phase = (cycles - std::floor (cycles)) * proportion[one];
      w.velocity = velocity (direction_value (heading) * speed_value (speed));
    }

    bool this_round (play_time_t at, play_time_t clock) {
      const auto round = [] (play_time_t t) {
        return std::floor (seconds_into_play (t) / seconds_value (round_time));
      };
      return at <= clock && round (clock) == round (at);
    }
  }

  std::optional<Wayfarer>
  wayfarer (const Provisions& p, const Hospitality& help, play_time_t clock) {
    using namespace wayside;
    const auto now = phase (clock);
    if (now < p.leave_fire || now >= p.home || p.walk.points.size () < 2)
      return {};
    const auto* last = help.last (p.delivery);
    const auto* gift = last && this_round (last->given, clock) ? last : nullptr;
    const auto trip = journey (p, gift, now);
    if (now >= trip.home || (now >= trip.stop && now < trip.leave))
      return {};
    const Track line { p.walk, p.stations, p.table.forward };
    const auto back = returning (trip, now);
    const auto d = p.walk.distance - trip.out.distance + back.distance;
    const auto tangent = line.tangent (d);
    const auto homeward = now >= trip.leave;
    return Wayfarer { line.point (d), homeward ? tangent : -tangent, homeward };
  }

  bool both_orders (const Provisions& p, const Welcome& gift) {
    // At the hearth, wait for the other person to finish the errand.
    // On the trail we turn back with just what the visitor collected.
    return p.second && !gift.started &&
           (!gift.meeting || phase (gift.collected) >= p.second_ready);
  }

  void fresh_round (Hospitality& help, play_time_t clock) {
    if (help.carrying && !wayside::this_round (help.carrying->collected, clock))
      help.carrying.reset ();
  }

  const Provisions* invitation (const MarketDay* day,
                                const Hospitality& help,
                                play_time_t clock,
                                position_t here,
                                plan_extent_t period) {
    using namespace wayside;
    if (!day)
      return nullptr;
    const auto now = phase (clock);
    const Provisions* following = nullptr;
    std::optional<play_time_t> given;
    for (const auto& p : day->suppers) {
      if (help.carrying) {
        if (help.carrying->delivery == p.delivery &&
            this_round (help.carrying->collected, clock))
          return &p;
        continue;
      }
      const auto* visit = help.last (p.delivery);
      if (visit && this_round (visit->given, clock)) {
        if (!visit->shared && (!given || visit->given > *given)) {
          given = visit->given;
          following = &p;
        }
        continue;
      }
      const auto near = [&] (position_t q) {
        return length (terrain::torus_offset (plan (here), plan (q), period)) <
               3.65f * m;
      };
      if ((near (p.table.at) && now >= p.ready &&
           now < p.leave_table - 2.94f * s) ||
          (p.cupboard && near (p.cupboard->shelf.at)))
        return &p;
    }
    return following;
  }

  std::optional<CookingFire> cooking_fire (const MarketDay* day,
                                           const Hospitality& help,
                                           play_time_t clock,
                                           plan_extent_t period,
                                           position_t near,
                                           const GroundLevel& ground) {
    using namespace wayside;
    if (!day)
      return {};
    std::optional<CookingFire> fire;
    auto reach = 58.f * m;
    for (const auto& p : day->suppers) {
      const auto at = terrain::nearest_image (p.fire.at, near, period);
      const auto away = length (plan (at) - plan (near));
      if (away >= reach)
        continue;
      const auto now = phase (clock);
      if (now < p.ready ||
          (help.carrying && help.carrying->delivery == p.delivery &&
           this_round (help.carrying->collected, clock)))
        continue;
      const auto last = help.last (p.delivery);
      const auto* gift =
        last && this_round (last->given, clock) ? last : nullptr;
      const auto trip = journey (p, gift, now);
      // A late guest can warm up a cold supper. The fire burns down
      // again, independently of how long either person stays.
      const auto blaze = [&] (seconds_t age) {
        return ease (seconds_t {}, 4.37f * s, age) *
               ease (264.f * s, 91.f * s, age);
      };
      auto burn = blaze (now - together (trip, gift) - 1.14f * s);
      if (gift && gift->shared)
        burn = std::max (burn, blaze (seconds_between (clock, *gift->shared)));
      if (burn <= .01f)
        continue;
      reach = away;
      fire = CookingFire { at_height (plan (at), ground (plan (at))),
                           burn * proportion[one] };
    }
    return fire;
  }

  SiteFrame hold_portion (WalkerPose& player,
                          const Provisions& p,
                          play_time_t clock,
                          const Portion& portion,
                          plan_extent_t period) {
    using namespace wayside;
    const auto age = seconds_between (clock, portion.collected);
    const auto raised = ease (.26f * s, 1.03f * s, age);
    auto bundle = in_arms (player);
    if (raised < 1.f &&
        length (terrain::torus_offset (
          plan (player.position), plan (p.table.at), period)) < .83f * m)
      bundle =
        between (bundle, p.table, period, (1.f - raised) * blend_weight[one]);
    grip (player, bundle, ease (seconds_t {}, .26f * s, age) * proportion[one]);
    return bundle;
  }

  // On the handover frame the two poses must refer to the same point.
  // After that there is just one bundle and it travels with the keeper.
  std::optional<SiteFrame> pose_portion (WalkerPose& player,
                                         const MarketDay& day,
                                         const Hospitality& help,
                                         play_time_t clock,
                                         plan_extent_t period,
                                         const GroundLevel& ground) {
    using namespace wayside;
    if (help.carrying) {
      for (const auto& p : day.suppers)
        if (p.delivery == help.carrying->delivery)
          return hold_portion (player, p, clock, *help.carrying, period);
    }
    for (const auto& w : help.book) {
      const auto age = seconds_between (clock, w.given);
      if (!w.meeting || age < seconds_t {} || age >= 1.57f * s)
        continue;
      for (const auto& p : day.suppers)
        if (p.delivery == w.delivery) {
          const auto receiver = keeper (p, help, clock, period, ground);
          if (!receiver.parcel)
            return {};
          auto hand = *receiver.parcel;
          hand.at = terrain::nearest_image (hand.at, player.position, period);
          const auto d = length (plan (hand.at) - plan (player.position));
          const auto reach =
            ease (1.57f * s, .92f * s, age) * ease (.851f * m, .636f * m, d);
          if (reach > 0.f)
            grip (player, hand, reach * proportion[one]);
          return {};
        }
    }
    return {};
  }

  Spoonful guest_meal (const MarketDay* day,
                       const Hospitality& help,
                       play_time_t clock,
                       position_t seat,
                       plan_extent_t period) {
    if (day)
      for (const auto& p : day->suppers) {
        const auto* visit = help.last (p.delivery);
        if (!visit || !visit->shared ||
            length (terrain::torus_offset (
              plan (seat), plan (p.fire.at), period)) > 2.45f * u::m)
          continue;
        const auto& d = day->traffic.deliveries[p.delivery];
        return { seconds_between (clock, *visit->shared),
                 true,
                 d.goods == Goods::herring,
                 both_orders (p, *visit) };
      }
    return {};
  }

  Homecoming keeper (const Provisions& p,
                     const Hospitality& help,
                     play_time_t clock,
                     plan_extent_t period,
                     const GroundLevel& ground,
                     std::optional<position_t> passer) {
    using namespace wayside;
    Homecoming scene;
    const auto now = phase (clock);
    const auto last = help.last (p.delivery);
    const auto* gift = last && this_round (last->given, clock) ? last : nullptr;
    const bool taken = help.carrying && help.carrying->delivery == p.delivery &&
                       this_round (help.carrying->collected, clock);
    const auto trip = journey (p, gift, now);
    scene.home = trip.home;
    scene.saved = (p.walk.distance - trip.distance) * 2;
    scene.guest = p.remembered || last != nullptr;
    scene.helped = gift != nullptr;
    scene.shared = gift && gift->shared.has_value ();
    if (scene.shared)
      scene.guest_age = seconds_between (clock, *gift->shared);
    // The host can eat alone. A guest has a little longer to join.
    const auto serve = together (trip, gift);
    scene.meal.mixed = gift ? both_orders (p, *gift) : bool (p.second);
    if (!taken)
      scene.meal.age = scene.shared
                         ? scene.guest_age - .694f * s
                         : now - serve - (scene.helped ? 71.f : 18.f) * s;
    scene.can_meet =
      !gift && now >= p.leave_fire + 2.f * s && now < p.at_table - 4.f * s;
    follow (scene, p, trip, now, period, ground, passer);

    // From crate to hands to the low table by the fire. A volunteer
    // can still put the parcel back until the keeper reaches for it.
    if (now < p.ready)
      return scene;
    const auto picked = taken  ? phase (help.carrying->collected)
                        : gift ? phase (gift->collected)
                               : now;
    scene.packed = p.second && picked >= p.second_ready;
    scene.laid = !taken && now > serve + 6.f * s;

    // When the two shipments arrive at different times and a hiker
    // takes the first, the keeper can still bring the other one home.
    // The two parcels meet on the tray, never in the hiker's hands.
    const bool separate = taken || (gift && !trip.handoff);
    if (separate) {
      if (gift && !scene.laid)
        scene.parcel = scene.tray;
      if ((gift && gift->started) || !p.second || scene.packed ||
          now < p.second_ready)
        return scene;
    }
    auto& travelling = separate ? scene.extra : scene.parcel;
    auto rest = scene.tray;
    if (separate && gift)
      rest.at = moved (rest.at, up, .167f * m);
    const auto collect = trip.leave - (trip.handoff ? 2.71f : 2.42f) * s;
    const auto set = trip.home + 1.04f * s;
    if (trip.handoff && gift->put_down && now < collect - .52f * s) {
      const auto age = seconds_between (clock, gift->given);
      scene.parcel =
        between (*gift->put_down,
                 *gift->meeting,
                 period,
                 ease (.06f * s, .88f * s, age) * blend_weight[one]);
      return scene;
    }
    if (!trip.handoff && now < collect - .52f * s) {
      scene.at_counter = !separate;
      travelling = p.table;
      return scene;
    }
    if (now > set + 1.66f * s) {
      if (!scene.laid)
        travelling = rest;
      return scene;
    }
    auto& w = scene.walker;
    const auto held = in_arms (w);
    const auto rise = ease (collect, collect + .94f * s, now);
    const auto lower = ease (set, set + 1.05f * s, now);
    auto from = trip.handoff ? *gift->meeting : p.table;
    if (trip.handoff && !gift->put_down && rise < 1.f) {
      const auto age = seconds_between (clock, gift->given);
      // Reach out until both pairs of hands can hold it. The two
      // ends look alike, so don't twirl the parcel through half a turn.
      from.forward = -from.forward;
      from =
        between (from,
                 held,
                 period,
                 (.5f * ease (.05f * s, .84f * s, age)) * blend_weight[one]);
    }
    auto bundle =
      between (held, from, period, (1.f - rise) * blend_weight[one]);
    bundle = between (bundle, rest, period, lower * blend_weight[one]);
    travelling = bundle;
    const auto reach = ease (collect - .52f * s, collect, now) *
                       ease (set + 1.66f * s, set + 1.05f * s, now);
    if (reach > 0.f)
      grip (w, bundle, reach * proportion[one]);
    return scene;
  }
}
