# Fast Moppe builds with FTLC

On Apple Silicon and x86-64 Linux, run `make ftlc` in a terminal to
[tune a running game](../../docs/ftlc-live.md). `make ftlc FTLC_LIVE=0`
builds an optimized game with native units and FTLC's disk cache. That
remains the default with redirected stdin or explicit compiler flags.
For repeated checks or fresh launches, keep an edit session open:

```sh
make ftlc FTLC_EDIT=moppe/game/game_step.cc
```

Save the file for a type check. Type `build` in the same terminal to
rebuild the game, `check` to repeat a check or `quit` to free the memory.
Run the result from the checkout in another terminal:

```sh
./build-ftlc/moppe-ftlc             # macOS, Metal 4
./build-ftlc/ftlc-linux/moppe-ftlc  # Linux, Vulkan
```

Use the [usual prerequisites](../../README.md#build-and-run) plus Python
3.9 or newer. Enter `nix develop` on Linux. The first run configures a
separate Ninja tree, fetches the pinned Filnix fork, verifies its upstream
bootstrap and builds the compiler and shaders. Allow a few minutes.
`make run` and the ordinary Clang build are unchanged.

## Change the running game

Use a live session instead of `FTLC_EDIT` when you want to keep playing
in the same world while you change a function. In the first terminal:

```sh
make ftlc
```

Wait for `Live host ready`, then run the path it prints in another
terminal from this checkout:

```sh
./build-ftlc/moppe-live             # macOS, Metal 4
./build-ftlc/ftlc-linux/moppe-live  # Linux, Vulkan
```

For example, change the lifetime of chimney smoke in `game_step.cc`
from `3.2f * u::s` to `8.f * u::s`. Save the file. The first terminal
reports when FTLC publishes a revision. The game reports when it applies
it between frames. New wisps get the new lifetime. Existing wisps keep
theirs. Try `8.f * u::m` to see a type error without stopping play, then
undo the edit. Type `quit` in the first terminal when you're done.

This experimental mode uses `-O0`. `FTLC_LIVE=.` selects the whole project
explicitly, including in scripts. Use a directory or header to narrow it.
For repeated logic changes to one file, `FTLC_LIVE=moppe/game/game_step.cc`
keeps a parser checkpoint after that file's includes. Project mode can
reuse the checked program for numeric edits across files, but can take
seconds to recheck a more general edit.

FTLC keeps the startup executable, recompiles changed bodies, users
of changed compile-time values and any helpers they newly reach, and links
a small module. It doesn't restart the game or migrate objects. Changes
to declarations, templates, local statics or exception handling can require
restarting **both** processes. Old code stays mapped until the game exits.
The [compiler example](https://github.com/mbrock/ftlc/tree/experiment/live-link/examples/live)
explains the protocol and includes a standalone terminal demo.

On a six-core virtual Apple M6, the median of 12 changes to `game_step.cc`
was 577 ms to rebuild a warm `FTLC_EDIT` executable and 86 ms to publish a
live revision (99 ms including detection). The first live build took 2.47 s.
These timings exclude waiting for the game to draw the result.

## What a save checks

A check sees only the focused file and its headers. Use `build` to refresh
generated inputs and check the whole program. The first check and first
build each parse their inputs once. FTLC keeps those two snapshots in
memory, so allow several GB. Each request runs in a private process. A bad
edit leaves the checkpoint intact. A build also reuses machine code from
the first successful build and resolves its addresses again.

Select a `.cc` or `.cpp` in the game target. The six files in the fork's
`examples/moppe/moppe.patch` need private source copies and cannot be the
focus. Changes to headers, other inputs or the include block can require
a fresh parse. Unsupported edits fall back to an ordinary compile. Restart
to change focus or flags. Edit builds default to `-O0`; add
`FTLC_FLAGS=-O3` to optimize them.

On macOS, `make ftlc FTLC_NATIVE=0` selects the original compiler with
patched mp-units for comparison. Edit sessions always use native units.
Time a full rebuild with `FTLC_NOCACHE=1 make ftlc FTLC_FLAGS='--time=json'`.

## How FTLC handles quantities

The [fork's development library](https://github.com/mbrock/ftlc/tree/experiment/moppe-native-units/examples/moppe)
supplies Moppe's existing `mp-units/` includes. A compiler builtin combines
ten checked dimension exponents. Compact C++ types carry scales, named
kinds, vector axes and point origins. The game still declares its own
quantities and stores just their values. The replacement needs no changes
to the game's quantity declarations or arithmetic.

FTLC loads standard library declarations on demand and recognizes common
template patterns directly. The [0.6.1 libraries](https://github.com/rysana-os/ftlc/blob/0.6.1/docs/ftl-libraries.md)
also show how to pair a small C++ library with a few builtins. We use that
design on the Filnix fork, which has the native Linux object writer and
vector support Moppe needs. The development header ships with the fork,
outside the compiler's standard library image.

Two alternatives fell short. The [SI plugin](https://github.com/mbrock/ftlc/blob/filnix-patches/plugins/si/si.cpp)
uses one `double` and six exponents. That loses vector representations,
coordinate origins and the difference between a grade and a probability.
Keeping patched mp-units and [reducing products and quotients in FTLC](https://github.com/mbrock/ftlc/commit/482d43eabd62e5dade2cad5fd2ce2d0891b95b1f)
preserves more of the library, but saved only about 2% on a Linux build.

Use native units for the edit loop. The replacement covers the parts of
mp-units Moppe uses. It leaves out arbitrary fractional powers, external
adapters and general origin conversions. Keep development caches separate:
compiler-generated type names can differ. Check new quantity code with
Clang and upstream mp-units. The fork documents a differential test and
Linux test-suite and world-fingerprint builds.

## Checking the Metal build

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

## Platform differences

Linux uses FTLC's `--native-object` to produce one ELF object from the
offline game and bundled C libraries. The system compiler driver links
it with SDL3 and Vulkan. The optional login service is absent.

On macOS Ninja builds SDL, the existing Metal device and MSL bundles
with the Apple toolchain. FTLC builds the game, SDL host and renderer
and calls the native library through `dlopen`. The script derives call
packets from `nhal::Device`. Keep owning types on their original side;
new callbacks, optional values and strings need explicit handling.
The two libraries must agree on the layout of descriptors and borrowed
views. Recheck the scene after changing either toolchain.

The Mac development build uses portable platform code and scalar
Box3D instead of Apple SDK headers and NEON intrinsics. The default cache
is `~/.cache/moppe`. Apple speech, the Apple secure WebSocket relay and
Mac-specific keyboard shortcuts are absent. The original Mac build's
mp-units patch relaxes projection constraints and omits some conversion
overloads. All compatibility patches apply to build-local copies only.

## Where rebuild time goes

With shaders and native dependencies ready, these are median uncached
`-O3` compile and link times. Each pair used the same compiler, flags and
sources, changing only the units headers. The Linux orb used eight jobs
and four pairs, the virtual Apple M6 six jobs and three pairs.

| Target | Patched mp-units | Native units | Parsing and semantics alone |
| --- | ---: | ---: | ---: |
| Linux, 460 sources | 17.81 s | 11.71 s | 12.64 → 6.78 s |
| Mac, 457 sources | 5.50 s | 4.05 s | 3.06 → 1.65 s |

The gap is largest in units-heavy files. In standalone Linux checks
(`-j1 -fsyntax-only`, one warmup, median of five alternating pairs), the
quantity registry alone fell from 349 to 14 ms, `route_graph.cc` from
707 to 179 ms, `trailhead_base_render.cc` from 875 to 227 ms and
`game_step.cc` from 1,100 to 372 ms. The renderer control, `frames.cc`,
stayed at 67–68 ms. Whole builds share headers, so these times don't add.

After the first build, four edits to `game_step.cc` changed a number, a
conditional, several lines and a string. The times below include save
detection for successful checks and preparation and linking for `build`.

| Target | Save, `-O0` | First `-O0` build | Warm `-O0` | Warm `-O3` |
| --- | ---: | ---: | ---: | ---: |
| Linux | 130–199 ms | 10.48 s | 2.17–2.23 s | 3.58–3.87 s |
| Mac | 41–54 ms | 2.66 s | 0.56 s | 1.19 s |

The edited outputs matched fresh compiles with the same input order and
`--c-first`. The Linux game rendered on lavapipe. The virtual Mac could
build executables but could not render Metal 4.

### Temple, Apple M2 Pro

On the physical Mac, a ten-job `-O3` compile took 5.63 s with the new
default and 8.18 s with `FTLC_NATIVE=0`. Parsing fell from 5.21 to 2.73 s.
This pair compares both the compiler and the headers. With the cache on,
an unchanged `make ftlc` took 0.22 s and reproduced the same executable.

In an `-O0` session, a change to `game_step.cc` checked in 77 ms and
rebuilt in 0.94 s. The edited code ran on Metal 4. Starting from separate
empty caches, the native and previous optimized builds generated identical
world files. The 1280×720 captures had a structural similarity of 0.999967.

### Earlier Mac baseline

On Temple (M2 Pro, ten jobs), three uncached FTLC `-O3` rebuilds took
8.49, 8.52 and 8.61 seconds. Apple Clang `RelWithDebInfo` took 121.46
seconds with SDL, Metal and shaders already built in both cases. Clang
also includes debug info and bundles assets. FTLC `-O0` took 6.65 seconds.
That version of FTLC rebuilt the whole program for one changed file;
Clang took 2.83 seconds for `host.cc` and 7.19 for `game_step.cc`.

In a separate instrumented run, parsing and semantic analysis took
5.22 of 8.57 seconds. Timing `Parser::run` at translation-unit boundaries
and joining the compiler's unit order to Clang dependency scans attributed
4.89 seconds to the 368 of 457 sources including mp-units. This includes
other work in those files and charges shared headers to their first user.
The matched header comparisons above isolate the effect of replacing it.
