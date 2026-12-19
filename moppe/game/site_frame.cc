#include <moppe/game/site_frame.hh>

#include <moppe/terrain/torus.hh>

namespace moppe::game {
  direction_t SiteFrame::across () const {
    const auto& f = direction_value (forward);
    return unit_direction (Vec3 (f[2], 0, -f[0]));
  }

  position_t SiteFrame::world (displacement_t local) const {
    return at_height (plan (at) + plan (along (across (), x_of (local))) +
                        plan (along (forward, z_of (local))),
                      y_of (at) + y_of (local));
  }

  displacement_t SiteFrame::local (position_t p, plan_extent_t period) const {
    const auto d = terrain::torus_offset (plan (at), plan (p), period);
    const auto& f = direction_value (forward);
    return displacement (x_of (d) * f[2] - z_of (d) * f[0],
                         y_of (p) - y_of (at),
                         x_of (d) * f[0] + z_of (d) * f[2]);
  }
}
