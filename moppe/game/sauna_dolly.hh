#ifndef MOPPE_GAME_SAUNA_DOLLY_HH
#define MOPPE_GAME_SAUNA_DOLLY_HH

#include <moppe/game/sauna_room.hh>

#include <algorithm>
#include <cmath>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace moppe::game {
  // A pair of marks in cabin space. Different takes can follow the same
  // performance with a different lens, in any world or aspect ratio.
  struct SaunaDolly {
    struct Mark {
      seconds_t time;
      SaunaLens camera;
    };
    Mark from, to;

    SaunaLens at (seconds_t visit) const {
      const auto t = std::clamp (
        scalar_value ((visit - from.time) / (to.time - from.time)), 0.f, 1.f);
      const auto& a = from.camera;
      const auto& b = to.camera;
      return { a.eye + (b.eye - a.eye) * t,
               a.focus + (b.focus - a.focus) * t,
               a.lens + (b.lens - a.lens) * t };
    }

    static std::optional<SaunaDolly> parse (const char* track) {
      if (!track)
        return {};
      std::string text (track);
      std::replace (text.begin (), text.end (), ',', ' ');
      std::istringstream input (text);
      SaunaDolly move;
      for (auto* mark : { &move.from, &move.to }) {
        auto read = [&] (auto unit) {
          auto value = 0.f;
          input >> value;
          return value * unit;
        };
        auto point = [&] {
          const meters_t x = read (u::m);
          const meters_t y = read (u::m);
          const meters_t z = read (u::m);
          return displacement (x, y, z);
        };
        *mark = { read (u::s), { point (), point (), read (u::deg) } };
        const auto& camera = mark->camera;
        if (!input ||
            !(mark->time >= seconds_t {} && mark->time <= 3600.f * u::s &&
              camera.lens > 1.f * u::deg && camera.lens < 160.f * u::deg &&
              camera.eye.magnitude () <= 500.f * u::m &&
              camera.focus.magnitude () <= 500.f * u::m))
          return {};
      }
      if (!(input >> std::ws).eof () || move.from.time >= move.to.time)
        return {};

      // Keep look_at well-defined even between marks. The horizontal
      // eye-to-subject vector sweeps a segment. Check its nearest point.
      const auto aim = [] (const Mark& m) {
        const auto d = m.camera.focus - m.camera.eye;
        return displacement (x_of (d), meters_t {}, z_of (d));
      };
      const auto a = aim (move.from);
      const auto step = aim (move.to) - a;
      const auto span = step.magnitude ();
      const auto t = span > .001f * u::m
                       ? std::clamp (-scalar_value ((x_of (a) * x_of (step) +
                                                     z_of (a) * z_of (step)) /
                                                    (span * span)),
                                     0.f,
                                     1.f)
                       : 0.f;
      if ((a + step * t).magnitude () < .02f * u::m)
        return {};
      return move;
    }
  };

  // Half-open intervals on the live visitor's clock. Between them the
  // audience sees the player's own camera, including the cursor and dial.
  struct SaunaInserts {
    std::vector<SaunaDolly> shots;

    explicit SaunaInserts (const char* track) {
      if (!track)
        return;
      std::istringstream input (track);
      std::string pair;
      while (std::getline (input, pair, ';')) {
        auto shot = SaunaDolly::parse (pair.c_str ());
        if (!shot ||
            (!shots.empty () && shot->from.time < shots.back ().to.time))
          throw std::runtime_error (
            "Expected successive dolly shots in MOPPE_SAUNA_INSERTS");
        shots.push_back (*shot);
      }
    }

    // Zero is the player's view. Changing cameras resets temporal history.
    size_t camera (seconds_t visit) const {
      for (size_t i = 0; i < shots.size (); ++i) {
        if (visit < shots[i].from.time)
          break;
        if (visit < shots[i].to.time)
          return i + 1;
      }
      return 0;
    }
  };
}

#endif
