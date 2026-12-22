# The ground across the road

The most useful pair from Temple on 22 December 2026 is 006 and 013.
In both pictures a boulder seemed to float above the verge. In 006 the
rock was too far away to affect the soil. In 013 the meadow was growing
in the air in front of it. Turning up contact shading could never fix
the second picture.

This tests three ideas from [the distance field
plan](signed-distance-fields.md) together. Publish the shape where it
is known, let receivers ask for the gap in metres, and give the
resulting materials the same light. A signed gap can shape the meeting
of stone, earth and plants. It cannot locate a missing road cut or
restore a mineral grain lost to the pixel filter.

The numbers below refer to run `20261222-091504`, revision `ac104efe`.
The [twenty views](../tools/temple-ground.shots) use its local GPU land,
seed 123, play, 80 km, 4096 samples, tag `0xc66dd4e6`, cache v59.
Check the tag on launch. Different land can put a saved eye underground.
The fixes change the rendering and the placement of small things on the
finished ground. They don't require regenerating that land.

## Walk the same line

From the checkout, after building the game, choose an output directory.
The first 45 seconds visit the twenty views in clear afternoon light.
The director appends its usual six-second arrival at home.

```sh
if test -f "$HOME/.config/moppe/media-root"; then
  out=$(tools/media-dir road-study) || exit 1
else
  out="$HOME/Movies/road-study"
  mkdir -p "$out"
fi
df -h "$HOME" "$out"
MOPPE_OPENING="$PWD/tools/temple-ground.shots" MOPPE_SEED=123 \
MOPPE_HUD=none MOPPE_WEATHER=clear MOPPE_DAY=0 \
  tools/record "$out/temple.mp4" opening --clock 14 --seconds 45 \
    --fps 30 --size 1280x720 -- --world-size 80 --terrain-resolution 4096 \
    --seed 123 --graphics-quality high --render-scale 1
```

For comparison with one saved shot, use its own hour and weather in
the comments. The `clock` in the shot describes elapsed seconds for the
wind and other animation. The weather name and hour alone cannot recover
the exact cloud history, exposure, temporal samples or the player's lean.
For a fixed crop of a moving shot, remove its final push or truck.

```sh
awk '/^world / || /^shot temple-013 /' tools/temple-ground.shots \
  > "$out/one.shots"
MOPPE_OPENING="$out/one.shots" MOPPE_HUD=none MOPPE_SEED=123 \
MOPPE_CLOCK=12.92208 MOPPE_WEATHER=clear MOPPE_SCREENSHOT_FRAMES=24 \
  ./build/moppe.app/Contents/MacOS/moppe --windowed \
    --window-size 1920x1080 --graphics-quality high --render-scale 0.5 \
    --world-size 80 --terrain-resolution 4096 --seed 123 \
    --screenshot "$out/temple-013.png"
```

That window on a 2× Mac draws a 1920 × 1080 scene for a 3840 × 2160
picture. The old saved settings gave the drawable and the requested
scale. Full native 4K hid the stripe in 013. Half resolution reproduced
it. New **P** shots include the [actual scene dimensions](features.md)
and both material modes. Match those before drawing conclusions from a
change in sharpness.

## What to look at

**006, 007, 018 and 019 · What touches the ground?** In 006 the first
block's centre was 34.6 m away and its radius about 5 m. Even its near
side missed the old 24 m window. The original play settings also left
both stone PBR and contacts off. Compare `MOPPE_CONTACT=off`, `field`
and `soil` at fixed `MOPPE_ROCK=pbr`. The large stones now keep a
second, cheaper field to 60 m. Blend distances before asking whether
grass fits. The same gap now shapes litter, surface normal, roughness
and local light. The shaded face can still have a polygonal outline.

In 019 the shrub existed only in the GPU planting pass. Its surviving
stool now enters the [contact field](ground-contacts.md) there, once,
even while two crown meshes crossfade. A colour painted into the habitat
map would have remained under rejected plants. In 020 removing the
periodic mica signal removed the stripes. [Mineral lenses](rock-relief.md)
now run along the bedding and peter out across the face.

**009, 010, 015 and 016 · What carries the deck?** Follow the outside
edge of the shoulder into the end wall. The approach used to carry a
free edge past the bank. Return only the fill to the bank over the last
two metres. The driving width stays constant. The bridge builder now
supplies the footings as it makes the sections. Look for bearings,
the thin web between flanges, the culvert lining and the folded marker.
Use `MOPPE_SURFACE_DETAIL=0` to separate concrete and zinc from form.

**013 and 027 · Which surface owns the meadow?** In 013 the pink strip
survived removing the tread and bypassing the terrain material cache.
Removing the middle-distance meadow alone cleared it. Its vertices
followed uncut ground while the foreground blades stood on the road
cut. They now [survey the same heights](grass-radius-handoff.md) and
release the cut as the terrain itself coarsens. Check both sides of
the bend while changing scene resolution.

In 027, bypassing the cache could bury almost the entire foreground.
Both shaders now fetch the fine height atlas, including for the ribbon.
`MOPPE_TERRAIN_CACHE=0` is useful again for comparing materials. It
still evaluates them with a different filter. This second fault alone
doesn't explain every stripe in the original heather.

**000, 005, 012 and 022 · What does one pixel cover?** A low eye sees a
long, narrow patch of asphalt. One mip chosen for its length erased
detail across the road. Four taps along the long axis now preserve the
width up to 4:1 anisotropy. Test the gravel and the paint as well as
the asphalt. A coarser aggregate carries the surface beyond the range of
individual grains. The same
[filter](../moppe/renderer/shaders/world/ground-detail.lisp)
serves the soil and exposed bed.

**017, 023, 024, 026 and 028 · What is growing here?** The juniper's
wide fans read as flat blades. Narrower sprays share sky visibility
measured on the unfolded mesh from five directions. Check the lit tips
against the inner branches, then check 023 for the tall, open grass.
The broad pale foreground of 024 proved to be reindeer lichen in a
material mask. The lower mats leave hollows that the planting pass
can also find. In 026 each chanterelle stands on the graded triangle.
It now casts a shadow and has a stem-sized contact that leaves with it
when picked. Its generous scale remains intentional. Watch 028 for a
front moving through the flowers instead of tips reversing in unison.

**025 and 029 · Is the lake flowing?** The running-water mask was zero
in both views. Holding wind still left stipple at the edge. Reducing
the reflection march jitter helped there, while the central reflection
in 029 still slid. Sheltered ripples now vary in place with a smaller
travelling component. Keep the camera still and compare a tree's
reflection to its trunk. This leaves the shape of the shore unchanged.

## Measurements

These are local Apple M5 measurements. For the timing check, alternate
the old and revised builds in A B B A order at native 1920 × 1080, high,
with `MOPPE_NHAL_TIMINGS=frames`. Take the median of 130 steady intervals
between submissions in each run, then average the two medians. These
include host work. The revised build included the wind and low mats,
before the final planting sample and cache-bypass fix.

| View | Original (ms) | Revised (ms) |
| --- | ---: | ---: |
| 000 gravel | 32.86 | 35.22 |
| 006 hillside | 27.43 | 26.82 |
| 012 asphalt | 26.04 | 26.80 |
| 019 shrubs | 24.00 | 26.02 |

Two short motion checks isolate individual changes. Crop coordinates
below are given on a 960 × 540 reference image. Multiply by two for the
60 fps recordings and four for the 4K stills.

* In 012 the standard deviation of adjacent horizontal luma differences
  over (325,225)–(467,272) rose from 1.96 to 2.83 levels. With a 2.4 m
  push and a 60 cm truck over four seconds, track the road patch
  (308,218)–(429,290) two frames apart. After affine alignment its
  median high-frequency residual divided by contrast fell from 0.259 to
  0.237. This checks whether the extra grain moves with the road.
* In 029 measure dense optical flow in (490,228)–(768,298) four frames
  apart over 2.4 seconds. The median downward motion fell from 0.38 to
  0.07 pixels. This measures drift in the reflected image.

The next comparisons worth keeping separate are distant flower coverage
in 003, subpixel burned branches in 002 and the outline of the lake in
021. None can be settled by a darker contact band.
