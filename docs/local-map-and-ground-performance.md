# Minimap and ground patch CPU costs

On an Apple M5 with Metal 4, the default 10 km world (4096 samples,
seed 123) ran at a median frame interval of 16.65 ms before these changes.
The GPU passes took a median 12.73 ms. The figures below measure CPU work
within that frame budget. Presentation and GPU waits can absorb the savings.

| Work | Original median | With culling | Frequency |
| --- | ---: | ---: | --- |
| Emit minimap curves | 1.79 ms | 0.11 ms | Each frame with a minimap |
| Sample a 97 × 97 ground patch | 1.09 ms | 0.37 ms | Each patch rebuild with earthworks |

Temporary timers ran both paths on the same inputs, optimized first.
The reference for ground sampling queried the full set of 22 pads at
every point. The optimized time includes selecting pads and filling
the height array. Neither time includes creating the Box3D height field.
All 884,446 heights across 94 patches agreed exactly. All 600 minimap
curve buffers matched byte for byte. The curve medians omit the first
30 frames and the screenshot frame of each run.

The minimap caches one box per road and river reach when the world map
is painted. A line spanning half a lap or more on an axis can take a
shortcut outside its bounds across the seam, so that axis cannot rule
it out. The ground patch and fine terrain tile use the same pad radius
as point sampling and retain the original order of overlapping grades.

## Repeat the scene

Use a RelWithDebInfo build and a warm world cache. The test window drew
2560 × 1440 pixels at two pixels per point. Run again with
`MOPPE_WALK=turn` for the second camera path.

```sh
MOPPE_WALK=run MOPPE_CLOCK=12 MOPPE_DAY=0 MOPPE_OPENING=none \
MOPPE_NHAL_TIMINGS=1 MOPPE_SCREENSHOT_FRAMES=300 \
  ./build/moppe.app/Contents/MacOS/moppe --seed 123 --windowed --inactive \
  --window-size 1280x720 --screenshot /tmp/moppe-run.png
```

For ongoing CPU profiling, configure with `-DMOPPE_ENABLE_TRACY=ON`
and connect a local Tracy viewer. The zones `hud.emit_map_curves` and
`GroundPatch::build` cover curve emission and the entire patch rebuild
respectively. The normal build omits the comparison paths and timers.
