#include "existing.hh"

#include <algorithm>
#include <stdexcept>

namespace moppe::garden {
  fs::path existing_file (const Survey& s) {
    return s.directory / "existing.garden";
  }

  void install_existing (Survey& site, const Plan& features) {
    if (!site.managed ())
      throw std::invalid_argument (
        "Copy the study into the library before editing.");
    if (features.items.size () > 512)
      throw std::invalid_argument ("Use at most 512 existing features.");
    if (!features.valid_service (site))
      throw std::invalid_argument ("Check the hose length and number of taps.");
    for (int i = 0; i < int (features.items.size ()); ++i) {
      const auto& p = features.items[i];
      if (!site_feature (p.kind))
        throw std::invalid_argument ("Choose an existing tree or structure.");
      if (auto why = features.conflict (site, p, i); !why.empty ()) {
        auto label = p.label.empty () ? std::string (name (p.kind)) : p.label;
        throw std::invalid_argument ("Existing " + label + ". " +
                                     std::string (why));
      }
    }
    if (features.hose > meters_t {})
      site.hose_length = features.hose;
    for (const auto& p : features.items) {
      if (p.roofed ()) {
        site.add_building (p.building (site));
        continue;
      }
      if (!p.label.empty ())
        site.marks.push_back ({ p.at, p.label });
      if (auto tree = p.tree (site))
        site.trees.push_back (*tree);
      else
        site.hardscape.push_back (p);
    }
    if (!site.clear (site.spawn (), .4f * u::m))
      throw std::invalid_argument ("Leave the walking start clear.");
  }

  const Proposal*
  new_conflict (const Survey& bare, const Survey& changed, const Plan& layout) {
    const bool too_many = !layout.valid_service (changed);
    for (const auto& p : layout.items)
      if ((too_many && p.kind == Kind::post) || !p.fits (changed) ||
          (!p.on_clear_ground (changed) && p.on_clear_ground (bare)))
        return &p;
    return nullptr;
  }

  void check_layouts (const Survey& bare,
                      const Survey& next,
                      std::span<const LayoutFile> layouts) {
    for (const auto& layout : layouts) {
      if (!layout.preview)
        throw std::runtime_error ("Cannot check layout " + layout.title);
      if (auto* p = new_conflict (bare, next, *layout.preview)) {
        auto label =
          p->label.empty () ? std::string (name (p->kind)) : p->label;
        throw std::runtime_error ("Move " + label + " in " + layout.title +
                                  " first.");
      }
    }
  }

  Survey with_existing (const Survey& bare,
                        const Plan& features,
                        const Layouts& layouts) {
    auto next = bare;
    install_existing (next, features);
    check_layouts (bare, next, layouts.list (bare));
    return next;
  }
}
