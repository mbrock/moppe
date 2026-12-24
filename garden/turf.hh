#pragma once

#include "plan.hh"

#include <moppe/render/renderer.hh>

#include <map>

namespace moppe::garden {
  class Turf {
  public:
    void changed () {
      m_centre.reset ();
    }
    // Snow replaces the green layer with just the standing dry stems.
    void prepare (render::Renderer&,
                  const Survey&,
                  const Plan*,
                  plan_position_t,
                  bool snow = false);
    struct Patch {
      std::vector<spatial::Footprint> excluded;
      render::MeshPtr leaves, flowers;
    };
    const auto& patches () const {
      return m_patches;
    }

  private:
    using Tile = std::pair<int, int>;
    std::map<Tile, Patch> m_patches;
    std::optional<Tile> m_centre;
    bool m_proposed = false;
    bool m_snow = false;
  };
}
