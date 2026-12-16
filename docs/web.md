# The game in the browser

Moppe runs in a browser as WebAssembly drawing through WebGPU. It is the
whole game and the one renderer: the SDL host (`moppe/platform/sdl/`) built
by Emscripten, whose window is the page's canvas, and the NHAL renderer on
its WebGPU device (`moppe/nhal/webgpu/`, docs/nhal.md), with `world.lisp`
lowered to WGSL by luv-shaderc. Nothing in the game or its shaders is
written again for the web.

It is published at <https://moppe.swa.sh> and at
<https://mbrock.github.io/moppe/play/>, both built from `master` as it moves
(below).

## Build and run

Emscripten and Bun, once (`brew install emscripten bun` on the Mac), and
luv-shaderc on `PATH` or Nix to fetch the pinned one. Then:

```sh
make web-serve
```

and open <http://localhost:8080>. `make web` only builds: it bakes the
page's land with the native baker (`tools/bake-land 1024 play 123`, into
`build-web/land-cache/`, which keeps every land baked), puts that one land
alone in `build-web/lands/`, configures `build-web/` with `emcmake cmake`,
and builds the `moppe` target into `build-web/moppe.html` with its `.js`,
`.wasm`, and `.data` (the textures, the faces, the opening, and the land:
13 MB, 7.5 compressed). The face is cut down for the page to what the
game draws (`tools/subset-font`: Latin, its punctuation, and its
kerning, 83 KB a face where each whole is 140 KB), by `pyftsubset` from
PATH or from Nix; without either the page carries the whole faces. Beside
them, `moppe-refine-worker.js` and `.wasm` handle fine terrain and
structure lighting. The six files are the whole page. A static server
can serve them all. Enable compression on the `.data` file too.

The page's address carries the command line and the development switches:

```text
http://localhost:8080/?args=--graphics-quality+low&MOPPE_WEATHER=mist
```

`args` is split at spaces into the program's arguments, and every
`MOPPE_...` parameter becomes an environment variable, so
`MOPPE_FPS_REPORT=1`, `MOPPE_NHAL_TIMINGS=1`, `MOPPE_HUD=debug`,
`MOPPE_DEMO=1`, and the rest work as on the desktop, reporting to the
browser's console.

## What the browser needs

WebGPU with the `float32-filterable` feature, which the terrain's height
and water textures are filtered through; the page says so when it is
missing. `timestamp-query` is used for pass timings where offered. Beyond
that, WebAssembly with exceptions and SIMD.

It has been run in Chromium on macOS (Dawn on Metal) and in Chrome 151 on
Linux (Dawn on Vulkan, started with `--enable-unsafe-webgpu
--enable-features=Vulkan`); Safari and Firefox have not been tried. On an
RX 6600 under Linux, in a 950x1045 window, the default world holds the
display's 60 frames a second with about 7 ms of GPU time a frame, and is
ready to play about ten seconds after loading begins.

## One thread

The page runs the game on one thread. Shared memory would require a
cross-origin isolated page. Instead the game sends independent pieces
of work to Web Workers with their own memory. No extra response headers
are needed on GitHub Pages.

The SDL host and the game use the same
[thread switch](../moppe/platform/threads.hh). On a single-threaded page
the game publishes an initial relief of the requested seed before
`platform::async` runs the builder a few turns later. The map can stand
still during that synchronous build. The activation coroutine resumes
between frames for the village plan and uploads. The page computes this
plan inline while native hosts can overlap it with the crossings.
`parallel_for` and the generators find one hardware thread and start none.

The same worker program has two uses. At arrival
[`StructureShading`](../moppe/game/structure_shading.cc) lends up to
four workers the opaque triangles of each landmark and a range of
surface samples. Every ray can hit the entire building, even when the
large depot is split four ways. Workers send back one byte per sample.
The page rejects partial and duplicate replies. Only a complete bake
can update a cache entry or the mesh. The page installs the buildings
in order and keeps showing the terrain. During play a single worker
lights the new stonework when a summit changes height.

Use `?MOPPE_SHADE_WORKERS=0` for the local path. It can stall the
display for several seconds at the depot. The page also uses that
path for unfinished structures if a worker fails to reply within
eight seconds. Add `&MOPPE_SHADE_REPORT=1` to print the vertex count,
darkness hash and reply count for each bake. The hashes in the same
world should match with zero, one and four workers.

The other job is fine terrain. A world whose
samples lie more than 3 m apart (the page's 1024-sample 10 km world, and
every larger one) refines 625 m tiles to a quarter of their spacing around
the player as it moves (`moppe/terrain/fine_terrain_cache.*`), and a tile
takes about a tenth of a second of WebAssembly. So the page starts up to four Web
Workers (`moppe-refine-worker.js`), sends each the coarse heights once, and
hands each one tile at a time, nearest first; the page installs what they
send back between frames. Workers need no shared memory, so they work on
any host. The workers and the page run the same code, built alike, so a
tile is the same whoever refines it. `?MOPPE_REFINE_WORKERS=0`, or a
worker that does not answer within three seconds, has the page refine a
tile a frame itself, which stalls play while the window fills.

## The world

A page keeps nothing between visits, so it does not save or look for a
finished-world cache, and its default world is the 1024-sample Play world,
seed 123, whose land (the geology's output, docs/land.md) is in the page's
package: land is the same on every platform (docs/determinism.md), so the
build bakes natively what the browser would have generated. Land is a
fifth the download a finished world would be (14 MB against 83 MB,
compressed), and finishing it is most of those nine seconds.

Another seed or resolution (`?args=--seed+7`) is generated in the page from
nothing, on its one thread: minutes with the page standing still, a way to
try something rather than a way to play. The memory starts at half a
gigabyte, which the default world stays within, and can grow to
WebAssembly's four.

The cache folder is in memory. Screenshots (`P`) are written into the
page's in-memory file system and go no further yet.

## The page

`moppe/platform/web/shell.html` is the page around the canvas, and
`pre.js` runs before the program:

- It acquires the WebGPU adapter and device, asking for the features above
  and the adapter's own limits in place of WebGPU's defaults (the
  renderer's buffers and programs are sized for desktop GPUs), and hands
  the device to the program as `Module.preinitializedWebGPUDevice`.
  Acquiring a device is asynchronous, and the host wants one when it makes
  its window, so the program starts only once the device is there.
- It turns the address into arguments and environment, and reports a lost
  device or a failure to start over the canvas (`Module.moppeFail`).
  WebGPU's validation errors go to the console, the first sixteen.

The host is the desktop's. A browser's loop is the page's, so
`platform::run` arranges a turn of the host's loop at each animation frame
and returns, and the game lives on after `main` (`moppe/game/main.cc`).
SDL's window fills the document and follows the browser window's size, at
the display's pixel density; SDL maps the keyboard by key position, as on
the desktop. With a mouse or trackpad the game starts in the
[raised view](adventure.md). Click to walk, read a sign or ride,
hold and drag to steer, use the middle button to orbit and press **L**
for direct control. A page that opens with touch controls keeps its
usual chase camera. A finger on the right can still turn the view when
touch takes over from a mouse. The gamepad code is compiled in.

## On a phone

`moppe/platform/web/touch.js` (a second `--pre-js`) draws controls over the
canvas, styled in `shell.html`, where a finger is the pointer, and on any
page once a finger touches it; a mouse moved over them puts them away
again. The stick and the look are the iPhone host's:

- A thumb put down anywhere on the left half finds a stick under it, which
  walks and steers; pushed half again past its rim, it runs (`Shift`).
- Dragging on the right half looks around, as the mouse does.
- The buttons are whatever can be done just now, in words. The game tells
  the host each frame (`platform::offer_actions`, `moppe/platform/input.hh`):
  the HUD's prompt (Ride, Pick the chanterelle, Hang the hammock, Fry the
  mushrooms, Begin), and beside it what a keyboard needs no prompt for --
  what `Space` does here (Jump, Boost, Brake, Flare), getting off the bike
  or out of the jeep, taking the hammock down, lighting a fire or putting
  it out. The round button under the right thumb presses `Space`.
  Contextual actions sit above it, wrapping into a second column on
  a short screen. Phone, Vehicles and Menu sit with the view controls
  at the top right. The chart moves to the top left, clear of the stick.
  Each button presses its key and the HUD leaves the key prompts out.
- `View` cycles the camera (`Tab`), and `Full`, where the browser can fill
  the screen, does that and asks it to hold the screen sideways. An
  iPhone's Safari has no fullscreen for a page, only for a video; there
  `Full` says to add the page to the home screen, from where it opens
  without the browser's bars.
- The gauge and the basket's tally stand in from the lower right corner,
  clear of the thumb's button (`thumb_room` in `moppe/game/hud.cc`).

The page calls the host for each (`moppe_touch_key`, `moppe_touch_stick`,
`moppe_touch_look` in `moppe/platform/sdl/host.cc`). On a hybrid device
`moppe_touch_active` releases the mouse while the buttons are visible.
Even in direct control, closing a menu must leave subsequent taps on those
buttons. The page also forbids its own scrolling,
zooming, and selecting, covers the whole screen (`viewport-fit=cover`),
and measures the notch and home bar, which the HUD and the buttons stay
inside (`platform::safe_insets`). Added to an iPhone's home screen it opens
without the browser's bars.

A phone -- fingers, and nothing to hover with -- also draws fewer pixels
(`pre.js`): `MOPPE_PIXELDENSITY=2`, the most pixels a point's width is
drawn with (the SDL host's, on any platform). Its screen has three, so the
drawable is two a point and the browser stretches the canvas over them,
and every pass fills less than half the pixels; that was what an iPhone
laboured under, and with it the ordinary graphics run smoothly there.
`?MOPPE_PIXELDENSITY=3` restores them, and `1.5` sheds more. Beyond that
the scene's resolution is shed to hold the frame rate as on the desktop,
where the browser offers `timestamp-query`. `?MOPPE_HUD=debug` shows the
frame rate on the phone.

The controls have been driven in desktop Chrome emulating a phone's
touches (walking, looking, lighting a fire), not yet on a phone; whether a
phone's GPU offers `float32-filterable` and the memory the world wants is
its own question. SDL's window takes the page's body for the canvas alone,
so the controls stand beside the body, as the failure note does.

## Publishing

Two places build and publish `master` as it moves, each on its own.

**moppe.swa.sh.** On the web host a timer (`tools/web-host/moppe-web.timer`
and `.service`) runs `tools/publish-web` from a checkout every minute. When
origin's master has moved, the script checks it out, bakes the land in the
flake's shell, builds with the host's Emscripten, copies the six files
into a new folder under `/var/www/moppe/releases/`, and then replaces the
small homepage (`tools/web-index.html`) that redirects to the latest
release, so a visit finds the newest build while a loaded one never mixes
two. Each release is compressed once, as hard as brotli, zstd, and gzip
go, into files beside its own (`moppe.data.br` and so on). It keeps five
releases, and tries a commit that fails to build only once.
`tools/web-host/Caddyfile` is the site's block of the host's Caddyfile:
a release's precompressed files sent to a browser that takes them, the
rest compressed as it goes, releases cached forever, the homepage never.
`journalctl -u moppe-web` says what it did, and `tools/publish-web --force`
in the checkout builds and publishes at once.

**GitHub Pages.** `.github/workflows/pages.yml` does the same on GitHub's
runners at each push to master: Nix for luv-shaderc and the land's
compiler, a pinned emsdk, `make web`, and the six files under `play/`
on [the website](site.md). The baked land is kept between runs until the
terrain's code changes, and handed to `make web` as `WEB_LAND`, which
skips the baker. A run from nothing takes five minutes.

## The build's particulars

- Every object is compiled with `-fwasm-exceptions`. WebAssembly's own
  exceptions unwind C++ frames even for the JavaScript exception
  Emscripten's "infinite loop" emulation throws, which would destroy the
  game on `main`'s stack; hence `run` returning instead.
- The page keeps function names (`--profiling-funcs`) but no DWARF, which
  Binaryen 6.0.3 cannot rewrite for this program and which would hold back
  its optimizer.
- Emscripten 6.0.3's clang crashes compiling Box3D's `shape.c` with SIMD at
  `-O2`; that file is compiled at `-O1`. CORE-MATH is given the
  floating-point exception names Emscripten's `<fenv.h>` lacks, as zero:
  WebAssembly has no such flags to raise.
- SDL3 and Dawn's `webgpu.h` bindings are Emscripten's ports (`--use-port`),
  fetched and built on first use.
