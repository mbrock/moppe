# Box3D (vendored)

Erin Catto's 3D physics engine, MIT licensed (see `LICENSE`).

- Upstream: https://github.com/erincatto/box3d
- Commit: 804557eb957ae77454c33f09b34a23bd4ffb0708 (2026-12-15,
  "Hit event velocities (#264)")
- Contents: `include/` and the library sources of `src/` only. The upstream
  CMake files, samples, tests, benchmarks, and `extern/` are not vendored; the
  `box3d` target is defined in moppe's top-level `CMakeLists.txt`.

To update: replace `include/` and `src/*.{c,h,inl}` from a newer upstream
checkout, removing obsolete files, and record the new commit here.
