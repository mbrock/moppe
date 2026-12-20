#pragma once

#include <moppe/carpentry/brygga.hh>

#include <array>

namespace moppe::carpentry {
  // A passage from the footpath to the pier, with enough space beside
  // it to cut and plane stock. Stations and heights as in the brygga.
  struct WorkBay {
    static constexpr meters_t module = 2.5f * u::m;
    static constexpr meters_t span = 2 * module;
    static constexpr meters_t front = -3.f * u::m;
    static constexpr meters_t bench_z = front - module / 2;
    static constexpr meters_t ledge = .145f * u::m;
    static constexpr meters_t overhang = .46f * u::m;
    static constexpr meters_t apron = .70f * u::m;
    static constexpr meters_t seat_height = .484f * u::m;
    struct Bent {
      meters_t station {};
      std::array<meters_t, 2> ground {}; // -x, +x
    };
    struct Bench {
      meters_t x {};
      meters_t top {};
      // Four feet, around the bench starting nearest the landing at
      // the -x edge, then across to the +x edge and back inland.
      std::array<meters_t, 4> feet {};
      static constexpr meters_t half_width = .38f * u::m;
      static constexpr meters_t half_length = 1.14f * u::m;
      static constexpr meters_t rail_x = half_width - .084f * u::m;
      static constexpr meters_t rail_z = half_length - .16f * u::m;

      meters_t offset (int i) const {
        return x + (i == 0 || i == 3 ? -rail_x : rail_x);
      }
      meters_t station (int i) const {
        return bench_z + (i < 2 ? rail_z : -rail_z);
      }
    };
    std::vector<Bent> bents;
    Bench bench;
    meters_t tie {};
    // The guest sits between two of the posts, facing the work.
    // The bearing height comes from where their boots touch ground.
    std::optional<displacement_t> guest;
    int side () const {
      return bench.x > meters_t {} ? 1 : -1;
    }
    displacement_t pendant () const {
      return displacement (bench.x, bench.top + 1.26f * u::m, bench_z);
    }
    meters_t back () const {
      return bents.back ().station;
    }
  };

  // Prefer one more bay on a long dry shelf. The approach is the
  // signed offset of the approaching path from the pier centreline.
  std::optional<WorkBay> fit_work_bay (const Soundings& survey,
                                       meters_t approach);
}
