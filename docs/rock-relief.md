# A close look at Moppe rock

This is the material experiment from
[Signed distance fields for a lived-in world](signed-distance-fields.md).
It runs in the ordinary terrain and boulder passes. The switch is read at
startup. Unset it for the original material.

| `MOPPE_ROCK` | What changes |
| --- | --- |
| `pbr` | Use the scene's material lighting on loose stone. |
| `flat` | Add the mineral colour, micro-normal, recess and roughness fields at the mesh surface. |
| `relief` | Find the visible point down the view ray and test the sun ray for occlusion. |
| `field` | Inspect recess in red, coverage in green and blocked sunlight in blue. |

[Five matched shots](../tools/stone.shots) show a wall, a shadowed crag,
two sides of a loose block and an exposed slab. These are survey positions
on a local 80 km, 4096-sample, GPU-grown world with seed 123. A different
land bake or version can put a camera underground. For any other world
launch normally with the same switch and walk up to an outcrop.

```sh
for mode in off pbr flat relief field; do
  MOPPE_ROCK=$mode MOPPE_OPENING="$PWD/tools/stone.shots" \
    MOPPE_WEATHER=clear MOPPE_HUD=none MOPPE_DAY=0 MOPPE_VIDEO_HEIGHT=1080 \
    tools/record "/tmp/stone-$mode.mp4" opening --size 960x540 --clock 11.8 \
    --seconds 10 -- --world-size 80 --terrain-resolution 4096 \
    --graphics-disable motion-blur,depth-of-field
done
```

## From joint to pixel

[stone.lisp](../moppe/renderer/shaders/world/stone.lisp) measures the inset
from the planes of the nearest cell of a body-centred cubic lattice. Six
square faces and eight diagonal faces give angular joints. Shearing and
folding the coordinates, closing some joints and splitting along beds give
the stone a grain. The sign of the inset survives the warp. Its magnitude
loses its Euclidean meaning, so using it as a sphere-tracing step would
skip lips.

The depth profile fits inside 40 mm. Eight 5 mm steps bracket a crossing,
then interpolate it. Grazing angles limit the excursion. Three probes look
back toward the sun. The same point controls tangent slope, mineral colour,
recess, diffuse occlusion, roughness and the motion of the hit in the
previous camera. Surface depth, cast silhouettes and collision stay on the
existing mesh. No part of this experiment makes a new navigable surface.

The terrain uses an eye-relative position plus the eye's phase within a
16 m repeat. Every plane closes over the repeat. Boulders use their own
local coordinates and seed. Both share the analytic derivatives of two
periodic mineral fields and fade the relief by projected pixel footprint
and distance (15–36 m). The boulder retains its moss and snow coverage
and goes through `material-light` in the enabled modes.

## The riverbed at ankle height

On a washed bank the relief modes also resolve the smaller stones below
the loose mesh cutoff. [Four low passes](../tools/shingle.shots) show
the same patch with the sun behind it and from above. Use the command
above with `tools/shingle.shots`, `--clock 14.45` and `MOPPE_CONTACT=soil`.
Compare `flat` with `relief` as a grain rises clear of its neighbours.
Use `field` to see which joints shut out the sky and sun.

[Shingle](../moppe/renderer/shaders/world/shingle.lisp) carries two sizes
of water-worn ellipsoid in the terrain's 8 m local repeat. The coarser bed
has diameters of 55–109 mm, the finer one 21–42 mm. A pair of currents
distorts both lattices together. The same field lets silt wash back up
over them. The work fades by pixel footprint, first for the fine grains
and then into the existing filtered bank.

In each lattice, the eye ray in unit sphere coordinates gives a quadratic.
Take the nearer root on the upper half, recover the slope from its
gradient and keep the highest crossing. The projected radius at maximum
obliquity plus the largest centre offset fits within one cell, so only
the four enclosing corners can contribute a hit. For each size, test the
sun from the exposed height and measure sky occlusion in the joints.
The short shadow fades before its source leaves that cell. Long shadows
and interreflection between grains remain approximations. The inset and
the raised grains both carry their displacement into the motion vector.

## Cost and limits

Keep this opt-in. On an M2 Pro, one 12 s lateral pass over the second
crag with a 960 × 540 scene and 1920 × 1080 output gave 4.8 ms versus
5.4 ms median GPU scene time for the middle four timing windows
(`MOPPE_NHAL_TIMINGS=1`, original and relief). Startup and the final
window varied markedly. Recheck with the same view and render scale. The
full image also includes foliage, temporal reconstruction and
post-processing.

On an M5, the four moving views in `tools/shingle.shots` at native
1280 × 720, cinematic, cost 3.69 ms of terrain time before the raised
grains and 5.14 ms with them. Those are means of four 120-frame timing
windows with pass breakdown on, relief and contacts active both ways.
Total GPU time was 18.29 and 18.46 ms respectively. The other passes
varied with GPU frequency. Use the terrain times to budget a close-up.

The lattice can repeat on a large face. Very shallow angles lose
parallax, and narrow cracks can slip between samples. Examine the moving
edge of a joint against `flat` before increasing depth or sample count.
