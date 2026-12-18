#include "rain.hh"

#include <moppe/game/yard.hh>

#include <algorithm>
#include <numbers>

namespace moppe::garden {
  Catchment catchment (const Survey& s, const Plant& p, const RainTrial& rain) {
    Catchment c;
    const auto box = game::yard::room (s.yard, game::yard::store);
    c.rim = s.on_ground (p.at, p.height);
    const auto local = box.local (c.rim, {});
    const auto side = z_of (local) < meters_t {} ? -1 : 1;
    const auto w = c.roof_length / 2;
    const auto d = c.roof_width * .5f * side;
    const auto end = rain.half ? meters_t {} : -d;
    auto roof = [&] (meters_t x, meters_t z) {
      return box.world (displacement (x, 2.59f * u::m, z));
    };
    c.corners = { roof (-w, d), roof (w, d), roof (w, end), roof (-w, end) };
    c.eave = roof (std::clamp (x_of (local), -w, w), d);
    c.run = length (plan (c.eave) - p.at);
    c.fall = y_of (c.eave) - y_of (c.rim);
    c.area = c.roof_length * c.roof_width * (rain.half ? .5f : 1.f);
    c.incoming = c.area * rain.rain * rain.efficiency.numerical_value_in (one);
    c.base = p.width * p.width * (std::numbers::pi_v<float> / 4.f);
    const auto base = c.base;
    c.capacity = base * p.height * c.brim.numerical_value_in (one);
    // Compare storage potential independently of the connection. In
    // particular, show negative fall so an uphill run can be spotted.
    c.retained = std::min (c.incoming, c.capacity);
    c.overflow = c.incoming - c.retained;
    const auto dead = base * p.tap_height ();
    c.drawable = std::max (cubic_meters_t {}, c.retained - dead);
    c.waterline = base > square_meters_t {} ? c.retained / base : meters_t {};
    return c;
  }

  BedArea watering_area (const Survey& s,
                         const Shade& world,
                         const Plan& plan,
                         int target) {
    BedArea result;
    auto include = [&] (const Plant& b) {
      result.soil += b.soil_area ();
      if (++result.count == target)
        result.chosen = b;
    };
    for (const auto& bed : world.beds ())
      include (Plant::measured (s, bed));
    for (const auto& p : plan.items) {
      if (!p.existing && p.kind == Kind::bed)
        include (p);
      if (p.existing && result.chosen && result.chosen->at == p.at) {
        result.chosen->label = p.label;
        result.chosen->crop = p.crop;
      }
    }
    return result;
  }

  Gravity gravity_limit (const Survey& s,
                         const Plant& barrel,
                         const Catchment& c,
                         const Plant& bed) {
    // At equilibrium the water surface cannot drain below either the
    // outlet or the end of the hose. Ignore friction and emitter pressure.
    const auto surface = s.level (barrel.at) + c.waterline;
    const auto head = surface - (s.level (bed.at) + bed.height);
    return { head,
             length (barrel.at - bed.at),
             std::min (c.drawable, std::max (head, meters_t {}) * c.base) };
  }
}
