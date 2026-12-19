#pragma once

#include <moppe/game/riga_sites.hh>
#include <moppe/mov/trunk_field.hh>

#include <array>
#include <cstdint>
#include <optional>

namespace moppe::game {
  class GameSession;
  struct InputFrame;
  struct Surroundings;
  struct WorldGround;

  struct YardDoor {
    bool open = false;
    proportion_t travel {};
    bool moving () const;
    bool advance (seconds_t);
    SiteFrame swing (SiteFrame hinge, radians_t turn) const;
  };

  struct YardPlay {
    std::array<YardDoor, 3> doors;
    // Until the first lift the wheelbarrow rests on the store floor.
    std::optional<RigaFrame> parked;
    radians_t wheel {};
    // The frame pivots on the axle. Its resting angle follows the
    // ground under the wheel and the two rubber feet of the stand.
    radians_t footing {};
    bool pushing = false;
    bool pulling_out = false;
    bool sliding = false;
    seconds_t ride {};
  };

  namespace yard {
    enum Door : unsigned { store, tunnel, toilet };
    constexpr auto radius = .195f * u::m;
    constexpr auto ride_time = 2.64f * u::s;
    constexpr auto stance = 1.07f * u::m;
    constexpr unsigned seat_count = 6;

    // The local axes of the moving models include each assembly's
    // original heading. The hinge turns by an extra angle at runtime.
    RigaFrame turned (RigaFrame, radians_t);
    bool in_swing (SiteFrame hinge,
                   meters_t width,
                   radians_t turn,
                   position_t point,
                   meters_t radius,
                   plan_extent_t period);
    RigaFrame room (const KalnaSite&, Door);
    RigaFrame platform (const KalnaSite&);
    RigaFrame seat (const KalnaSite&, unsigned);
    RigaFrame slide (const KalnaSite&, seconds_t);
    meters_t slide_height (meters_t x);
    RigaFrame barrow (const KalnaSite&, const YardPlay&);
    radians_t pitch (const YardPlay&);
    RigaFrame handles (RigaFrame, const YardPlay&);
    RigaFrame wheel (RigaFrame);
    RigaFrame leaf (const KalnaSite&, const YardPlay&, unsigned);
    RigaFrame threshold (const KalnaSite&, Door);
    bool
    clear (const KalnaSite&, const YardPlay&, Door, position_t, plan_extent_t);
    void obstacles (mov::TrunkField&,
                    std::uint64_t key,
                    const KalnaSite&,
                    const YardPlay&,
                    plan_extent_t);

    void take (GameSession&, const KalnaSite&, plan_extent_t);
    void park (YardPlay&);
    void start_slide (GameSession&, const KalnaSite&, plan_extent_t);
    void step (GameSession&, const Surroundings&, InputFrame&, seconds_t);
    void follow (GameSession&, const WorldGround&, const KalnaSite&);
  }
}
