#pragma once

#include <moppe/game/tunnel_masonry.hh>

#include <vector>

namespace moppe::game {
  // Offsets and directions in the same frame as the retained lining.
  struct TunnelFixture {
    displacement_t source;
    direction_t across;
  };

  enum class TunnelUse { road, railway };

  std::vector<TunnelFixture>
  build_tunnel_fittings (render::DrawList& dl,
                         const TunnelProfile& profile,
                         std::span<const TunnelStation> stations,
                         TunnelUse use);
}
