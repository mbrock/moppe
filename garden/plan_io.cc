#include "plan.hh"
#include "yard.hh"

#include <moppe/file_output.hh>

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <stdexcept>

namespace moppe::garden {
  void Plan::save (const Survey& s, const fs::path& file) const {
    files::AtomicOutput output (file);
    auto& out = output.stream ();
    // Keep layouts in the oldest format that preserves their proposals.
    if (!valid_service (s))
      throw std::runtime_error ("Invalid hose length or too many taps");
    const bool plumbing =
      hose != meters_t {} ||
      std::ranges::find (items, Kind::post, &Proposal::kind) != items.end ();
    const bool extended =
      plumbing || std::ranges::any_of (items, [] (const Proposal& p) {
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
        << (plumbing     ? 7
            : extended   ? 6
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
    if (plumbing)
      out << meters_value (hose) << '\n';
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
    output.publish ();
  }

  Plan Plan::read (const Survey& s, const fs::path& file) {
    Plan result;
    if (!fs::exists (file))
      return result;
    std::ifstream in (file);
    std::string header;
    std::getline (in, header);
    Survey::coordinate_t e {}, n {};
    if (header.ends_with ('\r'))
      header.pop_back ();
    const bool plumbing = header == "GARDEN_PLAN 7";
    const bool extended = header == "GARDEN_PLAN 6" || plumbing;
    const bool identified = header == "GARDEN_PLAN 5" || extended;
    const bool adjustable = header == "GARDEN_PLAN 4" || identified;
    const bool covered = header == "GARDEN_PLAN 3" || adjustable;
    const bool planted = header == "GARDEN_PLAN 2" || covered;
    if ((!planted && header != "GARDEN_PLAN 1") ||
        !(in >> e.numerical_value_ref_in (u::m) >>
          n.numerical_value_ref_in (u::m)) ||
        e != s.east || n != s.north)
      throw std::runtime_error ("Wrong plan or survey origin");
    std::string id;
    if ((!extended && identified != s.local_plot ()) ||
        (identified && (!(in >> std::quoted (id)) || id != s.plot_id)))
      throw std::runtime_error ("This layout belongs to another property");
    if (plumbing && (!s.local_plot () ||
                     !(in >> result.hose.numerical_value_ref_in (u::m))))
      throw std::runtime_error ("Missing local hose length");
    while (in >> std::ws && !in.eof ()) {
      int kind, crop = 0, material = 0;
      Proposal p;
      meters_t x {}, z {};
      auto metres = [&] (meters_t& value) {
        return bool (in >> value.numerical_value_ref_in (u::m));
      };
      if (!(in >> kind) || !metres (x) || !metres (z) || !metres (p.width) ||
          !metres (p.depth) || !metres (p.height) ||
          !(in >> p.angle.numerical_value_ref_in (u::deg)) ||
          (planted && !(in >> crop >> p.existing)) ||
          (covered && (!(in >> material) || !metres (p.mulch.thickness))) ||
          (adjustable && !metres (p.outlet)) ||
          (extended && !metres (p.rise)) || !(in >> std::quoted (p.label)) ||
          (!extended && kind > int (Kind::meadow)) ||
          (!plumbing && kind > int (Kind::spruce)) ||
          p.label.find_first_of ("\r\n") != std::string::npos || material < 0 ||
          material >= int (std::size (coverings)) || crop < 0 ||
          crop >= int (std::size (crops)) || kind < 0 ||
          kind >= int (std::size (catalog)))
        throw std::runtime_error ("Malformed plan");
      p.at = plan_position (x, z);
      p.kind = catalog[kind].kind;
      p.crop = crops[crop];
      p.mulch.material = coverings[material];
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
      result.items.push_back (std::move (p));
    }
    if (!result.valid_service (s))
      throw std::runtime_error ("Invalid hose length or too many taps");
    if (in.bad ())
      throw std::runtime_error ("Cannot read plan");
    return result;
  }

}
