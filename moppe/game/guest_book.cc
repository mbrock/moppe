#include <moppe/game/guest_book.hh>

#include <moppe/environment.hh>
#include <moppe/game/hospitality.hh>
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

    Page page (const GuestBook& book, const Provisions& p) {
      std::ostringstream s;
      s.imbue (std::locale::classic ());
      s << "MOPPE SUPPER 1\n"
        << book.profile << ' ' << book.seed << ' ' << book.resolution << ' '
        << cm (x_of (book.period)) << ' ' << cm (z_of (book.period)) << '\n';
      for (const auto& frame : { p.fire, p.table }) {
        const auto q = terrain::wrap (plan (frame.at), book.period);
        s << cm (x_of (q)) << ' ' << cm (z_of (q)) << ' '
          << cm (y_of (frame.at)) << '\n';
      }
      const auto text = s.str ();
      std::uint64_t id = 14695981039346656037ull;
      for (unsigned char c : text)
        id = (id ^ c) * 1099511628211ull;
      return { book.directory / ("fire-" + std::to_string (book.seed) + "-" +
                                 std::to_string (id) + ".supper"),
               text };
    }

    std::string note (plan_displacement_t bend) {
      return "road " + std::to_string (cm (x_of (bend))) + ' ' +
             std::to_string (cm (z_of (bend))) + '\n';
    }

    std::optional<Recollection> read (const Page& page, const Provisions& p) {
      std::error_code ec;
      if (!fs::is_regular_file (page.path, ec))
        return {};
      const auto n = fs::file_size (page.path, ec);
      if (ec || n <= page.header.size () || n > page.header.size () + 64)
        return {};
      std::ifstream in (page.path, std::ios::binary);
      auto bytes = std::string (n, 0);
      if (!in.read (bytes.data (), bytes.size ()) ||
          in.peek () != std::char_traits<char>::eof () ||
          !bytes.starts_with (page.header))
        return {};
      const auto body = bytes.substr (page.header.size ());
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
}
