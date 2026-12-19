#include "calendar.hh"
#include "existing.hh"
#include "names.hh"
#include "number.hh"
#include "plot.hh"
#include "projects.hh"
#include "survey_source.hh"

#include <moppe/file_output.hh>

#include <algorithm>
#include <format>
#include <map>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace moppe::garden {
  namespace {
    template <class Q>
    Q field (std::string text, std::string_view name, Q lo, Q hi) {
      auto value = decimal (std::move (text));
      if (!value || *value * Q::reference < lo || *value * Q::reference > hi)
        throw std::invalid_argument (
          std::format ("{} must be between {} and {}.",
                       name,
                       lo.numerical_value_in (Q::unit),
                       hi.numerical_value_in (Q::unit)));
      return *value * Q::reference;
    }

    degrees_t angle (const std::string& value,
                     std::string_view name,
                     degrees_t limit = 180.f * u::deg) {
      return field (value, name, -limit, limit);
    }
  }

  PlotOutline PlotForm::outline () const {
    const meters_t w =
      field (width, "Width in metres", 4.f * u::m, 200.f * u::m);
    const meters_t d =
      field (depth, "Depth in metres", 4.f * u::m, 200.f * u::m);
    if (shape)
      return shape->resized (w, d);
    return PlotOutline::rectangle (w, d, (size_t (gate) + 2) % 4);
  }

  Perimeter PlotForm::perimeter () const {
    if (!fenced)
      return { {}, {} };
    return { .height = rail_height,
             .opening =
               field (opening, "Gate width", .9f * u::m, 10.f * u::m) };
  }

  // Preserve the text of unaffected fields, comments and imported
  // objects. Repeated corners are replaced together, in perimeter order.
  namespace {
    using Changes = std::map<std::string, std::string>;
    std::string replace_rows (const std::string& original, Changes changes) {
      std::istringstream input (original);
      std::string result, line;
      while (std::getline (input, line)) {
        std::string key;
        std::istringstream (line) >> key;
        auto it = changes.find (key);
        if (it == changes.end ()) {
          result += line;
          if (!input.eof ())
            result += '\n';
        } else
          result += std::exchange (it->second, {});
      }
      for (const auto& [key, text] : changes)
        if (!text.empty ()) {
          if (!result.ends_with ('\n'))
            result += '\n';
          result += text;
        }
      return result;
    }

    std::string coordinates (plan_position_t p) {
      return std::format (
        "{} {}", meters_value (x_of (p)), meters_value (z_of (p)));
    }

    auto slope (const std::string& text, std::string_view name) {
      constexpr auto limit = 25.f * grade[mp_units::percent];
      return field (text, name, -limit, limit)
        .numerical_value_in (mp_units::percent);
    }

  }

  // Keep the measured gate pivot, start and corners verbatim. The form
  // projects a gate onto an edge only when drawing a new perimeter.
  std::string detached_plot (const Survey& s) {
    const auto& fence = s.parcel.fence ();
    auto text = std::format (
      "MOPPE_PLOT 2\nsurvey original\nname {}\nlocation {} {} {}\nnorth {}\n"
      "gate {}\nopening {}\nfence {}\nstart {}\n",
      s.name,
      s.latitude.numerical_value_in (u::deg),
      s.longitude.numerical_value_in (u::deg),
      clock_name (s.clock),
      s.convergence.numerical_value_in (u::deg),
      coordinates (s.parcel.gate ()),
      meters_value (fence.opening),
      meters_value (fence.height),
      coordinates (s.spawn ()));
    for (auto v : s.parcel.corners ())
      text += "corner " + coordinates (v) + "\n";
    return text;
  }

  PlotForm LocalProject::form () const {
    PlotForm form;
    form.name = site.name;
    form.revision = site.source.revision;
    const auto& parcel = site.parcel;
    const auto bounds = parcel.bounds ();
    form.width = std::format ("{}", meters_value (bounds.width ()));
    form.depth = std::format ("{}", meters_value (bounds.depth ()));
    form.fenced = parcel.fence ().height > meters_t {};
    if (form.fenced) {
      form.rail_height = parcel.fence ().height;
      form.opening = std::format ("{}", meters_value (parcel.fence ().opening));
    }
    // The form's drawing space starts at its upper-left corner. Imported
    // coordinates and the original start are preserved when saving.
    auto local = [&] (plan_position_t p) {
      auto delta = p - bounds.lo;
      return plan_position (x_of (delta), z_of (delta));
    };
    PlotOutline drawing { bounds.width (), bounds.depth (), {}, 0 };
    for (auto v : parcel.corners ())
      drawing.corners.push_back (local (v));
    drawing.move_gate (local (parcel.gate ()), form.perimeter ().opening);
    form.shape = std::move (drawing);

    // Keep the original decimal precision for display and editing.
    std::istringstream rows (plot);
    std::string line;
    while (std::getline (rows, line)) {
      std::istringstream row (line);
      std::string key;
      row >> key;
      if (key == "slope")
        row >> form.slope_x >> form.slope_z;
      else if (key == "location")
        row >> form.latitude >> form.longitude >> form.clock;
      else if (key == "north")
        row >> form.north;
    }
    return form;
  }

  plan_position_t LocalProject::start_on (const Property& property) const {
    // A user-specified start is meaningful across survey revisions.
    // Keep it while the entrance stays put and there is room to stand.
    const auto origin = site.parcel.bounds ().lo;
    auto local = [origin] (plan_position_t p) {
      return plan_position (0, 0) + (p - origin);
    };
    const auto& parcel = property.parcel;
    const auto start = local (site.spawn ());
    if (length (local (site.parcel.gate ()) - parcel.gate ()) < .0001f * u::m &&
        parcel.contains (start) &&
        std::ranges::none_of (parcel.boundary (), [&] (const Segment& edge) {
          return edge.touches (start, .4f * u::m);
        }))
      return start;
    return property.start;
  }

  std::string PlotForm::describe (std::string_view id,
                                  const LocalProject* source) const {
    const auto before = source ? source->form () : PlotForm {};
    Changes change;
    if (!source || id != source->site.plot_id)
      change["id"] = std::format ("id {}\n", id);
    if (!source || name != before.name) {
      check_name (name);
      change["name"] = "name " + name + "\n";
    }
    if (!source || latitude != before.latitude ||
        longitude != before.longitude || clock != before.clock)
      change["location"] = std::format (
        "location {} {} {}\n",
        angle (latitude, "Latitude", 90.f * u::deg).numerical_value_in (u::deg),
        angle (longitude, "Longitude").numerical_value_in (u::deg),
        clock_name (civil_clock (clock)));
    if (!source || north != before.north)
      change["north"] = std::format (
        "north {}\n", angle (north, "North angle").numerical_value_in (u::deg));
    if (revision != before.revision) {
      if (!survey_key (revision))
        throw std::invalid_argument ("Expected a survey revision name.");
      change["MOPPE_PLOT"] = "MOPPE_PLOT 2\n";
      change["survey"] = std::format ("survey {}\n", revision);
      change["slope"] = "";
    } else if (revision.empty () && (!source || slope_x != before.slope_x ||
                                     slope_z != before.slope_z))
      change["slope"] = std::format ("slope {} {}\n",
                                     slope (slope_x, "East grade"),
                                     slope (slope_z, "South grade"));
    const bool boundary = !source || fenced != before.fenced ||
                          opening != before.opening ||
                          rail_height != before.rail_height;
    if (boundary) {
      const auto rails = perimeter ();
      change["fence"] =
        fenced ? std::format ("fence {}\n", meters_value (rails.height)) : "";
      change["opening"] =
        fenced ? std::format ("opening {}\n", meters_value (rails.opening))
               : "";
    }
    const bool resize = !source || width != before.width ||
                        depth != before.depth || shape != before.shape ||
                        gate != before.gate;
    if (resize || boundary) {
      const auto property = outline ().property (perimeter ());
      const auto& parcel = property.parcel;
      const auto origin =
        source ? source->site.parcel.bounds ().lo : plan_position (0, 0);
      auto world = [&] (plan_position_t v) {
        return origin + (v - plan_position (0, 0));
      };
      if (resize)
        for (auto v : parcel.corners ())
          change["corner"] += "corner " + coordinates (world (v)) + "\n";
      auto at = world (parcel.gate ());
      if (!source || length (at - source->site.parcel.gate ()) > .0001f * u::m)
        change["gate"] = "gate " + coordinates (at) + "\n";
      auto start =
        world (source ? source->start_on (property) : property.start);
      if (!source || length (start - source->site.spawn ()) > .0001f * u::m) {
        change["start"] = "start " + coordinates (start) + "\n";
        // A composed view at the old entrance would now face away
        // from the garden. Follow the new approach instead.
        change["arrival"] = "";
      }
    }
    return replace_rows (source ? source->plot : "MOPPE_PLOT 1\n",
                         std::move (change));
  }

  Survey PlotForm::preview () const {
    std::istringstream description (describe ("preview"));
    return read_plot (description, {});
  }

  namespace {
    Survey revised (const LocalProject& source, const std::string& plot) {
      if (!source.site.managed ())
        throw std::invalid_argument ("Make a copy before editing this study.");
      std::istringstream input (plot);
      auto next = read_plot (input, source.site.directory);
      const auto& before = source.site;
      if (!before.planar () &&
          (before.east != next.east || before.north != next.north ||
           before.source.epsg != next.source.epsg ||
           before.source.horizontal != next.source.horizontal ||
           before.source.vertical != next.source.vertical ||
           before.source.kalna != next.source.kalna))
        throw std::runtime_error ("Align the survey to the current plan grid.");
      install_existing (next, source.features);
      check_layouts (source.site, next, source.designs);
      return next;
    }

    Survey publish (const LocalProject& project, std::string data) {
      // Recheck every design and the shared features against their current
      // contents. A different plot description requires reopening the form.
      const auto& site = project.site;
      auto current = LocalProject::read (site.directory);
      if (current.plot != project.plot)
        throw std::runtime_error ("This plot has changed. Reopen it to edit.");
      auto result = revised (current, data);
      if (result.source.revision != site.source.revision)
        check_survey_assets (result);
      if (data != current.plot) {
        files::AtomicOutput out (site.directory / "plot.txt");
        out.stream () << data;
        out.publish ();
      }
      return result;
    }
  }

  Survey LocalProject::preview (const PlotForm& form) const {
    return revised (*this, form.describe (site.plot_id, this));
  }

  Survey LocalProject::revise (const PlotForm& form) const {
    return publish (*this, form.describe (site.plot_id, this));
  }

  Survey LocalProject::use_survey (std::string_view revision) const {
    if (revision.empty ())
      throw std::invalid_argument ("Choose a survey revision.");
    auto next = form ();
    next.revision = revision;
    return revise (next);
  }
}
