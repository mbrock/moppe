# A village unfolded from its ground

`tools/village-sketch` reads a finished world and works out where one village's
fields, farms, yards, lanes and green would have come to lie. The game can
build that village instead of its usual square. The world and its cache are not
changed, and without the switch nothing is different.

## Visit one

Write a plan from a finished 80 km world in the cache:

```bash
tools/village-sketch ~/Library/Caches/Moppe/world-default-*-4096-123-*.gpu-v2 21 --plan lillbyn.txt
```

Then start the game in the same world:

```bash
MOPPE_VILLAGE_PLAN=lillbyn.txt MOPPE_WALK=village MOPPE_WALK_START_ONLY=1 ./build/moppe.app/Contents/MacOS/moppe --world-size 80 --seed 123 --terrain-resolution 4096
```

`MOPPE_WALK=village` starts where the first lane leaves the road. Leave the
two `MOPPE_WALK` switches out to start at the usual place.

The argument is the village's number in the world's route graph. Without a
number the tool surveys every village. In world 123:

| Site | Village | What the record says | Middle (x, z) |
| --- | --- | --- | --- |
| 21 | Lillbyn | Seven farms by the coast, lived in | 70870, 43560 |
| 24 | Hällhem | Six farms by the river, empty for 22 years | 36440, 76350 |

A plan names its world's seed, resolution and size. The game stops with an
error if the plan was made for another world, or if a step stands on water or
unreadable ground.

## How the centers work

A *center* here is a space with room in it and something round it. Both are
measured with the signed distance field of buildings, trees and land edges
(`tools/village_sketch/whole.py`). Its room is the distance to the nearest
edge. How firmly it is held is the share of its horizon that something closes.

1. Each house takes the best remaining ground. From the second farm on, one
   reason is a side of the shared space that nobody holds yet. That space is
   found again after every farm.
2. The barn's place and turn are chosen for the yard they make with the house.
3. Lanes and walks begin in the yards. The green is kept open where most walks
   cross and there is room.
4. Years later, trees are planted where a yard or the green is most open, on
   the windward side first. They never close a way in or the longest view.
   The bench on the green looks out through that gap.

In the game the ground answers too (`VillageVisit::tend`). Grazing and feet
keep heather and scrub off the fields, yards and green. In an abandoned
village these come back with the years since it was left, and the kitchen beds
are gone. Whether a farm is lived in, empty or fallen comes from the route
graph's record, never from the plan.

## Limits

- One village at a time.
- An unpaved lane is hidden inside a carriageway's verge, about three metres
  short of the asphalt. This rule is shared by every farm drive in the game
  (`RoadSurface::nearest` and `road-nearest` in `terrain.lisp`).
- The survey sees 19.5 m samples. The plan offers several berths along the
  bank and the game builds a pier at the first that fits. Hällhem's bank fits
  none.
- The rules and weights are guesses at how old Swedish villages sat.
