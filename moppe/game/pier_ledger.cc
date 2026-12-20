#include <moppe/game/pier_ledger.hh>

#include <moppe/carpentry/brygga.hh>
#include <moppe/game/places.hh>
#include <moppe/game/shore_repair.hh>
#include <moppe/shared/walker_pose.hh>
#include <moppe/terrain/torus.hh>

#include <chrono>
#include <cmath>
#include <fstream>
#include <locale>
#include <sstream>

namespace moppe::game {
  namespace ledger {
    namespace fs = std::filesystem;
    struct Entry {
      fs::path file;
      std::string text;

      bool matches () const {
        std::error_code ec;
        if (!fs::is_regular_file (file, ec) ||
            fs::file_size (file, ec) != text.size ())
          return false;
        std::ifstream in (file, std::ios::binary);
        auto data = std::string (text.size (), 0);
        return in.read (data.data (), data.size ()) && data == text &&
               in.peek () == std::char_traits<char>::eof ();
      }
    };

    // The survey has centimetre precision. Retain the full site key in
    // the file so a copied, stale or partial record can never fit a pier.
    Entry entry (const PierLedger& job, const fs::path& directory) {
      const auto& j = job.pier;
      const auto& fit = *j.fitted;
      const auto p = terrain::wrap (plan (j.root), job.period);
      const auto tip = p + plan (along (j.out, fit.length));
      const auto cm = [] (meters_t d) {
        return std::llround (100. * meters_value (d));
      };
      std::ostringstream stream;
      stream.imbue (std::locale::classic ());
      stream << "MOPPE PLANK 1\n"
             << "world " << job.seed << ' ' << job.resolution << ' '
             << cm (x_of (job.period)) << ' ' << cm (z_of (job.period))
             << "\npier " << cm (x_of (p)) << ' ' << cm (y_of (j.root)) << ' '
             << cm (z_of (p)) << ' ' << cm (x_of (tip)) << ' '
             << cm (z_of (tip)) << ' ' << cm (fit.length) << ' '
             << cm (fit.half_width) << ' ' << fit.boards
             << "\nlast board fastened\n";
      const auto text = stream.str ();
      std::uint64_t id = 14695981039346656037ull;
      for (unsigned char c : text)
        id = (id ^ c) * 1099511628211ull;
      return { directory / ("pier-" + std::to_string (job.seed) + "-" +
                            std::to_string (id) + ".tread"),
               text };
    }
  }

  bool PierLedger::recall (const std::filesystem::path& directory,
                           ShoreRepair& state) const {
    using Place = ShoreRepair::Place;
    if (directory.empty () || !pier.fitted || !pier.fitted->missing_end () ||
        (state.place != Place::absent && state.place != Place::bench) ||
        !ledger::entry (*this, directory).matches ())
      return false;
    state = { .place = Place::fastened,
              .from = Place::fastened,
              .station = pier.fitted->length - pier.fitted->pitch () / 2,
              .age = WalkerPose::pick_time };
    return true;
  }

  bool PierLedger::record (const std::filesystem::path& directory,
                           const ShoreRepair& state) const {
    namespace fs = std::filesystem;
    const auto rest = state.resting ();
    if (directory.empty () || !pier.fitted || !pier.fitted->missing_end () ||
        !rest || !rest->fastened ||
        rest->station != pier.fitted->length - pier.fitted->pitch () / 2)
      return false;
    const auto entry = ledger::entry (*this, directory);
    std::error_code ec;
    if (fs::exists (entry.file, ec))
      return entry.matches ();
    fs::create_directories (directory, ec);
    if (ec)
      return false;
    // Publish only the closed file. Two visits can finish the same job.
    const auto token = std::chrono::steady_clock::now ().time_since_epoch ();
    auto tmp = entry.file;
    tmp += ".writing-" + std::to_string (token.count ());
    std::ofstream out (tmp, std::ios::binary);
    if (!out)
      return false;
    out << entry.text;
    out.close ();
    if (out) {
      fs::rename (tmp, entry.file, ec);
      if (!ec)
        return true;
    }
    fs::remove (tmp, ec);
    return entry.matches ();
  }
}
