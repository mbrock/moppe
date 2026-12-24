# Dārzs · a walkable garden plan

Dārzs opens a garden with a drawn or surveyed surface. Terrain, boundaries, trees,
neighbouring buildings and yard stay in one local coordinate frame. The
application uses Moppe's SDL host on desktop and WebGPU, renderer, walker, route search,
character rig, atmosphere and solar clock. It opens a property
without generating or changing a game world. See
[Dārzs and the Moppe engine](garden-architecture.md) for the architecture,
performance measurements and limits of the model.

The application and importer live in `garden/`. The surveyed geometry,
photographs, scans, exact geographic reference and design files are separate
local data. A checkout alone does not include that private study. For the
adaptable Kalna location in normal play see [the Rīga guide](riga.md).

## Start a session

For the [browser planner and individual garden links](garden-web.md), use
`make garden-web-serve` and open <http://localhost:8080> in a WebGPU browser.

Build with the desktop dependencies in the repository guide. On Linux run
these commands inside `nix develop`. A project directory holds `site/` and
the editable plan beside it.

```sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build --target moppe-garden
./build/moppe-garden
```

The standalone planner opens `~/Gardens`. Use `--projects DIR` to choose
another library, or `--site "$PROJECT/site"` to open one property directly.
Browsing and previewing a new property leave the library untouched.

### Try the cottage

Choose **Try an example**. Use **Next** or Tab to compare the kitchen
garden with an open lawn. **Create copy** saves both layouts in a new
property. Switch to **Garden** for a walk from the gate past the beds
and wildflowers. Use **Plan** to move a bed, and **Edit site** to move
the cottage or an established tree across both layouts. The example is
an ordinary project in [garden/examples/cottage](../garden/examples/cottage).

**Your gardens → Make a copy** does the same for any garden.
The copy has its own identity, site, layouts and layout history. It
leaves the original files, exported documents and photographs alone.
Opening an original survey in place still works. Make a copy to bring
it into the plot editor. That includes all layouts and the active
survey with its compiled textures and scans. A saved tracing image also
travels with a copy. For a new measured property, see
[Import or update a survey](garden-surveys.md).

### Make a garden

On first launch, enter a name and a width and depth between 4 and 200 m.
Choose the entrance side and either **Open** land or **Rails**. For a rail
fence, enter the clear gate width in metres. The fence follows the slope
and appears in the sun, walking and print studies.
The preview shows the outline, true north,
the starting point and the area. Tab and Shift+Tab move between fields.
Typing replaces a highlighted value. Decimal points and commas both work.

- For sunlight, set latitude and longitude in degrees. South and west are
  negative. Enter `riga` for Latvian time, `stockholm` for Swedish time or
  a fixed UTC offset in hours, including fractions. The defaults are for Rīga.
- Grid bearing is the clockwise angle from true north to the top of the
  plan. Slopes give the rise in metres per 100 m along the two grid axes.
- **Create garden** or Enter makes a new project folder and opens Plan.
  The property lives in `site/plot.txt` and your first saved edit creates
  `design.garden`. Each garden has its own layouts, exports and identifier.
  An existing folder is never overwritten.
- Use **Layouts → All gardens** to switch projects. Select an entry to
  preview its last layout, then press Enter or **Open garden**. Arrow keys
  browse, N starts a new garden and F5 rereads the folder. To import an
  existing project, put its whole directory in the library.

### Refine a property

In **Your gardens**, select a plot and choose **Edit plot**.
You can correct the name on the plans, location, clock, orientation,
grades, fence, entrance and outline as measurements come in. The folder
name and property identifier stay fixed. Width and depth scale the
boundary from the upper-left corner of its drawing grid. Every object
keeps its position in metres. A moved entrance gets a new walking start.

**Save plot** or Enter checks the existing features and every saved
layout, including ones saved while the form was open. If a smaller
boundary cuts through a bed, move it in the named layout first. A valid
revision replaces only `site/plot.txt`. Escape cancels. Use **Make a
copy** first to keep the original property as an alternative.

On measured land, **Next** beside the survey name previews other
revisions. Look at the contours and the note below the outline.
**Save plot** picks that survey for every layout. It keeps planted
positions in the same grid. Use **Cancel** for a look without saving.

### Draw a boundary

Use **Draw boundary** for a plot that isn't rectangular. The form's width
and depth set the drawing grid in metres. Changing either later stretches
the outline along that axis. Check the actual area in the preview.

1. Start with **Rectangle**, **L shape** or **Cut corner**. Drag numbered
   corners or click a side to add one. **Split next side** adds a point
   halfway to the next corner. **Remove corner** joins its neighbours.
2. Select a corner and enter its distances east and south from the grid's
   top left. The arrow buttons step through the corners in order. Tab moves
   between measurements and Enter applies a value. Typed distances ignore
   the 25 cm snap.
3. Drag the gold dot or choose **Entrance** and click a side. For an exact
   position, enter the distance along that side to the middle of the gate.
   The white dot marks where you'll start walking. Leave room inside the
   entrance and keep the opening on one side.
4. **Undo** and **Redo** apply to entire drags. Escape cancels a drag or
   measurement. **Use boundary** returns to the form. **Cancel** leaves
   the previous boundary in place. Nothing is written until **Create garden**.

### Trace an overhead image

For a local plot, open **Image** in Plan and choose a PNG or
uncompressed BMP. A measured drawing works too. Keep it under 64 MiB,
8192 pixels on either side and 16 megapixels overall. Hosts using SDL
older than 3.4 accept BMP only. From the command line, use
`--site PATH/site --reference IMAGE` to open a draft directly.

1. Choose **Align two points**. Mark A and B on the image, ideally
   opposite corners of the property. Scroll to zoom, right-drag to pan.
2. Repeat A and B in that order on the ground. Gold dots snap to exact
   boundary corners. Backspace goes back one step. The image scales and
   turns without stretching. Check a third landmark for distortion.
3. Drag to move the sheet or adjust its width, angle and opacity.
   **Save image** keeps it under every layout of this plot. Escape
   cancels the draft. Open **Image** again to replace or remove it.

Press `P` to show or hide the saved image, including while editing the site.
It starts hidden unless launched with `--layer aerial`. The picture is
a guide for drawing. It contributes no buildings, shadows or obstacles
and stays out of printed plans. A copy of the project includes
`site/reference.map` with the RGB pixels and placement. Remove it before
sharing a project if the photograph is private. The original file is
never changed.

### Model what is there today

On a local plot, choose **Edit site** in Plan. Put down the existing
house, shed, paths, paving, fences, benches, taps, beds and trees with the same
drag handles and measurement fields as the layout editor. Use **Name**
to identify a feature. **Discard** returns to the layout you left.
The site editor holds changes in memory until you choose **Save site**.

The saved features share one file, `site/existing.garden`, beside
`plot.txt`. They stay in place when you hide proposals, try an empty
layout, study daylight, plan routes or print a design. The roof list
includes the existing buildings. Edit the site again to move them.

For a bed you already have, set the frame size in **Edit site** and
choose **Save site**. Right-click it in any layout to plant it or add
mulch. Each layout can grow a different crop in that same box. To move
or resize the frame, clear the crop and mulch in the layouts that use
it first. You can rename the frame without disturbing any planting.

Saving checks the walking start and the layouts in the project. If a
new wall would run through a planned bed, the editor names the layout
and item. You can move the wall or discard the site edit, move the bed
and try again. A successful edit keeps compatible undo steps. Back up
the entire project folder to keep the property and its layouts together.

Features supplied directly in `plot.txt` and imported surveys stay fixed.
The site editor adds a shared, editable layer over either type of ground.

### Bundle the planner

On macOS `garden/bundle-mac --library build` makes a locally signed
`build/Dārzs.app` for the standalone planner. An app moved next to a
`site/` opens that property directly.

On macOS, `garden/bundle-mac "$PROJECT"` installs a locally signed
`Dārzs.app` beside `site/`. It requires `rsvg-convert` from librsvg to make
the icon. The application locates the survey relative to its own bundle.
Move the project folder as a unit. The library and single-project bundles
use different identifiers so the two can open side by side.

For a portable copy, use the bundled static SDL instead of a local
installation. Turn off the development checkout as a fallback for missing
assets. Run the copy from another directory to check the resources and
the adjacent survey.

```sh
cmake -B build-bundle -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_DISABLE_FIND_PACKAGE_SDL3=ON \
  -DMOPPE_SDL_SOURCE_ASSETS=OFF -DCMAKE_C_FLAGS="-ffile-prefix-map=$PWD=." \
  -DCMAKE_CXX_FLAGS="-ffile-prefix-map=$PWD=." \
  -DCMAKE_OBJCXX_FLAGS="-ffile-prefix-map=$PWD=."
cmake --build build-bundle --target moppe-garden
garden/bundle-mac --build build-bundle "$PROJECT"
folder="$(cd "$PROJECT" && pwd)"
codesign --verify --deep --strict "$folder/Dārzs.app"
bin="$folder/Dārzs.app/Contents/MacOS/moppe-garden"
"$bin" --site "$folder/site" --check-project
(cd / && unset MOPPE_ASSETS && "$bin" --screenshot /tmp/garden.png --frames 12)
```

Use **Make a copy** first to separate your working project and its
history from the copy you intend to give away. Check the resulting
files, including any tracing image, exact coordinates, survey credits
and saved designs. The local signature does not include notarization.

## Try a different property

The [Orchard example](../garden/examples/orchard/site/plot.txt) is invented.
It has a rotated house, a shed, trees and an L-shaped boundary. Copy the
whole project into a fresh directory to keep the example clean.

```sh
PROJECT="$(mktemp -d)/Orchard"
cp -R garden/examples/orchard "$PROJECT"
./build/moppe-garden --site "$PROJECT/site" --mode plan
```

For a custom boundary or fixed buildings, edit the project’s
`site/plot.txt` before laying out proposals. A minimal
20 by 30 metre garden looks like this.

```text
MOPPE_PLOT 1
id meadow-01
name Meadow
location 57.1 24.7 riga
corner 0 0
corner 20 0
corner 20 30
corner 0 30
gate 10 30
start 10 26
```

Use one record per line. Comments begin with `#` on their own line.
Coordinates are local metres, +X east and +Z south. Choose an origin you
can find again. Plans and CSV files report northing as minus Z.

- Give each property a different permanent `id` using letters, digits,
  underscores or hyphens. The display `name` can change. Keep the same
  axes and origin when refining a plot. Layouts store local coordinates.
- `location LATITUDE LONGITUDE CLOCK` uses degrees north and east. Use
  `riga` or `stockholm` for local time, or a fixed UTC offset in
  hours, such as `-5` or `5.5`. A fixed offset stays fixed all year.
  The display and printed study identify the selected clock. A negative
  latitude shifts seasonal colours, blossoms, crops and deciduous cover
  six months. The sun always follows the actual date and location.
- List the boundary corners in order, without repeating the first. Keep
  each dimension within 200 m. Put `gate X Z` on the edge and `start X Z`
  at a clear spot inside. Test the outline with `--audit` before editing.
- Optional `fence HEIGHT` adds a continuous timber rail fence, 0.3 to 2.5 m
  tall. Leave this out for open land. Use `opening WIDTH` for the clear
  width of the gate, from 0.9 to 10 m. To fence just part of the site,
  choose open land and draw individual runs in Plan.
- Optional `slope EAST SOUTH` gives the rise in percent along each axis.
  `slope 2 -1` rises 2 cm per metre east and falls 1 cm per metre south.
  Height is zero at the origin. Optional `north DEGREES` gives the true
  bearing of grid north, clockwise from true north.
- Optional `arrival HEADING PITCH RANGE` frames a garden view at the
  walking start. Angles are in degrees and range is in metres. Moving
  the entrance resets this camera.
- `building X Z WIDTH DEPTH EAVES RISE ANGLE NAME` places a closed building
  with its centre at X Z. Eaves are above centre ground. The ridge runs
  along the width, rotated clockwise from east. Use zero rise for a flat
  roof. The walls block routes and planting. The mesh casts shade. A water
  butt uses the nearest eave by default. Click the roof name to change it.
- `tree X Z HEIGHT EAST_RADIUS NORTH_RADIUS TRUNK_RADIUS SPECIES` places
  a fixed tree. Use `spruce` or `pine` for evergreen cover. `mark X Z NAME` adds a
  label and a sun audit point. Use `landmark X Z NAME` for nearby places
  such as a road, a pond or the next field. These appear in the wider
  district view (`4`). Names can contain spaces. The plan makes room for
  named objects and crops first, then labels one of each unnamed tool.

All gardens share the walker, proposal tools, named layouts, route
study, sunlight, terrain sections and printing. Add taps to model
the water supply. A survey can supply imagery, a registered scan,
custom geometry and roofs. The original study also includes the
street main, outdoor kitchen and digger.

## Take a walk

- Click open ground to walk there. Double-click to run to the same point.
  Drag to look around, scroll to zoom, or take over with WASD and hold
  Shift to run. Press `R` to look ahead.
- Click a bed for **Walk**, **Sow** or **Mulch**. The pin shows which bed
  you are tending. Choose **Water** or spray the soil with the hose.
  As in Kalna, 0.14 litres starts growth. A fresh planting takes about
  80 seconds on foot to ripen. Click the ripe bed to **Harvest**, then
  water again. Each centimetre of mulch retains 10% of the dose after
  picking. Water and growth last for the visit to this layout. Plan still
  shows the seasonal preview and saves crops and mulch as before.
- Click the gardener or press `I` to change avatar or
  view, or put down the hose you are holding. Press
  `Shift+I` for help. The wheel uses Moppe's controls. Point at an icon
  and click, or select with arrows, the scroll wheel or `R` and confirm
  with Space or Enter. Right-click or Escape goes back.
- On a survey with working doors, click a closed door to approach, open it
  and step through. Click its open panel to close it. Right-click the panel
  to choose the action. Click the stairs to change floors.
  **Garden** lifts the roof indoors and **Eye level** keeps the ceiling.
  Leave the hose outside before entering.
- Right-click a patch of ground to read its daily direct sun, inspect
  the current obstruction, measure or place a bed, tree, berry bush,
  hedge, water butt, path or compost bin. A hover outlines the footprint.
  In the garden the character walks to a reachable edge before placing it.
  Escape cancels a walk or pending action.
- Click a raised bed and choose **Sow** to plant lettuce, carrots, tomatoes,
  strawberries or Three Sisters (maize, climbing beans and squash).
  **Clear crop** leaves mulch in place. On foot, the gardener does the
  work on arrival. In Plan, right-click the bed to edit it immediately.
- Select a new raised bed to see the estimated litres of fill and the
  depth range from the high to the low side. The top stays level. Height
  is measured at the centre. If ground protrudes above the soil plane,
  raise the bed or move it. Fill estimates integrate the gap inside
  the boards over the modelled ground, before settling or excavation.
  The printed schedule totals new beds only.
- On foot, choose **Mulch**, then straw or leaves and a depth of 2, 5 or
  8 cm. **Remove mulch** keeps the crop. In Plan, **Add mulch** shows
  quantities for this bed and the total for that material across the
  layout. **Clear bed** clears both while keeping the surveyed boards.
  Quantities use the soil surface inside the modelled boards, before
  settling or allowing for gaps at stems. The [CSU Extension mulch
  guide](https://extension.colostate.edu/resource/mulches-for-the-vegetable-garden/)
  covers the effect of mulch materials on evaporation and temperature.
  The depth buttons compare quantities and appearance only.
- Move the date slider to see illustrative seedlings, flowering, fruit
  and empty beds at rest. The annual crop stays in your layout through
  winter. Click **Crops by month** above the slider or press `Shift+C`
  in any view for the full-grown bed preview. Repeat to follow the
  calendar. This switch changes the bed illustration only.
- In **Plan**, choose **Grow** for raised beds, fruit, shrubs, hedges,
  clover, wildflowers, shade trees and spruce. **Build** has houses,
  sheds, fences, benches, patios, paths, compost bins and water butts.
  A local plot also has a **Hose post**.
  A bench can stand on a patio. A tree can grow in a patch of flowers.
  Click for the usual size or drag to draw. Draw between opposite
  corners for a bed, building or patch. For a path, fence or hedge,
  drag along the centreline. Right-drag pans while a tool is active.
  **Snap 25 cm** rounds the points you place. Press `R` to turn a pending
  rectangle 90°, or `Shift+R` for 5°. A red outline explains a conflict.
- Choose **Row** to repeat a tool or a copy. Drag or click the first
  and last centres. Adjust the count (2–32). **Fit ends** spaces them
  evenly. Use the spacing controls for a fixed distance between centres
  in the chosen direction, in 25 cm steps or 5 cm with Shift.
  **Place row** or Enter commits every item together.
- For a path, fence or hedge, choose **Connected** and click each corner.
  The ends join nearby sections of the same kind. Click near the first
  point to close a loop. **Finish** or Enter keeps the fixed sections.
  Long sections split at 50 m or less. **Back** or Backspace takes back
  a point. Escape cancels the draft. Rows and runs preview conflicts
  in red, undo as one change and remain individually editable.
- A new row or run stays selected. For any mix of items choose
  **Select** in Plan, then click them or drag a box around their
  centres. Shift-click or Shift-drag adds to the selection, even from
  outside Select mode. Drag a selected item to move them together.
  **Copy** picks up the whole set, including crops and mulch.
  **Snap 25 cm** snaps the centre and preserves the spacing.
  **Make row** or **Make column** lines up the centres and spaces
  them evenly between the extremes on that axis. If any part would
  collide, the whole edit is refused. Escape cancels a move. **Done**
  or another Escape returns to individual editing. Each move, copy,
  turn, alignment or removal takes one undo. The same tools work on
  shared features in **Edit site**. Surveyed beds stay put.
- Try **Build → Groups** in Plan for a cottage entrance, a reading
  nook, sheltered patio, kitchen beds, small orchard or potting shed with a tap.
  A site edit offers just the groups made of permanent features.
- To reuse a group in a different garden, choose **Save group** and
  give it a name. On another plot, choose **Select** then **Saved groups**
  (or **Groups** with a selection). Click a card to pick up a copy.
  Rotate, preview and place it just like a selection. The destination
  checks every item and keeps its own water service. Groups made entirely
  of site features can also be placed in **Edit site**.
- A `.group` file carries relative positions, names, planting and dimensions.
  The library uses `~/Gardens/Groups` by default. With `--projects DIR`
  it uses `DIR/Groups`. Starting directly with `--site` uses the project's own
  `Groups` folder next to `site`. Copy a file between these folders to
  share a design without sending the survey, photograph or location.
- Select a proposal and click any underlined measurement to type the
  exact value, with a decimal point or comma. **Tab** advances through
  the fields, **Enter** applies a value and **Escape** discards it.
  **Position** sets the centre in metres east and south of the plot
  origin. Angles run clockwise from the plot's positive X axis.
  **Name** labels a proposal. **Copy** or **Duplicate**
  picks up its design, including a bed's crop and mulch. Click where the
  copy should go. Drag an existing proposal to move it. In Plan, pull
  a corner to resize a rectangle, an end to reshape a path or fence,
  or the edge of a crown to change its spread. The round arrow turns
  an object, in 15° steps when snapping is on. Escape or an
  invalid drop leaves the original in place.
  The original beds stay fixed. Backspace removes a selected proposal.
  `Q` undoes a change, `Y` redoes it. Layout edits save automatically to
  the open layout. A plan records the survey origin and keeps the
  original positions when reopened. Layouts with mulch use
  version 3. A custom water butt tap height uses version 4. Older plans
  still load. Local plots use version 5, which includes the property ID.
  Version 6 adds roof rise. Version 7 adds hose posts and the shared
  hose length in metres (zero inherits the site value). A building's
  eaves are measured from a level base at the highest corner of its
  footprint. Set **Roof rise** to zero for a flat roof. Proposed roofs
  are eligible for rain trials alongside the fixed ones.
  The original tap sits at 21% of the barrel height.
- Press `7` to cycle through Gardener (the default), Hiker, Cecilia and
  Marcel, or start with `--avatar cecilia` or `--avatar marcel`. This
  leaves the game character selection alone.

## A Christmas toast in the lounge

Hagelstena opens at 16:00 on Christmas Eve. Snow falls outside and a
music-box waltz fades as you walk away from the house. The snow covers
the lawn in winter on foot, without changing the survey or the plan.

Start as Cecilia and tap the glittering bottle on the high shelf.
Choose **Fråga Marcel**, or **Sabrera!** if playing as Marcel.
Escape skips the scene. Tap the bottle again for **En gång till!**
The Christmas controls and subtitles are in Swedish. Marcel occasionally
comments in Dutch.

Tap the date and clock to change seasons without leaving the scene.
Pick **Vår**, **Sommar**, **Höst** or **Vinter**, drag **Datum** through
the year, or step one day with the arrows. The lower slider changes the
time independently. Tap **Klar** or outside the panel to close it.
In Kalna, tap the site name or choose **Date and time** on the walker.

Tap the walker or compass for **Gå ut**, **Sol och tid** and the planner.
Under **Tid**, pick **Soltimmar** to tap a spot and measure direct sun.
Drag the date and time sliders, then **Tillbaka** to resume on foot or
**Plan** for the full editor.
Tap the parked estate, bike or horse and choose **Kör** or **Rid**. The
walker finds a clear side before mounting. **Gå fram** just walks there.
Steer with the left thumb and look with the right. Brake with **Bromsa**
before **Kliv av** (F). Use WASD to drive. Space brakes the car. On the
bike, Shift brakes the rear wheel, R leans back and Space fires the jets.
The estate and Trail 90 share a physics world on the survey, so a parked
machine can move when the other hits it. The horse follows the
ground directly. On all three, the chase camera holds a sideways look at
rest and settles behind you as you pick up speed.

The private project opts in with `site/jul.txt`: two numbers in metres
giving the lounge origin in the ground floor's local X,Z frame. The
furniture positions assume that particular room. Other projects need no
changes. For a recording, `--toast` starts directly in the 16-second scene.
An optional `site/rides.txt` gives three parking places, car, bike and
horse in order. Each row is local X and Z in metres and heading in degrees
clockwise from −Z. `site/jul.mesh` adds winter scenery over the snow.
Use the survey's walls for collision. Keep these files, the survey and
the site's web inventory outside the repository.

## Try two designs in the same place

Open **Layouts** or press Shift + L. **My garden** is the original
`design.garden`. Choose **Save a copy** to keep everything you have
planted, or **New empty** to start with just the measured site. Type a
name and press Enter. Each new layout lives in its own file under
`Layouts/`. An example in `Examples/` always opens as a new copy.
The thumbnails share one extent with grid north at the top.

Use **A / B** or Shift + J to swap the two most recent layouts. The
camera, date, time and pinned light or route reading stay in place.
In **Inspect sun**, the **Change** column compares each month with the
previous layout. A negative value means less direct sun in the open
layout. The bottom line compares the selected date. Each layout uses
its own raised soil level at the same map point.
Undo and redo belong to each layout for this visit. A normal launch
reopens both sides of the comparison using `last-layout.txt`. Removing
the other named file switches the light reference to the surveyed plot.
A screenshot, movie or audit defaults to the original. To choose a file,
pass `--plan "$PROJECT/Layouts/Herbs.garden"`.

## Print the current design

Select **Layouts** and **Export PDFs** to make A3 and A4 copies in
`Plans/Layouts/`. The two files share a name and a
study date. Repeating an export adds a sequence number. Existing files
stay in place. Print at actual size. At 1:200 on A3 and 1:300 on A4 the
10 m scale bar should measure 50 mm and 33.33 mm respectively. A
wide garden turns a quarter turn when that gives it a larger scale.
Check the scale and grid north arrow at the top right of the page.

The site plan projects the yard meshes, the surveyed path and the
pipe runs onto a metre grid. The next sheets show direct sun, walking
routes and hose reach. The schedule lists dimensions, coordinates,
soil light at beds, exposure above taller objects and walking distances
from the gate. The B numbers identify unplanted existing beds.
Longer lists continue onto additional pages. With more than seven
proposals, use the numbers on the site plan as a key. The study
sheets show outlines so you can read the shading underneath.

Pin a point with **Inspect sun** before printing to choose the reference
for sunlight and water access. With a pinned ground profile, the white
marker is the reference if it lies in the parcel. The first original bed
is the fallback. The pinned ruler adds a sheet with the section, the
contour map and coordinates for A, B and the marker. Without a pinned
ruler the profile sheet is omitted.
The print preserves the selected date and leaf setting. It includes
buildings and the complete active layout even when temporarily hidden.
The hose circles show straight-line limits. Walking distances include
detours and changes in elevation. The **Hose** column gives the shortest
route from a usable tap, in green if it fits. The smaller number below
is the direct distance from the nearest tap to the item centre.
The measured garden's supply line is approximate.

The same export also runs without a window.

```sh
./build/moppe-garden --site "$PROJECT/site" \
  --plan "$PROJECT/Layouts/Herbs.garden" --date 2026-06-21 \
  --pdf "$PROJECT/Plans/Layouts"
```

## Controls

| Key | View or action |
| --- | --- |
| `6`, `3` | Follow the gardener or look out at eye level |
| Shift + L, Shift + J | Open layouts, swap current and previous |
| `J` | Switch between the garden and plan |
| `1`, `2`, `4` | North-up plan, free orbit, city district |
| Shift + left drag up or down | Lift or lower the focus in free orbit |
| `5` | Inspect the registered 2023 Polycam scan |
| `H`, `E` | Show daily sun hours, export the light grid to CSV |
| Shift + H | Compare daily sun with the previous layout or the surveyed garden |
| `Z`, `U` | Compare walking routes or open the water panel |
| `Space` | Play or pause the daylight clock |
| Left, right | Step 15 minutes, or an hour with Shift |
| Up, down | Step a day, or 30 days with Shift |
| `T`, `L` | Hide trees for visibility, or change the simulated leaf cover |
| `P`, `G`, `N` | Cycle photo layers, toggle the grid and names |
| `B`, `M`, `C` | Add a raised bed, measure, cut away roofs |
| `I`, Tab, F5 | Help, hide HUD, save a PNG under `review/` |

## Check the slope under a path or bed

Press `M`, then click A and B. You can also right-click the ground and
choose **Measure from here**. The ruler follows the bare ground. **Across**
is the horizontal distance. **3D** follows the bumps in the surface.
Grade is rise divided by horizontal distance, expressed as a percentage.
The graph fits the height range to the panel, so use the grade number
to judge steepness. Separate rounding can affect the last displayed digit.

Drag along the graph to move the white marker. Click **Walk here** to
visit the marked point with the gardener. **Reverse** keeps the marker
in place while swapping A and B. `J` takes the section between Plan and
Garden. Switch **25 cm lines** off to see the trees again. Gold contours
are half a metre apart, with a pale line halfway between them.

Click **CSV** or press `E` with a pinned section to save the samples to
`exports/`. Each row includes horizontal distance from A, elevation and
grid coordinates in metres. For a drawn plot, CSV, PDF and the inspection
panel use east = X and north = −Z from the drawing origin. Changing the
bearing changes the sun direction and keeps those grid coordinates fixed.
Surveys report their own projected grid and vertical datum, for example
LKS-92 TM and LAS-2000.5 in the original study. The ruler samples where
the line crosses the survey mesh, including each cell's diagonal. The
extra decimal places keep adjacent points distinct for plotting.
They do not indicate survey accuracy. Escape clears the measurement.
For a reproducible printed section add `--section 0 -30 0 30` to the PDF
command. These are local east and south coordinates of A and B in metres.
The marker starts halfway along the section.

## Sow a lawn or flower strip

A new plot already has short grass. Up close, the game's lawn meshes add
clover and scattered flowers. These are scenery and do not enter the sun
study or the planting list. Paving a path or laying out a bed clears its
footprint. Hiding the layout shows the original grass again.

Right-click open ground and choose **Sow clover** for a low patch or
**Wildflowers** for a taller strip. The gardener walks to the edge and
sows it. In Plan, drag a patch to try another location. Change its length,
width, height or angle in the inspector. On foot you can walk through it
and right-click to edit. Cover can share ground with a proposed tree or
shrub. Leave paths and beds clear. Use `J` to check the layout.

The shapes illustrate established cover. Flowers appear in the leafy
May to September preview. They are a design aid and do not simulate
establishment, weather or the actual species on the plot. The
[Latvian Fund for Nature](https://ldf.lv/project-tab/ulc-pilsetas-plavas/)
describes the gradual development of urban meadows in Rīga. The
[University of Minnesota bee lawn guide](https://extension.umn.edu/landscape-design/planting-and-maintaining-bee-lawn)
gives examples of low flowering cover in a lawn.

## Compare daily walks

Press `Z` or choose **Routes**. In Plan, click a destination. Compare
the gate and installed taps as starting places. On the measured site,
the container and kitchen are also available.
Choose **My position** to start where the gardener stands, or right-click
the ground and choose **Start here**. A bed uses the nearest reachable
working edge. Escape releases the destination. Press `J` to see the same
route with the gardener.

Try a hedge across a frequent walk. Pin a destination beyond it, then use
**Hide plan** and **Show plan** to compare the distance before and after.
Set the number of return trips with the minus and plus buttons. This is
one way to apply [permaculture zoning](https://www.permaculture.org.uk/design-methods/zoning)
by looking at how often you visit a place.

The colours show one-way walking distance on a 25 cm grid. The search
accounts for the surveyed terrain, trunks, walls, fences and solid
proposals. Grey areas have no route from that start. Paths, clover and
meadow remain walkable. Uphill counts positive changes in ground height
on the outward trip. Distances are estimates. The gardener can smooth
corners, and the hose can take a different line.

## Try catching rain

Place a **Water butt** or select one in the normal terrain view. **Focus**
moves close to the barrel. Try a rain depth, a collection loss and either
the whole or half of the modelled container roof. The blue outline marks
that area. Dashes indicate a hypothetical connection. The blue ring on
the barrel shows the waterline and the gold ring marks the tap.

The example assumes a 6.058 × 2.438 m roof and an empty cylindrical barrel
with 5% headroom. It starts at 10 mm of rain with a 20% loss. Those are
scenario controls, independent of the date and the mains supply. Every
millimetre on a square metre gives one litre before losses, following the
[CMHC rainwater handbook](https://publications.gc.ca/collections/collection_2013/schl-cmhc/NH15-471-2012-eng.pdf#page=13).
Each barrel is a separate alternative. Adding a barrel does not multiply
the supply. Changing dimensions and tap height edits the actual proposal.

**All beds** divides the volume above the tap by the combined soil area
of the raised beds. Use the arrows to consider just one bed. In Plan, a
line connects it to the barrel. Blue means the water surface starts
above that soil, amber means level or lower. The maximum litres are
bounded by whichever is higher, the tap or the destination soil level.
The model assumes an open, primed line with no friction or pressure
requirement. A small elevation difference can give very little flow.
[New Mexico State University](https://pubs.nmsu.edu/research/agmech_eng/RR773/index.html)
explains pressure and friction in low-pressure irrigation.

Check the roof, outlet, terrain and possible pipe route on site. The
diagram ignores obstacles and is independent of the garden hose.
The rain settings are temporary. The planting schedule includes estimated
barrel capacity and tap height.

## Water the garden

In **Plan**, add a **Hose post** under **Build** to try one location.
Use **Edit site** to install an existing post across all layouts.
The short tick faces the operator. Leave working space in front.
A local garden can have up to four posts in total. Each assumes a live
supply. Water comes from the post, independently of any water butts.

On foot, click the hose rack, a tap or the loose hose to see its actions.
Press `U` to open the water panel in Plan.
Dashed circles show straight-line reach.
The same taps are available in **Routes** and on the water sheet in
both PDF sizes. Choose an action to walk to a fitting, click it directly,
or press `F` for the object under the pointer or the nearest fitting.
Use `J` to see the same fittings in the garden and on the map.

Choose **Reach** in Water or **Check hose reach** in Routes to see
where you could carry the end of the hose. Teal cells are within reach,
orange requires a longer hose and grey has no walking route from a
usable tap. Plus and minus signs on beds refer to their nearest working
edge. Click a spot to see the route from the best tap, its length and
the spare hose. A sink cannot supply a hose.

This estimate follows the walking grid, starting on the working side of
each tap. It allows about a metre for the spout and the nozzle in hand.
It does not account for snagging, water pressure or the extra distance
of the spray. Try the hose in the garden to check a particular throw.
On a local plot, **Fit** tries the shortest whole-metre hose that serves
every bed. You can undo it like a move. Once a path is blocked, try
another post or move the obstacle. Launch directly with
`--mode plan --layer hose`.

On a local plot, **Take hose** at tap A, **Connect** at any tap and
**Open tap**. Hold the primary mouse button or `V` and aim at a bed.
Close the tap and unclip before taking the hose elsewhere. Press `X`
to lay it down or **Hang hose** to put it away. While it hangs, try
lengths from 5 to 50 m with **−** and **+**. This saves the choice in
the current layout. **Default** returns to the shared site length.
In **Edit site**, these controls set the shared length. A new garden
starts at 25 m. The example uses 15 m.

On the original measured site the 25 m hose, street main and outdoor
kitchen are part of the survey. The main and pipe route are estimates.

1. Lift the street cover, turn on the main and lower the cover.
2. Open the container and take the coiled hose from the wall.
3. Connect at the hammock beds or back workbench, then open that tap.
   Click to walk. Hold the primary mouse button or `V` and move the
   pointer to spray. Drag with the right button to turn the camera.
4. Close the tap and unclip the hose to change connections. Use `X`
   to put it down. Pick it up again from the Water panel.
5. At the outdoor kitchen, fill the tub directly from the copper tap.
   With your hands free you can wash the plate and drain the tub.
   Return the hose to the container and shut the main when finished.

The water panel totals drops reaching the ground and the subset landing
on bed soil. Point at a bed in plan view to see its litres and the
equivalent depth spread over the bed footprint. One litre per square metre
is one millimetre. Water darkens the bed surface in proportion to this
reading. These are simulated amounts for the current visit.
They follow the play clock, even when the sun animation is paused.
They do not estimate moisture retention, rainfall or the real flow rate.
Only the design is saved. The next visit begins with closed taps.

## Reading the sun study

The daily total counts unobstructed rays at the middle of each 15-minute
interval. The grid spacing is 0.5 m. Both the cursor and the export use a
point 15 cm above the terrain or raised soil. Selecting a taller object in
the editor gives a separate reading above its top, excluding its own
geometry. The coloured overlay shares the walking camera and the plan.

Click **Change** on the sun legend or use Shift+H. Blue means the current
layout loses sun, amber means it gains sun and pale ground stays the same.
The scale saturates at four hours either way. The area figures count cells
losing or gaining at least one hour, plus all cells receiving at least six
hours in the active design. The grid covers the whole parcel, including
hard surfaces. Each cell represents 0.25 square metres.

The reference is the previous layout, or the surveyed site when no other
layout has been opened. Use Shift+J to reverse the comparison. The date,
leaf cover and neighbouring buildings stay the same. A raised bed in
one layout changes the sensor height at that map point. The CSV keeps
both readings, both soil levels and the signed change. Interactive exports
get numbered filenames when the file already exists.

Right-click and choose **Inspect sun**, or click **Year** on a pinned
reading, to study the soil through the year. Each row samples the 21st
with that month's usual foliage. Click a month name to keep the current
hour or drag along a row to see the shadows move in the scene. The upper
strip follows the exact date and leaf setting. The figures beside each
row show hours and minutes of direct sun. A raised bed also shows the
range at nine points on its soil. The markers use local civil time.

**Buildings** hides the neighbouring buildings in both the light model
and the scene. The loss is the difference between two full calculations,
so a building behind an already shading tree does not count twice.
**My plan** toggles the proposed plantings. Press `J` to carry the
reading between ground and plan views. Click elsewhere on the plan
to move the reading. Closing the study restores the buildings. An export
with buildings hidden has a separate `-no-buildings.csv` filename.

The sky uses the [NOAA solar approximation](https://gml.noaa.gov/grad/solcalc/solareqns.PDF),
the site's latitude and longitude, grid bearing and local clock. The
default temperate model puts deciduous trees in leaf from May through
October in the north and November through April in the south. Conifers
keep their crowns. Press `L` or use **In leaf** to test a different
assumption on the selected day. Monthly readings always use the seasonal
default. The model assumes a temperate growing cycle even in the tropics.

The `stockholm` clock follows the modern [Swedish summer time rule](https://www.riksdagen.se/sv/dokument-och-lagar/dokument/svensk-forfattningssamling/forordning-2001127-om-sommartid_sfs-2001-127/).
The dial visits each hour once on a clock-change day, using the earlier
offset in the repeated hour. Use a fixed offset for other rules.

The measured Rīga site uses
[Latvian civil time](https://www.em.gov.lv/en/article/night-sunday-clocks-must-be-turned-back-one-hour)
and LKS-92 TM (EPSG:3059). East is +X, south is +Z, heights are relative
to a LAS-2000.5 datum. The solar study uses triangulated roofs and walls,
surveyed chimney stacks, light standards, ground, yard structures, trunks
and approximate crown envelopes. The study considers 2,758 city buildings
out to 1.75 km. The map keeps far geometry out of the street view when it
is below the local skyline. The low winter sun is sensitive to roof
height and the survey date.

These are clear-sky estimates of direct light. Clouds, reflected light,
foliage translucency and individual crop leaves are outside this model.
Planting distances and shadows use the planned mature dimensions. Seasonal
colours, blossom on the plums and proposed fruit trees, fallen leaves on the
ground and crop stages are visual cues. They do not predict local bud break,
frost, growth, watering needs or yield. Windows, weathering, cables, low stone
surrounds beyond the northern fence and furnishings are visual reconstructions.
Shrub patches are estimates. In particular the fitted container length assumes a
standard 20-foot unit. The historic scan predates the playhouse and the
toilet's current position.

## Reproduce a check or film

After building `moppe-garden`, run `tools/garden-smoke` from the checkout.
It uses a temporary directory, copies both example properties and builds
two synthetic survey formats. It checks conversion, revision changes,
sunlight grids, A3 and A4 printing and rejection of a layout from
another property. Add `--render` to
exercise the real editor, including edits to the site, reusable groups,
undo, redo and image alignment. The renderer needs a working GPU backend
or software Vulkan. Use `--output /tmp/my-garden-check` to keep the files
and screenshots in a new directory. With ffmpeg on PATH or named by
`MOPPE_FFMPEG`, `--video` includes the renderer checks and records a
short take through the library, the plan and the site editor. No personal
site data is needed.

For a specific property, set `PROJECT` to its folder and try these commands.

```sh
./build/moppe-garden --site "$PROJECT/site" --audit \
  --date 2026-12-21 --time 12.35 --probe 5 23
./build/moppe-garden --site "$PROJECT/site" --mode plan --layer sun \
  --date 2026-06-21 --centre 7 9 --range 122 --screenshot /tmp/june.png
./build/moppe-garden --site "$PROJECT/site" --mode orbit --range 90 \
  --pitch -54 --heading -26 --turn 48 --time 8 --end-time 18 \
  --frames 240 --fps 24 --video /tmp/garden.mp4 --audio /tmp/garden.wav
```

Add `--cinematic` for full-resolution landscape captures with ray-traced
bounce light on hardware that supports mesh queries. Ordinary play uses
screen-space bounce. The sun study still uses the surveyed geometry.

An audit compares the chosen layout with buildings excluded and with
leaves off. It writes the grid to `exports/`. Video and stereo sound use
the same frame clock. A scripted walk can use `MOPPE_CONTROL_FILE` as in the
game. Use a disposable `--plan` when recording edits. To include project
creation, start with `--projects DIR` instead of `--site`. One recording
continues across the library, site edits and layout changes. Use a fresh
directory for each take that creates a project.

For a portrait rendering of the entire plot, use `--mode plan --no-hud`
and the same `--centre` and `--range` for every view. Compare the model
with `--hide-trees` or `--layer drone`. On macOS, automated captures
use a hidden Metal view so the desktop height cannot crop them. Sizes
are in window points. On a 2× display, `--size 1080x1920` produces
2160 × 3840 pixels. Plan uses a narrow perspective lens. Use the scaled
PDF sheets for measurements.

## Recompile the original private study

For any other property use the [terrain importer](garden-surveys.md).

The importer expects the Kalna study's local `survey.json`, GeoMop
workspace, original survey folder, LoD2 archive, LAS tiles, georeferenced
images, scanned mesh and site annotations. Paths in the configuration are
relative to that JSON file unless absolute. The configuration supplies the
origin, lot entrance, paths, trees, elevations, registered scan and optional
detailed elevations for nearby buildings. The scratch directory caches city
triangles and LiDAR grids. Use a fresh cache when changing the survey
origin or source edition. Run the importer into a new directory and check
the result before switching the application to it.

With `building_photos`, the importer reads GEO Rīga textured COLLADA ZIPs.
These paths are relative to the scratch directory. The importer clips
the scans to nearby buildings and reprojects the closest facing survey
surfaces onto the clean roof and wall planes. Their coordinates stay fixed.
It rejects most photographed foliage and lifts heavily shaded walls before
applying the live sunlight. The street layer has four input tiles. The
optional `facades`, `lamps`, `wires`, `markings`, `memorials`, `brush` and
`trees_outside` annotations stay in the local project. The geometry,
textures and source photos stay out of version control.

### Close views of the plot

The optional `places` list selects fittings reconstructed from the field
photographs. Omit it to keep the original yard. The fixed site and
the game share an engine. The survey can replace one assembly without
changing the game or overwriting a saved planting scheme.

- `terrace` adds the half-barrel grill, the potting table, the hollow log
  and the timber rack inside the green tunnel. Walk through its west
  entrance. The two editable beds retain their saved planting positions.
- `playhouse` replaces the little red cabin, decking, slide and sand.
  Look under the deck for the buttoned sofa and the yellow seat.
  In a newly compiled survey, walk over in **Garden** or **Eye level**
  and click the yellow digger or press **F** beside the saddle. Drag from
  one patch of sand to another and release to pour. For shorter moves,
  click once to scoop, then click where you want the pile.
  The large arrow buttons turn and lift the arm. You can also use
  **A / D** to turn, **W / S** or the wheel to lift and lower,
  **Space** to scoop and **R** to pour. Press **F** or **Esc** to get off.
  The sand keeps its shape until you close the study. Digging leaves
  saved garden layouts unchanged.
- `slabs` fits four stacks of cast concrete around the western ladder.
  Their edges and the tank come from the registered phone scan. A newer
  view shows the two separate red seats and a planting box. The desk
  stands in front of the tank. The fitted furniture retains the live
  workbench tap, hose and regulator. In the 2023 scan view the original
  boards, extra blocks and older furnishings are still visible.
- `kitchen` replaces the west wall workbench with timber runners, masonry
  piers and a tiled counter. The existing tap remains usable.

Press **2** for Orbit and use the right mouse button to pan over to
the house. Scroll to move closer. Hold Shift while dragging up with
the left button to look into the cabin, or drag down towards the sand.
For repeatable views use `--mode orbit --focus-height 2.1` to aim
2.1 metres above the ground at the target.

The importer bakes a small material atlas and separate surfaces for
fixed objects, removable roofs, translucent netting and summer herbs.
The opaque fittings cast shade in the sunlight study. The netting lets
sunlight through without modelling transmission loss. The seasonal
accents appear in the 3D views from May through September. They do
not count as permanent shade or saved plantings. The scale of loose
objects and the spacing of plants are estimates from photographs.

The optional `foot_traffic` list describes worn ground using ellipses
in the form [east, south, first radius, second radius, angle, intensity].
The angle runs from east towards south in degrees. Intensity ranges
from zero (excluded) to one. The marks thin the grass as well as tint
the soil. Existing paths take precedence where they are more worn.

### Elevation and vegetation

For a bank hidden under trees, add a local cross section to `sections`.
Each entry has a `line` of [east, south] stations in local metres. At
every station supply a row of absolute LAS heights in `levels`, sampled
at the same increasing `offsets`. Positive offsets lie to the right as
you follow the line. The two distances in `fade` blend the ends and the
sides into the measured surface. Keep the whole strip inside the fine
grid. Walking, the contour view and sunlight all use the revised ground.
Heights between observations, especially the crest at the cemetery,
are estimates. The older phone walk helps position the breaks in grade.

The optional `edging` rows follow that surface. Each row gives two
`ends`, brick `unit` length, `depth`, `rise` and sRGB `colours`. A `lip`
distance samples the high side behind a step. The low edges cast shade.
The `clumps` list adds visual ground cover from an elliptical patch
[east, south, east radius, south radius, height, count, autumn flowers].

For surrounding trees, `woodland.points` names a NumPy file relative to
the survey directory. The first columns are local east, local north,
absolute altitude and LAS class. Set `woodland.windows` to rectangles
[west, north, east, south] in local east/south coordinates. In each
rectangle, groups of vegetation returns fill gaps above and below the
main crowns, excluding the parcel and building footprints. A group is
an estimate of foliage extent. It may represent several trees. Use
`brush` for additional stems inferred from the ground and drone views.

`roof-check.csv` compares each nearby building's maximum model height with
the 99.5th percentile of roof grid heights inside its footprint. Missing
returns under trees and small rooftop projections can give different
extremes even where the roof surfaces agree. It is an import check.

```sh
python3 -m venv "$PROJECT/work/venv"
"$PROJECT/work/venv/bin/python" -m pip install -r garden/survey/requirements.txt
"$PROJECT/work/venv/bin/python" -m unittest discover -s garden/survey
"$PROJECT/work/venv/bin/python" garden/survey/import_scene.py \
  "$PROJECT/survey.json" --output "$PROJECT/site-next"
./build/moppe-garden --site "$PROJECT/site-next" --audit
```

## Geography and attribution

The study aligns, crops, classifies, resamples and triangulates public
survey data and local observations. Source data accessed 18 December 2026.

- Rīgas valstspilsētas pašvaldība, GEO Rīga,
  [municipal LiDAR and aerial imagery](https://georiga.eu/atvertie-dati/lidar-punktu-makonis/)
  and [LoD2 buildings](https://georiga.eu/en/atvertie-dati/lod2/).
- Latvijas Ģeotelpiskās informācijas aģentūra,
  [digital terrain model and regional laser data](https://www.lgia.gov.lv/lv/digitalais-reljefa-modelis).
- Valsts zemes dienests,
  [open cadastral spatial data](https://data.gov.lv/dati/dataset/kadastra-informacijas-sistemas-atverti-telpiskie-dati).
- © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright)
  for roads, land use, paths and labels, ODbL 1.0.

Keep the source credits with local exports. See also the
[site study credits](riga.md#reference-credits).
