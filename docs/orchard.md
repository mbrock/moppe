# The lemon bend

Run south along the stone beds, then west toward the water. The walker
steers to a point 3.4 m ahead on the curve using normal running input.
The two openings in the parapet lead out to the strand.

```sh
tools/fetch-land 4096 play 123 80
cmake --build build --target moppe
tools/record orchard.mp4 orchard --size 1280x720 --sound full --sheet
film/orchard orchard.mp4 trailer.mp4
```

For a free walk use `MOPPE_BIOMES=1 MOPPE_OPENING=none MOPPE_WALK=orchard
MOPPE_WALK_START_ONLY=1` with `--seed 123 --world-size 80
--terrain-resolution 4096`. The lane starts the shot at (45830, 9430) m.

This is one garden on the [study](biomes.md) shore. The published land is
only about a metre above the sea here. Three raised beds give the lemons
height without changing the flood survey, lifting the shore or rerouting
the roads. After the outing sites and approaches are planned, reject the
plot if the sampled footprint meets a clearing, road or the 8 m waterline
reserve. The planting line keeps 33 m from the finished shore and 3.46 m
from the lane centreline, measured radially from its 34 m bend.

The lane uses the normal driveway tread. Each bed and parapet segment
is a solid oriented box shared by the walker and vehicle physics. The
individual facing stones and plants are decorative. The retained mesh
casts into the same shadow pass as the bridges. There is no new terrain
cache, carved recess or regional citrus simulation.
