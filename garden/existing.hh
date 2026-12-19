#pragma once

#include "layouts.hh"

#include <span>

namespace moppe::garden {
  // A property can have an editable survey layer beside plot.txt. It
  // has the plot's identity and the ordinary plan format. Neither an
  // edit nor a new layout needs to rewrite the other layouts.
  fs::path existing_file (const Survey&);
  void install_existing (Survey& bare, const Plan& features);
  const Proposal*
  new_conflict (const Survey& bare, const Survey& changed, const Plan& layout);
  void check_layouts (const Survey& before,
                      const Survey& after,
                      std::span<const LayoutFile> layouts);
  Survey with_existing (const Survey& bare,
                        const Plan& features,
                        std::span<const LayoutFile> layouts);
}
