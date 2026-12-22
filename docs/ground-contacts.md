# Where wood and stone meet the ground

The seat around the [pine at Viken](shore-centers.md) has feet only
10 cm across. One terrain sample here spans 19.53 m. Even a detailed map
of forest cover cannot tell a fern which side of a particular leg it is on.

Ordinary play, high and cinematic include litter, grass, contact shadows
and the waterline around piles. Use `MOPPE_CONTACT=soil` to try them on
a lighter preset, or `MOPPE_CONTACT=off` to remove them.
Switch to `MOPPE_CONTACT=field` to see the same distance at
work. On the ground, teal follows wood and stems, orange follows built
sections and blue follows loose stone. On the stone itself, orange
measures back to the bed and teal to the water. The white lines mark
10 cm increments of estimated distance, through the shallows as well
as on land. Both views work without a shore plan. The game resolves
this choice before it streams the first tree.

The smallest circular sections belong to unpicked mushrooms. Their
negative material tag carries the stem radius in the shader. The
litter fringe, crease and vertical limit scale with that radius. This
keeps a chanterelle from clearing the same patch of ground as a pine.
The basket is applied before collecting sections and casting shadows,
so both disappear in the picking frame. The stem stands on the graded
terrain triangle even where a bilinear habitat sample sits above it.

For matched views on the original seed 126 bank, first follow the
[survey instructions](shore-centers.md#try-it). With that same `study`
directory, from the checkout run

```sh
for view in off field soil
do
  MOPPE_SHORE_PLAN="$study/shore.plan" MOPPE_SEED=126 \
  MOPPE_CONTACT=$view MOPPE_OPENING="$PWD/tools/shore-contacts.shots" \
  MOPPE_VIDEO_HEIGHT=1080 MOPPE_WEATHER=clear MOPPE_HUD=none MOPPE_DAY=0 \
    tools/record "/tmp/feet-$view.mp4" opening --audio --size 960x540 \
    --clock 12.4 --seconds 13.4 -- --world-size 80 --terrain-resolution 4096
done
```

## What is shared

* The forest hands the camera its nearby standing trunks. The builder
  records each bench foot, bearing stone and pile as it makes the mesh.
  Each has a [section](../moppe/render/ground_contact.hh)
  at the nearest periodic image of the object. Nearby boulders come from
  the resident drawing tiles, including the ones behind the eye.
  When the camera lands outside that window the first frame brings in
  the nearest 192 m of tile centres (a three by three square at 128 m
  pitch). Otherwise the rock, its shadow and its contact would all arrive
  one frame after the river. The collision window stays with the player.
* The renderer [indexes](../moppe/renderer/world/contact_grid.hh) the
  sections in 2 m squares within 24 m of the eye. When stone is present
  the grid extends to 60 m for its volumes. Each square also gets
  shapes within 60 cm of its edges. A shape crossing cells or the edge of
  the world still has one continuous contour. The empty view binds a
  single zero row.
* [The shader](../moppe/renderer/shaders/world/contact.lisp) measures the
  signed gap to each candidate in the square, in metres relative to
  the camera. The minimum gives the union and the winning material. Only
  the inner band is useful. Plan sections fade from 18 to 24 m from
  the eye. The reach of stone depends on the size of the block.
* A shoot consults the field at its root. Soil and litter meet along an
  irregular edge. The diffuse light falls away at the foot. At the lake,
  screen derivatives of the same distance and water position give the
  outward direction in the water plane. A few centimetres of curved
  reflection and broken foam follow the corners of the pile.

## Foundations

The [bridge builder](../moppe/game/bridge_render.cc) records the plan
section and top elevation of each abutment, pier, culvert wall and
verge post as it makes the mesh. The contact is a rectangle, ignoring
the 38 mm chamfers on the corners of a pier. Above the bearing face
the section fades out in 10 cm so it cannot reach through the road.
The list is ordered by easting. On a seam the camera visits both strips
and moves each footing to its nearest image.

The concrete's damp margin follows the ground triangles at the corners.
The [material sheet](../moppe/render/surface_detail.cc) has the same
480 working texels and 16 texels of gutter per side as the clothing
and bike materials. It carries two finishes. A 2.4 m repeat of cast
concrete has 6 mm of available relief for its pores, aggregate and
board marks. On the galvanized rails the zinc bloom chiefly affects
roughness. `MOPPE_SURFACE_DETAIL=0` keeps the underlying materials.

At a bridge the driving surface spans the full width of the shoulders.
Only the fill outside that width turns back into the abutment. The
last two metres use the approach segment's own end flags, including
where the deck wins the road query at the common edge.

## Across the road and at your feet

A five-metre block can fill a quarter of the picture from 35 m away.
Blocks of radius 80 cm or more keep a second scale of the same sculpted
field. The small cube has 12 cells per edge and uses the same triangle
planes and advancing fronts as the close one. Approaching over the last
24 m, the two readings blend in **signed metres**, before a shoot tests
for space or the soil meets the stone. Both scales share one mirror hull.
The outer field fades over the last 12 m of its 60 m reach. A crowded
bank can bring either handoff closer.

The ground uses the gap in three ways. A thin deposit interrupts the
surface colour, raises its roughness and turns the normal out from the
foot. A tall face cuts off more of the sky than a loose chip does. For
height scale `h` and gap `d`, the blocked fraction is proportional to
`1 - d / sqrt(d² + h²)`. This estimates the effect inside the narrow
band. Finally the outward gradient screens direct light on the side
away from the sun, where a shadow-map bias can let it leak underneath.
The snow bank and loose chips retain their own contributions.

## Shrub roots

Planting decides which shoots survive the water, road, yard and solid
masks on the GPU. Each surviving shrub [writes its centre and
radius](../moppe/renderer/shaders/world/shrubs.lisp) once, before the
crown splits into overlapping detail levels. A hazel stool includes the
ring of poles, a juniper spreads lower as it widens, and the neck of a
rose is narrow. Elevation keeps a root below a bridge off the deck.

The [scatter index](../moppe/renderer/world/scatter_grid.hh) shares the
chip-count binding. It clears both ranges before culling, even where
there are no rocks. The root window holds 80 × 80 planting cells, two
words per cell, in millimetres relative to the eye. The closest grid
vertex gives all four candidate cells. Every other root is at least
39 cm away because planting leaves a tenth of each 65 cm cell empty
at either end. The largest stool and fringe together reach 36 cm.
This is a receiver on the ground only. A bush cannot evict itself or
displace the water like a solid pile.

## A shoot between two roots

[These four views](../tools/root-flare.shots) follow a spruce, a pine, a
silver birch and a fire snag. Watch the gaps between the arms. The same
seed chooses the tree's shape and turn for the wood, the ground and the
grass. The field ends at the buried tips. The blades in the pockets are
free to open. A shoot within reach of the wood checks the far end of
its arc as well as its foot. When blocked it turns and grows upwards.
The same check works on a pile or the lip of a stone.

The [tree blueprint](../moppe/render/tree_archetypes.cc) passes each
tapering segment of the root system to the
[field builder](../moppe/renderer/world/root_field.cc). Project it onto
the soil, trimming where its upper surface goes underground. Along that
segment the closest point on the axis and the closest disc can differ.
The wider end can be nearer. Take the smaller signed gap across all the
branches and the flared collar, in units of trunk radius.

Each rooted variant has a 96 × 96 grid of cells. One float holds two
12-bit distances in steps of 1/256 of a radius. A single float4 read
gives all four corners for either of two adjacent cells. Every tree of
one kind and variant shares a 72 KiB table. Only variants within the
window travel with the frame. A tree with no spreading roots keeps the
circular section.

This estimates the footprint on a local ground plane. It omits the lean,
the fine ridges of the bark and the changing heights of the soil across
the root fan. The field helps the grass and the closing seam. The wood
still casts its own shadow.

## Where the meadow meets a cut

A broad habitat sample can cover both a meadow and the cliff below
it. At the [limestone face](../tools/cleavage.shots) look along the
top edge. The blades, ferns and flowers withdraw as the actual ground
turns down. The local test uses the same three terrain vertices as the
rooting plane, or the crown of the road on a track. The upright part
of the normal controls how many shoots survive, from all at 0.78 to
none at 0.63. Fallen litter can still rest against a steep face.

The low sheet of grass between patches measures the normal across
neighbouring pixels. Read its horizontal derivatives relative to the
camera to keep the fine gradient in the last kilometres of the map.
Between 10 and 34 metres, let the broader habitat take over again.

## Different outlines at the surface and on the bed

See the [four close views](../tools/rock-contacts.shots) with no shore plan.

```sh
MOPPE_OPENING="$PWD/tools/rock-contacts.shots" MOPPE_SEED=123 \
MOPPE_CONTACT=field MOPPE_ROCK=relief MOPPE_HUD=none MOPPE_DAY=0 \
MOPPE_WEATHER=clear MOPPE_VIDEO_HEIGHT=1080 tools/record /tmp/rock-feet.mp4 \
  opening --size 960x540 --clock 14.45 --seconds 12 -- --world-size 80 \
  --terrain-resolution 4096
```

The [boulder field](../moppe/renderer/world/boulder_field.cc) starts
from the same 320 triangles as the close mesh, before snow and moss lift
the cap. Viewed from its centre the stone is almost star-shaped. Sample
the outer exit along directions on six cube faces. The first six
centimetres follow the intersected plane. Further out, a sharp corner
must round off. Grow two surfaces at 22 and 60 cm by advancing the
radial graph along its normals. The twelve chart edges are joined after
each step. A sphere around each original vertex preserves sharp tips
that fall between samples.

Each direction stores the plane slope and intercept and two inverse
depths. Four neighbouring directions suffice for a query at any height.
The water, the river bed and an individual rush all ask at their own
positions. The normal view spends this information on the shaded seam,
vegetation cover and the reflection at the waterline.

## Looking back from the boulder

The [stone shader](../moppe/renderer/shaders/world/boulders.lisp)
measures three gaps. Each vertex of a nearby block samples the same
road-cut triangle that supports the grass. The gap along the ground
normal sets the depth of the damp foot. A separate vertical gap to the
water sheet polishes the stone just above the surface. The stain climbs
a little higher through cracks and porous patches. This lets a leaning
stone rest on a slope with a level waterline.

Each visible fragment can also look up the nearest solid, skipping the
block itself. Light falls away on both sides of a joint, sharply in the
last few centimetres. The field view shows the nearest boundary on the
stone too. Orange measures the bed, teal the water and blue a neighbouring
block. At a join between colours the two distances are equal.

## Loose chips

The little stones scattered around a parent live entirely on the GPU.
The scatter already knows the supporting triangle. It stores the normal
clearance of the chip centre, its vertical gap to the water and how wet
that triangle is. The vertex shader carries both planes across the chip.
The damp edge follows the slope and the polished edge stays horizontal.

The terrain, its raised grains and the stones can all ask how much sky
a nearby chip blocks. The pink patches in `MOPPE_CONTACT=field` show this
short-range effect. Compare the first two views in
[the shingle pass](../tools/shingle.shots) with `soil`. These chips have
real 80-face sun shadows. Their diffuse occlusion uses a slightly
flattened ellipsoid and fades away from the camera between 4.5 and 6.5 m.
A chip skips its own centre when it looks for neighbours.

Split a 15 m square round the camera into 40 × 40 cells. A small chip
can intercept the direct beam out to 2.8 radii, a larger one out to
1.5 radii. With the change at 125 mm and maximum radius of 247 mm
both distances are under the 375 mm pitch. Scatter to the cells in
reach, dropping corners the disc misses. Each pixel then needs only
one short list. In a field without trees or buildings the empty
contact header still carries the inspection flag for loose material.

Each cell holds 16 shapes. When it fills, read the shared overflow
too. Taking the maximum ignores duplicate entries. Reserve the full
nine writes for each of 4,096 chips and four for each possible leaf
in the 64 × 64 bank survey. The shape records take 1,232 KiB between
the 192 KiB chip draw list and 192 KiB root list. Clear the eight
header words, the 1,600 counts and, when shrubs are active, their
12,800 words of root positions. No shape record needs clearing.

## Water moving around a solid

Two derivatives of the gap and two of water position give the direction
out of a joint in the plane of the water. As a ripple nears a wall its
normal component weakens. At the shoulders it runs a little faster.
A short standing wave and a line of broken foam form on the upstream
face. Still water keeps a small curve in the reflection. The effect
fades on the submerged crown of a block where the horizontal gradient
vanishes, and on frozen water.

Close to the boundary the reflected ray probes the opaque depth at
distances down to 2.5 cm, then rejoins the usual sequence from 40 cm
out. This catches the underside of a leaning stone without shrinking
the search for the opposite bank.

Tilt down in [the four mirror shots](../tools/water-mirror.shots).
A reflection can show the crown after it leaves the picture. Where
screen depth loses the surface, follow the reflected ray through the
nearby boulders. Split 2.32 m into two equal segments. Every object
within 60 cm of a cell appears in its list. Therefore each midpoint
supplies all candidates for its entire segment. A hit in the first
segment finishes the search.

The distance samples themselves can miss a tip. The ray intersects
the 320 triangles before moss and snow lift the crown. Each of the 20
original faces has four children with four triangles apiece. Bound each
group by a sphere around its sculpted corners, then test only surviving
triangles. All stones share one 80-row index. Per stone, 100 spheres,
162 vertices and one tint take 4,208 bytes. With all 96 tables active,
the additional grid data stays under 396 KiB.

At the hit use the actual opaque colour if its depth agrees. Otherwise
light the facet with the local sky and sun, darken its wet foot and
allow snow on the upper faces in winter. This fallback approximates
the surface colour. It leaves out fine mineral detail and vegetation.
The last 70 cm fade into the distant reflection. This short trace
covers stone within 14 m of the eye. Distant banks, trees, boats and
people still depend on the picture and the horizon.

A Metal check sent 2,097,152 rays through two arrangements of stones
on a corner of the 80 km map. The shader found the same 723,976 hits as
a double-precision triangle search. The largest distance difference
was below 0.01 mm. These measurements cover the bare mesh, before
the surface shading and the blend at the screen boundary.

## Reading a current

Follow the scraps of foam beside the block in
[the pool](../tools/water-mirror.shots). The slow current carries
a loose cluster for 3.7 seconds. A second cluster, half a cycle out
of phase, lets the first disappear without reversing the flow.
Each cluster has two layers of bubbles. The centres drift within
their cells. Their bright rims leave dark water showing in between.

Use the wave gradient to bend both layers together. Add the integer
cell address only after computing the local offset. At 70 km one
single-precision step is nearly 8 mm. Adding the world position first
would move a small bubble its whole width.

A point needs only four nearby centres in each layer. The nearest
omitted centre is at least 0.63 cells away. The largest radius and
the filter together reach 0.626. Blend to the measured mean of each
layer as its bubbles fall below a pixel. Over 1,048,576 positions
on Metal, a 36-centre search changed coverage by less than 0.0003.

## Where ice closes around rock

The wind vector that combs the snow bed scours the exposed face and
packs a broken ridge in the lee. A second query follows the refracted
view 12.6 cm into the sheet. Where the stone widens under the ice,
a blue shadow can show beyond the surface opening. Short stress lines
have their own width across the projected pixel. Both the snow ridge
and those fine fractures disappear with the contact field.

In the shallows a snow bed can return enough light to wash out the
reflection. Here the bed light travels down and back up through the
water. The mirror keeps its share of the light at grazing angles. The
deep sheet keeps its original response. Compare the close shore with
the `skate` recording from blade height.

## Where the wind packs snow

Try [the four snow views](../tools/drift.shots) at 8.71 for a long
shadow, then at 12.62 to see the powder bank in direct light.
The ground takes the gradient of its distance to stone, bark or wood.
In the lee of that boundary the snow stands up in a bank that runs out
in at most 48 cm. Wind scours a narrower groove on the opposite face.
A boot or tyre pressing the snow down also flattens the bank.

The [bank profile](../moppe/renderer/shaders/world/terrain-snow.lisp)
in a section normal to the foot is a parabola. Starting at the ground
or the wall, intersect the view ray with that curve. The first root
gives the slope, the gap left open to the sky and the point to reproject
into the previous frame. Only the sheltered bank displaces the light
sample. The windward groove changes the slope. Travel along a grazing
ray stops at 46 cm. The original mesh still writes depth.

For the foot on the stone, interpolate the snow blanket over the same
triangle that carries the grass, using the stone's local supply of snow.
A sample of the continuous drift directly at the foot can be more than
10 cm from that surface. The crown settles on the broad face and has
its own rolled edge. The two sun maps include the raised snow and moss
on the stones. The distance tables and diffuse ray proxies retain the
underlying rock.

## Where the rain stops

In the [evening walk through Sandnäs](../tools/lanterns.shots), look
across the mouth of the arcade. The wet path loses its sheen between
the posts. Just outside each eave, the ground catches a strip of
runoff. Follow it through the bend.

The particles and the terrain read one table of up to eight roof spans
from the [same survey](../moppe/game/weather_roofs.cc). Take the larger
of the plan distance to the eave and the vertical gap above the curved
roof, then the minimum over the spans. A drop vanishes in 35 mm. On
the ground, dampness spreads over 25 cm with a broken margin. Outside
the eave another 33 cm can collect water on level ground. The response
to nearby lamps follows this local wetness. These are instantaneous
responses to the weather. No water is stored between showers.

## Stone under the arcade

The ends of each pair of bays locate the edges of the street. The
first bent sets out the courses for the entire walk. Reordering the
roof survey at a bend or crossing the end of the map leaves the joints
in place. In [the paving shader](../moppe/renderer/shaders/world/flagstone.lisp)
the cutter makes each split once for both neighbours. Grass, heather,
sward and flowers withdraw from the same strip. A shallow footpath lip
at a crossing settles by at most 91 mm towards the rendered terrain.
The original grade, foot traffic and collision surface stay intact.

Every iron shoe sits on a level cut through an irregular granite block.
Its twelve faces broaden towards the surveyed foot and dip into the
ground. Three repeats of the grain close around that perimeter. The
contact section, the sun caster and the rendered stone use the same
surveyed height on either side of the street.

The signed distance to a rounded rectangle sets the roll of a flag.
The top is 1.1 to 5.5 mm below the reference plane. A 24 mm bevel
meets the moss at 21 mm depth. With relief on, follow the eye ray to
the first face. Squared distance outside the inner rectangle is convex,
so the intersection with its tangent plane cannot skip that stone.
Limit each advance to the first possible bevel of the next stone.
Always stop at the bedding plane. The warp and wear are held fixed
during this short trace. The surface normal, sun test, mineral colour
and motion all use the hit.

The lamp itself has a broad reflection in polished granite and a
narrower one where the ground is wet. Follow the reflected ray up to
the parabolic roof of each nearby span, check the crossing against its
edges and light the underside with the local lamps. This works even
when looking down with the whole vault out of frame. It represents
the continuous birch lining. The small ribs and individual posts are
absent from this reflection.

## Limits

The window reuses shapes as the eye moves, including across a world seam.
Up to 96 nearby stones of at least 12 cm radius share 1 MiB of fine
distance samples. Up to 32 blocks use another 507 KiB of coarse samples.
The mirror hulls and cell references are separate. The smaller chips have
their own index described above. The field is approximate at sharp
ridges and inside folds. A ray could step past a surface if it used these
distances for sphere tracing. Cinematic mesh queries use
[actual triangles](nhal.md#cinematic-lighting).

Living trunks and built supports still use plan sections. There is no
hydraulic displacement or new collision surface. The contacts travel
with the frame. Nothing is written into the terrain cache or saved world.
