#include <moppe/shared/site_frame.hh>

#include <moppe/terrain/torus.hh>

namespace moppe::game {
  SiteFrame SiteFrame::at_height (spatial::PlanFrame frame, meters_t height) {
    const auto d = plan_value (frame.forward ());
    return { moppe::at_height (frame.at, height),
             unit_direction ({ d.x (), 0, d.z () }) };
  }

  spatial::PlanFrame SiteFrame::ground () const {
    const auto& f = direction_value (forward);
    return { plan (at), plan_unit_direction ({ f[2], -f[0] }) };
  }

  direction_t SiteFrame::across () const {
    const auto& f = direction_value (forward);
    return unit_direction (Vec3 (f[2], 0, -f[0]));
  }

  position_t SiteFrame::world (displacement_t local) const {
    return moppe::at_height (ground ().world (x_of (local), z_of (local)),
                             y_of (at) + y_of (local));
  }

  displacement_t SiteFrame::local (position_t p, plan_extent_t period) const {
    const auto d = terrain::torus_offset (plan (at), plan (p), period);
    const auto local = ground ().local_offset (d);
    return displacement (x_of (local), y_of (p) - y_of (at), z_of (local));
  }
}
