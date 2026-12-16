#ifndef MOPPE_FLIGHT_SHADERS_HH
#define MOPPE_FLIGHT_SHADERS_HH

#include <moppe/nhal/nhal.hh>
#include <moppe/site/genesis.hh>

namespace moppe::flight {
  struct Stages {
    nhal::StageCode vertex;
    nhal::StageCode fragment {};
  };

  struct Shaders {
    Stages ground, light, lake, sky, reveal, hiker, silhouette;
    site::GenesisShaders genesis;
  };

  const Shaders& shaders ();
}

#endif
