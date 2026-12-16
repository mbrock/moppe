#include <moppe/game/companion_link.hh>
#include <moppe/game/sauna_ladder.hh>
#include <moppe/game/sauna_peers.hh>
#include <moppe/game/sauna_site.hh>
#include <tests/test.hh>

#include <algorithm>
#include <array>
#include <limits>

namespace moppe::test {
  namespace sauna_test {
    using namespace game;
    // The bathhouse and the walking guests are a metre apart across a seam.
    struct Guest {
      std::unique_ptr<CompanionLink> link;
      Sauna stove;
      const SaunaRoom* room = nullptr;
      position_t feet = position (Vec3 (0, 0, 1));
      std::optional<position_t> bench;
      std::vector<SaunaAction> cues;
      std::vector<CompanionSnapshot> arrived;

      void join (MemoryHub& hub, std::uint64_t id) {
        link = CompanionLink::attach (
          hub.join (std::to_string (id)), [&] { return hub.now (); }, id);
        link->set_world (123);
      }

      void act (SaunaAction a) {
        MOPPE_CHECK (link->tend_sauna (stove, a));
      }

      void tick () {
        if (!link)
          return;
        arrived.clear ();
        link->receive (arrived);
        const auto actions =
          link->share_sauna (stove,
                             position (Vec3 (99, 0, 1)),
                             plan_extent (100.f * u::m, 100.f * u::m));
        cues.insert (cues.end (), actions.begin (), actions.end ());
        if (link->due ()) {
          CompanionSnapshot pose;
          pose.mode = Doing::on_foot ();
          pose.walker = WalkerPose {};
          pose.walker->position = feet;
          if (bench) {
            pose.place_rest.kind = PlaceRest::Kind::bench;
            pose.place_rest.seat = *bench;
            pose.place_rest_load = 1.f * proportion[one];
          }
          link->send (pose, link->now (), room);
        }
      }

      int heard (SaunaAction action) const {
        return static_cast<int> (std::ranges::count (cues, action));
      }
    };

    struct Visit {
      MemoryHub hub;
      Guest a, b, c;
      explicit Visit (MemoryHub::Profile profile = {}) : hub (profile) {
        a.join (hub, 11);
        b.join (hub, 22);
        tick (30);
      }

      void tick (int steps) {
        while (steps--) {
          a.tick ();
          b.tick ();
          c.tick ();
          hub.advance (1.0 / 30.0 * u::s);
        }
      }
    };
  }

  MOPPE_TEST (
    the_sauna_checkpoint_preserves_hidden_heat_and_validates_the_wire) {
    using namespace game;
    SaunaPacket p;
    p.player = p.keeper = 12;
    p.revision = 8;
    for (unsigned i = 0; i <= max_companions; ++i)
      p.receipts.push_back ({ i + 1, i + 2, 1 });
    MOPPE_CHECK (p.stove.apply (SaunaAction::light));
    p.stove.advance (53.15f * u::s);
    MOPPE_CHECK (p.stove.apply (SaunaAction::pour));
    p.stove.advance (.072f * u::s);
    auto bytes = encode_sauna (p);
    MOPPE_CHECK (bytes.size () < 256);
    MOPPE_CHECK (!decode (bytes) && !foreign_wire_version (bytes));
    auto other = decode_sauna (bytes);
    MOPPE_CHECK (other.has_value ());
    p.stove.advance (4.013f * u::s);
    other->stove.advance (4.013f * u::s);
    MOPPE_CHECK (encode_sauna (p) == encode_sauna (*other));
    for (std::size_t n = 0; n < bytes.size (); ++n)
      MOPPE_CHECK (!decode_sauna (std::span (bytes).first (n)));
    bytes[4]++;
    MOPPE_CHECK (!decode_sauna (bytes));
    p.receipts[0].player = 2;
    MOPPE_CHECK (!decode_sauna (encode_sauna (p)));
    p.receipts.clear ();
    p.stove.stack = -1;
    MOPPE_CHECK (!decode_sauna (encode_sauna (p)));
    p.stove.stack = 1;
    p.stove.air = sauna_celsius (std::numeric_limits<float>::quiet_NaN ());
    MOPPE_CHECK (!decode_sauna (encode_sauna (p)));
    p.keeper = 9;
    p.wish.number = 1;
    MOPPE_CHECK (encode_sauna (p).size () < 40);
    p.wish.action = SaunaAction (71);
    MOPPE_CHECK (!decode_sauna (encode_sauna (p)));
  }

  MOPPE_TEST (friends_tend_one_fire_despite_loss_and_reordered_snapshots) {
    using namespace game;
    using enum SaunaAction;
    sauna_test::Visit v;
    auto& a = v.a;
    auto& b = v.b;
    v.hub.set_profile ({ .latency = .045 * u::s,
                         .jitter = .07 * u::s,
                         .loss = .22f * proportion[one] });
    a.act (light);
    a.stove.advance (53.15f * u::s);
    v.tick (64);
    MOPPE_CHECK (b.stove.stones == a.stove.stones && b.stove.burning ());
    b.act (split);
    b.act (feed);
    v.tick (75);
    MOPPE_CHECK (a.stove.stack == 11 && b.stove.stack == 11);
    MOPPE_CHECK (a.stove.splits == 3 && b.stove.splits == 3);
    MOPPE_CHECK (a.heard (split) == 1 && a.heard (feed) == 1);
    MOPPE_CHECK (!b.heard (split) && !b.heard (feed));
    a.act (pour);
    b.act (pour);
    v.tick (90);
    MOPPE_CHECK (a.stove.ladles () == 8 && b.stove.ladles () == 8);
    MOPPE_CHECK (a.heard (pour) == 1 && b.heard (pour) == 1);
    MOPPE_CHECK (a.stove.stones == b.stove.stones);
    a.act (toggle_door);
    b.act (toggle_door);
    v.tick (60);
    MOPPE_CHECK (a.stove.door_open && b.stove.door_open);
    MOPPE_CHECK (!a.heard (toggle_door) && !b.heard (toggle_door));
    v.c.join (v.hub, 33);
    v.tick (100);
    MOPPE_CHECK (v.c.stove.stones == a.stove.stones && v.c.stove.door_open);
    MOPPE_CHECK (v.c.stove.ladles () == 8 && v.c.cues.empty ());
    a.link.reset ();
    v.tick (140);
    b.act (toggle_draft);
    v.tick (88);
    MOPPE_CHECK (!v.c.stove.draft_open && !b.stove.draft_open);
  }

  MOPPE_TEST (a_first_use_race_converges_and_a_far_ladle_is_corrected) {
    using namespace game;
    using enum SaunaAction;
    sauna_test::Visit v;
    v.a.act (split);
    v.b.act (light);
    v.tick (50);
    MOPPE_CHECK (v.a.stove.burning () && v.b.stove.burning ());
    MOPPE_CHECK (v.a.stove.stack == 11 && v.b.stove.stack == 11);
    v.a.feet = position (Vec3 (50, 0, 0));
    v.tick (6);
    v.a.act (pour);
    MOPPE_CHECK (v.a.stove.ladles () == 9);
    v.tick (18);
    MOPPE_CHECK (v.b.stove.ladles () == 10 && v.a.stove.ladles () == 10);
    MOPPE_CHECK (v.b.heard (pour) == 0);
    v.c.join (v.hub, 33);
    v.c.link->set_world (777);
    v.tick (60);
    MOPPE_CHECK (!v.c.stove.burning () && v.c.cues.empty ());
  }

  MOPPE_TEST (a_first_click_on_join_cannot_replace_a_hot_stove) {
    using namespace game;
    using enum SaunaAction;
    sauna_test::Visit v ({ .shared_channel = true });
    v.a.act (light);
    v.a.stove.advance (53.15f * u::s);
    v.tick (120);
    const auto hot = v.a.stove.stones;
    v.c.join (v.hub, 33);
    // Higher ID, but has yet to hear the room's first checkpoint.
    v.c.act (split);
    v.tick (65);
    for (auto* guest : { &v.a, &v.b, &v.c }) {
      MOPPE_CHECK (guest->stove.stones == hot && guest->stove.stack == 11);
      MOPPE_CHECK (guest->heard (split) == (guest == &v.c ? 0 : 1));
    }

    // Multiple laps in both directions. The resting posture, not the
    // old walking position, puts this guest beside the stones.
    v.c.feet = position (Vec3 (50, 0, 50));
    v.c.bench = position (Vec3 (499.f, .91f, -499.f));
    v.tick (8);
    v.c.act (toggle_door);
    v.tick (24);
    MOPPE_CHECK (v.a.heard (toggle_door) == 1 && v.b.heard (toggle_door) == 1);
    MOPPE_CHECK (!v.c.heard (toggle_door));
    MOPPE_CHECK (v.a.stove.door_open && v.b.stove.door_open);
    v.c.act (pour);
    v.tick (33);
    MOPPE_CHECK (v.a.stove.steam > proportion_t {});
    MOPPE_CHECK (v.a.stove.stones == v.c.stove.stones);
    MOPPE_CHECK (v.b.heard (pour) == 1 && !v.c.heard (pour));

    // Everyone leaves with an unconfirmed pour in flight. Its sender
    // can keep tending, and a new visitor inherits the resulting heat.
    v.c.act (pour);
    v.a.link.reset ();
    v.b.link.reset ();
    v.tick (115);
    v.c.act (feed);
    v.b.stove = {};
    v.b.join (v.hub, 44);
    v.tick (50);
    MOPPE_CHECK (v.b.stove.ladles () == 8);
    MOPPE_CHECK (v.b.stove.logs () == v.c.stove.logs ());
    MOPPE_CHECK (v.b.stove.stones == v.c.stove.stones);
  }

  MOPPE_TEST (only_current_friends_can_update_the_shared_room) {
    using namespace game;
    sauna_test::Visit v;
    SaunaPacket p;
    p.world = 123;
    p.player = p.keeper = 11;
    p.sequence = 0xfffffffeu;
    p.revision = 1;
    MOPPE_CHECK (p.stove.apply (SaunaAction::light));
    v.hub.enqueue ("11", "22", encode_sauna (p));
    p.sequence = 1; // wrap
    p.stove.advance (55.f * u::s);
    v.hub.enqueue ("11", "22", encode_sauna (p));
    // An overtaken datagram, wrong endpoint, wrong world and unknown
    // player cannot replace the last valid checkpoint, even by claiming
    // a newer stove revision.
    p.stove = {};
    p.sequence = 0xffffffffu;
    p.revision = 12;
    v.hub.enqueue ("11", "22", encode_sauna (p));
    p.sequence = 2;
    v.hub.enqueue ("other", "22", encode_sauna (p));
    p.world = 777;
    v.hub.enqueue ("11", "22", encode_sauna (p));
    p.world = 123;
    p.player = p.keeper = 33;
    v.hub.enqueue ("33", "22", encode_sauna (p));
    v.b.tick ();
    MOPPE_CHECK (v.b.stove.ready ());
    MOPPE_CHECK (!v.b.link->heard_elsewhere ());
    MOPPE_CHECK (v.b.link->peer_count () == 1);

    // Reusing a link in another world drops both inbox and authority.
    v.b.link->set_world (777);
    v.b.stove = {};
    v.tick (60);
    MOPPE_CHECK (!v.b.stove.burning ());
    MOPPE_CHECK (v.b.link->peer_count () == 0);
  }

  MOPPE_TEST (sauna_bathers_share_the_bench_even_if_they_sit_together) {
    using namespace game;
    const SaunaSite site { .at = position (Vec3 (99.f, 4.f, 1.f)),
                           .forward = unit_direction (Vec3 (1.f, 0.f, 0.f)) };
    const auto period = plan_extent (100.f * u::m, 100.f * u::m);
    const auto spot = [&] (meters_t x) {
      return terrain::nearest_image (
        site.world (displacement (x, .455f * u::m, -1.34f * u::m)),
        position (Vec3 (-301.f, 4.f, 401.f)),
        period);
    };
    const auto middle = sauna_bench_x (site, period, {}, 1);
    MOPPE_CHECK (middle && *middle == -.69f * u::m);
    const auto here = spot (*middle);
    std::array<CompanionSnapshot, 4> others;
    for (std::size_t i = 0; i < others.size (); ++i) {
      others[i].player = 8 - 2 * i;
      others[i].place_rest.kind = PlaceRest::Kind::bench;
      others[i].place_rest.seat = here;
    }
    const auto claim = [&] (std::uint64_t id) {
      return sauna_bench_x (site, period, others, id, here);
    };
    // Two simultaneous claims: one keeps the seat, the other yields.
    MOPPE_CHECK (claim (1) == middle);
    const auto left = claim (3);
    const auto right = claim (5);
    const auto end = claim (7);
    MOPPE_CHECK (left && right && end && *end < *left && *left < *middle &&
                 *middle < *right && !claim (9));
    // Arriving after the fact never dislodges a seated friend, even if
    // we have the lowest ID. Nor do we slide back to centre on departure.
    MOPPE_CHECK (sauna_bench_x (site, period, others, 1) == left);
    others[0].place_rest.seat = spot (*left);
    others[1].place_rest.seat = spot (*right);
    others[2].place_rest.seat = spot (*end);
    MOPPE_CHECK (!sauna_bench_x (site, period, others, 1));
    others[3].place_rest.kind = PlaceRest::Kind::none;
    MOPPE_CHECK (sauna_bench_x (site, period, others, 1) == middle);
    MOPPE_CHECK (sauna_bench_x (site, period, {}, 4, spot (*end)) == end);
  }

  MOPPE_TEST (only_a_present_sitter_can_hurry_the_shared_sauna) {
    using namespace game;
    const SaunaSite hut { .at = position (Vec3 (99.f, 4.f, 1.f)),
                          .forward = unit_direction (Vec3 (1.f, 0.f, 0.f)) };
    const auto period = plan_extent (100.f * u::m, 100.f * u::m);
    const auto wrapped = [&] (displacement_t v) {
      return terrain::nearest_image (
        hut.world (v), position (Vec3 (-301.f, 4.f, 401.f)), period);
    };
    constexpr auto natural = 1.f * scale_factor[one];
    constexpr auto fast = 24.f * scale_factor[one];
    CompanionSnapshot p;
    p.player = 77;
    p.walker = WalkerPose {};
    p.walker->position = wrapped (displacement_t {});
    p.place_rest.kind = PlaceRest::Kind::bench;
    p.place_rest.seat =
      wrapped (displacement (-.69f * u::m, .455f * u::m, -1.34f * u::m));
    p.place_rest_load = 1.f * proportion[one];
    p.signals.brake = p.signals.right = true;
    const auto plain = encode (p);
    p.sauna_pace = fast;
    const auto quick = encode (p);
    MOPPE_CHECK (quick.size () == plain.size ());
    // The high nibble of a single existing byte is the only change.
    int changes = 0;
    for (std::size_t i = 0; i < plain.size (); ++i)
      if (plain[i] != quick[i]) {
        ++changes;
        MOPPE_CHECK ((plain[i] ^ quick[i]) == 0xf0);
      }
    const auto idle = decode (plain);
    MOPPE_CHECK (changes == 1 && idle && idle->sauna_pace == natural);
    CompanionTrack track;
    auto now = link_time (1.);
    const auto update = [&] {
      now += .05 * u::s;
      p.sent = now;
      ++p.sequence;
      auto q = decode (encode (p));
      MOPPE_CHECK (q && q->signals.brake && q->signals.right);
      track.push (*q, now);
      return sauna_pace (track, now, hut, period);
    };
    MOPPE_CHECK (update () == fast);
    MOPPE_CHECK (sauna_pace (track, now + .5 * u::s, hut, period) == natural);
    p.walker->swimming = true;
    MOPPE_CHECK (update () == natural);
    p.walker->swimming = false;
    MOPPE_CHECK (update () == fast);
    const auto early = p;
    p.sauna_pace = natural;
    MOPPE_CHECK (update () == natural);
    track.push (early, now);
    MOPPE_CHECK (sauna_pace (track, now, hut, period) == natural);
    p.sauna_pace = fast;
    p.walker->position =
      wrapped (displacement (0.f * u::m, 0.f * u::m, 2.8f * u::m));
    MOPPE_CHECK (update () == natural);
    for (const auto& chair : sauna_chairs ()) {
      const auto x = x_of (chair.cushion);
      p.place_rest.seat =
        wrapped (displacement (x, meters_t {}, z_of (chair.cushion)));
      MOPPE_CHECK (update () == natural);
      p.walker->position =
        wrapped (displacement (x, meters_t {}, 3.76f * u::m));
      MOPPE_CHECK (update () == fast);
    }
    p.place_rest.kind = PlaceRest::Kind::none;
    MOPPE_CHECK (update () == natural);
  }

  MOPPE_TEST (sauna_hands_follow_the_pose_clock_without_spending_water) {
    using namespace game;
    sauna_test::Visit v;
    const auto now = v.hub.now ();
    SaunaRoom pouring;
    MOPPE_CHECK (pouring.lift ());
    pouring.dip = .4f * u::s;
    auto first = SaunaHands::start (pouring, now);
    first.player = 11;
    first.world = 123;
    auto data = encode_hands (first);
    MOPPE_CHECK (data.size () <= 32);
    MOPPE_CHECK (!decode (data) && !foreign_wire_version (data));
    for (std::size_t n = 0; n < data.size (); ++n)
      MOPPE_CHECK (!decode_hands (std::span (data).first (n)));
    SaunaRoom guest;
    auto sample = [&] (link_time_t at) {
      guest = {};
      return v.b.link->sample_sauna (11, at, guest);
    };
    v.hub.enqueue ("other", "22", data);
    v.b.tick ();
    MOPPE_CHECK (!sample (now));
    v.hub.enqueue ("11", "22", data);
    v.b.tick ();
    MOPPE_CHECK (!sample (now - .6 * u::s));
    MOPPE_CHECK (sample (now));
    MOPPE_CHECK (abs (guest.dip - pouring.dip) < .001f * u::s);
    MOPPE_CHECK (sample (now + 1. * u::s));
    MOPPE_CHECK (guest.dip > SaunaRoom::contact);
    MOPPE_CHECK (guest.heat.ladles () == Sauna::bucket_capacity);
    MOPPE_CHECK (!sample (now + 2.7 * u::s));

    // The following cue can arrive before the first motion has settled
    // in the interpolated picture. Repeats cannot wind the hands back.
    SaunaRoom loading;
    MOPPE_CHECK (loading.stove.start (loading.heat, SaunaAction::feed));
    auto next = SaunaHands::start (loading, now + 2.4 * u::s);
    next.world = first.world;
    next.player = first.player;
    v.hub.enqueue ("11", "22", encode_hands (next));
    v.hub.enqueue ("11", "22", data);
    v.b.tick ();
    MOPPE_CHECK (sample (now + 2.3 * u::s) && guest.pouring ());
    MOPPE_CHECK (sample (now + 2.8 * u::s) && guest.stove.active ());
    MOPPE_CHECK (guest.stove.action == SaunaAction::feed);
    MOPPE_CHECK (guest.stove.splits == loading.stove.splits &&
                 guest.stove.logs == loading.stove.logs);
    MOPPE_CHECK (abs (guest.stove.age - .4f * u::s) < .001f * u::s);
    MOPPE_CHECK (!sample (now + 6. * u::s));
    next.action = SaunaAction::toggle_door;
    MOPPE_CHECK (!decode_hands (encode_hands (next)));
    next.action = SaunaAction::feed;
    next.logs = Sauna::log_capacity + 1;
    MOPPE_CHECK (!decode_hands (encode_hands (next)));
    v.b.link->set_world (987);
    MOPPE_CHECK (!sample (now));
  }

  MOPPE_TEST (a_late_arrival_sees_the_climber_and_the_parked_pack) {
    using namespace game;
    const SaunaSite hut { .at = position (Vec3 (99, 0, 1)),
                          .forward = unit_direction (Vec3 (0, 0, 1)) };
    const auto period = plan_extent (100.f * u::m, 100.f * u::m);
    for (bool up : { false, true }) {
      sauna_test::Visit v;
      SaunaRoom trip;
      trip.area = up ? SaunaArea::lobby : SaunaArea::loft;
      MOPPE_CHECK (trip.pack.hang (2));
      trip.pack.advance (SaunaPack::duration);
      MOPPE_CHECK (trip.climb (up));
      v.a.room = &trip;
      const auto began = v.hub.now () - 4.1 * u::s;
      v.c.join (v.hub, 33);
      for (int i = 0; i < 18; ++i) {
        trip.travelled = mp_units::value_cast<float> (v.hub.now () - began);
        v.a.feet = hut.world (sauna_ladder::at (trip.progress ()));
        v.tick (1);
      }
      const auto picture = v.hub.now () - .13 * u::s;
      SaunaRoom visitor;
      MOPPE_CHECK (v.c.link->sample_sauna (11, picture, visitor));
      MOPPE_CHECK (visitor.ladder == trip.ladder);
      MOPPE_CHECK (abs (visitor.travelled - (picture - began)) < .001 * u::s);
      MOPPE_CHECK (visitor.pack.hanging () && visitor.pack.peg == 2);
      MOPPE_CHECK (!visitor.stove.active () && !visitor.pouring ());

      WalkerPose walker;
      walker.position = hut.world (sauna_ladder::at (visitor.progress ()));
      const auto pose = sauna_performance (hut, visitor, walker, period);
      MOPPE_CHECK (pose && pose->climb == visitor.progress ());
      walker.position = hut.at;
      MOPPE_CHECK (!sauna_performance (hut, visitor, walker, period));
      SaunaRoom local;
      SaunaCast cast;
      cast.offer (11, *pose, local, {});
      MOPPE_CHECK (cast.ladder_busy () && cast.peg_taken (2));
      MOPPE_CHECK (cast.performing (11) &&
                   cast.performing (11)->climb == visitor.progress ());
      MOPPE_CHECK (!cast.scene (local).busy ());

      // Losing a ladder race must not lose a different hook, nor
      // occupy the dipper or firebox on the winner's behalf.
      SaunaCast next;
      auto contender = *pose;
      contender.pack.peg = 3;
      next.offer (1, contender, local, cast);
      next.offer (11, *pose, local, cast);
      MOPPE_CHECK (next.performing (11) && next.performing (11)->climb);
      MOPPE_CHECK (next.performing (1) && !next.performing (1)->handling ());
      MOPPE_CHECK (next.peg_taken (3));
      SaunaPerformance dip {};
      dip.dip = .48f * u::s;
      next.offer (9, dip, local, cast);
      MOPPE_CHECK (next.scene (local).pouring ());

      // A stale final frame must not lock out another climber.
      v.hub.advance (.8 * u::s);
      visitor = {};
      MOPPE_CHECK (!v.c.link->sample_sauna (11, picture, visitor));
    }
  }

  MOPPE_TEST (the_hook_heartbeat_survives_loss_and_coexists_with_the_ladle) {
    using namespace game;
    sauna_test::Visit v;
    SaunaRoom room;
    v.a.room = &room;
    MOPPE_CHECK (room.pack.hang (1));
    room.pack.advance (SaunaPack::duration);
    v.a.bench = v.a.feet;
    v.tick (6);
    v.c.join (v.hub, 33);
    v.tick (30);
    SaunaRoom visitor;
    MOPPE_CHECK (v.c.link->sample_sauna (11, v.hub.now (), visitor));
    MOPPE_CHECK (visitor.pack.hanging () && visitor.pack.peg == 1);
    v.a.bench.reset ();
    MOPPE_CHECK (room.lift ());
    v.tick (4);
    visitor = {};
    MOPPE_CHECK (v.c.link->sample_sauna (11, v.hub.now (), visitor));
    MOPPE_CHECK (visitor.pack.hanging () && visitor.pouring ());
    room = {};
    // Drop the release itself. Fleet poses alone cannot extend a hook.
    for (int i = 0; i < 6; ++i) {
      v.a.tick ();
      v.hub.drop_for ("33");
      v.b.tick ();
      v.c.tick ();
      v.hub.advance (1.0 / 30.0 * u::s);
    }
    v.tick (90);
    visitor = {};
    MOPPE_CHECK (!v.c.link->sample_sauna (11, v.hub.now (), visitor));
  }

  MOPPE_TEST (visitor_packets_are_bounded_and_do_not_replay) {
    using namespace game;
    sauna_test::Visit v;
    const auto now = v.hub.now ();
    SaunaMotion p { .world = 123, .player = 11, .taken = now, .peg = 4 };
    const auto data = encode_motion (p);
    MOPPE_CHECK (data.size () <= 32);
    MOPPE_CHECK (!decode (data) && !foreign_wire_version (data));
    for (std::size_t n = 0; n < data.size (); ++n)
      MOPPE_CHECK (!decode_motion (std::span (data).first (n)));
    SaunaRoom visitor;
    v.hub.enqueue ("other", "22", data);
    v.b.tick ();
    MOPPE_CHECK (!v.b.link->sample_sauna (11, now, visitor));
    v.hub.enqueue ("11", "22", data);
    v.b.tick ();
    MOPPE_CHECK (v.b.link->sample_sauna (11, now, visitor));
    p.peg = 0;
    p.taken += .1 * u::s;
    v.hub.enqueue ("11", "22", encode_motion (p));
    v.hub.enqueue ("11", "22", data);
    v.b.tick ();
    visitor = {};
    MOPPE_CHECK (!v.b.link->sample_sauna (11, p.taken, visitor));
    p.kind = SaunaMotion::Kind::hang;
    MOPPE_CHECK (!decode_motion (encode_motion (p)));
    p.peg = SaunaPack::count + 1;
    MOPPE_CHECK (!decode_motion (encode_motion (p)));
    p.kind = SaunaMotion::Kind::up;
    p.peg = 0;
    p.age = sauna_ladder::duration;
    MOPPE_CHECK (!decode_motion (encode_motion (p)));

    // Two full fleet greetings can repeat the parked state while the
    // displayed walker still has one foot on the last tread.
    p.taken = now + .2 * u::s;
    p.age -= .1f * u::s;
    p.peg = 2;
    v.hub.enqueue ("11", "22", encode_motion (p));
    p.kind = SaunaMotion::Kind::still;
    p.age = {};
    p.taken += .1 * u::s;
    v.hub.enqueue ("11", "22", encode_motion (p));
    p.taken += .04 * u::s;
    v.hub.enqueue ("11", "22", encode_motion (p));
    v.b.tick ();
    MOPPE_CHECK (v.b.link->sample_sauna (11, now + .25 * u::s, visitor));
    MOPPE_CHECK (visitor.climbing () && visitor.pack.hanging ());
    MOPPE_CHECK (v.b.link->sample_sauna (11, now + .31 * u::s, visitor));
    MOPPE_CHECK (!visitor.climbing () && visitor.pack.hanging ());
  }

  MOPPE_TEST (a_ladle_and_a_firebox_each_have_one_pair_of_hands) {
    using namespace game;
    SaunaRoom local;
    SaunaPerformance dip {};
    dip.dip = .38f * u::s;
    SaunaPerformance load {};
    MOPPE_CHECK (load.stove.start (local.heat, SaunaAction::feed));
    const SaunaCast empty;
    SaunaCast first;
    first.offer (22, dip, local, empty);
    first.offer (11, dip, local, empty);
    MOPPE_CHECK (first.performing (11) && !first.performing (22));
    first.offer (33, load, local, empty);
    MOPPE_CHECK (first.performing (33));
    const auto scene = first.scene (local);
    MOPPE_CHECK (scene.stove.active () && scene.pouring ());
    MOPPE_CHECK (!local.stove.active () && !local.pouring ());
    SaunaCast next;
    next.offer (1, dip, local, first);
    next.offer (11, dip, local, first);
    MOPPE_CHECK (!next.performing (1) && next.performing (11));
    MOPPE_CHECK (local.lift ());
    SaunaCast ours;
    ours.offer (11, dip, local, next);
    ours.offer (33, load, local, next);
    MOPPE_CHECK (!ours.performing (11) && ours.performing (33));
    MOPPE_CHECK (ours.scene (local).dip == seconds_t {});
  }
}
