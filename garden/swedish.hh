#pragma once

#include <string>
#include <string_view>

namespace moppe::garden {
  // Presentation only. Keep the original strings in the model and on disk.
  std::string swedish_text (std::string_view text);
}
