# Vegetation along a Nordic road

Use the southern Baltic lowlands for orchard, oak pasture and hazel.
Follow the road uphill into boreal forest and finally birch scrub. The
photographs below are landscape cues, not identifications of specimens.
Numbers link to local photographs, with [credits and licences](README.md).

| Plant | Where to look | Spring → summer → autumn → winter |
| --- | --- | --- |
| Pedunculate oak (*Quercus robur*) | [Pasture gaps](photos/63-24480059.jpg), old field boundaries and sheltered, sunny lower slopes. Deep fresh loam; give an open-grown crown room on both sides. Avoid peat and high fells. | Late bronze flush, massive uneven green lobes, ochre and brown, then an exposed elbowed scaffold with a few dry leaves on young shoots. |
| Orchard apple (*Malus domestica*) | [Farm tracks](photos/33-19957079.jpg), a sunny house garden or spaced rows on a gentle drained bench above a frost hollow. Occasional escape along a meadow hedge. | Pink buds open white, low leafy bowls, scattered green to red fruit among yellowing leaves, short crooked pruning spurs against snow. |
| Sea buckthorn (*Hippophae rhamnoides*) | [Open strand](photos/82-48468024.jpg) for profile only. On the Baltic coast, look just behind wave wash on sand and raised shingle, in suckering colonies before woodland closes in. | Bare thorny forks with inconspicuous flowers, silver narrow leaves, dense orange fruit along female stems, some fruit remaining on bare grey shoots. |
| Common juniper (*Juniperus communis*) | [Stony grass](photos/64-24480062.jpg), grazed heath, dry sunny verges and exposed ridges. Low mats in wind, occasional spires in pasture. | Pale tips over dark needles, green and blue-black cones together, muted bronze-green through winter. |
| Hazel (*Corylus avellana*) | [Woodland mouths](photos/51-18115755.jpg) on rich fresh mineral soil, sheltered low slopes in broken shade. Several straight rods rise from one stool. | Dangling yellow catkins before leaves, broad overlapping green fans, nuts and yellow leaves, then fine bare rods. |
| Dog rose (*Rosa canina* group) | Rough sunny pasture edges and [fence bends](photos/35-162969533.jpg), dry to fresh soil outside the mown shoulder. | Red shoots, pink five-petalled flowers over arching canes, scarlet hips, thorny bare loops with lingering hips. |

## The canopy and ground layer use different maps

`map/surface.cc` combines soil water, depth, rock, aspect, elevation,
exposure and disturbance. In `game/forest.cc` the streamed forest tests
cover, habitat, groves, burns, trails and home use before neighbours
compete for space. Surviving trees still have to clear roads, buildings,
steep triangles and water. Spruce, pine, birch and fell birch compete by
abundance; pioneers favour birch. A snag is a separate fire outcome.

Understorey uses the flower pass in `renderer/shaders/world/grass.lisp`.
`shrub-beds.lisp` returns juniper, hazel and rose in that order;
`sea-buckthorn.lisp` uses signed shore distance and height above sea
together. These are habitat weights, before the caller excludes roads,
yards and snow. A low lake can resemble the coast: there is no salinity
in this pass. Fresh soil without heather approximates fertility. Aspect
and canopy approximate sunlight, independent of the time on the clock.
