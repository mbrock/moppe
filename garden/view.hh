#pragma once

#include "access.hh"
#include "arrangement.hh"
#include "dimensions.hh"
#include "levels.hh"
#include "rain.hh"
#include "reference.hh"
#include "ride_render.hh"
#include "selection.hh"

#include <moppe/render/renderer.hh>
#include <moppe/render/screen.hh>
#include <moppe/shared/customization.hh>

#include <array>

namespace moppe::garden {
  enum class Mode { plan, orbit, walk, district, scan, garden };
  enum class Layer { terrain, aerial, drone, sun, routes, hose };

  struct WalkerLook {
    const char* name;
    game::AvatarCustomization style;
  };
  inline constexpr std::array looks {
    WalkerLook { "Gardener", { .kind = game::AvatarKind::Gardener } },
    WalkerLook { "Hiker", {} },
    WalkerLook { "Cecilia",
                 { .kind = game::AvatarKind::Gardener,
                   .portrait = game::Portrait::Cecilia } },
    WalkerLook { "Marcel",
                 { .kind = game::AvatarKind::Gardener,
                   .portrait = game::Portrait::Marcel } }
  };

  scale_factor_t panel_scale (points_t width, points_t height);

  struct Frame {
    position_t eye, focus;
    Vec3 forward, right, up;
    points_t width, height, focal;

    direction_t ray (points_t x, points_t y) const;
    std::optional<Vec2> screen (position_t point) const;
    render::FrameParams
    params (const game::SkyReading&, seconds_t time, attenuation_t haze) const;
  };

  struct View {
    bool christmas = false, outings = false;
    bool cinematic = false;
    bool sun_card = false;
    bool calendar = false;
    std::optional<Ride> riding;
    Mode mode = Mode::orbit;
    bool editing_site = false;
    Collection collection = Collection::grow;
    Layer layer = Layer::terrain;
    bool routes () const {
      return layer == Layer::routes || layer == Layer::hose;
    }
    plan_position_t target {};
    degrees_t heading {}, pitch {};
    meters_t distance {};
    meters_t orbit_height = .45f * u::m;
    static constexpr meters_t max_height = 18.f * u::m;
    bool labels = true, hide_trees = false, boundary = true;
    std::size_t avatar = 0;
    bool whole_plot = false;
    bool mature_crops = false;
    bool difference = false;
    bool water = false;
    std::optional<Reference> reference;
    bool show_reference = false;
    RainTrial rain;
    Start departure;
    int visits = 1;
    bool cutaway = false, grid = false, snap = false;
    bool playing = false, hud = true, help = false;
    Visibility visibility;
    Date day = date_from ("2026-06-21");
    hours_t hour = 14.5f * si::hour;
    seconds_t elapsed {};
    bool on_foot () const {
      return mode == Mode::garden || mode == Mode::walk;
    }
    bool landscape () const {
      return layer == Layer::terrain && (on_foot () || mode == Mode::orbit);
    }
    bool snow (unsigned month) const {
      return christmas && landscape () && (month == 12 || month <= 2);
    }
    attenuation_t haze (const Survey&) const;
    Frame frame (const Survey&, int w, int h) const;
    void go (const Survey&, Mode, int w = 1140, int h = 704);
    void fit (const Survey&, int w, int h);
    void follow (const Survey&);
    void pan (const Survey&, meters_t right, meters_t ahead);
    void zoom (scale_factor_t factor);
    void lift (meters_t change);
    void look (points_t dx, points_t dy);
    void date (const Survey&, Date value);
  };

  struct Inspect {
    std::optional<plan_position_t> at, start;
    std::optional<Trip> trip;
    std::optional<HoseStudy> reach;
    std::optional<plan_position_t> source;
    std::optional<Proposal> placing;
    std::optional<Arrangement> arrangement;
    std::optional<Selection> selection;
    std::optional<Tracing> tracing;
    std::optional<render::ScreenBounds> marquee;
    std::optional<int> selected;
    std::optional<ItemEdit> editing;
    bool position = false;
    Grip grip = Grip::move;
    bool measuring = false, pinned = false;
    bool levels = true;
    proportion_t station = .5f * proportion[one];
    bool ruling () const {
      return measuring || start.has_value ();
    }
    std::optional<Transect> measurement () const {
      if (!start || !at || !pinned)
        return {};
      return Transect { *start, *at, station };
    }
    std::optional<plan_position_t> section_point () const {
      if (auto t = measurement ())
        return t->marker ();
      return {};
    }
    bool studying = false;
    const Proposal* collector (const View& v, const Plan& plan) const {
      if (!selected || !v.visibility.proposed || v.layer != Layer::terrain ||
          v.mode == Mode::district || v.mode == Mode::scan)
        return nullptr;
      const auto& p = plan.items[*selected];
      return p.kind == Kind::barrel ? &p : nullptr;
    }
    std::optional<LightStudy> light;
    std::optional<Vec2> menu;
    std::optional<Mulch> covering;
    std::optional<Proposal> preview;
    std::string_view conflict;
    std::optional<plan_position_t> moving_to;
    std::string fixture;
    std::string message;
    seconds_t until {};
  };
}
