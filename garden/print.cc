#include "print.hh"
#include "print_site.hh"
#include "rain.hh"
#include "schedule.hh"
#include "soil.hh"
#include "yard.hh"

#include <moppe/shared/irrigation.hh>
#include <moppe/shared/waterworks.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>

namespace moppe::garden {
  namespace {
    using namespace sheets;
    using namespace pdf;
    using u::m;
    constexpr Ink ink = 0x173d38, dark = 0x274947, quiet = 0x476761;
    constexpr Ink fog = 0xd4e1da, faint = 0xedf2ee, white = 0xffffff;
    constexpr Ink copper = 0xa04028, green = 0x387555, blue = 0x176889;
    constexpr auto left = Align::left, centre = Align::centre,
                   right = Align::right;
    constexpr Ink exposure[] { 0x515e87, 0x8cacc7, 0xc3dad9, 0xf6e6a8,
                               0xf4c562, 0xec9947, 0xd66a35 };

    template <class... Args>
    std::string fmt (const char* format, Args... args) {
      char buffer[160];
      std::snprintf (buffer, sizeof buffer, format, args...);
      return buffer;
    }

    auto hours (hours_t t) {
      return t.numerical_value_in (si::hour);
    }
    std::string time_label (hours_t t) {
      auto minutes = int (std::lround (60 * hours (t)));
      return fmt ("%d:%02d", minutes / 60, minutes % 60);
    }

    std::string title_of (const Proposal& a) {
      if (!a.label.empty ())
        return a.label;
      return std::string (a.crop != Crop::soil ? name (a.crop) : name (a.kind));
    }

    std::string dimensions (const Proposal& a) {
      return fmt (
        "%.2f × %.2f m", meters_value (a.width), meters_value (a.depth));
    }

    Ink heat (hours_t t) {
      return exposure[std::clamp (int (hours (t) / 2), 0, 6)];
    }

    struct Pins {
      Book& book;
      std::vector<Point> labels;
      std::vector<Point> anchors;

      void mark (Point q, const std::string& value, Ink colour, bool strong) {
        auto fits = [&] (Point a) {
          if (a.x < Plot::left + 4 || a.x > Plot::left + Plot::width - 4 ||
              a.y < Plot::top + 4 || a.y > Plot::top + Plot::height - 4)
            return false;
          // Keep the tip of every leader visible, including the ones
          // for later rows. They can be as close as two adjacent beds.
          if (std::ranges::any_of (anchors, [&] (Point b) {
                return std::hypot (b.x - a.x, b.y - a.y) < 4.55f;
              }))
            return false;
          return std::ranges::none_of (labels, [&] (Point b) {
            return std::hypot (b.x - a.x, b.y - a.y) < 7.7f;
          });
        };
        Point a = q;
        bool found = false;
        for (int j = 0; j < 8 && !found; ++j) {
          for (int k = 0; k < 12; ++k) {
            float angle = (k - 1) * std::numbers::pi_v<float> / 6;
            float radius = 6.7f + j * 3.8f;
            a = { q.x + std::cos (angle) * radius,
                  q.y + std::sin (angle) * radius };
            if (fits (a)) {
              found = true;
              break;
            }
          }
        }
        if (!found)
          a = q;
        labels.push_back (a);
        book.line (q, a, white, .76f);
        book.line (q, a, colour, .32f);
        book.circle (q, .65f, colour, white, .16f);
        book.circle (a, 3.15f, strong ? colour : white, white, .85f);
        book.circle (a, 3.15f, none, colour, .29f);
        book.text (a.x,
                   a.y + 1.05f,
                   value,
                   3.1f,
                   strong ? white : colour,
                   true,
                   centre,
                   5);
      }
    };

    struct Drawing {
      const Survey& s;
      const Shade& world;
      const Plan& layout;
      game::Waterworks water;
      const std::string& title;
      Date date;
      Visibility visibility;
      Book& book;
      Plot plot;
      Shade proposals;
      std::vector<Mark> fixed;
      plan_position_t sensor;
      Schedule access;
      int page = 0;

      Drawing (const Survey& site,
               const Shade& w,
               const Plan& plan,
               const std::string& name,
               Date day,
               Visibility v,
               Book& b,
               std::optional<plan_position_t> pin)
          : s (site), world (w), layout (plan),
            water (installation (site, plan)), title (name), date (day),
            visibility (v), book (b), plot (site),
            proposals (plan.shadows (site)), fixed (s.marks),
            sensor (pin && s.parcel.contains (*pin) ? *pin
                    : !world.beds ().empty ()
                      ? moppe::plan (world.beds ().front ().soil)
                    : s.parcel.contains (plot.centre) ? plot.centre
                                                      : s.start),
            access (s, world, layout, water, sensor) {
        // Printing always includes the actual neighbourhood and every saved
        // proposal, even while the interactive view is hiding a layer.
        visibility.buildings = visibility.proposed = true;
        visibility.open_store = visibility.lift_roofs = false;
        // A numbered bed or crop label already points at each box.
        std::erase_if (fixed, [&] (const Mark& mark) {
          return world.bed_at (mark.at) != nullptr;
        });
        std::ranges::stable_sort (
          fixed, {}, [] (const Mark& p) { return z_of (p.at); });
      }

      void heading (std::string_view kind) {
        book.page ();
        book.box (11, 9.2f, 4, 13.7f, copper);
        book.text (19,
                   13.3f,
                   "DĀRZS     /     " + s.name +
                     (s.source.kalna ? "     /     Rīga" : ""),
                   3.85f,
                   quiet,
                   true);
        book.text (19, 23.2f, title, 8.6f, ink, true, left, 170);
        book.text (286,
                   13.4f,
                   fmt ("%02d", ++page) + "     /     " + std::string (kind),
                   4.8f,
                   ink,
                   true,
                   right);
        book.text (
          286, 22.1f, "Study date   " + iso (date), 3.85f, quiet, false, right);
        book.line ({ 11, 400 }, { 286, 400 }, fog, .43f);
        const auto foot = s.source.note.empty () ? 406.f : 404.f;
        if (!s.source.note.empty ())
          book.text (
            11, foot + 9.5f, s.source.note, 3.4f, copper, true, left, 272);
        book.text (
          11,
          foot,
          s.planar ()
            ? "Local plot    /    User measurements and approximate buildings"
            : "Survey sources    " + s.source.credit,
          3.5f,
          dark,
          false,
          left,
          197);
        book.text (11,
                   foot + 5.2f,
                   "Planning aid only. Check positions and buried services "
                   "on site before digging.",
                   3.45f,
                   quiet);
        book.text (286,
                   foot,
                   s.planar ()
                     ? "Local metres"
                     : s.source.horizontal + "    /    " + s.source.vertical,
                   3.45f,
                   dark,
                   true,
                   right,
                   76);
        book.text (286,
                   foot + 5.2f,
                   "Print at 100%   ·   No page fitting",
                   3.45f,
                   quiet,
                   false,
                   right);
      }

      void section (float y, std::string_view text) {
        book.line ({ 214, y }, { 286, y }, ink, .42f);
        book.text (214, y + 7.1f, text, 4.45f, ink, true);
      }

      void scale_bar (bool field = false) {
        book.text (214, 35, "GRID NORTH", 3.4f, quiet, true);
        book.text (214,
                   43.8f,
                   fmt ("A3   1:%d      A4   1:%d",
                        plot.denominator,
                        plot.denominator * 3 / 2),
                   4.05f,
                   ink,
                   true);
        auto arrow = [&] (Point p) {
          return plot.north_right ? Point { 286 - p.y, 37.5f + p.x }
                                  : Point { 280 + p.x, 30 + p.y };
        };
        book.path (std::array { arrow ({ 0, 0 }),
                                arrow ({ 4, 15 }),
                                arrow ({ 0, 12.4f }),
                                arrow ({ -4, 15 }) },
                   ink,
                   .35f,
                   ink,
                   true);
        book.path (std::array { arrow ({ 0, 2.4f }),
                                arrow ({ 2.9f, 13.6f }),
                                arrow ({ 0, 11.6f }) },
                   none,
                   0,
                   white,
                   true);
        const int metres = std::max (1, plot.denominator / 200);
        const auto bar = metres * plot.scale;
        for (int i = 0; i < 10; ++i)
          book.box (
            214 + bar * i, 49.5f, bar, 2.6f, i % 2 ? white : ink, ink, .2f);
        for (int i : { 0, 2, 5, 10 })
          book.text (214 + bar * i,
                     57,
                     std::to_string (i * metres),
                     3.1f,
                     ink,
                     true,
                     centre);
        book.text (268, 52.3f, "metres", 3.1f, quiet);
        book.text (214,
                   64,
                   field ? "Grid   5 m       Colour cells   0.5 m"
                         : "Fine grid   1 m       Bold grid   5 m",
                   3.55f,
                   dark);
      }

      void frame () {
        book.box (plot.left, plot.top, plot.width, plot.height, 0xf5f7f4);
        book.clip (plot.left, plot.top, plot.width, plot.height);
        auto points = boundary ();
        book.path (points, none, 0, white, true);
      }

      std::vector<Point> boundary () const {
        std::vector<Point> points;
        for (auto v : s.parcel.corners ())
          points.push_back (plot.at (v));
        return points;
      }

      void grid (bool light) {
        const auto middle = plot.at (plan_position (0, 0));
        auto line = [&] (int i, Point a, Point b) {
          bool major = (i % 5 == 0);
          if (!light || major)
            book.line (a,
                       b,
                       major ? light ? 0xf6f7ed : 0xb6ccc1 : 0xe0e9e3,
                       major ? .18f : .103f);
        };
        const auto x0 = int (std::floor ((plot.left - middle.x) / plot.scale));
        const auto y0 = int (std::floor ((plot.top - middle.y) / plot.scale));
        for (int i = x0; i <= x0 + int (plot.width / plot.scale) + 1; ++i) {
          float x = middle.x + i * plot.scale;
          line (i, { x, plot.top }, { x, plot.top + plot.height });
        }
        for (int i = y0; i <= y0 + int (plot.height / plot.scale) + 1; ++i) {
          float y = middle.y + i * plot.scale;
          line (i, { plot.left, y }, { plot.left + plot.width, y });
        }
      }

      void fabric (bool study) {
        if (!study)
          for (std::size_t i = 1; i < s.path.size (); ++i)
            book.line (
              plot.at (s.path[i - 1]), plot.at (s.path[i]), 0xeee8da, 4.3f);
        book.draw_mask (plot.left, plot.top, plot.width, plot.height);
        auto boundary_line = boundary ();
        book.path (boundary_line, ink, .54f, none, true);
        for (auto q : boundary_line)
          book.circle (q, 1.2f, white, ink, .4f);
        for (const auto& t : s.trees) {
          if (!t.local)
            continue;
          auto q = plot.at (plan (t.foot));
          float rx = meters_value (t.east_radius) * plot.scale;
          float ry = meters_value (t.north_radius) * plot.scale;
          if (plot.north_right)
            std::swap (rx, ry);
          std::vector<Point> crown;
          for (int i = 0; i < 72; ++i) {
            float a = i * std::numbers::pi_v<float> / 36;
            float r = 1 + .044f * std::cos (a * 9) + .03f * std::sin (a * 5);
            crown.push_back (
              { q.x + rx * r * std::cos (a), q.y + ry * r * std::sin (a) });
          }
          book.path (crown,
                     study ? quiet : 0x79a58a,
                     .25f,
                     none,
                     true,
                     study ? 1.2f : 0);
          book.circle (
            q,
            std::max (.9f, meters_value (t.trunk_radius) * plot.scale),
            dark,
            white,
            .28f);
        }
        if (!study && water.installed ()) {
          if (water.service.street_main) {
            auto pipe =
              game::supply_lines (s.yard, [&] (auto q) { return s.level (q); });
            for (const auto& run : pipe) {
              std::vector<Point> points;
              for (auto v : run)
                points.push_back (plot.at (plan (v)));
              book.path (points, blue, .42f, none, false, 1.1f);
            }
          }
          for (auto& tap : water.taps ()) {
            auto q = plot.at (plan (tap.spout));
            book.circle (q, 1.6f, white, blue, .48f);
            book.circle (q, .82f, blue);
          }
          if (!water.service.street_main)
            return;
          auto main = plot.at (plan (water.well.at));
          book.box (
            main.x - 1.55f, main.y - 1.55f, 3.1f, 3.1f, blue, white, .4f);
        }
      }

      void symbols (bool light) {
        // A whole schedule of circles obscures the very patches being
        // studied. Keep the key on sheet one and the outlines on every
        // study when there are more rows than fit in the site legend.
        const bool crowded = layout.items.size () > legend_rows;
        const bool numbers = !light || !crowded;
        for (const auto& a : layout.items) {
          auto q = plot.at (a.at);
          if (a.tree (s)) {
            std::vector<Point> outline;
            for (int i = 0; i < 48; ++i) {
              float angle = i * std::numbers::pi_v<float> / 24;
              outline.push_back (plot.at (
                a.at + plan_displacement (a.width * (.5f * std::cos (angle)),
                                          a.depth * (.5f * std::sin (angle)))));
            }
            book.path (outline, copper, .5f, none, true, .8f);
            book.circle (q, 1.15f, copper);
          } else {
            auto fill = a.kind == Kind::meadow   ? 0xf2dda3u
                        : a.kind == Kind::clover ? 0xc2dcabu
                        : a.kind == Kind::path   ? 0xe8c69eu
                        : a.kind == Kind::patio  ? 0xddd8cau
                        : a.roofed ()            ? 0xbecdd0u
                                                 : 0xf7ceb9u;
            auto corners = std::array { plot.at (a.point (-.5f, -.5f)),
                                        plot.at (a.point (.5f, -.5f)),
                                        plot.at (a.point (.5f, .5f)),
                                        plot.at (a.point (-.5f, .5f)) };
            book.path (corners,
                       copper,
                       numbers ? .48f : .32f,
                       light ? none : fill,
                       true);
            if (a.roofed () && a.rise > meters_t {}) {
              auto ridge = std::array { plot.at (a.point (-.5f, 0.f)),
                                        plot.at (a.point (.5f, 0.f)) };
              book.path (ridge, copper, .33f);
            }
            if (!light && a.cover ()) {
              for (int i = -3; i <= 3; ++i)
                for (int j = -2; j <= 2; ++j)
                  book.circle (plot.at (a.point (i * .13f, j * .16f)),
                               .28f,
                               a.kind == Kind::clover ? green : copper);
            }
          }
        }
        Pins pins { book, {}, {} };
        if (water.installed ()) {
          for (const auto& tap : water.taps ())
            pins.labels.push_back (plot.at (plan (tap.spout)));
          if (water.service.street_main)
            pins.labels.push_back (plot.at (plan (water.well.at)));
        }
        if (numbers) {
          if (crowded)
            for (const auto& row : access.rows)
              pins.anchors.push_back (plot.at (row.p.at));
          for (const auto& row : access.rows)
            if (!light || !row.fixed)
              pins.mark (plot.at (row.p.at),
                         row.id,
                         row.fixed ? green : copper,
                         !row.fixed);
        }
        if (!light) {
          int id = 0;
          for (auto& a : fixed) {
            if (id == 13)
              break;
            pins.mark (
              plot.at (a.at), std::string (1, char ('A' + id++)), dark, false);
          }
        } else {
          auto q = plot.at (sensor);
          book.circle (q, 2.5f, none, white, 1.7f);
          book.circle (q, 2.5f, none, ink, .65f);
          book.circle (q, .75f, ink);
        }
        book.unclip ();
        book.box (
          plot.left, plot.top, plot.width, plot.height, none, fog, .26f);
      }

      static constexpr int legend_rows = 7;

      void site_page () {
        heading ("Site plan");
        frame ();
        grid (false);
        fabric (false);
        symbols (false);
        scale_bar ();
        section (72, "Existing site");
        book.text (214,
                   87.6f,
                   fmt ("%.1f sq m    /    %zu boundary points",
                        s.parcel.area ().numerical_value_in (u::m2),
                        s.parcel.corners ().size ()),
                   3.75f,
                   quiet);
        int i = 0;
        for (auto& a : fixed) {
          if (i == 13)
            break;
          float y = 97 + i * 7.7f;
          book.circle ({ 217, y }, 2.64f, white, dark, .25f);
          book.text (217,
                     y + 1,
                     std::string (1, char ('A' + i++)),
                     3.1f,
                     dark,
                     true,
                     centre);
          book.text (223, y + 1.15f, a.name, 3.8f, dark, false, left, 61);
        }
        if (!world.beds ().empty ())
          book.text (
            214, 201, "B numbers mark unplanted beds.", 3.55f, green, true);
        section (207, "Reading the plan");
        if (water.service.street_main) {
          book.line ({ 214, 224 }, { 224, 224 }, blue, .5f, 1.2f);
          book.text (227, 225.3f, "Inferred pipe run", 3.65f, dark);
          book.box (214.6f, 231.7f, 3, 3, blue);
          book.circle ({ 222, 233.2f }, 1.5f, white, blue, .55f);
          book.text (227, 234.5f, "Main and taps", 3.65f, dark);
        } else if (water.installed ()) {
          book.circle ({ 219, 233.2f }, 1.5f, white, blue, .55f);
          book.text (227, 234.5f, "Hose post", 3.65f, dark);
        }
        book.circle ({ 219, 243 }, 3.2f, none, green, .35f);
        book.circle ({ 219, 243 }, .85f, ink);
        book.text (227, 244.3f, "Approximate tree crown", 3.65f, dark);
        book.box (216, 251.2f, 6, 3, 0xf7ceb9, copper, .4f);
        book.text (227, 254, "Planned change", 3.65f, dark);
        section (264, fmt ("Changes    /    %zu", layout.items.size ()));
        if (layout.items.empty ()) {
          book.text (214, 283, "Measured site only", 4.1f, dark, true);
          book.text (214, 291, "Space for new ideas", 3.7f, quiet);
        }
        int shown = 0;
        for (const auto& a : layout.items) {
          if (shown == legend_rows)
            break;
          float y = 282 + shown * 14.5f;
          book.circle ({ 217, y }, 3.04f, copper);
          book.text (
            217, y + 1, std::to_string (++shown), 3.1f, white, true, centre);
          book.text (223, y + 1.1f, title_of (a), 3.93f, ink, true, left, 62);
          book.text (223, y + 6.9f, dimensions (a), 3.44f, quiet);
        }
        if (layout.items.empty ())
          for (int j = 0; j < 8; ++j)
            book.line (
              { 214, 302.f + j * 11 }, { 286, 302.f + j * 11 }, fog, .2f);
        book.text (
          214, 394, "Full list in the planting schedule", 3.35f, quiet, true);
      }

      void sun_page () {
        heading ("Direct sunlight");
        const auto day =
          sample_day (s, world, date, visibility, .5f * m, &proposals);
        const auto study =
          study_light (s, world, proposals, sensor, date, visibility);
        frame ();
        const auto pitch = meters_value (day.step) * plot.scale;
        int six = 0;
        for (auto& c : day.cells) {
          auto q = plot.at (plan (c.point));
          book.box (q.x - pitch * .5f,
                    q.y - pitch * .5f,
                    pitch + .023f,
                    pitch + .023f,
                    heat (c.sun));
          if (c.sun >= 6.f * si::hour)
            ++six;
        }
        grid (true);
        fabric (true);
        symbols (true);
        scale_bar (true);
        section (72, "Hours on the soil");
        for (int i = 0; i < 7; ++i) {
          book.box (214 + i * 10, 86, 10.02f, 7.4f, exposure[i]);
          book.text (214 + i * 10,
                     99.6f,
                     i == 6 ? "12+" : std::to_string (i * 2),
                     3.25f,
                     dark,
                     true);
        }
        const float fraction =
          day.cells.empty () ? 0.f : 100.f * six / day.cells.size ();
        book.text (214, 116, fmt ("%.1f%%", fraction), 9, ink, true);
        book.text (
          214, 124, "of sampled points get 6 h or more.", 3.65f, quiet);
        book.text (214,
                   133.6f,
                   fmt ("%zu points   ·   0.5 m grid", day.cells.size ()),
                   3.65f,
                   quiet);
        book.text (214,
                   141.4f,
                   visibility.foliage ? "Deciduous trees in leaf"
                                      : "Bare deciduous trees",
                   3.65f,
                   quiet);
        section (153, "At the marked point");
        book.circle ({ 281, 159 }, 2.6f, white, ink, .6f);
        book.circle ({ 281, 159 }, .7f, ink);
        book.text (
          214, 177, time_label (study.today.direct ()) + " h", 9.5f, ink, true);
        book.text (214, 185, "Direct sun on " + iso (date), 3.65f, quiet);
        book.text (214, 197, "Without buildings", 3.6f, quiet);
        book.text (
          286, 197, time_label (study.without_city), 4, ink, true, right);
        if (study.bed) {
          book.text (214, 206, "Bed range", 3.6f, quiet);
          book.text (286,
                     206,
                     time_label (study.bed->least) + " to " +
                       time_label (study.bed->most),
                     3.8f,
                     ink,
                     true,
                     right);
        }
        section (217, "Around the year");
        book.text (214,
                   232,
                   "Hours on each 21st   ·   " + clock_label (s.clock),
                   3.48f,
                   quiet);
        for (unsigned i = 0; i < study.months.size (); ++i) {
          float y = 240 + 8.15f * i;
          auto daily = study.months[i].direct ();
          book.text (214, y + 3.3f, month_labels[i], 3.65f, dark, true);
          book.box (225.6f, y, 44, 4.15f, faint);
          if (hours (daily) > 0)
            book.box (225.6f, y, hours (daily) * 2.2f, 4.15f, heat (daily));
          book.text (
            286, y + 3.3f, time_label (daily), 3.65f, dark, true, right);
        }
        section (343, "How to read this sheet");
        int i = 0;
        for (std::string line : { "Clear sky, 15-minute samples.",
                                  "The sensor sits 15 cm above",
                                  "ground or the soil in a raised bed.",
                                  "The model includes buildings and",
                                  "approximate crowns. Clouds and",
                                  "reflected light are excluded." }) {
          book.text (214, 359 + 6.85f * i++, line, 3.53f, quiet);
        }
        if (water.installed ())
          water_page (day);
      }

      void water_page (const SunMap& samples) {
        heading ("Water and walking");
        const auto& w = water;
        const auto reach = w.service.hose_length;
        const bool measured = w.service.street_main;
        const auto taps = w.taps ().size ();
        const auto from = [&] (int t, plan_position_t at) {
          return length (plan (w.taps ()[t].spout) - at);
        };
        auto pitch = meters_value (samples.step) * plot.scale;
        constexpr Ink zones[] { 0xf0e3ca, 0xb9dcec, 0xb5deca, 0x78b6b0 };
        std::array<int, 4> count {};
        frame ();
        for (const auto& cell : samples.cells) {
          auto at = plan (cell.point);
          // On the measured site separate front and rear. On a
          // plot with any number of posts, count overlapping circles.
          int zone = 0;
          for (unsigned i = 0; i < taps; ++i)
            if (i != w.service.sink && from (i, at) <= reach)
              zone += measured ? 1 << i : 1;
          if (!measured && zone > 1)
            zone = 3;
          ++count[zone];
          auto q = plot.at (at);
          book.box (q.x - pitch * .5f,
                    q.y - pitch * .5f,
                    pitch + .023f,
                    pitch + .023f,
                    zones[zone]);
        }
        grid (true);
        fabric (false);
        for (unsigned i = 0; i < taps; ++i) {
          if (i == w.service.sink)
            continue;
          const auto q = plot.at (plan (w.taps ()[i].spout));
          book.circle (
            q, meters_value (reach) * plot.scale, none, i ? green : blue, .33f);
          book.circle (q, 2.8f, i ? green : blue, white, .45f);
          auto letter =
            measured ? (i ? "R" : "F") : std::string (1, char ('A' + i));
          book.text (q.x, q.y + 1, letter, 3, white, true, centre);
        }
        auto gate = s.parcel.gate ();
        const auto origin = access.origin;
        auto route = [&] (const std::optional<Trip>& trip, Ink colour) {
          if (!trip)
            return;
          std::vector<Point> line;
          for (auto v : trip->line)
            line.push_back (plot.at (v));
          book.path (line, white, 1.65f);
          book.path (line, colour, .86f);
        };
        route (access.to_pin, copper);
        route (access.to_tap, ink);
        auto point = plot.at (origin);
        book.circle (point, 3, dark, white, .45f);
        book.text (
          point.x, point.y + 1, measured ? "K" : "G", 3, white, true, centre);
        symbols (true);
        scale_bar (true);
        section (72, fmt ("One %.0f m hose", meters_value (reach)));
        const char* labels[] = {
          "Beyond both taps", "Front tap only", "Rear tap only", "Either tap"
        };
        const char* local[] = {
          "Out of reach", "One tap", "", "Multiple taps"
        };
        int line = 0;
        for (int j = 0; j < 4; ++j) {
          if (!measured && (j == 2 || (j == 3 && taps == 1)))
            continue;
          auto y = 90 + line++ * 10.f;
          book.box (214, y - 4.8f, 6, 6, zones[j]);
          book.text (223, y, measured ? labels[j] : local[j], 3.65f, dark);
          book.text (286,
                     y,
                     fmt ("%.1f sq m",
                          count[j] * scalar_value (samples.step * samples.step /
                                                   (m * m))),
                     3.6f,
                     quiet,
                     true,
                     right);
        }
        book.text (214, 132, "Straight-line limits only. Leave", 3.6f, quiet);
        book.text (214, 138.6f, "slack for bends and obstacles.", 3.6f, quiet);
        section (150, "Distance to the pin");
        for (unsigned i = 0; i < taps; ++i) {
          if (i == w.service.sink)
            continue;
          auto y = 169 + (measured ? 12.f : 10.f) * i;
          book.text (214,
                     y,
                     measured ? (i ? "R    Rear workbench" : "F    Front beds")
                              : name (tap_station (i), w.service),
                     3.8f,
                     i ? green : blue,
                     true);
          book.text (286,
                     y,
                     fmt ("%.1f m", meters_value (from (i, sensor))),
                     4.1f,
                     dark,
                     true,
                     right);
        }
        if (measured) {
          book.text (214, 194, "K    Kitchen wash post", 3.8f, dark, true);
          book.text (214, 202, "The hose clips to F or R.", 3.55f, quiet);
        }
        section (214,
                 measured ? "Walk from the kitchen" : "Walk from the gate");
        auto distance = [&] (float y,
                             std::string_view label,
                             Ink colour,
                             const std::optional<Trip>& trip) {
          book.line ({ 214, y - 1.3f }, { 220, y - 1.3f }, colour, 1.1f);
          book.text (223, y, label, 3.7f, dark, true);
          book.text (286,
                     y,
                     trip ? fmt ("%.1f m", meters_value (trip->distance))
                          : "n/a",
                     3.8f,
                     dark,
                     true,
                     right);
        };
        distance (232, "Marked point", copper, access.to_pin);
        distance (243, name (access.other, w.service), dark, access.to_tap);
        if (access.to_pin) {
          book.text (214, 257, "Three return trips", 3.7f, quiet);
          book.text (286,
                     257,
                     fmt ("%.1f m", meters_value (access.to_pin->distance) * 6),
                     3.8f,
                     dark,
                     true,
                     right);
        }
        const auto& beds = access.reach;
        if (!beds.beds.empty ()) {
          book.text (214,
                     270,
                     fmt ("%zu of %zu beds in hose reach",
                          beds.covered,
                          beds.beds.size ()),
                     3.74f,
                     dark,
                     true);
          auto fitting = beds.fitting_length ();
          book.text (214,
                     277,
                     fitting ? fmt ("Shortest hose for all beds    %.0f m",
                                    meters_value (*fitting))
                     : beds.blocked ? "No route to some beds."
                                    : "A nearer tap would help.",
                     3.55f,
                     quiet);
        } else {
          book.text (214, 270, "Walking routes follow the slope", 3.55f, quiet);
          book.text (214, 276.8f, "and avoid solid obstacles.", 3.55f, quiet);
        }
        section (289, "Ground levels");
        auto level = [&] (float y, const char* label, plan_position_t at) {
          book.text (214, y, label, 3.7f, quiet);
          book.text (286,
                     y,
                     fmt ("%.2f m", meters_value (s.elevation (at))),
                     3.8f,
                     dark,
                     true,
                     right);
        };
        level (308, measured ? "Street gate" : "Gate", gate);
        level (319, "At the pin", sensor);
        if (s.rear)
          level (330, "Rear of plot", *s.rear);
        else
          level (330, "At tap A", plan (w.taps ().front ().spout));
        section (344, "On site");
        if (!measured) {
          book.text (214, 362, "G    Garden gate", 3.65f, dark);
          book.text (214, 373, "The hose hangs at tap A.", 3.65f, dark);
          book.text (214, 385, "Posts assume a live supply.", 3.6f, quiet);
          book.text (214, 392, "Pipe routes are not modelled.", 3.6f, quiet);
          return;
        }
        book.line ({ 214, 361 }, { 226, 361 }, blue, .6f, 1.25f);
        book.text (230, 362, "Inferred pipe run", 3.65f, dark);
        book.box (215, 370, 3.2f, 3.2f, blue);
        book.text (224, 373, "Street supply cover", 3.65f, dark);
        book.text (214, 385, "Check the actual supply line", 3.6f, quiet);
        book.text (214, 392, "before placing posts or digging.", 3.6f, quiet);
      }

      void schedule () {
        const auto& rows = access.rows;
        const SunDay day (s, date);
        constexpr int per_page = 11;
        for (int first = 0; first < std::max (1, int (rows.size ()));
             first += per_page) {
          heading ("Planting schedule");
          book.box (11, 29, 275, 20, ink);
          book.text (17, 41.5f, "Locations and access", 5.25f, white, true);
          book.text (
            280,
            41,
            s.planar ()
              ? "Local east, north and level in metres"
              : "Grid coordinates in metres   /   Heights above sea level",
            3.75f,
            white,
            false,
            right);
          const char* headers[] { "Item",  "Size",      "Easting", "Northing",
                                  "Level", "From gate", "Hose",    "Sun" };
          const float x[] { 24, 117, 153, 183, 209, 239, 263, 284 };
          for (int c = 0; c < 8; ++c)
            book.text (
              x[c], 60, headers[c], 3.72f, quiet, true, c ? right : left);
          const int count = std::min (per_page, int (rows.size ()) - first);
          for (int j = 0; j < count; ++j) {
            const auto& row = rows[first + j];
            const auto& a = row.p;
            const float y = 65 + j * 20.25f;
            if (!(j % 2))
              book.box (11, y, 275, 20.25f, 0xf3f6f2);
            book.circle ({ 17, y + 9.9f }, 3.55f, row.fixed ? quiet : copper);
            book.text (17, y + 11, row.id, 3.25f, white, true, centre, 5.8f);
            book.text (24, y + 8.5f, title_of (a), 4.16f, dark, true, left, 55);
            auto note =
              std::string (a.existing ? "Existing bed" : name (a.kind));
            if (a.kind == Kind::barrel) {
              const auto c = catchment (s, a, {}, layout);
              note = fmt ("%.0f L   /   Tap at %.0f cm",
                          scalar_value (c.capacity / (m * m * m)) * 1000.f,
                          meters_value (a.tap_height ()) * 100.f);
            } else if (a.roofed ()) {
              note = fmt ("Eaves %.2f m  /  Rise %.2f m",
                          meters_value (a.height),
                          meters_value (a.rise));
            } else if (a.mulch.present ()) {
              note = a.label.empty () || a.crop == Crop::soil
                       ? ""
                       : std::string (name (a.crop)) + " / ";
              note +=
                std::string (name (a.mulch.material)) +
                fmt (" %.0f cm / %.1f L",
                     meters_value (a.mulch.thickness) * 100,
                     scalar_value (a.mulch_volume () / (.001f * m * m * m)));
            } else if (a.kind == Kind::bed && !a.label.empty () &&
                       a.crop != Crop::soil)
              note += "   /   " + std::string (name (a.crop));
            else if (a.kind == Kind::bed && a.crop == Crop::soil)
              note += "   /   Bare soil";
            book.text (24, y + 15.1f, note, 3.32f, quiet, false, left, 55);
            auto cell = [&] (int n, std::string value) {
              book.text (x[n],
                         y + 11.4f,
                         value,
                         3.85f,
                         dark,
                         n == 7,
                         right,
                         x[n] - x[n - 1] - 3);
            };
            book.text (
              x[1], y + 8.5f, dimensions (a), 3.78f, dark, false, right, 35);
            book.text (x[1],
                       y + 15.1f,
                       fmt ("H %.2f m   ·   %.0f°",
                            meters_value (a.height + a.rise),
                            a.angle.numerical_value_in (u::deg)),
                       3.25f,
                       quiet,
                       false,
                       right,
                       35);
            auto [east, north] = s.coordinates (a.at);
            cell (2, fmt ("%.2f", east.numerical_value_in (m)));
            cell (3, fmt ("%.2f", north.numerical_value_in (m)));
            cell (4, fmt ("%.2f", meters_value (s.elevation (a.at))));
            cell (5, row.gate ? fmt ("%.1f", meters_value (*row.gate)) : "n/a");
            if (const auto d = nearest_tap (water, a.at)) {
              bool within = row.tap && *row.tap <= water.service.reach ();
              book.text (x[6],
                         y + 8.5f,
                         row.tap ? fmt ("%.1f", meters_value (*row.tap))
                                 : "n/a",
                         3.85f,
                         within ? green : copper,
                         true,
                         right);
              book.text (x[6],
                         y + 15.1f,
                         fmt ("%.1f direct", meters_value (*d)),
                         3.25f,
                         quiet,
                         false,
                         right,
                         21);
            } else
              cell (6, "n/a");
            // Self-shade would count the interior of trunks and boxes.
            auto point = a.kind == Kind::bed || a.walkable ()
                           ? sensor_at (s, world, a.at, visibility, &proposals)
                           : a.top_sensor (s);
            auto settings = visibility;
            if (!row.fixed && a.kind != Kind::bed && !a.walkable ())
              settings.except = first + j;
            cell (7, time_label (day.at (world, point, settings, &proposals)));
          }
          const float y = 65 + 20.25f * count + 11;
          book.line ({ 11, y }, { 286, y }, fog, .38f);
          book.text (11, y + 9, "Using the measurements", 4.7f, ink, true);
          auto instruction = [&] (float dx,
                                  float dy,
                                  const char* tag,
                                  const char* note) {
            book.text (dx, y + dy, tag, 3.88f, dark, true);
            book.text (dx, y + dy + 6.6f, note, 3.4f, quiet, false, left, 132);
          };
          instruction (11,
                       20,
                       "Position and size",
                       "Centre and ground level. Angle clockwise from grid "
                       "east. H is height.");
          instruction (153,
                       20,
                       "Walking from the gate",
                       "One-way route to a reachable edge. A missing route is "
                       "marked n/a.");
          instruction (11,
                       38,
                       "Water access",
                       !water.installed ()
                         ? "No fixed taps modelled on this property."
                         : "Walk from a tap. Green fits with 1 m spare. Direct "
                           "distance below.");
          instruction (
            153,
            38,
            "Hours and minutes of direct sun",
            "15 cm above soil. For taller objects, 15 cm above the top.");
          const auto litre = .001f * m * m * m;
          auto straw = scalar_value (layout.required (Covering::straw) / litre);
          auto leaves =
            scalar_value (layout.required (Covering::leaves) / litre);
          float notes = y + 58;
          if (straw + leaves > 0) {
            book.text (
              11,
              notes,
              fmt (
                "Mulch for all beds    /    Straw %.1f L    /    Leaves %.1f L",
                straw,
                leaves),
              4.15f,
              ink,
              true,
              left,
              137);
            book.text (
              153, notes, "Inside the boards, before settling.", 3.65f, quiet);
            notes += 11;
          }
          cubic_meters_t soil {};
          bool buried = false;
          for (const auto& item : layout.items) {
            const auto need = soil_fill (s, item);
            soil += need.volume;
            buried |= need.shallowest < meters_t {};
          }
          if (soil > cubic_meters_t {}) {
            book.text (11,
                       notes,
                       fmt ("Fill for new beds    /    about %.0f L",
                            scalar_value (soil / litre)),
                       4.15f,
                       ink,
                       true,
                       left,
                       137);
            book.text (153,
                       notes,
                       buried ? "Check high sides before filling."
                              : "Above existing ground, before settling.",
                       3.65f,
                       quiet);
            notes += 11;
          }
          book.text (11, notes, "Field notes", 4.45f, dark, true);
          for (float line = notes + 12; line < 395; line += 10.5f)
            book.line ({ 11, line }, { 286, line }, fog, .22f);
        }
      }

      void level_page (const Transect& line) {
        const auto cut = garden::section (s, line.from, line.to);
        const auto marker = line.marker ();
        const auto f = line.station.numerical_value_in (one);
        const auto height = [&] (auto at) {
          return meters_value (s.elevation (at));
        };
        heading ("Ground profile");
        frame ();
        grid (false);
        for (const auto& c : contours (s))
          book.line (plot.at (c.a),
                     plot.at (c.b),
                     c.major ? 0x557c79 : 0xb7cabf,
                     c.major ? .33f : .22f);
        fabric (true);
        symbols (true);

        book.clip (plot.left, plot.top, plot.width, plot.height);
        auto a = plot.at (line.from), b = plot.at (line.to);
        book.line (a, b, white, 1.65f);
        book.line (a, b, ink, .72f);
        for (int j = 1; j < 4; ++j) {
          auto v = plot.at (line.from + (line.to - line.from) * (j * .25f));
          book.circle (v, 1.38f, white, ink, .47f);
        }
        Pins pins { book, { plot.at (marker) }, {} };
        pins.mark (a, "A", copper, true);
        pins.mark (b, "B", blue, true);
        book.circle (plot.at (marker), 2.2f, ink, white, .7f);
        book.circle (plot.at (marker), 1.04f, 0xf2bc59);
        book.unclip ();
        scale_bar ();
        auto metric = [&] (float y, std::string_view name, std::string text) {
          book.text (214, y, name, 3.8f, quiet);
          book.text (286, y, text, 4.14f, ink, true, right, 39);
        };
        section (72, "From A to B");
        metric (89, "Horizontal", fmt ("%.2f m", meters_value (cut.run)));
        metric (97, "Over ground", fmt ("%.2f m", meters_value (cut.surface)));
        metric (105,
                cut.rise < meters_t {} ? "Fall" : "Rise",
                fmt ("%.2f m", std::abs (meters_value (cut.rise))));
        metric (113,
                "Mean grade",
                fmt ("%+.1f%%", 100.f * cut.slope.numerical_value_in (one)));

        section (124, "Ground height   /   " + s.source.level_unit ());
        auto low = meters_value (cut.low), high = meters_value (cut.high);
        book.box (214, 139, 72, 41, faint);
        auto y = [&] (float h) {
          return 159.5f -
                 (h - (high + low) * .5f) * 34 / std::max (.25f, high - low);
        };
        for (int j = 1; j < 4; ++j)
          book.line (
            { 214 + 18.f * j, 139 }, { 214 + 18.f * j, 180 }, fog, .25f);
        std::vector<Point> graph;
        for (auto v : cut.points)
          graph.push_back ({ 214 + 72 * scalar_value (v.offset / cut.run),
                             y (meters_value (v.elevation)) });
        book.path (graph, green, .72f);
        book.circle (graph.front (), 1.14f, copper, white, .28f);
        book.circle (graph.back (), 1.14f, blue, white, .28f);
        book.line (
          { 214 + 72 * f, 139 }, { 214 + 72 * f, 180 }, ink, .27f, .65f);
        book.circle (
          { 214 + 72 * f, y (height (marker)) }, 1.6f, ink, white, .37f);
        book.text (
          214, 186, fmt ("A    %.2f", height (line.from)), 3.9f, copper, true);
        book.text (286,
                   186,
                   fmt ("B    %.2f", height (line.to)),
                   3.9f,
                   blue,
                   true,
                   right);
        book.text (
          214, 194, "Vertical scale expanded to show relief.", 3.57f, quiet);
        metric (205, "Low to high", fmt ("%.2f to %.2f m", low, high));
        section (215, "Stations along the line");
        book.text (214, 231, "From A", 3.7f, quiet, true);
        book.text (286, 231, "Elevation", 3.7f, quiet, true, right);
        for (int i = 0; i <= 4; ++i) {
          float u = i * .25f, v = 240.f + 8.3f * i;
          auto at = line.from + (line.to - line.from) * u;
          book.text (
            214, v, fmt ("%.2f m", meters_value (cut.run) * u), 3.94f, dark);
          book.text (
            286, v, fmt ("%.2f m", height (at)), 3.94f, dark, true, right);
          book.line ({ 214, v + 2.55f }, { 286, v + 2.55f }, fog, .19f);
        }
        book.box (214, 280, 72, 18.3f, ink);
        book.text (217, 286, "MARKER", 3.4f, white, true);
        book.text (217,
                   294,
                   fmt ("%.2f m", meters_value (cut.run) * f),
                   4.4f,
                   white,
                   true);
        book.text (
          283, 294, fmt ("%.2f m", height (marker)), 4.4f, white, true, right);
        section (308,
                 s.planar () ? "Find the line   /   local m"
                             : "Find the line   /   " + s.source.horizontal);
        auto location = [&] (std::string prefix, plan_position_t q, float v) {
          auto [east, north] = s.coordinates (q);
          book.text (214, v, prefix, 3.7f, ink, true);
          book.text (286,
                     v,
                     fmt ("E %.2f    N %.2f",
                          east.numerical_value_in (m),
                          north.numerical_value_in (m)),
                     3.74f,
                     dark,
                     false,
                     right,
                     61);
        };
        location ("A", line.from, 324);
        location ("Mark", marker, 332);
        location ("B", line.to, 340);
        section (351, "Reading the plan");
        book.text (214, 367, "Fine contours every 25 cm.", 3.68f, dark);
        book.text (214, 374, "Dark lines every 50 cm.", 3.68f, dark);
        book.text (214, 384, "The section follows bare ground.", 3.68f, quiet);
        book.text (
          214, 391, "Check small changes in level on site.", 3.68f, quiet);
      }

      void compose (std::optional<Transect> ruler,
                    std::span<const YardPart> parts) {
        plot.project (book, s, parts);
        site_page ();
        sun_page ();
        schedule ();
        if (ruler)
          level_page (*ruler);
      }
    };
  }

  PrintFiles print_design (const Survey& site,
                           const Shade& world,
                           const Plan& plan,
                           Date date,
                           Visibility visible,
                           const std::string& title,
                           const fs::path& directory,
                           const fs::path& fonts,
                           std::optional<plan_position_t> pin,
                           std::optional<Transect> ruler,
                           std::span<const YardPart> parts) {
    if (title.empty () || title.find_first_of ("/\\\n\r") != std::string::npos)
      throw std::invalid_argument ("Invalid layout name for printing");
    pdf::Book book (fonts);
    if (ruler) {
      if (length (ruler->to - ruler->from) < .01f * u::m)
        throw std::invalid_argument ("Choose two distinct points");
      pin = ruler->marker ();
    }
    Drawing drawing (site, world, plan, title, date, visible, book, pin);
    drawing.compose (ruler, parts);
    fs::create_directories (directory);
    const auto stem = title + " - " + iso (date);
    PrintFiles files;
    for (int n = 1;; ++n) {
      auto prefix = n == 1 ? stem : stem + " (" + std::to_string (n) + ")";
      files = { directory / (prefix + " - A3.pdf"),
                directory / (prefix + " - A4.pdf") };
      if (!fs::exists (files.a3) && !fs::exists (files.a4))
        break;
    }
    book.save (files.a3, false);
    book.save (files.a4, true);
    return files;
  }
}
