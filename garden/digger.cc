#include "digger.hh"
#include "person.hh"

#include <moppe/game/atmosphere.hh>
#include <moppe/game/boarding.hh>
#include <moppe/game/sand_digger.hh>
#include <moppe/game/walker_render.hh>
#include <moppe/gfx/signal.hh>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace moppe::garden {
  namespace {
    using Key = platform::Key;
    using Lever = game::SandLever;
    using Mouse = platform::PointerButton;
    using u::m;
    namespace pit = game::sand;

    std::optional<Lever> action (Key k) {
      switch (k) {
      case Key::A:
      case Key::Left:
        return Lever::left;
      case Key::D:
      case Key::Right:
        return Lever::right;
      case Key::W:
      case Key::Up:
        return Lever::raise;
      case Key::S:
      case Key::Down:
        return Lever::lower;
      case Key::Space:
        return Lever::scoop;
      case Key::R:
        return Lever::dump;
      default:
        return {};
      }
    }
  }

  void Digger::load (const Survey& site) {
    // Older surveys bake the whole toy into the static yard mesh.
    if (!site.places.contains ("digger"))
      return;
    m_kit.sand = site.yard.sand;
    m_kit.sand.at = site.on_ground (plan (m_kit.sand.at));
    pit::survey (m_sand, m_kit, [&] (auto p) { return site.level (p); });
  }

  bool
  Digger::available (const View& v, const Inspect& i, const Gardener& g) const {
    return m_sand.natural && !mounted () && !approaching () && v.on_foot () &&
           v.layer == Layer::terrain && !v.help && !v.water && !i.ruling () &&
           !i.selected && !i.editing && !i.menu && !i.studying && !i.planting &&
           !g.busy () && !g.water ().carrying ();
  }

  bool Digger::nearby (const Gardener& g) const {
    return m_sand.natural &&
           (g.feet () - pit::seat (m_sand, m_kit).at).magnitude () < 3.4f * m;
  }

  bool Digger::hit (const Frame& f,
                    float x,
                    float y,
                    const Shade& world,
                    const Shade& proposed,
                    Visibility visible) const {
    if (!m_sand.natural || (f.eye - m_kit.sand.at).magnitude () > 17.f * m)
      return false;
    // Test the current pose, including a scoop left high in the air.
    const auto [seat, left, right, scoop] =
      pit::detail::targets (m_sand, m_kit);
    for (auto point :
         { seat, left, right, scoop, moved (seat, (scoop - seat) * .53f) }) {
      auto q = f.screen (point);
      if (!q)
        continue;
      const auto delta = point - f.eye;
      const auto reach = delta.magnitude ();
      const auto radius =
        std::clamp (f.focal * scalar_value (.18f * m / reach), 8.f, 62.f);
      if (std::hypot (q->x () - x, q->z () - y) > radius)
        continue;
      const auto blocked = [&] (const Shade& shade) {
        const auto h = shade.pick (f.eye, direction_of (delta), visible);
        return h.kind != Block::clear && h.distance < reach - .10f * m;
      };
      if (!blocked (world) && !(visible.proposed && blocked (proposed)))
        return true;
    }
    return false;
  }

  bool Digger::approach (Gardener& g) {
    if (!m_sand.natural || mounted () || approaching () || g.busy () ||
        g.water ().carrying ())
      return false;
    const auto seat = pit::seat (m_sand, m_kit);
    const int first = x_of (seat.local (g.feet (), {})) < meters_t {} ? -1 : 1;
    for (int side : { first, -first }) {
      const auto stand =
        seat.world (displacement (side * .72f * m, {}, -.06f * m));
      // The low crate against the rear board is not a wall in the
      // survey. Leave a boot's length clear when the saddle is turned.
      const auto at = pit::frame (m_kit).local (stand, {});
      if (x_of (at) < -.50f * m && z_of (at) < -.25f * m)
        continue;
      if (g.walk (plan (stand))) {
        m_stand = plan (stand);
        m_side = side;
        return true;
      }
    }
    return false;
  }

  void Digger::cancel_approach () {
    m_stand.reset ();
  }

  void Digger::leave () {
    if (m_stage != Stage::mounting && m_stage != Stage::seated)
      return;
    m_keys.clear ();
    m_pressed.reset ();
    pit::end (m_sand);
    m_stage = Stage::leaving;
  }

  void Digger::advance (seconds_t dt, const Gardener& g) {
    if (!m_sand.natural)
      return;
    if (m_stand && !g.goal ()) {
      if (!g.busy () && length (plan (g.feet ()) - *m_stand) < .29f * m) {
        pit::mount (m_sand);
        m_stage = Stage::mounting;
      }
      m_stand.reset ();
    }
    const auto fraction =
      scalar_value (std::min (dt, .16f * u::s) / (1.04f * u::s)) *
      proportion[one];
    if (m_stage == Stage::mounting) {
      m_progress = std::min (1.f * proportion[one], m_progress + fraction);
      if (m_progress == 1.f * proportion[one])
        m_stage = Stage::seated;
    } else if (m_stage == Stage::leaving) {
      // The saddle can turn past a quarter turn between climbs.
      if (m_progress == 1.f * proportion[one]) {
        const auto seat = pit::seat (m_sand, m_kit);
        m_side = x_of (seat.local (g.feet (), {})) < meters_t {} ? -1 : 1;
      }
      m_progress = std::max (proportion_t {}, m_progress - fraction);
      if (m_progress == proportion_t {})
        m_stage = Stage::off;
    }
    // The last grains still have to fall after stepping off.
    pit::step (m_sand, dt);
  }

  void Digger::update (Lever lever) {
    const bool down =
      m_pressed == lever || std::ranges::any_of (m_keys, [lever] (Key k) {
        return action (k) == lever;
      });
    if (m_sand.digger.levers[int (lever)] != down)
      pit::drive (m_sand, lever, down);
  }

  void Digger::key (Key k, bool down) {
    if (down && (k == Key::Mount || k == Key::Escape)) {
      leave ();
      return;
    }
    if (m_stage != Stage::seated)
      return;
    if (auto lever = action (k)) {
      if (down)
        m_keys.insert (k);
      else
        m_keys.erase (k);
      update (*lever);
    }
  }

  void Digger::pointer (const Frame& f, float x, float y) {
    if (m_stage == Stage::seated && !m_pressed)
      pit::pointer (m_sand,
                    display_points (x),
                    display_points (y),
                    display_points (f.width),
                    display_points (f.height));
  }

  void Digger::lever (Lever lever) {
    if (m_stage == Stage::seated && !m_pressed) {
      m_pressed = lever;
      update (lever);
    }
  }

  void Digger::button (Mouse b, bool down) {
    if (m_stage != Stage::seated || b == Mouse::Middle)
      return;
    if (!down && b == Mouse::Primary && m_pressed) {
      const auto lever = *m_pressed;
      m_pressed.reset ();
      return update (lever);
    }
    pit::button (m_sand, b == Mouse::Primary, down);
  }

  void Digger::scroll (platform::wheel_travel_t ticks) {
    if (m_stage == Stage::seated)
      pit::scroll (m_sand, ticks);
  }

  Frame Digger::camera (Frame f) const {
    if (!mounted ())
      return f;
    const auto target = pit::digger_camera (
      m_sand, m_kit, (f.width / f.height) * aspect_ratio[one]);
    const auto t = smoothstep (0.f, .96f, m_progress.numerical_value_in (one));
    const auto dir = direction_value (target.forward);
    const auto centre = moved (m_kit.sand.at, displacement ({}, .44f * m, {}));
    // Interpolate around the rider, not through them. Pick the shorter
    // turn even if the walking camera was looking in the opposite direction.
    const auto yaw = [] (const Vec3& d) { return std::atan2 (d[0], -d[2]); };
    const auto angle =
      yaw (f.forward) + t * std::remainder (yaw (dir) - yaw (f.forward),
                                            2.f * std::numbers::pi_v<float>);
    const auto tilt =
      std::lerp (std::asin (f.forward[1]), std::asin (dir[1]), t);
    const auto towards = [&] (position_t eye, const Vec3& ray) {
      return std::max (.25f, dot (displacement_value (centre - eye), ray)) * m;
    };
    const auto start = towards (f.eye, f.forward);
    const auto end = towards (target.position, dir);
    const auto from = moved (f.eye, along (unit_direction (f.forward), start));
    const auto to = moved (target.position, along (target.forward, end));
    f.focus = moved (from, (to - from) * t);
    f.forward = { std::sin (angle) * std::cos (tilt),
                  std::sin (tilt),
                  -std::cos (angle) * std::cos (tilt) };
    f.right = { std::cos (angle), 0.f, std::sin (angle) };
    f.up = cross (f.right, f.forward);
    f.eye = moved (
      f.focus, along (unit_direction (-f.forward), start + (end - start) * t));
    const auto lens = radians_in (radians_t (target.field_of_view));
    f.focal = std::lerp (f.focal, .5f * f.height / std::tan (.5f * lens), t);
    return f;
  }

  void Digger::pose (const Gardener& g,
                     seconds_t time,
                     game::WalkerPose& actor,
                     game::AvatarSkeleton& body) const {
    const auto seat = pit::seat (m_sand, m_kit);
    body = pit::rider (m_sand, m_kit);
    if (m_stage != Stage::seated) {
      auto walker = game::local_walker (actor, seat.at);
      auto standing = game::pose_on_ground (
        walker, time, false, &g.ground (), seat.at, &g.obstacles ());
      body = game::pose_boarding (standing, body, m_side, m_progress, false);
    }
    actor.position = seat.at;
    actor.heading = seat.forward;
  }

  void Digger::prepare (render::Renderer& r) {
    if (!m_sand.natural)
      return;
    // Keep the settled surface on the GPU between visits. Both shadow
    // and colour use the same local mesh, even from the far side of the
    // plot. During play the moving linkage and grains stream every frame.
    if (mounted () || m_sand.digger.stroke != game::DigStroke::idle ||
        !m_sand.falling.empty () || m_sand.settling > seconds_t {}) {
      m_parked.reset ();
    } else if (!m_parked) {
      game::KalnaSite local;
      local.sand.forward = m_kit.sand.forward;
      render::DrawList dl;
      pit::draw (dl, m_sand, local, {});
      m_parked = r.create_mesh (dl);
    }
  }

  void
  Digger::draw (render::Renderer& r, render::DrawList& dl, bool casting) const {
    if (m_parked)
      r.draw_mesh (*m_parked,
                   Mat4::translation (position_value (m_kit.sand.at)));
    else if (m_sand.natural)
      pit::draw (dl, m_sand, m_kit, {}, casting);
  }

  void Digger::listen (game::Soundscape& audio, game::Sound source) const {
    if (mounted () || !m_sand.falling.empty ())
      pit::listen (audio, m_sand, source);
  }
}
