# The website

At each push to master, `.github/workflows/pages.yml` builds the
[home page](https://mbrock.github.io/moppe/) and library from the tracked
Markdown files and their media. It puts the [browser game](web.md) in
`play/` so only visitors who choose to play load the game.

To preview the site without compiling the game, run from the repo root:

```sh
python3 -m venv build-web/reader
build-web/reader/bin/pip install -r moppe/site/pages/requirements.txt
build-web/reader/bin/python moppe/site/pages/build.py --with-films
python3 -m http.server 8080 -d build-web/pages
```

The [trailer](../film/README.md) streams from the `website-media` GitHub
release when someone presses Watch trailer. Keep the MP4 out of Git.
Upload each new cut under a fresh name, then change the video URL and
description in `moppe/site/pages/home.html`. Keep the release marked as
a prerelease so it never replaces the desktop download or update feed.

For Outings, use the full `website-media` URL in `docs/outings/index.html`.
GitHub serves release assets as downloads. `--with-films` copies the referenced
MP4s into the Pages output and rewrites the journal links so Safari can play
them inline. Omit the flag for a quick text preview without downloading films.

## Add a live wiki experiment

Start with [Brighter than white](../wiki/tonemapping.md) and its
[fragment shader](../moppe/site/wiki/demos/tonemapping.lisp). A new
single-pass topic takes two files. The library index, shader manifest and
WASM registry pick them up automatically. Leave the game manifest alone.

1. Add `moppe/site/wiki/demos/<name>.lisp`. Use a unique lowercase word
   for the file stem and `define-shader-program` name. Prefix helper names
   too: all demos share the game's [Luv namespace](../moppe/renderer/shaders/world.lisp).
   Use `present-vertex` for a full-screen triangle with top-left UV origin.
   Take one `vec4` uniform at binding 0 and return display RGB with alpha 1.
   Call the real shader function. Make any synthetic inputs explicit.
2. Add `wiki/<name>.md`. Start with something to look for, put the demo
   before the explanation, and give readers a prediction they can check.
   Link the implementation, its references and another topic with normal
   relative Markdown links. Use a fenced block like this:

````markdown
```demo
{
  "name": "tonemapping", "title": "Exposure over a lake",
  "controls": {
    "x": {"label": "Exposure", "min": -5, "max": 5, "step": 0.25, "value": 1, "unit": " EV"},
    "y": {"label": "AgX", "value": true}
  }
}
```
````

The JSON keys `x`, `y`, `z`, `w` select uniform lanes. Omitted lanes are
zero. A boolean makes a checkbox (0 or 1); numbers make sliders. For a
comparison, remove the `y` control above and add a top-level
`"compare": {"Clip": {"y": 0}, "AgX": {"y": 1}}`. Each labelled panel
fixes its own unused lanes. Controls drive both. The canvas is 2:1, so
each half is square. Reset restores the Markdown values.

With [Emscripten and Nix](web.md) on PATH and the reader installed
as above, run:

```sh
git add wiki/<name>.md moppe/site/wiki/demos/<name>.lisp
make wiki
build-web/reader/bin/python moppe/site/pages/build.py
tools/units-report --check
```

The reader sees tracked files only. Serve `build-web/pages` as above and
open `wiki/<name>.html` in a WebGPU browser. Compare the extremes, toggle
each control, reset, and check the console and a narrow viewport. Rebuild
only the reader for prose or control edits; rerun `make wiki` for shaders.

Only pages with a demo load [the host](../moppe/site/pages/demo.js). One
WASM module uses [NHAL](../moppe/site/wiki/wiki.cc) to draw on demand,
without booting SDL or downloading the game.

## Make a portrait reel

Pick one change the reader can see. [Afterlight](../moppe/site/pages/reels/afterlight.js)
removes the sun disc, then lifts two colours straight from the sky.
[Tone mapping](../moppe/site/pages/reels/tonemapping.js) measures the shader’s
grey patches and wipes between two treatments of the same light. Give the
viewer time to notice the difference before naming it. Aim for about 20
seconds, two short lines at a time, readable with the sound off.

Add `moppe/site/pages/reels/<name>.js` with the same stem as the wiki
article and demo. Stage it and rebuild the reader. This adds the page at
`reels/<name>.html`, the library entry and the link from the experiment.
No registry or article edits. Here is a complete short example for a
two-panel demo with exposure on x and a switch on y:

```js
export const duration = 6;
export const beats = [[0, 'Same light.', 'Two cameras.'],
                      [3, 'Watch', 'the sun.']];

export function draw(ctx, t, {render, ease, caption}) {
  const ev = -3 + 3 * ease(1, 5);
  const image = render([ev, 0, 0, 0], [ev, 1, 0, 0]);
  for (const i of [0, 1]) {
    ctx.drawImage(image, i * 1080, 120, 1080, 960, 0, i * 480, 540, 480);
  }
  caption(32, 70, 46, '#172e24');
}
```

The [player](../moppe/site/pages/reel.js) supplies a 540 × 960 drawing
space at 2× resolution. Paint the whole frame from `t` in seconds, even
when seeking backwards. `ease(start, end)` moves smoothly from 0 to 1.
`render` takes one or two arrays of four demo lanes (x, y, z, w) and
returns a reusable 2160 × 1080 canvas. Crop it, annotate it, or sample
its pixels. Leave the simulation and shading to the demo. `caption` fades
between beats starting at zero; its arguments are x, first baseline, size,
colour and optional second colour. `text(label, x, y, size, colour, align)`
draws individual labels in Geomini. Keep important marks clear of the edges.

For a C++ demo, take `trace` alongside `render` in `draw`. Calling
`trace([x, y, z, w])` runs the simulation synchronously without drawing.
It returns a flat `Float32Array` snapshot of the exact vec4 rows sent to
the shader. Keep it across frames for fixed inputs. Check the demo’s `.cc`
for units, timing and headers. For example, `suspension` and `skates` put
a header before 121 samples, so tick `i` starts at `4 * (i + 1)` for
`i` from 0 through 120. `mover` instead returns just the requested instant.

Run `make wiki` and serve the reader on port 8080 as above. Scrub through
the live page on a narrow viewport and compare it with the article. Without
WebGPU the player links to the article. Commit only the source. Keep any
local video exports outside the site, for example in `build/`.

## Drive a demo from C++

[A camera on two clocks](../wiki/smoothing.md) runs the game's smoothing
function in WebAssembly. Its [C++](../moppe/site/wiki/demos/smoothing.cc)
computes two trajectories; its [Luv shader](../moppe/site/wiki/demos/smoothing.lisp)
plots them. A simulation or a scheduler trace uses the same recipe:

1. Beside `<name>.lisp`, add `<name>.cc`. Include
   [simulation.hh](../moppe/site/wiki/simulation.hh) and define
   `void moppe::site::<name>(const Lanes& controls, Trace& samples)` inside
   the `moppe::site` namespace (omit the qualifier there). CMake pairs the
   files by name. No central edit or JavaScript is needed.
2. Each draw starts with an empty `samples` for each panel. Convert the
   four control lanes to typed inputs, start from a known state and call
   the actual game or runtime code. Append one or more four-float records.
   Keep the run short and bounded. For example, record one row per tick
   or per task switch. Don't share mutable state between draws or panels.
3. Add `(trace :storage-buffer :binding 1 :element :vec4)` beside the
   uniform in the shader. Read `(buffer-element trace (uint i))` with a
   known sample count. For variable-length results, encode the count in
   the first record. NHAL rounds up the bound range, so its size isn't
   the record count.
4. For playback, give a range control `"play": 4` to sweep its full span
   in four real seconds. Play, pause, seek and reset all use that slider.
   Use its value to select a tick, never the browser's frame count.

The host links mp-units and CORE-MATH. For other dependencies add
`demos/<name>.cmake` with only that demo's `target_link_libraries(wiki
PRIVATE ...)`, `target_sources` or `target_include_directories` calls.
For example, NXT headers live under `${PROJECT_SOURCE_DIR}/nxt/src` and
the formatter target is `moppe-nxt`. Prefer portable components over the
whole engine. Test two unequal inputs, then seek backwards and check the
same tick again. Run `tools/units-report --check` after staging the files.

## Experimental geology page

The separate prototype is ordinary HTML, written for a phone first: its text,
links, and layout are the DOM's. Behind them, filling the screen, the
game's own C++ grows the world's land and draws it.

- The geology (`moppe/site/geology.*`) grows the default world's land
  (seed 123, play profile, 5 km) on a 256 lattice, an eighth as fine as
  the game's, through the 40 steps of its stream-power evolution: two
  million years. Built by Emscripten as `moppe-site-geology`, it runs in a
  Web Worker (`moppe/site/geology-worker.js`) and posts the heights after
  each step. It links only the terrain code and `map/surface.cc`: 275 KB of
  WebAssembly, 100 KB compressed; in an orb's Chromium the whole history
  takes about seven seconds.
- The genesis view (`moppe/site/genesis.*`, shaders in
  `moppe/site/shaders/genesis.lisp`) draws those heights over NHAL in four
  looks it blends: the map sheet (the inks of `game/relief_map.cc`, hill
  shade, contours, the sea by its depth), a clay relief model, the lattice
  as a wire drawing, and the land under a sky with clouds and their
  shadows. The lattice is periodic, so its tiles surround the view to the
  horizon. It mixes each step's heights into the next, so the land moves
  rather than jumps. `genesis_choreography` turns the page's scroll into
  the view: straight down at the map at the top, tipping to the relief
  model, then low over the land. Built as `moppe-site-genesis`, it runs
  on the page's thread on WebGPU (`moppe/site/genesis_web.cc`); the page
  acquires the device itself and needs no optional feature.
- Without WebGPU the worker also paints each step as the map sheet's
  relief, and the page shows that instead.

The page (`moppe/site/index.html`) plays the steps at four a second as
they arrive, and the corner says which look the land is in and how old it
is.

## Build and run

With Emscripten as for the game (docs/web.md):

```sh
make site
bun run tools/serve-web.ts
```

and open <http://localhost:8080/site/>. `make site` builds both modules
in `build-web/` and lays the page out in `build-web/site/`.

Natively, `moppe-site-geology` times the steps and writes each as a
picture, and on Linux `moppe-site-genesis-capture` renders the genesis
view through Vulkan without a window (lavapipe in an orb), which judges
the looks and the choreography without a browser:

```sh
cmake --build build --target moppe-site-geology moppe-site-genesis-capture
./build/moppe-site-geology 256 123 /tmp/geology      # /tmp/geology-STEP.ppm
./build/moppe-site-genesis-capture /tmp/genesis 780x1688 0 0.5 1
                                                     # /tmp/genesis-0.50.ppm
```

The orb's headless Chromium offers no WebGPU adapter, so there the page
shows its painted fallback; the WGSL can still be checked with naga.
