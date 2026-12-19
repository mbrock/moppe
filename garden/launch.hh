#pragma once

#include "view.hh"

#include <moppe/platform/platform.hh>

namespace moppe::garden {
  struct Options {
    fs::path directory, plan, capture, video, audio, paper;
    Mode mode = Mode::garden;
    Layer layer = Layer::terrain;
    Date date = date_from ("2026-06-21");
    hours_t hour = 14.5f * si::hour;
    std::optional<hours_t> end;
    bool hud = true, hide = false, labels = true, audit = false;
    bool gardener = true, resume = false;
    std::optional<bool> foliage;
    int frames = 18, fps = 30;
    std::optional<plan_position_t> centre, inspect;
    std::optional<Transect> ruler;
    std::optional<meters_t> range, focus_height;
    std::optional<degrees_t> heading, turn, pitch;
  };

  fs::path printing_fonts ();
}
