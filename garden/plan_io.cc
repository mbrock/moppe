#include "plan.hh"
#include "yard.hh"

#include <moppe/file_output.hh>

#include <algorithm>
#include <charconv>
#include <format>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace moppe::garden {
  namespace {
    // Each edition appends fields to its predecessor. Write the oldest
    // edition that can represent the property and all the items on it.
    enum class Edition {
      basic = 1,
      planted,
      mulch,
      outlet,
      property,
      structures,
      plumbing
    };

    // Managed drawings are in the local frame of the property ID. A
    // first survey can register that frame without rewriting any layout.
    // Unidentified studies still require their exact mapped origin.
    Survey::GridPoint layout_origin (const Survey& s) {
      return s.managed () ? Survey::GridPoint {}
                          : Survey::GridPoint { s.east, s.north };
    }

    Edition required_edition (const Survey& site, const Plan& layout) {
      auto v = site.managed () ? Edition::property : Edition::planted;
      if (layout.hose != meters_t {})
        return Edition::plumbing;
      for (auto& item : layout.items) {
        if (item.kind == Kind::post)
          return Edition::plumbing;
        if (item.kind > Kind::meadow)
          v = Edition::structures;
        else if (item.outlet != meters_t {})
          v = std::max (v, Edition::outlet);
        else if (item.mulch.present ())
          v = std::max (v, Edition::mulch);
      }
      return v;
    }

    Edition edition (std::string_view header) {
      if (header.ends_with ('\r'))
        header.remove_suffix (1);
      constexpr std::string_view prefix = "GARDEN_PLAN ";
      if (!header.starts_with (prefix))
        throw std::runtime_error ("Missing plan header");
      header.remove_prefix (prefix.size ());
      unsigned v {};
      const auto end = header.data () + header.size ();
      auto result = std::from_chars (header.data (), end, v);
      if (result.ec != std::errc {} || result.ptr != end ||
          v < unsigned (Edition::basic) || v > unsigned (Edition::plumbing))
        throw std::runtime_error ("Unsupported plan version");
      return Edition (v);
    }

    Proposal read_item (std::istream& in, Edition v) {
      int kind, crop = 0, material = 0;
      Proposal p;
      meters_t x {}, z {};
      auto metres = [&] (meters_t& value) {
        return bool (in >> value.numerical_value_ref_in (u::m));
      };
      if (!(in >> kind) || !metres (x) || !metres (z) || !metres (p.width) ||
          !metres (p.depth) || !metres (p.height) ||
          !(in >> p.angle.numerical_value_ref_in (u::deg)) ||
          (v >= Edition::planted && !(in >> crop >> p.existing)) ||
          (v >= Edition::mulch &&
           (!(in >> material) || !metres (p.mulch.thickness))) ||
          (v >= Edition::outlet && !metres (p.outlet)) ||
          (v >= Edition::structures && !metres (p.rise)) ||
          !(in >> std::quoted (p.label)) || !(in >> std::ws).eof () ||
          (v < Edition::structures && kind > int (Kind::meadow)) ||
          (v < Edition::plumbing && kind > int (Kind::spruce)) ||
          p.label.find_first_of ("\r\n") != std::string::npos || material < 0 ||
          material >= int (std::size (coverings)) || crop < 0 ||
          crop >= int (std::size (crops)) || kind < 0 ||
          kind >= int (std::size (catalog)))
        throw std::runtime_error ("Malformed plan item");
      p.at = plan_position (x, z);
      p.kind = catalog[kind].kind;
      p.crop = crops[crop];
      p.mulch.material = coverings[material];
      return p;
    }

    void write_item (std::ostream& out, const Proposal& p, Edition v) {
      out << std::format ("{} {} {} {} {} {} {} {} {} ",
                          int (p.kind),
                          meters_value (x_of (p.at)),
                          meters_value (z_of (p.at)),
                          meters_value (p.width),
                          meters_value (p.depth),
                          meters_value (p.height),
                          p.angle.numerical_value_in (u::deg),
                          int (p.crop),
                          int (p.existing));
      if (v >= Edition::mulch)
        out << std::format (
          "{} {} ", int (p.mulch.material), meters_value (p.mulch.thickness));
      if (v >= Edition::outlet)
        out << std::format ("{} ", meters_value (p.outlet));
      if (v >= Edition::structures)
        out << std::format ("{} ", meters_value (p.rise));
      out << std::quoted (p.label) << '\n';
    }

    Proposal on_site (const Survey& s, Proposal p) {
      if (!p.fits (s))
        throw std::runtime_error ("Plan falls outside survey parcel");
      // Older plans contain heights relative to a shared export pivot.
      // Use today's survey for the frame, retaining all planting choices.
      if (p.existing) {
        if (auto actual = surveyed_bed (s, p.at)) {
          auto corrected = Proposal::measured (s, *actual);
          corrected.crop = p.crop;
          corrected.mulch = p.mulch;
          corrected.label = p.label;
          return corrected;
        }
        // Detached studies may predate the current set of yard parts.
        if (s.managed () || !s.source.kalna)
          throw std::runtime_error ("Missing existing bed for this crop");
      }
      return p;
    }

    // Groups freeze the item columns at edition 7. Only horizontal
    // offsets survive. A group's origin never identifies its old plot.
    constexpr auto group_edition = Edition::plumbing;
    constexpr std::string_view group_header = "GARDEN_GROUP 1";

    void check_piece (const Proposal& item) {
      if (item.existing || !item.valid_model () ||
          item.label.find_first_of ("\r\n") != std::string::npos ||
          abs (x_of (item.at)) > 400.f * u::m ||
          abs (z_of (item.at)) > 400.f * u::m)
        throw std::runtime_error ("Invalid saved group item");
    }

    void read_items (std::istream& in, Edition v, const auto& consume) {
      std::istringstream row;
      row.imbue (std::locale::classic ());
      std::string line;
      while (std::getline (in, line)) {
        if (line.find_first_not_of (" \t\r") == line.npos)
          continue;
        row.clear ();
        row.str (line);
        consume (read_item (row, v));
      }
      if (in.bad ())
        throw std::runtime_error ("Cannot read plan items");
    }
  }

  void Plan::save (const Survey& s, const fs::path& file) const {
    if (!valid_service (s))
      throw std::runtime_error ("Invalid hose length or too many taps");
    const auto v = required_edition (s, *this);
    files::AtomicOutput output (file);
    auto& out = output.stream ();
    // Shortest round-trip decimal, independent of the display locale.
    const auto origin = layout_origin (s);
    out << std::format ("GARDEN_PLAN {}\n{} {}\n",
                        int (v),
                        origin.east.numerical_value_in (u::m),
                        origin.north.numerical_value_in (u::m));
    if (v >= Edition::property)
      out << std::quoted (s.plot_id) << '\n';
    if (v >= Edition::plumbing)
      out << std::format ("{}\n", meters_value (hose));
    for (const auto& p : items) {
      if (!p.fits (s) || p.label.find_first_of ("\r\n") != std::string::npos)
        throw std::runtime_error ("Invalid plan item");
      write_item (out, p, v);
    }
    output.publish ();
  }

  Plan Plan::read (const Survey& s, const fs::path& file) {
    Plan result;
    if (!fs::exists (file))
      return result;
    std::ifstream in (file);
    in.imbue (std::locale::classic ());
    std::string line;
    std::getline (in, line);
    const auto v = edition (line);
    Survey::coordinate_t e {}, n {};
    const auto origin = layout_origin (s);
    if (!(in >> e.numerical_value_ref_in (u::m) >>
          n.numerical_value_ref_in (u::m)) ||
        e != origin.east || n != origin.north)
      throw std::runtime_error ("Wrong plan or survey origin");
    std::string id;
    if ((v < Edition::structures && (v == Edition::property) != s.managed ()) ||
        (v >= Edition::property &&
         (!(in >> std::quoted (id)) || id != s.plot_id)))
      throw std::runtime_error ("This layout belongs to another property");
    if (v >= Edition::plumbing &&
        (!s.accepts_posts () ||
         !(in >> result.hose.numerical_value_ref_in (u::m))))
      throw std::runtime_error ("Missing local hose length");
    // Parse each item independently. A missing label or measurement must
    // never consume the first field of the next row.
    read_items (in, v, [&] (Proposal p) {
      if (p.existing && std::ranges::any_of (result.items, [&] (const auto& a) {
            return a.existing && a.at == p.at;
          }))
        throw std::runtime_error ("Repeated planting in an existing bed");
      result.items.push_back (on_site (s, std::move (p)));
    });
    if (!result.valid_service (s))
      throw std::runtime_error ("Invalid hose length or too many taps");
    return result;
  }

  void Plan::save_group (const fs::path& file) const {
    if (items.empty () || hose != meters_t {})
      throw std::runtime_error ("Choose some items to save.");
    files::AtomicOutput output (file);
    auto& out = output.stream ();
    out << group_header << '\n';
    for (const auto& p : items) {
      check_piece (p);
      write_item (out, p, group_edition);
    }
    output.publish ();
  }

  Plan Plan::read_group (const fs::path& file) {
    std::ifstream in (file);
    std::string header;
    std::getline (in, header);
    if (header.ends_with ('\r'))
      header.pop_back ();
    if (header != group_header)
      throw std::runtime_error ("Not a saved group.");
    Plan group;
    read_items (in, group_edition, [&] (Proposal p) {
      check_piece (p);
      group.items.push_back (std::move (p));
    });
    if (group.items.empty ())
      throw std::runtime_error ("Empty saved group.");
    return group;
  }
}
