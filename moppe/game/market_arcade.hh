#pragma once

#include <moppe/shared/site_frame.hh>

#include <array>
#include <optional>
#include <string_view>
#include <vector>

namespace moppe::game::market {
  // Two streams of foot traffic can agree about a stretch of lane
  // even where neither follows the other exactly. Each section is
  // shared by the bays on both sides. +Z leads away from the table.
  struct Arcade {
    enum class Way { garden, fish, hearth, van, public_path };
    Way first {}, second {};
    struct Bent {
      SiteFrame frame; // centre at the height of the path
      meters_t half_span {};
      std::array<meters_t, 2> feet {}; // heights relative to frame
      meters_t spring {}; // underside of the laminated arch at the post
      position_t foot (int i) const {
        return frame.world (
          displacement (i ? half_span : -half_span, feet[i], {}));
      }
    };
    std::vector<Bent> bents;
    meters_t length {};
    static constexpr meters_t crown = .695f * u::m;
    static constexpr meters_t eaves = .35f * u::m;

    bool covered (position_t, plan_extent_t) const;

    // In a covered passage the original footpath keeps its painted
    // trail mark. Return the nearest column on which to paint it.
    std::optional<SiteFrame> waypost (position_t, plan_extent_t) const;
    static constexpr meters_t drop = .383f * u::m;
    // Leave the two mouths open. At an odd bay count light the
    // last short stretch too, enough to see the next pool of light.
    bool lit (std::size_t i) const {
      return i % 2 == 1 && i + 1 < bents.size ();
    }
    position_t pendant (std::size_t i) const {
      const auto& b = bents[i];
      return b.frame.world (displacement ({}, b.spring + crown - drop, {}));
    }
    static std::string_view name (Way);
  };
}
