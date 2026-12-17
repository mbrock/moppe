# Level of detail around a moving camera

The dot is your camera. Zoom to 4× and move it east. Watch a large
cream square split into sixteen small squares **before most of them
change colour**. Now fly straight up. At what height does the last
orange square disappear?

```demo
{
  "name": "rings", "title": "Actual terrain draws coloured by mesh spacing around the camera on flat ground",
  "controls": {
    "x": {"label": "East", "min": -224, "max": 224, "step": 4, "value": 0, "unit": " m", "play": 6},
    "y": {"label": "Altitude", "min": 0, "max": 1440, "step": 4, "value": 0, "unit": " m"},
    "z": {"label": "Zoom", "min": 1, "max": 8, "value": 1, "unit": "×"}
  }
}
```

## Spend triangles where you can see them

Imagine drawing a 128 by 128 square of heightmap cells with two
triangles per cell. That costs 32,768 triangles. Far away, several
samples might land in the same pixel. Take every eighth sample along
both axes and you need just 16 × 16 × 2 = **512 triangles** for the same
ground. That choice of spacing is the mesh’s level of detail, or LOD.

| Colour | Distance to nearest ground box, in cells | Vertex spacing |
| --- | --- | --- |
| Orange | Under 72 | ¼ cell |
| Cream | 72 to under 304 | 1 cell |
| Mint | 304 to under 640 | 2 cells |
| Teal | 640 to under 1,408 | 4 cells |
| Navy | 1,408 and beyond | 8 cells |

The [demo](../moppe/site/wiki/demos/rings.cc) gives Moppe’s `Terrain::render`
a flat repeating heightmap with one metre per cell and a view wide enough
to see behind you. It records the squares the game asks the GPU to draw.
Zoom magnifies that record. The lines outline draws, not triangles.

## Why the rings have square teeth

The [game measures](../moppe/game/terrain.cc#L379-L435) the shortest
distance from the camera to a box enclosing each chunk of land. Imagine
inflating a balloon around the camera. As soon as it touches a corner,
the whole chunk qualifies. At 72 metres up, even the ground directly
under you is too far for orange. Reset and try 68 metres instead.

Orange costs sixteen times as much per square metre as cream. So when
the nearest balloon touches a 128-cell chunk, Moppe [splits it](../moppe/game/terrain.cc#L485-L526)
into 32-cell patches and asks the same question sixteen times. Only the
patches the balloon actually touches pay for the extra triangles.

Why measure to the nearest point? If a neighbouring patch stays cream,
**every point on the shared edge is at least 72 cells away**. By then
the orange vertices have [settled onto the cream triangles](saddle.md).
Using the centre could leave a ridge sticking up on just one side.

Filip Strugar’s [CDLOD](https://raw.githubusercontent.com/fstrugar/CDLOD/master/cdlod_paper_latest.pdf)
also uses 3D distance, with a tree of successively smaller squares.
Moppe splits only once. And adding vertices doesn’t create new survey
data. [Where do finer heights come from?](tiles.md)
