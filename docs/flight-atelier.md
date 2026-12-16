# Flight Atelier

`make flight` builds and runs a separate desktop app. On Linux, enter
`nix develop` first. The ordinary Moppe entry point stays in place. The
atelier links NHAL, SDL and small pieces of the project directly. Editing
the four flight shaders recompiles the embedded stages and relinks this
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
  The same rule can enforce a lower live limit.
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
