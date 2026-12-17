# Streaming a heightmap eight tiles at a time

Move **First column** from 0 to 1. Seven columns stay put. The gold
one jumps eight places. Now switch off **Blend edges** and look at
the dark hole. Which of its neighbours changed when you flipped the switch?

```demo
{
  "name": "tiles", "title": "Fine terrain weights across a wrapping eight by eight tile window with one late tile",
  "controls": {
    "x": {"label": "First column", "min": 0, "max": 15, "value": 0, "play": 9},
    "y": {"label": "One slot late", "value": true},
    "z": {"label": "Blend edges", "value": true}
  }
}
```

## Keep the last seven columns

Navy means the ordinary heightmap is all we have. In the bright area
Moppe can use a finer map. This extra layer [normally switches on](../moppe/terrain/tile_refinement.cc#L520-L531)
when the ground samples are more than three metres apart. Refining a
64 by 64 tile to 256 by 256 gives four times the resolution along each
axis. Doing that everywhere would take sixteen times the height storage.

Instead, the [cache](../moppe/terrain/fine_terrain_cache.hh#L21-L43)
keeps room for 64 fine tiles in a square. Think of the GPU texture
holding them as a book of maps, an **atlas**. Gold marks its first
column. World columns 0 and 8 both use that space: divide by eight and
keep the remainder. Only one can belong to the moving window at a time.
After one step east, 56 tiles can stay exactly where they are.

The [game](../moppe/terrain/fine_terrain_cache.cc#L337-L423) follows the
camera in whole tiles, drops tiles that left and queues missing ones
nearest first. Here streaming means generating detail locally and
uploading it. The [experiment](../moppe/site/wiki/demos/tiles.lisp)
supplies a pretend readiness map to the real shader. The same storage
slot is always late until you untick the box. No workers run here.

## A ready tile can still need its neighbour

Suppose fine ground stands a metre above coarse ground. Switching maps
at the border would leave a metre-high step. With blending on, the
four neighbours facing the hole give up that extra metre gradually.
The [shader](../moppe/renderer/shaders/world/terrain.lisp#L111-L167)
checks both the window and one ready bit per slot. It fades over 35%
of a tile beside a missing neighbour and 42% at the window boundary.
At column 12 the window crosses the map seam. The bright band continues
through it. The top and bottom never fade away because all eight rows fit.

The colours show the weight at tile positions. A [height lookup](../moppe/renderer/shaders/world/terrain.lisp#L178-L233)
also needs all four samples around the point to be ready. Otherwise it
uses coarse ground. The [mesh rings](rings.md) decide how many vertices
to draw independently of which heights are ready.

For the same trick of refilling just the exposed strips at several
scales, see Losasso and Hoppe’s [Geometry Clipmaps](https://hhoppe.com/proj/geomclipmap/).
Next, [how does light follow the finer ground?](hillshade.md)
