#pragma once

#include <moppe/environment.hh>
#include <moppe/render/ground_contact.hh>

#include <string_view>

namespace moppe::game {
  // Both streaming and presentation need to know about a detached
  // camera's local contacts before the first frame.
  inline render::ContactView contact_view () {
    const auto* value = environment ("MOPPE_CONTACT");
    const std::string_view mode = value ? value : "";
    if (mode == "field")
      return render::ContactView::field;
    if (mode == "soil")
      return render::ContactView::material;
    return render::ContactView::off;
  }
}
