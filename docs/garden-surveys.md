# Import or update a Dārzs survey

Use this for a real plot, an irregular heightfield or a second round of
measurements. For drawing a plot by hand see the [planner guide](garden.md).
The project is a folder. A garden can begin as a sketch, acquire surveyed
ground, and keep the same garden plans. A measured building can be part of
the survey. Use **Edit site** for the things you want to move in every
design, and **Layouts** for alternatives.

## Open an existing study

The original survey with `site/survey.txt` opens directly. For the editable
library, use **Your gardens → Make a copy** or run the commands below.
Choose a new directory. Its name becomes the display name.

```sh
app=./build/moppe-garden
"$app" --site "$OLD/site" --copy-project "$HOME/Gardens/My garden"
"$app" --site "$HOME/Gardens/My garden/site" --check-project
```

A copy gets a new property ID. It copies the active survey assets exactly
and writes the existing features, named layouts and examples against that
ID. The study's yard, photographs, scans, solar clock, existing beds and
special equipment remain available. Standalone source data, past survey
revisions, exports and edit history stay with the original. Back up the
whole folder to keep them all.

**A project copy is private.** The working data can include a tracing
image, embedded photograph textures, scan, address and exact coordinates.
Inspect it before sharing. A saved group is a way to send a few proposals
with relative positions.

## Register a new surface

Build the [desktop planner](garden.md#start-a-session) first. Run the
following in the checkout. Use a separate Python environment.

```sh
tmp=$(mktemp -d)
python3 -m venv "$tmp/env"
py="$tmp/env/bin/python"
"$py" -m pip install -r garden/survey/requirements.txt
"$py" -m unittest discover -s garden/survey
```

The example below creates an artificial hill in a Swedish grid. For a real
property supply the elevation raster and survey coordinates instead. Keep
the recipe and input files together outside the checkout.

```sh
"$py" - "$tmp" <<'PY'
from pathlib import Path
import sys
import numpy as np
import rasterio
from rasterio.transform import from_origin

x, z = np.meshgrid(np.arange(-32, 33), np.arange(-32, 33))
surface = 40 + .025*x - .015*z + .8*np.exp(-((x-2)**2 + (z+2)**2)/14)
with rasterio.open(Path(sys.argv[1])/'hill.tif', 'w', driver='GTiff',
                   crs=5845, transform=from_origin(499967.5, 6600032.5, 1, 1),
                   width=65, height=65, dtype='float32', count=1) as out:
    out.write(surface.astype('float32'), 1)
PY
cat > "$tmp/study.json" <<'JSON'
{
  "name": "Hill garden",
  "revision": "spring",
  "epsg": 3006,
  "origin": [500000, 6600000, 40],
  "vertical": "RH 2000",
  "clock": "stockholm",
  "terrain": "hill.tif",
  "credit": "Synthetic example",
  "note": "Spring surface before grading",
  "boundary": [[499990, 6600008], [500010, 6600008],
               [500007, 6599998], [500000, 6599993], [499990, 6599993]],
  "gate": [499996, 6599993],
  "start": [499996, 6599995],
  "grids": [
    {"name": "garden", "spacing": 0.25, "bounds": [-14, -12, 14, 12]},
    {"name": "field", "spacing": 2, "bounds": [-32, -32, 32, 32]}
  ]
}
JSON
app=./build/moppe-garden
project="$tmp/Hill"
"$py" garden/survey/import_terrain.py "$tmp/study.json" "$project"
"$app" --site "$project/site" --check-project
"$app" --site "$project/site" --mode plan --section -8 0 7 0
```

### Coordinate rules

- All dimensions are metres. `epsg` is the projected grid of the drawing.
  `origin` gives easting, northing and reference height. Use the same
  horizontal and vertical references for every revision. A short
  `horizontal` label can replace the default projection name. `clock`
  accepts `riga`, `stockholm` or a fixed UTC offset in hours.
- `boundary`, `gate` and `start` are **absolute easting, northing**
  pairs in that projection. Put the gate on the boundary and the walking
  start inside. The importer computes latitude, longitude and grid north.
- Grid bounds are **local** left, top, right, bottom. East increases X.
  South increases Z. A point at X = 3, Z = −1 in this example is at
  500003 E, 6600001 N. A relative height of 0.4 is 40.4 m RH 2000.
- The raster can use another horizontal projection. Supply elevations
  in metres in the declared vertical datum. Check the source metadata
  yourself. The importer transforms horizontal coordinates, honours
  band scale and offset, and never converts vertical datums. It samples
  bilinearly at pixel centres and stops on holes or missing coverage.
- Use one to four grids, finest first. Each can override `terrain`.
  Allow a metre around the outline at minimum and leave room for the
  camera. Keep the plot within 200 × 200 m and each grid within two
  million samples. Space outer grids by integer multiples of the next
  finer spacing. End a fine tile on coarser cell edges. It blends into
  the next tile over one coarse cell. Finer spacing adds vertices for
  local grading. The accuracy still depends on the source.
- For a grid texture set `image` to an object such as
  `{"file": "colour.tif", "pixels_per_metre": 4}`. The first three
  bands should contain RGB in 0–255. Top-level `aerial` and `drone`
  objects of the same form supply alternative views over the fine grid.
  Register an ordinary, unprojected tracing image with **Image** in Plan.
- Use `note` for the date and uncertainty visible in the library.
  `credit` is a short source line. An optional `attribution` array
  of text paragraphs travels with the active survey in `sources.txt`.

## Add a better measurement

Give it a new revision name. In this example a narrow cross section
changes the height of the strip while leaving the earlier import intact.

```sh
"$py" - "$tmp" <<'PY'
from pathlib import Path
import sys, json

root = Path(sys.argv[1])
cfg = json.loads((root/'study.json').read_text())
cfg.update(revision='autumn', note='New levels along the path',
           sections=[dict(line=[[-8, 0], [1, 0], [8, 0]],
                          offsets=[-2, 0, 2], fade=[1, .6],
                          levels=[[39.9, 39.9, 39.8],
                                  [40.3, 40.15, 40.1],
                                  [40.4, 40.3, 40.2]])])
(root/'updated.json').write_text(json.dumps(cfg))
PY
"$py" garden/survey/import_terrain.py "$tmp/updated.json" "$project" \
    --revision-only
"$app" --site "$project/site" --use-survey autumn
"$app" --site "$project/site" --check-project
"$app" --site "$project/site" --use-survey spring
```

A section uses local X,Z stations, signed offsets to the right of
the line and **absolute** heights at each offset, in order. The fade
distances blend the ends and the sides back into the original surface.
Keep the entire strip inside the fine grid.

For individual spot heights, add this object to the recipe. Each point
gives local X,Z in metres and the absolute ground elevation in the same
datum as the raster. For example, a reading 23 cm below a threshold at
40.40 m gives 40.17 m.

```json
"spots": {
  "radius": 2.5,
  "max_change": 0.6,
  "points": [[1.12, -0.87, 40.17], [2.4, -0.6, 40.22]]
}
```

The importer fits corrections to the existing slope after grading,
sections and tile joins. The walking surface passes through the readings
even between grid vertices. Samples beyond the radius of every reading
are unchanged. Keep each circle inside the fine grid, at least two cells
in radius. Use up to 256 distinct readings. An optional `max_change`
rejects the entire update if any vertex moves farther than that many
metres. Check the datum and inspect a profile through the readings before
relying on a new surface. Intervening ground is still an estimate.

The importer stages a complete revision under `site/surveys/NAME/`.
Use simple names containing letters, digits, hyphens or underscores.
Existing directories are never replaced. With `--revision-only` the
plot boundary, camera, features and designs are untouched. For a drawn
plot, align the raster origin and axes with the existing drawing and check
the clock, latitude, longitude and bearing in **Edit plot**. The first
survey fixes the projected frame for later imports.

**Edit plot → Next** previews a staged survey. **Save plot** or
`--use-survey` checks the frame, existing features, current designs,
examples and render assets. A successful switch replaces only
`site/plot.txt`. A conflicting layout must be moved out of the way
before switching. A different origin, grid or vertical reference requires
registration to the original frame. Reopening an older revision works
the same way. Close other editors on the property before making changes.

## Supply custom geometry

The [importer](../garden/survey/import_terrain.py) accepts two optional
Python callbacks. `grading(study, x, z, heights)` returns a finite array
of heights relative to the reference height on the finest grid. It runs
before the measured sections. `build(study, grids)` runs after joining
the grids. Write compiled assets to `study.out`. A private model can
use [Yard](../garden/survey/places/geometry.py) with the fine grid.
Keep the callbacks and source artwork alongside the recipe. The compiled
project runs offline without Python or the original rasters.

For example, build a small canopy at the origin of the survey. This
assumes level ground under the two posts. Choose the grid by the name
in your recipe. The frame uses local metres and angles in radians.

```python
from places.geometry import Yard

def build(study, grids):
    yard = Yard(grids['garden'])
    frame = yard.frame(0, 0)
    for x in (-1, 1):
        frame.box((x, 1.1, 0), (.1, 2.2, .1), (156, 125, 86), 'pine')
        frame.obstacle((x, 0), .1, .1, 2.2, 0)
    roof = frame.at(layer='roof')
    roof.box((0, 2.25, 0), (2.4, .1, 1.4), (70, 78, 83), 'iron')
    yard.write(study.out)
```

`write` exports a textured body, the optional detail layers and collision
records. The same opaque triangles supply the cursor, printout and sun
study. For a complex street or facade, use `write_street` instead. It
allows a simpler `shade` layer for the fixed body. Leave the removable
canopy out of that layer to keep it from blocking the cursor twice.

Use the `roof` layer for a removable cover. **C** lifts it for the camera
and cursor while it continues to cast a shadow. `cloth` and `roof-cloth`
are translucent. Put their opaque frame in the body or roof. The
`summer` layer appears in close views during the growing season. All
these layers use the same material atlas, including on a project copy.

The compiled manifest is `survey.txt` with header `MOPPE_SURVEY 1`.
It names each grid in order. A `.height` file holds little-endian uint32
width and height, float32 X, Z and spacing, then relative float32 heights
in row order. The [reader](../garden/survey_source.cc) accepts these
optional sidecars. Use one record per line and local coordinates.

| File | Record |
| --- | --- |
| `features.txt`, `landmarks.txt` | `x z name` for the property and wider view respectively |
| `trees.txt` | `x z height radiusX radiusZ stemRadius species local` with 1 for a near tree or 0 for context |
| `walls.txt` | `x1 z1 x2 z2` for a blocking line |
| `places.txt` | `solid x1 z1 x2 z2 depth bottom top` for a box along the given centreline, or `floor x1 z1 x2 z2 depth top` for a walking surface |
| `catchments.txt` | `x z width depth eave angle name`. Angle clockwise from east in degrees. Elevations of eaves, box edges and floors are relative to the reference height. |
| `turf.mask` | One byte per fine sample. 0 bare, 1 lawn, 2 verge, 3 stubble. |

### Working doors and a second floor

A survey may add these records to `places.txt`. Distances are local
metres. A centreline and depth describe a rectangle as for `solid`.

| Record | Purpose |
| --- | --- |
| `room x1 z1 x2 z2 depth top` | Main floor and camera cutaway volume. Leave openings in the wall solids. |
| `door x1 z1 x2 z2 floor height degrees leaves name` | Closed sill, signed opening angle and one or two leaves. The first point is the hinge. A second leaf mirrors at the far end. |
| `loft x1 z1 x2 z2 depth top` | Walkable upper floor and its cutaway extent. |
| `upstairs x1 z1 x2 z2 depth bottom top` | Obstacle on the upper floor. |
| `stairs x1 z1 x2 z2 depth bottom top bx bz tx tz` | Flight across the centreline, floor elevations, then the lower and upper landing points. |

One house can have several exterior doors. Name their hinge-relative
meshes `door-0.mesh`, `door-1.mesh` and so on, in declaration order.
Local +Z runs from hinge to latch. Supply a single panel per door.
Opening moves both the drawn panels and the walking and spray obstacles.
Reserve a clear stance on each side including the swing radius.

Supply a room, loft and stairs together for a second level. The two
landing points determine the direction. Same-side landings yield a
return flight, opposite sides a straight stair. Keep obstruction boxes
around the well and both landings free. The cutaway shows the fixed
ground-floor furniture, adds `inside.mesh` and `loft.mesh` for the
upper floor, and restores `loft-inside.mesh` and roof detail when
viewed at eye level. Check the view from each entrance, stair landing
and both sides of any double doors.

Always run `--check-project` on a new build. Inspect a ground-level view,
a known section, the shade under the building and both paper sizes.
The [offline smoke test](../tools/garden-smoke) exercises both survey
formats without any private data.
