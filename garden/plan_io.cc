#include "plan.hh"
#include "yard.hh"

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <stdexcept>

namespace moppe::garden {
  void Plan::save (const Survey& s, const fs::path& file) const {
    if (!file.parent_path ().empty ())
      fs::create_directories (file.parent_path ());
    auto tmp = file;
    tmp += ".tmp";
    std::ofstream out (tmp);
    out.exceptions (std::ios::badbit | std::ios::failbit);
    // Keep layouts in the oldest format that preserves their proposals.
    const bool extended = std::ranges::any_of (items, [] (const Proposal& p) {
      return int (p.kind) > int (Kind::meadow);
    });
    const bool identified = s.local_plot () || extended;
    const bool adjustable =
      identified || std::ranges::any_of (items, [] (const Proposal& p) {
        return p.outlet != meters_t {};
      });
    const bool covering =
      adjustable || std::ranges::any_of (items, [] (const Proposal& p) {
        return p.mulch.present ();
      });
    out << "GARDEN_PLAN "
        << (extended     ? 6
            : identified ? 5
            : adjustable ? 4
            : covering   ? 3
                         : 2)
        << '\n'
        << std::setprecision (17) << s.east.numerical_value_in (u::m) << ' '
        << s.north.numerical_value_in (u::m) << '\n'
        << std::setprecision (9);
    if (identified)
      out << std::quoted (s.plot_id) << '\n';
    for (const auto& p : items) {
      if (!p.fits (s) || p.label.find_first_of ("\r\n") != std::string::npos)
        throw std::runtime_error ("Invalid plan item");
      out << static_cast<int> (p.kind) << ' ' << meters_value (x_of (p.at))
          << ' ' << meters_value (z_of (p.at)) << ' ' << meters_value (p.width)
          << ' ' << meters_value (p.depth) << ' ' << meters_value (p.height)
          << ' ' << p.angle.numerical_value_in (u::deg) << ' '
          << static_cast<int> (p.crop) << ' ' << p.existing << ' ';
      if (covering)
        out << static_cast<int> (p.mulch.material) << ' '
            << meters_value (p.mulch.thickness) << ' ';
      if (adjustable)
        out << meters_value (p.outlet) << ' ';
      if (extended)
        out << meters_value (p.rise) << ' ';
      out << std::quoted (p.label) << '\n';
    }
    out.close ();
    fs::rename (tmp, file);
  }

  Plan Plan::read (const Survey& s, const fs::path& file) {
    Plan result;
    if (!fs::exists (file))
      return result;
    std::ifstream in (file);
    std::string header;
    std::getline (in, header);
    double e, n;
    if (header.ends_with ('\r'))
      header.pop_back ();
    const bool extended = header == "GARDEN_PLAN 6";
    const bool identified = header == "GARDEN_PLAN 5" || extended;
    const bool adjustable = header == "GARDEN_PLAN 4" || identified;
    const bool covered = header == "GARDEN_PLAN 3" || adjustable;
    const bool planted = header == "GARDEN_PLAN 2" || covered;
    if ((!planted && header != "GARDEN_PLAN 1") || !(in >> e >> n) ||
        e != s.east.numerical_value_in (u::m) ||
        n != s.north.numerical_value_in (u::m))
      throw std::runtime_error ("Wrong plan or survey origin");
    std::string id;
    if ((!extended && identified != s.local_plot ()) ||
        (identified && (!(in >> std::quoted (id)) || id != s.plot_id)))
      throw std::runtime_error ("This layout belongs to another property");
    while (in >> std::ws && !in.eof ()) {
      int id, crop = 0, material = 0;
      float thickness = 0.f, outlet = 0.f, rise = 0.f;
      bool existing = false;
      float x, z, w, d, h, a;
      std::string label;
      if (!(in >> id >> x >> z >> w >> d >> h >> a) ||
          (planted && !(in >> crop >> existing)) ||
          (covered && !(in >> material >> thickness)) ||
          (adjustable && !(in >> outlet)) || (extended && !(in >> rise)) ||
          !(in >> std::quoted (label)) ||
          (!extended && id > int (Kind::meadow)) ||
          label.find_first_of ("\r\n") != std::string::npos || material < 0 ||
          material >= int (std::size (coverings)) || crop < 0 ||
          crop >= int (std::size (crops)) || id < 0 ||
          id >= int (std::size (catalog)))
        throw std::runtime_error ("Malformed plan");
      Proposal p { catalog[id].kind,
                   plan_position (x, z),
                   w * u::m,
                   d * u::m,
                   h * u::m,
                   a * u::deg,
                   label,
                   crops[crop],
                   existing,
                   { coverings[material], thickness * u::m },
                   outlet * u::m,
                   rise * u::m };
      if (!p.fits (s) || (p.existing && s.local_plot ()))
        throw std::runtime_error ("Plan falls outside survey parcel");
      // Older plans contain heights relative to a shared export pivot.
      // Use today's survey for the frame, retaining all planting choices.
      if (p.existing)
        if (auto actual = surveyed_bed (s, p.at)) {
          auto corrected = Proposal::measured (s, *actual);
          corrected.crop = p.crop;
          corrected.mulch = p.mulch;
          corrected.label = p.label;
          p = std::move (corrected);
        }
      result.items.push_back (p);
    }
    if (in.bad ())
      throw std::runtime_error ("Cannot read plan");
    return result;
  }

}
