#ifndef MOPPE_FLIGHT_SHADERS_HH
#define MOPPE_FLIGHT_SHADERS_HH

#include <moppe/nhal/nhal.hh>

namespace moppe::flight {
  struct Stages {
    nhal::StageCode vertex;
    nhal::StageCode fragment {};
  };

  struct Shaders {
    Stages ground, light, lake, sky;
  };

  const Shaders& shaders ();
}

#endif
