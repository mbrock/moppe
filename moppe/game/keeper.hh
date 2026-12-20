#pragma once

#include <moppe/game/hospitality.hh>
#include <moppe/game/market_company.hh>
#include <moppe/game/provisions.hh>
#include <moppe/shared/supper.hh>

namespace moppe::game {
  struct Affordance;
  class Affordances;
  class GameSession;
  struct Surroundings;
}

namespace moppe::game::market {
  struct Homecoming {
    WalkerPose walker;
    proportion_t sitting {};
    SiteFrame stool, tray;
    // The visible portion after it has left the travelling box.
    std::optional<SiteFrame> parcel;
    // A later order can travel separately with the keeper.
    std::optional<SiteFrame> extra;
    bool packed = false;
    bool at_counter = false;
    bool can_meet = false;
    bool laid = false;
    bool guest = false;
    bool helped = false;
    bool shared = false;
    Spoonful meal;
    seconds_t guest_age = -1.f * u::s;
    seconds_t home {};
    meters_t saved {};
  };

  // A local walking invitation, drawn independently of any route a
  // traveller has chosen in the atlas.
  const Provisions* invitation (const MarketDay*,
                                const Hospitality&,
                                play_time_t,
                                position_t here,
                                plan_extent_t period);

  struct Wayfarer {
    plan_position_t at;
    direction_t heading;
    bool homeward;
  };
  // The keeper's station on the trail, before side steps and hand poses.
  std::optional<Wayfarer>
  wayfarer (const Provisions&, const Hospitality&, play_time_t);
  void watch_keeper (GameSession&, const Surroundings&, seconds_t dt);

  bool both_orders (const Provisions&, const Welcome&);
  void fresh_round (Hospitality&, play_time_t);

  struct CookingFire {
    position_t at {};
    proportion_t burn {};
  };

  // Sound, reflected light and the visible flame all read the same fire.
  std::optional<CookingFire> cooking_fire (const MarketDay*,
                                           const Hospitality&,
                                           play_time_t,
                                           plan_extent_t,
                                           position_t near,
                                           const GroundLevel&);
  Homecoming keeper (const Provisions&,
                     const Hospitality&,
                     play_time_t,
                     plan_extent_t,
                     const GroundLevel&,
                     std::optional<position_t> passer = {});
  SiteFrame hold_portion (
    WalkerPose&, const Provisions&, play_time_t, const Portion&, plan_extent_t);
  std::optional<SiteFrame> pose_portion (WalkerPose&,
                                         const MarketDay&,
                                         const Hospitality&,
                                         play_time_t,
                                         plan_extent_t,
                                         const GroundLevel&);
  Spoonful guest_meal (const MarketDay*,
                       const Hospitality&,
                       play_time_t,
                       position_t seat,
                       plan_extent_t);
  void offer_portion (Affordances&, const GameSession&, const Surroundings&);
  void take_portion (const Affordance&, GameSession&, const Surroundings&);
}
