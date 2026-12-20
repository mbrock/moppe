# Where the wood meets the ground

The seat around the [pine at Viken](shore-centers.md) has feet only
10 cm across. One terrain sample here spans 19.53 m. Even a detailed map
of forest cover cannot tell a fern which side of a particular leg it is on.

Try `MOPPE_CONTACT=soil` for litter, grass, contact shadows and the waterline
around piles. Switch to `MOPPE_CONTACT=field` to see the same distance at
work. Teal follows bark and orange follows wood. The white lines are 10 cm
apart, through the shallows as well as on land. Leave it unset for normal
play. Both views work without a shore plan.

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
    --clock 12.4 --seconds 13.4 -- --world-size 80 --terrain-resolution 4096 \
    --graphics-disable motion-blur,depth-of-field
done
```

## What is shared

* The forest hands the camera its nearby standing trunks. The builder
  records each bench foot, bearing stone and pile as it makes the mesh.
  Each has a
  [section](../moppe/render/ground_contact.hh), circular or rectangular,
  at the nearest periodic image of the object.
* The renderer [indexes](../moppe/renderer/world/contact_grid.hh) the
  sections in 2 m squares within 24 m of the eye. Each square also gets
  shapes within 60 cm of its edges. A shape crossing cells or the edge of
  the world still has one continuous contour. The empty view binds a
  single zero row.
* [The shader](../moppe/renderer/shaders/world/contact.lisp) measures the
  signed distance to every section in the square, in metres relative to
  the camera. The minimum gives the union and the winning material. Only
  the inner band is useful. Influence fades from 18 to 24 m from the eye.
* A shoot consults the field at its root. Soil and litter meet along an
  irregular edge. The diffuse light falls away at the foot. At the lake,
  screen derivatives of the same distance and water position give the
  outward direction in the water plane. A few centimetres of curved
  reflection and broken foam follow the corners of the pile.

These are plan sections. A leaning trunk, a splayed root, the sloping
side of a stone and the underside of an overhang would all demand more.
At present we get the basal radius of a living tree and one section of a
leaning pile. There is no hydraulic displacement or new collision surface.
The contacts travel with the frame. Nothing is written into the terrain
cache or the saved world.
