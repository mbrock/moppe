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
    void
    prepare (render::Renderer&, const Survey&, const Plan*, plan_position_t);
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
  };
}
