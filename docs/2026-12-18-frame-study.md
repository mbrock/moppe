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
