# Vegetation along a Nordic road

Use the southern Baltic lowlands for orchard, oak pasture and hazel.
Follow the road uphill into boreal forest and finally birch scrub. The
linked photographs show habitats. See [credits and licences](README.md).

![Spreading oak, rose hedge and flowering orchard above; a ribbon of sea buckthorn below junipers and pines on the Baltic shore](farm-and-strand.jpg)

*Generated composition study, not a photograph or a game capture.* At the
farm, compare the space under the oak with the gaps between apple crowns.
On the strand, follow the bare strip above the waves. The orange fruit
should read as a few connected patches, with dark junipers farther back.

## Farm edges and the Baltic strand

| Plant | Where to look | Spring → summer → autumn → winter |
| --- | --- | --- |
| Pedunculate oak (*Quercus robur*) | [Pasture gaps](photos/63-24480059.jpg), old field boundaries and sheltered, sunny lower slopes. Deep fresh loam; give an open-grown crown room on both sides. Avoid peat and high fells. | Late bronze flush, massive uneven green lobes, ochre and brown, then an exposed elbowed scaffold with a few dry leaves on young shoots. |
| Orchard apple (*Malus domestica*) | [Farm tracks](photos/33-19957079.jpg), a sunny house garden or spaced rows on a gentle drained bench above a frost hollow. Occasional escape along a meadow hedge. | Pink buds open white, low leafy bowls, scattered green to red fruit among yellowing leaves, short crooked pruning spurs against snow. |
| Sea buckthorn (*Hippophae rhamnoides*) | [Open strand](photos/82-48468024.jpg) for profile only. On the Baltic coast, look just behind wave wash on sand and raised shingle, in suckering colonies before woodland closes in. | Bare thorny forks with inconspicuous flowers, silver narrow leaves, dense orange fruit along female stems, some fruit remaining on bare grey shoots. |
| Common juniper (*Juniperus communis*) | [Stony grass](photos/64-24480062.jpg), grazed heath, dry sunny verges and exposed ridges. Low mats in wind, occasional spires in pasture. | Pale tips over dark needles, green and blue-black cones together, muted bronze-green through winter. |
| Hazel (*Corylus avellana*) | [Woodland mouths](photos/51-18115755.jpg) on rich fresh mineral soil, sheltered low slopes in broken shade. Several straight rods rise from one stool. | Dangling yellow catkins before leaves, broad overlapping green fans, nuts and yellow leaves, then fine bare rods. |
| Dog rose (*Rosa canina* group) | Rough sunny pasture edges and [fence bends](photos/35-162969533.jpg), dry to fresh soil outside the mown shoulder. | Red shoots, pink five-petalled flowers over arching canes, scarlet hips, thorny bare loops with lingering hips. |

## From the lakeshore to the fell

| Plant | Where to look | Spring → summer → autumn → winter |
| --- | --- | --- |
| Black alder and willow | [Sheltered banks](photos/46-78894099.jpg), outlet mud and wet ditches. Alder can stand over flooded roots; look for low willow fans in the open, not along the surf. | Catkins before leaf-out, deep green alder beside paler willow, green alder leaves falling beside yellow willow, dark clustered trunks and fine reddish shoots. |
| Common reed and sedges | [Shallow bays](photos/79-18115754.jpg) and [wet meadow seams](photos/65-83308215.jpg). Reeds form offshore tongues in still water; sedge tussocks trace the damp hollow uphill. | Green spears through last year's straw, dense blades, purple then buff plumes on reeds, broken straw above ice. |
| Silver birch and downy birch | Sunny road cuts and abandoned fields on mineral ground for silver birch; wetter hollows and peat edges for downy birch. | A pale green veil over white trunks, dangling fine branchlets especially on silver birch, quick yellow turn, black tracery and white bark in [low light](photos/53-116597692.jpg). |
| Norway spruce | Cool sheltered slopes on fresh, deeper soil. Close the canopy over [mossy shade](photos/49-134641740.jpg) but break it at bog pools and exposed summits. | Lime tips, dark drooping skirts, hanging brown cones, layered snow shelves on the boughs. |
| Scots pine | [Shore rock](photos/84-107144464.jpg), dry sand ridges and thin acidic till. Repeat as stunted, widely spaced stems on peat. | Upright candles, sparse blue-green plates on orange upper trunks, older inner needles yellow, evergreen tufts above open snow. |
| Bilberry and lingonberry | Bilberry carpets fresh acidic forest in broken shade; [lingonberry](photos/77-152061224.jpg) takes brighter dry hummocks. | Bell flowers, blue berries on soft green shoots versus red on glossy leaves, bilberry reddens and drops its leaves, lingonberry stays green. |
| Heather, lichens and sphagnum | Heather and pale reindeer lichens on [dry knolls](photos/75-152061235.jpg); sphagnum in bog hollows. Keep the contrast across just a few metres. | Brown heather tips green up, late purple spikes fade to rust. Lichen stays pale; wet moss swells in green or claret cushions and shows through thawing snow. |
| Mountain birch and dwarf birch | At the windy treeline, crooked multi-stem trees give way to knee-high mats on open heath. Leave exposed crests to rock and lichen. | Late buds, small round leaves, bands of gold and copper, then bent stems emerging from drifts. |

For species photographs compare the [Finnish NatureGate plant guide](https://luontoportti.com/en/)
and the [European Atlas of Forest Tree Species](https://forest.jrc.ec.europa.eu/en/european-atlas/).
The seasons above are art direction. The forest currently colours trees by
an autumn elevation band rather than simulating a calendar of flowering.

## The canopy and ground layer use different maps

`map/surface.cc` combines soil water, depth, rock, aspect, elevation,
exposure and disturbance. In `game/forest.cc` the streamed forest tests
cover, habitat, groves, burns, trails and home use before neighbours
compete for space. Surviving trees still have to clear roads, buildings,
steep triangles and water. Spruce, pine, birch and fell birch compete by
abundance; pioneers favour birch. A snag is a separate fire outcome.

In `plan_forest_tile`, apple and oak can take a live broadleaf site on
fresh low ground away from bogs, exposed rock and steep north faces.
`apple_placement.hh` gets first choice on grazed meadow edges (draw 32).
`oak_placement.hh` favours grazing and verges (draw 33). Keep these draws
independent of the spacing and age draws. The tree threads bind their
render forms in their own headers. Neither rule changes the baked surface
or the proportions in the distant stand raster.

A kept farmhouse also proposes a garden tree beside it and two rows of
three behind it, 8 m apart. These slots compete across tile seams even
where grazing removed the canopy. Judge the plot on the coarse hillside:
tended trees tolerate drier soil than wild apples. Fine terrain seats
the roots and still rules out cliffs. A hollow below the coarse surface
is dry unless the water map shows a real body of water. Roads, wet banks
and buildings can leave gaps. Farm IDs follow the random cell IDs, so
cutting an apple does not remove a neighbouring wild tree on reload.

Understorey uses the flower pass in `renderer/shaders/world/grass.lisp`.
`shrub-beds.lisp` returns juniper, hazel and rose in that order;
`sea-buckthorn.lisp` uses signed shore distance and height above sea
together. These are habitat weights, before the caller excludes roads,
yards and snow. A low lake can resemble the coast: there is no salinity
in this pass. Fresh soil without heather approximates fertility. Aspect
and canopy approximate sunlight, independent of the time on the clock.
