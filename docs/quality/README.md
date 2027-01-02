# Materials and models

Start with the everyday ride. The bike, the road and its moving verge share
the frame for minutes. A new bolt matters less than a stable wheel, a tyre
that reads as rubber and gravel that stays put. Compare with the
[autumn cover and Chapel frames](../direction/index.html) and keep a clear
subject against a quieter distance.

## Campaign board

| Order | State | Owner / boundary | Test at play distance |
|---|---|---|---|
| 1 | In progress | [Linear mesh data](https://ampcode.com/threads/T-01a2d6d4-0967-73de-8939-f69c29d27c33), upload and mip selection | Flat slope bytes must decode flat. Compare cloth in `materials`, bridge metal and sand. Protect colour tiles. |
| 2 | In progress | [Player bike](https://ampcode.com/threads/T-01a2d6d3-f2c0-74f5-bc9d-6430a70ffe19), bike export and rigid assemblies | `ride`: check saddle, tread, frame, fork, wheel rotation and custom paint. |
| 3 | Investigating | [Road and shoulder](https://ampcode.com/threads/T-01a2d6d8-892b-7318-8749-9da5f6648d8d), world surface shaders | `guidance`: hold ruts at grazing incidence and keep the edge still against grass. |
| 4 | Investigating | [Roadside vegetation](https://ampcode.com/threads/T-01a2d6d8-98fd-704a-86bb-352e2839bd0a), spruce filtering | Same path: check for sparkling needles and a density step into the stand. |
| 5 | In progress | [Route bus](https://ampcode.com/threads/T-01a2d6d3-fe5d-77d3-8d47-b0dddbea7110), bus export and boarding meshes | `bus`: read rubber seals, painted panels, glass and seats at the door. |
| 6 | Open | Farm, wayside and bridge | `arrival`, `pull-over`: break up repeat, keep board grain aligned and roof size stable. |
| 7 | Open | Water and shore | `upstream`: separate moving reflection, submerged stones and shoreline foam at low sun. |
| 8 | Open | Animals and secondary fleet | Check coats in silhouette and choose the next frequently ridden machine from the register. |

Exposure estimates use default play, proximity, screen area, repeated
placement and duration, not telemetry. A = core or persistent close view,
B = recurring or local, C = occasional or low impact. Within a tier, fix
demonstrated errors before risks. The bus can proceed alongside the higher
ranked landscape work because it shares no authoring files. Coordinate with
[art direction](https://ampcode.com/threads/T-01a2d696-3cde-7726-8fad-a57f90c1ccdf)
on atmospheric changes and [FTLC](https://ampcode.com/threads/T-01a2d5c7-c895-720d-baa9-4dffa57c5b83)
on shader math and interfaces.

## Where to find an item

- [Blender models and disk textures](models.md): material paths, detail
  coverage, alternate meshes and what to inspect for each asset.
- [Procedural objects and UI](objects.md): C++ geometry, moving parts,
  surfaces added over exports, instruments and screen graphics.
- [World surfaces and shaders](surfaces.md): generated maps, terrain,
  vegetation, water, lighting, motion, post-processing and filtering.
- [Space tracker](https://ampcode.com/artifacts/materials-and-models-tracker-ae681a05-8ed4-4809-94fc-86fe8184a6ad): pictures, active work and results.

For the exact slot, assembly and material values, run from the repo root:

```sh
uv run --with pyarrow python docs/quality/inventory.py > build/paints.csv
```

The [inventory](inventory.py) joins source names, Arrow palettes, triangle
indices, vertex attributes and generated headers. Use `model` and `slot`
within a revision. Match assemblies and named paints across re-exports:
slot numbers can change. Empty names mean the export carries no stable
label. Triangle counts include alternate meshes, not just one frame.
`export_tag` is a request, not evidence that a draw bound that texture.

## When a change earns its place

1. Record the base revision, [Chapel](../gpu.md) recipe, lens, seed, time,
   weather, resolution, render scale and frame. Compare the same take with
   only the change applied. Use a second, closer view for material diagnosis.
2. Watch a moving edge, a stop and the LOD crossing. Check highlights at
   two angles, shadows, silhouette, seams and reduced scale. A still cannot
   prove a shimmer fix. Preserve controls, rig, customization and frame cost.
3. Re-run the inventory and relevant tests. Update the affected register,
   board status, remaining risks and Space pictures together. Record the
   accepted revision and evidence or the reason to hold. Keep generated
   spreadsheets and recordings out of Git.
