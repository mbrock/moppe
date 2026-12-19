#include "dimensions.hh"

#include "number.hh"

#include <moppe/utf8.hh>

#include <algorithm>
#include <format>

namespace moppe::garden {
  using u::m;

  Proposal dragged (const Proposal& item,
                    Grip grip,
                    plan_position_t press,
                    plan_position_t now,
                    bool snap) {
    const auto delta = now - press;
    const auto move = [&] (plan_position_t p) {
      return item.placed (p + delta, snap).at;
    };
    if (grip == Grip::move)
      return item.placed (item.at + delta, snap);
    if (grip == Grip::start || grip == Grip::end) {
      const auto a = item.point (-.5f, 0), b = item.point (.5f, 0);
      return grip == Grip::start ? item.stretched (move (a), b, false)
                                 : item.stretched (a, move (b), false);
    }
    if (grip == Grip::spread) {
      auto tree = item;
      tree.width = tree.depth =
        2 * length (move (item.point (.5f, 0)) - item.at);
      return tree;
    }
    if (grip == Grip::rotate) {
      auto turned = item;
      const auto bearing = [&] (plan_position_t p) {
        const auto d = p - item.at;
        return degrees_t (
          std::atan2 (meters_value (z_of (d)), meters_value (x_of (d))) *
          u::rad);
      };
      if (length (now - item.at) > .01f * m) {
        auto angle = item.angle + bearing (now) - bearing (press);
        auto step = snap ? 15.f : 1.f;
        auto ticks = std::round (angle.numerical_value_in (u::deg) / step);
        turned.angle = std::remainder (ticks * step, 360.f) * u::deg;
      }
      return turned;
    }
    const auto corners = item.outline ().corners ();
    const auto i = int (grip) - int (Grip::corner0);
    return item.stretched (corners[(i + 2) % 4], move (corners[i]), false);
  }

  std::span<const Field> dimensions (const Proposal& p, bool position) {
    using enum Field;
    static constexpr Field box[] = { width, depth, height, turn };
    static constexpr Field house[] = { width, depth, height, rise, turn };
    static constexpr Field plant[] = { width, height };
    static constexpr Field barrel[] = { width, height, outlet };
    static constexpr Field location[] = { east, south, turn };
    if (p.existing)
      return {};
    if (position)
      return std::span (location).first (p.round () ? 2 : 3);
    if (p.kind == Kind::barrel)
      return barrel;
    if (p.roofed ())
      return house;
    if (p.round ())
      return plant;
    return box;
  }

  std::string_view caption (const Proposal& p, Field field) {
    switch (field) {
    case Field::width:
      if (p.kind == Kind::barrel)
        return "Diameter";
      if (p.round ())
        return "Spread";
      return tool (p.kind).form == Form::run ? "Length" : "Width";
    case Field::depth:
      return tool (p.kind).form == Form::run ? "Width" : "Depth";
    case Field::height:
      return p.roofed () ? "Eaves" : "Height";
    case Field::turn:
      return "Rotate";
    case Field::rise:
      return "Roof rise";
    case Field::outlet:
      return "Tap height";
    case Field::east:
      return "East";
    case Field::south:
      return "South";
    case Field::label:
      return "Name";
    }
  }

  namespace {
    meters_t length_of (const Proposal& p, Field field) {
      switch (field) {
      case Field::width:
        return p.width;
      case Field::depth:
        return p.depth;
      case Field::height:
        return p.height;
      case Field::rise:
        return p.rise;
      case Field::outlet:
        return p.tap_height ();
      case Field::east:
        return x_of (p.at);
      case Field::south:
        return z_of (p.at);
      default:
        throw std::invalid_argument ("Expected a distance");
      }
    }

    void set_length (Proposal& p, Field field, meters_t amount) {
      switch (field) {
      case Field::width:
        p.width = amount;
        if (p.round ())
          p.depth = amount;
        break;
      case Field::depth:
        p.depth = amount;
        break;
      case Field::height:
        p.height = amount;
        break;
      case Field::rise:
        p.rise = amount;
        break;
      case Field::outlet:
        p.outlet = amount;
        break;
      case Field::east:
        p.at = plan_position (amount, z_of (p.at));
        break;
      case Field::south:
        p.at = plan_position (x_of (p.at), amount);
        break;
      default:
        throw std::invalid_argument ("Expected a distance");
      }
    }

    meters_t cover_limit (Kind kind) {
      return (kind == Kind::clover ? .26f : .92f) * m;
    }
  }

  std::string value_of (const Proposal& p, Field field, bool units) {
    if (field == Field::label)
      return p.label;
    if (field == Field::turn)
      return std::format (
        "{:.5g}{}", p.angle.numerical_value_in (u::deg), units ? "°" : "");
    const auto amount = meters_value (length_of (p, field));
    return units ? std::format ("{:.2f} m", amount)
                 : std::format ("{:.6g}", amount);
  }

  void ItemEdit::type (std::string_view input) {
    if (replace)
      text.clear ();
    replace = false;
    utf8::append_line (text, input, field == Field::label ? 48 : 12);
  }

  void ItemEdit::backspace () {
    if (replace)
      text.clear ();
    else
      utf8::pop (text);
    replace = false;
  }

  std::string_view ItemEdit::apply (Proposal& p) const {
    if (replace && text == value_of (p, field, false))
      return {};
    if (field == Field::label) {
      p.label = text;
      return {};
    }
    const auto amount = decimal (text);
    if (!amount)
      return "Enter a number using a dot or comma";
    if (field == Field::turn) {
      if (std::abs (*amount) > 360.f)
        return "Enter an angle from −360° to 360°";
      p.angle = *amount * u::deg;
      return {};
    }
    const auto length = *amount * m;
    if (field == Field::outlet &&
        (length < .02f * m || length > p.height * .90f))
      return "Keep the tap between 2 cm and 90% of the height";
    if (field == Field::height && p.kind == Kind::barrel &&
        (length < .1f * m || p.outlet > length * .90f))
      return "The rim needs to stay above the tap";
    if (field == Field::height && p.cover () &&
        (length < .06f * m || length > cover_limit (p.kind)))
      return p.kind == Kind::clover ? "Clover height is 6 to 26 cm"
                                    : "Wildflower height is 6 to 92 cm";
    if (field == Field::rise && (length < meters_t {} || length > 12.f * m))
      return "Roof rise is 0 to 12 m";
    set_length (p, field, length);
    return {};
  }

  void nudge (Proposal& p, Field field, int steps) {
    if (field == Field::turn) {
      p.angle += steps * 5.f * u::deg;
      return;
    }
    auto amount = length_of (p, field);
    if (field == Field::height && p.cover ())
      amount =
        std::clamp (amount + steps * .02f * m, .06f * m, cover_limit (p.kind));
    else if (field == Field::outlet) {
      if (p.height < .03f * m)
        return;
      amount =
        std::clamp (amount + steps * .05f * m, .02f * m, p.height * .90f);
    } else if (field == Field::height && p.walkable ()) {
      amount += steps * .01f * m;
    } else {
      amount += steps * .1f * m;
      if (field == Field::rise && amount < .001f * m)
        amount = {};
    }
    set_length (p, field, amount);
  }
}
