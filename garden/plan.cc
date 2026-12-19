#include "plan.hh"
#include "edit.hh"
#include "structures.hh"

#include <moppe/spatial/finite.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace moppe::garden {
  std::string_view name (Crop crop) {
    switch (crop) {
    case Crop::soil:
      return "Bare soil";
    case Crop::greens:
      return "Lettuce";
    case Crop::carrots:
      return "Carrots";
    case Crop::tomatoes:
      return "Tomatoes";
    case Crop::berries:
      return "Strawberries";
    case Crop::sisters:
      return "Three Sisters";
    }
    return {};
  }

  std::string_view name (Covering c) {
    switch (c) {
    case Covering::straw:
      return "Straw";
    case Covering::leaves:
      return "Leaves";
    case Covering::none:
      return "No mulch";
    }
    throw std::invalid_argument ("Unknown mulch");
  }

  bool Mulch::valid () const {
    return present ()
             ? (material == Covering::straw || material == Covering::leaves) &&
                 thickness >= .01f * u::m && thickness <= .12f * u::m
             : thickness == meters_t {};
  }

  Proposal Proposal::measured (const Survey& s, const Bed& b) {
    auto p = make (Kind::bed, plan (b.soil));
    p.existing = true;
    p.angle = b.angle;
    p.width = b.width;
    p.depth = b.depth;
    p.height = y_of (b.soil) - s.level (p.at);
    p.boards = b.boards;
    return p;
  }

  Bed Proposal::bed (const Survey& s) const {
    return { s.on_ground (at, height), width, depth, angle, boards };
  }

  Proposal Proposal::make (Kind k, plan_position_t p) {
    const auto& spec = tool (k);
    return { .kind = k,
             .at = p,
             .width = spec.width,
             .depth = spec.depth,
             .height = spec.height,
             .rise = spec.rise };
  }

  plan_position_t Proposal::point (float u, float v) const {
    return outline ().frame.world (u * width, v * depth);
  }

  bool Proposal::contains (plan_position_t p) const {
    return outline ().contains (p);
  }

  bool Proposal::valid_model () const {
    using u::m;
    const auto& model = tool (kind);
    if (fixture () && (width != model.width || depth != model.depth ||
                       height != model.height))
      return false;
    if (!spatial::finite (at) || !mulch.valid () ||
        (roofed () ? (width < 1.f * m || depth < 1.f * m || height < 1.f * m ||
                      !(rise >= meters_t {} && rise <= 12.f * m))
                   : rise != meters_t {}) ||
        (outlet != meters_t {} &&
         (kind != Kind::barrel ||
          !(outlet >= .02f * m && outlet <= height * .90f))) ||
        (kind != Kind::bed &&
         (existing || crop != Crop::soil || mulch.present ())) ||
        !std::isfinite (angle.numerical_value_in (u::deg)) ||
        !std::isfinite (meters_value (width + depth + height)) ||
        width < .2f * m || depth < .2f * m || height < .01f * m ||
        width > 50.f * m || depth > 50.f * m || height > 30.f * m)
      return false;
    return true;
  }

  bool Proposal::fits (const Survey& site) const {
    if (!valid_model () || (fixture () && !site.accepts_posts ()) ||
        !site.parcel.contains (at))
      return false;
    // On a simple parcel a rectangle with its centre inside can leave
    // only across a boundary. Sampling corners and midpoints misses a
    // narrow indentation and rejects a shared edge on some bearings.
    const auto area = outline ();
    for (const auto& edge : site.parcel.edges ())
      if (area.crosses (edge.a, edge.b))
        return false;
    return true;
  }

  spatial::Footprint Proposal::footprint () const {
    // Crown overlap is useful for guilds. Only reserve ground space for
    // the stem and the immediate root zone.
    auto p = outline ();
    if (woody () && kind != Kind::shrub)
      p.width = p.depth = std::max (.25f * u::m, height * .042f);
    if (kind == Kind::shrub)
      p.width = p.depth = std::min (width, .75f * u::m);
    return p;
  }

  Proposal Proposal::placed (plan_position_t point, bool snap) const {
    auto item = *this;
    item.at = snap ? snapped (point) : point;
    return item;
  }

  Proposal Proposal::stretched (plan_position_t start,
                                plan_position_t end,
                                bool snap) const {
    auto item = placed (start, snap);
    start = item.at;
    end = placed (end, snap).at;
    if (round () || fixture ())
      return placed (end, snap);
    const auto local = item.outline ().frame.local (end);
    item.at = start + (end - start) / 2;
    if (tool (kind).form == Form::run) {
      auto delta = end - start;
      item.width = length (delta);
      item.angle = degrees_t (
        std::atan2 (meters_value (z_of (delta)), meters_value (x_of (delta))) *
        u::rad);
    } else {
      item.width = abs (x_of (local));
      item.depth = abs (z_of (local));
    }
    return item;
  }

  std::string_view Proposal::obstruction (const Survey& s) const {
    if (existing)
      return "Existing beds stay in place";
    if (!fits (s))
      return "Check the size and keep inside the boundary";
    auto base = footprint ();
    for (const auto& item : s.hardscape)
      if (overlaps (item))
        return "Overlaps an existing feature";
    for (const auto& object : s.fittings)
      if (object.contains (at))
        return "Overlaps a fixed structure";
    for (const auto& deck : s.platforms)
      if (deck.area.overlaps (base))
        return "Overlaps a raised floor";
    for (const auto& t : s.trees)
      if (t.local && base.distance_squared (plan (t.foot)) <
                       t.trunk_radius * t.trunk_radius)
        return "Too close to a tree trunk";
    for (const auto& wall : s.walls)
      if ((!cover () || height > wall.clearance) &&
          base.crosses (wall.a, wall.b))
        return "Crosses a wall or fixed object";
    return {};
  }

  std::optional<Tree> Proposal::tree (const Survey& site) const {
    if (!woody ())
      return {};
    return Tree { site.on_ground (at),
                  height,
                  width * .5f,
                  depth * .5f,
                  height * .021f,
                  std::string (tool (kind).species),
                  true };
  }

  Building Proposal::building (const Survey& s) const {
    return seat_building (
      s,
      { .frame = game::SiteFrame::at_height (outline ().frame, {}),
        .width = width,
        .depth = depth,
        .eaves = height,
        .rise = rise,
        .name = label.empty () ? std::string (name (kind)) : label,
        .shed = kind == Kind::shed });
  }

  position_t Proposal::top_sensor (const Survey& s) const {
    // Match the level slab, including on a slope. The query also
    // excludes this item's own roof, flashing, branches or seat.
    if (roofed ())
      return at_height (
        at, y_of (building (s).frame.at) + height + rise + sensor_height);
    return s.on_ground (at, height + sensor_height);
  }

  void Proposal::shadows (const Survey& s, Shade& shade, int item) const {
    if (walkable () || existing)
      return;
    if (structure ()) {
      for (const auto& t : structure_triangles (s, *this))
        shade.triangle (t, Block::proposal, Cover::fixed, item);
      return;
    }
    if (auto t = tree (s)) {
      shade.tree (*t, item);
      return;
    }
    if (kind == Kind::bed)
      shade.bed (bed (s));
    std::array<Vec3, 8> v;
    for (int j = 0; j < 8; ++j) {
      auto p = point ((j & 1) - .5f, ((j >> 1) & 1) - .5f);
      const auto top = kind == Kind::bed ? s.level (at) : s.level (p);
      v[j] = position_value (at_height (p, j < 4 ? s.level (p) : top + height));
    }
    const auto block = item < 0 ? Block::structure : Block::proposal;
    auto face = [&] (int a, int b, int c, int d) {
      shade.triangle ({ v[a], v[b], v[c] }, block, Cover::fixed, item);
      shade.triangle ({ v[a], v[c], v[d] }, block, Cover::fixed, item);
    };
    face (4, 5, 7, 6);
    face (0, 1, 5, 4);
    face (0, 2, 6, 4);
    face (1, 3, 7, 5);
    face (2, 3, 7, 6);
  }

  std::optional<int> Plan::find (plan_position_t p) const {
    for (int i = int (items.size ()) - 1; i >= 0; --i)
      if (items[i].kind == Kind::bed && items[i].contains (p))
        return i;
    for (int i = int (items.size ()) - 1; i >= 0; --i)
      if (!items[i].walkable () && items[i].footprint ().contains (p))
        return i;
    // A tree can be picked by its canopy without masking a small item
    // under it. A low patch of ground cover is the last choice.
    for (int i = int (items.size ()) - 1; i >= 0; --i)
      if (items[i].woody () && items[i].contains (p))
        return i;
    for (int i = int (items.size ()) - 1; i >= 0; --i)
      if (items[i].walkable () && items[i].contains (p))
        return i;
    return {};
  }

  bool Proposal::overlaps (const Proposal& other) const {
    // A fence or hedge can turn a corner where two centre lines end.
    // Reject a folded-back segment and all intersections away from ends.
    if (kind == other.kind && (kind == Kind::fence || kind == Kind::hedge)) {
      auto a = outline ().frame, b = other.outline ().frame;
      for (int i : { -1, 1 })
        for (int j : { -1, 1 })
          if (length (a.world (i * width / 2, {}) -
                      b.world (j * other.width / 2, {})) < .001f * u::m &&
              i * j * dot (plan_value (a.across), plan_value (b.across)) <=
                .70711f)
            return false;
    }
    // Low cover can share soil with trees. Paving can meet a path or
    // carry a bench. These rules also apply to the existing property.
    if ((cover () && other.woody ()) || (woody () && other.cover ()) ||
        (tool (kind).use == Use::path && tool (other.kind).use == Use::path) ||
        (kind == Kind::bench && other.kind == Kind::patio) ||
        (kind == Kind::patio && other.kind == Kind::bench))
      return false;
    return footprint ().overlaps (other.footprint ());
  }

  unsigned Plan::posts (const Survey& site) const {
    return std::ranges::count (site.hardscape, Kind::post, &Proposal::kind) +
           std::ranges::count (items, Kind::post, &Proposal::kind);
  }

  bool Plan::valid_service (const Survey& site) const {
    if (!site.accepts_posts ())
      return hose == meters_t {};
    return posts (site) <= game::Waterworks::max_taps &&
           (hose == meters_t {} || game::WaterService::valid_length (hose));
  }

  namespace {
    constexpr std::string_view too_many_posts =
      "One garden can have up to four hose posts";

    std::string_view collision (const Survey& site,
                                const Plan& plan,
                                const Proposal& item,
                                std::span<const int> replace) {
      if (auto reason = item.obstruction (site); !reason.empty ())
        return reason;
      for (int i = 0; i < int (plan.items.size ()); ++i) {
        if (!replace.empty () && replace.front () == i) {
          replace = replace.subspan (1);
          continue;
        }
        if (item.overlaps (plan.items[i]))
          return "Overlaps another plan item";
      }
      return {};
    }
  }

  std::string_view
  Plan::conflict (const Survey& s, const Proposal& item, int except) const {
    if (item.kind == Kind::post &&
        (except < 0 || items.at (except).kind != Kind::post) &&
        posts (s) >= game::Waterworks::max_taps)
      return too_many_posts;
    return collision (s, *this, item, { &except, except < 0 ? 0u : 1u });
  }

  std::string_view Plan::check (const Survey& site,
                                std::span<Placement> pieces,
                                std::span<const int> replace,
                                std::string_view crossing) const {
    auto outlets = posts (site);
    for (int i : replace)
      outlets -= items.at (i).kind == Kind::post;
    for (auto& piece : pieces)
      outlets += piece.item.kind == Kind::post;
    const bool crowded = outlets > game::Waterworks::max_taps;
    std::string_view problem = crowded ? too_many_posts : std::string_view {};
    for (size_t i = 0; i < pieces.size (); ++i) {
      auto& [item, blocked] = pieces[i];
      auto why = collision (site, *this, item, replace);
      blocked = !why.empty () || (crowded && item.kind == Kind::post);
      if (problem.empty ())
        problem = why;
      for (size_t j = 0; j < i; ++j) {
        if (!item.overlaps (pieces[j].item))
          continue;
        blocked = pieces[j].blocked = true;
        if (problem.empty ())
          problem = crossing;
      }
    }
    return problem;
  }

  std::optional<int> Plan::sow (const Proposal& p) {
    if (p.kind != Kind::bed || !p.mulch.valid ())
      return {};
    const bool clear = p.crop == Crop::soil && !p.mulch.present ();
    for (int i = 0; i < int (items.size ()); ++i) {
      auto& b = items[i];
      if (b.kind != Kind::bed || b.at != p.at || b.existing != p.existing)
        continue;
      if (p.existing && clear) {
        items.erase (items.begin () + i);
        return {};
      }
      b.crop = p.crop;
      b.mulch = p.mulch;
      return i;
    }
    if (!p.existing || clear)
      return {};
    items.push_back (p);
    return int (items.size ()) - 1;
  }

  cubic_meters_t Plan::required (Covering material) const {
    cubic_meters_t total {};
    for (const auto& a : items)
      if (a.kind == Kind::bed && a.mulch.material == material)
        total += a.mulch_volume ();
    return total;
  }

  Shade Plan::shadows (const Survey& s) const {
    Shade scene;
    for (int i = 0; i < int (items.size ()); ++i)
      items[i].shadows (s, scene, i);
    scene.index ();
    return scene;
  }

}
