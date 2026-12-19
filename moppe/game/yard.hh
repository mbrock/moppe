#pragma once

#include <moppe/shared/yard.hh>

namespace moppe::game {
  class GameSession;
  struct InputFrame;
  struct Surroundings;
  struct WorldGround;
  namespace yard {
    void take (GameSession&, const KalnaSite&, plan_extent_t);
    void park (YardPlay&);
    void start_slide (GameSession&, const KalnaSite&, plan_extent_t);
    void step (GameSession&, const Surroundings&, InputFrame&, seconds_t);
    void follow (GameSession&, const WorldGround&, const KalnaSite&);
  }
}
