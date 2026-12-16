# Flight Atelier

`make flight` builds and runs a separate desktop app. On Linux, enter
`nix develop` first. The ordinary Moppe entry point stays in place. The
atelier links NHAL, SDL and small pieces of the project directly. Editing
the flight shaders recompiles the embedded stages and relinks this
app without building the world renderer or any generated vehicle models.

Fly the valley with **WASD**, **Q/E** for down/up, **Shift** to accelerate,
and arrows or a left drag to look. **Space** pauses the clock. **R** returns
to the tour. **1**, **2**, **3** change the maximum number of outstanding
submissions while flying. **Esc** exits.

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
The [frame game](../atelier/flight/frames.cc) continues to own all
presentation, including while the preview is on screen.

[Terrain generation](../atelier/flight/raise.cc) calls the same seeded
geology and stream-power code as the game. For a GPU run, the solver owns
a separate headless device. It reduces selected steps with the glacial
downsampling kernel on that same queue. Only the small map is read back
at an intermediate step. Large interactive steps break at pass and
drainage-order boundaries to give graphics a chance to run. Transient
parameters are re-uploaded after each split. The ordinary baker keeps
its batch schedule.

The [buffer group](buffer-ownership.md) holds at most sixteen 256-square
height fields, 4 MiB in total. The first map samples the same geology at
the preview resolution. Later maps come from completed evolution steps.
The vertex shader interpolates two received maps. The camera can lag
the solver and never extrapolates an unseen step. The final field moves
to independent storage, so the survey and all its loans can disappear
while the flight continues.

## What makes the fourth frame legal?

Follow [frames.cc](../atelier/flight/frames.cc) with `--trace`. The trace
itself is a b-thread that waits for every selected event. A typical
three-slot Metal run includes this sequence.

```text
submitted frame=3 slot=2
tick 960x540 limit=3
retired frame=1 slot=0
acquire frame=4 slot=0
acquired frame=4 slot=0
present frame=4 slot=0
submitted frame=4 slot=0
```

* The drawing rule requests the next allocator. The pacing rule vetoes
  acquisition until a window offer arrives. One offer buys one attempt.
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
