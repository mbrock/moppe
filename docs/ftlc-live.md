# Tune the running game with FTLC

Run **`make ftlc` in a terminal** to watch the project's C++ inputs and
change the running game between frames. For startup code such as
`SkyClock::begin`, use `make ftlc FTLC_EDIT=moppe/game/sky_clock.cc`
instead. It checks a save and relinks on `build`. Launch the new
`moppe-ftlc` for each observation with the same seed and staging inputs.

## Start once, measure several edits

From the checkout root in an x86-64 Linux orb or a private Chapel checkout,
keep this command running in a terminal (a tmux window works):

```sh
nix develop -c make ftlc
```

After `Live host ready`, run the printed executable in a second terminal.
This small scene keeps the player, camera and clock available to Studio:

```sh
nix develop -c env MOPPE_STUDIO="$PWD/build-ftlc/play.sock" \
  MOPPE_OPENING=none MOPPE_POINT=1 MOPPE_CLOCK=13.42 MOPPE_DAY=0 \
  MOPPE_WEATHER=clear SDL_AUDIO_DRIVER=dummy \
  ./build-ftlc/ftlc-linux/moppe-live --windowed --window-size 640x360 \
  --seed 123 --world-size 2.5 --terrain-resolution 128
```

On Chapel without a display, also set `SDL_VIDEO_DRIVER=offscreen`. Check
the Vulkan device line: Radeon for GPU timing, llvmpipe for logic checks
in an orb. A [GPU ticket](gpu.md) records a separate run and cannot drive
this live host. On Apple Silicon omit `nix develop -c` and use
`./build-ftlc/moppe-live`.

In a third shell, record a baseline. Stage the same action after each edit.
Compare motion or state, then capture a settled frame if you need pixels.

```sh
export MOPPE_STUDIO="$PWD/build-ftlc/play.sock"
tools/moppe-studio ping                    # wait for ready: true
tools/moppe-studio --compact state         # camera, player, speed, light
tools/moppe-studio shot build-ftlc/before.png --settle 2
```

For example, change the full-throttle threshold inside `assist_road` and
save. The watcher prints `Published revision N`. The game prints
`ftlc: applied revision N` at the swap, then **`ftlc: rendered revision N
on turn T`** after the first draw returns. Match the number before sampling
again. This confirms frame submission, not GPU completion or that a
particular branch ran. Trigger the behavior, take another `state` or
`shot`, undo, and compare. For other scenes see [features](features.md).

In the same session, try changing `basket_holds_eggs` in `basket.hh`
from 6 to 9. The prompt and `take_egg` both read it, in different files.
Each revision includes **all edits since launch**. Undo one file to
restore just its original behavior. Type `quit` to stop the watcher.

Now reserve one slot in [take_egg](../moppe/game/surroundings.cc) by
testing `basket.eggs >= basket_holds_eggs - 1`. Leave that edit in place
and raise the limit to 11. You can take ten eggs. Undo just the rule and
you can take eleven. FTLC [keeps both readers connected](https://github.com/mbrock/ftlc/tree/3d8e7e18a2981b0e5f38396ef376377b8fb58668/examples/live#tune-the-limit-after-changing-the-rule)
and links Linux updates directly. Across 21 follow-up edits on Linux,
the median time from the update request to publication fell from 483 to
48 ms. That excludes loading and drawing.

To [tune a jump](https://github.com/mbrock/ftlc/tree/7c399f20cddddb550dfd07155016d9ce6868c6f1/examples/live#tune-a-shared-quantity),
change `jump_speed` from 5.4 to 6.7 in [character.hh](../moppe/mov/character.hh).
Jump again, then lower `gravity` from 15 to 10 and repeat. FTLC follows
readers of these quantities across files. You can also change
`max_orbit_zoom` in [adventure_camera.hh](../moppe/game/adventure_camera.hh)
and scroll to the new limit. Changing `step_height` requires a restart:
startup already used it for the collision capsule. Undo that edit and
save again to keep tuning the jump.

Leave `jump_speed` at 6.7. In [character.cc](../moppe/mov/character.cc),
replace `jump_speed * pace` with
`jump_speed * (intent.crouching ? 0.7f : 1.2f) * pace`. Try a standing
jump and a crouching jump. Keep the branch and tune gravity again.
FTLC [checks both changes together](https://github.com/mbrock/ftlc/tree/099fc3bee0a3da380c8a0db1765f0704456186f2/examples/live#change-the-rule-and-the-number-together),
including readers in source files you didn't touch. Undo just the branch
and both jumps should use the edited speed again.

With the Vulkan shaders embedded, FTLC used to copy them into 370
unrelated files during compilation. [Skipping those copies](https://github.com/mbrock/ftlc/tree/099fc3bee0a3da380c8a0db1765f0704456186f2/examples/live#why-did-compiling-a-jump-depend-on-the-shaders)
cut peak compiler memory from 19 to 2.9 GiB on Linux. Across 27 saves
including undo, the median time from the update request through linking
fell from 222 to 54 ms. That excludes loading and drawing.

For automation, use **`make ftlc FTLC_LIVE=.`**. Pipe stdin to the watcher
and keep the pipe open. It builds once, then waits for `update\n` after
each save. Flush each command. A bare noninteractive `make ftlc` still
builds an optimized executable and exits, as does `make ftlc FTLC_LIVE=0`.
Drain both processes' output concurrently. Wait for the matching rendered
revision before sending another update: publications can skip ahead, and
failed attempts consume numbers. On `update failed`, a loader error or a
timeout, do not attribute a sample to that edit. Finish with
`tools/moppe-studio quit`, then `quit` on the watcher.

## When to restart

The live build uses `-O0`. It replaces code, not objects or past actions.
Use [the optimized build](../tools/ftlc/README.md) for final timings and
check the result with Clang and upstream mp-units.

- Project mode reuses the checked program for many `float` literals and
  integer constants. Try adding a branch, then changing the condition.
  `rechecked N units` means FTLC checked just the edited source files
  and matched their calls and data to the running game.
- When only one source differs from launch, look for `from retained
  includes` on the next edit. FTLC can reuse that file's parsed headers
  automatically. In [24 repeat edits on Linux](https://github.com/mbrock/ftlc/tree/23edc1ab13921c7ed9af4d0631dc87bfba451d9a/examples/live#keep-editing-one-file),
  the median through publication fell from 620 to 282 ms.
- If FTLC cannot match a dependency, it tries a full check. That can take
  seconds and keep about 2 GiB more resident on Linux. You can still tune
  a number on the new line. To narrow the selection, set `FTLC_LIVE` to
  one source, an included header or a directory.
- The watcher follows the sources and headers FTLC actually compiled.
  On each update the compiler also checks failed include searches and
  file identities. A new header earlier in the search path or a split
  hard link to a `#pragma once` header can change the declarations even
  if none of the watched text changed.
  Restart for new files, build flags, generated code, C inputs or files
  copied by the compiler's [compatibility patch](https://github.com/mbrock/ftlc/blob/experiment/live-link/examples/moppe/moppe.patch).
- A syntax or units error leaves the last working revision active. Fix it
  and save again. Undo also works after a refused edit.
- Tuning a method that contains a lambda works. FTLC regenerates the
  lambda with its enclosing function so it sees new folded constants.
  Changing the lambda body or capture layout still needs a restart.
- FTLC can recheck existing template specializations, integer default
  arguments and imports such as `using exact::gain;`. It compares resolved
  calls even when their source text didn't change. See the
  [two-file example](https://github.com/mbrock/ftlc/tree/experiment/live-link/examples/live#change-what-a-call-means).
- For an incompatible edit, restart **both** processes to keep it. This
  includes changes outside the selection, signatures, stored data, callback
  identities or exception behavior. Changes to field order, local statics and
  new instantiations can also need a restart. A fresh host frees old images.

## Live shaders

On x86-64 Linux or Apple Silicon, keep the native watcher running. In the second terminal,
**launch the game through the shader watcher** instead of running the
printed executable directly. Both watchers must use the same build tree:
the game checks the original shader bytes before accepting replacements.

```sh
nix develop -c env MOPPE_STUDIO="$PWD/build-ftlc/play.sock" \
  MOPPE_OPENING=none MOPPE_POINT=1 MOPPE_CLOCK=13.42 MOPPE_DAY=0 \
  MOPPE_WEATHER=clear SDL_AUDIO_DRIVER=dummy \
  bash tools/ftlc/bootstrap build-ftlc --shaders --watch --only present \
  --host build-ftlc/ftlc-linux/moppe-live -- \
  --windowed --window-size 640x360 --seed 123 \
  --world-size 2.5 --terrain-resolution 128
```

On Apple Silicon follow the [Metal setup](../tools/ftlc/README.md#live-shaders-on-vulkan-and-metal),
omit `nix develop -c` and use `--host build-ftlc/moppe-live`.

Take a baseline shot. In [present.cc](../moppe/renderer/shaders/ftlc/present.cc),
change `return rgba (mapped, 1.0f);` to `return rgba (mapped * 0.5f, 1.0f);`.
Save, wait for the matching **`NHAL: submitted frame F with shader revision N`**,
then take a second shot. The world should darken and the HUD should stay
bright. Undo and wait for the next submission before comparing again.

`FTLC N` means the compiler published the shaders. The game still needs to
build the pipelines and submit a frame. Submission confirms neither GPU
completion nor that a particular pass ran. For a change to both gameplay
and shading, wait for the native `rendered revision` **and** shader
`submitted frame` messages. The counters are independent. Either edit can
fail while the other goes live.

The ordinary desktop game already embeds all 236 FTLC world stages.
Repeat `--only` for related passes or omit it to watch them all.
A shared header save rebuilds its dependants
as one batch. Editing `terrain_bake` repaints the ground on the next
terrain update, even if the camera stays still. The horizon and near-canopy
caches also refresh when their own shaders change.

On `Keeping last shaders`, fix the error and save again. Restart both
processes for a host layout change. For shader-only runs, the
[shader guide](../tools/ftlc/README.md#live-shaders-on-vulkan-and-metal)
uses the ordinary Clang build and shows how to check the whole library.
