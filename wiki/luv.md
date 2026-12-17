# How Luv gets fog onto four GPUs

These ridges are painted with exactly the same blue. Slide **Fog scale**
to zero to see them merge. Bring it back up. Why does the ridge
1,200 metres away turn peach first?

```demo
{
  "name": "luv", "title": "Two blue silhouettes, 200 and 1,200 metres away, fading into peach fog",
  "controls": {
    "x": {"label": "Fog scale", "min": 0, "max": 0.006, "step": 0.0001, "value": 0.0008, "unit": " /m"}
  }
}
```

## Read a shader from the inside out

Here’s the whole [distance fog function](../moppe/renderer/shaders/core/shared.lisp#L126-L127)
that the [experiment](../moppe/site/wiki/demos/luv.lisp) shares with
[terrain](../moppe/renderer/shaders/world/terrain.lisp#L3157). The two
cutouts and their distances are made up.

```lisp
(define-shader-function distance-fog (distance scale)
  (clamp (- 1.0 (exp (* -1.0 (expt (* distance scale) 1.5)))) 0.0 1.0))
```

In Lisp the operation comes first. `(* distance scale)` multiplies the
two inputs. `expt` raises that product to 1.5. Negate it and take `exp`
to get the fraction of the ridge colour that survives. Subtract from one
to get the fraction of air colour to mix in. `clamp` keeps it between
zero and one. At 0.001 per metre the near ridge gets about **9%** air,
the far one **73%**.

## What happens when you move the slider?

The [page](../moppe/site/pages/demo.js) puts the scale in the first
slot of four numbers and asks [C++ running in WebAssembly](../moppe/site/wiki/wiki.cc)
to draw three vertices. The four numbers form a **uniform**: every
fragment in that draw sees the same scale. Its [UV](coordinates.md)
determines which ridge it sees. The slider never recompiles the program.

The compilation happened when the site was built. [Luv](https://github.com/mbrock/luv)
lets us use Common Lisp to construct shader programs. Its
[shader compiler](https://github.com/mbrock/luv/tree/main/hal/shaderc)
checks the expressions, including [quantities](quantities.md), and
writes code for the target. In the browser build the call above becomes
this expression inside the fragment shader:

```wgsl
clamp((1.0f - exp((-1.0f * pow((metres * settings.knobs.x), 1.5f)))), 0.0f, 1.0f)
```

## Who makes the draw call?

The compiler also writes **reflection**, a description of the inputs,
outputs and resource slots. Think of a uniform location you might have
looked up by name in OpenGL. Here the C++ side already knows the layout.
[NHAL](../docs/nhal.md), Moppe’s hardware layer, uses it to build a
pipeline: the vertex and fragment programs together with the rules for
writing the target image. Each backend hands the appropriate shader form
to the platform’s tools or driver.

| Where Moppe runs | NHAL backend | Luv emits |
|---|---|---|
| Apple devices | Metal 4 | Metal Shading Language (MSL) |
| Xbox | Direct3D 12 | HLSL |
| Linux and Windows desktop | Vulkan | SPIR-V binary |
| This page | WebGPU | WGSL |

The [wiki build](../moppe/site/wiki/CMakeLists.txt) requests only WGSL.
The game uses many pipelines, often reading the result of an earlier
draw. Follow those images through [one frame](frame.md).
