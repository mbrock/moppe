#include <moppe/nhal/presentation.hh>
#include <moppe/nhal/table.hh>
#include <moppe/platform/sdl/window_size.hh>
#include <moppe/render/viewport.hh>
#include <moppe/renderer/core/frustum.hh>
#include <moppe/renderer/core/mesh_bounds.hh>
#include <moppe/renderer/world/water_bounds.hh>

#include <tests/test.hh>

#include <array>
#include <limits>
#include <vector>

namespace {
  using moppe::render::fit_viewport;
  using moppe::render::Viewport;

  // Sixteen wide for every nine high.
  constexpr moppe::aspect_ratio_t wide =
    16.0f / 9.0f * moppe::aspect_ratio[mp_units::one];
}

MOPPE_TEST (mesh_culling_uses_the_zero_to_w_depth_interval) {
  using namespace moppe;
  const auto eye = Mat4::perspective_reversed (90 * u::deg, 1, 1, 100);
  const auto sun = Mat4::ortho (-10, 10, -10, 10, 1, 100);
  const nhal::core::MeshBounds box { {}, displacement (Vec3 (.5f, .5f, .5f)) };
  for (const Mat4& clip : { eye, sun }) {
    const auto at = [&] (float depth) {
      return box.visible (clip * Mat4::translation (Vec3 (0, 0, -depth)));
    };
    MOPPE_CHECK (!at (0));
    MOPPE_CHECK (at (.75f));
    MOPPE_CHECK (at (93));
    MOPPE_CHECK (at (100.25f));
    MOPPE_CHECK (!at (101));
  }
}

MOPPE_TEST (a_rigid_mesh_must_span_one_output_pixel_on_either_axis) {
  using namespace moppe;
  const auto eye = Mat4::perspective_reversed (90 * u::deg, 2, .1f, 45000);
  const auto view = eye * Mat4::translation (Vec3 (0, 0, -10000));
  const Viewport output { 0, 0, 2000, 1000 };
  const nhal::core::MeshBounds car { {}, displacement (Vec3 (1, 1, 3)) };
  MOPPE_CHECK (car.visible (view));
  MOPPE_CHECK (!car.visible (view, output));
  MOPPE_CHECK (car.visible (view, { 0, 0, 4000, 2000 }));
  MOPPE_CHECK (car.visible (eye, output));
  // Tall, wide, or nearly end-on at the edge of the view.
  for (const auto& half :
       { Vec3 (1, 12, 1), Vec3 (12, 1, 1), Vec3 (1, 1, 12) }) {
    const nhal::core::MeshBounds box { position (Vec3 (19990, 0, 0)),
                                       displacement (half) };
    MOPPE_CHECK (box.visible (view, output));
  }
  const auto zoom = Mat4::perspective_reversed (6 * u::deg, 2, .1f, 45000);
  MOPPE_CHECK (
    car.visible (zoom * Mat4::translation (Vec3 (0, 0, -10000)), output));
}

MOPPE_TEST (a_plan_frustum_admits_a_patch_at_any_screen_visible_height) {
  using namespace moppe;
  using nhal::core::PlanFrustum;
  const auto lens = Mat4::perspective_reversed (90 * u::deg, 1, .1f, 45000);
  const PlanFrustum level (lens);
  const auto m = 1.f * u::m;
  MOPPE_CHECK (!level.admits (0 * m, 5 * m, m, m));
  MOPPE_CHECK (!level.admits (15 * m, -10 * m, m, m));
  MOPPE_CHECK (level.admits (15 * m, -10 * m, 3 * m, 3 * m));

  // Looking straight down, a sheet far enough below the camera can
  // fill the view from either side. A rolled, pitched frustum usually
  // still rules out some columns of world space.
  for (const auto pitch : { -90, -70, -24, 0, 27, 85 })
    for (const auto roll : { 0, 16, 50, 90 }) {
      const auto pose = Mat4::rotation (pitch * u::deg, Vec3 (1, 0, 0)) *
                        Mat4::rotation (roll * u::deg, Vec3 (0, 0, 1));
      const auto view = Mat4::rotation (-roll * u::deg, Vec3 (0, 0, 1)) *
                        Mat4::rotation (-pitch * u::deg, Vec3 (1, 0, 0));
      const PlanFrustum frustum (lens * view);
      for (int x : { -10, -5, 0, 5, 10 })
        for (int y : { -10, -5, 0, 5, 10 }) {
          const auto pt = pose.transform_vector (Vec3 (x, y, -10));
          MOPPE_CHECK (frustum.admits (pt[0] * m, pt[2] * m, {}, {}));
        }
    }
}

MOPPE_TEST (water_bounds_include_shared_edges_and_the_coarse_shore_clamp) {
  using namespace moppe;
  using namespace nhal::world;
  constexpr int side = render::terrain_patch_cells;
  constexpr int width = 4 * side, height = 3 * side;
  std::vector<SheetTexel> sheet (width * height, { 10.f, 0.f });
  sheet[0] = { 34.f, 0.f };
  sheet[width * side + side + 1] = { 19.f, 1.f };
  // A corner on the east edge of the first patch can be lowered
  // to a wet sample eight cells beyond it by coarse-shore-level.
  sheet[width * 7 + side + 8] = { -15.f, 0.f };
  const auto ranges = sheet_ranges (sheet, width, height);
  MOPPE_CHECK (ranges.size () == 12);
  for (int i = 0; i < 12; ++i) {
    const bool seam = i == 0 || i == 3 || i == 8 || i == 11;
    const bool shared = i == 1 || i == 5;
    const auto top = (seam ? 34.f : shared ? 19.f : 10.f) * u::m;
    const auto bottom = (i % 4 == 3 ? 10.f : -15.f) * u::m;
    MOPPE_CHECK (ranges[i].high == terrain::surface_elevation_point (top));
    MOPPE_CHECK (ranges[i].low == terrain::surface_elevation_point (bottom));
  }
}

MOPPE_TEST (unknown_water_extents_preserve_direct_drawing) {
  using namespace moppe;
  using namespace nhal::world;
  constexpr int side = render::terrain_patch_cells;
  std::array<SheetTexel, side * side> sheet {};
  MOPPE_CHECK (sheet_ranges (sheet, side, side).size () == 1);
  MOPPE_CHECK (sheet_ranges (sheet, side / 2, side * 2).empty ());
  MOPPE_CHECK (sheet_ranges (sheet, side, side * 2).empty ());
  sheet.back ()[1] = 1.01f;
  MOPPE_CHECK (sheet_ranges (sheet, side, side).empty ());
  sheet.back () = { std::numeric_limits<float>::quiet_NaN (), 0 };
  MOPPE_CHECK (sheet_ranges (sheet, side, side).empty ());
}

MOPPE_TEST (the_point_grid_follows_display_moves_and_not_a_scene_scale) {
  using namespace moppe;
  using platform::sdl::drawable;
  using render::px_per_pt;
  const auto screen = [] (render::DisplayScale dpr) {
    return platform::sdl::WindowSize { 843, 389, 0, 0, dpr };
  };
  const auto two = 2.f * px_per_pt;
  const auto initial = drawable (screen (3.f * px_per_pt), two);
  MOPPE_CHECK (initial.width == 1686 && initial.height == 778);
  const auto device = initial.magnification (1686);
  for (const render::DisplayScale dpr : { 1.f * px_per_pt,
                                          1.25f * px_per_pt,
                                          1.5f * px_per_pt,
                                          two,
                                          2.5f * px_per_pt,
                                          3.f * px_per_pt }) {
    const auto now = drawable (screen (dpr), two, device);
    MOPPE_CHECK (now.density == std::min (two, dpr));
    MOPPE_CHECK (render::point_extent (now.width, now.density) == 843);
    MOPPE_CHECK (render::point_extent (now.height, now.density) == 389);
  }
  const auto same =
    drawable ({ 1686, 778, 1686, 778, 1.f * px_per_pt }, two, device);
  MOPPE_CHECK (same.width == initial.width && same.height == initial.height);
  MOPPE_CHECK (render::point_extent (same.width, same.density) == 1686);
}

MOPPE_TEST (a_device_can_choose_its_own_surface_and_keep_window_points) {
  using namespace moppe;
  using platform::sdl::drawable;
  using render::px_per_pt;
  const auto one_x = 1.f * px_per_pt;
  const auto first = drawable ({ 1920, 1080, 1920, 1080, one_x }, {});
  const auto second =
    drawable ({ 1280, 720, 1280, 720, one_x }, {}, first.magnification (3840));
  MOPPE_CHECK (second.width == 2560 && second.height == 1440);
  MOPPE_CHECK (render::point_extent (second.width, second.density) == 1280);
  const auto hidden =
    drawable ({ 0,
                0,
                0,
                0,
                render::valid_density (
                  std::numeric_limits<float>::quiet_NaN () * px_per_pt) },
              {});
  MOPPE_CHECK (hidden.width == 1 && hidden.height == 1);
  MOPPE_CHECK (hidden.density == one_x);
}

MOPPE_TEST (viewport_centres_the_play_area_without_rendering_the_sides) {
  const Viewport view = fit_viewport (6016, 1692, wide);
  MOPPE_CHECK (view.x == 1504);
  MOPPE_CHECK (view.y == 0);
  MOPPE_CHECK (view.width == 3008);
  MOPPE_CHECK (view.height == 1692);

  // An odd leftover pixel goes to the right, not into the image or its
  // pointer coordinates; resizing does not change the content's scale.
  const Viewport odd = fit_viewport (6017, 1692, wide);
  MOPPE_CHECK (odd.x == 1504);
  MOPPE_CHECK (odd.x + odd.width == 4512);
  MOPPE_CHECK (odd.height == 1692);
}

MOPPE_TEST (viewport_keeps_narrower_surfaces_whole) {
  for (const Viewport surface : { Viewport { 0, 0, 1920, 1080 },
                                  Viewport { 0, 0, 1920, 1200 },
                                  Viewport { 0, 0, 1024, 768 },
                                  Viewport { 0, 0, 1080, 1920 },
                                  Viewport { 0, 0, 0, 1080 },
                                  Viewport { 0, 0, 1920, 0 } }) {
    const Viewport view = fit_viewport (surface.width, surface.height, wide);
    MOPPE_CHECK (view.x == 0 && view.y == 0);
    MOPPE_CHECK (view.width == surface.width);
    MOPPE_CHECK (view.height == surface.height);
  }
}

MOPPE_TEST (viewport_can_return_to_full_width) {
  const Viewport view =
    fit_viewport (6016, 1692, 0.0f * moppe::aspect_ratio[mp_units::one]);
  MOPPE_CHECK (view.x == 0 && view.y == 0);
  MOPPE_CHECK (view.width == 6016);
  MOPPE_CHECK (view.height == 1692);
}

MOPPE_TEST (viewport_and_nhal_arena_table_clock_guard_edge_cases) {
  const moppe::aspect_ratio_t nan_aspect =
    std::numeric_limits<float>::quiet_NaN () *
    moppe::aspect_ratio[mp_units::one];
  const Viewport safe = fit_viewport (2560, 1080, nan_aspect);
  MOPPE_CHECK (safe.x == 0 && safe.y == 0 && safe.width == 2560 &&
               safe.height == 1080);

  std::byte storage[512] {};
  moppe::nhal::Arena arena { storage, 0x1000, sizeof (storage), 0 };
  MOPPE_CHECK (arena.fits (16, 1));
  (void)arena.allocate (1, 1);
  // Non-power-of-two alignment rounds up to next power of two (24 -> 32).
  MOPPE_CHECK (arena.fits (16, 24));
  const moppe::nhal::Transient slice = arena.allocate (16, 24);
  MOPPE_CHECK ((slice.gpu_address & 31u) == 0u);
  // Huge alignment beyond 2^63 must not overflow or fit.
  MOPPE_CHECK (!arena.fits (16, (std::uint64_t { 1 } << 63) + 1));
  MOPPE_CHECK (!arena.fits (sizeof (storage), 256));

  moppe::nhal::Table<int> table;
  const auto h1 = table.insert<moppe::nhal::Buffer> (42);
  MOPPE_CHECK (table[h1] == 42);
  MOPPE_CHECK (table.take (h1) == 42);
  const auto h2 = table.insert<moppe::nhal::Buffer> (99);
  MOPPE_CHECK (h2.index == h1.index && h2.generation != h1.generation);
  bool threw = false;
  try {
    (void)table[h1];
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  MOPPE_CHECK (threw);

  moppe::nhal::PresentationClock clock;
  clock.set_refresh (std::numeric_limits<double>::quiet_NaN ());
  clock.presented (1, std::numeric_limits<double>::quiet_NaN ());
  const auto pred = clock.predict (2, 1.0);
  MOPPE_CHECK (!pred.predicted && pred.refresh_seconds == 0.0);
}

MOPPE_TEST (presentation_observations_distinguish_holes_from_predictions) {
  moppe::nhal::PresentationClock clock;
  MOPPE_CHECK (!clock.observed (1));
  for (std::uint64_t i = 1; i <= 50; ++i)
    if (i != 35)
      clock.presented (i, double (i) / 60);
  MOPPE_CHECK (!clock.observed (1));
  MOPPE_CHECK (clock.observed (34) == 34.0 / 60);
  MOPPE_CHECK (!clock.observed (35));
  MOPPE_CHECK (clock.observed (50) == 50.0 / 60);
  MOPPE_CHECK (!clock.observed (51));
}

MOPPE_TEST (a_reduced_ultrawide_drawable_preserves_the_logical_view) {
  using namespace moppe;
  using namespace platform::sdl;
  const WindowSize screen { 3840, 1080, 7680, 2160, 2.f * render::px_per_pt };
  const auto native = drawable (screen, {});
  const auto small = drawable (screen, reduced_density (screen));
  const auto large_view = fit_viewport (native.width, native.height, wide);
  const auto small_view = fit_viewport (small.width, small.height, wide);
  MOPPE_CHECK (large_view.width == 3840 && large_view.height == 2160);
  MOPPE_CHECK (small_view.width == 1920 && small_view.height == 1080);
  MOPPE_CHECK (render::point_extent (large_view.width, native.density) ==
               render::point_extent (small_view.width, small.density));
  MOPPE_CHECK (render::point_extent (large_view.x, native.density) ==
               render::point_extent (small_view.x, small.density));

  // Never inflate a small window, or lose the native density after moving.
  const WindowSize small_window { 800, 500, 1600, 1000, screen.density };
  const auto back = drawable (small_window, reduced_density (small_window));
  MOPPE_CHECK (back.width == 1600 && back.height == 1000);
  MOPPE_CHECK (back.density == screen.density);
}
