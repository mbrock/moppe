# Profiling Moppe shaders on the M5

`tools/metal-profile INPUT.gputrace OUTPUT.gputrace` opens a captured
frame in `/Applications/Xcode-beta.app`, profiles it in serial execution,
chooses **File → Export…** with **Embed performance data** enabled, and
prints the ranked shaders as JSON. Set `DEVELOPER_DIR` to another Xcode
installation to override both the GUI and Swift toolchain for that command.
Use `--overlapping` to request automatic overlapping replay. With one argument
it reads the embedded profile from an existing export. Both forms check
that the complete shader table contains a positive cost.

For register pressure, run `tools/metal-profile --compiler INPUT.gputrace`
on the raw capture. This replays the frame in `gpudebug` at medium GPU
state with overlapping execution. It does not open Xcode or need an
export. Each row includes the stage, instruction count, texture reads,
temporary register count and spilled bytes. This mode queries all stages,
even those with no timing samples. Compare the same function and pipeline
across replays. The row IDs are local to a single profile. Instruction
counts describe the compiled program. A branch can skip many of those
instructions on an actual pixel.

## Repeat the forest and water routes

On macOS, build the RelWithDebInfo game and run these from the repository
root. Each invocation takes a new output directory. The scenes are
`flight` (the start of the 120-second drone tour), `walk` (a first-person
walk through a spruce and birch stand), and `boat` (out over open water).

```sh
run=$(mktemp -d "${TMPDIR:-/tmp}/moppe-routes.XXXXXX")
cmake --build build --target moppe
for scene in flight walk boat; do
  tools/metal-scene "$scene" "$run/$scene-live"
  tools/metal-scene "$scene" "$run/$scene-system" --system-trace
  tools/metal-scene "$scene" "$run/$scene-detail" --breakdown
  tools/metal-scene "$scene" "$run/$scene-trace" --capture
  tools/metal-profile --serial "$run/$scene-trace/frame.gputrace" \
    "$run/$scene-trace/profiled.gputrace" > "$run/$scene-trace/shaders.json"
done
```

These three routes use seed 123, the 10 km world at 4,096 samples, fair weather
at 11:00, a 960×540-point window, fixed 0.5 render scale and shader
temporal resolve. On the 2× M5 screen that gives a 960×540 internal
scene and 1920×1080 drawable. The simulation advances 1/60 s per drawn
frame. The walk begins at map coordinates (9539.3, 1985.7), heading 180°.

`game.log` records GPU pass timings in 120-frame blocks after world ready.
`timings.json` averages reports two through six by default (600 frames).
Use `--frames 3600` for one minute at 60 Hz. The count must be a positive
multiple of 120. Discard the first report after world ready for warmup
(that block can include loading frames). An extra block at the end
drains delayed GPU timings and display callbacks. Use the
ordinary run for total GPU pass time. The breakdown run starts separate
encoders for terrain, tree tiers, undergrowth and water, which changes
tile load/store and hidden-surface removal. The capture run records one
layer frame after the third report, then saves a nearby view and its
camera and sunlight in `view.png` and `view.json`.

The system trace records four seconds with Xcode Instruments' Metal
System Trace template. Open `gpu.trace` in Instruments to inspect the live
timeline. The tool checks the exported GPU intervals for the Moppe PID and
reports median and p95 active GPU milliseconds per frame in `timings.json`,
alongside the share of recorded time in each GPU performance state.
It merges overlapping vertex, fragment and compute intervals and drops the
first and last numbered frame. For the ordinary scene encoder,
`mean_active_ms` also partitions that time into main-scene vertex only,
fragment only, their overlap, and time with neither stage active. Those
four means add up to the whole-frame mean. Use them to locate a change
seen in the whole-frame median.

On this M5, Xcode 27.2 (27B52) repeatedly crashed inside
`APSTraceData::ProcessClique` while analyzing the boat frame, including
with serial execution on macOS 27.3 RC. Xcode 27.3 beta 2 (27C5035i)
profiled that same capture in three fresh launches. Each medium-state
serial export contained 92 shader rows. The water fragment accounted
for 16.2–16.9% of shader samples and the water vertex for 4.57–4.67%.
Serial execution separates pipeline stages and changes their timing.
Use these samples to identify shaders alongside the live pass timings.

### Riding through birch woods on the M5

`ride` follows a motorcycle from the grass onto road 83274 in the 80 km
world (seed 129, local GPU land, 4,096 samples, route graph on, 14:30).
The HUD stays visible. Use the same land cache on both builds. A road
identifier is specific to the generator and its settings.

```sh
run=$(mktemp -d /tmp/moppe-ride.XXXXXX)
tools/metal-scene ride "$run/play" --adaptive --system-trace
tools/metal-scene ride "$run/large" --window-size 1280x832 \
  --adaptive --system-trace
tools/metal-scene ride "$run/locked" --system-trace
tools/metal-scene ride "$run/720" --window-size 960x540 \
  --render-scale 0.666667 --resolve shader
tools/metal-scene ride "$run/frame" --capture
```

With `--adaptive` the game uses the display clock, the normal resolution
controller and automatic reconstruction. Otherwise the input is pinned
at half drawable width and height by default. Set `--render-scale` between
0.25 and 1 to lock another size. The 720 example draws 1280×720 into
1920×1080 at 2× density. Fixed runs advance one video step per frame for
repeatable comparisons. Add `--realtime` to run the same fixed resolution
on the gameplay clock. Check `simulation_clock` in the report.
For this ride the locked run uses MetalFX on a compatible Mac by default.
Captures default to the portable shader so Xcode can replay them without
the MetalFX service. Set `--resolve shader`, `--resolve metalfx` or
`--resolve auto` to choose explicitly.

Read `drawable` in `timings.json` for the actual pixels. macOS can make a
window smaller than requested. `viewport` excludes the black bars on a
wide screen. Both sizes come from the latest completed timing block.
`scene_sizes` records the internal size at the end of each 120-frame
block. In `instruments_gpu_active`, `over_60hz_frames`
counts complete frames with more than 16⅔ ms of active GPU work and
`over_15ms_frames` counts those above the controller's 60 Hz target.
These numbers exclude CPU stalls, presentation and idle gaps. Do not
infer a displayed frame rate from them.

The tool sets `MOPPE_NHAL_TIMINGS=frames` to measure two clocks. Each
reports throughput, median, p95, p99 and maximum frame spacing, and
the number of gaps over 20 ms. Use a plain run for cadence. Instruments
adds overhead and `--capture` omits cadence because it stalls submission.

- `submission` measures when the game hands frames to the GPU on the
  host's steady clock. This includes time spent waiting for drawables.
- `presentation` measures when Metal reports the drawable appeared on
  screen (`presentedTime`). The host reads the clock's observation ring
  16 submissions later and the tool matches by serial, including the
  boundary just before the first timed frame. A missing or non-increasing
  timestamp is reported instead of computing a rate from predictions.
  At 60 Hz, a 33.33 ms interval means a frame held for two refreshes.

For runs without a capture, `scene_frames` counts all timed submissions by
scene size and `resolve_frames` counts them by reconstruction method.
A fixed run fails if the input size changes during measurement.
`mean_scene_pixels` is the frame-weighted mean of width × height. Use
it for adaptive comparisons. A controller can change step several times
between readings in `scene_sizes`. The timing arithmetic can
be checked on any platform with `python3 tools/metal_scene_test.py`.

With `--frame-costs`, the tool also writes `frames.csv` and a
`gpu_elapsed` summary. The CSV joins each measured submission to its
Metal commit feedback, pass counters and actual presentation by serial.
All intervals are in milliseconds. Blank entries mean that a pass was
absent or a measurement was unavailable. The warmup contributes only the
initial timestamps. The game allocates a fixed 32-slot history when
`MOPPE_METAL_FRAME_COSTS=1` is set and reports it with
`MOPPE_NHAL_TIMINGS=frames`. The feedback handler never prints.

- `app_ms` runs from the preceding submission report to frame entry.
  `slot_ms` covers the in-flight fence and resource collection.
  `drawable_ms` times acquisition. `encode_ms` ends at queue commit.
- `queue_ms` runs from commit to GPU start. `gpu_ms` spans the whole
  command buffer on the GPU, including gaps between passes.
  `gpu_gap_ms` is the signed time since the preceding GPU end.
  `pass_ms/` columns sum repeated labels within a frame.
- `display_wait_ms` runs from GPU end to presentation. `display_ms` is
  the interval between consecutive presentations. Compare it with the
  preceding GPU times and **later** drawable waits. A full queue can
  hide several over-budget frames before a refresh is missed.
- `prior_8_gpu_ms` averages the preceding eight GPU durations, excluding
  this frame. `long_intervals_with_history` counts display gaps over 20 ms
  with that history intact. `long_intervals_after_gpu_overrun` counts
  how many followed an average above 16.67 ms. These are associations.
  A delayed presentation alone cannot identify a slow shader.

For a capture late in a ride, `--capture --capture-at 3240 --frames 3240`
asks for the next GPU frame after the 27th 120-frame block, including
warmup. The capture request itself takes time. Use a separate plain run
for cadence and check the recorded view before comparing shaders.

#### December 18, 2026 · slow frames on the M5 gameplay clock

The question was whether the birch road holds 60 Hz at **1152×694**.
The window manager gave this Mac a 2560×1542 drawable. Every timed
frame used 799,488 input pixels. These rides kept the HUD, lens,
foliage, shadows and reconstruction on. They used AC power and the
normal game clock. The presentation interval comes from Metal's
`presentedTime`. The GPU time below spans a whole command buffer,
including gaps between passes.

```sh
run=$(mktemp -d /tmp/moppe-clock.XXXXXX)
measure_game_clock() {
  name=$1
  shift
  tools/record-slot tools/metal-scene ride "$run/$name" \
    --window-size 1280x832 --render-scale .45 --realtime "$@"
}
measure_game_clock portable --resolve shader --frames 7200 --frame-costs
measure_game_clock hardware --resolve auto --frames 3600 --frame-costs
measure_game_clock plain --resolve shader --frames 3600
measure_game_clock default --resolve auto --frames 3600
measure_game_clock late --resolve shader --frames 3240 --capture-at 3240 \
  --capture
```

**Where the stalls came from.** In the first MetalFX ride all 18 gaps
over 20 ms fell in the last ten seconds. Each followed eight frames
averaging over budget on the GPU. Each had under 0.1 ms of idle time
before it. The long wait acquiring a drawable was **two submissions
later** in all 18 cases. The queue had filled. By comparison, a
separate portable trial had an 83.33 ms display interval on a frame
that took 13.42 ms on the GPU. That frame waited 100.67 ms between
GPU completion and presentation. The host waited 90.45 ms acquiring
a drawable two submissions later. A wait at that call alone gives
little information about the cause.

**What changed.** The near shadow projections used to submit 625 m
patches on this map. The same quarter-cell lattice now uses 156.25 m
tiles and keeps the full depth of the light volume. The ground and
canopy test the projected side planes on grids of at most 32×32
quads. Their sample positions, diagonals and morph distances stay
the same. A batch takes at most 128 origins from a fixed array.
Sharing six strip widths with water reduced the index buffers from
2,639,504 to 191,184 bytes, excluding the separate road mesh.

Two captures at the same camera pose on the late stretch used
`(77937.99, 92.58, 29248.71)` m, heading 81.21°, pitch −24.70°,
72.5° field of view and 25.19 m focus. The player and HUD were hidden.
Xcode replay ran with portable reconstruction because the MetalFX
replay service crashed. The distant canopy went from 238 draws to
four, terrain shadows from nine to three, near terrain from one to
two and far terrain from 11 to 12. The road, near and far fragments
still had zero spills. The stored camera states matched exactly.
Use settled stills to compare pixels, since the capture command itself
can interrupt the temporal history.

**Paired measurements.** Two temporary experiments alternated four
settings in successive groups of four frames. Each gave 599 complete
groups. Trimming 10% at each end of the paired differences gave
0.087 ms saved in the sun shadow pass and 0.044 ms in the isolated
terrain pass. Avoid adding split-pass timings to predict cadence.

A final build varied shadow and camera tiling independently in a
single ride with the normal scene encoder. It reused the new shader
interface in all four cases. The control used the old strip widths
and one draw per canopy and shadow tile. Comparing both changes on
and off across 539 complete groups, the trimmed GPU difference was
-0.214 ms (median -0.196 ms), and host encoding changed by -0.043 ms.
This measures the grid and batching decisions on the same renderer.

**Presentation.** A gap is one interval over 20 ms. An interval can
span more than one missed refresh. All times are in milliseconds. Both
early portable controls held 60.00 FPS for 5,400 frames each. Later,
macOS reported a thermal state of `fair`. Run-to-run differences
exceed the isolated savings. These samples do not establish the
cause of changes in GPU speed.

| Build and resolve | Frames | FPS | Gaps | Max interval | GPU mean | GPU p99 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Early control A, portable | 5,400 | 60.00 | 0 | 16.67 | 12.95 | 14.75 |
| Early control B, portable | 5,400 | 60.00 | 0 | 16.67 | 13.05 | 15.04 |
| Early control, MetalFX | 3,600 | 59.70 | 18 | 33.33 | 14.95 | 18.49 |
| Grid trial, portable | 3,960 | 59.94 | 1 | 83.33 | 13.05 | 14.95 |
| Warm control, MetalFX | 3,600 | 55.36 | 302 | 33.33 | 17.76 | 23.85 |
| Shared grids, MetalFX | 3,600 | 57.92 | 129 | 33.33 | 16.69 | 20.86 |
| Shared grids, portable | 7,200 | 59.80 | 24 | 33.33 | 14.70 | 18.28 |
| Repeat, MetalFX | 3,600 | 55.21 | 312 | 33.33 | 17.83 | 23.19 |
| Local plain, portable | 3,600 | 59.65 | 21 | 33.33 | – | – |
| Local plain, MetalFX | 3,600 | 54.66 | 352 | 33.33 | – | – |

The 7,200-frame portable ride had 24 gaps. Ten arrived between
105.57 and 106.62 seconds. Across the eight frames preceding each gap,
GPU time averaged 18.09 ms compared with 14.70 ms on the full ride.
The main scene alone rose from 8.76 to 11.64 ms, accounting for about
85% of the difference. Temporal reconstruction, including neighbourhood
bounds, rose from 0.67 to 0.73 ms. The windows overlap when gaps are
close together. The same source frame can therefore count toward more
than one gap.

The 62 frames displayed from 105.5 to 106.7 seconds averaged
18.54 ms of GPU time. A sliding window of 60 submissions peaks
slightly earlier, at serials 6431–6490. That window averaged
18.66 ms on the GPU, including 11.95 ms in the main scene.
The previous 60 averaged 14.75 ms and 9.15 ms respectively.
Mean time from commit to GPU start grew from 0.38 to 6.72 ms.
The main scene still needs a closer look here. Its single timing
cannot separate terrain, undergrowth and trees.

The warm MetalFX control had 300 gaps with a complete eight-frame
history. The first changed MetalFX ride had 128 and its repeat had
309. All followed a GPU average over 16.67 ms.

The two plain runs disabled per-frame cost logging and used the local
checkout with independent gameplay edits. The other rows use the same
upstream game revision. Automatic resolution and the default choice
of reconstruction remain unchanged. The portable shader took 0.66 ms
for both temporal passes combined in the plain run. The MetalFX pass
averaged 2.68 ms. These are separate rides. Neither held 60 Hz
throughout, so the results do not justify a change of default.

**Images.** Each pinned comparison used the same internal resolution
and a 2560×1542 output. The birch road with its lens changed 20 pixels
by more than eight levels in at least one 8-bit channel, versus 24
between two original runs. The verge gave 364 versus 333. The snow
close-up gave one versus four. On the asphalt, a capture with a
different initial sun visibility gave 16,104 changed pixels. Matching
the camera and lighting state gave 22, versus 38 in the control.
The low sun and uncached ground views gave five and 28 pixels
respectively. These two views had no repeat control.
We left out a grass specialization that moved 22,692 pixels past
that threshold in the same birch-road view without the lens.

#### December 18, 2026 · road and terrain on the M5

The ride above at a fixed 0.45 drew **1152×694 into 2560×1542**. The
HUD, lighting, foliage, lens effects and temporal reconstruction stayed
on. Use the same seed, cache and power source for both runs. The Mac
was on AC power for this series. The earlier portable TAA measurements
below were on battery.

```sh
run=$(mktemp -d /tmp/moppe-road.XXXXXX)
measure_road_ride() {
  name=$1
  shift
  tools/record-slot tools/metal-scene ride "$run/$name" \
    --window-size 1280x832 --render-scale .45 --resolve shader "$@"
}
measure_road_ride video --frames 3600
measure_road_ride game --frames 3600 --realtime
measure_road_ride raw --capture
tools/record-slot tools/metal-profile --compiler \
  "$run/raw/frame.gputrace" > "$run/shaders.json"
```

**Compiler results.** Two full game captures, 103 entries each. The
road and terrain programs in the captures match the ones used for the
timed rides. All four programs kept the same texture read counts. The
corresponding vertex stages had zero spill bytes in both captures.

| Fragment | Instructions | Temp registers | Spilled bytes | Texture reads |
| --- | ---: | ---: | ---: | ---: |
| Road ribbon | 14,373 → 12,961 | 126 → 122 | 96 → 0 | 76 |
| Near terrain | 7,730 → 7,590 | 126 → 115 | 48 → 0 | 67 |
| Far terrain | 2,989 → 3,004 | 86 → 80 | 0 → 0 | 25 |
| Terrain material bake | 10,489 → 10,283 | 126 → 126 | 384 → 16 | 60 |

The shaders read sky, horizon and bounce light just before shading. This
keeps those values out of the registers needed for road paint, rock
and snow. A bridge deck and its live paint now share the same asphalt
evaluation. Both terrain rings use the same ledge and powder rules.
Short rays in clear air keep their distance fog and skip the three
height integrals when both sources of mist are zero. The separate
cache fill finishes the asphalt gradients before reading the ground
layers. This stage accounted for under 0.5% of shader samples in each
capture. Moving footpath shading to the other side of the built-road
branch kept the 16-byte spill. The original path blend stays in place.

**Paired GPU costs.** A temporary build alternated pipeline states
on adjacent frames, reversing the order regularly. With the normal
scene encoder and all changed shaders including the material bake, the
timed passes summed to 15.86 ms before and 15.61 ms after on average
across 229 complete pairs. The median paired saving was 0.246 ms.
One concurrent log write interrupted the first run. Only pairs with
complete per-pass readings after warmup were used.
A second run recorded 232 complete pairs and measured 16.04 ms before
and 15.66 ms after. Its median paired saving was 0.342 ms.

A separate run split the terrain into its own encoder. The first
change alone, delaying lighting and shortening material lifetimes,
took it from 2.216 to 2.186 ms. Starting with that revision, another
experiment rotated five variants in 299 groups. Sharing the asphalt
and skipping inactive work saved a further 0.085 ms on the terrain
encoder and 0.202 ms on the sum of timed passes. These are 10% trimmed
means of within-group differences. The bake stayed fixed for those
groups. Splitting encoders changes visibility and tile traffic.

**Presentation.** Each row measures 3,600 consecutive presented
intervals. The GPU column sums the timed passes. Both revisions used
the same upstream game code.

| Revision | Resolve | Clock | FPS | Gaps >20 ms | p99 | GPU |
| --- | --- | --- | ---: | ---: | ---: | ---: |
| `b372d6da` | Portable | Video | 57.17 | 178 | 33.33 ms | 15.99 ms |
| `ddbf5e73` | Portable | Video | 59.95 | 3 | 16.67 ms | 14.27 ms |
| `ddbf5e73` | Portable | Game | 58.97 | 63 | 33.33 ms | 14.99 ms |
| `ddbf5e73` | MetalFX | Video | 56.99 | 190 | 33.33 ms | 16.77 ms |

An earlier run of the same original build reached 59.93 FPS. In the
repeat above, 146 of its 178 long intervals fell in one ten-second
stretch. On the optimized build with a simultaneous browser build,
the portable path measured 57.14 FPS on the video clock and 58.30 on
the game clock. The spread between runs is larger than the paired
shader saving. Use these rides to judge cadence on this machine.
Use the paired samples to estimate the change in shader cost.

The optimized game-clock ride still missed 63 refreshes. Three
120-frame blocks accounted for 56 of them. The host logged 63 waits
over 21 ms acquiring drawables during the measurement. That identifies
where the host waited. It cannot separate GPU work from display pacing.

**Image checks.** Fifteen pairs of pinned views included low asphalt,
gravel, wheel tracks, the verge, rain, morning fog, snow and the live
terrain fallback. For these stills the HUD and depth of field were off.
Eight scenes also had a second original run to estimate variation.
Out of 3,947,520 pixels, 40 on the birch road changed by more than
eight levels in any 8-bit colour channel, versus 37 between originals.
On the verge the counts were 423 and 443, and on the snow close-up
both were two. Wind and weather make comparisons of independent
captures sensitive to timing.

#### December 18, 2026 · portable temporal reconstruction on the M5

The 80 km ride uses the same land, HUD, lighting and vegetation settings
as the clipping experiment below. At a locked scale of 0.45 the Mac
draws **1152×694 into 2560×1542**. The frame controller is off. Select
`shader` explicitly to measure the portable path. Fixed `auto` still uses
MetalFX where available.

```sh
run=$(mktemp -d /tmp/moppe-temporal.XXXXXX)
cmake --build build --target moppe
xcrun swift tools/metal-temporal-test.swift
for method in shader metalfx; do
  tools/record-slot tools/metal-scene ride "$run/$method" \
    --window-size 1280x832 --render-scale .45 --resolve "$method" \
    --frames 3600
done
MOPPE_HITCH_MS=21 tools/record-slot tools/metal-scene ride "$run/game" \
  --realtime --window-size 1280x832 --render-scale .45 --resolve shader \
  --frames 3600
tools/record-slot tools/metal-scene ride "$run/automatic" \
  --window-size 1280x832 --adaptive --frames 3600
```

**Displayed frames.** Each fixed run below covers 3,600 consecutive
Metal presentation intervals on battery. The reconstruction column
sums the two portable passes or measures the hardware pass. The GPU
column sums all timed passes. The video clock follows a repeatable
route. The game clock advances with elapsed time and can cover slightly
different ground.

| Build | Method | Clock | FPS | Gaps >20 ms | p99 | Reconstruction | GPU |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: |
| `e5703666` | Portable | Video | 58.74 | 77 | 33.33 ms | 0.69 ms | 16.00 ms |
| `e5703666` | MetalFX | Video | 51.86 | 565 | 33.33 ms | 2.74 ms | 18.71 ms |
| `db20b21f` | Portable | Video | 57.99 | 125 | 33.33 ms | 0.67 ms | 16.31 ms |
| `db20b21f` | MetalFX | Video | 49.98 | 722 | 33.33 ms | 2.85 ms | 19.40 ms |
| `db20b21f` | Portable | Game | 57.72 | 142 | 33.33 ms | 0.69 ms | 16.48 ms |

**The fixed size still misses 60 FPS.** In the lightest 600 frames of
the final game-clock run, the main scene averaged 9.09 ms and every
interval was under 20 ms. In the last 600 frames the scene averaged
10.76 ms and there were 41 long intervals. The host logged 145 turns
over 21 ms during measurement. In 143 of them, acquiring a drawable
alone exceeded 21 ms. GPU clocks and load vary between runs, so use
paired measurements for small changes.

The roughly two milliseconds saved against MetalFX mostly come from
the choice of method. A separate instrumented run interleaved old and
new portable shaders in pairs over 600 frames. The 591 samples gave
0.201 → 0.138 ms for the neighbourhood and 0.529 → 0.549 ms for the
resolve. Choosing the surface before fetching its velocity paid for
more accurate reconstruction. The paired run measures cost only. Each
method needs its own uninterrupted history to judge its output.

**Image quality.** A local replay saved the game's linear HDR colour,
reversed depth, velocity and frame constants. Both portable versions
ran on those identical inputs, with separate histories. The reference
was the original game rendering at full drawable resolution with
portable TAA. MetalFX ran separately at 0.45. The comparison uses frames
before lens effects and tone mapping. These scores depend on scene detail
and jitter. They help choose between filters on the same view.

For each pixel with linear luminance Y, compare `255 sqrt(Y / (Y + 0.09))`.
Here Y uses the Rec. 709 coefficients and a zero lower bound. Exclude
the outer five pixels. The edge column takes the mean absolute error
where the reference forward gradient exceeds eight levels. The contrast
column compares total absolute horizontal and vertical differences with
the reference. Higher contrast can also mean aliasing. Each cell lists
the old portable shader, the new one and MetalFX, in that order.

| Camera | Mean error ↓ | Edge error ↓ | Contrast vs reference |
| --- | ---: | ---: | ---: |
| Still road | 5.60 / 5.15 / 5.29 | 10.73 / 9.58 / 9.70 | 55 / 72 / 100% |
| Pan | 6.25 / 5.80 / 5.72 | 12.83 / 11.75 / 11.51 | 61 / 72 / 75% |
| Fast turn | 6.90 / 6.66 / 6.92 | 12.36 / 11.82 / 12.43 | 59 / 65 / 73% |
| Passing trunks | 6.45 / 6.12 / 6.46 | 13.82 / 12.90 / 13.67 | 59 / 71 / 83% |
| Still, full size | 4.95 / 4.57 / 4.63 | 10.18 / 9.14 / 9.13 | 55 / 71 / 98% |
| Riding, full size | 6.18 / 6.06 / 6.23 | 10.19 / 9.85 / 10.16 | 55 / 63 / 66% |

The first four views used a 648×389 scene and 1440×864 output. They
cover 28 still or 20 moving frames after warmup. On the still road
the mean absolute change between frames fell from 0.400 to 0.273
levels, against 0.282 for MetalFX.

The last two rows each use 28 frames at 1152×694 into 2560×1542. On
the still road, frame-to-frame change fell from 0.370 to 0.272 levels,
close to MetalFX at 0.268. MetalFX still resolves finer foliage and did
best on the pan. Independent rides differed in camera position by up to
four centimetres around 5.5 seconds, enough to move the near road by
several pixels. The riding comparison therefore plays back one recorded
set of camera positions, directions and fields of view on all three
paths.

The offscreen Metal test measures two output pixels straddling a
stationary step at 2× magnification. Across the eight phases of the
eighth jitter cycle, the old shader retained 43–44% of the step
contrast and the new one retained 67–69%. The test requires at
least 60%, limits each pixel's variation to 4% of the step and checks
that replacing the step with a flat surface erases it in one frame.

**GPU replay.** Xcode's overlapping replay of `7bce5046` at the medium
GPU state sampled three of ten cores. The neighbourhood and resolve
accounted for 0.84% and 3.42% of shader samples. Neither spilled. The
sward canopy took 7.51% and depth of field took 7.49%. The latter
compiled to 912 instructions. In a second replay after the lens change
in `db20b21f` it compiled to 824 instructions. Both versions use the same
disc radii, four or eight taps and their order. In its own paired test
the pass fell from 1.038 to 0.952 ms. Across six frames from each of
five views and three blur radii, four of 209,295,360 pixels changed by
more than 0.001 in any linear HDR channel. The largest change was 0.00641.

In that second replay the neighbourhood and resolve together accounted
for 4.40% of shader samples and still had no spills. The canopy took
7.64%, the road ribbon 7.11% and terrain 6.12%. The latter two spilled
96 and 48 bytes respectively. Those scene shaders are worth profiling
next, particularly in the heavier sections of the ride.

**Adaptive play.** At the same window size, in one pair of 1,800-frame
runs the new build (`7bce5046`) displayed 59.70 FPS with 9 gaps over
20 ms and averaged 722,805 scene pixels. The old build (`26010693`)
displayed 58.73 FPS with 34 gaps and 657,661 pixels. Both spent nearly
all those frames on portable TAA. Shorter 600-frame comparisons went
both ways. Clocks, load and when the old controller first reached its
floor varied. These runs cannot assign the whole difference to the
[earlier handoff](nhal.md). It can preserve more input pixels when
device scaling is expensive.

On the final build (`db20b21f`), a 3,600-frame adaptive game-clock run
displayed **59.98 FPS**, with one interval over 20 ms. All measured
frames used the portable resolve. The mean input was 645,449 pixels,
19% below the fixed target of 799,488. That smaller input is part of
what allows ordinary adaptive play to stay close to 60 FPS.

#### December 18, 2026 · clipping, water visibility and displayed frames

On battery, the M5 rendered the 80 km forest ride at **1152×694** into a
2560×1542 drawable. The HUD, post-processing, terrain detail and vegetation
settings were unchanged. The render scale was fixed for every timed frame.

```sh
run=$(mktemp -d /tmp/moppe-1152.XXXXXX)
for resolve in shader auto; do
  tools/record-slot tools/metal-scene ride "$run/$resolve" \
    --window-size 1280x832 --render-scale .45 --resolve "$resolve" \
    --frames 3600
done
MOPPE_HITCH_MS=21 tools/record-slot tools/metal-scene ride "$run/display" \
  --window-size 1280x832 --render-scale .45 --resolve shader --realtime \
  --frames 3600
```

**Short runs.** Each row pools two 600-frame rides with RelWithDebInfo
on Metal 4. Launch order was original, changed, changed, original. These
are ordinary scene encoders, no capture, with the same cached land. The
original (`1add1a4a`) had submission logging only. Compare like clocks.

| Resolve | Build | Submitted FPS | Submission gaps >20 ms | Mean GPU pass sum |
| --- | --- | ---: | ---: | ---: |
| Shader | Original | 56.58 | 73/1200 | 17.09 ms |
| Shader | Changed | 60.01 | 0/1200 | 14.55 ms |
| MetalFX | Original | 47.41 | 319/1200 | 20.67 ms |
| MetalFX | Changed | 49.56 | 253/1200 | 19.62 ms |

With the shader resolve, both changed runs presented at 60.00 FPS with a
maximum interval of 16.668 ms. Mean main scene time fell from 10.45 to
8.95 ms and the resumed scene from 1.20 to 0.39 ms, plus 0.015 ms for
water culling. Depth of field fell from 1.10 to 0.87 ms. Visibility
culling rose from 0.61 to 0.70 ms. The pass sum fell by 14.9% in this
comparison. Live clocks vary. An earlier control already reached
60 FPS at 13.29 ms. Compare within each series, including the actual
reconstruction method and the long frames.

The MetalFX series ran after the longer rides below. All four launches
used hardware reconstruction throughout. The mean GPU pass sum fell
5.1% and the changed build displayed 49.62 FPS. The two series ran
under different sustained loads. Use each original as its own control.

**Long runs.** Each row measures 3,600 consecutive display intervals
in the changed build (`a74606b8`). All timestamps were present. The
simulation covers a minute on the video clock. Count an interval over
20 ms once, even if it spans several refreshes.

| Resolve | Simulation clock | Displayed FPS | Gaps >20 ms | p99 | Longest | GPU sum |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Shader | Video | 59.44 | 31 | 16.67 ms | 83.33 ms | 15.33 ms |
| MetalFX | Video | 52.72 | 497 | 33.33 ms | 33.33 ms | 18.42 ms |
| Shader | Display | 59.16 | 51 | 33.33 ms | 33.33 ms | 15.65 ms |

With the shader resolve, nine of the 31 gaps came in the first 120
measured frames. The longest interval was about 46 simulated seconds
into the measurement. The submission log shows a 115.68 ms stall there.
The cause is unresolved. The automatic run used hardware reconstruction
on all 3,600 frames. MetalFX alone averaged 2.71 ms against 0.67 ms for
the two shader passes. These were successive runs on battery, so clock
changes can contribute to the difference too. No playback default or
budget was changed.

On the gameplay clock the long stall did not recur. Of 55 host turns
logged over 21 ms during measurement, 53 also spent over 21 ms acquiring
a drawable. That shows where the host waited. It cannot alone identify
what delayed the GPU or display. The camera advances with real time on
this run, so individual frames need not match the video-clock runs.

**Adaptive play.** In a separate pair of 600-frame rides at the same
window size with `--adaptive`, mean scene area rose from 536,830 to
626,096 pixels (+16.6%). The original spent 181 frames at 880×530.
The changed build spent 73 there and 136 at 1120×674. It displayed
60.00 FPS with no gaps over 20 ms. Both builds used the shader resolve
throughout the measured window. This single pair shows how the controller
spent the savings on this route. Its resolution was free to change.

**Shader evidence.** Xcode's overlapping replay at the medium GPU state
reported a consistent state across these captures, sampling two of ten
cores. The first changed camera was 0.74 m from the original. The final
one was about 23 m farther along the road. These samples locate work.
Their forced-clock durations cannot predict live FPS.

| GPU replay | Original | Before the final fern change | Final |
| --- | ---: | ---: | ---: |
| GPU time | 19.06 ms | 18.03 ms | 17.72 ms |
| Road fragment SIMD groups | 27,735 | 11,238 | 11,236 |
| Road fragment sample share | 8.36% | 5.96% | 6.66% |
| Water vertex sample share | 4.29% | 1.09% | 1.14% |
| Fern vertex sample share | 2.71% | 2.09% | 1.17% |

- [Luv's clip threshold](https://github.com/mbrock/luv/commit/15bfc8f2895070b74c715ff114961e1f3150d52a)
  turns the road's existing 0.004 lift test into Metal clip distance.
  Other targets keep a fragment guard. The shader also skips noise
  where the material weight or filter support is zero. In a separate
  alternating-frame trial the split terrain pass went from 2.47 to
  2.12 ms. Road fragments still spill 96 bytes per thread.
- The [water pass](nhal.md) tests conservative bounds against this
  frame's opaque depth before running the wave vertex shader. Reading
  the final indirect buffer showed only 75 of 260 runs drawing anything.
  The cull itself took 0.11% of shader samples.
- The grass pass checks the existing fade before shaping an entire shoot.
  The tile kernel drops the last candidate only when its upper bound is
  below the vertex cutoff. The captured fern draw went from 4,486 to
  1,532 fans across the last two views. A separate alternating trial
  measured the last change at 0.925 to 0.823 ms for blades and ferns.
- Depth of field still samples four or eight taps at the same radii.
  Rotating constant directions once per pixel and issuing colour and
  depth reads together took the pass from 0.890 to 0.773 ms in another
  paired test. An experimental clip plane on the sward canopy went the
  other way (+0.083 ms), so it stayed out.

These paired tests alternated pipeline variants in a local instrumented
build, comparing adjacent frames with both orders represented. Split
encoders change the workload. Do not add these savings to the live sums.

**Image checks.** Matched 2560×1542 stills at frame 241 used the same
clock, weather, focus and camera. The counts of pixels changing by over
8 levels in any 8-bit RGB channel were 144 on the road, 4 low over the
asphalt, 733 looking across the verge, 69 at camp and zero each in the
forest and on the boat. The largest mean absolute channel difference
was 0.0321/255. The boat also had zero such pixels against the direct
fallback with `MOPPE_NO_HZB=1`. Two earlier road captures started with
different sun visibility (0.08 vs 0). Repeating both builds with matching
studio state removed a broad lighting difference. Moving scenes can
still differ between runs of the same executable.

#### December 18, 2026 · fixed scene sizes and adaptive play

On the Apple M5, 2× density made the 1280×832 point window a
**2560×1542 drawable** after macOS fitted it to the display. The forest
ride at 45% on each axis rendered a **1152×694 scene**. That gives the
temporal resolve nearly 800,000 input pixels, 71% more than 880×530.
The HUD and final image kept the full drawable.

```sh
run=$(mktemp -d /tmp/moppe-m5.XXXXXX)
tools/record-slot tools/metal-scene ride "$run/fixed" \
  --window-size 1280x832 --render-scale .45 --resolve shader
tools/record-slot tools/metal-scene ride "$run/play" \
  --window-size 1280x832 --adaptive
```

The control used the renderer at `d70f640b` with the same submission
logging as the changed build. Both used RelWithDebInfo, Metal 4, AC
power, the same land cache and the unsplit scene. The two builds were
saved before integrating the separate hearth and firelight changes at
`44878584`. This isolates the renderer work through `3f130658`. Each
row pools two 600-frame runs in control, changed, changed, control
order. FPS is total submissions divided by elapsed time. The pass
column is the mean of the sums of GPU timers. The display period is
16.67 ms and the controller aims for 15 ms of GPU work.

| Mode | Build | Scene pixels, mean | FPS | Gaps over 20 ms | Pass sum, ms |
| --- | --- | ---: | ---: | ---: | ---: |
| Fixed 1152×694 | Before | 799,488 | 47.94 | 302/1200 | 20.56 |
| Fixed 1152×694 | After | 799,488 | 57.05 | 62/1200 | 16.96 |
| Adaptive | Before | 466,400 | 58.16 | 38/1200 | 16.37 |
| Adaptive | After | 543,023 | 59.03 | 20/1200 | 14.69 |

At the fixed size the main scene fell from 13.95 to 10.41 ms. The two
changed runs reached 56.33 and 57.79 FPS. Their p95 gaps were 33.28 and
17.33 ms. The tail crosses a display refresh when roughly one frame
in twenty is late, so the count of long gaps matters alongside the p95.
The route still misses 60 at this size.

On the display clock the control spent all 1,200 frames at 880×530.
The new build spent 841 above that size, up to 1080×650, averaging
16.4% more input pixels. All four measured adaptive intervals used the
shader resolve after warmup. In other launches the same Mac kept
MetalFX near the minimum input size. The controller can spend some
of the savings on reconstruction. GPU clock and workload changes
also affect the result. Leave automatic resolution enabled for play.

Two additional fixed sizes help locate the limit. A 1280×771 run
went from 41.72 to 45.37 FPS. At 1024×617 the pair went from 48.39 to
56.34 FPS. Treat those single pairs as approximate. A rebuild
separated the larger runs and WebAssembly compilation overlapped
the smaller pair. A lighter earlier 1024×617 test during development
reached 59.51 FPS.

After integrating the firelight changes, the same large window with
`--render-scale .375 --resolve shader` gave **59.92 FPS at 960×578**
with 3/600 gaps above 20 ms, a p95 of 17.24 ms and a 13.91 ms pass
sum. At 1024×617 it gave 57.31 FPS with 29/600 long gaps. The browser
build finished during these checks. These are individual runs of
the integrated game, separate from the controlled pairs. A final
adaptive run reached 60.01 FPS with no gaps above 20 ms. It averaged
548,985 scene pixels and spent 438 of 600 frames above 880×530.

##### Where the work went

* On the first stretch of road, a diagnostic counted indexed mesh runs
  above 10,000 indices. The average fell from 90 to 11 per frame,
  roughly 4.47 million to 691,000 indices. Distant parked vehicles and
  repeated waterfall meshes accounted for much of the difference.
  Culling uses the NHAL depth interval and the **output** pixel grid.
  Wind-animated meshes keep their existing treatment.
* The map projection of the view rejected six of 26 nearby road
  sections and 30 of 5,214 water instances in one sample. The road
  grid also reuses vertices in narrow strips. The depth pyramid now
  covers the entire jittered, projected crown before hiding a tree.
* Individual trees yield to the distant stand earlier. Grass blades
  flatten their extra rows before the index list shortens and transfer
  coverage to the sward. Fern tips still determine the outer limit of
  the tile search. This changes mid-distance foliage. In fixed
  1280×771 scene checks at frame 481, 14,809 of 3,947,520 pixels in one
  trailhead view and 14,337 in a second view changed by more than eight
  levels in any 8-bit RGB channel. Both stills show the camp. The
  screenshot host skipped the opening flight. The moving ride is less
  repeatable at the pixel level because the bike can enter the road at
  a slightly different pose.
* The frame controller can recover a step after four steady windows
  with enough headroom to cover its extra pixels. The quiet band,
  minimum input, target and pressure fallback remain in place.
  Metal reuses 64 pass slots per frame in flight, matching the 128
  timestamps. A late counter read cannot overwrite a newer sample.

The one-frame Xcode replays identified road shading, sward and depth
of field as the largest remaining fragment costs in this view. The
captures differed by a few metres and the changed replay reported
an inconsistent performance state. Use the paired live runs above
for throughput comparisons.

#### December 17, 2026 forest ride

Apple M5 on AC power, RelWithDebInfo, Metal 4. The control was the game
at `8ade8150` and the changed build was `e2c41c69`. Each pair of numbers
gives the two runs in order. Alternate the build that goes first. A
four-second sample begins after the first timing report. Count only the
game's intervals, with the original scene encoder and no capture hooks.

| Drawable | Build | Median ms | p95 ms | Frames over 16⅔ ms |
| --- | --- | ---: | ---: | ---: |
| 1920×1080 | Before | 15.66 / 15.35 | 16.97 / 16.26 | 29/529 |
| 1920×1080 | After | 13.81 / 13.23 | 14.74 / 14.09 | 0/530 |
| 2560×1542 | Before | 19.14 / 21.48 | 20.19 / 22.78 | 406/406 |
| 2560×1542 | After | 15.34 / 16.50 | 16.19 / 17.24 | 86/513 |

Both larger runs used 880×530 input throughout the measured blocks.
The new build switched from MetalFX to the portable resolve under load.
In the second run, 85 of 255 frames still exceeded the display period.
At 1080p the original controller stayed at 660×370. The two changed runs
ended their blocks at sizes ranging from 750×422 to 960×540. One
switched reconstruction and the other kept MetalFX. GPU clock changes
and streaming work can move either result. Recheck both the slow frames
and the resolution before comparing machines.

Holding MetalFX and the input size fixed at 960×540 for one more 1080p
ride reduced the median from 19.08 to 16.46 ms and p95 from 20.30 to
17.49 ms. That still left 97/246 sampled frames above 16⅔ ms, down from
211/212. Leave the adaptive controller on for play.

As a check without Instruments, each build ran for 1,920 measured
frames in the larger window. The mean sum of the engine's pass timers
fell from 20.76 to 15.45 ms. The first two full ten-second reports after
startup went from 46.6 and 48.1 fps to 59.8 and 59.4 fps. The latter
still included individual frames around 35 ms. The engine timers can
overlap and cover a longer stretch of road than the four-second traces.

The terrain now reuses vertices across short strips and skips fine
normal work outside snow. Dry shoreline tiles no longer submit a whole
patch, signs submit nearby boards and lettering together, and distant
grass retains its roots, bend and tips with fewer triangles. Forest
distances and the minimum scene size are unchanged.

For a separate check, replaying one nearby frame per build at the
medium GPU state with overlapping execution took 18.53 ms before and
15.67 ms after. Replaying in reverse order yielded 18.78 ms before and
15.46 ms after. Both used the shader resolve and a fixed 960×540 scene.
The terrain vertex shader fell from 1.17–1.20 to 0.25–0.26 ms of
estimated cost from the profiler's shader samples.
The two captures are a few metres apart and the finer batches add
commands (897 to 1,122 in these captures, both with 23 encoders).
Check CPU submission time on other devices. Use the live runs above
for frame budgets.

### December 7, 2026 measurements

On yawl's 10-core M5, revision `183ab449` with the ocean timing label
corrected, the first set of runs put the walk first in GPU cost. These four-second
Instruments recordings use the ordinary scene encoder. GPU active time
excludes gaps between a frame's GPU intervals.

| Route | Interior frames | Median GPU active | p95 GPU active | Dominant GPU state |
| --- | ---: | ---: | ---: | --- |
| Drone over autumn birches | 311 | 7.62 ms | 10.42 ms | Medium, 67% |
| Walk under spruce and birch | 258 | 11.04 ms | 12.35 ms | Maximum, 79% |
| Boat looking across open water | 380 | 7.58 ms | 8.24 ms | Maximum, 99% |
| Repeat boat route | 262 | 12.39 ms | 14.18 ms | Minimum, 70% |

GPU state is the share of reported state-interval duration in Instruments'
`gpu-performance-state-intervals` table. The boat repeat spent its remaining
30% at Medium. The shift in GPU state across launches makes it important
to check the state track before treating a timing change as a regression.

Two separate breakdown launches per route give the following ranges of
600-frame means, in milliseconds. Trees include the detail tiers, root
shading and far canopy. Undergrowth includes the sward, blades and flowers.
Water includes the water surface draws and the colour/depth copy for
refraction. Waterfalls and boat wakes have separate draws.

| Route | Terrain | Trees | Undergrowth | Sky | Water and copy |
| --- | ---: | ---: | ---: | ---: | ---: |
| Flyover | 2.50–3.44 | 1.38–1.78 | 0.35–0.54 | 0.90–1.21 | 0.23–0.29 |
| Forest walk | 2.09–2.46 | 2.11–2.51 | 3.27–4.01 | 0.16–0.21 | 0.09–0.11 |
| Boat | 2.43–3.34 | 0.85–1.08 | 0.40–0.50 | 0.48–0.69 | 1.05–1.34 |

The blade draws alone took 3.62 ms in the second walking run. In the
92-row walking replay, the main scene encoder took 8.26 ms in vertex work
and 3.63 ms in fragment work. `grass_fern_vertex` and `grass_vertex` accounted
for 14.7% and 11.8% of sampled shader cost. The water fragment had zero
samples, although the water vertex still accounted for 2.7%. In the
79-row flyover replay, the same stages took 2.75 ms and 4.26 ms. The
near and far terrain vertex and fragment functions
together accounted for 31.0% of sampled shader cost. The sky fragment
took 9.4%. Water became a larger expense from the boat, while terrain
still led the pass breakdown there. Run-to-run variation on this Mac is
large enough to warrant paired repeats for smaller changes.

### Compacting the forest fern draw

The captured forest walk had 9,061 live undergrowth tiles. The old fern
draw submitted 64 shoots on each of 4,594 candidate tiles. Reading the
tile buffer and applying the existing LOD and placement hash identified
2,592 occupied rosettes with 8,403 active fronds. Submitting five shoots
per occupied rosette reduces the indices on this frame from 7,056,384 to
311,040. A partial rosette still clips at the tile’s existing shoot limit.
On a fresh walking capture, the GPU actually submitted 309,720 indices.
All 2,581 emitted tile/clump IDs matched the original placement rule
applied to that frame’s captured tiles, retaining its 8,364 active fronds.
At a fixed forest pose, eight pixels out of 1920×1080 differed between
builds, by one 8-bit channel level at most. A repeat on the new build
differed at four pixels.

On the M5, four interleaved launches of each build gave these medians of
the 600-frame pass means. Each launch used the same forest walk and
`--breakdown`. Visibility culling includes the new rosette selection.

| GPU measurement | Before (ms) | After (ms) |
| --- | ---: | ---: |
| Undergrowth blades, including ferns | 3.59 | 1.86 |
| Visibility culling | 0.18 | 0.27 |
| Terrain | 2.52 | 3.07 |
| Sum of timed passes | 12.52 | 12.62 |

With the ordinary scene encoder, two four-second Instruments recordings
per build gave median active GPU times of 12.61 and 12.67 ms before,
and 12.58 and 12.75 ms after. The corresponding p95s were 14.19 and
13.89 ms before, and 14.31 and 14.99 ms after. All four spent at least
98.8% of recorded time at Medium. The isolated blade saving is repeatable.
Whole-frame GPU time showed no consistent improvement in these runs.

In the revised build, water surface and refraction copy together averaged
0.10 ms on the last walking run, 0.36 ms on the flyover and 1.55 ms on
the boat. Terrain averaged 3.06, 4.11 and 3.82 ms in those same breakdown
runs. These are individual route measurements at the fixed 960×540 scene
resolution.

Re-exporting the same four recordings with the main scene intact gives this
budget. Each column averages the two recording means, in milliseconds.

| Active GPU time | Before | After | Change |
| --- | ---: | ---: | ---: |
| Main scene, vertex only | 6.71 | 5.56 | −1.16 |
| Main scene, fragment only | 3.07 | 3.70 | +0.63 |
| Other active time outside the main scene | 2.95 | 3.50 | +0.55 |
| Whole frame | 12.73 | 12.76 | +0.02 |

Main-scene vertex/fragment overlap averaged less than 0.001 ms.
The sun-shadow pass and the resumed scene also ran longer after fern
compaction. The split blade encoder and the ordinary main scene cover
different work and allow different scheduling. In two further alternating
pairs, the M5's GPU-wide `GPUPH` residency counter spent 89% and 76% of
active time in P9 or higher before compaction, versus 10% and 38% after.
These four-second samples give a finer view than Instruments' Medium
label. They support clock scaling as an explanation for the offsets.
Each sample covers the full GPU over four seconds.

### Batching terrain on the forest walk

The cached terrain renderer combines consecutive chunks with the same mesh
and morph band into one instanced draw. Each instance retains its grid
origin and world offset. The far vertex shader samples the native height
field directly. The near vertex shader evaluates road deformation only
when the road index contains a candidate.

At a fixed forest eye position (9544.89, 82.47, 1973.54), heading 117.49°,
pitch 0°, the main scene went from 1,311 draws to 729. Of 2,073,600 output
pixels, 22 differed, by at most one 8-bit channel level. On the moving walk,
Instruments' median command-buffer encoder time was 3.64 ms in the control
between two batched runs of 2.94 and 2.79 ms. This is CPU encoding time.

Xcode 27.3 beta 2 replayed one frame from each build at that fixed eye
position with Medium GPU state and overlapping execution. The pose has no
depth of field. Four interleaved replays per build gave median main-scene
vertex times of 4.99 ms before terrain batching and 4.79 ms after it.
Fragment time went from 3.63 to 3.58 ms. Two replays of the same view
before fern compaction measured 7.80 ms of main-scene vertex time. Across six
replays per build, median elapsed whole-frame GPU time was 13.32 ms before
the terrain change and 11.38 ms after it. The ranges overlapped
(10.80–13.86 ms and 10.62–13.41 ms).

On battery with the normal display sync, a final four-launch comparison
in control, changed, changed, control order gave moving-walk medians of
12.85, 12.59, 12.98 and 12.01 ms. Matching only frames that stayed in P7
for their entire GPU interval (with a 5 ms margin at each end) gave
12.63 ms in both builds, from 14 control and 45 changed frames.
The live walk still has no repeatable whole-frame improvement. The
repeatable savings are in draw submission and main-scene vertex time.

This command reports the frame duration and the encoder timeline.

```sh
DEVELOPER_DIR=/Applications/Xcode-beta.app/Contents/Developer \
  gpudebug --oneshot -t frame.gputrace \
  -c 'profile run --gpu-state medium --exec overlapping' \
  -c 'go performance' -c 'info --all' -c 'go timeline/encoders' \
  -c 'list --all'
```

## Capture one frame

From the repository root on macOS, start a capture-enabled game. Pick the
camera, time of day, and scene you want before capturing. This example uses
the trailhead and a fixed render scale. The window size is in points.

```sh
cmake --build build --target moppe
run=$(mktemp -d "${TMPDIR:-/tmp}/moppe-profile.XXXXXX")
MTL_CAPTURE_ENABLED=1 MOPPE_OPENING=none MOPPE_CLOCK=12 \
  ./build/moppe.app/Contents/MacOS/moppe --windowed \
  --window-size 960x540 --render-scale 0.5 >"$run/game.log" 2>&1 &
game=$!
```

Wait for `world ready` in the log and for the view to settle. In the same
shell, capture one present-to-present frame. With Moppe's single Metal layer,
`gpucapture` picks the layer boundary by default. If it asks which boundary
to use, run `gpucapture boundaries --pid "$game"` and pass the **Layer**
ID with `--boundary ID`. Once capture finishes you can quit the game.

```sh
gpucapture start --pid "$game" --count 1 --output "$run/frame.gputrace"
```

For comparisons, keep the revision, local shader edits, seed, camera,
drawable size, render scale, and warmup with each capture. The game log
records drawable pixels and world initialization. A single gameplay frame
here occupied 1.1 GiB before export. Use the scene recipes in
[features.md](features.md) for a particular effect.

## Replay, export, and check

```sh
tools/metal-profile "$run/frame.gputrace" "$run/profiled.gputrace" \
  > "$run/shaders.json"
jq '.[:5]' "$run/shaders.json"

# Read the same samples again later.
tools/metal-profile "$run/profiled.gputrace"
```

The two-argument form uses Swift, an English-language Xcode, and a logged-in
Mac desktop. Grant the terminal or agent that runs it **Accessibility**
in System Settings → Privacy & Security. The helper matches the selected
Xcode bundle and input document URL, checks the profiling
checkboxes, waits for analysis and archive writing, then stops the Xcode
replay. It expects a new output name in an existing directory. The
one-argument form only needs Python 3 and Apple's `gpudebug` on a compatible
Mac. It uses a one-shot session and calls `profile load` to reuse the samples.

**Manual fallback.** Open the raw trace in Xcode, select **Profile after
replay**, and click **Replay**. In the Summary, wait for **Show Performance**
and open it to check shader costs, sampled cores, GPU state, and execution
mode. Choose **File → Export…**, check
**Embed performance data**, and save a new `.gputrace`. Check the box on
each export. If automation stops on a changed control or a focus change,
finish in that window, then run the one-argument command on the export.
For replay authorization trouble, check `DevToolsSecurity -status`. Debugger
authorization and desktop Accessibility are separate settings.
[Apple’s Metal debugger guide](https://developer.apple.com/documentation/xcode/optimizing-gpu-performance)

## Inspect a shader, encoder, or heatmap

`cost_percent` is a shader's share of sampled shader cost. The
`draw_or_dispatch_uses` column counts command uses. Hardware fragment
invocation counts live in the encoder counters. Record sampled-core
coverage, execution mode, and performance state alongside any comparison.
Overlapping stage durations can cover the same time interval.

Look up shader IDs in the JSON and encoder IDs in the first command below.
The example IDs came from one capture and can change between sessions.
For repeated queries, start a session without `--oneshot`, reuse its ID
with `gpudebug -s ID`, and finish with `gpudebug --terminate ID`.

```sh
gpudebug --oneshot -t "$run/profiled.gputrace" -c 'profile load' \
  -c 'go performance/encoders' -c 'list --all'
gpudebug --oneshot -t "$run/profiled.gputrace" -c 'profile load' \
  -c 'go performance/shaders/frag0' -c 'info'
gpudebug --oneshot -t "$run/profiled.gputrace" -c 'profile load' \
  -c 'go performance/encoders/re1/heatmap/fragment' \
  -c 'fetch cost --out /tmp/moppe-fragment-cost.png'
```

For source-line costs, select a draw in Xcode's Debug navigator, then its
fragment function under **Bound Resources → Render Pipeline State**. The
shader editor shows sampled costs alongside the generated Metal source.
Optimized code can attribute many samples to a function declaration.

## Where this came from

On October 23, 2026, the investigation on yawl (M5, Xcode 27.1 build
27A9275) compared Moppe, Luft, a small shader, and Apple's deferred lighting
sample. Direct CLI profiling produced timings and counters but zero shader
weights and unavailable heatmaps. Xcode's embedded export gave Moppe
12.70% sampled cost for `terrain_fragment`, with 2 of 10 GPU cores sampled.
The original exported Moppe bundle on yawl is at
`~/luv/.amp/in/artifacts/moppe-profile/gui-profiled.gputrace`.
[Original runbook](https://github.com/mbrock/luv/blob/5ee6831477e047cc2565942072fc4a83777d0092/.agents/metal-profiling.md) ·
[Archived Moppe shader report](https://github.com/mbrock/luv/blob/5ee6831477e047cc2565942072fc4a83777d0092/wiki/measurements/yawl-xcode-profile-20261023/moppe-terrain.txt)

On November 24, 2026, Xcode 27.2 (27B52) and `gpudebug` 1.0 read the
October export. On a new NHAL gameplay frame, a direct medium-state,
overlapping `profile run` reported successful collection and an empty
shader table. Xcode replay and export on that same frame yielded 67 shader
rows. The table and positive-cost check distinguish usable samples from a
successful command exit. The reason for the collection difference is open.

## M5 trailhead and Caddy measurements

On November 25, 2026, yawl ran the same two scenes before and after mesh
indexing, visibility culling, wet-patch batching, shader changes and far
shadow reuse. The baseline was `a1b7de21`. Each run used a 960×540 scene,
shader temporal resolve, a noon clock and no opening sequence. The Caddy
view used `MOPPE_DEMO=caddy`. The table gives mean NHAL GPU pass times
across the last 600 of 720 frames in the final paired runs.

| Scene | GPU total before | GPU total after | Sun shadow before | Sun shadow after |
| --- | ---: | ---: | ---: | ---: |
| Trailhead | 13.72 ms | 8.79 ms | 3.39 ms | 1.06 ms |
| Caddy | 12.30 ms | 8.75 ms | 2.80 ms | 0.85 ms |

In the trailhead replay, water went from 483 draws to 42, and the skinned
character batch went from 149,112 vertices to 49,704. The far shadow was
cached in this frame. The live timings above include its refresh frames.
The remaining largest sampled shader was `terrain_fragment`, at 29% of
shader cost with 126 temporary registers and 304 bytes of spill per thread.

## Snow-free terrain experiment

Commit `9ab09982` builds two fragment programs from the same ground
material. Its default selects the snow-free program where the height,
shelter and road bounds exclude snow. On that commit,
`MOPPE_TERRAIN_FULL=1` selects the full program everywhere. Both use
the same vertex calculation. The production renderer keeps the snow
material in a separate Lisp file and uses the full fragment program.

On yawl's M5, the trailhead replay reported 8,143 instructions and 24
texture reads for the full fragment, versus 6,380 instructions and 19
texture reads for the snow-free fragment. Both used 126 temporary
registers. Spilled bytes per thread rose from 304 to 320.

| View | Visible terrain pixels using the snow-free program | Scene pass, full | Scene pass, automatic | GPU total, full | GPU total, automatic |
| --- | ---: | ---: | ---: | ---: | ---: |
| Trailhead | 1.0% | 6.081 ms | 6.080 ms | 10.065 ms | 10.123 ms |
| Caddy at the shore | 97.9% | 5.813 ms | 5.745 ms | 10.418 ms | 10.467 ms |
| Snowmobile | 0.0% | 3.927 ms | 3.851 ms | 7.294 ms | 7.146 ms |

Coverage came from a diagnostic render that tagged the two terrain
programs in the motion attachment and counted the surviving pixels.
The timings used an untagged 960×540 scene with shader temporal resolve
and a fixed noon clock. The test froze simulation after 80 ticks and
alternated automatic, full, full, automatic in 32-frame blocks inside
one process. Each number averages frames 13 through 28 of each block
over ten complete cycles after warmup. Even on the snowfield the means
varied. The split gave a small shoreline scene-pass saving and no
consistent total GPU-time saving.

After extracting the snow material, the production fragment matched its
original M5 counts of 8,152 instructions, 126 temporary registers and
304 bytes of spill per thread. Fixed-frame captures at the trailhead,
shoreline, mountain-bike snowline and snowmobile tracks also showed
close visual agreement with the original renderer.

## Evaluating the ground material in world space

The fixed-camera [Metal experiment](https://github.com/mbrock/moppe/tree/4a0712c4/tools/terrain-material-probe)
reuses the current Lisp material at two points. One version stores the
ground colour through the worn-trail blend (`trodden`), then applies
snow, fine mottling, relief and lighting live. The other stores all of
`GroundSurface` (albedo, roughness, relief and the two powder values).
Road surfacing, track deformation and view-dependent lighting still run.
The experiment changes only terrain fragments. It draws the original
geometry, near road ribbons, shadow passes and vegetation in every mode.

The M5 replay gives the following static compiler counts with two atlas
scales. Each pipeline shaded different chunks in that capture, so its
sampled cost is unsuitable for comparing the pipelines. The live timings
below draw the entire terrain with a single pipeline per measured block.

| Terrain fragment | Instructions | Texture reads | Temporary registers | Spilled bytes/thread |
| --- | ---: | ---: | ---: | ---: |
| Original | 8,152 | 24 | 126 | 304 |
| Cached base colour | 6,470 | 22 | 126 | 80 |
| Cached ground surface | 5,952 | 16 | 104 | 0 |
| Road lookup forced to miss | 4,592 | 24 | 126 | 208 |

On yawl's M5 each scene used 960×540 internal pixels, noon light and the
shader temporal resolve. The game advanced 80 fixed steps, then held the
camera still. Each run measured five complete cycles of 32-frame blocks,
with order reversed and rotated, a second copy of the original as a
control, and repeated reports of the same GPU timestamp discarded.
The following pairs are scene pass / summed GPU pass time in ms for the
two-scale atlas. Bake time is outside the measured blocks.

| Camera | Original | Cached base colour | Cached ground surface | Road lookup forced to miss | Repeat original |
| --- | ---: | ---: | ---: | ---: | ---: |
| Trailhead | 5.30 / 8.98 | 4.69 / 8.33 | 4.49 / 7.99 | 4.61 / 8.22 | 5.29 / 8.93 |
| Caddy at the shore | 4.86 / 8.95 | 3.90 / 7.94 | 3.68 / 7.74 | 4.52 / 8.66 | 4.86 / 9.01 |
| Snowmobile | 3.44 / 6.50 | 2.88 / 5.95 | 2.71 / 5.82 | 3.53 / 6.70 | 3.50 / 6.60 |

The base-colour saving appeared in every complete cycle at all three
cameras. Road removal gave a comparable gain at the trailhead and a
visible change to the road. It had little effect on the snowfield.
These experiments overlap in the work they remove, so their savings
cannot be added.

The producer evaluates the ground in a top-down pass at a texel's
footprint. Each atlas is 1024×2048. In the first layout one half spans
128 m and the other the entire periodic world. The second layout packs
four 512² tiles spanning 8, 64, 512 and 2,000 m into the local half.
Both layouts use 8 MiB for the base-colour texture. The experiment
also writes two RGBA16F textures to evaluate the full-surface option,
for 40 MiB combined. The one-time bake of all three outputs took
3.57–3.80 ms in the two-scale runs.

| Output pixels differing from the original by more than 8 levels in any 8-bit channel | Two-scale base colour | Five-scale base colour | Five-scale full surface |
| --- | ---: | ---: | ---: |
| Trailhead | 0.294% | 0.159% | 0.581% |
| Caddy at the shore | 9.046% | 3.751% | 5.169% |
| Snowmobile | 0.161% | 0.021% | 0.659% |

These are whole presented frames, including water, vegetation and HUD.
The repeated original shoreline capture differed by more than eight
levels at fewer than 0.001% of pixels. In the shoreline foreground the
two-scale colour lookup blurs individual stones and the edge of the
sand. Reallocating the same texture area to the five scales recovers
much of that detail.

The five-scale base-colour run also reduced scene time, by 0.55 ms at
the trailhead, 1.15 ms at the shore and 0.65 ms on the snowfield. Summed
GPU pass time fell by 0.45, 1.25 and 0.71 ms respectively. Each difference
uses its own run's original. For the snowfield comparison only the first
four complete cycles are included because a build overlapped the end
of that run.

This is evidence for giving the terrain a world-space material
evaluation with an explicit footprint. The existing ground recipe mixes
metre-scale plant distribution with centimetre-scale stones and uses
screen derivatives for many transitions. A cache has to evaluate those
at the footprint of its texels and preserve the detail visible from the
camera. The prototype also inherits distance-dependent road normals
and approximates road elevation with heightfield elevation during the
bake. It demonstrates reuse on a fixed view. Moving windows, refresh
cost under travel, transitions between levels and edits to the ground
remain to be measured before choosing a production layout.

## Scrolling ground and road materials on the M5

The [moving Metal probe](https://github.com/mbrock/moppe/tree/437be228/tools/terrain-material-probe)
runs a camera along the generated paved bus loop at 20 m/s. It begins 95 m
along the road, 2.2 m above its centre, and looks toward the tread 10 m
ahead. The geometry and visible scene layers are the game's. The
simulation holds after 80 fixed steps so that the camera, shadows and
actors match across runs. The measurement window covers 128 m of road.

The live mode uses the original terrain and road ribbon programs. The
ground mode caches GroundSurface, then shades roads live on both
meshes. The combined mode adds the dry road colour, roughness, detail
slope, macro normal, wet darkening and puddle potential to the bake.
Both meshes read the same dry material. Rain, swash, snow tracks,
lighting and shadows are applied on screen.

Four local 512² levels span 16, 64, 256 and 1,024 m. A periodic 1024²
level covers the world. Moving the origin by eight texels opens one
load/store pass for that level. Its horizontal and vertical strips
cover only the newly exposed area, wrapping at the physical texture
edges. Blending starts at 80% of each local level's half-width. Ground
uses two RGBA16F outputs (32 MiB combined) and ground with roads uses
three (48 MiB). The probe edits the generated MSL for measurement.
The original Lisp remains the source for the material formulas.

Each of the six settings ran three times in separate launches. The
order rotated across rounds, with the scale order reversed in the
second. Resolution was fixed, the drawable was 1920×1080, and Moppe
used its shader temporal resolve. The table takes the median across
three runs for each statistic over frames 97–480 (384 matched frames
per run). GPU total sums the timestamps from every pass in the same
resolved frame, including refresh. The slowest column is the median of
the three run maxima. Initial fills and screenshot readbacks are
outside the measurement window.

| Internal resolution | Material | Scene, ms | Refresh, ms | GPU total, ms | GPU p95, ms | Slowest, ms |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| 960×540 | Live | 5.39 | 0.000 | 9.00 | 10.59 | 10.83 |
| 960×540 | Cached ground | 4.22 | 0.042 | 7.77 | 9.37 | 9.59 |
| 960×540 | Cached ground and road | 3.13 | 0.075 | 6.74 | 8.36 | 8.64 |
| 1440×810 | Live | 8.41 | 0.000 | 13.24 | 14.90 | 15.31 |
| 1440×810 | Cached ground | 6.33 | 0.034 | 11.10 | 12.71 | 13.12 |
| 1440×810 | Cached ground and road | 4.28 | 0.074 | 9.08 | 10.68 | 10.97 |

At 0.75× the combined shader drew 2.25 times the internal pixels at about
the same GPU cost as the original at 0.5×. At 0.75× alone the road bake
saved another 2.02 ms of total GPU time over the ground-only bake.

A separate M5 replay reported 2,647 instructions, 71 temporary registers
and zero spilled bytes for the combined terrain fragment (originally
8,152, 126 and 304). The road ribbon took 2,667 instructions, 71 registers
and zero spill. The producer itself still used 126 registers and spilled
304 bytes; it ran on four strip draws in the captured frame.

The combined cache took 14.3 ms of GPU time to fill from empty. In a
separate run, a camera cut 2 km along the road cost 1.98 ms for refreshing
the four local levels, while the global level stayed resident. The next
frame's refresh cost 0.14 ms. Initial allocation and first use differ from
a warm camera cut; a whole-world bake is also much larger than a typical
strip update. A production path could prepare the global level during
loading and use it while finer levels fill.

As a correctness control, an alternative producer repainted an entire local
level whenever it moved. Across 16 consecutive 1920×1080 output frames
at 0.5× scale, the strip and whole-level versions differed by more than
eight 8-bit levels in any channel at 7 of 33,177,600 pixel comparisons.
Over the 55 frames before readbacks, updating strips took 0.078 ms per
frame versus 0.88 ms for whole-level updates. Both drew the same road
surface in a 3.14 ms mean scene pass.

Compared with live shading, the combined cache crossed that eight-level
threshold at 1.52% of presented pixels in the same sequence. Ground-only
caching crossed it at 1.38%. On the combined cache the foreground asphalt
crop (x 690–1139, y 770–899 from top left) crossed it at 0.02% of pixels;
the more distant crop (x 910–1009, y 555–589) at 0.28%. Over 15 adjacent
frame pairs, the difference between the live and cached frame-to-frame
colour changes exceeded eight levels at 0.05% and 0.60% of the two
crops respectively. This measures a temporal difference at fixed screen
coordinates, including the apparent motion of the road.

At 0.75× the same distant-road crop was more sensitive in rain. Restoring
groups of live calculations during the same wet sequence isolates where
to work on filtering. Each entry is a percentage of pixel comparisons
above the same eight-level threshold.

| 1440×810 version compared with live, in rain | Whole output | Distant asphalt crop | Adjacent-frame change in crop |
| --- | ---: | ---: | ---: |
| Combined cache | 0.740% | 3.009% | 3.705% |
| Restore live base road/ground colour | 0.145% | 2.861% | 3.423% |
| Restore live macro normal and detail slope | 0.679% | 0.189% | 0.270% |
| Restore live roughness, puddles and wet darkening | 0.634% | 2.712% | 3.499% |
| Repeat live rendering | <0.001% | 0.000% | 0.000% |

In fair weather at the same resolution the combined cache differed at
2.332% of the whole output and 0.732% of the distant-road crop. Live
normals and slope restored most of the wet road's appearance in that
crop; these experiments do not isolate the individual contributions of
the macro normal, detail slope and specular filtering.

The production candidate is a shared world-space dry material for
terrain and road ribbons, with strip refresh and a coarse level available
during cache fills. For image quality the next decision is how to filter
the road's normal and slope over a grazing pixel footprint. The
prototype uses extra Metal texture bindings and generated-MSL
substitutions; a portable implementation needs a Luv material producer
and a texture layout that fits NHAL's other backends. These timings
describe one M5 route, with weather comparisons on a short part of it.

## Wet asphalt, grain filtering and cache format on the M5

On the same road ride, the 100×35 distant-asphalt crop in frames 160–175
was compared against live shading at 1440×810 in rain. Each spatial
entry is the share of presented crop pixels differing by more than eight
8-bit levels in any channel. The temporal column uses the same threshold
on the difference between consecutive frame changes. These metrics
measure agreement with the existing renderer.

| Terrain and road shader | Cache MiB | Spatial | Adjacent-frame change |
| --- | ---: | ---: | ---: |
| Prior combined cache | 48 | 3.009% | 3.705% |
| Restore live macro normal | 48 | 2.998% | 3.693% |
| Restore live detail slope | 48 | 0.189% | 0.270% |
| Box-filter crown and shoulder camber during bake | 48 | 3.018% | 3.701% |
| Four bilinear taps along the longer screen derivative for slope and normal | 48 | 3.404% | 4.114% |
| Cache the strength of the fine grain, evaluate grain on screen | 50 | 0.402% | 0.758% |
| Same grain treatment with three RGBA8 main outputs | 26 | 0.273% | 0.554% |
| Same grain treatment keeping macro normal and masks in RGBA16F | 34 | 0.243% | 0.484% |

The crown filter integrates its signed camber over a lateral box from
the projected texel. The four-tap filter covers at most eight texels,
without mips or roughness compensation. These are distinct from testing
hardware anisotropy with a prefiltered mip chain.

Both asphalt aggregate and surrounding soil use the same fine rotated
detail sheet. Their slopes differ by a scalar strength. The producer
subtracts that term from the dry slope and writes the strength to R8.
The consumer adds the term back using the original detail texture at
the current screen footprint. The remaining slope and the expensive
road geometry, asphalt masks and ground material still come from the
cache. The 2 MiB strength field is shared by terrain and ribbon.

Packing the original three attachments into RGBA8 without the grain
change gave 2.684% spatial error on the wet asphalt. Packing is a
separate choice from filtering. The signed slope uses a rational
encoding with zero at byte 128, while the signed powder tilt uses its
known amplitude. Hardware filters the encoded values. A reduction in
allocated bytes alone does not measure GPU memory traffic.

A separate diagnostic captured the actual footprint at those crop pixels.
54,536 of 56,000 samples carried the terrain or road-ribbon tag. Horizontal
camera distance ranged from 9 to 13 m (rounded), with a median of 11 m.
97.9% of tagged samples selected the 12.5 cm level as their fine level;
the rest used the 3.125 cm level. The ratio of the major to minor axes of
the XZ screen footprint had median 5.0 and 99th percentile 6.0 (measured
to the nearest quarter). This crop does not measure a road 60–100 m away.

In two fair-weather timing runs per setting, over the same route frames
97–480 and in opposite configuration order, the 48 MiB cache took
9.087 ms of summed GPU pass time at 1440×810. Packing its three outputs
to 24 MiB gave 9.093 ms. The on-screen grain variant took 9.127 ms at
50, 34 and 26 MiB to three decimal places. The 26 MiB version used
4.314 ms in the main scene and 0.073 ms for strip refresh. These are
timings, not bandwidth counters.

The same two baseline runs at both resolutions recorded individual pass
times directly from each completed frame. From 960×540 to 1440×810,
occlusion rose from 0.197 to 0.733 ms, its two blur/apply passes
combined from 0.089 to 0.199 ms, sun shafts from 0.226 to 0.483 ms
and temporal neighbourhood from 0.087 to 0.207 ms. That puts ambient
occlusion first for a resolution-scaling experiment. The 1.18 ms of
growth outside the main scene pass also includes resumed scene draws.

Two further 1440×810 fixed views compared the same grain treatment in
50 MiB versus 26 MiB. On the snowmobile, 2 of 2,073,600 output pixels
differed by more than eight levels due to packing; at the Caddy shoreline,
27 did. Comparing the packed version **to the live renderer** gave 2.12%
and 5.14% respectively. The shoreline still warrants work on how the
material itself is sampled at different scales.

The [replayable probe and crop comparison](https://github.com/mbrock/moppe/tree/2beb7e8d/tools/terrain-material-probe)
are on the experiment branch. The packing figures are allocated memory
for these texture formats. The timing and visual results are specific
to the tested M5 scenes.


### Fullscreen play

Use the display and graphics settings that the game sees during play.
The window stays inactive. Keep the world cache and display the same
between builds and run only one copy at a time.

```sh
out=$(tools/media-dir fps-study) || exit 1
df -h "$HOME" "$out"
cmake --build build --target moppe
for scene in trailhead ride rally-start rally shuttle; do
  tools/record-slot tools/metal-scene "$scene" "$out/$scene" \
    --fullscreen --adaptive --frame-costs --frames 1800
done
```

These routes use the 80 km world at 4,096 samples. `ride` uses the road
and seed above. The other four use seed 123 at 09:24 in fair weather.
`rally-start` stays on the grid, `rally` drives the course and `shuttle`
crosses into the lunar world. Use `--frames 9000` for about 150 seconds
at 60 Hz. The fullscreen warmup includes at least 120 submitted play
frames. Check the first resolution changes in `game.log` separately.

For the frame rate the player saw, read `presentation`. Check the
slowest intervals as well as the mean. `gpu_elapsed` measures work
that can overlap adjacent intervals. A single GPU frame over 16.67 ms
may still arrive on time. Compare `scene_frames` and `viewport` to see
where the controller spent the available time. For a test with the
backing density pinned on a 2× display, prefix the command with
`MOPPE_PIXELDENSITY=2`. To test a fixed input instead, omit `--adaptive`
and supply `--render-scale` and `--realtime`.

### Separating road cost from display cost

On the 16-core M2 Pro with a 7680×2160 desktop at 120 Hz, the original
full-screen view used the middle 3840×2160 pixels. Reducing the scene
alone left the full-size passes intact. At the 80 km trailhead the
original 1320×742 scene averaged 35.4 ms of GPU time. Disabling just
the tessellated tread with `MOPPE_TREAD_TILES=0` gave 33.8 ms. That
switch leaves the road search, ribbons and material work in place.
Keeping the tread and forcing the portable resolve allowed a 720×404
scene, but even that cost 22.9 ms at the original output size.

The main comparison uses the automatic controller. For a comparison
at equal input and output sizes, use the same explicit density and
render scale on both builds. That also disables the automatic detail
changes. Compare the GPU times alongside the displayed rates.
For example, on the M5 at 960×540 into 1920×1080, the road index,
specialized field shader and forest changes took the trailhead from
19.2 to 17.5 ms and the forest ride from 16.6 to 15.5 ms before the
additional changes to distant ribbons.

## Snow shading on the M2 Pro and an RDNA2 GPU

On December 28, 2026 the snow gained drifts, crystal grain, glints,
spindrift, light that soaks through crests and a load on every bough.
These are mean GPU times for a whole frame into 1920x1080, original and
new builds in turn, on the 80 km winter plain (`snowmobile`) and in the
winter woods (`walk`). The M2 Pro ran `tools/metal-scene` for 600 frames
at its default quality. The Radeon recorded ten seconds in `cinematic`.

| Scene | GPU | Scene pixels | Runs each | Original, ms | New, ms | Change |
| --- | --- | --- | --- | --- | --- | --- |
| `snowmobile` | M2 Pro | 1920x1080 | 3 | 61.3 | 66.3 | +5.0 |
| `snowmobile` | M2 Pro | 960x540 | 2 | 26.1 | 27.5 | +1.4 |
| `walk`, winter | M2 Pro | 1920x1080 | 2 | 68.4 | 73.6 | +5.2 |
| `snowmobile`, ray queries | RX 6600 | 1920x1080 | 2 | 15.8 | 16.8 | +1.0 |

On the M2 Pro the main scene pass accounts for 3.7 to 3.9 ms of the
change at full size. Switching one part off at a time in single runs
suggested that self-shadow costs the most, about 1.9 ms, then spindrift
at 1.3 ms and glints at 1.0 ms. Treat those three as rough. An autumn
`ride` went from 106.7 to 107.5 ms over two pairs, close to the spread
between its runs.
