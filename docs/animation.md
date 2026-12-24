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

## Cecilia and Marcel

`tools/record build/motion/trio.mp4 knivsta --sheet` follows the three
walkers on a road and cuts to each portrait when they stop. This is a casting
study on the usual land, not a map of Knivsta.

For a scene actor, set `AvatarCustomization` to `.kind = AvatarKind::Gardener` and
`.portrait = Portrait::Cecilia` (1.75 m) or `Portrait::Marcel` (2.00 m).
Pass that style and the actor's own walker and slot to `draw_player`.
The walking pose and its shadow use the same scale and foot probes.
The blue-shirted walker with glasses and a tan pack is a separate
`Portrait::MBrock` (1.82 m). Set `.day_off = true` for a rose polo,
rust pullover or green shirt respectively, without the bag, watch or pack.
These choices are local to the scene and don't change multiplayer saves.

`tools/figure/knivsta.py` rebuilds all three editable models and their bundles.
After editing a Blender file directly, run `gardener_export.py` on it
instead. Format the generated headers with `tools/format`.

## Gardener

The [gardener](../moppe/shared/gardener.cc) shares the hiker's joint frames.
Her mesh uses dual quaternion skinning with separate keys for either hand
and the mouth. The dress spans the two thighs as a single panel. Watch the
front hem as a knee rises and the cuffs when she reaches for the bars.
The belt bag stays on when she lies down or gets into the Caddy.

```sh
mkdir -p build/motion
MOPPE_AVATAR=gardener MOPPE_WALK_CAMERA=quarter MOPPE_HUD=none \
  tools/record build/motion/stride.mp4 gait-road --sheet --audio
MOPPE_AVATAR=gardener MOPPE_RIDE_CAMERA=orbit MOPPE_RIDE_CAMERA_ANGLE=56 \
  MOPPE_RIDE_CAMERA_DISTANCE=3.25 MOPPE_HUD=none \
  tools/record build/motion/bars.mp4 mountain_bike --seconds 7 --sheet
```

Use the `bench` and `passenger` scenes for seated poses. Repeat with
`MOPPE_AVATAR=hiker` to check the shoulder straps and stowed pack.
`./build/moppe-tests gardener` checks the rig, equipment, camera cutaway,
motion across the saddle and agreement between the mesh and close shadow.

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

The [body simulation](../moppe/shared/physiology.cc) runs once per physics
step. The same breath, pulse and brace continue across a change of seat.
The [game inputs](../moppe/game/game_session_body.cc) include the load on
the rider, an approaching vehicle, cold, wetness, shelter and heat. A short
sprint spends stamina and leaves a slow breath recovery. After a long
walk, fatigue also slows the release of tension under load. A meal eases
hunger. Warmth relieves the need for a sauna. A seat supports part of
the load while the shoulders, wrists and head settle at different times.
These are animation controls with game time scales.

## See and hear the signals

Record a single native take. `tools/reel-body` draws four seconds of
history **below** the original frame and copies its audio. The traces
show the pulse wave, lung fill and tension. A high breathing rate can
persist while the brace has already dropped. Switch from `--sound full`
to `--sound body` to hear just the breath and heartbeat.

The full mix places a heel strike at each planted half of the same
stride the legs use. A hard road brings out the impact. On soft
ground, grit trails it as the sole rolls. Swimming, climbing a sauna
ladder, skating and skiing leave the boots quiet. The motorbike gets
one exhaust pulse per two turns. Speed and throttle estimate its pitch,
with a separate tyre sound for rolling and sliding. [Sista ljuset](
../film/lastlight.toml) cuts from boots to the bike with the game mix.

```sh
mkdir -p build/motion
MOPPE_BODY_REPORT=1 tools/record build/motion/run.mp4 recovery \
  --sound full 2>build/motion/run.log
tools/reel-body build/motion/run.mp4 build/motion/run.log build/motion/pulse.mp4
MOPPE_WALK_APPROACH=rain MOPPE_BODY_REPORT=1 \
  tools/record build/motion/after.mp4 steam --sound full 2>build/motion/after.log
tools/reel-body --needs build/motion/after.mp4 build/motion/after.log \
  build/motion/steam.mp4
tools/reel-feedback --clips build/motion/{pulse,steam}.mp4
```

`MOPPE_WALK_APPROACH=rain` puts eight simulated minutes of wet uphill
walking into the body and fabric before a scripted take. It leaves the
clock, weather, supplies and starting position of the shot unchanged.
Repeat without the switch to see the same seat and light after a fresh
start. Use the original log for each take. The recorder writes one row
per accepted frame, even when starting midway through an action.

The longer `sauna` scene uses the actual bathhouse by the lake. Record
the cold start with the live stereo mix to see why the first splash
does so little. The upper bench heats faster than the floor. A hot
pour dampens the shirt near the stones first. As the vapour reaches
the bench, breathing and tension respond. Cloth retains heat after the
walker leaves. The changing room and loft shelter the walker from
rain and wind but have no separate air simulation.

```sh
MOPPE_WALK_APPROACH=rain MOPPE_BODY_REPORT=1 MOPPE_CLOTH_REPORT=1 \
  MOPPE_SAUNA_COLD=1 MOPPE_SAUNA_PROFILE=1 \
  tools/record build/motion/sauna.mp4 sauna --audio 2>build/motion/sauna.log
tools/reel-body --needs build/motion/sauna.mp4 build/motion/sauna.log \
  build/motion/lakeside.mp4
```

In multiplayer, the local camera can see a guest hang a pack or take
a seat. Those actions also stow the guest's cloak. Guests between
actions do not transmit their location inside the room or fabric heat.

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
cape. Teleports and discontinuous time can reset the cloth. Shadow and
colour draws share one cloth pose. Use the [material moves](model-materials.md)
to check that the weave and the edge of a shadow stay with a fold.

A single moisture and heat state per wearer drives appearance and motion.
Swimming saturates the outfit and cuts atmospheric wind. Sun warms the
fabric and relative airflow speeds evaporation. The model omits fluid
transport between fibres and full cloth self-collision. For a richer
model see [WetCloth](https://www.cs.columbia.edu/cg/wetcloth/index.html).
