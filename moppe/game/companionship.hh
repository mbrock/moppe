// The other players, as this game keeps them (companion.hh): the wire to
// them, each peer's track and rebased snapshot this frame, their machines
// as ours meet them, their picks, their snow tracks, riding along in any
// peer's vehicle, and drawing every peer cleanly across torus seams.
#ifndef MOPPE_GAME_COMPANIONSHIP_HH
#define MOPPE_GAME_COMPANIONSHIP_HH

#include <moppe/game/blob_shadow.hh>
#include <moppe/game/companion_link.hh>
#include <moppe/game/fire_hose.hh>
#include <moppe/game/heli_bucket.hh>
#include <moppe/game/ice_trail.hh>
#include <moppe/game/mushrooms.hh>
#include <moppe/game/rescue.hh>
#include <moppe/game/sauna_peers.hh>
#include <moppe/game/snow.hh>
#include <moppe/game/water_cannon.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/shared/avatar.hh>
#include <moppe/shared/outfit.hh>

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace moppe::game {
  class GameSession;
  class WildfireSystem;
  struct GameLogicState;
  struct FrameView;
  struct HudState;
  struct InputFrame;
  struct WorldGround;
  struct SaunaSite;

  displacement_t companion_grip (direction_t facing, scale_factor_t size);
  displacement_t companion_waist (scale_factor_t size);

  struct PeerChatEvent {
    std::uint64_t player = 0;
    Outfit outfit = Outfit::green_jacket;
    std::string text;
  };

  struct RemotePeer {
    std::uint64_t player = 0;
    std::uint32_t slot = 1;
    std::string address;
    Outfit outfit = Outfit::green_jacket;
    std::optional<PlayerCustomization> customization;
    AvatarCustomization dressed;
    const AvatarCustomization* avatar () const {
      return customization ? &dressed : nullptr;
    }
    CompanionTrack track;
    std::optional<CompanionSnapshot> snapshot;
    std::vector<meters_t> sand_bed;
    std::optional<std::array<position_t, machine_count>> strangers_were;
    // Which machines still overlap their twin in the common spawn bay.
    std::uint32_t shared_bays = 0;
    std::vector<std::uint32_t> picks;
    std::vector<std::uint32_t> felled_ids;
    std::vector<CutStump> stumps;
    WaterCannon water_cannon;
    FireHose fire_hose;
    HeliBucket heli_bucket;
    SnowTrail snow {};
    // The wire carries flame strength. Time the ground warming locally.
    bool fire_warm = false;
    play_time_t heat_changed {};
    meters_t heat_initial {}, thaw {};
    IceTrail ice_trail;
    SkiTrail ski_trail;
    clock_time_t hours = clock_time (-1.0);
    play_time_t last_play_time = play_time (0.0);
    std::uint32_t last_chat_seq = 0;
    bool announced = false;
  };

  struct Companionship {
    Companionship ();
    ~Companionship ();
    Companionship (Companionship&&) noexcept;
    Companionship& operator= (Companionship&&) noexcept;

    // Forgets every remote peer (e.g. when switching worlds or disconnecting).
    void forget () {
      if (link)
        link->forget_sauna ();
      sauna_cast = {};
      watching = 0;
      local_camera = {};
      peers.clear ();
      active.clear ();
      active_outfits.clear ();
      strangers.clear ();
      hours = clock_time (-1.0);
      rode_along = false;
      refused_lift = 0;
      elsewhere = false;
      elsewhere_note.clear ();
      last_logged_elsewhere.clear ();
      incoming_chats.clear ();
      outgoing_chat_hold = 0.f * u::s;
      outfit = preferred;
      parking_marks = 0;
    }

    bool tend_sauna (Sauna& stove, SaunaAction action) {
      return link ? link->tend_sauna (stove, action) : stove.apply (action);
    }

    // Once after hear(). Do not replay local effects on confirmation.
    std::vector<SaunaAction>
    share_sauna (Sauna& stove, position_t at, plan_extent_t period) {
      if (link)
        return link->share_sauna (stove, at, period);
      return {};
    }

    SaunaCast sauna_cast;
    void stage_sauna (const std::optional<SaunaSite>& site,
                      const SaunaRoom& local,
                      plan_extent_t period);

    // Queues a phone chat message for transmission on outgoing companion
    // snapshots (re-sent for a few seconds so UDP peers receive it reliably).
    void send_chat (std::uint32_t seq, std::string text) {
      outgoing_chat_seq = seq;
      outgoing_chat_text = std::move (text);
      outgoing_chat_hold = 4.5f * u::s;
    }

    // Drains chat messages received from connected friends since the last call.
    std::vector<PeerChatEvent> take_chats () {
      std::vector<PeerChatEvent> out = std::move (incoming_chats);
      incoming_chats.clear ();
      return out;
    }

    // Opens the link to other players (companion_link.hh), calling
    // `address` (direct `host[:port]`, `ws[s]://.../room`, `room:<name>`),
    // or the local network when empty. Returns false with `error` set on
    // failure (a launch that cannot open one still plays on alone).
    bool seek (const std::string& address, std::string* error_out = nullptr);

    // Leaves the current multiplayer session and forgets remote peers.
    void disconnect ();

    // How this player looks now, for the others to draw.
    static CompanionSnapshot snapshot_of (const GameSession& session,
                                          const WorldSummary& world,
                                          bool day_turning);

    // A peer's picks leave the ground here too, and fill the basket they
    // carry.
    static void hear_of_picks (RemotePeer& peer,
                               const CompanionSnapshot& theirs,
                               MushroomPatch& mushrooms);

    // Once a frame, first: hears what other players have sent. Returns
    // any newly met snapshots for this player to make room beside them
    // (MoppeGame::make_room) before following them.
    std::vector<CompanionSnapshot>
    hear (MushroomPatch& mushrooms,
          const WorldSummary& world,
          mov::TrunkField* trunks = nullptr,
          std::vector<std::uint32_t>* newly_felled = nullptr,
          WildfireSystem* wildfire = nullptr,
          const plan_extent_t* period = nullptr);

    // Then: advances every peer's track, rebases poses across torus seams
    // near our subject, updates collision bodies, snow tracks, and remote
    // water/bucket effects, and sends our snapshot when due.
    void follow (GameSession& session,
                 const WorldSummary& world,
                 const WorldGround& ground,
                 bool day_turning,
                 seconds_t interval,
                 WildfireSystem* wildfire = nullptr,
                 const SaunaSite* sauna = nullptr);

    // Every peer's machines, for ours to bump into: where they stand,
    // and how they move from frame to frame.
    void meet_strangers (const GameSession& session, seconds_t interval);

    // Use the last known seat, even after the host has disappeared.
    static void leave_ride (GameSession& session);

    // Keeping the passenger's seat in whichever peer's machine we sit in,
    // and leaving it by the mount key or when they go.
    void ride_along (GameSession& session, InputFrame& input);

    // Refuse a held request until its sender lets go.
    std::uint64_t refused_lift = 0;
    void carry_along (GameSession&,
                      const InputFrame&,
                      seconds_t dt,
                      const mov::TrunkField&);

    // Keeps this game's buses with the leading peer's timetable.
    void keep_time (GameSession& session);

    struct HighFives {
      std::map<std::uint32_t, AvatarSkeleton> poses;
      const AvatarSkeleton* pose (std::uint32_t slot) const {
        const auto it = poses.find (slot);
        return it == poses.end () ? nullptr : &it->second;
      }
    };
    HighFives high_fives (const FrameView& frame,
                          const WorldGround& ground,
                          const WalkerPose* local,
                          const AvatarCustomization& style,
                          bool basket) const;

    // Draws every peer: their fleet (with riders & boat rod), sling,
    // camp, pan (with fish & eggs), walker (with rope & rod), and glider.
    void draw (render::Renderer& r,
               render::DrawList& dl,
               seconds_t time,
               const GameLogicState& logic,
               const KalnaSite* kalna,
               const MushroomPatch& mushrooms,
               BlobShadow& blob,
               const map::SurfaceGeometry& surface,
               const WorldGround& ground,
               const HighFives& greetings);

    // Shadow casters for every peer's fleet and nearby walkers.
    void cast_shadows (render::Renderer& r,
                       render::DrawList& caster_dl,
                       const render::ShadowCascade& cascade,
                       const FrameView& frame,
                       const WorldGround& ground,
                       const HighFives& greetings) const;

    // Additive glows for every peer's bike flames and campfires.
    void draw_glows (render::Renderer& r,
                     const FrameView& frame,
                     bool vehicle_effects) const;

    void add_readings (HudState& state, const GameSession& session) const;

    // Tells this player what became of companions, on the HUD and the log.
    void notice (std::string words);

    // Preserve chosen jackets where possible, resolve duplicates by ID.
    void prefer (Outfit jacket);
    AvatarCustomization dressed (AvatarCustomization avatar) const;
    void recompute_outfits ();

    // Outfit of peer with `player_id`, if present.
    std::optional<Outfit> outfit_of (std::uint64_t player_id) const;

    struct Location {
      position_t position;
      direction_t heading;
    };
    // Includes passengers in my fleet and passengers in a third
    // player's fleet. Until their host is known, omit the marker.
    std::optional<Location> locate (const GameSession& session,
                                    const CompanionSnapshot& peer) const;

    // Active rebased snapshots for surroundings/HUD/rendering this frame.
    std::span<const CompanionSnapshot> snapshots () const {
      return active;
    }

    CompanionCamera local_camera {};
    std::optional<RunSignal> run;
    std::uint64_t watching = 0;
    const CompanionSnapshot* watched () const;
    void cycle_camera ();

    // The wire, all tracked peers, and the active frame's rebased views.
    std::unique_ptr<CompanionLink> link;
    std::string target_address;
    std::string last_error;
    std::vector<RemotePeer> peers;
    std::vector<CompanionSnapshot> arrived;
    std::vector<CompanionSnapshot> active;
    OutingInvite invite;
    PitchSignal pitch;
    std::optional<EchoLap> echo;
    bool timing_echo = false;
    std::vector<Outfit> active_outfits;
    // Their machines as ours bump into them.
    std::vector<MachineBody> strangers;
    // Scratch for a peer's basket and pan as drawn.
    std::vector<MushroomSite> basket;
    std::vector<MushroomSite> pan;
    // Leading day hour across peers; negative when none have a turning day.
    clock_time_t hours = clock_time (-1.0);
    bool rode_along = false;
    // Never change a saved customization to distinguish companions.
    Outfit preferred = Outfit::blue_jacket;
    Outfit outfit = Outfit::blue_jacket;
    bool elsewhere = false;
    std::string elsewhere_note;
    std::string last_logged_elsewhere;
    std::uint32_t parking_marks = 0;
    std::uint32_t snapshots_sent = 0;
    // The clock this player's snapshots are stamped by.
    link_time_t pose_clock = link_time (0.0);
    link_time_t pose_heard = link_time (-1.0);
    duration_t stepped = 0.0 * si::second;
    // The last thing told of other players, and when.
    std::string last_notice;
    link_time_t notice_at = link_time (0.0);
    // Outgoing and incoming phone chat messages across the companion wire.
    std::uint32_t outgoing_chat_seq = 0;
    std::string outgoing_chat_text;
    seconds_t outgoing_chat_hold = 0.0f * u::s;
    std::vector<PeerChatEvent> incoming_chats;

  private:
    struct RideRules;
    std::unique_ptr<RideRules> m_ride_rules;
  };
}

#endif
