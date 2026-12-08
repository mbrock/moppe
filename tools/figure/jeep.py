"""Builds models/jeep.blend: the open jeep two can ride in, an olive
off-roader of the CJ kind with a roll cage, a fold-down windscreen, flat
wings, and the spare on its tail.

    Blender -b --factory-startup --python tools/figure/jeep.py

The jeep is authored life size in the game's frame -- x to the driver's
left, y up, z forward -- with its origin on the centre line, midway
between the axles and at their height when it stands on level ground.
Heights in this script are measured from the ground, which lies a wheel
radius below the origin; `P` places them.

The body is lofted, as the Caddy's is, from cross-sections taken every
few centimetres along it: the tub, whose section is a U -- the sides with
the rolled lip under the sill and the round over the rail, the inner
walls, the floor and the tunnel -- cut low for the doorways and closed at
the tail and at the firewall; the bonnet ahead of it, square-shouldered;
the flat front wings, each a shelf from the bonnet's side out over the
wheel with a black flare along its edge; and the rear wings, the same
shelf swept round the arch over each rear wheel. Each section's runs are
kept apart as bands of their own, so the edges between them stay crisp
and the panels between them shade smoothly. The windscreen is planar, in
an olive frame hinged on the cowl, and the panel gaps, latches, lamps,
and lettering are laid on the skin.

Assemblies, each exported in its empty's frame by
tools/figure/export_model.py: the body, the roll cage, one wheel (the
right front; the game draws it four times, turned about for the left),
the seats with the pedals and levers, the steering column, and the
steering wheel, which turns about it. The empties marked as points are
the four axles, the two front seats, the pedals and the passenger's
footrest, the steering wheel's hub, a point down its column, and its rim
where the hands hold it, and the headlights: model-space locations the
game places wheels and riders by, which the physics shares.

Rebuilding discards hand edits to the .blend.
"""

import math
import os
import sys

import bpy
from mathutils import Vector, geometry

sys.path.insert(0, os.path.dirname(__file__))
from shapes import (V, RIGHT, UP, FORWARD, assembly, blob,  # noqa: E402
                    finest, loft, merge, part, slab, torus, tube)
from bodywork import (M, Shell, box, clamp, end_samples,  # noqa: E402
                      inset, lathe, loop_tube, make_material, mirrored,
                      prism, rounded_rect, samples, smoothstep, sweep)
import bodywork  # noqa: E402

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "models", "jeep.blend")
FONT = os.path.join(ROOT, "fonts", "Geomini-SemiBold.ttf")

# Key dimensions, metres; heights above the ground.
R = 0.40            # the wheel's radius
AXLE = 1.20         # the origin to either axle
TRACK = 0.80        # the centre line to a wheel's centre
W = 0.62            # half the tub's width
X_IN = 0.575        # the tub's inner walls
HOOD = 0.47         # half the bonnet's width
X_WING = 0.955      # the wings' outer edges
Z_TAIL = -1.77      # the back of the tub
Z_DASH = 0.45       # the dashboard's face
Z_FIRE = 0.64       # the firewall: the front of the tub
Z_NOSE = 1.665      # the grille
Z_WING = 1.80       # the front wings' noses
H_SILL = 0.50       # the tub's underside
H_FLOOR = 0.565
H_RAIL = 1.14       # the top of the tub's sides
H_DOOR = 0.90       # ... where they are cut down for the doorways
H_COWL = 1.195      # ... and at the cowl
H_FRAME = 0.62      # the bottom of the bonnet's sides
SEAT = 0.33         # a front seat's distance from the centre line
FINE = finest(8.0)  # panel gaps and fine lines, seen from 8 m

REAR_ARCH = (-AXLE, R, 0.50)    # centre, height of centre, radius

STEERING_WHEEL = V((SEAT, 0.82, 0.16))
COLUMN = (V((SEAT, 0.62, 0.46)) - STEERING_WHEEL).normalized()
STEERING_RADIUS = 0.17

# The windscreen's plane, from its foot on the cowl to its top.
WS_FOOT = 0.565
WS_TOP = 1.82
WS_SLOPE = (WS_FOOT - 0.385) / (WS_TOP - H_COWL)
WS_NORMAL = V((0, WS_SLOPE, 1)).normalized()


def P(x, h, z):
    """The model-space point `h` above the ground."""
    return V((x, h - R, z))


def zws(h):
    return WS_FOOT - (h - H_COWL) * WS_SLOPE


# Materials: a display-referred colour and the rest of a Principled BSDF.
# The olives are the paint the customizer recolours.
MATERIALS = {
    # Flat army enamel, a little sheen left in it.
    "olive": dict(colour=(0.33, 0.39, 0.22), roughness=0.62, coat=0.1),
    "olive_dark": dict(colour=(0.24, 0.29, 0.17), roughness=0.66,
                       coat=0.1),
    # A panel gap at the chase camera's distance: the olive, darkened.
    "seam": dict(colour=(0.12, 0.14, 0.09), roughness=0.9),
    "black": dict(colour=(0.07, 0.07, 0.08), roughness=0.6),
    "flare": dict(colour=(0.06, 0.06, 0.065), roughness=0.75),
    "rubber": dict(colour=(0.045, 0.045, 0.05), roughness=0.85),
    "tyre": dict(colour=(0.06, 0.06, 0.065), roughness=0.92),
    "under": dict(colour=(0.10, 0.10, 0.10), roughness=0.9),
    "steel": dict(colour=(0.55, 0.57, 0.58), metallic=0.75,
                  roughness=0.38),
    "hub": dict(colour=(0.30, 0.31, 0.33), metallic=0.5, roughness=0.5),
    "drum": dict(colour=(0.20, 0.18, 0.16), metallic=0.6, roughness=0.75),
    "chrome": dict(colour=(0.82, 0.83, 0.85), metallic=1.0,
                   roughness=0.12),
    "mirror": dict(colour=(0.78, 0.80, 0.82), metallic=1.0,
                   roughness=0.02),
    "exhaust": dict(colour=(0.33, 0.29, 0.25), metallic=0.6,
                    roughness=0.7),
    "red": dict(colour=(0.62, 0.09, 0.06), roughness=0.45, coat=0.3),
    "stencil": dict(colour=(0.84, 0.82, 0.72), roughness=0.7),
    "glass": dict(colour=(0.13, 0.17, 0.19), roughness=0.02,
                  transmission=1.0, ior=1.52, tint=(0.80, 0.90, 0.88)),
    "lens": dict(colour=(1.0, 0.95, 0.72), roughness=0.05,
                 transmission=0.6, emission=0.6, unlit=True),
    "amber": dict(colour=(1.0, 0.55, 0.10), roughness=0.1,
                  transmission=0.5, emission=0.6, unlit=True),
    "tail_light": dict(colour=(1.0, 0.20, 0.12), roughness=0.1,
                       transmission=0.5, emission=0.6, unlit=True),
    "trim": dict(colour=(0.13, 0.13, 0.15), metallic=0.3, roughness=0.5),
    "gauge": dict(colour=(0.03, 0.03, 0.035), roughness=0.1),
    "seat": dict(colour=(0.36, 0.21, 0.12), roughness=0.55, sheen=0.25),
    "seat_insert": dict(colour=(0.29, 0.16, 0.09), roughness=0.7,
                        sheen=0.35),
    "pad": dict(colour=(0.05, 0.05, 0.05), roughness=0.95, sheen=0.2),
    "floor": dict(colour=(0.17, 0.18, 0.17), metallic=0.3,
                  roughness=0.85),
}


class Profile:
    """A section built point by point, each segment tagged with the band
    it belongs to."""

    def __init__(self, x, h):
        self.pts = [(x, h)]
        self.tags = []

    def to(self, tag, *pts):
        self.pts += pts
        self.tags += [tag] * len(pts)
        return self


def rounding(d, r):
    """How far a quarter round of radius r falls back, d into it."""
    d = min(r, max(0.0, d))
    return r - math.sqrt(r * r - d * d)


def arc(cx, ch, r, a0, a1, n):
    """n points along the arc about (cx, ch), after a0 up to a1
    (degrees)."""
    return [(cx + r * math.cos(math.radians(a0 + (a1 - a0) * i / n)),
             ch + r * math.sin(math.radians(a0 + (a1 - a0) * i / n)))
            for i in range(1, n + 1)]


# The tub.

def half_width(z):
    return W - rounding(Z_TAIL + 0.04 - z, 0.04)


def rail(z):
    """The top of the tub's sides, cut down for the doorways."""
    if z < -0.50:
        return H_RAIL
    if z < 0.14:
        return H_RAIL - (H_RAIL - H_DOOR) * smoothstep(-0.50, -0.34, z)
    return H_DOOR + (H_COWL - H_DOOR) * smoothstep(0.14, 0.46, z)


def closed(z):
    """Whether the tub is solid here: its back wall and the firewall."""
    return z < Z_TAIL + 0.046 or z > Z_FIRE - 0.021


def tunnel(z):
    return 0.09 * smoothstep(-0.58, -0.40, z)


def tub_half(z):
    w, ht = half_width(z), rail(z)
    k = closed(z)
    hf = ht if k else H_FLOOR
    tun = 0.0 if k else tunnel(z)
    e = 0.0 if k else 0.008
    xi = min(X_IN, w - 0.03)
    p = Profile(0.0, H_SILL)
    p.to("under", (w - 0.035, H_SILL))
    p.to("lip", (w - 0.016, H_SILL + 0.004), (w - 0.005, H_SILL + 0.014),
         (w, H_SILL + 0.032))
    h0, h1 = H_SILL + 0.032, ht - 0.022
    p.to("side", *[(w + 0.003 * math.sin(math.pi * s / 5),
                    h0 + (h1 - h0) * s / 5) for s in range(1, 6)])
    p.to("rail", *arc(w - 0.022, ht - 0.022, 0.022, 0, 90, 5))
    p.to("top", (xi + e, ht), (xi, ht - e))
    p.to("inner", (xi, hf))
    p.to("floor", (0.19, hf))
    p.to("tunnel", (0.15, hf + tun * 0.8), (0.11, hf + tun),
         (0.0, hf + tun * 1.05))
    return p


TUB_TAGS = tub_half(0.0).tags


# The bonnet and the wings.

def bonnet_top(z):
    return 1.205 - 0.04 * (z - 0.62) / (Z_NOSE - 0.62)


def wing_top(z):
    """The top of the front wings, rising from the step behind the wheel,
    flat over it, and falling at the nose."""
    if z < 0.80:
        t = clamp((z - 0.40) / 0.40)
        return 0.66 + 0.34 * (1 - (1 - t) ** 2)
    if z < 1.52:
        return 1.0 - 0.01 * (z - 0.80) / 0.72
    t = clamp((z - 1.52) / (Z_WING - 1.52))
    return 0.99 - 0.15 * t * t


def nose_half(z):
    ft, bt = wing_top(z), bonnet_top(z)
    p = Profile(0.0, H_FRAME)
    p.to("under", (HOOD - 0.01, H_FRAME))
    p.to("well", (HOOD, H_FRAME + 0.01), (HOOD, ft - 0.03))
    p.to("side", *[(HOOD, ft - 0.03 + (bt - 0.03 - ft + 0.03) * s / 3)
                   for s in (1, 2, 3)])
    p.to("shoulder", *arc(HOOD - 0.03, bt - 0.03, 0.03, 0, 90, 5))
    p.to("bonnet", *[((HOOD - 0.03) * k, bt + 0.012 * (1 - k * k))
                     for k in (0.8, 0.6, 0.4, 0.2, 0.0)])
    return p


NOSE_TAGS = nose_half(1.0).tags


def flare_section(x_in, x_out, h, under):
    """A wing's section: the olive shelf from x_in, then the black flare
    bolted along its outer edge, rolled down and under; `under` is the
    shelf's thickness. Returns the closed ring and its tags."""
    p = Profile(x_in, h)
    p.to("top", (x_out - 0.12, h + 0.002), (x_out - 0.075, h))
    p.to("flare", (x_out - 0.072, h + 0.008), (x_out - 0.055, h + 0.013),
         (x_out - 0.030, h + 0.012), (x_out - 0.012, h + 0.004),
         (x_out - 0.002, h - 0.014), (x_out, h - 0.035),
         (x_out - 0.004, h - 0.058), (x_out - 0.014, h - 0.066),
         (x_out - 0.028, h - 0.064), (x_out - 0.034, h - 0.045),
         (x_out - 0.045, h - under))
    p.to("under", (x_in, h - under))
    return p.pts, p.tags + ["under"]


def wing_x_in(z):
    """The wing's inner edge: under the bonnet's side, and behind the
    firewall inside the tub's wall."""
    return HOOD - 0.015 if z > 0.63 else W - 0.03


# Building.

def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    coll = bpy.data.collections.new("jeep")
    scene.collection.children.link(coll)
    for name, spec in MATERIALS.items():
        M[name] = make_material(name, **spec)

    body = assembly("body", coll, V((0, 0, 0)), mesh="body")
    shell = Shell()
    lofted_body(shell)
    wings(shell)
    windscreen(shell, body)
    panel_lines(shell)
    grille_and_lamps(shell, body)
    bumpers(shell, body)
    fittings(shell, body)
    underbody(shell, body)
    dashboard(shell, body)
    spare(shell, body)
    shell.build(body, "body_shell")

    cage(coll)
    wheels(coll)
    seats(coll)
    steering(coll)

    # Where the riders sit and put their feet, and the headlights.
    assembly("seat_driver", coll, V((SEAT, 0.43, -0.16)),
             point="seat_driver")
    assembly("seat_passenger", coll, V((-SEAT, 0.43, -0.16)),
             point="seat_passenger")
    for s, tag in ((1, "left"), (-1, "right")):
        assembly(f"pedal_{tag}", coll, V((SEAT + 0.10 * s, 0.20, 0.36)),
                 point=f"pedal_{tag}")
        assembly(f"footrest_{tag}", coll, V((-SEAT + 0.10 * s, 0.20, 0.36)),
                 point=f"footrest_{tag}")
        assembly(f"headlight_{tag}", coll, V((0.33 * s, 0.56, 1.69)),
                 point=f"headlight_{tag}")

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=OUT, compress=True)
    print(f"wrote {OUT}: {len(coll.objects)} objects")


def body_loft(*args, **kwargs):
    return bodywork.body_loft(*args, ground=R, **kwargs)


def lofted_body(shell):
    def paint_tub(tag, z):
        if tag == "under":
            return "under"
        if tag in ("floor", "tunnel") and not closed(z):
            return "floor"
        return "olive"

    zs = samples(Z_TAIL, Z_FIRE, 0.025,
                 end_samples(Z_TAIL, 0.04, -1, 8) +
                 [Z_TAIL + 0.045, Z_TAIL + 0.047, Z_FIRE - 0.022,
                  Z_FIRE - 0.020] +
                 [-0.50 + 0.16 * i / 10 for i in range(11)] +
                 [0.14 + 0.32 * i / 16 for i in range(17)])

    def tub_ring(z):
        p = tub_half(z)
        return mirrored(p.pts, p.tags)[0]

    tags = mirrored(tub_half(0.0).pts, TUB_TAGS)[1]
    body_loft(shell, zs, tub_ring, tags, paint_tub,
              caps=("olive", "olive"))

    # The bonnet, from the firewall to the grille, its front edges rolled.
    def nose_ring(z):
        p = nose_half(z)
        ring = mirrored(p.pts, p.tags)[0]
        re = 0.02
        if z > Z_NOSE - re:
            ring = inset(ring, rounding(z - (Z_NOSE - re), re))
        return ring

    def paint_nose(tag, z):
        return "under" if tag in ("under", "well") else "olive"

    zs = samples(Z_FIRE - 0.02, Z_NOSE, 0.025,
                 end_samples(Z_NOSE, 0.02, 1, 8) +
                 [1.52 + 0.28 * i / 10 for i in range(11)])
    tags = mirrored(nose_half(1.0).pts, NOSE_TAGS)[1]
    body_loft(shell, zs, nose_ring, tags, paint_nose,
              caps=("olive", "olive"))


def wings(shell):
    """The flat front wings, along their length, and the rear wings swept
    round the arches."""
    def paint(tag, z):
        return {"top": "olive", "flare": "flare"}.get(tag, "under")

    zs = samples(0.40, Z_WING, 0.025, [0.629, 0.631] +
                 [0.40 + 0.40 * i / 16 for i in range(17)] +
                 [1.52 + 0.28 * i / 14 for i in range(15)])
    tags = flare_section(0.5, X_WING, 1.0, 0.02)[1]
    for s in (1, -1):
        def ring(z):
            pts, _ = flare_section(wing_x_in(z), X_WING, wing_top(z), 0.02)
            return [(s * x, h) for x, h in pts]
        body_loft(shell, zs, ring, tags, paint, caps=("flare", "flare"))

    zc, hc, r = REAR_ARCH
    foot = 0.60
    a_f = math.asin((foot - hc) / r)
    angles = [a_f + (math.pi - 2 * a_f) * i / 40 for i in range(41)]
    for s in (1, -1):
        def ring(a):
            pts, _ = flare_section(W - 0.03, X_WING, 0.03, 0.03)
            return [(s * x, h) for x, h in pts]

        def warp(p):
            rr = r + p.y
            return P(p.x, hc + rr * math.sin(p.z), zc + rr * math.cos(p.z))
        bodywork.body_loft(shell, angles, ring, tags, paint, 0.0,
                           caps=("flare", "flare"), warp=warp)


def bonnet_h(x, z):
    """The bonnet's crown at x across it."""
    k = clamp(abs(x) / (HOOD - 0.03))
    return bonnet_top(z) + 0.012 * (1 - k * k)


def windscreen(shell, body):
    """The fold-down windscreen: an olive frame round one flat pane,
    standing on hinges on the cowl, its wipers hanging from the top."""
    def plane(x, h, lift=0.0):
        return P(x, h, zws(h)) + WS_NORMAL * lift

    loop = rounded_rect(-0.60, 0.60, H_COWL + 0.022, WS_TOP, 0.045, 4)
    mid = (0.0, H_COWL + 0.022)
    path = [plane(x, h) for x, h in [mid] + loop + [mid]]
    profile = [(-0.026, -0.012), (-0.020, -0.018), (0.020, -0.018),
               (0.026, -0.012), (0.026, 0.012), (0.020, 0.018),
               (-0.020, 0.018), (-0.026, 0.012)]
    sweep(shell, path, profile, "olive", up=WS_NORMAL)
    # The pane, in the frame's plane.
    pane = rounded_rect(-0.572, 0.572, H_COWL + 0.046, WS_TOP - 0.024,
                        0.02, 3)
    start = shell.mark()
    shell.polygon([plane(x, h) for x, h in pane], "glass")
    shell.orient(start, lambda c: WS_NORMAL)
    part(body, "screen_seal", loop_tube([plane(x, h, 0.004) for x, h in
                                         pane], 0.006), M["rubber"],
         levels=0)
    # The hinges on the cowl and the clamps that hold it up.
    for s in (1, -1):
        for x in (0.40, 0.18):
            box(shell, P(s * x - 0.035, H_COWL - 0.004, 0.53),
                P(s * x + 0.035, H_COWL + 0.020, 0.585), "black")
        foot = plane(s * 0.62, H_COWL + 0.10)
        part(body, f"screen_clamp{s}", tube([foot, P(s * 0.625, H_COWL + 0.002,
                                                   0.62)], 0.012, sides=6),
             M["black"], levels=0)
        # The wiper, its motor on the header and its arm on the glass.
        x0 = s * 0.22
        pivot = plane(x0, WS_TOP - 0.012, -0.028)
        box(shell, pivot - V((0.035, 0.025, 0.02)),
            pivot + V((0.035, 0.01, 0.02)), "black")
        tip = plane(x0 + s * 0.05, 1.42, -0.022)
        part(body, f"wiper_arm{s}", tube([pivot, tip], 0.008, sides=6),
             M["black"], levels=0)
        part(body, f"wiper_blade{s}", tube([plane(x0 + s * 0.03, 1.66,
                                                  -0.016),
                                            plane(x0 + s * 0.07, 1.30,
                                                  -0.016)], 0.008,
                                           sides=6), M["rubber"], levels=0)
        # A round mirror on an arm from the frame's side.
        root = plane(s * 0.626, 1.50, 0.0)
        head = root + V((s * 0.13, 0.06, -0.02))
        part(body, f"mirror_arm{s}", tube([root, root + V((s * 0.06, 0.0,
                                                           0.0)), head],
                                          0.010, sides=6), M["black"],
             levels=0)
        part(body, f"mirror_head{s}", loft([(head + FORWARD * 0.018, 0.065,
                                             0.065),
                                            (head - FORWARD * 0.004, 0.068,
                                             0.068),
                                            (head - FORWARD * 0.012, 0.062,
                                             0.062)], UP, sides=16),
             M["black"], levels=0)
        part(body, f"mirror_glass{s}", loft([(head - FORWARD * 0.012, 0.056,
                                              0.056),
                                             (head - FORWARD * 0.015, 0.054,
                                              0.054)], UP, sides=16),
             M["mirror"], levels=0)


def panel_lines(shell):
    """The bonnet's shut lines, its star, and the fuel filler."""
    z = Z_FIRE + 0.03
    rows = []
    for i in range(13):
        x = (HOOD - 0.005) * (-1 + 2 * i / 12)
        h = bonnet_h(x, z) + 0.002
        rows.append([P(x, h, z + FINE / 2), P(x, h, z - FINE / 2)])
    start = shell.mark()
    shell.grid(rows, "seam")
    shell.orient(start, lambda c: UP)
    for s in (1, -1):
        rows = [[P(s * (HOOD + 0.002), h, z - FINE / 2),
                 P(s * (HOOD + 0.002), h, z + FINE / 2)]
                for h in (wing_top(z) + 0.005, bonnet_top(z) - 0.03)]
        start = shell.mark()
        shell.grid(rows, "seam")
        shell.orient(start, lambda c, s=s: V((s, 0, 0)))
    # The white star in a ring on the bonnet.
    zc, ro, ri = 1.16, 0.20, 0.081

    def on_bonnet(u, v):
        return P(u, bonnet_h(u, zc + v) + 0.0025, zc + v)

    star = []
    for i in range(10):
        a = math.pi / 2 + math.pi * i / 5
        r = ro * 0.86 if i % 2 == 0 else ri * 0.86
        star.append((r * math.cos(a), r * math.sin(a)))
    star = [(-u, v) for u, v in star]
    bodywork.decal(shell, list(reversed(star)), on_bonnet, "stencil",
                   steps=2, outward=lambda c: UP)
    ring = []
    for r in (ro, ro - 0.024):
        ring.append([on_bonnet(r * math.cos(2 * math.pi * i / 48),
                               r * math.sin(2 * math.pi * i / 48))
                     for i in range(48)])
    start = shell.mark()
    shell.grid(ring, "stencil", wrap=True)
    shell.orient(start, lambda c: UP)
    # Smaller stars on the tub's sides, behind the doorways.
    for s in (1, -1):
        def on_side(u, v, s=s):
            return P(s * (W + 0.0035), 0.90 + 0.8 * v, -0.68 + 0.8 * u)
        bodywork.decal(shell, star, on_side, "stencil", steps=1,
                       outward=lambda c, s=s: V((s, 0, 0)))
    # The name pressed into each side of the bonnet.
    verts, faces = bodywork.text("JEEP", 0.10, 0.008, font=FONT,
                                 resolution=4)
    for s in (1, -1):
        along = FORWARD * s
        out = along.cross(UP)
        origin = P(s * HOOD, 1.075, 1.28)
        shell.mesh([origin + along * v.x + UP * v.y + out * (v.z + 0.004)
                    for v in verts], faces, "olive")
    # The fuel filler on the left side behind the seat.
    c = P(W + 0.004, 0.98, -0.95)
    part_cap = [(c, 0.05, 0.05), (c + RIGHT * 0.012, 0.05, 0.05),
                (c + RIGHT * 0.02, 0.042, 0.042)]
    cage = loft(part_cap, UP, sides=16)
    shell.mesh(cage.verts, cage.faces, "black", smooth=True)


def grille_and_lamps(shell, body):
    zf = Z_NOSE
    # The grille panel standing proud of the nose, its seven slots, and
    # the lamps in it.
    box(shell, P(-HOOD + 0.025, H_FRAME + 0.03, zf - 0.01),
        P(HOOD - 0.025, bonnet_top(zf) - 0.035, zf + 0.012), "olive_dark")
    for i in range(-3, 4):
        x = 0.058 * i
        box(shell, P(x - 0.018, 0.72, zf + 0.008),
            P(x + 0.018, 1.10, zf + 0.016), "black")
    for s in (1, -1):
        c = P(0.33 * s, 0.96, zf + 0.012)
        part(body, f"lamp_bezel{s}", torus(c + FORWARD * 0.008, FORWARD, UP,
                                           0.092, (0.012, 0.010), 32, 6),
             M["chrome"])
        part(body, f"lamp_bowl{s}", loft([
            (c, 0.088, 0.088), (c - FORWARD * 0.010, 0.07, 0.07)], UP,
            sides=24), M["chrome"], levels=0)
        part(body, f"lamp_lens{s}", loft([
            (c, 0.088, 0.088), (c + FORWARD * 0.014, 0.085, 0.085),
            (c + FORWARD * 0.022, 0.066, 0.066),
            (c + FORWARD * 0.027, 0.035, 0.035),
            (c + FORWARD * 0.029, 0.004, 0.004)], UP, sides=24),
            M["lens"], levels=0)
        # Parking lamps under them.
        p = P(0.33 * s, 0.79, zf + 0.012)
        part(body, f"park_lamp{s}", loft([
            (p, 0.034, 0.034), (p + FORWARD * 0.012, 0.033, 0.033),
            (p + FORWARD * 0.018, 0.02, 0.02)], UP, sides=16), M["amber"],
            levels=0)
        part(body, f"park_ring{s}", torus(p + FORWARD * 0.006, FORWARD, UP,
                                          0.038, (0.006, 0.006), 20, 4),
             M["chrome"], levels=0)


def bumpers(shell, body):
    """The steel channel bumpers on the frame's horns, the hoop over the
    front one, and the tow hooks."""
    profile = [(-0.06, -0.065), (0.05, -0.065), (0.06, -0.055),
               (0.06, 0.055), (0.05, 0.065), (-0.06, 0.065)]
    sweep(shell, [P(-0.84, 0.50, 1.86), P(0.0, 0.50, 1.86),
                  P(0.84, 0.50, 1.86)], profile, "black", up=UP,
          smooth=False)
    sweep(shell, [P(0.76, 0.50, -1.85), P(0.0, 0.50, -1.85),
                  P(-0.76, 0.50, -1.85)], profile, "black", up=UP,
          smooth=False)
    part(body, "bull_bar", tube([P(-0.36, 0.52, 1.90), P(-0.36, 0.86, 1.93),
                                 P(-0.30, 0.92, 1.93), P(0.30, 0.92, 1.93),
                                 P(0.36, 0.86, 1.93), P(0.36, 0.52, 1.90)],
                                0.03, ref=FORWARD, sides=10), M["black"])
    for s in (1, -1):
        for z0, z1 in ((1.62, 1.80), (-1.79, -1.62)):
            box(shell, P(s * 0.40 - 0.04, 0.44, z0),
                P(s * 0.40 + 0.04, 0.54, z1), "black")
        # Red tow hooks on the front bumper.
        c = P(s * 0.55, 0.47, 1.94)
        part(body, f"tow_hook{s}", torus(c, RIGHT, FORWARD, 0.04,
                                         (0.012, 0.012), 16, 6),
             M["red"])
        # The tail lamps on the back panel and their guards.
        t = P(s * 0.50, 0.93, Z_TAIL)
        box(shell, t + V((-0.055, -0.065, -0.010)),
            t + V((0.055, 0.065, 0.002)), "black")
        box(shell, t + V((-0.045, 0.0, -0.018)),
            t + V((0.045, 0.055, -0.008)), "tail_light")
        box(shell, t + V((-0.045, -0.055, -0.018)),
            t + V((0.045, -0.006, -0.008)), "amber")
    # The pintle hook on the rear bumper.
    part(body, "pintle", torus(P(0, 0.48, -1.95), RIGHT, FORWARD, 0.045,
                               (0.014, 0.014), 16, 6), M["red"])


def fittings(shell, body):
    for s in (1, -1):
        # Bonnet latches, black clasps on its sides.
        c = P(s * (HOOD + 0.004), 1.10, 1.45)
        box(shell, c + V((-0.006, -0.03, -0.018)),
            c + V((0.006, 0.03, 0.018)), "black")
        part(body, f"latch{s}", tube([c + V((s * 0.006, -0.03, 0)),
                                      P(s * (HOOD + 0.012), 1.17, 1.45)],
                                     0.008, sides=6), M["black"], levels=0)
        # Grab handles at the doorway's back edge.
        part(body, f"grab{s}", tube([P(s * (W + 0.005), 1.06, -0.44),
                                     P(s * (W + 0.035), 1.07, -0.38),
                                     P(s * (W + 0.035), 1.07, -0.26),
                                     P(s * (W + 0.005), 1.06, -0.20)],
                                    0.011, sides=6), M["black"], levels=0)
        # Tie-down loops on the tub's rails at the back.
        part(body, f"tie{s}", torus(P(s * (W - 0.02), H_RAIL + 0.012, -1.62),
                                    FORWARD, UP, 0.022, (0.006, 0.006), 12,
                                    4), M["steel"], levels=0)
    # The cowl's top, from the dashboard to the bonnet.
    box(shell, P(-X_IN - 0.01, H_COWL - 0.02, Z_DASH),
        P(X_IN + 0.01, H_COWL, Z_FIRE), "olive")


def underbody(shell, body):
    # The ladder frame.
    for s in (1, -1):
        box(shell, P(s * 0.40 - 0.035, 0.40, -1.80),
            P(s * 0.40 + 0.035, 0.50, 1.82), "under")
    for z in (-1.75, -0.40, 0.60, 1.70):
        box(shell, P(-0.40, 0.42, z - 0.03), P(0.40, 0.48, z + 0.03),
            "under")
    # The axles, their differentials, and the leaf springs under the
    # frame.
    for z in (AXLE, -AXLE):
        part(body, f"axle{z}", tube([P(-0.68, R, z), P(0.68, R, z)], 0.04,
                                    sides=8), M["under"], levels=0)
        part(body, f"diff{z}", blob(P(0.12, R, z), (0.12, 0.12, 0.10), 12,
                                    6), M["under"])
        for s in (1, -1):
            path = []
            for i in range(9):
                t = i / 8
                path.append(P(s * 0.40, 0.44 - 0.05 * math.sin(math.pi * t),
                              z - 0.55 + 1.10 * t))
            part(body, f"leaf{z}{s}", loft([(p, 0.03, 0.012) for p in path],
                                           RIGHT, sides=4), M["under"],
                 levels=0)
            part(body, f"damper{z}{s}", tube([P(s * 0.52, 0.36, z + 0.10),
                                              P(s * 0.48, 0.55, z + 0.20)],
                                             0.024, sides=8), M["black"],
                 levels=0)
    # The engine's sump and the gearbox, the propeller shafts, the tank.
    part(body, "sump", slab(P(0, 0.52, 1.25), (0.16, 0.06, 0.25)),
         M["black"], bevel=0.02)
    part(body, "gearbox", slab(P(0, 0.52, 0.45), (0.13, 0.06, 0.25)),
         M["under"], bevel=0.02)
    for z0, z1 in ((0.20, AXLE - 0.1), (0.20, -AXLE + 0.1)):
        part(body, f"shaft{z1}", tube([P(0.06, 0.47, z0),
                                       P(0.12, R + 0.02, z1)], 0.025,
                                      sides=8), M["drum"], levels=0)
    part(body, "tank", slab(P(0, 0.44, -0.95), (0.30, 0.05, 0.25)),
         M["black"], bevel=0.02)
    part(body, "exhaust", tube([P(-0.12, 0.50, 1.10), P(-0.28, 0.44, 0.60),
                                P(-0.30, 0.42, -0.40),
                                P(-0.30, 0.42, -1.60),
                                P(-0.32, 0.43, -1.86)], 0.024, sides=8),
         M["exhaust"], levels=0)
    part(body, "silencer", loft([(P(-0.30, 0.42, -0.30), 0.07, 0.05),
                                 (P(-0.30, 0.42, -0.80), 0.07, 0.05)],
                                RIGHT, sides=10), M["exhaust"])


def dashboard(shell, body):
    # The flat steel dash, the tub's own panel, with round gauges.
    zd = Z_DASH
    box(shell, P(-X_IN, 0.93, zd), P(X_IN, H_COWL - 0.02, zd + 0.012),
        "olive")
    for i, dx in enumerate((-0.09, 0.0, 0.09)):
        c = P(SEAT + dx, 1.08 + (0.03 if i == 1 else 0.0), zd)
        r = 0.045 if i == 1 else 0.032
        part(body, f"dial{i}", loft([(c + FORWARD * 0.002, r, r),
                                     (c - FORWARD * 0.004, r, r)], UP,
                                    sides=16), M["gauge"], levels=0)
        part(body, f"dial_ring{i}", torus(c - FORWARD * 0.004, FORWARD, UP,
                                          r, (0.005, 0.004), 20, 4),
             M["chrome"], levels=0)
    for x in (0.02, 0.08, 0.14):
        c = P(x, 1.02, zd)
        part(body, f"switch{x}", loft([(c, 0.012, 0.012),
                                       (c - FORWARD * 0.02, 0.008, 0.008)],
                                      UP, sides=8), M["black"], levels=0)
    # The glovebox door and the passenger's grab bar.
    box(shell, P(-0.50, 1.00, zd - 0.004), P(-0.16, 1.13, zd + 0.002),
        "olive_dark")
    part(body, "grab_bar", tube([P(-0.52, 1.17, zd - 0.01),
                                 P(-0.50, 1.21, zd - 0.06),
                                 P(-0.18, 1.21, zd - 0.06),
                                 P(-0.16, 1.17, zd - 0.01)], 0.013,
                                sides=8), M["black"])


def wheel_shell(shell, spokes=5):
    """A knobbly tyre on a slotted steel wheel, about the axle -RIGHT,
    into `shell`."""
    out = -RIGHT
    k = 0.93
    tyre = [(0.192, -0.112), (0.212, -0.124), (0.245, -0.131),
            (0.285, -0.134), (0.325, -0.133), (0.355, -0.128),
            (0.375, -0.120), (0.385, -0.108), (0.389, -0.090),
            (0.390, -0.04), (0.390, 0.0), (0.390, 0.04), (0.389, 0.090),
            (0.385, 0.108), (0.375, 0.120), (0.355, 0.128), (0.325, 0.133),
            (0.285, 0.134), (0.245, 0.131), (0.212, 0.124), (0.192, 0.112)]
    start = shell.mark()
    lathe(shell, [(r, -a * k) for r, a in tyre], "tyre", 64)
    shell.orient(start, lambda c: c - (c - out * c.dot(out)).normalized() *
                 0.29)

    def block(r0, r1, a0, a1, t0, t1):
        start = shell.mark()
        pts = []
        for r in (r0, r1):
            for a in (a0, a1):
                for t in (t0, t1):
                    pts.append(out * -a + UP * (r * math.cos(t)) +
                               FORWARD * (r * math.sin(t)))
        for f in ((0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1),
                  (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)):
            shell.polygon([pts[i] for i in f], "tyre")
        shell.orient_closed(start)

    # The mud tread: big lugs staggered across the crown, running down
    # onto the shoulders.
    blocks = 22
    step = 2 * math.pi / blocks
    for i in range(blocks):
        t = step * i
        for side in (-1, 1):
            t0 = t + step * (0.0 if side < 0 else 0.5)
            block(0.386, 0.405, side * 0.010, side * 0.070, t0,
                  t0 + step * 0.42)
            block(0.380, 0.400, side * 0.070, side * 0.122,
                  t0 + step * 0.04, t0 + step * 0.40)
            block(0.345, 0.368, side * 0.116, side * 0.130,
                  t0 + step * 0.08, t0 + step * 0.36)

    rim = [(0.190, 0.098), (0.200, 0.106), (0.208, 0.108), (0.211, 0.103),
           (0.204, 0.097), (0.194, 0.093), (0.188, 0.080), (0.176, 0.073),
           (0.163, 0.070)]
    start = shell.mark()
    lathe(shell, rim, "steel", 64)
    shell.orient(start, lambda c: out + (c - out * c.dot(out)) * 2.0)

    def a_disc(r):
        return 0.070 + (r - 0.163) * 0.25

    holes = []
    for i in range(spokes):
        t = 2 * math.pi * (i + 0.5) / spokes
        holes.append([(0.133 + 0.016 * math.cos(u),
                       t + 0.20 * math.sin(u))
                      for u in (2 * math.pi * j / 16 for j in range(16))])
    circles = [[(r, 2 * math.pi * i / 64) for i in range(64)]
               for r in (0.163, 0.100)]
    flat = [[Vector((r * math.cos(t), r * math.sin(t), 0)) for r, t in lp]
            for lp in circles + holes]
    tris = geometry.tessellate_polygon(flat)
    allpts = [p for lp in flat for p in lp]

    def disc_point(p, back=0.0):
        r = math.hypot(p.x, p.y)
        return out * (a_disc(r) - back) + UP * p.x + FORWARD * p.y

    start = shell.mark()
    shell.mesh([disc_point(p) for p in allpts], tris, "steel", smooth=True)
    shell.orient(start, lambda c: out)
    start = shell.mark()
    shell.mesh([disc_point(p, 0.003) for p in allpts],
               [list(reversed(t)) for t in tris], "steel", smooth=True)
    shell.orient(start, lambda c: -out)
    centre = [(0.100, a_disc(0.100)), (0.094, 0.060), (0.086, 0.066),
              (0.076, 0.068), (0.052, 0.069)]
    start = shell.mark()
    lathe(shell, centre, "steel", 40)
    shell.orient(start, lambda c: out)
    hub = [(0.052, 0.069), (0.050, 0.088), (0.046, 0.098), (0.036, 0.102),
           (0.0, 0.104)]
    start = shell.mark()
    lathe(shell, hub, "hub", 20)
    shell.orient(start, lambda c: out)
    for i in range(spokes):
        t = 2 * math.pi * i / spokes
        c = out * 0.068 + UP * (0.068 * math.cos(t)) + \
            FORWARD * (0.068 * math.sin(t))
        nut = loft([(c, 0.011, 0.011), (c + out * 0.010, 0.011, 0.011),
                    (c + out * 0.015, 0.007, 0.007)], UP, sides=6)
        shell.mesh(nut.verts, nut.faces, "hub")
    start = shell.mark()
    lathe(shell, [(0.0, 0.036), (0.150, 0.036), (0.153, 0.026),
                  (0.153, -0.060), (0.0, -0.060)], "drum", 28)
    shell.orient_closed(start)


def spare(shell, body):
    """The spare on the tail, its face to the back, on its carrier."""
    centre = P(0, 1.06, Z_TAIL - 0.16)
    wheel = Shell()
    wheel_shell(wheel)
    base = len(shell.verts)
    shell.verts += [centre + V((-v.z, v.y, v.x)) for v in wheel.verts]
    shell.faces += [[base + i for i in f] for f in wheel.faces]
    shell.mats += wheel.mats
    shell.smooth += wheel.smooth
    part(body, "spare_carrier", tube([centre + FORWARD * 0.06,
                                      centre + FORWARD * 0.16], 0.05,
                                     sides=10), M["black"], levels=0)
    for s in (1, -1):
        part(body, f"carrier_arm{s}", tube([P(s * 0.25, 0.92, Z_TAIL - 0.005),
                                            centre + FORWARD * 0.12 +
                                            V((s * 0.04, -0.05, 0))],
                                           0.016, sides=6), M["black"],
             levels=0)


def pipe(points, radius, bend=0.09, sides=12):
    """A bent tube through `points`, each corner rounded over `bend`, its
    ends square: steel tube as a cage is bent from."""
    path = [points[0]]
    for a, b, c in zip(points, points[1:], points[2:]):
        u, v = (a - b), (c - b)
        d = min(bend, u.length / 2, v.length / 2)
        p0, p1 = b + u.normalized() * d, b + v.normalized() * d
        for i in range(7):
            t = i / 6
            path.append(p0 * (1 - t) ** 2 + b * (2 * t * (1 - t)) +
                        p1 * t * t)
    path.append(points[-1])
    ends = [path[0] + (path[1] - path[0]).normalized() * 0.004,
            path[-1] + (path[-2] - path[-1]).normalized() * 0.004]
    path = [path[0], ends[0]] + path[1:-1] + [ends[1], path[-1]]
    return tube(path, radius, sides=sides)


def cage(coll):
    """The roll cage in black tube: a hoop behind the front seats, rails
    forward to the windscreen's top and back to a hoop at the tail,
    braced, with padding where heads come near it."""
    c = assembly("cage", coll, V((0, 0, 0)), mesh="cage")
    r = 0.03

    def tubing(name, points, radius=r, mat="black"):
        part(c, name, pipe(points, radius), M[mat], levels=0)

    def both(p):
        return V((-p.x, p.y, p.z)), p

    def hoop(name, foot, top):
        (fl, fr), (tl, tr) = both(foot), both(top)
        tubing(name, [fl, tl, tr, fr])
        for p in (fl, fr):
            part(c, f"{name}_plate{p.x}", slab(p + UP * 0.006,
                                               (0.05, 0.006, 0.05)),
                 M["black"], levels=0, bevel=0.003)

    main_top = P(0.565, 1.83, -0.52)
    tail_top = P(0.565, 1.80, -1.42)
    hoop("hoop", P(0.585, H_RAIL, -0.52), main_top)
    hoop("tail", P(0.585, H_RAIL, -1.72), tail_top)
    for s in (-1, 1):
        def side(p):
            return V((p.x * s, p.y, p.z))
        front = P(0.575, WS_TOP + 0.02, zws(WS_TOP) - 0.03)
        tubing(f"rail{s}", [side(front) + FORWARD * 0.03, side(front),
                            side(main_top), side(tail_top)])
        tubing(f"brace{s}", [side(main_top) - UP * 0.22 - FORWARD * 0.01,
                             side(P(0.585, H_RAIL + 0.02, -1.66))],
               r * 0.85)
    tubing("hoop_pad", [P(-0.40, 1.83, -0.52), P(0.40, 1.83, -0.52)],
           0.052, "pad")
    tubing("cross_brace", [P(-0.55, 1.20, -0.52), P(0.50, 1.76, -0.52)],
           r * 0.85)


def wheels(coll):
    """The right front wheel exports; the other three only display it."""
    first = assembly("wheel", coll, V((-TRACK, 0, AXLE)), mesh="wheel",
                     point="wheel_fr")
    shell = Shell()
    wheel_shell(shell)
    shell.build(first, "wheel_parts")
    for tag, x, z in (("fl", TRACK, AXLE), ("rr", -TRACK, -AXLE),
                      ("rl", TRACK, -AXLE)):
        other = assembly(f"wheel_{tag}", coll, V((x, 0, z)),
                         point=f"wheel_{tag}")
        if x > 0:
            other.rotation_euler = (0, 0, math.pi)
        for child in first.children:
            dup = child.copy()
            coll.objects.link(dup)
            dup.parent = other


def seats(coll):
    """Two buckets on frames, the bench at the back, the pedals, and the
    levers on the tunnel."""
    s_asm = assembly("seats", coll, V((0, 0, 0)), mesh="seats")
    back = (UP - FORWARD * 0.18).normalized()
    out = RIGHT.cross(back)
    for s in (-1, 1):
        x = SEAT * s
        part(s_asm, f"cushion{s}", slab(V((x, 0.35, -0.12)),
                                        (0.22, 0.06, 0.24)), M["seat"],
             bevel=0.035)
        part(s_asm, f"cushion_insert{s}", slab(V((x, 0.411, -0.12)),
                                               (0.12, 0.004, 0.18)),
             M["seat_insert"], bevel=0.003)
        for dx in (-0.205, 0.205):
            part(s_asm, f"bolster{s}{dx}", slab(V((x + dx, 0.42, -0.14)),
                                                (0.03, 0.04, 0.20)),
                 M["seat"], bevel=0.02)
        part(s_asm, f"back{s}", slab(V((x, 0.70, -0.43)),
                                     (0.21, 0.28, 0.05),
                                     axes=(RIGHT, back, out)), M["seat"],
             bevel=0.035)
        part(s_asm, f"back_insert{s}", slab(V((x, 0.68, -0.43)) +
                                            out * 0.05,
                                            (0.12, 0.20, 0.004),
                                            axes=(RIGHT, back, out)),
             M["seat_insert"], bevel=0.003)
        part(s_asm, f"headrest{s}", slab(V((x, 1.07, -0.50)),
                                         (0.12, 0.07, 0.045),
                                         axes=(RIGHT, back, out)),
             M["seat"], bevel=0.03)
        for dx in (-0.07, 0.07):
            part(s_asm, f"post{s}{dx}", tube([V((x + dx, 0.95, -0.48)),
                                              V((x + dx, 1.01, -0.49))],
                                             0.007, sides=6), M["steel"],
                 levels=0)
        # The seat's tube frame on the floor.
        part(s_asm, f"seat_frame{s}", tube([V((x - 0.17, 0.17, 0.08)),
                                            V((x - 0.17, 0.28, 0.06)),
                                            V((x - 0.17, 0.28, -0.32)),
                                            V((x - 0.17, 0.17, -0.34))],
                                           0.014, sides=6), M["black"],
             levels=0)
        part(s_asm, f"seat_frame_b{s}", tube([V((x + 0.17, 0.17, 0.08)),
                                              V((x + 0.17, 0.28, 0.06)),
                                              V((x + 0.17, 0.28, -0.32)),
                                              V((x + 0.17, 0.17, -0.34))],
                                             0.014, sides=6), M["black"],
             levels=0)
    part(s_asm, "bench", slab(V((0, 0.34, -1.08)), (0.53, 0.06, 0.22)),
         M["seat"], bevel=0.035)
    part(s_asm, "bench_back", slab(V((0, 0.66, -1.36)), (0.53, 0.25, 0.05),
                                   axes=(RIGHT, back, out)), M["seat"],
         bevel=0.035)
    for dx in (-0.27, 0.27):
        part(s_asm, f"bench_insert{dx}", slab(V((dx, 0.401, -1.06)),
                                              (0.20, 0.004, 0.16)),
             M["seat_insert"], bevel=0.003)
        part(s_asm, f"bench_back_insert{dx}",
             slab(V((dx, 0.66, -1.36)) + out * 0.05, (0.20, 0.17, 0.004),
                  axes=(RIGHT, back, out)), M["seat_insert"], bevel=0.003)
    part(s_asm, "bench_base", slab(V((0, 0.22, -1.10)), (0.50, 0.06, 0.19)),
         M["black"], levels=0)
    # The gear lever and the transfer case's beside it, and the
    # handbrake, on the tunnel.
    for dx, h, name in ((0.0, 0.48, "gear"), (-0.07, 0.40, "transfer")):
        part(s_asm, f"{name}_boot", blob(V((dx, 0.26, 0.10)),
                                         (0.04, 0.025, 0.04), 10, 5),
             M["rubber"])
        part(s_asm, f"{name}_lever", tube([V((dx, 0.26, 0.10)),
                                           V((dx, h, 0.04))], 0.009,
                                          sides=6), M["steel"], levels=0)
        part(s_asm, f"{name}_knob", blob(V((dx, h + 0.015, 0.04)),
                                         (0.022, 0.022, 0.022), 10, 6),
             M["black"])
    part(s_asm, "handbrake", tube([V((0.05, 0.26, -0.02)),
                                   V((0.05, 0.32, -0.20))], 0.012,
                                  sides=6), M["black"], levels=0)
    # Clutch, brake, and accelerator, and the passenger's footrest.
    down = (UP - FORWARD * 0.6).normalized()
    face = (FORWARD + UP * 0.6).normalized()
    for dx, w in ((0.10, 0.035), (0.0, 0.035), (-0.10, 0.022)):
        x = SEAT + dx
        part(s_asm, f"pedal{dx}", slab(V((x, 0.23, 0.385)),
                                       (w, 0.035, 0.006),
                                       axes=(RIGHT, down, face)),
             M["rubber"], levels=0, bevel=0.003)
        part(s_asm, f"pedal_arm{dx}", tube([V((x, 0.25, 0.39)),
                                            V((x, 0.52, 0.43))], 0.008,
                                           sides=6), M["black"], levels=0)
    part(s_asm, "footrest", slab(V((-SEAT, 0.20, 0.40)), (0.16, 0.012, 0.05),
                                 axes=(RIGHT, down, face)), M["rubber"],
         levels=0, bevel=0.004)


def steering(coll):
    """The wheel turns about its column; the column itself stays."""
    column = assembly("column", coll, V((0, 0, 0)), mesh="column")
    part(column, "shaft", tube([STEERING_WHEEL + COLUMN * 0.02,
                                STEERING_WHEEL + COLUMN * 0.36], 0.020,
                               sides=8), M["black"], levels=0)
    part(column, "shroud", loft([(STEERING_WHEEL + COLUMN * 0.06, 0.035,
                                  0.035),
                                 (STEERING_WHEEL + COLUMN * 0.18, 0.04,
                                  0.04)], RIGHT, sides=10), M["trim"])

    w = assembly("steering_wheel", coll, STEERING_WHEEL,
                 mesh="steering_wheel", point="steering_hub")
    o = V((0, 0, 0))
    radius = STEERING_RADIUS
    part(w, "rim", torus(o, COLUMN, RIGHT, radius, (0.016, 0.016), 32, 8),
         M["black"])
    down = RIGHT.cross(COLUMN).normalized()
    spokes = []
    for a in (0, 180, 90):
        t = math.radians(a)
        d = RIGHT * math.cos(t) + down * math.sin(t)
        spokes.append(tube([COLUMN * 0.03 + d * 0.04, d * (radius - 0.008)],
                           0.009, sides=6))
    part(w, "spokes", merge(*spokes), M["steel"], levels=0)
    part(w, "boss", loft([(COLUMN * 0.05, 0.045, 0.045),
                          (COLUMN * 0.0, 0.048, 0.048),
                          (COLUMN * -0.01, 0.03, 0.03)], RIGHT, sides=16),
         M["trim"])
    part(w, "horn", loft([(COLUMN * -0.01, 0.024, 0.024),
                          (COLUMN * -0.014, 0.020, 0.020)], RIGHT,
                         sides=16), M["red"], levels=0)

    assembly("steering_column", coll, STEERING_WHEEL + COLUMN,
             point="steering_column")
    assembly("grip_left", coll, STEERING_WHEEL + RIGHT * radius,
             point="grip_left")
    assembly("grip_right", coll, STEERING_WHEEL - RIGHT * radius,
             point="grip_right")


if __name__ == "__main__":
    build()
