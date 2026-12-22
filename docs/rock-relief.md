# A close look at Moppe rock

This is the material experiment from
[Signed distance fields for a lived-in world](signed-distance-fields.md).
It runs in the ordinary terrain and boulder passes. Select
`--graphics-quality cinematic` for relief together with
[ground contacts](ground-contacts.md) and reflected light. Ordinary
play and high use PBR and ground contacts. Balanced, low and Deck
start with both off. Override the material at launch to
compare two treatments at the same lighting and scene resolution.

| `MOPPE_ROCK` | What changes |
| --- | --- |
| `off` | Use ordinary stone, including on cinematic. |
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
    --seconds 10 -- --world-size 80 --terrain-resolution 4096
done
```

## Foliation

Mica follows the strike and dip of each boulder. Repeating a dark layer
every 9.6 cm produced regular stripes across a face even when the rock
was folded. The new field samples elongated volumes along the strike
with a much shorter scale across the bedding. Lenses pinch out and
reappear. Their concentration darkens the mineral, lowers its surface
and polishes exposed flakes. When the pixel grows beyond a lens, the
shader uses an average concentration.

## From joint to pixel

[stone.lisp](../moppe/renderer/shaders/world/stone.lisp) measures the inset
from the planes of the nearest cell of a body-centred cubic lattice. Six
square faces and eight diagonal faces give angular joints. Shearing and
folding the coordinates, closing some joints and splitting along beds give
the stone a grain. The sign of the inset survives the warp. Its magnitude
loses its Euclidean meaning, so using it as a sphere-tracing step would
skip lips.

The depth profile fits inside 35.5 mm. The view ray tests up to ten
intervals. Advance by 80% of the remaining clearance plus 0.32 mm,
capped at 4 mm. This shortens the stride when the ray passes close to
a projecting lip. Reserve the last two samples for the remaining depth
down to 36 mm. At the first change of sign, interpolate, measure again
and interpolate in the smaller bracket. Grazing angles limit the excursion.
Three probes look back toward the sun. The same point controls tangent
slope, mineral colour, recess, diffuse occlusion, roughness and the motion
of the hit in the previous camera. Surface depth, cast silhouettes and
collision stay on the existing mesh.

The shader expands one description of the stone section twice. The
marcher needs just the depth. At the hit, a folded plane carries its
gradient and its value together. The nearest square or diagonal face
and the deeper of two crossing joints each select their own slope.
This keeps a sharp edge between facets without sampling the field four
more times to either side. The slope fades as the pixel grows. A second,
much finer pair of offset cubic lattices picks individual crystals.
Elongated grains and dark sheets of mica follow a fold. A paler quartz
vein crosses them at an angle.

The terrain uses an eye-relative position plus the eye's phase within a
16 m repeat. Every plane closes over the repeat. Boulders use their own
local coordinates and seed. Both share the folded section and
periodic mineral fields and fade the relief by projected pixel footprint
and distance (15–36 m). The boulder retains its moss and snow coverage
and goes through `material-light` in the enabled modes.

## Which way the rock breaks

[Six lateral views](../tools/cleavage.shots) cross the limestone sheet
and the crystalline basement on the same map. Read the limestone cover
from the surface survey. An inclined limestone bed opens along a series
of nearly horizontal ledges of unequal thickness. Iron stains and small
pits interrupt the pale surface. Where the sheet thins, mix the two
openings after measuring them. Interpolating their frequencies instead
would tear the field at the world seam. In granite the exposed quartz
also lowers the local roughness.

The material cache already uses all four attachments. Its normal
texture has one lane for pooling rain on almost horizontal ground
(up component above 0.978). The contribution of the limestone beds
falls to zero by 0.94. Store them with opposite signs in that lane.
Both the near and far shaders recover standing water from the positive
half. This leaves 127 nonzero levels for each. The live shader reads
the same two fields separately. It uses the coarse height mesh, so an
eye a metre from the fine cliff sees a different section in that mode.

## A tumbled block

[Each boulder](../moppe/renderer/shaders/world/boulders.lisp) carries
its own strike and dip. A warped section through that local frame sets
the cleavage, bands of dark mica and the long axes of the small grains.
A quartz vein cuts across them and narrows as it goes. The section lives
inside the block, so a vein can turn a corner and continue down another
face. Mineral polish, lichen pits and the heights that tip the normal
read the same section. Fine detail dies away with the pixel footprint.

The fields that lift a cushion on the mesh also carry its slope in the
fragment. Dampness and the sheltered edge of a crack favour the roots.
Where their signed margin crosses zero a rounded mat meets bare stone.
In the relief modes the side of the mat can hide the surface behind it.
For local margin `r`, slope `s` along the eye ray per metre of height and
curvature scale `k`, solve `h² = k (r + s h)`. The larger root is the
near side. Sample the finest tips there and carry the shift into the
previous camera, just as for the cut in the rock. This tangent
approximation covers the last few millimetres. It cannot change the
outline or shade a second block.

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

A local Metal check compared 1,048,576 random rays through the granite
section against a 0.125 mm step with three bracket refinements. Normal
incidence cosines ran from 0.28 to 1. The 99th percentile of absolute
depth error fell from 0.46 mm at eight fixed steps to 0.0045 mm. A ray
can still skip a lip and land on the wall behind it. The number differing
by more than 10 mm fell from 586 to 53. These are sample counts, not a
guarantee. Halving the reference step itself changed seven answers that
much.

Close relief is optional on the lighter presets. On an M2 Pro, one 12 s lateral pass over the second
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
