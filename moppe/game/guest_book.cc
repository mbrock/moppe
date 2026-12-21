#include <moppe/game/guest_book.hh>

#include <moppe/environment.hh>
#include <moppe/game/hospitality.hh>
#include <moppe/game/neighbours.hh>
#include <moppe/platform/platform.hh>
#include <moppe/terrain/torus.hh>

#include <chrono>
#include <cmath>
#include <fstream>
#include <locale>
#include <sstream>
#include <string_view>

namespace moppe::game::market {
  namespace keepsakes {
    namespace fs = std::filesystem;
    fs::path directory () {
      if (const auto* name = environment ("MOPPE_GUESTBOOK"))
        return std::string_view (name) == "0" ? fs::path {} : fs::path (name);
      // A film may show the whole visit without changing the player's
      // world. Start-only is an ordinary game after choosing a doorway.
      if (environment ("MOPPE_DEMO") ||
          (environment ("MOPPE_WALK") &&
           !environment ("MOPPE_WALK_START_ONLY")))
        return {};
      return platform::cache_path ("hearths");
    }

    auto cm (meters_t d) {
      return std::llround (100. * meters_value (d));
    }

    struct Page {
      fs::path path;
      std::string header;
    };

    Page tied (const GuestBook& book,
               const char* type,
               const char* stem,
               const char* extension,
               SiteFrame first,
               SiteFrame last) {
      std::ostringstream s;
      s.imbue (std::locale::classic ());
      s << "MOPPE " << type << " 1\n"
        << book.profile << ' ' << book.seed << ' ' << book.resolution << ' '
        << cm (x_of (book.period)) << ' ' << cm (z_of (book.period)) << '\n';
      for (const auto& frame : { first, last }) {
        const auto q = terrain::wrap (plan (frame.at), book.period);
        s << cm (x_of (q)) << ' ' << cm (z_of (q)) << ' '
          << cm (y_of (frame.at)) << '\n';
      }
      const auto text = s.str ();
      std::uint64_t id = 14695981039346656037ull;
      for (unsigned char c : text)
        id = (id ^ c) * 1099511628211ull;
      return { book.directory /
                 (std::string (stem) + "-" + std::to_string (book.seed) + "-" +
                  std::to_string (id) + extension),
               text };
    }

    Page page (const GuestBook& book, const Provisions& p) {
      return tied (book, "SUPPER", "fire", ".supper", p.fire, p.table);
    }

    std::string note (plan_displacement_t bend) {
      return "road " + std::to_string (cm (x_of (bend))) + ' ' +
             std::to_string (cm (z_of (bend))) + '\n';
    }

    std::optional<std::string> contents (const Page& page, std::size_t limit) {
      std::error_code ec;
      if (!fs::is_regular_file (page.path, ec))
        return {};
      const auto n = fs::file_size (page.path, ec);
      if (ec || n <= page.header.size () || n > page.header.size () + limit)
        return {};
      std::ifstream in (page.path, std::ios::binary);
      auto bytes = std::string (n, 0);
      if (!in.read (bytes.data (), bytes.size ()) ||
          in.peek () != std::char_traits<char>::eof () ||
          !bytes.starts_with (page.header))
        return {};
      return bytes.substr (page.header.size ());
    }

    std::optional<Recollection> read (const Page& page, const Provisions& p) {
      const auto data = contents (page, 64);
      if (!data)
        return {};
      const auto& body = *data;
      if (body == "fireside\n")
        return Recollection {};
      if (!body.starts_with ("road "))
        return {};
      std::istringstream coords (body.substr (5));
      coords.imbue (std::locale::classic ());
      int x, z;
      if (!(coords >> x >> z))
        return {};
      const auto offset =
        plan (displacement ((.01f * x) * u::m, {}, (.01f * z) * u::m));
      if (length (offset) > p.walk.distance + 6.f * u::m ||
          note (offset) != body)
        return {};
      return Recollection { plan (p.fire.at) + offset };
    }

    bool write (const Page& page, const std::string& body) {
      std::error_code ec;
      fs::create_directories (page.path.parent_path (), ec);
      if (ec)
        return false;
      auto tmp = page.path;
      const auto tick = std::chrono::steady_clock::now ().time_since_epoch ();
      tmp += ".writing-" + std::to_string (tick.count ());
      std::ofstream out (tmp, std::ios::binary);
      if (!out)
        return false;
      out << page.header << body;
      out.close ();
      if (out) {
        fs::rename (tmp, page.path, ec);
        if (!ec)
          return true;
      }
      fs::remove (tmp, ec);
      return false;
    }
  }

  GuestBook GuestBook::open (const terrain::WorldRecipe& world,
                             int resolution,
                             plan_extent_t period) {
    return { static_cast<std::uint32_t> (world.seed ().value),
             resolution,
             period,
             std::string (terrain::profile_id (world.generation_profile ())),
             keepsakes::directory () };
  }

  std::optional<Recollection> GuestBook::recall (const Provisions& p) const {
    if (directory.empty ())
      return {};
    return keepsakes::read (keepsakes::page (*this, p), p);
  }

  bool GuestBook::record (const Provisions& p, const Welcome& w) const {
    using namespace keepsakes;
    if (directory.empty () || !w.shared || w.delivery != p.delivery)
      return false;
    const auto here = page (*this, p);
    const auto old = read (here, p);
    // Keep the first meeting point. A delivery to the shelf itself
    // must not move that shelf farther along the path each visit.
    const bool roadside = w.meeting && !w.put_down;
    if (old && (old->bend || !roadside))
      return true;
    std::error_code ec;
    if (!old && fs::exists (here.path, ec))
      return false;
    if (!roadside)
      return write (here, "fireside\n");
    const auto d =
      terrain::torus_offset (plan (p.fire.at), plan (w.meeting->at), period);
    if (length (d) > p.walk.distance + 6.f * u::m)
      return false;
    return write (here, note (d));
  }

  namespace keepsakes {
    // All points are stored in the continuous image of the gate.
    std::string tracks (const Traces& item, plan_position_t anchor) {
      std::ostringstream s;
      s.imbue (std::locale::classic ());
      const auto put = [&] (plan_position_t p) {
        const auto d = p - anchor;
        s << ' ' << cm (x_of (d)) << ' ' << cm (z_of (d));
      };
      for (const auto* walk : { &item.worn, &item.once }) {
        s << walk->line.size ();
        for (auto v : walk->line)
          put (v);
        s << ' ' << int (bool (walk->pause));
        if (walk->pause)
          put (*walk->pause);
        s << '\n';
      }
      return s.str ();
    }

    std::optional<Traces> traces (const Page& page, const Neighbours& n) {
      const auto bytes = contents (page, 2048);
      if (!bytes)
        return {};
      const auto gate = n.walk.points.front ();
      std::istringstream s (*bytes);
      s.imbue (std::locale::classic ());
      Traces item;
      for (auto* walk : { &item.worn, &item.once }) {
        int count, pause;
        if (!(s >> count) || (count != 0 && count != Crossing::intervals + 1))
          return {};
        const auto read = [&] () -> std::optional<plan_position_t> {
          int x, z;
          if (!(s >> x >> z) || x < -44000 || x > 44000 || z < -44000 ||
              z > 44000)
            return {};
          return gate +
                 plan (displacement (.01f * x * u::m, {}, .01f * z * u::m));
        };
        meters_t total {};
        for (int i = 0; i < count; ++i) {
          const auto p = read ();
          if (!p)
            return {};
          const auto step = length (*p - (i ? walk->line.back () : gate));
          if (step > (i ? 13.62f : .03f) * u::m)
            return {};
          total += step;
          walk->line.push_back (*p);
        }
        if (count &&
            (total > 436.f * u::m ||
             length (walk->line.back () - n.walk.points.back ()) > .04f * u::m))
          return {};
        if (!(s >> pause) || (pause != 0 && (pause != 1 || !count)))
          return {};
        if (pause) {
          walk->pause = read ();
          if (!walk->pause)
            return {};
        }
      }
      if (tracks (item, gate) != *bytes)
        return {};
      return item;
    }

    Page lane (const GuestBook& book, const Neighbours& n) {
      return tied (book, "LANE", "walk", ".lane", n.gate, n.door);
    }
  }

  namespace keepsakes {
    Page rain_page (const GuestBook& book, const Neighbours& n) {
      return tied (book, "SHOWER", "seat", ".rain", n.gate, n.door);
    }

    std::string where (const GuestBook& book, const Neighbours& n) {
      const auto q = terrain::wrap (plan (n.bench->at), book.period);
      return "seat " + std::to_string (cm (x_of (q))) + ' ' +
             std::to_string (cm (z_of (q))) + '\n';
    }
  }

  bool GuestBook::wet_seat (const Neighbours& n) const {
    using namespace keepsakes;
    return !directory.empty () && n.worn && n.bench &&
           contents (rain_page (*this, n), 64) == where (*this, n);
  }

  bool GuestBook::record_rain (const Neighbours& n) const {
    using namespace keepsakes;
    if (directory.empty () || !n.worn || !n.bench || n.roof || wet_seat (n))
      return false;
    return write (rain_page (*this, n), where (*this, n));
  }

  Traces GuestBook::traces (const Neighbours& n) const {
    if (directory.empty () || n.walk.points.size () < 2)
      return {};
    return keepsakes::traces (keepsakes::lane (*this, n), n)
      .value_or (Traces {});
  }

  Traces::Change GuestBook::pass (const Neighbours& n, Crossing walk) const {
    using namespace keepsakes;
    using enum Traces::Change;
    if (directory.empty () || n.walk.points.size () < 2)
      return none;
    const auto target = lane (*this, n);
    auto old = keepsakes::traces (target, n);
    std::error_code ec;
    if (!old && fs::exists (target.path, ec))
      return none;
    Traces item = old ? std::move (*old) : Traces {};
    const auto change = item.add (std::move (walk));
    if (change == none)
      return none;
    return write (target, tracks (item, n.walk.points.front ())) ? change
                                                                 : none;
  }
}
