#pragma once

#include "access.hh"

#include <moppe/render/renderer.hh>

namespace moppe::garden {
  DisplayColor sun_colour (hours_t);
  DisplayColor change_colour (hours_t);
  DisplayColor route_colour (meters_t);

  constexpr DisplayColor isolated (.28f, .29f, .33f);
  constexpr DisplayColor supplied (.15f, .57f, .60f);
  constexpr DisplayColor too_far (.78f, .40f, .28f);
  // The unlit readings at ground level and, for sun, the separate patches
  // at soil height. The texture must live as long as its retained mesh.
  struct StudyLayer {
    render::TexturePtr values;
    render::MeshPtr ground, soil;

    static StudyLayer heat (render::Renderer&, const Survey&, const SunMap&);
    static StudyLayer access (render::Renderer&,
                              const Survey&,
                              const Access&,
                              std::optional<meters_t> reach);
  };
}
