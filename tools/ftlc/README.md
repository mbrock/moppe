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

## Talk to Moppe

Try “make the landscape black and white”, then “mix half the colour
back in”. Or ask “what was the last place I passed?” The scratch watcher
applies final colour changes (`present.cc`) live. The Deck voice kit also
supports native gameplay changes. Try “double my walking speed” or “let
me fall slowly, but keep the way I jump up”.
For other changes the kit shows a proposal. **Hold View + Y for a second**
to request a build in Amp. Keep playing while it builds. When the preview
is ready, release and hold again to restart into it, or press View + B to
skip. On keyboard use F9 and F7. Restart starts a new game session. It
doesn't copy unsaved edits or player state. The preview lasts one launch;
the installed executable stays untouched. Only run previews you trust:
the checksum verifies the transfer, not the behaviour of the new code.

In `nix develop`, configure and build the native `moppe` and `moppe-login`
targets. Put `whisper-cli` from whisper.cpp on PATH and set
`MOPPE_WHISPER_MODEL` to an absolute path to its `ggml-tiny.en.bin`.
Choose one backend:

- Run `build/moppe-login` and sign in through the browser for
  `MOPPE_EDIT=chatgpt`. This uses the same session as Freja.
- Run `amp login` for `MOPPE_EDIT=amp`. The first request starts a private
  remote thread on `mbrock/moppe`. Later requests in the same game continue
  it. The thread stays in the app. The HUD shows activity from `--stream-json`.
  Set `MOPPE_EDIT_MODEL` to a provider/model ID for Amp or a
  ChatGPT model name for the direct path.
- `MOPPE_EDIT=amp-video` opts into sending gameplay and microphone audio
  to a private **remote** Amp thread (`amp -ox --attach`, default model
  `openai/gpt-6.3-astra`). It needs FFmpeg with libx264, not Whisper.
  With a Whisper model configured, tap L5 (F8) while idle to switch
  between video and transcript requests. The other backends never record
  frames. The kit includes both tools.

```sh
MOPPE_EDIT=chatgpt bash tools/ftlc/bootstrap build --shaders \
  --watch --only present --scratch -- --windowed
```

Tap L4 to record, then tap again or pause to send. R4 cancels a recording
or undoes one applied edit. R5
saves the current expression in `~/.config/moppe/present.expr` and, in the
kit, the rules in `gameplay.json` beside it. Undo changes the preview;
save again to keep it.
No paddle mapping is needed: hold View (two rectangles), then tap A to
start or send, B to undo, X to change mode or Y to save. Tapping View alone
still switches the camera. F6/F7/F8/F9 also work. Losing focus cancels
capture. Wait for the current job to finish before starting another.
By default both modes send the current expression, nearby places, world
state and recent timestamped positions, speeds and camera directions. Amp can ask
for four read-only Studio observations per turn: state, up to 240 history
samples at 2 Hz, a terrain point or grid, roadside trees or nearby places,
summits and waterfalls. No network listener is needed. Transcript mode
runs Whisper locally and sends text only. A rejected shader leaves the
last pipeline running.

Normal Linux and macOS desktop builds with nlohmann/json use the same
controls without a kit. Start one local Amp runner and sign in to Amp.
F6 records microphone audio, then F6 sends it in ordered 50-second WAV
parts with recent game context. No screen recording or Whisper is needed.
The desktop evaluates the same validated movement rules directly. Shader
compilation and one-session binary previews require the Linux kit.
To route new sessions to your Space, put its thread ID alone in
`~/.config/moppe/voice-space`. Recordings go to the selected thread.

Use `tools/moppe-studio checkpoint` before an experiment and
`tools/moppe-studio restore` to try the same jump with different rules.
This saves one single-player GameSession in memory on the current world.
It does not rewind the weather, override live rules, capture input or survive
a restart. The radio's read-only QUERY interface cannot restore a session.

The kit keeps a separate FTLC `--live` session for a small native function
inside the optimized game. Both agents can send `PLAY` with up to 12
ordered rules, for example `PLAY [{"when":"falling","gravity":0.25}]`.
The first match per channel wins. Multipliers from 0.1 to 3 affect foot
speed, ground acceleration and braking, jump takeoff speed, late and early
jump windows (`coyote`, `buffer`), gravity, air steering, swimming speed or
bike jet acceleration.
Conditions are grounded, rising, falling, airborne or crouching. `PLAY []`
resets gameplay. The game generates C++ from validated values only. It
swaps the matching revision before a tick and records undo after rendering.
A failed update keeps the last working code. The world and player stay in
memory. Other native changes still need a build.

Video mode keeps up to two seconds of the focused game, including its HUD,
in memory before the press. The microphone opens only during the hold.
An encoder compresses 640×400 frames at 10 fps during the hold. Release
adds microphone audio, pads the lead-in with silence and sends roughly
50-second segments with a local transcript when available. There is no
hold timer cutoff. Memory for audio, scratch space, upload and model
limits still apply. Local clips are removed after the request. Uploads stay with the
thread. Do not combine with `MOPPE_VIDEO`, which owns the same readback.
Use transcript mode for lower overhead, private audio or long requests.

For spoken replies, set `MOPPE_PIPER_DIR` when building the private kit to
the extracted `piper` folder from [Piper for x86-64 Linux](https://github.com/rhasspy/piper/releases/tag/2023.11.14-2),
with [LJ Speech medium](https://huggingface.co/rhasspy/piper-voices/tree/main/en/en_US/ljspeech/medium)
(`.onnx` and `.onnx.json`) beside the executable. The kit runs that voice
locally. Pressing talk cuts playback. `MOPPE_SILENT=1` keeps captions only.
Optional ElevenLabs Flash sends short reply text to ElevenLabs and uses
credits. It requires `curl`, `MOPPE_ELEVEN_VOICE` set to your voice ID and
a private mode-600 `~/.config/moppe/elevenlabs.header` containing your
`xi-api-key` HTTP header outside the kit. Amp's MCP login is separate.

This is a recording, not a simulation rewind. [GameState](../../docs/game-state.md)
and `advance_game_session` are a starting point for rendering a second
take from a checkpoint. That needs the tick durations, inputs and outside
events, the same world and code, and a check for divergence. Bike solver
history, camera and temporal rendering state can change the result. Keep
the original frames for visual bugs even if a replay is available.

For a private SteamOS test build, run `tools/ftlc/voice-kit build/voice`
in the same build shell with the flake's `whisper-cpp` package on PATH
(`nix shell --inputs-from . nixpkgs#whisper-cpp`). Copy that directory
as a unit, separately from the installed game. It needs SteamOS Python 3,
`timeout`, and a user login on the Deck. Run `bin/moppe-login` there for
the default backend. For Amp, sign in with `amp login` and add the kit's
`Moppe Voice` launcher to Steam. It starts fullscreen in video mode, uses
the Deck preset and looks for precomputed land in the sibling installation
`moppe/bin/worlds/default`. The kit contains the local model,
compiler and assets, with no baked land or account files. Allow time for
world generation on a machine without cached land.

To use the player's own Amp Space and Deck runner, put the Space ID in
`voice-space` and the runner ID (without `runner:`) in `voice-runner`,
one line each beside `play`. Leave these personal files out of git. The
runner must be online and able to read the kit directory. The Space's
sharing rules apply to the thread and its recordings. The first request
uses `--executor runner:<id> -x --space <id> --stream-json`. Follow-ups
continue that thread. The HUD shows the transcript, latest assistant
comment and current milestone, not a percentage estimate.

The runner gets speech, position and a path to a private session directory.
`radio.md` describes the current response protocol. `scene.txt` holds the
snapshot and history. For a fresh reading from that directory run
`../tools/moppe-studio --socket studio.sock state`. This is the full Studio
socket, so only enable this on a trusted machine. The agent is instructed
to observe, not direct, the session. The runner delegates approved builds
to a Moppe orb at `voice-base`. `tools/ftlc/voice-preview` builds and tests
there. Changes to assets, dependencies or the launcher need a new kit.
Preview sessions can still use live edits but cannot chain another rebuild.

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

## Live shaders on Vulkan and Metal

On x86-64 Linux and Apple Silicon you can change the C++ that draws a frame while the game
is running. Start in the valley: every stage runs through FTLC, including
the compute pass that animates and culls the trees. On Linux enter
`nix develop` first. On macOS the build uses Nix to get FTLC,
SPIRV-Cross and SPIRV-Tools. From the Moppe root:

```sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build --target nhal-demo
bash tools/ftlc/bootstrap build --shaders --demo --watch
```

In [tonemap.cc](../../moppe/nhal/demo/shaders/ftlc/tonemap.cc), change
`hdr * 0.8f` to `hdr * 0.2f` and save. Try a typo, then undo. To change
the wind, raise `0.012f` in `forest_wind.cc`. For a headless check, replace
`--watch` with `--check` to compile and validate, or with
`-- --frames 8 --capture valley.tga` to draw the scene once and exit
(use `valley.png` on Metal).

For the game, omit `--demo`. The [C++ world shaders](../../moppe/renderer/shaders/ftlc)
cover all 132 programs (236 stages). The ordinary desktop game already
uses them. Use `--only` to watch one or more programs, or leave it out
to watch the entire renderer:

```sh
cmake --build build --target moppe
bash tools/ftlc/bootstrap build --shaders --check
bash tools/ftlc/bootstrap build --shaders --watch --only present -- --windowed
```

Try this print effect in [present.cc](../../moppe/renderer/shaders/ftlc/present.cc).
Replace the last `return rgba (mapped, 1.0f);` with the following and save.
The HUD draws afterwards, so the map should keep its colours.

```cpp
  float y = gpu_clamp (luminance (final) * 2.1f, 0.0f, 1.0f);
  float t = gpu_floor (gpu_sqrt (y) * 11.0f) / 11.0f;
  float3 navy = { 0.032f, 0.059f, 0.137f };
  float3 red = { 0.905f, 0.272f, 0.122f };
  float3 paper = { 1.0f, 0.934f, 0.745f };
  float3 ink = mix (navy, red, gpu_smoothstep (0.08f, 0.64f, t));
  float3 print = mix (ink, paper, gpu_smoothstep (0.56f, 0.96f, t));
  return rgba (mix (gpu_pow (print, 2.2f), print, grade.y), 1.0f);
```

If the ordinary game reports `NHAL: frame arena exhausted`, prefix both
launches with `MOPPE_VIDEO=''`. The empty value requests Vulkan's larger
upload arena without starting a recording. We needed this on lavapipe.

### What changes on save

The launcher uses the same [pinned compiler](shaderc.nix) as the build.
To supply your own build set `FTLC_SHADER_ROOT` to its checkout, with
`build/ftlc` and `examples/fragment/gpu.hh`, and put the SPIR-V tools on PATH.
The game itself can still be built with Clang. Use `--host PATH` to run
another executable from the same build, such as the native live
host. Start the executable directly to use the embedded shaders.

Each top-level `.cc` is named after a Luv program. Its JSON in `build/nhal-world`
or `build/nhal-shaders` names the entries and reference modules. FTLC
checks the pair together, so you can change the varyings between stages.
SPIRV-Tools validates the result and SPIRV-Cross checks the external
layout against the build, including workgroup size, bindings, uniform
field names and offsets. Swapping two `float4` fields fails this check.
The device also checks the original bytes against the executable.

On Metal the game build keeps SPIR-V beside the MSL. The demo uses a
separate `-spirv` directory. SPIRV-Cross flips vertex Y and
maps Vulkan's texture and sampler bindings back to Metal argument slots.
The game checks the original MSL bytes and compiles the replacements on
the device. Only launches with `MOPPE_METAL_SHADERS` read snapshots.

Each program supplies all its stages. For example, the near and distant
grids use different vertices but share [terrain shading](../../moppe/renderer/shaders/ftlc/terrain_surface.hh)
with roads, bridges and trails. To try a ground edit on the default
renderer, include the `_guided` variants or leave off `--only`. Use
`MOPPE_TERRAIN_CACHE=0` to exercise the `_live` variants, which evaluate
the material directly. Both paths allow floating-point contraction as
Luv does. The host's simulation flags remain unchanged.

On Linux, `--watch` wakes on file changes and checks for missed saves
every 250 ms. Without inotify, including on macOS, it polls every 40 ms.
It keeps a compiler session per selected program, except for `.cc` files
that define macros. Those need a fresh parse on every change.
FTLC's include list tells the watcher which programs
to rebuild after a local `.hh` or `gpu.hh` edit, even through nested
includes. A new header refreshes the selection because include lookup
may have changed.
Restart to add a program or change the host layout. Rebuild the host when
you update the launcher: they share a private file format.

When a fragment edit produces identical vertex SPIR-V, the watcher reuses
the vertex validation, interface and Metal translation. It still checks
the pair together. If a second save arrives during compilation, the watcher
retries the unfinished programs together with any newly affected ones.

For a single program, the pinned toolchain keeps SPIRV-Tools and SPIRV-Cross
loaded in one worker. It validates each changed module for Vulkan 1.2 before
reading its interface. Parallel batches and checkouts without the worker
use `spirv-val` and `spirv-cross` directly. In the presentation pass, FTLC
keeps the vertex stage and tone mapping helpers in its parsed include
prefix. Edit `present.cc` for the final colour or `presentation.hh` to
change those helpers and refresh the prefix.

The watcher compiles independent programs in parallel. It writes only the
changed programs, then publishes a list of all current versions in one
rename. If you save twice in one frame, the device can go straight to the
latest set. It keeps unchanged programs in memory and builds all affected
pipeline variants before installing any. Old pipelines retire after their
last frame finishes. A rejected edit leaves the last working set running.
Editing `terrain_bake` repaints the global material tile and every ring
on the next terrain update, even with a stationary camera. The horizon
and near-canopy bakes also refresh when their shaders change. An unrelated
edit leaves those caches alone.

The `FTLC N` time starts after the watcher detects the edit. To measure
from save to publication, run the gameplay loop without a GPU:

```sh
bash tools/ftlc/bootstrap build --shaders --watch --only present --scratch \
  --host python3 -- tools/ftlc/check_watch.py
```

This edits a private copy of `present.cc` 41 times, deliberately swaps
two uniform fields twice (expect two rejections), then checks retry and
undo. Neither timing includes driver compilation or waiting for a frame.
Use trusted inputs: validation cannot prove a buffer index is in range or
that every lane reaches a barrier.

### Time a save to the first changed pixel

On Linux with `xvfb-run`, run the game under the same scratch watcher:

```sh
bash tools/ftlc/bootstrap build --shaders --watch --only present --scratch \
  --host python3 -- tools/ftlc/check_visible.py build/moppe
```

After two warm-up edits, the test saves 21 distinct colours at irregular
intervals. It times each save until the watcher publishes the shader and
until the matching pixel appears on a private 320×180 Xvfb screen. This
includes the driver and the game's frame loop. It does not measure a
physical monitor. Compare runs on the same machine and driver.

When you watch only `present`, Vulkan can pick up a save after the scene
closes, before temporal resolve and final colour. On a software device it
runs the scene first, so an edit made while the scene renders can reach
that same frame. Hardware GPUs keep a single submission. Watching several
programs keeps all replacements at the start of the frame so a shared edit
cannot split a frame between two revisions.

### The desktop game embeds the C++ shaders

Native x86-64 Linux and Apple Silicon macOS builds compile the world
with FTLC. No watcher or build switch is needed. Windows, the browser,
Xbox, mobile Apple platforms and other hosts still use Luv. So do the
separate terrain generator (`nhal-orogeny`) and the standalone demo.
Mirror changes to the world shaders in both languages by hand.

[world.py](world.py) compiles each `.cc` as a vertex/fragment pair unless
listed as compute or vertex-only. It reads the SPIR-V to generate the
host structs, binding tables and program lists in `nhal-world`. Shader
and host share [vertex offsets and tree counts](../../moppe/renderer/shaders/ftlc/layouts).
Rebuild the host after changing those constants or a uniform layout.
SPIR-V doesn't record physical units. [packing.py](packing.py) supplies
the annotations for typed host setters. Device C++ still uses raw GPU
types and does not check physical units.

### Keep coverage as the renderer changes

An unfiltered `--check` builds Luv's world separately in
`build/nhal-world-reference` and checks its program list and stage
contracts against the embedded FTLC renderer. `--only` checks edits
against just the host. Matching interfaces can't tell you whether the
lighting agrees. After rebuilding `moppe`, capture the same scene twice:

```sh
MOPPE_OPENING=none MOPPE_CLOCK=14 MOPPE_DAY=0 MOPPE_WEATHER=clear \
  bash tools/ftlc/bootstrap build --shaders --compare build/pair -- \
  --windowed --window-size 768x432 --world-size 10 --seed 123
```

Use a new directory for each pair. `ftlc.png` uses the embedded shaders.
`luv.png` runs the same executable with Luv's SPIR-V or MSL loaded through
the live editor. The command fails if no frame submitted the replacement.
`MOPPE_CLOCK` fixes the sun but leaves waves and foliage in motion. The
command takes both stills on frame 24 of a 60 Hz recording pre-roll and
exits before encoding video. Repeat the pair to measure how much the same
renderer varies between runs.

To inspect an interface, generate a skeleton in the build tree.
For example, compare this one with the existing terrain implementation:

```sh
bash tools/ftlc/bootstrap build --shaders --starter terrain > build/terrain.cc
bash tools/ftlc/bootstrap build --shaders --check-interfaces
```

The first command prints a starting point, guarded by `#error`. Read
the named Lisp source, fill in the bodies, remove the guard and move
the file to `moppe/renderer/shaders/ftlc/`. Check it with `--check --only
terrain`, then rebuild the game and use `--compare`.
Varyings are numbered by location. Keep `Flat<T>` on both sides where
the value must stay constant across a triangle.

The second command probes every program in the build directory, even
those without a C++ port. It compiles temporary empty or constant-output
bodies and checks their SPIR-V against Luv, including stage inputs,
outputs and flat interpolation. These probes never reach the renderer.
They test whether FTLC can express the interface, not the calculations.

### Check translation to other targets

With `spirv-opt`, `naga` and `dxc` on `PATH` as well as `spirv-val` and
`spirv-cross`, run the same checks on the actual shader bodies and test
the other backends without launching the game:

```sh
bash tools/ftlc/bootstrap build --shaders --check-targets
bash tools/ftlc/bootstrap build --shaders --demo --check-targets
```

SPIRV-Cross produces the same Metal 3 source as the live launcher,
including the vertex flip and the argument slots from the host manifest.
Naga writes WGSL and HLSL, then reads
the WGSL back for validation. DXC compiles the HLSL to Shader Model 6.0
DXIL. Naga distinguishes reading depth from comparing depth even when a
pass does both. We fold constant products before translation because the
noise hashes rely on unsigned wraparound, which WGSL forbids in constant
expressions. Neither step changes the Vulkan modules.

These checks do not compile Metal source, bind resources on the target
device or compare rendered pixels. Use `--only` to narrow a failure.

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
