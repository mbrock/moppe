#pragma once

#include "levels.hh"
#include "plan.hh"

namespace moppe::garden {
  struct YardPart;
  struct PrintFiles {
    fs::path a3, a4;
  };

  // Read only. The caller owns the survey and fixed shadows for the duration
  // of a print. The renderer never needs to change camera or hide the HUD.
  PrintFiles print_design (const Survey&,
                           const Shade&,
                           const Plan&,
                           Date,
                           Visibility,
                           const std::string& title,
                           const fs::path& directory,
                           const fs::path& fonts,
                           std::optional<plan_position_t> pin = {},
                           std::optional<Transect> ruler = {},
                           std::span<const YardPart> = {});
}
