#pragma once

#include <moppe/shared/site_frame.hh>

#include <array>
#include <optional>
#include <span>

#include <nxt/function-ref.hpp>

namespace moppe::render {
  class DrawList;
  class Texture;
}

namespace moppe::game {
  using WaterGround = nxt::function_ref<meters_t (plan_position_t)>;
  struct KalnaSite;
  struct WaterTap {
    SiteFrame base;    // +Z points towards the operator.
    position_t spout;  // Coupling centre, open end points down.
    position_t handle; // Lever pivot, spindle points up.
  };

  struct WaterService {
    static constexpr meters_t shortest = 5.f * u::m;
    static constexpr meters_t longest = 50.f * u::m;
    static constexpr bool valid_length (meters_t hose) {
      return hose >= shortest && hose <= longest;
    }
    meters_t hose_length = 25.f * u::m;
    bool street_main = false;
    std::optional<unsigned> sink;
    // Leave room for the drop to the ground and the nozzle in hand.
    static constexpr meters_t allowance = .98f * u::m;
    meters_t reach () const {
      return hose_length - allowance;
    }
  };

  // The measured site has two couplings and a third tap over a wash tub.
  inline constexpr WaterService yard_service { .street_main = true, .sink = 2 };

  // A bounded bank keeps each live hose and its four control IDs inline.
  // Uninstalled, no fitting is visible or actionable.
  struct Waterworks {
    static constexpr unsigned max_taps = 4;
    static constexpr meters_t lid_radius = .224f * u::m;
    static constexpr meters_t lid_height = .035f * u::m;
    static constexpr meters_t basin_width = .565f * u::m;
    static constexpr meters_t basin_depth = .365f * u::m;
    static constexpr meters_t basin_height = .286f * u::m;

    WaterService service;
    SiteFrame well;   // Ground directly below the closed cover.
    SiteFrame rack;   // Centre of the hose coil on the hook.
    SiteFrame table;  // Optional workbench supporting the caged tank.
    SiteFrame basin;  // Centre of the open rim, long dimension across X.
    position_t valve; // Centre of the underground lever.

    Waterworks () = default;
    Waterworks (unsigned count, WaterService config);
    bool installed () const {
      return m_size != 0;
    }
    auto taps () {
      return std::span (m_taps).first (m_size);
    }
    auto taps () const {
      return std::span (m_taps).first (m_size);
    }

  private:
    std::array<WaterTap, max_taps> m_taps {};
    unsigned m_size = 0;
  };

  // Freestanding posts on a permanent supply, with a shared hose
  // stored on the first post. The same anchors drive mesh and simulation.
  struct HosePost {
    static constexpr meters_t width = 1.f * u::m;
    static constexpr meters_t depth = .5f * u::m;
    static constexpr meters_t height = 1.1f * u::m;
    SiteFrame rack;
    WaterTap tap;
    explicit HosePost (SiteFrame base);
  };
  Waterworks hose_posts (std::span<const SiteFrame> posts, meters_t length);
  void draw_hose_post (render::DrawList&, const render::Texture* materials);

  Waterworks waterworks (const KalnaSite&, WaterGround);
  // The main and two takeoffs. Use the same centre lines in plan view.
  using SupplyLines = std::array<std::vector<position_t>, 3>;
  SupplyLines supply_lines (const KalnaSite&, WaterGround);
  // Plumbing remains attached and usable when a survey supplies the
  // surrounding carpentry and the separate rainwater tank.
  struct WaterFurniture {
    bool workbench = true;
  };

  // Baked once relative to plot.at, in world axes. The moving
  // lid, levers, water, hose and nozzle belong to the irrigation pass.
  void draw_waterworks (render::DrawList&,
                        const KalnaSite&,
                        WaterGround,
                        const render::Texture* materials,
                        WaterFurniture furniture = {});
}
