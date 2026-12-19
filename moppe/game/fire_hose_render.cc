#include <moppe/game/rescue_equipment_render.hh>

#include <moppe/game/fire_hose.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/tube.hh>
#include <moppe/spatial/geometry.hh>

#include <array>
#include <cmath>

namespace moppe::game {
  using spatial::moved;

  void
  draw_fire_hose (render::DrawList& dl, const FireHose& hose, bool spraying) {
    constexpr auto node_count = FireHose::node_count;
    // Slightly fuller diameter under water pressure.
    const meters_t hose_r = spraying ? 0.042f * u::m : FireHose::radius;
    // Hi-vis Nordic forestry attack hose (vivid yellow jacket) with gleaming
    // brass Storz couplings at reel, mid-span, and nozzle end.
    const DisplayColor hose_yellow (0.95f, 0.78f, 0.10f);
    const DisplayColor brass (0.86f, 0.68f, 0.24f);

    render::DrawState solid;
    solid.cull = false;
    dl.state (solid);
    dl.lit (true);
    dl.fogged (true);
    dl.material (0.05f * proportion[one],
                 0.62f * proportion[one],
                 0.12f * proportion[one],
                 0.0f * proportion[one]);
    dl.color (hose_yellow);

    // Gentle Laplacian smoothing on a render copy eliminates polygonal elbows
    // while keeping both endpoints pinned cleanly to the reel and nozzle.
    std::array<position_t, node_count> smooth = hose.nodes ();
    for (int pass = 0; pass < 2; ++pass) {
      std::array<position_t, node_count> next_s = smooth;
      for (std::size_t i = 1; i + 1 < node_count; ++i) {
        const displacement_t avg =
          quantity_cast<isq::displacement> (smooth[i - 1] - smooth[i]) * 0.25f +
          quantity_cast<isq::displacement> (smooth[i + 1] - smooth[i]) * 0.25f;
        next_s[i] = moved (smooth[i], avg);
      }
      smooth = next_s;
    }

    render::cord (dl, { hose_r, 8 }, smooth.size (), [&] (std::size_t i) {
      return displacement_t (smooth[i] - position_t {});
    });

    // Brass Storz couplings at the reel, middle splice, and nozzle tail.
    dl.material (0.90f * proportion[one],
                 0.26f * proportion[one],
                 0.35f * proportion[one],
                 0.0f * proportion[one]);
    dl.begin (render::Prim::Triangles);
    dl.color (brass);
    const std::size_t mid = node_count / 2;
    for (const std::size_t idx : { std::size_t { 0 }, mid, node_count - 1 }) {
      const position_t c = smooth[idx];
      const auto& a = smooth[idx ? idx - 1 : idx];
      const auto& b = smooth[idx + 1 < node_count ? idx + 1 : idx];
      const displacement_t delta = b - a;
      const auto t = delta.magnitude () > .001f * u::m
                       ? direction_of (delta)
                       : unit_direction (Vec3 (0, 0, 1));
      render::tube (dl,
                    moved (c, along (t, -0.07f * u::m)),
                    moved (c, along (t, 0.07f * u::m)),
                    hose_r * 1.38f,
                    10);
    }
    dl.end ();
    dl.plain ();
    dl.state (render::DrawState ());
  }

  void draw_fire_nozzle (render::DrawList& dl,
                         const position_t& grip,
                         const direction_t& aim,
                         bool spraying) {
    const auto [barrel_axis, tail, right, up, nozzle] = hand_nozzle (grip, aim);
    const auto [tip, fwd] = nozzle;
    const position_t body_mid = moved (barrel_axis, along (fwd, 0.14f * u::m));
    const position_t bumper_start =
      moved (barrel_axis, along (fwd, 0.24f * u::m));

    const DisplayColor brass (0.88f, 0.70f, 0.24f);
    const DisplayColor dark_metal (0.16f, 0.18f, 0.21f);
    const DisplayColor red_bumper (0.86f, 0.14f, 0.10f);
    const DisplayColor chrome (0.86f, 0.88f, 0.92f);

    render::DrawState solid;
    solid.cull = false;
    dl.state (solid);
    dl.lit (true);
    dl.fogged (true);

    // 1. Gleaming brass Storz inlet coupling behind the hand.
    dl.material (0.90f * proportion[one],
                 0.24f * proportion[one],
                 0.35f * proportion[one],
                 0.0f * proportion[one]);
    dl.begin (render::Prim::Triangles);
    dl.color (brass);
    render::tube (dl,
                  moved (tail, along (fwd, -0.04f * u::m)),
                  moved (tail, along (fwd, 0.05f * u::m)),
                  { 0.052f * u::m, 0.050f * u::m, 10, render::Caps::both });
    dl.end ();

    // 2. Dark anodized aluminum branchpipe body + ergonomic pistol grip.
    dl.material (0.65f * proportion[one],
                 0.36f * proportion[one],
                 0.25f * proportion[one],
                 0.0f * proportion[one]);
    dl.begin (render::Prim::Triangles);
    dl.color (dark_metal);
    render::tube (dl,
                  tail,
                  body_mid,
                  { 0.044f * u::m, 0.048f * u::m, 10, render::Caps::end });
    render::tube (dl,
                  body_mid,
                  bumper_start,
                  { 0.048f * u::m, 0.058f * u::m, 10, render::Caps::none });
    // Pistol grip extending down through the right hand.
    render::tube (
      dl,
      moved (barrel_axis, along (fwd, 0.01f * u::m)),
      moved (grip, along (up, -0.07f * u::m) + along (fwd, -0.02f * u::m)),
      { 0.024f * u::m, 0.021f * u::m, 8, render::Caps::both });
    dl.end ();

    // 3. Flared red rubber protective nozzle bumper & jet ring.
    dl.material (0.05f * proportion[one],
                 0.60f * proportion[one],
                 0.18f * proportion[one],
                 0.0f * proportion[one]);
    dl.begin (render::Prim::Triangles);
    dl.color (red_bumper);
    render::tube (dl,
                  bumper_start,
                  tip,
                  { 0.062f * u::m, 0.072f * u::m, 12, render::Caps::both });
    dl.end ();

    // 4. Chrome top shut-off bail lever (pulled back open when spraying).
    dl.material (0.92f * proportion[one],
                 0.18f * proportion[one],
                 0.40f * proportion[one],
                 0.0f * proportion[one]);
    dl.begin (render::Prim::Triangles);
    dl.color (chrome);
    const position_t pivot = moved (
      barrel_axis, along (up, 0.055f * u::m) + along (fwd, 0.04f * u::m));
    const position_t lever_end =
      spraying
        ? moved (pivot, along (up, 0.055f * u::m) + along (fwd, -0.09f * u::m))
        : moved (pivot, along (up, 0.035f * u::m) + along (fwd, 0.09f * u::m));
    for (const scale_factor_t side_s :
         { -1.0f * scale_factor[one], 1.0f * scale_factor[one] }) {
      const displacement_t lat =
        along (right, side_s.numerical_value_in (one) * 0.044f * u::m);
      render::tube (
        dl, moved (pivot, lat), moved (lever_end, lat), 0.008f * u::m, 6);
    }
    render::tube (dl,
                  moved (lever_end, along (right, -0.048f * u::m)),
                  moved (lever_end, along (right, 0.048f * u::m)),
                  0.011f * u::m,
                  6);
    dl.end ();

    dl.plain ();
    dl.state (render::DrawState ());
  }
}
