"""Builds models/glider.blend: the hang glider.

    Blender -b --factory-startup --python tools/figure/glider.py

Authored in the glider's frame at world scale (x right, y up, z forward,
metres, origin at the glider's position). A Rogallo wing: bowed white
leading edges, a keel and crossbar, a king post with its upper rigging,
and a billowed sail of striped panels with a darker underside. Below
hangs the A-frame control bar with its lower rigging and hang strap.
The game stretches a copy of the one-metre tether between each of
the basebar eyes and the bike's lift points while the bike hangs
there. Points also mark the pilot's harness and the grips.
"""

import math
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(__file__))
from shapes import (V, RIGHT, UP, FORWARD, Cage, assembly,  # noqa: E402
                    material, merge, part, tube, torus, loft)

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "models", "glider.blend")

NOSE = V((0, 0.12, 1.8))
TAIL = V((0, 0.08, -2.0))
TIP = V((4.6, 0.12, -0.8))
KEEL_HANG = V((0, 0.06, -0.3))
APEX = V((0, 0.06, -0.15))
KING_POST_TOP = V((0, 0.9, -0.25))
BASEBAR_END = V((0.75, -1.38, 0.42))
HARNESS = V((0, -1.12, -0.42))

# Sail panels from the keel out to the tips: (outer edge as a fraction of
# the half span, top colour, underside colour).
PANELS = [
    (0.15, "white", "white_under"),
    (0.35, "blue", "blue_under"),
    (0.38, "white", "white_under"),
    (0.50, "mustard", "mustard_under"),
    (0.63, "red", "red_under"),
    (0.66, "ink", "ink"),
    (0.84, "blue", "blue_under"),
    (0.89, "ice", "ice_under"),
    (0.93, "white", "white_under"),
    (1.00, "ink", "ink"),
]

PALETTE = {
    "ink": (0.055, 0.115, 0.22),
    "ice": (0.23, 0.83, 0.94),
    "ice_under": (0.12, 0.57, 0.75),
    "white": (0.96, 0.955, 0.92),
    "blue": (0.065, 0.355, 0.88),
    "mustard": (1.0, 0.70, 0.08),
    "red": (1.0, 0.28, 0.11),
    "white_under": (0.62, 0.64, 0.66),
    "blue_under": (0.08, 0.22, 0.48),
    "mustard_under": (0.55, 0.40, 0.12),
    "red_under": (0.48, 0.13, 0.08),
    "tube": (0.86, 0.88, 0.90),
    "alloy": (0.62, 0.64, 0.68),
    "black": (0.08, 0.08, 0.10),
    "wire": (0.20, 0.20, 0.22),
    "strap": (0.22, 0.17, 0.12),
}

# How each paint finishes, as the rest of its Principled BSDF: the
# sail's laminated cloth with a soft sheen, anodised and bare aluminium
# tubes, steel rigging wires, and webbing straps.
FINISH = {
    "ink": dict(roughness=0.46, sheen=0.14),
    "ice": dict(roughness=0.47, sheen=0.19),
    "ice_under": dict(roughness=0.53, sheen=0.18),
    "white": dict(roughness=0.45, sheen=0.3),
    "blue": dict(roughness=0.45, sheen=0.3),
    "mustard": dict(roughness=0.45, sheen=0.3),
    "red": dict(roughness=0.45, sheen=0.3),
    "white_under": dict(roughness=0.55, sheen=0.3),
    "blue_under": dict(roughness=0.55, sheen=0.3),
    "mustard_under": dict(roughness=0.55, sheen=0.3),
    "red_under": dict(roughness=0.55, sheen=0.3),
    "tube": dict(metallic=1.0, roughness=0.22),
    "alloy": dict(metallic=0.9, roughness=0.35),
    "black": dict(roughness=0.6),
    "wire": dict(metallic=0.9, roughness=0.4),
    "strap": dict(roughness=0.95, sheen=0.6),
}


def leading_edge(t, s):
    """A point along the leading edge, t from nose (0) to tip (1), bowed
    forward and up a little between."""
    tip = V((TIP.x * s, TIP.y, TIP.z))
    bow = math.sin(math.pi * t)
    return NOSE.lerp(tip, t) + V((0, 0.06 * bow, 0.18 * bow))


def trailing_edge(t, s):
    """The trailing edge from the keel's tail (0) to the tip (1), its
    scallop curving forward between."""
    tip = V((TIP.x * s, TIP.y, TIP.z))
    return TAIL.lerp(tip, t) + V((0, 0.0, 0.45 * math.sin(math.pi * t)))


def sail_point(u, v):
    """u across the span (-1..1), v along the chord (0 leading edge)."""
    s = 1 if u >= 0 else -1
    t = abs(u)
    p = leading_edge(t, s).lerp(trailing_edge(t, s), v)
    billow = 0.22 * math.sin(math.pi * v) * (1 - t ** 2) ** 0.5
    # Sixteen pockets take the batten loads. The unsupported sail
    # rounds upward a little between them, with a tighter trailing edge.
    belly = math.sin(8 * math.pi * t)**2 * (1 - t**4)
    crown = belly * (.022 * math.sin(v * math.pi) + .008 * v)
    return p + UP * (0.05 + billow + crown)


def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    coll = bpy.data.collections.new("glider")
    scene.collection.children.link(coll)
    m = {name: material(name, c,
                        **FINISH[name]) for name, c in PALETTE.items()}

    g = assembly("glider", coll, mesh="glider")
    sail(g, m)
    rigging_detail(g, m)

    # Airframe: keel, bowed leading edges, crossbar, king post.
    part(g, "keel", tube([NOSE, TAIL], 0.032, sides=8), m["alloy"], levels=0)
    for s in (-1, 1):
        part(g, f"leading_edge{s}",
             tube([leading_edge(i / 8, s) for i in range(9)], 0.045,
                  sides=8), m["tube"], levels=0)
        cross = leading_edge(0.5, s)
        part(g, f"crossbar{s}", tube([V((0, 0.02, -0.05)),
                                      cross - UP * 0.02], 0.03, sides=8),
             m["alloy"], levels=0)
    part(g, "king_post", tube([V((0, 0.1, -0.25)), KING_POST_TOP], 0.025,
                              sides=8), m["alloy"], levels=0)
    part(g, "nose_cone", tube([NOSE + FORWARD * 0.02, NOSE - FORWARD * 0.18],
                              0.06, sides=10), m["black"], levels=0)

    # Control frame: two downtubes from the apex to a basebar, held by
    # rigging to the nose, tail, and leading edges; the upper rigging
    # runs from the king post's top.
    for s in (-1, 1):
        end = V((BASEBAR_END.x * s, BASEBAR_END.y, BASEBAR_END.z))
        part(g, f"downtube{s}", tube([APEX, end], 0.022, sides=8),
             m["alloy"], levels=0)
    part(g, "basebar", tube([V((-BASEBAR_END.x, BASEBAR_END.y,
                                BASEBAR_END.z)), BASEBAR_END], 0.022,
                            sides=8), m["black"], levels=0)
    wires = []
    for s in (-1, 1):
        end = V((BASEBAR_END.x * s, BASEBAR_END.y, BASEBAR_END.z))
        for to in (NOSE, TAIL, leading_edge(0.55, s), leading_edge(1.0, s)):
            wires.append(tube([end, to], 0.005, sides=4))
        for to in (leading_edge(0.55, s), leading_edge(1.0, s)):
            wires.append(tube([KING_POST_TOP, to], 0.005, sides=4))
    for to in (NOSE, TAIL):
        wires.append(tube([KING_POST_TOP, to], 0.005, sides=4))
    part(g, "rigging", merge(*wires), m["wire"], levels=0)
    part(g, "hang_strap", tube([KEEL_HANG, HARNESS], 0.012, sides=4),
         m["strap"], levels=0)

    t = assembly("tether", coll, BASEBAR_END, mesh="tether")
    t.rotation_euler = (math.pi, 0, 0)
    line = part(t, "Bridle", tube([UP * 0, UP], .010, sides=6),
                m["ink"], levels=0)
    line.hide_render = True

    assembly("harness", coll, HARNESS, point="harness")
    for s, tag in ((-1, "left"), (1, "right")):
        assembly(f"eye_{tag}", coll, eye(s), point=f"eye_{tag}")
        assembly(f"grip_{tag}", coll,
                 V((0.36 * s, BASEBAR_END.y, BASEBAR_END.z)),
                 point=f"grip_{tag}")

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=OUT, compress=True)
    print(f"wrote {OUT}: {len(coll.objects)} objects")


def eye(s):
    return V((s * .717, BASEBAR_END.y - .053, BASEBAR_END.z))


def rigging_detail(g, m):
    # Batten pockets and a folded leech tape describe the curve of
    # the sail, even when seen from behind in the chase camera.
    for s in (-1, 1):
        for i in range(1, 8):
            u = s * i / 8
            path = [sail_point(u, j / 16) for j in range(17)]
            part(g, "Pocket", tube([p - UP * .023 for p in path], .012,
                                   RIGHT, sides=5), m["white_under"], levels=0)
            part(g, "Piping", tube([p + UP * .003 for p in path], .006,
                                   RIGHT, sides=4), m["tube"], levels=0)
            tip = path[-1]
            part(g, "Tensioner", tube([tip - FORWARD * .023,
                                       tip + FORWARD * .074], .016, sides=6),
                 m["ink"], levels=0)
        edge = [sail_point(s * i / 40, 1) - UP * .009 for i in range(41)]
        part(g, "Leech", tube(edge, .016, UP, 6), m["ink"], levels=0)
        leading = [leading_edge(i / 24, s) + UP * .021 for i in range(25)]
        part(g, "Sleeve", loft([(p, .055, .076) for p in leading],
                               UP, 10), m["ink"], levels=0)
        end = eye(s) + UP * .053
        part(g, "Knuckle", tube([end - RIGHT * .060, end + RIGHT * .060],
                                .044, sides=10), m["alloy"], levels=0)
        part(g, "Eye", torus(eye(s), RIGHT, UP, .032, (.008, .011),
                             14, 6), m["tube"], levels=0)
        for frac in (.045, .12, .87):
            pivot = APEX.lerp(end, frac)
            part(g, "Cuff", tube([pivot, pivot + (end - APEX) * .028],
                                 .028, sides=8), m["ink"], levels=0)
        hand = V((s * .36, BASEBAR_END.y, BASEBAR_END.z))
        part(g, "Grip", tube([hand - RIGHT * .097, hand + RIGHT * .097],
                             .028, sides=10), m["ink"], levels=0)
        for side in (-1, 1):
            p = hand + RIGHT * side * .088
            part(g, "End ring", tube([p - RIGHT * .008, p + RIGHT * .008],
                                     .031, sides=10), m["mustard"], levels=0)
    for p in (KEEL_HANG, KING_POST_TOP, APEX):
        part(g, "Join", tube([p - UP * .045, p + UP * .042], .051, sides=8),
             m["black"], levels=0)
    part(g, "Carabiner", torus(HARNESS, RIGHT, UP, .044, (.008, .008),
                               14, 6), m["mustard"], levels=0)


def sail(g, m):
    """The sail as a grid, a material per panel, thickened by a Solidify
    modifier whose inner skin takes the darker underside colours."""
    columns = 80
    rows = 16
    cage = Cage()
    us = [-1 + 2 * i / columns for i in range(columns + 1)]
    # Each wingtip closes to one point. Use a fan at the end of the
    # last bay to avoid zero-area quads at the folded seam.
    indices = []
    for u in us:
        if abs(u) == 1:
            indices.append([len(cage.verts)] * (rows + 1))
            cage.verts.append(sail_point(u, 0))
            continue
        indices.append([])
        for j in range(rows + 1):
            indices[-1].append(len(cage.verts))
            # Sweep the seams along the chord. The keel and tips stay put.
            v = j / rows
            sweep = math.sin(math.pi * u) * (.13 * v - .032)
            cage.verts.append(sail_point(u + sweep, v))
    faces, panels = [], []
    for i in range(columns):
        mid = abs(0.5 * (us[i] + us[i + 1]))
        panel = next(k for k, (edge, _, _) in enumerate(PANELS)
                     if mid <= edge)
        for j in range(rows):
            a, b = indices[i], indices[i + 1]
            corners = [a[j], b[j], b[j + 1], a[j + 1]]
            faces.append(list(dict.fromkeys(corners)))
            panels.append(panel)
    cage.faces = faces
    cage.orient(lambda p: p - UP)

    obj = part(g, "sail", cage, m[PANELS[0][1]], levels=0)
    mesh = obj.data
    mesh.materials.clear()
    for _, top, _ in PANELS:
        mesh.materials.append(m[top])
    for _, _, under in PANELS:
        mesh.materials.append(m[under])
    mesh.polygons.foreach_set("material_index", panels)
    solid = obj.modifiers.new("skin", "SOLIDIFY")
    solid.thickness = 0.02
    solid.offset = -1
    solid.use_rim = True
    solid.material_offset = len(PANELS)
    solid.material_offset_rim = len(PANELS)


build()
