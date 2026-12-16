#ifndef MOPPE_GAME_SAUNA_SEAT_HH
#define MOPPE_GAME_SAUNA_SEAT_HH

#include <moppe/game/camp_state.hh>

namespace moppe::game {
  struct AvatarSkeleton;
  struct WalkerPose;
  struct SaunaSite;
  struct SaunaPerformance;

  // A remote visitor sends the bench and descent progress. The receiver
  // knows the foot ledge from the same world, without a new wire field.
  bool on_sauna_bench (const PlaceRest& rest,
                       const SaunaSite& hut,
                       plan_extent_t period);

  PlaceRest::Transfer sauna_transfer (const PlaceRest& rest,
                                      const SaunaSite& hut,
                                      plan_extent_t period);

  bool show_place_rest (const PlaceRest& rest, proportion_t load);

  // Local and remote bathers, both in colour and shadow. Other seats
  // keep their ordinary bench or shelter pose.
  AvatarSkeleton pose_place_visit (const PlaceRest& rest,
                                   const WalkerPose& walker,
                                   proportion_t load,
                                   radians_t gaze_yaw,
                                   inclination_t gaze_pitch,
                                   seconds_t time,
                                   const SaunaPerformance* action = nullptr);
}

#endif
