#pragma once

#include <moppe/shared/atmosphere.hh>
#include <moppe/shared/irrigation.hh>

namespace moppe::game::irrigation {
  // The host chooses the ear and projects the source into stereo.
  // The fitting, water and working-hand sounds then share one mix.
  void listen (Soundscape&,
               const Irrigation&,
               const Waterworks&,
               nxt::function_ref<Sound (position_t, meters_t)> source);
}
