#ifndef MOPPE_SITE_WIKI_SIMULATION_HH
#define MOPPE_SITE_WIKI_SIMULATION_HH

#include <array>
#include <vector>

namespace moppe::site {
  // The wire format on both sides of the simulation: a uniform vec4 from
  // the page, and a storage buffer of vec4s for the fragment shader.
  using Lanes = std::array<float, 4>;
  using Trace = std::vector<Lanes>;
  using Simulation = void (const Lanes& controls, Trace& samples);
}

#endif
