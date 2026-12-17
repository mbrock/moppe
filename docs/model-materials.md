# Materials in motion

Watch the hiker turn in `materials`. The cheek and ear should pick up
different amounts of light under the cap. The weave should follow the
sleeve as the hand catches the strap. The leather should lift a narrow
shadow from the shirt, then settle back against it. Finish on the canvas
and the rolled blanket. `tailoring` puts a whole shirt button on screen
for checking seams and shadow motion.

## Make a matched pair

Use the native game and a cached world. The following takes share the
same clock, simulation, model, weather and camera path. The switch
controls the small-scale material layer. The base paint, geometry,
contact shading and animation remain in both.

```sh
mkdir -p build/materials
for detail in 0 1; do
  MOPPE_SURFACE_DETAIL=$detail MOPPE_DAY=0 MOPPE_WEATHER=clear \
    tools/record build/materials/$detail.mp4 tailoring --clock 15.4 \
      --size 1440x810 --fps 30 --sound full -- --seed 123 --world-size 80 \
      --terrain-resolution 4096 --graphics-quality high --render-scale .96
done
tools/reel-compare build/materials/pair.mp4 build/materials/{0,1}.mp4 --square
tools/reel-feedback --clips build/materials/{1,pair}.mp4
```

For the orbit use `materials --clock 9.12`. For a single angle use
`MOPPE_WALK_CAMERA=portrait`, `head-on`, `silhouette` or `pack` with
`MOPPE_WALK_START_ONLY=1` and the `gait-road` scene. Compare a clear
take with `MOPPE_WEATHER=rain` after `--start 26`. For a moving sun,
run the same take with `MOPPE_DAY=48`. See the [camera and brightness
checks](reels.md#checking-for-camera-shake) and [body studies](animation.md).

For a phone, pass `--size 864x1536`. Narrow layouts open the vertical
angle on these close lenses to preserve room for a turn or a shift of
weight. The eye, focus distance and timing stay on the original path.

For finger contact, lock the lens on the strap. The hand should meet the
webbing, curl round it and release. Step through the moment the thumb
presses the leather, about 3.3 seconds into this extract.

```sh
MOPPE_WALK_CAMERA=strap tools/record build/materials/grip.mp4 tailoring \
  --start 3 --seconds 5.8 --sound full -- --seed 123 --world-size 80
```

For a lens and shadow check, keep an 11° lens fixed while pulling from
1.76 m to 12.4 m. Step through 3.3–3.8 s. The light on the shirt and
the shadow of the brim should stay continuous as the shot opens out.

```sh
MOPPE_WALK_CAMERA=pullback tools/record build/materials/back.mp4 tailoring \
  --clock 15.4 --seconds 8 --sound full -- --seed 123 --world-size 80
```

## Give a Blender material a surface

Choose the base colour and finish first. The rigid model exporter reads
Principled BSDF input values including roughness, metallic, coat,
transmission, IOR and sheen. The hiker uses named paints so the game
can change colours at runtime. Both exporters accept the same material
custom property. For example, in the Blender Python console with a
leather strap selected, run

```python
bpy.context.object.active_material["moppe_surface"] = "leather"
```

An omitted tag or `plain` preserves the usual material path. The
[shared tag reader](../tools/figure/surface_detail.py) rejects typos.
The tags select engine surfaces. Arbitrary Blender node networks and
user-supplied image sets are outside this format.

| Tag | Repeat | Good place to inspect |
| --- | ---: | --- |
| `skin` | 216 mm | Freckles, pores and colour across the cheek |
| `hair` | 78 mm | Beard roots and the direction of a lock |
| `linen` | 114 mm | Shirt and Caddy headliner |
| `twill` | 145 mm | Cap and Caddy seat insert |
| `leather` | 126 mm | Buckle keeper, harness and bike saddle |
| `canvas` | 180 mm | Pack and camper fabric |
| `metal` | 220 mm | Bike alloy and trailer steel |
| `wood` | 600 mm | Trailer planks |

Rigid meshes use coordinates projected in the part's rest frame.
The hiker's `film` UV layer measures metres on the garment. Set V along
a lock or a seam. Coordinates may extend past one repeat. See
[hiker_uv.py](../tools/figure/hiker_uv.py). The exporter checks the
corners, splits seams and duplicates skin weights, normals and expression
deltas together. A missing chart on woven cloth, leather or hair is an
export error.

Use `make figure` to export the current `models/hiker.blend`. Only run
`make figure-model` to regenerate the Blender file from its script, as
that overwrites hand edits. For one rigid model, e.g. the bike, use

```sh
nix run .#blender -- -b models/bike.blend \
  --python tools/figure/export_model.py -- bike_model
```

Keep each asset's Arrow files and its matching model header together.
Rebuild to refresh both the compiled ranges and the bundled assets.
For the hiker, `film.arrows` stores the chart, `contact.arrows` stores
visibility by removable piece, and `optics.arrows` stores local skin
thickness and hair distance from skin. Removing the harness removes
its contact shadow. Pulling on a strap lets light reach the shirt.

## How light reaches the surface

[Surface detail](../moppe/render/surface_detail.cc) builds one linear
2048² RGBA8 atlas on the loading worker. A swatch has 480² useful texels
and 16 texels of wrapping gutter per side. The upper half contains
colour multipliers and roughness offsets. Below each tile are two
signed slopes, height and cavity visibility. The same draw can carry
plain and detailed materials. The [fragment shader](../moppe/renderer/shaders/core/scene.lisp)
computes the footprint before wrapping UVs. Very close to the camera,
height drives one bounded parallax step. This changes shading coordinates
without displacing triangles or their silhouette.

The face combines varying diffuse colour and roughness, a curvature
response with a wider red terminator, and a backlight test through thin
skin. The latter uses the exported thickness and checks the sun beyond
the surface. It approximates scattering in one shading pass. Hair uses
a directional reflection along the chart. The wet film darkens fibres
and softens their relief. Beads stay fixed to the chart as they shrink.
The [cloth simulation](animation.md#cloth-studies) owns drying and heat.

At high magnification, the sun inset follows the lens's measured
subject distance. Its grid stays aligned through a dolly. The near
raster shadow uses the deformed outfit, and a separable five-texel
tent filters the contact edge. The nine bilinear lookups follow the
[paired comparison method](https://www.ludicon.com/castano/blog/articles/shadow-mapping-summary-part-1/).
The tree penumbra is filtered separately in world units. Regular distant
views and the ray-query path keep the cheaper articulated proxies.
