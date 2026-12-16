# Watching the hiker move

Use the white line on the road as a ruler. First watch the silhouette at
normal speed. Then step through a stop, a turn and the first step away.
The camera tracks the ground under the walker so it won't hide a bobbing
head or pelvis. For a pivot, keep the bearing fixed with `tripod`.

```sh
mkdir -p build/motion
MOPPE_WALK_START_ONLY=1 MOPPE_WALK_CAMERA=profile \
  tools/record build/motion/rest.mp4 gait-road --seconds 5 --size 896x504 \
  -- --seed 123 --world-size 80 --terrain-resolution 4096
tools/record build/motion/gait.mp4 gait-road --size 896x504 \
  -- --seed 123 --world-size 80 --terrain-resolution 4096
MOPPE_WALK_CAMERA=tripod tools/record build/motion/turn.mp4 turn-road \
  --size 896x504 -- --seed 123 --world-size 80 --terrain-resolution 4096
tools/reel-feedback --clips build/motion/{rest,gait,turn}.mp4
```

Record the same walk in two builds at matching resolution and frame rate.
`tools/reel-compare build/motion/pair.mp4 old/gait.mp4 new/gait.mp4 --square`
cuts the centre square out of both takes and lines up their frame clocks.
The feedback room keeps the microphone audio with the playhead history,
including slowdowns, pauses and seeks. Review the sound with the action.

## First review

These are subjective rankings of the captured actions. A means the
intent and contacts read in motion, B means there's a visible compromise,
and C means a transition can still break the illusion. Scores apply to
the views below. Probes alone don't get a grade.

| Action | Tier | What to check next |
| --- | --- | --- |
| Walking and running | A− | Follow the loaded heel, then watch the head travel across a stride. Check steep slopes separately. |
| Standing after a run | B+ | Check the knee on the loaded side, the shirt below the ribs and the slow release of the hands. The pack still dominates the profile. |
| Pivot | B+ | Check separation at the knees and where the eyes stop on a reversal. |
| Motorcycle | A− | Follow the near peg, helmet and grips. Check the fingers again at full steering lock. |
| Caddy | B | Watch the duck under the roof, pack and hinged door. The opposite-side exit still slides across the cab. |
| Cast | A− | Follow the reel back past the thigh and up over the shoulder. Watch the boots through the throw. |
| Supper and drinking | B | Check wrist contact, bite, eyelids and beard at close range. |
| Skate and ski | B | Read the transfer of weight from the extended leg and the delay before the torso settles. |
| Swim | B | Watch the six-beat kick and roll for breath. Check the waterline in the transition to sculling. |
| Cape and hair | B | Inspect the pack lid and tail of the seat from both sides. A quick mount can still pull an edge hard. |

For a mount, set `MOPPE_BOARD_CAMERA=side` or `reverse` during a scripted
vehicle interaction. For the other studies use `MOPPE_WALK_CAMERA=quarter`
or `face`. The two bicycle variants have contact probes. They still need a
filmed pass on each side.

## Posture, contact and effort

The stance leg is the rear boot. The pelvis follows small differences in
sole height before enforcing reach. A centimetre of missed road camber is
enough to fold an otherwise straight knee. Compare thigh and shin vectors
on both sides. Pelvis height alone misses a reversed tilt. The test in
[walker_test.cc](../tests/game/walker_test.cc) also checks that changing
effort leaves both soles planted. Keep the abdomen under the lower shirt
and check where the wrist falls against the pocket.

[After the bend](../ideas/after-the-bend.md) isolates the motorcycle's
brace in two short films. A successful dismount takes the remaining
effort into the walker before the parked bike clears it. The walker's
own response takes over from there. A blocked exit leaves the rider on
the bike. A fresh spawn clears the effort.

## Cloth studies

Use `MOPPE_HAIR=long MOPPE_CLOAK=rust` on a take. The other cloak choices
are `pine`, `saffron` and `off`. Compare a clear take with
`MOPPE_WEATHER=rain`, then use the `swim` scene. `MOPPE_CLOTH_REPORT=1`
prints saturation, heat and motion. The mirror has separate history.
Use matching companion builds for the wardrobe and walking pose (wire 38).

The cloak is a 15 by 17 panel. It uses short steps up to 1/120 s in
normal play, compliant constraints and collision shapes for the body,
pack and vehicle. See [XPBD](https://matthias-research.github.io/pages/publications/XPBD.pdf)
and [Small Steps](https://matthias-research.github.io/pages/publications/smallsteps.pdf).
Hair and shirt edges use lighter secondary motion. A closed cab stows the
cape. Teleports and discontinuous time can reset the cloth.

A single moisture and heat state per wearer drives appearance and motion.
Swimming saturates the outfit and cuts atmospheric wind. Sun warms the
fabric and relative airflow speeds evaporation. The model omits fluid
transport between fibres and full cloth self-collision. For a richer
model see [WetCloth](https://www.cs.columbia.edu/cg/wetcloth/index.html).
