#include <moppe/nhal/presentation.hh>
#include <moppe/nhal/table.hh>
#include <moppe/render/viewport.hh>

#include <tests/test.hh>

#include <limits>

namespace {
  using moppe::render::fit_viewport;
  using moppe::render::Viewport;

  // Sixteen wide for every nine high.
  constexpr moppe::aspect_ratio_t wide =
    16.0f / 9.0f * moppe::aspect_ratio[mp_units::one];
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
