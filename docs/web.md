# The game in the browser

Moppe runs in a browser as WebAssembly drawing through WebGPU. It is the
whole game and the one renderer: the SDL host (`moppe/platform/sdl/`) built
by Emscripten, whose window is the page's canvas, and the NHAL renderer on
its WebGPU device (`moppe/nhal/webgpu/`, docs/nhal.md), with `world.lisp`
lowered to WGSL by luv-shaderc. Nothing in the game or its shaders is
written again for the web.

The [Dārzs browser planner](garden-web.md) shares this host and WebGPU
renderer. `make garden-web-serve` runs it with a local garden library.

Play the current `master` build at <https://mbrock.github.io/moppe/play/>.
For a lighter Home Screen shortcut and the native install options, see
[Moppe on iPad](ipad.md).
The [home page](https://mbrock.github.io/moppe/) offers a **Cinematic
lighting** switch beside Play. It selects the [cinematic preset](nhal.md#cinematic-lighting)
with [this URL](https://mbrock.github.io/moppe/play/?args=--graphics-quality+cinematic).
It uses the screen and terrain for reflected light and local shadows.
Leave the switch off for the ordinary, lighter preset.

The [latest nightly](https://github.com/mbrock/moppe/releases/latest) also
ships a standalone copy as `moppe-web.zip`. To play that version locally,
unpack the whole archive and serve it on the loopback interface.

```sh
unzip moppe-web.zip -d play
python3 -m http.server 8080 --bind 127.0.0.1 --directory play
```

Open <http://127.0.0.1:8080/>. A remote host should use HTTPS for WebGPU.

## Build and run

Emscripten and Bun, once (`brew install emscripten bun` on the Mac), and
Nix to fetch the flake's pinned luv-shaderc. Then:

```sh
make web-serve
```

and open <http://localhost:8080>. `make web` only builds: it bakes the
page's land and route survey with the native baker
(`tools/bake-land --routes 1024 play 123`, into `build-web/land-cache/`),
puts that pair in `build-web/lands/`, configures `build-web/` with `emcmake cmake`,
and builds the `moppe` target into `build-web/moppe.html` with its `.js`,
`.wasm`, and `.data` (the textures, the faces, the opening, and the land).
The face is cut down for the page to what the
game draws (`tools/subset-font`: Latin, its punctuation, and its
kerning, 83 KB a face where each whole is 140 KB), by `pyftsubset` from
PATH or from Nix; without either the page carries the whole faces. Beside
them, `moppe-refine-worker.js` and `.wasm` handle fine terrain and
structure lighting. Those six files form the game payload. The published
site adds a small launcher and a manifest. Enable compression on the
`.data` file too.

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
[thread switch](../moppe/platform/threads.hh). An NXT task builds the
world. A desktop worker runs all its stages in order. On the page each
loading frame gives it one turn. The survey can show the seed's coast,
the actual elevation grid and the roads as they become available, even
with no worker threads. A single stage can still take several frames.
The activation coroutine then steps through the village plan, grading
and uploads. On native hosts the plan overlaps the water crossings.
`parallel_for` and the generators find one hardware thread and start none.

The same worker program has two uses. At arrival
[`StructureShading`](../moppe/game/structure_shading.cc) lends up to
four workers the opaque triangles of each landmark and a range of
surface samples. Every ray can hit the entire building, even when the
large depot is split four ways. Workers send back one byte per sample.
The page rejects partial and duplicate replies. Only a complete bake
can update a cache entry or the mesh. The page installs the buildings
in order and keeps showing the terrain. The first batch can start while
the game parks vehicles. During play a single worker lights the new
stonework when a summit changes height.

The browser can reuse static building lighting between visits. On startup
it reads the latest result for each building from the origin's
`moppe-lighting` IndexedDB store in parallel with loading the game.
Only complete, intact slots with a matching geometry and sampling key can
skip a bake. If the read is late or storage is unavailable, the workers
start as usual. A fully cached arrival launches no lighting workers.
The store keeps only named slots with a checksum, mesh key and one byte
per vertex. It holds at most 5.125 MiB of these files and contains no
player, save or world state.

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
takes about a tenth of a second of WebAssembly. At first focus, after
levelling the building sites, the page starts up to four Web Workers
(`moppe-refine-worker.js`). Each gets one copy of the same coarse heights
that the page used at spawn. The page hands each worker one tile at a
time, nearest first, and installs the results between frames. Workers
need no shared memory. The workers and the page run the same code, built
alike, so a tile is the same whoever refines it. `?MOPPE_REFINE_WORKERS=0`, or a
worker that does not answer within three seconds, has the page refine a
tile a frame itself, which stalls play while the window fills.

## The world

The page builds the world anew on every visit. It skips the finished-world
cache. The default 10 km world uses the 1024-sample Play terrain and seed
123. The build packs the [land](land.md) and its route survey. Both are
made by the same native code used at play time. The survey adds about
175 KiB before compression.

The browser requests the full road planner even on this smaller map.
The original short-world planner only found footpaths here. The full
network lets the rider follow roads, take bridges and choose destinations
at signposts. Look for `moppe: route survey:` in the console. Without the
survey, the game computes the same routes locally. For comparison,
`?MOPPE_ROUTE_GRAPH=0` selects the old small-world layout.

Another seed or resolution (`?args=--seed+7`) is generated in the page from
nothing, on its one thread: minutes with the page standing still, a way to
try something rather than a way to play. The memory starts at half a
gigabyte, which the default world stays within, and can grow to
WebAssembly's four.

The browser can also reuse the last base map. The origin's `moppe-relief`
IndexedDB database keeps one 2048-square RGBA sheet or smaller, up to
16 MiB plus a header and checksum. Loading starts alongside the game.
The same checks as on desktop compare the map version, dimensions, sea
level and all 19 input fields, then verify every pixel by checksum.
On a cold start or a mismatch the page paints the sheet 32 rows per
turn and reports how much of the map is complete. An interrupted visit
cannot replace a good sheet with a partial one. A cache hit needs one
turn. Roads, buildings and markers are drawn live.

When you press `M` or zoom the atlas, the base map stays on screen.
WebAssembly paints the local 512-square sheet in strips across frames.
It holds one terrain snapshot until the sheet is ready, so a newly
streamed tile cannot leave a seam halfway down the image. Moving out
of the region discards the pending picture. The desktop game does
this work on a background thread.

Only the base map and static building lighting use browser storage.
The cache folder and screenshots (`P`) stay in memory.

## The page

`moppe/platform/web/shell.html` is the page around the canvas, and
`pre.js` runs before the program:

- It acquires the WebGPU adapter and device, asking for the features above
  and the adapter's own limits in place of WebGPU's defaults (the
  renderer's buffers and programs are sized for desktop GPUs), and hands
  the device to the program as `Module.preinitializedWebGPUDevice`.
  Acquiring a device is asynchronous, and the host wants one when it makes
  its window, so the program starts only once the device is there.
- On device loss or an uncaptured WebGPU error, it shows the first failure
  over the canvas (`Module.moppeFail`) and stops the frame loop and audio.
  Send the message and adapter name with a bug report.

Only Moppe loads `game.js`. It opens the lighting and relief caches and
turns the address into arguments and environment settings.

The host is the desktop's. A browser's loop is the page's, so
`platform::run` arranges a turn of the host's loop at each animation frame
and returns, and the game lives on after `main` (`moppe/game/main.cc`).
SDL's window fills the document and follows the browser window's size, at
the display's pixel density; SDL maps the keyboard by key position, as on
the desktop. The game starts in the
[raised view](adventure.md). Click to walk, read a sign or ride,
hold and drag to steer, drag with the right or middle button to orbit,
hold **Shift** and right-drag to pan, and press **L** for direct control.
The gamepad code is compiled in.

## On a phone

`moppe/platform/web/touch.js` (a second `--pre-js`) draws controls over the
canvas, styled in `shell.html`, where a finger is the pointer, and on any
page once a finger touches it; a mouse moved over them puts them away
again. In adventure view the whole picture takes taps:

- Tap the ground to walk, double-tap to run. Tap an object and then a
  choice on its dial. **Scan** labels nearby objects on foot.
- Hold still for 350 ms, then drag. Start on open ground to steer or on
  a nearby loose object to carry it. Lift your finger to let go.
- Tap a bike and choose **Ride**. Tap the road to follow it or hold
  still briefly and then drag to steer. Tap the rider to stop and
  again once stopped to get off.
- Drag one finger to rotate and tilt. Slide two fingers together to pan
  on foot, or spread and pinch to zoom in and out.
- Tap a fingerpost, then a destination to preview its route. Tap the
  selected name for details or the button under the map to set off.
  Tap the corner map to enlarge it, drag to browse and tap to drop a pin.
- By the bike at camp, tap the **Bastu** sign and choose **Walk to Sauna**.
  You can also tap **Sauna** on the expanded map to see the trail and
  start the walk. At the porch, tap the door to go inside.
- Tap the gold mountain for the adventure wheel. **View** cycles through direct
  cameras and back to adventure. In direct control, including in the air,
  the page uses the iPhone host's stick and look:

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

The page calls the host's `moppe_touch_*` functions in
`moppe/platform/sdl/host.cc`. On a hybrid device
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

**GitHub Pages and releases.** `.github/workflows/pages.yml` builds
`play/` on [the website](site.md) when `master` moves. During a string
of pushes, the current build finishes publishing while the newest
revision waits its turn. The site can keep moving during a long session.
`.github/workflows/release.yml` packages the [nightly](mac-releases.md). Both use
`.github/actions/compile-web`, with Nix for luv-shaderc and the native
land baker, a pinned emsdk, and `make web`. A cached land passed as
`WEB_LAND` lets the build skip the baker.

The same packager stages either site. For example, from a clean checkout
after `make web`, run these commands to create and check an untagged zip.
For a nightly, supply the same `--version YYYY-MM-DD-<first eight commit digits>`
on both commands.

```sh
commit=$(git rev-parse HEAD)
release=$(tools/package-web build-web build-web/play --commit "$commit" \
  --zip dist/moppe-web.zip)
tools/package-web --verify dist/moppe-web.zip --commit "$commit"
```

The staging folder must be new or empty. The zip opens at `index.html`.
`version.json` identifies the commit, optional tag and release directory
and records the byte count and SHA-256 of each file. The six files sit in
`releases/<short-commit>-<content-hash>/`. Even a rebuild of one revision
gets a fresh URL if its bytes change. The verifier checks the launcher,
manifest and complete payload against the checkout and supplied IDs.

After deploying, the Pages job checks the live launcher, response types
and all six files against the staged release ID and commit. It retries
while the CDN catches up, for at most three minutes. To check a published
build once, use the release ID from the build that went live.

```sh
tools/package-web --verify-site https://mbrock.github.io/moppe/play/ \
  "$release" --commit "$commit"
```

On each visit the launcher requests a fresh `version.json`. It loads the
game from that one directory, preserving the address, query switches and
fragment. The page, its data and the refinement worker all use that same
base. If the site changes while opening the old game shell, the launcher
looks up the new one and retries. The console logs the build at startup.
Read `document.documentElement.dataset.moppeCommit` for the running
commit, even if a newer one has since been published. Run
`python3 tools/test-package-web.py` with Node 18 or later to exercise
packaging, loader retries and publisher recovery offline.

**Optional self-hosting.** The `moppe.swa.sh` configuration under
`tools/web-host/` is a template for an independent mirror. Its timer
runs `tools/publish-web` from a dedicated checkout. When origin's master
moves, the script checks out the new commit and runs its publisher.
The host bakes land in the flake's shell and builds with its own Emscripten.
If a cached compiler or Ninja has vanished, the publisher can retry once
with fresh native and WebAssembly build trees in `build-web/publisher/`.
Prebaked lands in `build-web/land-cache/` survive that reset.

The publisher precompresses the files with Brotli, Zstandard and gzip,
installs the directory under `/var/www/moppe/releases/` and then replaces
the pointer and launcher. Caddy can cache the immutable release files for
a year. The entry and version pointer use `no-store`. The current release
and four others are kept. A failed build leaves the previous site live
and the timer waits for another commit. Inspect `journalctl -u moppe-web`
or use `tools/publish-web --force` to retry immediately.

## Matching native captures

Run `make web-serve` in another terminal. The recorder needs Node, ffmpeg
and Playwright's Firefox. For example, from the repository root:

```sh
npm install --prefix build/recorder playwright
export NODE_PATH="$PWD/build/recorder/node_modules"
build/recorder/node_modules/.bin/playwright install firefox
tools/record scan-web.mp4 scan --web --size 640x360 -- --graphics-quality low
```

For Firefox on Linux without a display, prefix `tools/record` with
`xvfb-run -a`. To use an installed Chrome headlessly instead, set
`MOPPE_WEB_CHROME` to its executable path. On a Mac that's
`/Applications/Google Chrome.app/Contents/MacOS/Google Chrome`.
Both read the canvas after each selected frame, before compositing.
Use `MOPPE_PIXELDENSITY=2` with `--size 960x540` for 1080p with the
same map and button positions as a 960-point window.
The page's touch controls stay outside the picture. Add `--audio` to
include the game's stereo mix. The server port defaults to 8080
(`MOPPE_WEB_PORT`). Silent takes continue for the requested duration.
Audio takes finish on landing for `flight` and `river`.

A custom recorder sets `MOPPE_VIDEO=canvas&MOPPE_VIDEO_AUDIO=1` and defines
`window.moppeFrame(canvas, index, stereo, landed)` before loading the game.
Each 60 Hz index supplies a fresh `Float32Array` of 800 interleaved stereo
pairs at 48 kHz. Keep all blocks in the cut, even between selected images.
A landing sends one final callback with `stereo === null` and
`landed === true`. Discard that last picture.

For the same shot on Vulkan (Linux) or Metal (Mac), match the browser's
land. The recorder defaults to seed 123 unless the scene or caller sets it.

```sh
MOPPE_ROUTE_GRAPH=1 tools/record scan-native.mp4 scan --size 640x360 -- \
  --graphics-quality low --world-size 10 --terrain-resolution 1024
```

For lamps, replace `scan` with `caddy --clock 21.5 --seconds 2` in both
commands and set `MOPPE_OPENING=none MOPPE_WEATHER=mist`. Repeat with
`MOPPE_RIDE_CAMERA=front`. Compare consecutive frames at the edges of the
lamps, and watch the scan through the click and first stride at normal speed.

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
