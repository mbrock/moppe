# A walk, a sign and a ride

Field notes for 18 December 2026, Riga. The first hour began at 22:16 UTC
on 17 December, on `7e4a9eb8`. These numbers describe one checkout, machine
and route. For current ownership see the [engine atlas](engine-atlas.md).

## What the rider taught us

The [behavioral thread survey](behavioral-threads.md) asks who writes an
input frame. I recorded changes to movement, gaze and buttons separately,
before and after the pilot, letter, passenger, point controller and sauna.
Then I replayed their observations through a temporary NXT election.

On the road to Aspkrog, the question appears on step 79. Opening it
cancels guidance. The sign still has to hold the brake. The player can
move the selection, open the detail page and read it while stopped. On
step 349 the sheet is gone and the ride is live. Seven quiet steps pass
as the close-up recedes. On step 356 the follower supplies movement.

| What the temporary rule assumed | Disagreements in 9,250 steps |
| --- | ---: |
| Cancelling guidance gives up the bars | 960 |
| Reading in the saddle can hold the brake independently | 0 |

The comparison checks the source of changes to the movement fields given
the guidance result. A neutral step cannot tell us who would have won
a conflict. The runs covered both ways out of a sign, manual takeover
with the atlas open, looking on a walk, the gait and forest demos, sauna,
supper, the postcard and an atlas ride. In supper alone, **58 steps**
combined scripted movement with the point camera consuming gaze. The
letter also changed the buttons on eight steps. Keep the lanes separate.
A new election for the entire input frame would lose information.

For [RFC 0007](../planning/rfcs/0007-behavioral-scenarios.md), follow the
lifetime of the current question. Check the subject again at a tap. A
key can take the bars before the next tick. A reply already committed
on a previous turn stays committed. There is a related distinction in
the postcard. A stamp can be vetoed, superseded by a higher-priority
observation, withdrawn, selected or actually written. A useful trace
must tell these apart without asking a rule to run its predicate again.

## What costs a frame

Apple M5, Metal 4, RelWithDebInfo, a warm local GPU land cache. Seed 129,
80 km, 4096 samples. On an adaptive ride at 1920 × 1080 drawable pixels,
Instruments measured median active GPU time of **12.16 ms** and p95 of
**13.11 ms**. None of the 264 measured frames exceeded 15 ms. A separate
fixed-scale pass breakdown put terrain at 2.06 ms and sun shadow at
1.03 ms. Splitting encoders changes the workload. Keep those numbers
separate. There is little case here for giving up landscape detail.

In 12 s samples of a driven window the main thread spent much of the
ride waiting for a drawable. Character drawing led the active CPU stacks.
At camp 1,184 of 7,886 samples passed through the walker draw. The map
and the 681 checks of the ground under signposts were also visible.

I counted requests to C++ global new, array new and aligned new on the
host thread. This includes framework calls that reach those operators.
It excludes direct malloc, workers and GPU storage. Bytes measure the
volume of requests. For the counts below the game ran a fixed
1/60 s per frame, 960 × 540 points, render scale 0.5, shader resolve,
fair at 15.3 hours unless specified. Medians omit the first 60 frames
and the final screenshot. The sign uses frames 121–180 and riding uses
370–504. All probes were temporary in this baseline.

| Scene | Tick calls | Render calls | Render bytes | HUD calls |
| --- | ---: | ---: | ---: | ---: |
| Camp | 13 | 552 | 461,640 | 185 |
| Walk | 15 | 554 | 471,108 | 185 |
| Backpack | 13 | 587 | 169,868 | 220 |
| Route preview | 13 | 4,225 | 3,670,612 | 3,916 |
| Riding | 13 | 351 | 301,124 | 96 |
| Atlas | 13 | 417 | 255,724 | 57 |
| Rain at 0.5 hours | 13 | 426 | 260,848 | 69 |
| Sauna | 13 | 273 | 240,436 | 29 |

## Which work can we avoid?

- The preview projects a moving map and shapes an immutable notebook
  page. Group the 68,061 river reaches so a small lens can skip distant
  groups. Keep the complete segments at group boundaries, including the
  last trail segment back to the first point. Only 107 of 445 ride
  projections repeated exactly after warmup. On the walk none of 240 did.
  A faster projection matters even if a still view can be reused.
- The hiker has a fixed exported vertex count. The pose supplies fresh
  positions and normals. The model transform, normal transform, wetness
  and exertion hold for one draw. Keep the full vertex attributes, test
  headless and helmet views and compare drawn bytes.
- At camp, throwing away model motion history nodes cost 204 allocations
  per frame. A repeated ID in one frame must always see the same previous
  sample. A missed frame breaks continuity. A streamed actor can also
  change topology.
- Steering and physics read two prefixes of one traffic observation.
  A dismount can take another observation while the first is live.
  Size for the timetable, the peer limit and the local fleet. The physics
  solver already supplies the parked machines. Giving them to it twice
  would change collisions.
- An NXT game can wait directly for host input. The inbox and a delayed
  request are different storage. After delivery a veto may hold a post
  while the host fills the inbox again. Before delivery a stopped reader
  must leave the message alone. Keep task-based exec for actual work
  with a startup round, cancellation and a join.
- The walker needs the answers to threshold comparisons for the election.
  Retain continuous metres, seconds and control signals for the physical
  step. A 5% slope took 1,920 allocations in 960 moving steps, zero
  standing still.

## Repeating the ride

Use the [Metal workflow](metal-shader-profiling.md) and fresh output
directories. The second run fixes the scene at 960 × 540 pixels.

```sh
tools/metal-scene ride /tmp/ride-adaptive --adaptive --system-trace
tools/metal-scene ride /tmp/ride-passes --breakdown --resolve shader
```

For the sign, use the `post` cues from [tools/record](../tools/record)
with `MOPPE_POINT=cruise` and `MOPPE_DEMO_POST=10`. Wait 3 s, tap Down,
wait 0.8 s, tap E, wait 2 s and tap E again. Replace the first E with a
held W for the drive-away case. Compare the next actual driving inputs
as well as the visible page.

## Keeping a counter

The desktop now has an opt-in way to repeat the heap count. It links
NXT's replacement operators and takes two thread-local differences per
frame. It leaves out cursor synchronization and the loading screen.
The runtime tests also check 8,192 warm decisions and 120 frame slot
reuses for new allocations. The test queue's recording log has its own
storage, outside the acquisition and presentation budgets.

```sh
cmake -B build -DMOPPE_PROFILE_ALLOCATIONS=ON
cmake --build build --target moppe moppe-runtime-tests
./build/moppe-runtime-tests
```

Run a recording as usual and collect stderr. In
`heap 125 tick 13 13256 render 548 495616`, the pairs are calls and
bytes for each part of the 125th playable frame. Normal play can run
several simulation steps in one tick. Leave `NXT_ALLOC_TRACE` unset
unless you want a log of every allocation and deallocation. Restore
`-DMOPPE_PROFILE_ALLOCATIONS=OFF` and rebuild for timings. The baseline
probe was inside the two game methods. This permanent counter surrounds
their calls in the host, so compare like with like.

The first version of the decision check found a four-byte allocation on
the second turn. A deck was swapping two queues for a single task. It now
takes that task's ID by value and empties the queue before resumption.
A task that yields still waits until the next round.

The [log reader](../tools/frame-heap) uses inclusive playable frame
numbers. It lists the median, nearest-rank p95, highest value and the
frame at that peak. Each log should cover a single run. Here the video
starts *after* both windows so encoding stays out of the samples.

```sh
MOPPE_WEATHER=fair MOPPE_DAY=0 MOPPE_ROUTE_GRAPH=1 \
  MOPPE_OROGENY=gpu MOPPE_TEMPORAL_RESOLVE=shader \
  tools/record /tmp/ride.mp4 post --fps 60 --size 960x540 \
    --start 9 --seconds 1 -- --world-size 80 --terrain-resolution 4096 \
    --render-scale 0.5 2>/tmp/ride.log
tools/frame-heap --first 121 --last 180 /tmp/ride.log
tools/frame-heap --first 370 --last 504 /tmp/ride.log
```

## What changed after the first hour

The input experiment pointed to a question with a lifetime. A tap and
a control change can arrive in either order. The interaction accepts
observations only for the sheet the caller saw. Its two departure rules
watch for the subject disappearing and for a rider taking control.
The host responds to withdrawal once and preserves the interrupting
gesture. A postcard observer can report a blocked stamp and later
identify which destination was abandoned. It also distinguishes a
selected stamp from a written one.

This led to a smaller runtime change with a wider use. A game can
borrow an inbox directly, so a host observation needs no helper task.
The trip planner, frame timeline and Flight clock also use this path.
I replayed 2,000 seeded sequences of 200 send and pump decisions against
the original receive task. The result hashes agreed. AddressSanitizer
and UndefinedBehaviorSanitizer also passed on this replay. The bounded
model checks the gap between a message waiting in the inbox and an
offered event waiting for a veto to lift. Removing the veto in a scratch
copy gave a counterexample.

Some useful bounds came from asking how many readings need to coexist.

- **Traffic.** Steering can request a dismount while its own observation
  is live. Two NXT farm slots suffice. Each owns room for the local fleet,
  every peer fleet and the buses in this timetable. The sink constructs
  a prefix. A loan ends by destroying the prefix and returning the slot.
  The test takes both loans, tries a third and reads the first again.
- **Fire.** A survey can have at most 256 stands because each contains
  at least one tracked tree. Smoke, map symbols and waymarks borrow the
  same survey. The test joins trees across the world seam while another
  survey still holds 256 isolated trees.
- **Motion.** Each active ID needs two samples. Repeated draws of that
  ID share a previous sample. With 204 stable IDs, advancing the history
  went from 204 requests per frame to zero. A new ID still costs a node.
  The previous vertex travels to the GPU as 12 bytes of position instead
  of a 44-byte full vertex.
- **Forest.** The reverse lookup from tree ID to GPU slot ran on every
  upload. Only felling needed the answer. Each block now keeps its 64 IDs,
  range and live bits from the upload queue through residency. A cut
  clears a bit and patches the pending row or the resident slot. A
  repeated report does nothing, even across that transition.

One limit was numerical. After a week, two single-precision timestamps
one physics step apart can compare equal. Hulls, swimmer, camera and the
rendered sea now get one play instant. All six wave trains still advance
after a week in the 1/120 s regression test.

## Back at the sign

I used the same temporary counters and cached land for both builds.
The second included the bridge work at `fe416a76` and the changes above.
Both predate the concurrent trail and steering changes at `98f5eaa4` and
`92933bc3` and the last hull pass below. Several things changed together.

### Heap requests on the host thread

The median simulation tick made zero requests in all eight scenes.
Of 2,610 ticks, 2,538 made none. The second column counts these quiet
ticks in the later build. The last three columns compare medians.
The HUD contributes to the render total.

| Scene | Quiet ticks | Render calls | Render bytes | HUD calls |
| --- | ---: | ---: | ---: | ---: |
| Camp | 274/274 | 552 → 100 | 461,640 → 16,536 | 185 → 15 |
| Walk | 210/239 | 554 → 101 | 471,108 → 16,600 | 185 → 15 |
| Backpack | 240/240 | 587 → 100 | 169,868 → 16,536 | 220 → 15 |
| Route preview | 60/60 | 4,225 → 116 | 3,670,612 → 21,428 | 3,916 → 15 |
| Riding | 134/135 | 351 → 101 | 301,124 → 16,576 | 96 → 15 |
| Atlas | 330/334 | 417 → 117 | 255,724 → 32,445 | 57 → 15 |
| Rain at night | 423/429 | 426 → 104 | 260,848 → 16,696 | 69 → 15 |
| Sauna | 867/899 | 273 → 101 | 240,436 → 16,576 | 29 → 15 |

The preview used 0.6% of the original requested bytes when summed over
its 60 frames. There is still a tail. While walking, the 95th percentile
of render calls fell from 715 to 263. Sampled stacks at camp now lead
mostly into Metal command encoding. New tiles, actors and growing wake
buffers can still cost storage. The counters say nothing about how many
bytes a prepared buffer holds between frames.

### Where the time went

Times in milliseconds. Each column gives medians except the last, which
uses nearest-rank p95. For each frame I subtracted `frame.begin` and
`frame.end` from render wall time to keep acquisition and submission
out of the interior measurement. The actor and HUD columns are parts
of that interval. Pauses inside an interval still count.

| Scene | Tick | Actors | HUD | Render interior | Interior p95 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Camp | 1.55 → 1.78 | 4.93 → 3.69 | 0.96 → 0.60 | 7.19 → 6.02 | 7.99 → 6.82 |
| Walk | 1.67 → 1.90 | 4.96 → 3.75 | 0.94 → 0.54 | 7.14 → 5.80 | 8.24 → 6.55 |
| Backpack | 1.77 → 1.68 | 5.03 → 3.50 | 0.10 → 0.08 | 6.51 → 5.00 | 7.47 → 5.71 |
| Route preview | 1.72 → 2.04 | 3.13 → 2.24 | 2.16 → 1.52 | 6.81 → 5.70 | 7.62 → 6.84 |
| Riding | 1.43 → 1.38 | 3.51 → 2.11 | 0.87 → 0.39 | 5.80 → 3.94 | 6.88 → 4.98 |
| Atlas | 1.57 → 1.42 | 3.74 → 2.51 | 1.13 → 0.76 | 6.41 → 4.91 | 7.72 → 5.65 |
| Rain at night | 1.68 → 1.42 | 3.98 → 2.51 | 1.21 → 0.63 | 6.86 → 4.71 | 8.15 → 5.37 |
| Sauna | 1.66 → 1.62 | 4.83 → 3.05 | 0.19 → 0.11 | 6.69 → 4.67 | 7.95 → 5.68 |

I repeated camp and the preview with the heap probes out, setting
`MOPPE_HITCH_MS=1`. I ran the original, the new build twice, then the
original again. All medians reported here clear that logging threshold.
Over 120 frames at camp, median whole render time went from 6.58–6.61
to 5.51–5.61 ms. Median host tick time **rose** from 1.48–1.54 to
1.91–1.95 ms. On the 60 preview frames render time went from 6.40–6.68
to 4.70–5.01 ms and tick time from 1.36–1.41 to 1.51–1.77 ms.

The background recorder gives the host 24 turns per wall second and
lowers its scheduling priority. I removed both settings for another
four runs. At camp 79 of 120 ticks in each original run fell below the
1 ms threshold. The later medians were 1.105 and 1.106 ms. At the sign
the repeats varied too much for a useful estimate. With the remote
control file removed and video start at 120 s, the recorder runs 20
steps per draw. Over 90 batches per run the median at camp went from
0.611–0.612 to 0.621–0.623 ms per step. A count of heap requests is a
poor proxy for simulation time.

Instruments measured median active GPU time of **12.33 ms** and p95 of
**12.99 ms** in the second adaptive ride. All 259 frames stayed under
15 ms. The two traces ran at similar GPU cost. These figures do not
predict a frame rate on other hardware.

### What stayed the same?

- Replaying the same input tapes gave identical recorded fields across
  nine scenes and 8,855 steps. On the 395-step atlas ride all decisions
  about who controls what agreed. The analog controls and coordinates
  varied. Maximum position difference was 9.77 mm over three comparisons.
  I also saw variation on the original executable under load. The source
  of that variation is still open.
- Hashes of the drawn curve bytes agreed across 317 views of the real
  road, trail and river network, including tilted lenses and seam
  crossings. A 6,648-stroke preview took 662 → 297 µs in isolation.
  The prepared pen took zero new allocations after warmup. A full
  17,763-stroke sheet took 2.34 → 1.77 ms.
- The indexed vertex streams agreed across 80 combinations of clothing,
  pose, view and wetness with surface detail on and again with it off.
  Drawing one dry hiker took 761 → 494 µs. A wet one took 1,108 → 818 µs.
  Both figure and map timings use medians of 21 batches.
- The packed light grids matched byte for byte in 10,000 trials. The
  old and new motion histories agreed on previous samples with both
  stable and changing sets of actors.
- In the fire truck demo I exercised 90 queued and 90 resident tree
  removals, including the last lane of a block and the first of the
  next, with repeated notifications and Metal validation enabled. The
  tradeoff is scanning blocks on a cut. In a synthetic 524,288-tree
  pool this cost about 11 µs per cut with local IDs and 141 µs with
  uniformly shuffled IDs.
- The mean absolute channel difference across each pair of 1920 × 1080
  captures ranged from 0.002 to 0.148 on a 0–255 scale for camp, walk,
  backpack, ride, atlas, rain and sauna. The atlas and rain differed
  most. A screen comparison complements the geometry checks because
  temporal reconstruction can carry small changes across frames.

## One more reading under the boat

At camp the player is on foot. A moored boat can still be awake. Of
389 samples in the original host tick, 138 were inside boat preparation.
Each wetted panel used to solve the same six wave trains once for
buoyancy and again for drag. The two callbacks also read the bed and
water sheet repeatedly.

The fleet now lends one short-lived sampler to both watercraft. A
[water column](../moppe/shared/water_column.hh) reads the bed and sheet at
one horizontal place. The panel takes height and velocity together.
Flow in a river contributes horizontal drift. The waves alone supply
vertical velocity. The camera still distinguishes a dry bank from
open sea.

I compared the former formulas with the new sampler at 100,000 seeded
positions per representation, including positions outside the periodic
domain. Tests covered no sheet, a dense sheet and the compact runtime
sheet, starting a week into play. All 300,000 levels and all three
components of velocity matched bit for bit.

For this last comparison I used `b51695de` and `41a7976e`, both with
the new trails, steering and desktop heap counter. I ran camp in the
order new, old, old, new. In the 20-step test the two earlier medians
were 0.632 ms per step. The new medians were 0.574 and 0.576 ms. That
saves about 9% of a step in this test. In a separate single-step
recording, run old, new, new, old, the host tick medians in order were
2.168, 1.875, 1.870 and 2.141 ms. Those values include the effects of
background pacing.

I ran the recording recipe above on both. All 40 logged cruise readings
matched. The two compressed clips differed, with mean structural
similarity of 0.986 across the 60 frames. The newer preview had 60 of
60 quiet ticks and a median of 102 render requests for 16,692 bytes.
Riding had 134 of 135 quiet ticks and a median of 100 render requests
for 16,536 bytes. Frame 489 made six simulation requests for 192 bytes.

## Closing checks

- The normal build passed 1,330 game tests, 17 runtime tests and 32
  Flight tests. The heap build passed 1,335, 18 and 34 respectively.
  The normal configuration was restored and rebuilt.
- NXT passed 792 tests including the slow suite and 38 model checks.
  The units check held across 17 areas. All 81 lines of the 257-sample
  CPU world fingerprint matched the checked-in reference with one worker
  and again with four.
- The WebAssembly target linked with the CI toolchain, Emscripten 6.0.3.
  The local 6.0.10 toolchain failed in the mp-units SI header even on
  a small standalone include. The frame measurements and visual checks
  here cover Metal on this Mac. Browser and console play remain untested.
