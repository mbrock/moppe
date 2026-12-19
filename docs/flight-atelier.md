# Flight Atelier

Flight is a test bench for Moppe. Run the game to play the adventure.
Use `make flight` to isolate the camera, terrain, walking and frame pacing.
On Linux enter `nix develop` first.

Both executables link the same compiled formation kernels, evolution
backend, hiker, survey renderer and [frame queue](../moppe/renderer/core/frame_queue.cc).
The lab supplies its own valley, tile streamer, camera, shaders and
two-hiker loopback scenario. Editing one of these leaves the game and
its vehicle assets out of the build. The headless core probe links the
same `moppe-game` as the desktop entry point. The CPU fingerprint and
bakers share `moppe-world` and do not require a shader compiler to run.

Fly the valley with **WASD**, **Q/E** for down/up, **Shift** to accelerate,
and arrows or a left drag to look. **F** lands or takes off. **P** pauses
the clock, as does **Space** in flight. **R** returns to the tour.
**1**, **2**, **3** change the maximum number of outstanding submissions
while flying or walking. **Esc** exits.

```sh
cmake --build build --target atelier-flight atelier-flight-tests
./build/atelier-flight-tests
./build/atelier-flight --size 960x540 --frames 6 --trace
./build/atelier-flight --start 30 --capture /tmp/valley.png
./build/atelier-flight --land path/to/land-v14-play-4096-123-HASH.arrows
```

`--frames N` runs without a window. The tour starts at `--start` seconds
and advances by `--step` seconds per submission (default 1/60).
`--capture` saves the last frame as a PNG with SDL 3.4 or newer. It
implies a one-frame run when used alone. A detached CAMetalLayer on Metal
still acquires drawables. Vulkan uses the device's offscreen images.

## Watch the ground form

Press **G**. A survey of seed 123 turns into a contour map, then a relief
model, then the landscape at the beginning of the tour. Press **G** again
after landing to raise the next seed. **Space** skips the remaining camera
move once the world and first set of pages are ready. **Esc** also works
during generation.

```sh
make flight FLIGHT_ARGS="--grow --resolution 2048 --seed 123"
./build/atelier-flight --resolution 512 --era 16 --capture /tmp/relief.png
./build/atelier-flight --grow --descent --frames 60 --capture /tmp/flight.png
MOPPE_OROGENY=cpu MOPPE_THREADS=4 ./build/atelier-flight --resolution 128 --frames 5
```

* `--seed`, `--resolution` and `--world-size` (kilometres) imply `--grow`.
  The default is 2048 samples on a side over ten kilometres. Use powers
  of two from 128 to 4096. `--land` reads an existing world instead.
* The solver honours `MOPPE_OROGENY=cpu|gpu|gpu-multigrid`. Use small
  lattices for the CPU reference. Local GPU and multigrid results have
  their own fingerprints. Use the same backend and parameters to compare
  runs. The tour uses the finished elevation column before road and river
  shaping, settlements, plants and the rest of Moppe's world construction.
* Scripted frames start at the first flight view, regardless of how many
  frames generation took. `--descent` plays the whole move before the
  scripted frames. `--era N` inspects one actual survey or evolution step
  from 0 to 40. It runs the solver through completion and holds that view.
  `--no-preview` disables the sketch, readbacks and interactive scheduling
  for a timing control.
* Compare `height_hash` with `terrain-orogeny-benchmark 512 123 40 1 gpu`
  for a 512-square run. `ready_ms` measures through delivery of the world.
  `flight_ms` includes the first tile batch and any camera move. Survey
  and flight intervals measure time between host submissions, including
  stalls, over up to the last 4096 intervals. They exclude the first
  frame and do not measure display refresh.

### Who waits for whom?

[Formation](../atelier/flight/formation.cc) is a second behavioral game.
Its first rule starts a small survey of the same seed. A second rule
accepts intermediate surfaces. Both hold off publication of the finished
world until their last report, even when the host missed several updates
between polls. The solver's result stays posted through that veto. Pressing
quit stops and joins the workers before releasing any borrowed storage.

The host alone runs each deck. Two NXT blocking workers take the sketch
and the full solver. Geology and terrain page batches split their own
independent work across cores. A worker only offers immutable results. It
never drives a deck, owns a drawable or uses the foreground command queue.
The [frame game](../moppe/renderer/core/frames.cc) continues to own all
presentation, including while the preview is on screen.

[Terrain generation](../atelier/flight/raise.cc) calls the same seeded
geology and stream-power code as the game. For a GPU run, the solver owns
a separate headless device. It reduces selected steps with the glacial
downsampling kernel on that same queue. Only the small map is read back
at an intermediate step. Large interactive steps break at pass and
drainage-order boundaries to give graphics a chance to run. Transient
parameters are re-uploaded after each split. The ordinary baker keeps
its batch schedule.

The [preview callback](../moppe/terrain/local_evolution.hh) offers a
synchronous copy at a completed step on either backend. The consumer
chooses which steps to keep and lends a destination for just that copy.
The GPU level reuses its ice pipeline. A multigrid level too small or
uneven for a whole-block reduction offers time alone. CPU reduction
includes the final partial row and column of an odd lattice.

The [buffer group](buffer-ownership.md) holds at most sixteen 256-square
height fields, 4 MiB in total. The first map samples the same geology at
the preview resolution. Later maps come from completed evolution steps.
The vertex shader interpolates two received maps. The camera can lag
the solver and never extrapolates an unseen step. The final field moves
to independent storage, so the survey and all its loans can disappear
while the flight continues.

## From the atelier into play

The [ordinary game](generated-world.md) shares the preview callback,
the same [relief renderer](../moppe/site/genesis.cc) and the frame rules.
Its [loading screen](../moppe/game/world_survey_hud.cc) adds a compass
and a measured stage readout, uses four plates and follows the newest
available pair. The camera has a separate clock to ease over slow frames.
It can show a saved world while its other fields are still being read.
See [capture instructions](features.md) for `MOPPE_SURVEY_CAPTURE`.
The flight app retains its scripted descent and direct inspection of
individual eras.

## Bring the flight down to ground level

Press **F** to find a bank below the camera. **WASD** moves the hiker,
**Shift** runs and **Space** jumps. In deep water **Q** dives and **E**
or **Space** rises. Use the same arrows or mouse drag to turn. Press
**G** while walking to start the next seed on foot.

```sh
make flight FLIGHT_ARGS="--walk"
make flight FLIGHT_ARGS="--resolution 512 --duet"
./build/atelier-flight --duet --start 2.45 --capture /tmp/jump.png
./build/atelier-flight --duet --frames 361 --limit 1 --capture /tmp/bank.png
```

In scripted runs, `--walk` follows a repeatable walk, run, jump and turn.
`--start` advances the simulation to the requested point. The last example
ends at tick 720, six seconds into the walk. The shadow, reflection and
main passes all use a single deformation of each hiker per frame.

`--duet` runs a second host here with its own walker, deck and socket.
The second walker follows a script even when you take the controls.
For two independent processes on **the same computer**, use separate
terminals with opposite ports and identical terrain options.

```sh
./build/atelier-flight --pair 30211:30212
./build/atelier-flight --pair 30212:30211
```

This is a two-player pose experiment on IPv4 loopback. The main game's
discovery, relay, vehicle protocol and shared world state stay separate.
Each host sends 30 reports a second. Only the paired port and the same
landscape fingerprint can supply a pose. Playback interpolates at a
50 ms delay on the sender's clock and expires after one second of
simulation silence. The two scripted hosts also share a time origin
and exchange their starting poses at tick zero.

### Which rules belong together?

The [trail](../atelier/flight/trail.cc) advances the game's
[Walker](../moppe/shared/walker.cc) at 120 Hz. Both programs submit the
same contact, water, gear and control facts to its NXT rules. A jump has
priority. Losing the ice vetoes skates but still permits a jump in boots.
Swimming vetoes both and offers a stroke. Exactly one action drives the
capsule and gait. The [ground probe](../atelier/flight/path.cc) samples
the same two-metre grid and diagonal used by the innermost rendered pages.
A completed pose drives the camera and, in a duet, the radio rule.

Packet receipt is a delayed request. Its [buffer loan](buffer-ownership.md)
can wait behind the clock rule until a tick lets it through. An early
packet cannot move a boot halfway through recording a frame. A delayed
frame cannot start an extra simulation step. A test moves delivery times
relative to the two clocks while checking the reconstructed stride.

Rules that need to veto one another share an event type and a decision.
A trail, a survey and a frame have different clocks and different reasons
to stop. The host pumps them side by side and passes settled observations
between them. Keep these pumps outside the rules themselves. A rule must
never drive another deck recursively.

## What makes the fourth frame legal?

Follow [frames.cc](../moppe/renderer/core/frames.cc) with `--trace`. The trace
itself is a b-thread that waits for every selected event. A typical
three-slot Metal run includes this sequence.

```text
submitted frame=3 slot=2
tick 960x540 limit=3
retired frame=1 slot=0
acquire frame=4 slot=0
acquired frame=4 slot=0
recorded frame=4 slot=0
present frame=4 slot=0
submitted frame=4 slot=0
```

* The drawing rule requests the next allocator. The pacing rule vetoes
  acquisition until a window offer arrives. One offer buys one attempt.
* One input thread listens across the whole lease. After `acquired`,
  the game is quiescent and the caller records the command stream. The
  caller returns the same serial and allocator to `present`, which
  offers `recorded`. The drawing rule requests `present` only then.
  The input subscription stays alive through the handoff so acquiring
  a drawable does not require cancelling a coroutine every frame.
* Each allocator has its own rule. Submission starts an `exec` watching
  the queue serial and vetoes that slot's next acquisition. Its completion
  posts `retired`. If one timeline sample covers several frames, the budget
  rule holds later retirements until their predecessors have been selected.
  The same rule can enforce a lower live limit. A retirement returns the
  draw list loan for that serial to a [bounded buffer group](buffer-ownership.md).
  The CPU writes the four lists directly in mapped upload memory.
* Only the surface rule resizes, acquires and ends frames. The drawable
  lives from successful acquisition through submission. A miss consumes
  the offer and retries the same serial later. A minimized window blocks
  acquisition while the host continues to process events.
* A pending request lives across polls. The host can sleep on its oldest
  watch for up to four milliseconds between input checks. Quit stops
  requests and drains outstanding work. The native acquire and present
  calls can still block. NHAL retains its own allocator safety checks.

The queue serial measures execution. A physical allocator, a swapchain
image and an image reaching the display have separate lifetimes. The
tests deliberately rotate four images through three allocators, start at
both Metal's and Vulkan's slot origin, and compare thousands of offers
against a separate admission calculation.

## One queue, two callers

[FrameQueue](../moppe/renderer/core/frame_queue.cc) owns NHAL admission,
submission and drain in both programs. Flight calls `try_begin` with its
current window and limit. It can go back to polling input, surveying or
processing network packets between attempts. The world renderer calls
`begin` for an already simulated tick and waits on the same offer. A resize event can immediately
update the layout without acquiring an image. An attempt can span
loading, gameplay or a capture, each of which keeps its own passes.
After a play tick, a full ring waits for its oldest live watch. A missed
drawable returns control to the platform. Capture readbacks can still
finish before leaving the frame. The SDL host drains on exit.

On Metal or Vulkan, try `MOPPE_FRAME_LIMIT=1`, `2` or `3`. The default
is the physical allocator count. `MOPPE_FRAME_REPORT=1` prints a summary
on exit. The peak counts selected submissions awaiting retirement.
`rules_us/frame` is elapsed host time per submission in admission and
return, including timeline queries. Waiting and native begin/end
calls are timed separately. Display timing,
native presentation and input latency are separate measurements.
Devices without a completion timeline keep pacing inside NHAL.

```sh
MOPPE_FRAME_LIMIT=2 MOPPE_FRAME_REPORT=1 tools/record /tmp/bend.mp4 cruise
```

To work on the protocol without either renderer, run the shared tests.

```sh
cmake --build build --target moppe-runtime-tests
./build/moppe-runtime-tests
```

[Process](../moppe/runtime/process.hh) owns a suspended NXT root and its
deck. The first pump starts it. Each turn runs to quiescence. It can
poll a service for ready work, and only shutdown may block to join a
borrower. This lifetime is shared by the frame rules, menus, letters,
world arrival and the terrain and hiking experiments.

A host delivers input between turns through an
[NXT inbox](../nxt/src/nxtrt/inbox.hpp). Window offers, GPU completions,
trail ticks and survey plates all use this path. A send wakes a parked
reader. The deck runs it on the next pump. A GPU slot stays protected
after delivery until the rules select its retirement in serial order.
Workers queue their plates under a lock and the host releases the lock
before sending them. Only the deck thread touches an inbox.

## What streams?

[Tiles](../atelier/flight/tiles.cc) keep seven nested grids of 32-cell
patches. The finest samples are two metres apart. The largest grid spans
32.768 km. Of 448 fixed GPU page addresses, 352 are active at once. The
worker samples just the missing strips. The current cover stays intact
until its replacement can be installed together. During a late scroll,
the morph centre stays in the common valid interval. Every patch edge
meets the actual parent triangles and their interpolated slopes.

The valley is procedural. For an Arrow land file, the CPU holds the
decoded elevation column and samples it periodically. Both sources use
the same moving GPU pages. The final scripted frame waits for the correct
pages so changing frame limits cannot change a still.

## Keeping NXT mergeable

[NXT](../nxt/) is a full-history subtree of
[mbrock/nxtui](https://github.com/mbrock/nxtui). A regular clone is enough.
The [game contract](../nxt/docs/rt-game.md) and its conformance tests live
upstream. Keep Moppe-specific rules outside that prefix. Use the same
unsquashed history in both directions.

```sh
git subtree pull --prefix=nxt git@github.com:mbrock/nxtui.git main
git subtree split --prefix=nxt
# After checking changes and testing the split, to send NXT work upstream
git subtree push --prefix=nxt git@github.com:mbrock/nxtui.git main
```
