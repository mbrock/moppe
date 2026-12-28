# Land

A world's land is what the minutes of generation produce: the surface that
geology, erosion, the rivers' beds, and the trails' earthworks leave behind,
as four fields --
elevation, sediment, and the eroded and deposited material
(`moppe/game/land.hh`). Everything else in a world (normals, standing water,
lakes, drainage, rivers, readings, the forest plan) follows from the land in
seconds. For the historical 5 km, 2048-sample world on an M2 Pro the land takes about 56 s
to make; the rest takes about 7.

On first launch the desktop game looks for the packaged seed 123 with
the requested extent, resolution, water level and profile. Looking up
an embedded file by name leaves unpacking to the loading screen. An
explicit seed or a remembered world takes precedence. Without matching
land or a saved seed, the game chooses a fresh world. Create New World
continues to choose a new seed.

Shared land is baked by the deterministic CPU reference. A local GPU can
evolve its own terrain on a cache miss. See [the determinism
contract](determinism.md). The game looks for these sources in order.

1. land packaged with the game in `worlds/` (`MOPPE_LANDS_DIR` at configure
   time) or built into its executable. Release builds with
   `MOPPE_EMBED_ASSETS` store the land compressed by `tools/pack-assets`
   and unpack each requested file into the cache's `assets/<build>/`.
2. land in its cache folder (`~/Library/Caches/Moppe` on the Mac,
   `~/.cache/moppe` on Linux), downloaded by `tools/fetch-land`, baked by
   `tools/bake-land`, or saved by an earlier launch;
3. local GPU land in a backend-versioned cache, when using that backend;
4. otherwise it generates the land and saves it under its backend's name.

A world derived from land is the same as one generated from scratch, to the
byte: a fresh world finds its trail network in the formed surface just as a
loaded one must, rather than keeping the network trail formation built.

On top of the land, the finished-world cache (`moppe/game/world_cache.*`)
keeps the whole derived world, so a second launch skips even the seven
seconds.

## What a launch works out again

Loading that finished world, the game still plans the villages, fits the
piers, plants the near forest and parks the machines, because all of that
depends on the code more than on the land. The parts that take long and
come to little are kept in a third cache, `work-<world tag>.bin`
(`moppe/work_cache.hh`): the shade traced under each lake pier, where the
boat is moored, and where the snowmobile stands. A file is 0.6 MB for the
10 km world and 2.8 MB for the 80 km one. The twelve worlds last played
keep theirs.

Each entry's key is a hash of what the work reads: the pier's own
triangles, or the graded ground, the spawn, the season and every trunk in
the way. Moving a pier or a village therefore needs no version bump. The
old entry stops matching and the new one is computed once. Only a change
to the rules of a search itself, such as how a berth is scored, needs the
version in its `WorkKey` raised.

    MOPPE_WORK_CACHE=check   compute everything, report entries that differ
    MOPPE_WORK_CACHE=off     compute everything, read and write no file

Every launch prints what it found and what it had to compute. Run `check`
after changing anything that feeds a kept search. `STALE` names an entry
whose key misses an input or whose version should have been raised. The
check also replaces it.

To keep something new, first try to make it fast: work that is merely
serial is better shared out with `parallel_chunks`, which cannot go stale.
`MOPPE_HITCH_MS=20` prints every stage of a launch that takes longer.
Give the cache only small results of long searches, never what is quicker
to compute than to read, and mix every input into the key by value.

The packages do not carry this file. A new player's first launch computes
it in a second or two, and most of a shipped copy would miss after the
next change to the planner.

## The optional route survey

`tools/bake-land --routes 1024 play 123` writes a small
`.arrows.routes` file beside the land. Its output on stdout remains the
land path. The file carries the trail circuit and alignment, places,
junctions and ways selected on the ungraded terrain. This lets a new
player skip the search for paths and the first pass over the forest.
The game still traces the tread, grades the roads, finds the water,
plants the forest and builds settlements on that ground.

The game checks the checksum, world cache version, recipe, a fingerprint
of all four land columns, and the bounds of the geometry. A missing,
damaged or stale survey falls back to the same live planner. Changing
the route planner's results requires a world cache version bump and
a fresh survey. It leaves `LAND_VERSION` alone unless the land changes.
An override that selects the other planner gets a separate finished
world cache and can reuse the same land.

## The file

`land-v6-play-2048-123-446e21d0.arrows` names its `LAND_VERSION`, profile,
resolution, seed, and a hash of the recipe's adjustable settings (extent,
datum, uplift years, transport parameters). It is an Arrow IPC stream of the
four columns over the terrain domain, each in 16-bit binary fixed point:
33.6 MB for 2048 (28 MB as the published `.tar.zst`, where float columns
were 58), 8.4 MB for the page's 1024 (6.1 MB compressed, where
float columns were 16.8 and 13.4).

The land does not need a float's precision. Each column keeps 65,536 steps
of the finest power of two that holds its range (`spatial::Fixed16`):
3.9 mm of height over the default world's 224 m, 2 mm of sediment, 16 mm
of eroded and deposited material, which the ground's shading reads only as
a share of its 98th percentile. A power of two makes every point on the
grid a float and its origin a whole number of steps, so a column on its
grid writes as codes and reads back to the same floats, bit for bit, and
quantizing it again changes nothing. Whatever forms land settles it onto
its grids (`game::quantize_land`) before deriving anything from it or
saving it, so a world formed and one read from the file stay the same to
the byte. On the default world the river census (`river-census`) finds the
same rivers on the quantized land as on the float one, 33.4 km against
33.3 with the same 20 m dry, the greatest river 5,296 m against 5,285.

`spatial::write_bundle` writes a float column in fixed point when asked
(`FloatStorage::fixed_point`) and only where every value lies on its grid,
falling back to floats, so it never loses anything; `load_bundle` reads
either. The field's metadata names the grid (`moppe.quantity.storage`
`fixed16`, `moppe.fixed.exponent`, `moppe.fixed.origin`).

`LAND_VERSION` counts changes to what land a recipe makes. When geology,
erosion, channel or trail formation change their output on purpose,
`tests/game/land_test.cc` fails; bump `LAND_VERSION` and pin the new hash.
Older land is then another world's: the game ignores it and prunes it from
the cache, and finished worlds record the `LAND_VERSION` they were derived
from, so they are rebuilt too.

## The rivers' beds

Erosion leaves each river a valley, and along the valley's floor a string of
hollows and sills a few samples long, which the flood analysis would fill
into a stair of ponds. Before the trails are laid, `map::form_river_channels`
(`moppe/terrain/channel.hh`) gives every visible river its bed. The long
profile is graded along the drainage graph between filling each hollow to
its sill and cutting the sill down to it, then eased along the stream, with
a lake's sill, the sea's shore, and a waterfall's lip left where they are.
Along the smooth alignment a parabolic bed is then cut and filled, as wide
as three quarters of the river's regime width where the valley gives it
room and deep in proportion (a quarter of a metre for a brook, over a metre
for the trunk), with banks cut back at a slope a walker climbs. Valley
walls are not moved, a lake's sill keeps its level, and toward the sea the
bed runs out below sea level.

How a river shapes its banks depends on how it runs. Where its bed falls
less than about one in two hundred over a few of its widths it runs calm,
as a meandering gravel river does; over three in a hundred it runs steep,
down steps between whatever banks its valley gives it, and between the two
it is something of each. A calm river lays bars of what it carries: along
a straight reach seven tenths of a full bar on both banks, standing for
the bars that alternate from one to the other;
in a bend, a full bar on the inside and a cut bank (rise over run 0.8) on
the outside, where the current bears. A bar shoals the bed toward it,
widens the bed a little on its side, and beyond the bed planes the ground
down to a strand rising one in fourteen for one and a half of the bed's
widths (six metres at least), then up like any bank to the ground it has
not worked, lowering nothing by more than four metres. The planing is
smoothed across neighbouring cells, since the nearest section changes
from cell to cell where a bend's sections fan out. The bend is read from
the alignment's curvature: tight under two and a half widths of radius,
straight over eight.

A lake keeps its sill only if it is a lake by its river's measure: a
pond covering less than four squares of the regime width of the river
leaving it is that river's pool, and its sill is cut like any other. So
the trunk, forty metres wide at its mouth, cuts through the small lagoons
behind the beach bar and reaches the sea by an inlet.

The bed is cut on the terrain's lattice too. Where the course steps
diagonally from one sample to the next, the two samples beside the step
stand over it like a dam, and a surface read bilinearly between the
course's samples, the ground's or the water's, pinches shut there: a bed
narrower than a sample is a string of hollows touching at their corners,
and its water a string of pools with dry spots between. So at each such
step the lower of the two is cut to the bed between (unless it stands more
than three metres over it), and the bed runs on from sample to neighbouring
sample. The water painter does the same for its own sheet
(`terrain/watercourse.hh`).

On the default world that cuts 590,000 m3 of ground and lays down 27,000
along 33 km of river, half a metre at the median (the game logs it as
`moppe: river beds:` when it generates land). The share of river length
lying in flooded hollows falls from two thirds to a fifth, which is its
real pools and the backwater above its lakes, and the median fall of
running reaches from five in a hundred to two.

## Sharing it

The fourth argument is the width in kilometres, the same as the game's
`--world-size`. Desktop play starts at 80 km. The tools keep their original
10 km default so existing capture scripts still get the same landscape.

```bash
tools/fetch-land 4096 play 123 80    # the desktop starting world
tools/fetch-land --routes 4096 play 123 80  # its optional route survey
tools/fetch-land                     # 4096 play 123 at 10 km
tools/bake-land 2048 play 7 80       # bake another seed into the cache
tools/publish-land 2048 play 7 80    # bake and upload to the land-vN release
```

`tools/publish-land` uploads `<file>.tar.zst` to the repository's `land-vN`
GitHub release and records the URL, SHA-256 and numeric `km` in
`lands.json`. Commit that file after publishing. The tool refuses to
overwrite an existing release asset because older builds pin its digest.
To publish a survey for an existing land, run
`tools/publish-land --routes 4096 play 123 80`. It verifies the local
land against the published download before adding a checksum-named
archive to that release. The matching entry in `lands.json` gains a
`routes` field. Older releases keep their existing URLs.

Entries without `km` retain the 10 km default. Width is part of the lookup
alongside version, profile, resolution and seed. The recipe hash in the
filename already includes the extent, so the two widths can coexist in one
cache. The Nix packages (`moppe/game/lands.nix`) include every entry for
the current `LAND_VERSION`.

Run `python3 tools/test-land.py` to exercise selection and publication
against temporary local archives.

## Checked

On 2026-10-09: the default land baked on an M2 Pro (macOS, 10 threads) and
on an i7-10700K (NixOS, 16 threads) has the same sha256 (LAND_VERSION 1 and
again at 2); a 513 world launched from scratch and again from its saved land
wrote byte-identical finished-world caches; and the default world launches
from its land in 8.7 s on the M2.
