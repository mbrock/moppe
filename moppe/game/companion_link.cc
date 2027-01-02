#include <moppe/game/companion_codec.hh>
#include <moppe/game/companion_link.hh>
#include <moppe/game/sauna_peers.hh>
#include <moppe/platform/voice.hh>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <random>
#include <utility>

namespace moppe::game {
  namespace {
    namespace link_impl {
      using Clock = std::chrono::steady_clock;

      constexpr duration_t speaking_interval = 1.0 / 30.0 * si::second;
      constexpr duration_t calling_interval = 0.5 * si::second;
      constexpr duration_t intro_interval = 1.0 * si::second;
      constexpr duration_t wildfire_interval = 0.5 * si::second;

      // "MOPP": tiny peer-introduction datagram for direct UDP meshes.
      constexpr std::uint32_t intro_magic = 0x50504f4dU;
      constexpr std::uint8_t intro_version = 1;

      std::uint64_t random_player_id () {
        std::random_device entropy;
        std::uint64_t id = 0;
        while (id == 0) {
          id = (static_cast<std::uint64_t> (entropy ()) << 32) ^ entropy () ^
               static_cast<std::uint64_t> (
                 Clock::now ().time_since_epoch ().count ());
        }
        return id;
      }

      template <class Pose>
      bool pose_changed (const Pose& a, const Pose& b) {
        if (length2 (position_value (a.position) -
                     position_value (b.position)) > 1e-4f)
          return true;
        if constexpr (requires { a.render_orientation; }) {
          if (length2 (direction_value (a.render_orientation) -
                       direction_value (b.render_orientation)) > 2.5e-5f)
            return true;
        } else {
          if (length2 (direction_value (a.forward) -
                       direction_value (b.forward)) > 2.5e-5f)
            return true;
        }
        if constexpr (requires { a.trailer_position; }) {
          if (length2 (position_value (a.trailer_position) -
                       position_value (b.trailer_position)) > 1e-4f)
            return true;
        }
        return false;
      }

      bool customization_equal (const PlayerCustomization& a,
                                const PlayerCustomization& b) {
        if (!(a.avatar == b.avatar))
          return false;
        for (int i = 0; i < machine_count; ++i) {
          const VehiclePaint& pa = a.vehicle.paints[i];
          const VehiclePaint& pb = b.vehicle.paints[i];
          if (pa.paint != pb.paint || pa.finish != pb.finish ||
              pa.rims != pb.rims)
            return false;
        }
        return true;
      }

      bool wildfire_entry_urgent (const WildfireTreeSnapshot& now,
                                  const WildfireTreeSnapshot& prev) {
        return now.extinguished != prev.extinguished ||
               now.wetness > prev.wetness + 0.06f * proportion[one];
      }

      std::vector<std::size_t>
      urgent_wildfire_indices (std::span<const WildfireTreeSnapshot> current,
                               std::span<const WildfireTreeSnapshot> previous) {
        std::vector<std::size_t> urgent;
        for (std::size_t i = 0; i < current.size (); ++i) {
          if (i >= previous.size () ||
              wildfire_entry_urgent (current[i], previous[i]))
            urgent.push_back (i);
        }
        return urgent;
      }

      std::vector<std::uint8_t> encode_intro (
        std::uint32_t world,
        std::span<const std::pair<std::uint32_t, std::uint16_t>> peers) {
        std::vector<std::uint8_t> bytes;
        const std::size_t count = std::min<std::size_t> (peers.size (), 16);
        bytes.reserve (10 + count * 6);
        const auto put_u32 = [&] (std::uint32_t v) {
          bytes.push_back (static_cast<std::uint8_t> (v & 0xFFu));
          bytes.push_back (static_cast<std::uint8_t> ((v >> 8) & 0xFFu));
          bytes.push_back (static_cast<std::uint8_t> ((v >> 16) & 0xFFu));
          bytes.push_back (static_cast<std::uint8_t> ((v >> 24) & 0xFFu));
        };
        const auto put_u16 = [&] (std::uint16_t v) {
          bytes.push_back (static_cast<std::uint8_t> (v & 0xFFu));
          bytes.push_back (static_cast<std::uint8_t> ((v >> 8) & 0xFFu));
        };
        put_u32 (intro_magic);
        bytes.push_back (intro_version);
        put_u32 (world);
        bytes.push_back (static_cast<std::uint8_t> (count));
        for (std::size_t i = 0; i < count; ++i) {
          put_u32 (peers[i].first);
          put_u16 (peers[i].second);
        }
        return bytes;
      }

      bool decode_intro (std::span<const std::uint8_t> bytes,
                         std::uint32_t& world,
                         std::vector<PeerEndpoint>& endpoints) {
        if (bytes.size () < 10)
          return false;
        const auto get_u32 = [&] (std::size_t at) -> std::uint32_t {
          return static_cast<std::uint32_t> (bytes[at]) |
                 (static_cast<std::uint32_t> (bytes[at + 1]) << 8) |
                 (static_cast<std::uint32_t> (bytes[at + 2]) << 16) |
                 (static_cast<std::uint32_t> (bytes[at + 3]) << 24);
        };
        const auto get_u16 = [&] (std::size_t at) -> std::uint16_t {
          return static_cast<std::uint16_t> (bytes[at]) |
                 static_cast<std::uint16_t> (bytes[at + 1] << 8);
        };
        if (get_u32 (0) != intro_magic || bytes[4] != intro_version)
          return false;
        world = get_u32 (5);
        const std::size_t count = bytes[9];
        if (bytes.size () != 10 + count * 6)
          return false;
        for (std::size_t i = 0; i < count; ++i) {
          const std::size_t at = 10 + i * 6;
          endpoints.push_back (
            format_ipv4_endpoint (get_u32 (at), get_u16 (at + 4)));
        }
        return true;
      }
    }
  }

  struct CompanionLink::State {
    struct Peer {
      std::uint64_t player = 0;
      std::uint32_t sequence = 0;
      PeerEndpoint endpoint;
      link_time_t heard_at = link_time (-1e9);
      FleetPoses last_fleet {};
      FleetEquip last_equip {};
      std::optional<PlayerCustomization> last_customization;
      std::optional<GardenSignal> last_garden;
      std::uint32_t seen_fleet_mask = 0;
      std::uint32_t parking_marks = 0;
      std::optional<position_t> on_foot;
      link_time_t tagged_at = link_time (-10);
      std::optional<std::uint32_t> tag_sequence;
      std::optional<std::uint32_t> voice_sequence;
      std::optional<std::uint32_t> sauna_sequence;
      link_time_t pose_time = link_time (0);
      std::optional<SaunaHands> hands, prior;
      std::optional<SaunaMotion> motion, previous_motion;
      link_time_t motion_change = link_time (0);
    };

    std::unique_ptr<PeerTransport> transport;
    ClockFn clock;
    link_impl::Clock::time_point began = link_impl::Clock::now ();
    std::uint64_t player = 0;
    std::uint32_t sequence = 0;
    WorldSummary world {};
    bool world_set = false;
    bool elsewhere = false;
    std::optional<WorldSummary> elsewhere_info;
    link_time_t sent = link_time (-1e9);
    link_time_t last_call = link_time (-1e9);
    link_time_t last_intro = link_time (-1e9);
    std::vector<Peer> peers;
    SaunaPeers sauna;
    link_time_t tagged_at = link_time (-10);
    std::uint32_t tag_sequence = 0;
    std::uint32_t voice_sequence = 0;
    std::uint32_t sauna_sequence = 0;
    link_time_t hands_due = link_time (-1e9);
    SaunaMotion sent_motion;
    std::vector<PeerEndpoint> introduced;
    // Outgoing fleet delta state.
    FleetPoses last_sent_fleet {};
    FleetEquip last_sent_equip {};
    std::optional<PlayerCustomization> last_sent_customization;
    std::vector<WildfireTreeSnapshot> last_sent_wildfires;
    link_time_t last_wildfire_sent = link_time (-1e9);
    std::size_t wildfire_cursor = 0;
    bool has_last_sent = false;
    int parked_cursor = 0;
    int full_sync_needed = 1;

    link_time_t now () const {
      if (clock)
        return clock ();
      return link_time (
        std::chrono::duration<double> (link_impl::Clock::now () - began)
          .count ());
    }

    void expire_peers (link_time_t t) {
      std::erase_if (peers, [t] (const Peer& peer) {
        return t - peer.heard_at >= CompanionTrack::patience;
      });
    }

    bool speaking (link_time_t t) const {
      return std::ranges::any_of (peers, [t] (const Peer& peer) {
        return t - peer.heard_at < CompanionTrack::patience;
      });
    }

    Peer* find_peer (std::uint64_t id) {
      for (Peer& peer : peers)
        if (peer.player == id)
          return &peer;
      return nullptr;
    }

    bool knows_endpoint (const PeerEndpoint& ep) const {
      for (const Peer& peer : peers)
        if (peer.endpoint == ep)
          return true;
      return false;
    }

    std::uint32_t choose_fleet_mask (const CompanionSnapshot& snapshot,
                                     bool force_full) {
      if (force_full || !has_last_sent || full_sync_needed > 0) {
        if (full_sync_needed > 0)
          --full_sync_needed;
        return all_machines_mask;
      }
      std::uint32_t mask = 0;
      if (const std::optional<Machine> driven = driven_machine (snapshot.mode))
        mask |= (1u << static_cast<unsigned> (*driven));
      if (snapshot.sling_hooked)
        mask |= (1u << static_cast<unsigned> (snapshot.sling_load));
      if (const auto load = snapshot.equip.crane_truck.load)
        mask |= (1u << static_cast<unsigned> (*load));
      for_each_machine_across (
        [&] (Machine m, const auto& now_pose, const auto& prev_pose) {
          if (link_impl::pose_changed (now_pose, prev_pose))
            mask |= (1u << static_cast<unsigned> (m));
        },
        snapshot.fleet,
        last_sent_fleet);
      mask |= changed_equip_mask (snapshot.equip, last_sent_equip);
      // Always refresh two parked machines round-robin so every machine
      // stays fresh across packet loss within ~0.16 s.
      for (int step = 0; step < 2; ++step) {
        mask |= (1u << parked_cursor);
        parked_cursor = (parked_cursor + 1) % machine_count;
      }
      return mask;
    }

    void send_introductions (link_time_t t) {
      if (transport->shared_channel () || peers.size () < 2 ||
          t - last_intro < link_impl::intro_interval)
        return;
      last_intro = t;
      for (const Peer& recipient : peers) {
        std::vector<std::pair<std::uint32_t, std::uint16_t>> others;
        for (const Peer& other : peers) {
          if (other.player == recipient.player)
            continue;
          std::uint32_t ip = 0;
          std::uint16_t port = 0;
          if (parse_ipv4_endpoint (other.endpoint, ip, port))
            others.emplace_back (ip, port);
        }
        if (others.empty ())
          continue;
        transport->send_to (recipient.endpoint,
                            link_impl::encode_intro (world.tag, others));
      }
    }
  };

  std::unique_ptr<CompanionLink> CompanionLink::open (const Config& config,
                                                      std::string& error) {
    const std::string target = expand_multiplayer_target (config.address);
    std::unique_ptr<PeerTransport> transport;
    if (is_relay_url (target))
      transport = open_relay_transport (target, error);
    else
      transport = open_udp_transport (target, config.port, error);
    if (!transport)
      return nullptr;
    return attach (std::move (transport));
  }

  std::unique_ptr<CompanionLink>
  CompanionLink::attach (std::unique_ptr<PeerTransport> transport,
                         ClockFn clock,
                         std::uint64_t player_override) {
    if (!transport)
      return nullptr;
    auto state = std::make_unique<State> ();
    state->transport = std::move (transport);
    state->clock = std::move (clock);
    state->player =
      player_override != 0 ? player_override : link_impl::random_player_id ();
    return std::unique_ptr<CompanionLink> (
      new CompanionLink (std::move (state)));
  }

  CompanionLink::CompanionLink (std::unique_ptr<State> state)
      : m_state (std::move (state)) {}

  CompanionLink::~CompanionLink () = default;

  std::uint64_t CompanionLink::player () const {
    return m_state->player;
  }

  link_time_t CompanionLink::now () const {
    return m_state->now ();
  }

  bool CompanionLink::due () const {
    const link_time_t t = m_state->now ();
    const bool active = m_state->speaking (t);
    return t - m_state->sent >=
           (active ? link_impl::speaking_interval - 0.004 * si::second
                   : link_impl::calling_interval);
  }

  void CompanionLink::send (CompanionSnapshot snapshot,
                            link_time_t taken,
                            const SaunaRoom* room) {
    State& state = *m_state;
    const link_time_t t = state.now ();
    state.expire_peers (t);
    snapshot.player = state.player;
    snapshot.sent = taken;
    if (state.world_set) {
      snapshot.world = state.world.tag;
      snapshot.world_info = state.world;
    }
    state.sent = t;

    const bool active = !state.peers.empty ();
    const bool should_call =
      !state.transport->shared_channel () &&
      state.peers.size () < max_companions &&
      t - state.last_call >= link_impl::calling_interval &&
      (!state.transport->named_endpoint ().has_value () || !active);

    const bool send_full = !active || should_call || !state.introduced.empty ();
    const std::uint32_t chosen_mask =
      state.choose_fleet_mask (snapshot, send_full);

    // Rain can wet Kalna even while everyone is away. Keep discovery and
    // full fleet packets ordinary, and repeat the beds on lighter deltas.
    if (chosen_mask == all_machines_mask || state.sequence % 4 != 1)
      snapshot.garden.reset ();

    // Send customization on full syncs, on change, or at a ~1 Hz heartbeat so
    // steady-state pose deltas stay compact.
    const bool custom_changed =
      snapshot.customization.has_value () &&
      (!state.last_sent_customization.has_value () ||
       !link_impl::customization_equal (*snapshot.customization,
                                        *state.last_sent_customization));
    const bool include_custom =
      snapshot.customization.has_value () &&
      (chosen_mask == all_machines_mask || custom_changed ||
       (state.sequence % 30u) == 0u);
    if (include_custom)
      state.last_sent_customization = snapshot.customization;
    else
      snapshot.customization.reset ();

    // Gossip wildfire state at ~2 Hz, on full syncs, or immediately on tree
    // spread/douse/extinguish changes, slicing into rolling windows under MTU.
    if (!snapshot.wildfires.empty ()) {
      const std::vector<std::size_t> urgent =
        link_impl::urgent_wildfire_indices (snapshot.wildfires,
                                            state.last_sent_wildfires);
      const bool wildfire_changed =
        !urgent.empty () ||
        snapshot.wildfires.size () != state.last_sent_wildfires.size ();
      const bool wildfire_due =
        t - state.last_wildfire_sent >= link_impl::wildfire_interval;
      if (chosen_mask == all_machines_mask || wildfire_changed ||
          wildfire_due) {
        const std::vector<WildfireTreeSnapshot> full_wf = snapshot.wildfires;
        if (full_wf.size () > companion_wildfire_window) {
          std::vector<WildfireTreeSnapshot> slice;
          slice.reserve (companion_wildfire_window);
          std::vector<bool> picked (full_wf.size (), false);
          for (const std::size_t idx : urgent) {
            if (slice.size () >= companion_wildfire_window)
              break;
            picked[idx] = true;
            slice.push_back (full_wf[idx]);
          }
          std::size_t scanned = 0;
          while (slice.size () < companion_wildfire_window &&
                 scanned < full_wf.size ()) {
            const std::size_t idx = state.wildfire_cursor % full_wf.size ();
            state.wildfire_cursor = (idx + 1) % full_wf.size ();
            ++scanned;
            if (!picked[idx]) {
              picked[idx] = true;
              slice.push_back (full_wf[idx]);
            }
          }
          snapshot.wildfires = std::move (slice);
        }
        state.last_sent_wildfires = full_wf;
        state.last_wildfire_sent = t;
      } else {
        snapshot.wildfires.clear ();
      }
    } else {
      state.last_sent_wildfires.clear ();
      state.wildfire_cursor = 0;
    }

    state.last_sent_fleet = snapshot.fleet;
    state.last_sent_equip = snapshot.equip;
    state.has_last_sent = true;

    const auto transmit = [&] (const std::vector<std::uint8_t>& bytes) {
      if (state.transport->shared_channel ()) {
        state.transport->broadcast (bytes);
        return;
      }
      for (const State::Peer& peer : state.peers)
        state.transport->send_to (peer.endpoint, bytes);
      for (const PeerEndpoint& ep : state.introduced)
        if (!state.knows_endpoint (ep))
          state.transport->send_to (ep, bytes);
      if (should_call)
        state.transport->broadcast (bytes);
    };

    // Split full-fleet syncs into three balanced datagrams so every packet on
    // the wire stays well below the 1,200-byte UDP MTU even with full picks,
    // felled trees, equipment, and customization.
    if (chosen_mask == all_machines_mask) {
      constexpr std::uint32_t part_a = 0x007Fu;
      constexpr std::uint32_t part_b = 0xFF80u;
      constexpr std::uint32_t part_c = all_machines_mask & ~(part_a | part_b);
      CompanionSnapshot first = snapshot;
      first.sequence = state.sequence++;
      first.fleet_mask = part_a;
      first.picks.clear ();
      if (snapshot.run || snapshot.sand)
        snapshot.felled.clear ();
      else
        first.felled.clear ();
      first.wildfires.clear ();
      first.chat_seq = 0;
      first.chat_text.clear ();
      transmit (encode (first));

      CompanionSnapshot second = snapshot;
      second.sequence = state.sequence++;
      second.fleet_mask = part_b;
      second.customization.reset ();
      // Keep the sand profile or the shared hill beside the wildfire window.
      if (snapshot.country.active || snapshot.run || snapshot.echo ||
          snapshot.sand || snapshot.pitch.partner)
        snapshot.picks.clear ();
      else
        second.picks.clear ();
      second.felled.clear ();
      second.wildfires.clear ();
      second.chat_seq = 0;
      second.chat_text.clear ();
      transmit (encode (second));

      snapshot.sequence = state.sequence++;
      snapshot.fleet_mask = part_c;
      snapshot.customization.reset ();
      transmit (encode (snapshot));
    } else {
      snapshot.sequence = state.sequence++;
      snapshot.fleet_mask = chosen_mask;
      transmit (encode (snapshot));
    }

    // A short, repeatable cue, independent of the fleet datagram budget.
    // Send it after the pose so a late join can use it straight away.
    if (active && room && (room->pouring () || room->stove.active ())) {
      if (taken >= state.hands_due) {
        auto p = SaunaHands::start (*room, taken);
        p.world = state.world.tag;
        p.player = state.player;
        transmit (encode_hands (p));
        state.hands_due = taken + .16 * u::s;
      }
    } else {
      state.hands_due = taken;
    }

    // A parked pack still belongs in a late joiner's picture. Announce
    // transitions immediately, including a final empty record on release.
    if (active) {
      auto motion = room ? SaunaMotion::capture (*room, taken)
                         : SaunaMotion { .taken = taken };
      const auto& last = state.sent_motion;
      const auto interval =
        motion.kind == SaunaMotion::Kind::still ? .46 * u::s : .12 * u::s;
      if (!motion.same_pose (last) ||
          (motion.active () && (chosen_mask == all_machines_mask ||
                                taken - last.taken >= interval))) {
        motion.world = state.world.tag;
        motion.player = state.player;
        transmit (encode_motion (motion));
        state.sent_motion = motion;
      }
    }

    if (!state.transport->shared_channel ()) {
      state.introduced.clear ();
      if (should_call)
        state.last_call = t;
      state.send_introductions (t);
    }
  }

  bool CompanionLink::tag_player (std::uint64_t player) {
    auto& s = *m_state;
    auto* peer = s.find_peer (player);
    if (!peer || s.now () - peer->tagged_at < 1.0 * u::s)
      return false;
    peer->tagged_at = s.now ();
    std::vector<std::uint8_t> bytes { 'M', 'O', 'P', 'T' };
    wire::WireCodec<true> writer (bytes);
    writer.field (s.world.tag);
    writer.field (s.player);
    writer.field (player);
    writer.field (++s.tag_sequence);
    if (s.transport->shared_channel ())
      s.transport->broadcast (bytes);
    else
      s.transport->send_to (peer->endpoint, bytes);
    return true;
  }

  bool CompanionLink::tagged () const {
    return now () - m_state->tagged_at < 1.5 * u::s;
  }

  void CompanionLink::receive (std::vector<CompanionSnapshot>& arrived) {
    State& state = *m_state;
    const link_time_t t = state.now ();
    state.expire_peers (t);

    // Pump independently of the snapshot cadence. Never put microphone
    // data on the LAN discovery broadcast.
    auto* voice = platform::voice;
    if (voice && !state.peers.empty () && state.transport->ready ()) {
      platform::VoiceFrame frame;
      for (int i = 0; i < 5 && voice->capture (frame); ++i) {
        std::vector<std::uint8_t> bytes { 'M', 'O', 'P', 'A' };
        wire::WireCodec<true> writer (bytes);
        writer.field (state.world.tag);
        writer.field (state.player);
        writer.field (++state.voice_sequence);
        bytes.insert (bytes.end (), frame.begin (), frame.end ());
        if (state.transport->shared_channel ())
          state.transport->broadcast (bytes);
        else
          for (const auto& peer : state.peers)
            state.transport->send_to (peer.endpoint, bytes);
      }
    }

    std::vector<ReceivedDatagram> incoming;
    incoming.reserve (64);
    state.transport->receive (incoming, 64);

    state.sauna.incoming.clear ();
    for (const ReceivedDatagram& packet : incoming) {
      if (packet.bytes.size () == 28 &&
          std::memcmp (packet.bytes.data (), "MOPT", 4) == 0) {
        wire::WireCodec<false> reader (std::span (packet.bytes).subspan (4));
        std::uint32_t world, sequence;
        std::uint64_t player, target;
        reader.field (world);
        reader.field (player);
        reader.field (target);
        reader.field (sequence);
        auto* peer = state.find_peer (player);
        if (target == state.player && world == state.world.tag && peer &&
            peer->endpoint == packet.from &&
            (!peer->tag_sequence ||
             static_cast<std::int32_t> (sequence - *peer->tag_sequence) > 0)) {
          peer->tag_sequence = sequence;
          state.tagged_at = t;
        }
        continue;
      }
      if (packet.bytes.size () >= 4 &&
          std::memcmp (packet.bytes.data (), "MOPA", 4) == 0) {
        constexpr std::size_t header = 4 + 4 + 8 + 4;
        platform::VoiceFrame frame;
        if (!voice || packet.bytes.size () != header + frame.size ())
          continue;
        wire::WireCodec<false> reader (std::span (packet.bytes).subspan (4));
        std::uint32_t world, sequence;
        std::uint64_t player;
        reader.field (world);
        reader.field (player);
        reader.field (sequence);
        auto* peer = state.find_peer (player);
        if (!peer || world != state.world.tag ||
            peer->endpoint != packet.from ||
            (peer->voice_sequence &&
             static_cast<std::int32_t> (sequence - *peer->voice_sequence) <= 0))
          continue;
        peer->voice_sequence = sequence;
        std::copy_n (
          packet.bytes.begin () + header, frame.size (), frame.begin ());
        voice->play (player, frame);
        continue;
      }
      if (packet.bytes.size () >= 4 &&
          std::memcmp (packet.bytes.data (), "MOPG", 4) == 0) {
        const auto p = decode_hands (packet.bytes);
        if (!p || p->world != state.world.tag)
          continue;
        auto* peer = state.find_peer (p->player);
        if (!peer || peer->endpoint != packet.from || !peer->on_foot ||
            abs (p->began - peer->pose_time) > 4. * u::s ||
            (peer->hands && p->began <= peer->hands->began + .01 * u::s))
          continue;
        // A new stroke can arrive while the track still shows the tail
        // of the previous one. Neither a repeat nor a late packet restarts it.
        peer->prior = peer->hands;
        peer->hands = *p;
        continue;
      }
      if (packet.bytes.size () >= 4 &&
          std::memcmp (packet.bytes.data (), "MOPV", 4) == 0) {
        const auto p = decode_motion (packet.bytes);
        if (!p || p->world != state.world.tag)
          continue;
        auto* peer = state.find_peer (p->player);
        if (!peer || peer->endpoint != packet.from || !peer->on_foot ||
            abs (p->taken - peer->pose_time) > .75 * u::s ||
            (peer->motion && p->taken <= peer->motion->taken))
          continue;
        // Preserve the tail of a climb while the picture catches up. A
        // repeated parked state must not overwrite it or move the boundary.
        if (!peer->motion || !p->same_pose (*peer->motion)) {
          peer->previous_motion = peer->motion;
          peer->motion_change = p->began ();
        }
        peer->motion = *p;
        continue;
      }
      // Sauna traffic cannot introduce a peer or keep a stale one alive.
      if (packet.bytes.size () >= 4 &&
          std::memcmp (packet.bytes.data (), "MOPS", 4) == 0) {
        auto p = decode_sauna (packet.bytes);
        if (!p || p->world != state.world.tag)
          continue;
        auto* peer = state.find_peer (p->player);
        if (!peer || peer->endpoint != packet.from ||
            peer->seen_fleet_mask != all_machines_mask ||
            (peer->sauna_sequence &&
             static_cast<std::int32_t> (p->sequence - *peer->sauna_sequence) <=
               0))
          continue;
        peer->sauna_sequence = p->sequence;
        p->on_foot = peer->on_foot;
        state.sauna.incoming.push_back (std::move (*p));
        continue;
      }
      // Handle peer mesh introductions on direct UDP links.
      std::uint32_t intro_world = 0;
      std::vector<PeerEndpoint> intro_peers;
      if (link_impl::decode_intro (packet.bytes, intro_world, intro_peers)) {
        if (intro_world == state.world.tag &&
            !state.transport->shared_channel ()) {
          for (const PeerEndpoint& ep : intro_peers)
            if (!state.knows_endpoint (ep) &&
                std::ranges::find (state.introduced, ep) ==
                  state.introduced.end () &&
                state.introduced.size () < max_companions)
              state.introduced.push_back (ep);
        }
        continue;
      }

      std::optional<CompanionSnapshot> snapshot = decode (packet.bytes);
      if (!snapshot) {
        if (const std::optional<std::uint8_t> foreign =
              foreign_wire_version (packet.bytes)) {
          state.elsewhere = true;
          state.elsewhere_info = WorldSummary { .protocol_version = *foreign };
        }
        continue;
      }
      if (snapshot->player == state.player)
        continue;
      if (snapshot->world != state.world.tag) {
        state.elsewhere = true;
        state.elsewhere_info = snapshot->world_info;
        continue;
      }

      // On direct UDP, if a peer restarted from the same address with a
      // new player ID, retire their old slot immediately.
      if (!state.transport->shared_channel ()) {
        std::erase_if (state.peers, [&] (const State::Peer& existing) {
          return existing.endpoint == packet.from &&
                 existing.player != snapshot->player;
        });
      }

      State::Peer* peer = state.find_peer (snapshot->player);
      if (!peer) {
        if (state.peers.size () >= max_companions)
          continue;
        state.peers.push_back ({
          .player = snapshot->player,
          .sequence = snapshot->sequence,
          .endpoint = packet.from,
          .heard_at = t,
        });
        peer = &state.peers.back ();
        // Greet the newcomer promptly with a full-fleet snapshot and
        // introduce them to any existing UDP peers right away.
        state.full_sync_needed = 2;
        state.last_intro = link_time (-1e9);
      } else {
        // Overtaken on the way: drop snapshots older than the last taken.
        if (static_cast<std::int32_t> (snapshot->sequence - peer->sequence) <=
            0)
          continue;
        peer->sequence = snapshot->sequence;
        peer->endpoint = packet.from;
        peer->heard_at = t;
      }

      merge_fleet_poses (
        peer->last_fleet, snapshot->fleet, snapshot->fleet_mask);
      merge_fleet_equip (
        peer->last_equip, snapshot->equip, snapshot->fleet_mask);
      if (snapshot->jeep_in_pickup)
        peer->last_fleet.jeep = jeep_in_pickup_pose (peer->last_fleet.pickup);
      if (snapshot->customization)
        peer->last_customization = snapshot->customization;
      else
        snapshot->customization = peer->last_customization;
      if (snapshot->garden)
        peer->last_garden = snapshot->garden;
      else
        snapshot->garden = peer->last_garden;
      // A missed datagram must not change the mark before the new pose.
      peer->parking_marks = (peer->parking_marks & ~snapshot->fleet_mask) |
                            (snapshot->parking_marks & snapshot->fleet_mask);
      snapshot->parking_marks = peer->parking_marks;
      peer->seen_fleet_mask |= snapshot->fleet_mask;
      if (peer->seen_fleet_mask != all_machines_mask)
        continue;
      peer->pose_time = snapshot->sent;
      peer->on_foot.reset ();
      if (snapshot->mode == Doing::on_foot () && snapshot->walker &&
          !snapshot->lying_down ())
        peer->on_foot = snapshot->place_rest_load > .5f * proportion[one]
                          ? snapshot->place_rest.seat
                          : snapshot->walker->position;
      if (!peer->on_foot) {
        peer->motion.reset ();
        peer->previous_motion.reset ();
      }
      snapshot->fleet = peer->last_fleet;
      snapshot->equip = peer->last_equip;
      snapshot->fleet_mask = all_machines_mask;
      arrived.push_back (std::move (*snapshot));
    }
  }

  bool CompanionLink::tend_sauna (Sauna& stove, SaunaAction action) {
    return m_state->sauna.tend (stove, action, player (), now ());
  }

  std::vector<SaunaAction> CompanionLink::share_sauna (Sauna& stove,
                                                       position_t at,
                                                       plan_extent_t period) {
    State& s = *m_state;
    std::vector<SaunaAction> cues;
    auto p = s.sauna.share (stove,
                            at,
                            period,
                            s.player,
                            now (),
                            !s.peers.empty (),
                            s.find_peer (s.sauna.keeper ()),
                            cues);
    if (!p)
      return cues;
    p->world = s.world.tag;
    p->sequence = s.sauna_sequence++;
    const auto bytes = encode_sauna (*p);
    if (s.transport->shared_channel ())
      s.transport->broadcast (bytes);
    else
      for (const auto& peer : s.peers)
        if (p->keeper == s.player || p->keeper == peer.player)
          s.transport->send_to (peer.endpoint, bytes);
    return cues;
  }

  bool CompanionLink::sample_sauna (std::uint64_t player,
                                    link_time_t picture,
                                    SaunaRoom& visitor) const {
    const auto* peer = m_state->find_peer (player);
    if (!peer || !peer->on_foot)
      return false;
    bool parked = false;
    // Do not reserve a rung on a frozen last pose, or a hook after
    // repeated loss of the visitor's heartbeat. Neither keeps a peer alive.
    if (peer->motion && now () - peer->heard_at < .65 * u::s &&
        abs (peer->pose_time - peer->motion->taken) < 1.6 * u::s) {
      const auto& motion =
        picture < peer->motion_change && peer->previous_motion
          ? *peer->previous_motion
          : *peer->motion;
      parked = motion.sample (picture, visitor);
      if (visitor.climbing () || visitor.pack.moving ())
        return true;
    }
    if (!peer->hands)
      return parked;
    const auto& hands =
      picture < peer->hands->began && peer->prior ? *peer->prior : *peer->hands;
    return hands.sample (picture, visitor) || parked;
  }

  void CompanionLink::forget_sauna () {
    m_state->sauna = {};
    m_state->hands_due = link_time (-1e9);
    m_state->sent_motion = {};
    for (auto& p : m_state->peers) {
      p.hands.reset ();
      p.prior.reset ();
      p.motion.reset ();
      p.previous_motion.reset ();
    }
  }

  void CompanionLink::set_world (const WorldSummary& world) {
    State& state = *m_state;
    if (state.world_set && state.world.tag == world.tag) {
      state.world = world;
      return;
    }
    state.world = world;
    state.world_set = true;
    state.peers.clear ();
    state.tagged_at = link_time (-10);
    forget_sauna ();
    state.introduced.clear ();
    state.elsewhere = false;
    state.elsewhere_info.reset ();
    state.has_last_sent = false;
    state.last_sent_wildfires.clear ();
    state.last_wildfire_sent = link_time (-1e9);
    state.wildfire_cursor = 0;
    state.full_sync_needed = 1;
    state.last_call = link_time (-1e9);
    state.transport->flush ();
  }

  void CompanionLink::set_world (std::uint32_t world) {
    WorldSummary summary = m_state->world;
    summary.tag = world;
    set_world (summary);
  }

  bool CompanionLink::heard_elsewhere () {
    return std::exchange (m_state->elsewhere, false);
  }

  std::optional<WorldSummary> CompanionLink::elsewhere_world () {
    return std::exchange (m_state->elsewhere_info, std::nullopt);
  }

  std::size_t CompanionLink::peer_count () const {
    const link_time_t t = m_state->now ();
    std::size_t count = 0;
    for (const State::Peer& peer : m_state->peers)
      if (t - peer.heard_at < CompanionTrack::patience)
        ++count;
    return count;
  }

  std::string CompanionLink::address_of (std::uint64_t player_id) const {
    const link_time_t t = m_state->now ();
    for (const State::Peer& peer : m_state->peers)
      if (peer.player == player_id &&
          t - peer.heard_at < CompanionTrack::patience)
        return peer.endpoint.key;
    return {};
  }

  std::string CompanionLink::companion_address () const {
    const link_time_t t = m_state->now ();
    for (const State::Peer& peer : m_state->peers)
      if (t - peer.heard_at < CompanionTrack::patience)
        return peer.endpoint.key;
    return {};
  }

  std::uint16_t CompanionLink::port () const {
    return m_state->transport->local_port ();
  }

  bool CompanionLink::ready () const {
    return m_state->transport->ready ();
  }

  std::string CompanionLink::transport_description () const {
    return m_state->transport->description ();
  }

  std::string CompanionLink::last_error () const {
    return m_state->transport->last_error ();
  }
}
