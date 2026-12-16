#ifndef MOPPE_GAME_STEP_OUT_HH
#define MOPPE_GAME_STEP_OUT_HH

#include <moppe/game/machine.hh>

#include <optional>
#include <span>

namespace moppe::game {
  class GameSession;
  struct MachineBody;
  struct WorldGround;

  // The deliberate exit from a stopped land vehicle. Supply all other
  // machines, including buses and companions. Manual bailouts use step_out.
  [[nodiscard]] std::optional<position_t>
  step_out_landing (const GameSession& session,
                    Machine machine,
                    const WorldGround& ground,
                    std::span<const MachineBody> traffic = {});

  // Recheck at the instant of leaving. A blocked exit changes nothing.
  [[nodiscard]] bool
  step_out_safely (GameSession& session,
                   Machine machine,
                   const WorldGround& ground,
                   std::span<const MachineBody> traffic = {});
}

#endif
