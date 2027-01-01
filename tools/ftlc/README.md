# FTLC with Metal on Apple Silicon

Run `make ftlc`, then `./build-ftlc/moppe-ftlc`. Use the usual Mac build
prerequisites plus Python 3.9 or newer. The first run fetches the pinned
Filnix fork and verifies the upstream FTLC bootstrap before running it.
The target uses its own Ninja tree and leaves `make run` unchanged.

For an external build directory, set `FTLC_BUILD` to a fresh directory
or symlink `build-ftlc` to one. Keep the executable with its build tree:
it loads `libmoppe-metal.dylib` by absolute path and reads assets from
the source checkout. For compiler development set `FTLC_ROOT` to a fork
checkout containing `build/ftlc` and `examples/moppe`. Both `mkembed`
(`a64-macos`) and the compiler defines must select the Mac target.

```sh
time make ftlc FTLC_FLAGS='-j10 --time=json'
MOPPE_CACHE_DIR="$PWD/build-ftlc/test-cache" MOPPE_OPENING=none \
  MOPPE_CLOCK=13.42 MOPPE_DAY=0 MOPPE_SEASON=summer MOPPE_WEATHER=clear \
  MOPPE_RIGA_DATE=2026-06-21 MOPPE_SCREENSHOT_FRAMES=12 \
  ./build-ftlc/moppe-ftlc --world-size 2.5 --terrain-resolution 128 \
  --window-size 640x360 --screenshot "$PWD/build-ftlc/metal.png"
```

Check for `NHAL renderer on Metal 4`, `gpu orogeny` on a fresh cache,
and a playable scene with a rider and bike. For comparison use the same
environment and arguments with `build/moppe.app/Contents/MacOS/moppe`.

## What gets compiled

Ninja builds SDL, the existing Metal device and MSL bundles with the
Apple toolchain. FTLC's Linux `--native-object` path is x86-64 only.
On macOS FTLC builds the game, SDL host and renderer in one invocation
and calls the native library through `dlopen`. The script derives call
packets from `nhal::Device`. Keep owning types on their original side;
new callbacks, optional values and strings need explicit handling.
The two libraries must agree on the layout of descriptors and borrowed
views. Recheck the scene after changing either toolchain.

This is a development build. It uses portable platform code and scalar
Box3D instead of Apple SDK headers and NEON intrinsics. The default cache
is `~/.cache/moppe`. Apple speech, the Apple secure WebSocket relay and
Mac-specific keyboard shortcuts are absent. The fork's compatibility
patches apply only to build-local source copies. In particular the
mp-units patch relaxes projection constraints and omits some conversion
overloads. Check changes with Clang before shipping.

## Where rebuild time goes

On Temple (M2 Pro, ten jobs), three uncached FTLC `-O3` rebuilds took
8.49, 8.52 and 8.61 seconds. Apple Clang `RelWithDebInfo` took 121.46
seconds with SDL, Metal and shaders already built in both cases. Clang
also includes debug info and bundles assets. FTLC `-O0` took 6.65 seconds.
FTLC rebuilds the whole program even for one changed file; Clang took
2.83 seconds for `host.cc` and 7.19 for `game_step.cc`.

In a separate instrumented run, parsing and semantic analysis took
5.22 of 8.57 seconds. Timing `Parser::run` at translation-unit boundaries
and joining the compiler's unit order to Clang dependency scans attributed
4.89 seconds to the 368 of 457 sources including mp-units. This includes
other work in those files and charges shared headers to their first user.
It does not isolate the cost of mp-units. The next targets are reusing
parsed declarations and template instantiations between edits, then
avoiding code generation for unchanged functions on arm64.
