#include <moppe/carpentry/work_bay.hh>

#include <algorithm>
#include <cmath>

namespace moppe::carpentry {
  namespace workshop {
    constexpr auto m = u::m;
    using Bench = WorkBay::Bench;

    struct Level {
      meters_t low = 100.f * m;
      meters_t high = -low;
      bool read (Sounding s) {
        for (auto h : { s.surface, s.floor }) {
          if (!std::isfinite (meters_value (h)) || h < .065f * m)
            return false;
          low = std::min (low, h);
          high = std::max (high, h);
        }
        return true;
      }
    };

    // The top must be low enough to plane the full length, high
    // enough to work standing. Test where the carpenter's feet go.
    std::optional<Bench> table (const Soundings& survey, int side) {
      Bench bench { .x = side * 1.855f * m };
      const auto stand = bench.x - side * .72f * m;
      Level floor;
      for (int i = -2; i <= 2; ++i)
        if (!floor.read (survey (WorkBay::bench_z + i * .5f * m, stand)))
          return std::nullopt;
      if (floor.high - floor.low > .18f * m)
        return std::nullopt;
      bench.top = (floor.low + floor.high) / 2 + .865f * m;
      for (int i = 0; i < 4; ++i) {
        const auto h = survey (bench.station (i), bench.offset (i));
        if (!floor.read (h) || bench.top - h.surface < .52f * m ||
            bench.top - h.surface > 1.2f * m)
          return std::nullopt;
        bench.feet[i] = h.surface;
      }
      return bench;
    }
  }

  std::optional<WorkBay> fit_work_bay (const Soundings& survey,
                                       meters_t approach) {
    using namespace workshop;
    if (!survey)
      return std::nullopt;
    WorkBay bay;
    Level floor;
    constexpr auto half = WorkBay::span / 2;
    // A break in the bank can shorten the building. A hole between
    // posts in the carrying aisle matters as much as a wet sill.
    for (int i = 0; i <= 3; ++i) {
      const auto z = WorkBay::front - i * WorkBay::module;
      auto trial = floor;
      bool dry = true;
      for (int j = 0; j < (i ? 5 : 1); ++j)
        for (int k = -5; k <= 5; ++k)
          dry &= trial.read (survey (z + j * .5f * m, k * .5f * m));
      if (!dry || trial.high - trial.low > .76f * m)
        break;
      bay.bents.push_back (
        { z, { survey (z, -half).surface, survey (z, half).surface } });
      floor = trial;
    }
    if (bay.bents.size () < 3)
      return std::nullopt;
    // Keep the arriving side open, unless only one edge can take
    // the bench. Feet are cut to the soil, never the other way round.
    const int side = approach > meters_t {} ? -1 : 1;
    auto bench = table (survey, side);
    if (!bench)
      bench = table (survey, -side);
    if (!bench)
      return std::nullopt;
    bay.bench = *bench;
    const auto seat = -bay.side () * 2.19f * m;
    const auto boots = seat + bay.side () * .54f * m;
    const auto level = survey (WorkBay::bench_z, boots).floor;
    Level step;
    bool dry = true;
    for (int i = -1; i <= 1; ++i) {
      const auto z = WorkBay::bench_z + .64f * m * i;
      dry &= step.read (survey (z, seat));
      dry &= step.read (survey (z, boots));
    }
    if (dry && level >= step.high - .135f * m && level <= step.low + .135f * m)
      bay.guest = displacement (seat, level, WorkBay::bench_z);
    bay.tie = floor.high + 2.85f * m;
    return bay;
  }
}
