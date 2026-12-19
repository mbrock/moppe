#include "plan.hh"
#include "yard.hh"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <stdexcept>

namespace moppe::garden {
  std::string_view name (Kind kind) {
    switch (kind) {
    case Kind::bed:
      return "Raised bed";
    case Kind::shrub:
      return "Berry bush";
    case Kind::fruit:
      return "Fruit tree";
    case Kind::path:
      return "Path";
    case Kind::compost:
      return "Compost";
    case Kind::barrel:
      return "Water butt";
    case Kind::hedge:
      return "Hedge";
    case Kind::clover:
      return "Clover";
    case Kind::meadow:
      return "Wildflowers";
    }
    return {};
  }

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

  Plant Plant::measured (const Survey& s, const Bed& b) {
    auto p = make (Kind::bed, plan (b.soil));
    p.existing = true;
    p.angle = b.angle;
    p.width = b.width;
    p.depth = b.depth;
    p.height = y_of (b.soil) - s.level (p.at);
    return p;
  }

  Plant Plant::make (Kind k, plan_position_t p) {
    using u::m;
    switch (k) {
    case Kind::bed:
      return { k, p, 2.4f * m, 1.2f * m, .32f * m };
    case Kind::shrub:
      return { k, p, 1.4f * m, 1.4f * m, 1.4f * m };
    case Kind::fruit:
      return { k, p, 4.f * m, 4.f * m, 4.5f * m };
    case Kind::path:
      return { k, p, 3.f * m, .78f * m, .03f * m };
    case Kind::compost:
      return { k, p, 1.2f * m, 1.2f * m, .95f * m };
    case Kind::barrel:
      return { k, p, .64f * m, .64f * m, 1.f * m };
    case Kind::hedge:
      return { k, p, 4.f * m, .9f * m, 1.8f * m };
    case Kind::clover:
      return { k, p, 2.4f * m, 1.8f * m, .16f * m };
    case Kind::meadow:
      return { k, p, 3.2f * m, 1.6f * m, .46f * m };
    }
    throw std::invalid_argument ("Unknown plan item");
  }

  plan_position_t Plant::point (float u, float v) const {
    // Clockwise on a north-up map, from east towards south.
    const auto a = radians_in (radians_t (angle));
    const auto c = std::cos (a), s = std::sin (a);
    return at + plan_displacement (u * width * c - v * depth * s,
                                   u * width * s + v * depth * c);
  }

  bool Plant::contains (plan_position_t p) const {
    return Bed { at_height (at, {}), width, depth, angle }.contains (p);
  }

  bool Plant::fits (const Survey& site) const {
    using u::m;
    if (!mulch.valid () ||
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
    for (float a : { -.5f, 0.f, .5f })
      for (float b : { -.5f, 0.f, .5f })
        if (!site.contains (point (a, b)))
          return false;
    return true;
  }

  Plant Plant::footprint () const {
    // Crown overlap is useful for guilds. Only reserve ground space for
    // the stem and the immediate root zone.
    auto p = *this;
    if (kind == Kind::fruit)
      p.width = p.depth = std::max (.25f * u::m, height * .042f);
    if (kind == Kind::shrub)
      p.width = p.depth = std::min (width, .75f * u::m);
    return p;
  }

  namespace {
    struct Axes {
      plan_position_t at;
      float c, s;
      explicit Axes (const Plant& p) : at (p.at) {
        const auto theta = radians_in (radians_t (p.angle));
        c = std::cos (theta);
        s = std::sin (theta);
      }

      std::pair<meters_t, meters_t> local (plan_position_t q) const {
        const auto d = q - at;
        return { x_of (d) * c + z_of (d) * s, z_of (d) * c - x_of (d) * s };
      }
    };

    // Separating axes of the two rectangles. Touching sides are fine.
    bool separated (const Plant& a, const Plant& b) {
      const auto [x, z] = Axes (a).local (b.at);
      const auto d = radians_in (radians_t (a.angle - b.angle));
      const auto c = std::abs (std::cos (d)), s = std::abs (std::sin (d));
      return 2 * abs (x) >= a.width + b.width * c + b.depth * s ||
             2 * abs (z) >= a.depth + b.width * s + b.depth * c;
    }
  }

  bool Plant::overlaps (const Plant& b) const {
    return !separated (*this, b) && !separated (b, *this);
  }

  Plant Plant::placed (plan_position_t point, bool snap) const {
    auto item = *this;
    auto nearest = [] (meters_t v) {
      constexpr auto step = .25f * u::m;
      return std::round (scalar_value (v / step)) * step;
    };
    item.at = snap
                ? plan_position (nearest (x_of (point)), nearest (z_of (point)))
                : point;
    return item;
  }

  Plant Plant::stretched (plan_position_t start,
                          plan_position_t end,
                          bool snap) const {
    auto item = placed (start, snap);
    start = item.at;
    end = placed (end, snap).at;
    if (round ())
      return placed (end, snap);
    const auto [x, z] = Axes (item).local (end);
    item.at = start + (end - start) / 2;
    if (kind == Kind::path || kind == Kind::hedge) {
      auto delta = end - start;
      item.width = length (delta);
      item.angle = degrees_t (
        std::atan2 (meters_value (z_of (delta)), meters_value (x_of (delta))) *
        u::rad);
    } else {
      item.width = abs (x);
      item.depth = abs (z);
    }
    return item;
  }

  std::string_view Plant::obstruction (const Survey& s) const {
    if (existing)
      return "Existing beds stay in place";
    if (!fits (s))
      return "Check the size and keep inside the boundary";
    auto base = footprint ();
    for (const auto& object : s.fittings)
      if (object.contains (at))
        return "Overlaps a fixed structure";
    const Axes axes (base);
    const auto rx = base.width * .5f, rz = base.depth * .5f;
    for (const auto& t : s.trees) {
      if (!t.local)
        continue;
      const auto [x, z] = axes.local (plan (t.foot));
      const auto dx = std::max (meters_t {}, abs (x) - rx);
      const auto dz = std::max (meters_t {}, abs (z) - rz);
      if (dx * dx + dz * dz < t.trunk_radius * t.trunk_radius)
        return "Too close to a tree trunk";
    }
    const auto crosses = [&] (const Segment& wall) {
      const auto [x, z] = axes.local (wall.a);
      const auto [u, v] = axes.local (wall.b);
      if (std::max (x, u) <= -rx || std::min (x, u) >= rx ||
          std::max (z, v) <= -rz || std::min (z, v) >= rz)
        return false;
      return abs (x * v - z * u) <= rx * abs (v - z) + rz * abs (u - x);
    };
    for (const auto& wall : s.walls)
      if (crosses (wall))
        return "Crosses a wall or fixed object";
    auto prev = s.parcel.back ();
    for (auto corner : s.parcel) {
      if (crosses ({ prev, corner }))
        return "Crosses the boundary";
      prev = corner;
    }
    return {};
  }

  std::optional<Tree> Plant::tree (const Survey& site) const {
    if (kind != Kind::fruit && kind != Kind::shrub)
      return {};
    return Tree { site.on_ground (at),
                  height,
                  width * .5f,
                  depth * .5f,
                  height * .021f,
                  kind == Kind::shrub ? "berry" : "fruit",
                  true };
  }

  void Plant::shadows (const Survey& s, Shade& shade) const {
    if (walkable () || existing)
      return;
    if (auto t = tree (s)) {
      shade.tree (*t, true);
      return;
    }
    if (kind == Kind::bed)
      shade.bed ({ s.on_ground (at, height), width, depth, angle });
    std::array<Vec3, 8> v;
    for (int j = 0; j < 8; ++j) {
      auto p = point ((j & 1) - .5f, ((j >> 1) & 1) - .5f);
      const auto top = kind == Kind::bed ? s.level (at) : s.level (p);
      v[j] = position_value (at_height (p, j < 4 ? s.level (p) : top + height));
    }
    auto face = [&] (int a, int b, int c, int d) {
      shade.triangle ({ v[a], v[b], v[c] }, Block::proposal);
      shade.triangle ({ v[a], v[c], v[d] }, Block::proposal);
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
    for (bool cover : { false, true })
      for (int i = int (items.size ()) - 1; i >= 0; --i)
        if (items[i].cover () == cover && items[i].footprint ().contains (p))
          return i;
    return {};
  }

  std::string_view
  Plan::conflict (const Survey& s, const Plant& item, int except) const {
    if (auto reason = item.obstruction (s); !reason.empty ())
      return reason;
    const auto p = item.footprint ();
    // Let low cover occupy the same soil as a tree or shrub, while paths,
    // built objects and other seed patches keep their own footprints.
    auto living = [] (Kind k) { return k == Kind::fruit || k == Kind::shrub; };
    for (int i = 0; i < int (items.size ()); ++i)
      if (i != except && !(p.cover () && living (items[i].kind)) &&
          !(items[i].cover () && living (p.kind)) &&
          !(p.kind == Kind::path && items[i].kind == Kind::path) &&
          p.overlaps (items[i].footprint ()))
        return "Overlaps another plan item";
    return {};
  }

  std::optional<int> Plan::sow (const Plant& p) {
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

  Shade Plan::shadows (const Survey& s, int except) const {
    Shade scene;
    for (int i = 0; i < int (items.size ()); ++i)
      if (i != except)
        items[i].shadows (s, scene);
    scene.index ();
    return scene;
  }

  void Plan::save (const Survey& s, const fs::path& file) const {
    if (!file.parent_path ().empty ())
      fs::create_directories (file.parent_path ());
    auto tmp = file;
    tmp += ".tmp";
    std::ofstream out (tmp);
    out.exceptions (std::ios::badbit | std::ios::failbit);
    // Keep layouts in the oldest format that preserves their proposals.
    const bool adjustable =
      s.local_plot () || std::ranges::any_of (items, [] (const Plant& p) {
        return p.outlet != meters_t {};
      });
    const bool covering =
      adjustable || std::ranges::any_of (items, [] (const Plant& p) {
        return p.mulch.present ();
      });
    out << "GARDEN_PLAN "
        << (s.local_plot () ? 5
            : adjustable    ? 4
            : covering      ? 3
                            : 2)
        << '\n'
        << std::setprecision (17) << s.east.numerical_value_in (u::m) << ' '
        << s.north.numerical_value_in (u::m) << '\n'
        << std::setprecision (9);
    if (s.local_plot ())
      out << std::quoted (s.plot_id) << '\n';
    for (const auto& p : items) {
      if (!p.fits (s) || p.label.find_first_of ("\r\n") != std::string::npos)
        throw std::runtime_error ("Invalid plan item");
      out << static_cast<int> (p.kind) << ' ' << meters_value (x_of (p.at))
          << ' ' << meters_value (z_of (p.at)) << ' ' << meters_value (p.width)
          << ' ' << meters_value (p.depth) << ' ' << meters_value (p.height)
          << ' ' << p.angle.numerical_value_in (u::deg) << ' '
          << static_cast<int> (p.crop) << ' ' << p.existing << ' ';
      if (covering)
        out << static_cast<int> (p.mulch.material) << ' '
            << meters_value (p.mulch.thickness) << ' ';
      if (adjustable)
        out << meters_value (p.outlet) << ' ';
      out << std::quoted (p.label) << '\n';
    }
    out.close ();
    fs::rename (tmp, file);
  }

  Plan Plan::read (const Survey& s, const fs::path& file) {
    Plan result;
    if (!fs::exists (file))
      return result;
    std::ifstream in (file);
    std::string header;
    std::getline (in, header);
    double e, n;
    const bool identified = header == "GARDEN_PLAN 5";
    const bool adjustable = header == "GARDEN_PLAN 4" || identified;
    const bool covered = header == "GARDEN_PLAN 3" || adjustable;
    const bool planted = header == "GARDEN_PLAN 2" || covered;
    if ((!planted && header != "GARDEN_PLAN 1") || !(in >> e >> n) ||
        e != s.east.numerical_value_in (u::m) ||
        n != s.north.numerical_value_in (u::m))
      throw std::runtime_error ("Wrong plan or survey origin");
    std::string id;
    if (identified != s.local_plot () ||
        (identified && (!(in >> std::quoted (id)) || id != s.plot_id)))
      throw std::runtime_error ("This layout belongs to another property");
    while (in >> std::ws && !in.eof ()) {
      int id, crop = 0, material = 0;
      float thickness = 0.f, outlet = 0.f;
      bool existing = false;
      float x, z, w, d, h, a;
      std::string label;
      if (!(in >> id >> x >> z >> w >> d >> h >> a) ||
          (planted && !(in >> crop >> existing)) ||
          (covered && !(in >> material >> thickness)) ||
          (adjustable && !(in >> outlet)) || !(in >> std::quoted (label)) ||
          material < 0 || material >= int (std::size (coverings)) || crop < 0 ||
          crop >= int (std::size (crops)) || id < 0 ||
          id >= int (std::size (kinds)))
        throw std::runtime_error ("Malformed plan");
      Plant p { kinds[id],    plan_position (x, z),
                w * u::m,     d * u::m,
                h * u::m,     a * u::deg,
                label,        crops[crop],
                existing,     { coverings[material], thickness * u::m },
                outlet * u::m };
      if (!p.fits (s) || (p.existing && s.local_plot ()))
        throw std::runtime_error ("Plan falls outside survey parcel");
      // Older plans contain heights relative to a shared export pivot.
      // Use today's survey for the frame, retaining all planting choices.
      if (p.existing)
        if (auto actual = surveyed_bed (s, p.at)) {
          auto corrected = Plant::measured (s, *actual);
          corrected.crop = p.crop;
          corrected.mulch = p.mulch;
          corrected.label = p.label;
          p = std::move (corrected);
        }
      result.items.push_back (p);
    }
    if (in.bad ())
      throw std::runtime_error ("Cannot read plan");
    return result;
  }

  void History::remember (const Plan& p) {
    if (m_back.size () == 100)
      m_back.erase (m_back.begin ());
    m_back.push_back (p);
    m_forward.clear ();
  }

  bool History::undo (Plan& p) {
    if (m_back.empty ())
      return false;
    m_forward.push_back (std::move (p));
    p = std::move (m_back.back ());
    m_back.pop_back ();
    return true;
  }

  bool History::redo (Plan& p) {
    if (m_forward.empty ())
      return false;
    m_back.push_back (std::move (p));
    p = std::move (m_forward.back ());
    m_forward.pop_back ();
    return true;
  }
}
