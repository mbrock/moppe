#pragma once

#include <moppe/gfx/mat4.hh>
#include <moppe/gfx/math.hh>
#include <moppe/render/text.hh>

namespace moppe::game {
  class ProgrammingTerminal;
  struct TerminalContext;

  // Frames recorded while building the static furniture. The displays and
  // key beds follow the actual tilt and swivel of each monitor and laptop.
  struct StationInstruments {
    struct Panel {
      Mat4 frame;
      meters_t width, height;
      int page;
    };
    std::vector<Panel> panels;
    std::vector<Mat4> keyboards;
    render::TexturePtr atlas;
    render::MeshPtr keys;
    render::GlyphSetPtr marks;
    render::SlugGlyph ring, dot, bar;
    render::TextList graphics, labels;

    void load (render::Renderer& renderer);
    void draw (render::Renderer& renderer,
               const position_t& camera,
               const render::Font* font,
               const ProgrammingTerminal& terminal,
               const TerminalContext& context);
  };
}
