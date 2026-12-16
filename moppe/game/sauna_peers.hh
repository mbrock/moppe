#ifndef MOPPE_GAME_SAUNA_PEERS_HH
#define MOPPE_GAME_SAUNA_PEERS_HH

#include <moppe/game/companion.hh>
#include <moppe/game/sauna.hh>
#include <moppe/game/sauna_performance.hh>
#include <moppe/game/sauna_room.hh>

namespace moppe::game {
  // Optional motion record for the hands. The pose clock, never arrival
  // time, determines the phase. Only the separate MOPS command may spend
  // fuel or water.
  struct SaunaHands {
    std::uint32_t world {};
    std::uint64_t player {};
    link_time_t began = link_time (0);
    SaunaAction action {};
    std::uint8_t splits {}, logs {};
    bool draft_open {};

    static SaunaHands start (const SaunaRoom&, link_time_t taken);
    bool sample (link_time_t picture, SaunaRoom& visitor) const;
  };

  std::vector<std::uint8_t> encode_hands (const SaunaHands&);
  std::optional<SaunaHands> decode_hands (std::span<const std::uint8_t>);

  // A visitor can be halfway up the ladder with their pack still on
  // a hook. Repeat both together, independently of stove and dipper cues.
  struct SaunaMotion {
    enum class Kind : std::uint8_t { still, hang, take, up, down };
    std::uint32_t world {};
    std::uint64_t player {};
    link_time_t taken = link_time (0);
    seconds_t age {};
    Kind kind = Kind::still;
    std::uint8_t peg {}; // One-based, zero if worn.

    bool active () const {
      return kind != Kind::still || peg != 0;
    }
    bool same_pose (const SaunaMotion& other) const {
      return kind == other.kind && peg == other.peg;
    }
    link_time_t began () const {
      return taken - age;
    }
    static SaunaMotion capture (const SaunaRoom&, link_time_t taken);
    bool sample (link_time_t picture, SaunaRoom& visitor) const;
  };

  std::vector<std::uint8_t> encode_motion (const SaunaMotion&);
  std::optional<SaunaMotion> decode_motion (std::span<const std::uint8_t>);

  // One owner per physical object for the whole picture, from the
  // shadow map to the final spill of water.
  class SaunaCast {
  public:
    void offer (std::uint64_t player,
                const SaunaPerformance& pose,
                const SaunaRoom& local,
                const SaunaCast& previous);
    const SaunaPerformance* performing (std::uint64_t player) const;
    SaunaRoom scene (const SaunaRoom& local) const;
    bool peg_taken (int index) const;
    int free_peg () const;
    bool ladder_busy () const {
      return m_ladder.has_value ();
    }

  private:
    struct Part {
      std::uint64_t player;
      SaunaPerformance pose;
    };
    std::optional<Part> m_dipper, m_stove, m_ladder;
    std::array<std::optional<Part>, SaunaPack::count> m_packs;
  };

  // Holding forward at the bench speeds the one shared stove for all.
  scale_factor_t sauna_pace (const CompanionTrack& track,
                             link_time_t now,
                             const SaunaSite& hut,
                             plan_extent_t period);

  // Standing beside the bench? Omit sitting to choose an empty place.
  // Already seated? Keep that place unless two arrivals claimed it at once.
  std::optional<meters_t>
  sauna_bench_x (const SaunaSite& site,
                 plan_extent_t period,
                 std::span<const CompanionSnapshot> peers,
                 std::uint64_t player,
                 std::optional<position_t> sitting = {});

  // A separate optional record on the companion channel. Fleet packets and
  // their MTU budget are unchanged. Only the keeper sends temperature data.
  struct SaunaWish {
    std::uint32_t number = 0;
    SaunaAction action {};
    bool open = false;
    bool perform (Sauna& stove) const;
    link_time_t made = link_time (0); // Local only.
  };

  struct SaunaReceipt {
    std::uint64_t player = 0;
    std::uint32_t number = 0;
    std::uint8_t cue = 0; // 0 silent, action + 1 for a fresh accepted cue.
    link_time_t until = link_time (0); // Local only.
  };

  struct SaunaPacket {
    std::uint32_t world = 0, sequence = 0;
    std::uint64_t player = 0, keeper = 0;
    // Keeper: stove and acknowledgements. Visitor: one numbered request.
    std::uint64_t revision = 0;
    bool established = false;
    Sauna stove;
    std::vector<SaunaReceipt> receipts;
    SaunaWish wish;
    // Supplied by our last ordinary snapshot of the sender, never a request.
    std::optional<position_t> on_foot;
  };

  std::vector<std::uint8_t> encode_sauna (const SaunaPacket&);
  std::optional<SaunaPacket> decode_sauna (std::span<const std::uint8_t>);

  class SaunaPeers {
  public:
    std::vector<SaunaPacket> incoming;
    std::uint64_t keeper () const {
      return m_keeper;
    }

    bool tend (Sauna&, SaunaAction, std::uint64_t me, link_time_t now);
    std::optional<SaunaPacket> share (Sauna&,
                                      position_t at,
                                      plan_extent_t period,
                                      std::uint64_t me,
                                      link_time_t now,
                                      bool connected,
                                      bool keeper_present,
                                      std::vector<SaunaAction>& cues);

  private:
    std::uint64_t m_keeper = 0, m_revision = 0;
    std::uint32_t m_number = 0;
    bool m_established = false;
    std::vector<SaunaReceipt> m_receipts;
    std::vector<SaunaWish> m_local;
    link_time_t m_heard = link_time (0), m_send = link_time (0);
    void resume (const Sauna&, std::uint64_t me);
    const SaunaReceipt* receipt (std::uint64_t player) const;
    void confirm (std::uint64_t player,
                  const SaunaWish&,
                  bool accepted,
                  link_time_t now);
  };
}

#endif
