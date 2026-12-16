#include <moppe/game/companion_codec.hh>
#include <moppe/game/sauna_ladder.hh>
#include <moppe/game/sauna_model.hh>
#include <moppe/game/sauna_peers.hh>
#include <moppe/game/sauna_seat.hh>
#include <moppe/game/sauna_site.hh>

#include <algorithm>
#include <array>
#include <tuple>
#include <utility>

namespace moppe::game {
  scale_factor_t sauna_pace (const CompanionTrack& track,
                             link_time_t now,
                             const SaunaSite& hut,
                             plan_extent_t period) {
    constexpr auto natural = 1.f * scale_factor[one];
    const auto* p = track.latest (now, .35 * u::s);
    if (!p || !(p->sauna_pace > natural) ||
        p->sauna_pace > 24.f * scale_factor[one] ||
        p->mode != Doing::on_foot () || !p->walker || p->walker->swimming ||
        p->lying_down () || p->place_rest.kind != PlaceRest::Kind::bench ||
        p->place_rest_load <= proportion_t {})
      return natural;
    // The standing pose remains the point to which the sitter will rise.
    // Both feet and the claimed bench must belong to this same room.
    const auto feet = hut.local (p->walker->position, period);
    if (on_sauna_bench (p->place_rest, hut, period)) {
      if (abs (x_of (feet)) < sauna_layout::half_width &&
          abs (z_of (feet)) < sauna_layout::half_depth &&
          abs (y_of (feet)) < 1.f * u::m)
        return p->sauna_pace;
      return natural;
    }
    // A porch chair also offers the wait. The sitter's feet stay by
    // the front of their own chair, not on the jetty or a distant bench.
    const auto seat = hut.local (p->place_rest.seat, period);
    for (const auto& chair : sauna_chairs ()) {
      const auto x = x_of (chair.cushion);
      const auto pad = displacement (x, meters_t {}, z_of (chair.cushion));
      const auto front = displacement (x, meters_t {}, 3.76f * u::m);
      if ((seat - pad).magnitude () < .10f * u::m &&
          (feet - front).magnitude () < .25f * u::m)
        return p->sauna_pace;
    }
    return natural;
  }

  std::optional<meters_t>
  sauna_bench_x (const SaunaSite& site,
                 plan_extent_t period,
                 std::span<const CompanionSnapshot> peers,
                 std::uint64_t player,
                 std::optional<position_t> sitting) {
    // Stay clear of the bucket on the lower step. A seat is claimed while
    // still lowering onto it, before the posture has fully settled.
    const auto middle = x_of (sauna_layout::bench);
    constexpr auto pitch = .62f * u::m;
    const std::array seats {
      middle, middle - pitch, middle + pitch, middle - 2 * pitch
    };
    std::array<bool, 4> taken {}, earlier {};
    std::size_t queue = 0;
    for (const auto& peer : peers) {
      if (peer.place_rest.kind != PlaceRest::Kind::bench)
        continue;
      const auto p = site.local (peer.place_rest.seat, period);
      if (abs (z_of (p) - z_of (sauna_layout::bench)) > .30f * u::m ||
          abs (y_of (p) - sauna_layout::step_height) > .30f * u::m)
        continue;
      for (std::size_t i = 0; i < seats.size (); ++i) {
        if (abs (x_of (p) - seats[i]) >= pitch / 2)
          continue;
        taken[i] = true;
        // As on the bus, each earlier pair contesting a place sends
        // another displaced sitter to the free seats ahead of us.
        if (sitting && peer.player < player) {
          queue += earlier[i];
          earlier[i] = true;
        }
      }
    }
    if (sitting) {
      const auto x = x_of (site.local (*sitting, period));
      for (std::size_t i = 0; i < seats.size (); ++i)
        if (!earlier[i] && abs (seats[i] - x) < pitch / 2)
          return seats[i];
    }
    for (std::size_t i = 0; i < seats.size (); ++i)
      if (!taken[i]) {
        if (!queue)
          return seats[i];
        --queue;
      }
    return {};
  }

  SaunaHands SaunaHands::start (const SaunaRoom& room, link_time_t taken) {
    if (room.pouring ())
      return { .began = taken - room.dip, .action = SaunaAction::pour };
    const auto& g = room.stove;
    return { .began = taken - g.age,
             .action = g.action,
             .splits = std::uint8_t (g.splits),
             .logs = std::uint8_t (g.logs),
             .draft_open = g.draft_open };
  }

  bool SaunaHands::sample (link_time_t picture, SaunaRoom& visitor) const {
    if (picture < began || picture - began > 4. * u::s)
      return false;
    const auto age = mp_units::value_cast<float> (picture - began);
    if (action == SaunaAction::pour) {
      if (age >= SaunaRoom::stroke)
        return false;
      visitor.dip = age;
    } else {
      const StoveGesture gesture { action, age, splits, logs, draft_open };
      if (!gesture.active ())
        return false;
      visitor.stove = gesture;
    }
    return true;
  }

  static void visit_hands (auto& io, auto& p) {
    using enum SaunaAction;
    std::uint32_t magic = 0x47504f4d; // MOPG
    std::uint8_t version = 1;
    io.fields (magic, version, p.world, p.player, p.began);
    io.enum_byte (p.action, std::uint8_t (refill) + 1);
    io.fields (p.splits, p.logs, p.draft_open);
    io.check (magic == 0x47504f4d && version == 1 && p.player &&
              (p.action == pour || p.action == feed || p.action == light ||
               p.action == toggle_draft) &&
              p.splits <= Sauna::split_capacity &&
              p.logs <= Sauna::log_capacity);
  }

  std::vector<std::uint8_t> encode_hands (const SaunaHands& p) {
    return wire::encode_with (
      p, [] (auto& io, auto& value) { visit_hands (io, value); }, 32);
  }

  std::optional<SaunaHands> decode_hands (std::span<const std::uint8_t> bytes) {
    return wire::decode_with<SaunaHands> (
      bytes, [] (auto& io, auto& value) { visit_hands (io, value); });
  }

  SaunaMotion SaunaMotion::capture (const SaunaRoom& room, link_time_t taken) {
    SaunaMotion p { .taken = taken };
    const auto& pack = room.pack;
    if (pack.assigned ())
      p.peg = std::uint8_t (pack.peg + 1);
    if (room.climbing ()) {
      p.kind = room.ladder == SaunaRoom::Traverse::up ? Kind::up : Kind::down;
      p.age = room.travelled;
    } else if (pack.moving ()) {
      p.kind = pack.returning ? Kind::take : Kind::hang;
      p.age = pack.returning ? SaunaPack::duration - pack.age : pack.age;
    }
    return p;
  }

  bool SaunaMotion::sample (link_time_t picture, SaunaRoom& visitor) const {
    // Sender time is also the time of the interpolated feet. A repeated
    // motion corrects the phase rather than starting again on arrival.
    const auto elapsed = mp_units::value_cast<float> (picture - began ());
    visitor.pack = {};
    visitor.ladder = SaunaRoom::Traverse::off;
    visitor.travelled = {};
    if (peg && (kind != Kind::hang || elapsed >= seconds_t {})) {
      visitor.pack.hang (peg - 1);
      if (kind != Kind::hang)
        visitor.pack.advance (SaunaPack::duration);
      if (kind == Kind::take && elapsed >= seconds_t {})
        visitor.pack.take ();
      visitor.pack.advance (elapsed);
    }
    if ((kind == Kind::up || kind == Kind::down) && elapsed >= seconds_t {} &&
        elapsed < sauna_ladder::duration) {
      visitor.ladder =
        kind == Kind::up ? SaunaRoom::Traverse::up : SaunaRoom::Traverse::down;
      visitor.travelled = elapsed;
    }
    return visitor.climbing () || visitor.pack.assigned ();
  }

  static void visit_motion (auto& io, auto& p) {
    using enum SaunaMotion::Kind;
    std::uint32_t magic = 0x56504f4d; // MOPV
    std::uint8_t version = 1;
    io.fields (magic, version, p.world, p.player, p.taken, p.age, p.peg);
    io.enum_byte (p.kind, std::uint8_t (down) + 1);
    io.check (magic == 0x56504f4d && version == 1 && p.player &&
              p.peg <= SaunaPack::count && p.age >= seconds_t {});
    if (p.kind == still)
      io.check (p.age == seconds_t {});
    else if (p.kind == hang || p.kind == take)
      io.check (p.peg && p.age < SaunaPack::duration);
    else
      io.check (p.age < sauna_ladder::duration);
  }

  std::vector<std::uint8_t> encode_motion (const SaunaMotion& p) {
    return wire::encode_with (
      p, [] (auto& io, auto& value) { visit_motion (io, value); }, 32);
  }

  std::optional<SaunaMotion>
  decode_motion (std::span<const std::uint8_t> bytes) {
    return wire::decode_with<SaunaMotion> (
      bytes, [] (auto& io, auto& value) { visit_motion (io, value); });
  }

  bool SaunaCast::peg_taken (int index) const {
    return index >= 0 && index < SaunaPack::count &&
           m_packs[index].has_value ();
  }

  int SaunaCast::free_peg () const {
    for (int i = 0; i < SaunaPack::count; ++i)
      if (!peg_taken (i))
        return i;
    return -1;
  }

  void SaunaCast::offer (std::uint64_t player,
                         const SaunaPerformance& pose,
                         const SaunaRoom& local,
                         const SaunaCast& previous) {
    using namespace sauna_layout;
    const auto& p = pose.feet;
    if (x_of (p) < -half_width || x_of (p) > half_width + vestibule_width ||
        abs (z_of (p)) > half_depth || y_of (p) < -.4f * u::m ||
        y_of (p) > 4.6f * u::m)
      return;
    // A real hand action can lose arbitration without taking the pack
    // off its peg. Conversely a contested hook cannot suppress a pour.
    auto hands = pose;
    if (pose.pack.assigned ()) {
      const auto i = pose.pack.peg;
      if (local.peg_taken (i) || peg_taken (i)) {
        hands.pack = {};
      } else {
        auto parked = pose;
        parked.dip = -1.f * u::s;
        parked.stove = {};
        parked.climb.reset ();
        m_packs[i] = Part { player, parked };
      }
    }
    if (pose.pack.moving () || !pose.handling ())
      return;
    // Keep an object in the same hand while it moves. Break a tie on
    // first pickup by ID, independently of connection or packet order.
    const auto claim = [&] (bool reserved, auto& part, const auto& last) {
      if (reserved)
        return;
      const auto rank = [&] (std::uint64_t id) {
        return std::pair { !last || last->player != id, id };
      };
      if (!part || rank (player) < rank (part->player))
        part = Part { player, hands };
    };
    if (pose.climb)
      claim (local.climbing (), m_ladder, previous.m_ladder);
    else if (pose.stove.active ())
      claim (local.stove.active (), m_stove, previous.m_stove);
    else
      claim (local.pouring (), m_dipper, previous.m_dipper);
  }

  const SaunaPerformance* SaunaCast::performing (std::uint64_t player) const {
    if (m_ladder && m_ladder->player == player)
      return &m_ladder->pose;
    if (m_dipper && m_dipper->player == player)
      return &m_dipper->pose;
    if (m_stove && m_stove->player == player)
      return &m_stove->pose;
    for (const auto& pack : m_packs)
      if (pack && pack->player == player)
        return &pack->pose;
    return nullptr;
  }

  SaunaRoom SaunaCast::scene (const SaunaRoom& local) const {
    auto picture = local;
    for (int i = 0; i < SaunaPack::count; ++i)
      picture.occupied[i] = peg_taken (i);
    if (m_dipper)
      picture.dip = m_dipper->pose.dip;
    if (m_stove)
      picture.stove = m_stove->pose.stove;
    return picture;
  }

  // MOPS v1. The log mass, lining and fractional tick are essential for a
  // late joiner to take over with exactly the same residual heat and fuel.
  struct SaunaWire {
    static bool tended (const Sauna& s) {
      return s.stack != Sauna::stack_capacity || s.splits != Sauna {}.splits ||
             s.m_awake || s.burning () || s.entry_open || s.door_open ||
             !s.draft_open || s.ladles () != Sauna::bucket_capacity;
    }

    static void visit (auto& io, auto& p) {
      constexpr auto actions = std::uint8_t (SaunaAction::toggle_entry) + 1;
      std::uint32_t magic = 0x53504f4d;
      std::uint8_t version = 1;
      io.fields (magic, version, p.world, p.sequence, p.player, p.keeper);
      io.check (magic == 0x53504f4d && version == 1 && p.player && p.keeper);
      if (p.keeper != p.player) {
        io.field (p.wish.number);
        io.enum_byte (p.wish.action, actions);
        io.field (p.wish.open);
        io.check (p.wish.number != 0);
        return;
      }
      auto& s = p.stove;
      io.fields (p.revision, s.stack, s.splits, s.m_ladles);
      io.bit_flags (
        s.draft_open, s.door_open, s.m_awake, p.established, s.entry_open);
      const auto temperature = [&] (auto& t) {
        auto degrees = sauna_degrees (t);
        io.field (degrees);
        if constexpr (io.is_reader)
          t = sauna_celsius (degrees);
      };
      temperature (s.stones);
      temperature (s.bench);
      temperature (s.air);
      temperature (s.m_lining);
      io.fields (s.flame,
                 s.embers,
                 s.steam,
                 s.hiss,
                 s.humidity,
                 s.m_wood,
                 s.m_kindling,
                 s.m_coals,
                 s.m_plume,
                 s.m_vapour,
                 s.m_remainder);
      io.bounded_vector (p.receipts, max_companions + 1, [] (auto& w, auto& r) {
        w.fields (r.player, r.number, r.cue);
        w.check (r.player && r.number && r.cue <= actions);
      });
      if constexpr (io.is_reader) {
        for (const auto& r : p.receipts)
          io.check (std::ranges::count (
                      p.receipts, r.player, &SaunaReceipt::player) == 1);
        io.check (p.revision > 0 && p.revision < (1ull << 62) && s.stack >= 0 &&
                  s.stack <= Sauna::stack_capacity && s.splits >= 0 &&
                  s.splits <= Sauna::split_capacity && s.m_ladles >= 0 &&
                  s.m_ladles <= Sauna::bucket_capacity &&
                  s.m_remainder >= seconds_f64_t {} &&
                  s.m_remainder < 1. * u::s);
        for (auto t : { s.stones, s.bench, s.air, s.m_lining })
          io.check (t >= sauna_celsius (-120) && t <= sauna_celsius (1500));
        for (auto f : { s.flame, s.embers, s.steam, s.hiss, s.humidity })
          io.check (f >= proportion_t {} && f <= 1.f * proportion[one]);
        for (auto mass :
             { s.m_wood, s.m_kindling, s.m_coals, s.m_plume, s.m_vapour })
          io.check (mass >= kilograms_t {} && mass <= 100.f * u::kg);
        io.check (s.m_wood + s.m_kindling <=
                  Sauna::split_mass * Sauna::log_capacity + .001f * u::kg);
      }
    }
  };

  std::vector<std::uint8_t> encode_sauna (const SaunaPacket& p) {
    return wire::encode_with (
      p,
      [] (auto& io, auto& value) { SaunaWire::visit (io, value); },
      p.player == p.keeper ? 256 : 40);
  }

  std::optional<SaunaPacket>
  decode_sauna (std::span<const std::uint8_t> bytes) {
    return wire::decode_with<SaunaPacket> (
      bytes, [] (auto& io, auto& value) { SaunaWire::visit (io, value); });
  }

  bool SaunaWish::perform (Sauna& s) const {
    // Two people reaching for the closed door both mean to open it.
    if ((action == SaunaAction::toggle_entry && s.entry_open == open) ||
        (action == SaunaAction::toggle_door && s.door_open == open) ||
        (action == SaunaAction::toggle_draft && s.draft_open == open))
      return false;
    return s.apply (action);
  }

  const SaunaReceipt* SaunaPeers::receipt (std::uint64_t player) const {
    for (const auto& r : m_receipts)
      if (r.player == player)
        return &r;
    return nullptr;
  }

  void SaunaPeers::confirm (std::uint64_t player,
                            const SaunaWish& wish,
                            bool accepted,
                            link_time_t now) {
    std::erase_if (m_receipts, [=] (auto& r) { return r.player == player; });
    if (m_receipts.size () == max_companions + 1)
      m_receipts.erase (m_receipts.begin ());
    const auto cue = std::uint8_t (accepted ? int (wish.action) + 1 : 0);
    m_receipts.push_back ({ player, wish.number, cue, now + .56 * u::s });
    ++m_revision;
    m_send = now;
  }

  // The actual stove stays with the world when dropping a connection.
  // An existing single-player fire can be shared as soon as a friend joins.
  void SaunaPeers::resume (const Sauna& s, std::uint64_t me) {
    if (!m_keeper && SaunaWire::tended (s)) {
      m_keeper = me;
      m_revision = 1;
      m_established = true;
    }
  }

  bool SaunaPeers::tend (Sauna& s,
                         SaunaAction action,
                         std::uint64_t me,
                         link_time_t now) {
    resume (s, me);
    // Never evict an unacknowledged request to make room for a later one.
    constexpr std::size_t max_wishes = 32;
    if ((m_keeper && m_keeper != me && m_local.size () == max_wishes) ||
        !s.apply (action))
      return false;
    if (!m_keeper)
      m_keeper = me;
    // Predict once locally. Keep a short history even as keeper: two
    // simultaneous first uses can begin before either sees the other.
    SaunaWish wish { ++m_number,
                     action,
                     action == SaunaAction::toggle_entry  ? s.entry_open
                     : action == SaunaAction::toggle_door ? s.door_open
                                                          : s.draft_open,
                     now };
    if (m_local.size () == max_wishes) {
      m_established = true;
      m_local.erase (m_local.begin ());
    }
    m_local.push_back (wish);
    if (m_keeper == me)
      confirm (me, wish, true, now);
    m_send = now;
    return true;
  }

  std::optional<SaunaPacket>
  SaunaPeers::share (Sauna& s,
                     position_t at,
                     plan_extent_t period,
                     std::uint64_t me,
                     link_time_t now,
                     bool connected,
                     bool keeper_present,
                     std::vector<SaunaAction>& cues) {
    resume (s, me);
    // A first click while connecting must not displace a room that has
    // been simmering for minutes. Allow a full contact timeout for fleet
    // discovery, and another for a missed checkpoint, before giving up
    // the option to replay competing first actions as requests.
    if (m_keeper == me && !m_local.empty ()) {
      if (now - m_local.front ().made > CompanionTrack::patience)
        m_established = true;
      std::erase_if (m_local, [=] (const auto& w) {
        return now - w.made > 2 * CompanionTrack::patience;
      });
    }

    const auto previous = m_keeper;
    for (const auto& p : incoming) {
      if (p.player != p.keeper)
        continue;
      if (std::tie (p.established, p.revision, p.keeper) <
          std::tie (m_established, m_revision, m_keeper)) {
        // Promptly settle a first-use race even when a heartbeat was lost.
        if (m_keeper == me)
          m_send = now;
        continue;
      }
      if (m_keeper != p.keeper)
        m_send = now;
      m_established = p.established;
      m_keeper = p.keeper;
      m_revision = p.revision;
      m_heard = now;
      for (const auto& r : p.receipts) {
        const auto* old = receipt (r.player);
        if (r.player == me) {
          m_number = std::max (m_number, r.number);
          if (std::erase_if (
                m_local, [&] (const auto& w) { return w.number <= r.number; }))
            m_send = now;
        } else if (r.cue && (!old || r.number > old->number)) {
          const auto action = SaunaAction (r.cue - 1);
          // A simultaneous reach for the same latch means one click.
          if ((action != SaunaAction::toggle_entry ||
               s.entry_open != p.stove.entry_open) &&
              (action != SaunaAction::toggle_door ||
               s.door_open != p.stove.door_open) &&
              (action != SaunaAction::toggle_draft ||
               s.draft_open != p.stove.draft_open))
            cues.push_back (action);
        }
      }
      s = p.stove;
      m_receipts = p.receipts;
      for (auto& r : m_receipts)
        r.cue = 0;
      // Rebase remaining local predictions. This may silently correct a
      // stale prediction (the other visitor took the last ladle).
      for (const auto& wish : m_local)
        wish.perform (s);
    }
    if (m_keeper && m_keeper != me && m_keeper == previous &&
        (!keeper_present || now - m_heard > 2 * CompanionTrack::patience)) {
      // Keep playing from the last full checkpoint plus any pending local
      // predictions. Active peer traffic buys a lost heartbeat more time.
      m_keeper = me;
      m_established = true;
      if (!m_local.empty ())
        confirm (me, m_local.back (), false, now);
      m_send = now;
    }
    if (m_keeper == me)
      for (const auto& p : incoming) {
        if (p.keeper != me || p.player == me)
          continue;
        const auto* old = receipt (p.player);
        if (old && p.wish.number <= old->number) {
          m_send = now; // The receipt might have been lost.
          continue;
        }
        const bool near =
          p.on_foot && length (terrain::torus_offset (
                         plan (at), plan (*p.on_foot), period)) <= 10.f * u::m;
        const bool accepted = near && p.wish.perform (s);
        confirm (p.player, p.wish, accepted, now);
        if (accepted)
          cues.push_back (p.wish.action);
      }
    incoming.clear ();
    if (!connected || !m_keeper || now < m_send)
      return std::nullopt;
    SaunaPacket packet;
    packet.player = me;
    packet.keeper = m_keeper;
    if (me == m_keeper) {
      packet.stove = s;
      packet.established = m_established;
      packet.revision = m_revision;
      packet.receipts = m_receipts;
      bool fresh = false;
      for (auto& r : packet.receipts) {
        if (r.until < now)
          r.cue = 0;
        fresh |= r.cue != 0;
      }
      m_send = now + (fresh ? .11 : .73) * u::s;
    } else {
      if (m_local.empty ())
        return std::nullopt;
      packet.wish = m_local.front ();
      m_send = now + .10 * u::s;
    }
    return packet;
  }
}
