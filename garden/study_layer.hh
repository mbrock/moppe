#pragma once

#include "access.hh"

#include <moppe/render/renderer.hh>

namespace moppe::garden {
  DisplayColor sun_colour (hours_t);
  DisplayColor change_colour (hours_t);
  DisplayColor route_colour (meters_t);

  // The unlit readings at ground level and, for sun, the separate patches
  // at soil height. The texture must live as long as its retained mesh.
  struct StudyLayer {
    render::TexturePtr values;
    render::MeshPtr ground, soil;

    static StudyLayer heat (render::Renderer&, const Survey&, const SunMap&);
    static StudyLayer access (render::Renderer&, const Survey&, const Access&);
  };
}
