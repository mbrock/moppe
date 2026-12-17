# A frame is a stack of pictures

Drop **Scene width** to 32. The sun may slip between samples, but
the white ring stays sharp. Now darken **Exposure**. Which parts of
the two pictures can that control reach?

```demo
{
  "name": "frame", "title": "A sampled lake scene before and after exposure, filmic mapping and a display-sized sight",
  "compare": {"Scene preview": {"w": 0}, "Display + sight": {"w": 1}},
  "controls": {
    "x": {"label": "Scene width", "min": 32, "max": 720, "step": 8, "value": 240, "unit": " px"},
    "y": {"label": "Sun height", "min": -4, "max": 25, "step": 0.5, "value": 9, "unit": "°"},
    "z": {"label": "Exposure", "min": -4, "max": 4, "step": 0.25, "value": 0, "unit": " EV"}
  }
}
```

## Follow the image that a draw leaves behind

In an OpenGL window you might draw the world and swap buffers. Imagine
instead drawing into a texture, then drawing a triangle over the window
with that texture on it. Now a second shader can change the whole view.
That intermediate picture is the reason to think in **passes**: a group
of draws writes a result that later work can read.

The [experiment](../moppe/site/wiki/demos/frame.lisp) folds this idea
into one shader. It rounds addresses to a coarse grid and evaluates a
[test lake](../moppe/site/wiki/lake.lisp) with the game’s [sky](afterlight.md).
The left preview applies display gamma and clips highlights. The right
starts from the original light values, applies exposure and Moppe’s
[tone curve](tonemapping.md), then draws a sight using the original
[fragment coordinates](coordinates.md). Only the right landscape responds
to exposure. The game actually saves intermediate pictures.

## From the sun to the lake

Follow a tree on the shore through [the game’s draw order](../moppe/game/game_draw.cc).
Some steps depend on the scene and quality settings.

1. **Look from the light.** A shadow map records the closest surface
   along each light ray. When shading the bank, compare its distance
   with that map. If the tree was closer to the sun, the bank is in shade.
2. **Look from the rider.** Terrain, trees and the bike compete for
   space in the depth image. The scene keeps colour and motion too.
   Depth tells nearby surfaces apart for effects such as ambient
   occlusion, the extra darkness where surfaces shelter one another.
3. **Save the view before water.** [Scene copy](../moppe/renderer/shaders/core/post.lisp#L287-L307)
   saves opaque colour and depth. Water can now look up a displaced
   patch of lake bed without reading the image it’s busy changing.
   Light shafts and an underwater view can still change the scene.

## From the scene to the screen

4. **Reconstruct.** The camera samples slightly different spots each
   frame. Motion tells the [temporal resolve](../moppe/renderer/core/frame_context.cc)
   where to find the same surface in the previous image. It can borrow
   detail from that history to make a display-sized picture. A newly
   revealed bank can’t safely borrow the old tree. The demo deliberately
   leaves its square samples visible and keeps no history.
5. **Develop the picture.** After optional focus and motion blur,
   [bloom](../moppe/renderer/core/post_pass.cc#L386-L418) isolates and
   blurs bright light. [Present](../moppe/renderer/shaders/core/post.lisp#L1270-L1328)
   adds the glow before compressing the light range for the display.
6. **Draw the instruments.** The HUD goes on top at display resolution.
   You can lower the cost of drawing the forest without making the
   lettering fuzzy or letting sunset change its brightness.

For the hardware behind these passes, see [Luv and NHAL](luv.md) and
[WebGPU render passes](https://www.w3.org/TR/webgpu/#render-passes).
