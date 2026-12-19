#pragma once

#include "survey.hh"

#include <string_view>

namespace moppe::garden {
  // A single portable path component, also suitable for a plot ID.
  bool survey_key (std::string_view);

  // The plot supplies the frame of the editable drawing. The selected
  // survey supplies its heights, imported features and map coordinates.
  void read_survey (Survey&);
  void copy_survey (const Survey&, const fs::path& destination);
  void check_survey_assets (const Survey&);
}
