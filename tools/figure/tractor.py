"""Builds models/tractor.blend: a little red farm tractor of the old kind.

    Blender -b --factory-startup --python tools/figure/tractor.py

The tractor is authored life size in the game's frame -- x to the
driver's left, y up, z forward -- with its origin on the centre line,
midway between the axles and level with the ground it stands on (its
wheels are not the same size, so no axle height would do); heights here
are heights above the ground. Its assemblies are the body, one rear
wheel and one front wheel (the game draws each twice, turned about for
the left-hand side), the steering wheel, which turns about its column,
the column, and the hitch; tools/figure/export_model.py writes each in
its empty's own frame, and the empties marked as points -- the four
axles, the seat, the pedals, the steering wheel's hub, a point down its
column, and its rim where the hands hold it, the exhaust's mouth, and
the headlamps -- as model-space locations the game places wheels and the
driver by. moppe/mov/tractor.hh agrees with them.

It is open, red tinwork over grey iron, on cream wheels. The sheet metal
is lofted from cross-sections taken every two centimetres, as the cars'
is (tools/figure/bodywork.py): the fuel tank, the bonnet over the engine
and the grille shell round the radiator are one run of sections, each a
ring whose runs -- the rolled lip under the side panels, the panels, the
crisp swage where they turn into the rounded top -- are bands of their
own, and the gaps between the three pieces, the louvres, and the cream
stripe along the top are bands of the skin itself. The mudguards are
lofted along the wheels' arcs, crowned, with a rolled bead at the outer
edge. Under the tin is the engine (block, sump, head, injection pump,
filters, dynamo and starter, the fan belt), the bell housing, gearbox,
and rear axle housing with its trumpets, the front axle swinging from
its bolster, and behind the seat the hydraulic lift. The pan seat rides
a cantilever leaf spring with a coil under its back. The tyres are
lathed, the rear ones under staggered angled bars, the front ones
ribbed, on lathed rims with dished centres.

Rebuilding discards hand edits to the .blend.
"""

import math
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(__file__))
from shapes import (V, RIGHT, UP, FORWARD, assembly, blob,  # noqa: E402
                    finest, loft, merge, part, slab, torus, tube)
from bodywork import (M, Shell, body_loft, end_samples,  # noqa: E402
                      inset, lathe, loop_tube, make_material, mirrored,
                      prism, rounded_rect, samples, smoothstep, sweep)

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "models", "tractor.blend")

# Key dimensions, metres; moppe/mov/tractor.hh agrees.
REAR_RADIUS = 0.66
REAR_TRACK = 0.76    # the centre line to a rear wheel's centre
REAR_AXLE = -0.80    # the origin to the rear axle, along z
REAR_WIDTH = 0.17    # half a rear tyre's width
FRONT_RADIUS = 0.37
FRONT_TRACK = 0.66
FRONT_AXLE = 1.10
FRONT_WIDTH = 0.08

SEAT = V((0, 1.16, -1.00))
STEERING_WHEEL = V((0, 1.62, -0.50))
COLUMN = (V((0, 1.22, 0.06)) - STEERING_WHEEL).normalized()
WHEEL_RIM = 0.20     # the steering wheel's radius
EXHAUST = V((-0.17, 2.06, 0.92))
HITCH_PIN = V((0, 0.47, -1.42))   # the drawbar's pin, as the trailer's

# The tinwork, along z: the dash, the tank's front, the grille shell's
# back edge, and the nose; and the bonnet's and the shell's lower edges.
Z_DASH = -0.12
Z_TANK = 0.30
Z_GRILLE = 1.24
Z_NOSE = 1.44
H_BONNET = 0.93
H_SHELL = 0.70
LOUVRE = (1.005, 1.135)            # the louvres' bottom and top
LOUVRES = [0.90 + 0.05 * i for i in range(6)]
FINE = finest(8.5)   # panel gaps and lines, seen from 8.5 m
GAP = 0.022          # the louvres' and the grille's slots

# The mudguards: the inner skirt and outer bead, across, and the radius
# of the crown's underside; the arc they run, from the front.
GUARD_IN = REAR_TRACK - REAR_WIDTH - 0.05
GUARD_OUT = REAR_TRACK + REAR_WIDTH + 0.04
GUARD_R = 0.70
GUARD_ARC = (0.30, 2.85)

# Materials: a display-referred colour and the rest of a Principled BSDF:
# old enamel on the sheet metal and the wheels, still with some shine,
# cast iron under it, a painted pan seat, a glazed dial, and rubber; the
# lamps' lenses let light through and the game draws them unlit. The
# retroreflective film of the slow-vehicle sign has a sheen, as the
# customizer's repaint passes over cloth.
MATERIALS = {
    "paint": dict(colour=(0.74, 0.10, 0.07), roughness=0.42, coat=0.35),
    "paint_dark": dict(colour=(0.48, 0.06, 0.05), roughness=0.48,
                       coat=0.25),
    # A gap between panels at the chase camera's distance is the shadow
    # in the groove more than the gap itself: the red, darkened.
    "seam": dict(colour=(0.26, 0.045, 0.035), roughness=0.9),
    "iron": dict(colour=(0.30, 0.31, 0.32), metallic=0.6, roughness=0.7),
    "iron_dark": dict(colour=(0.18, 0.18, 0.19), metallic=0.5,
                      roughness=0.75),
    "cream": dict(colour=(0.90, 0.84, 0.64), roughness=0.42, coat=0.3),
    "black": dict(colour=(0.06, 0.06, 0.07), roughness=0.6),
    "tire": dict(colour=(0.07, 0.07, 0.07), roughness=0.92),
    "rubber": dict(colour=(0.045, 0.045, 0.05), roughness=0.85),
    "steel": dict(colour=(0.58, 0.60, 0.62), metallic=0.85,
                  roughness=0.32),
    "chrome": dict(colour=(0.82, 0.83, 0.85), metallic=1.0,
                   roughness=0.12),
    "seat": dict(colour=(0.10, 0.10, 0.11), metallic=0.2, roughness=0.45,
                 coat=0.2),
    "grille": dict(colour=(0.70, 0.70, 0.66), metallic=0.75,
                   roughness=0.35),
    "dial": dict(colour=(0.82, 0.84, 0.78), roughness=0.08, coat=1.0),
    "glass": dict(colour=(0.55, 0.50, 0.38), roughness=0.05,
                  transmission=0.6),
    "lens": dict(colour=(1.0, 0.95, 0.72), roughness=0.05,
                 transmission=0.6, emission=0.6, unlit=True),
    "tail_light": dict(colour=(1.0, 0.20, 0.12), roughness=0.1,
                       transmission=0.5, emission=0.6, unlit=True),
    "amber": dict(colour=(1.0, 0.55, 0.10), roughness=0.1,
                  transmission=0.5, emission=0.6, unlit=True),
    "reflector": dict(colour=(0.96, 0.36, 0.10), roughness=0.3,
                      sheen=0.3),
    "reflector_red": dict(colour=(0.78, 0.06, 0.05), roughness=0.3,
                          sheen=0.3),
}


# Shape helpers.

def rounding(d, r):
    """How far a section `d` from an end rounded over `r` is drawn in."""
    if r <= 0 or d >= r:
        return 0.0
    d = max(0.0, d)
    return r - math.sqrt(r * r - (r - d) ** 2)


def rr(x0, x1, h0, h1, r, n=4):
    """A rounded rectangle's ring, (x, h) pairs."""
    return rounded_rect(x0, x1, h0, h1, r, n)


def circle(r, n=16, cx=0.0, cy=0.0):
    return [(cx + r * math.cos(2 * math.pi * i / n),
             cy + r * math.sin(2 * math.pi * i / n)) for i in range(n)]


def rblock(shell, z0, z1, ring, mat, ends=(0.02, 0.02), step=0.04,
           warp=None, extra=()):
    """The ring (or `ring(z)`) lofted from z0 to z1, its ends rounded
    over `ends`: a casting, a tank, a housing."""
    r0, r1 = ends
    more = list(extra)
    if r0:
        more += end_samples(z0, r0, -1, 6)
    if r1:
        more += end_samples(z1, r1, 1, 6)
    zs = samples(z0, z1, step, more)

    def ring_at(z):
        pts = ring(z) if callable(ring) else ring
        d = rounding(z - z0, r0) + rounding(z1 - z, r1)
        return inset(pts, d) if d > 1e-6 else pts

    n = len(ring_at(zs[0]))
    body_loft(shell, zs, ring_at, ["s"] * n, lambda tag, z: mat, 0.0,
              caps=(mat, mat), warp=warp)


def along_x(y, z, sign=1):
    """A warp laying a loft along x through (y, z): its rings' x becomes
    z, and its z becomes x (times `sign`)."""
    return lambda p: V((sign * p.z, y + p.y, z + p.x))


def obox(shell, centre, axes, half, mat):
    """A box about `centre` along the three `axes`."""
    start = shell.mark()
    a, b, c = (ax * h for ax, h in zip(axes, half))
    pts = [centre + a * i + b * j + c * k
           for k in (-1, 1) for j in (-1, 1) for i in (-1, 1)]
    for f in ((0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6),
              (0, 2, 6, 4), (1, 5, 7, 3)):
        shell.polygon([pts[i] for i in f], mat)
    shell.orient_closed(start)


def flat(shell, points, mat, toward):
    start = shell.mark()
    shell.polygon(points, mat)
    shell.orient(start, lambda c: toward)


def revolve(shell, loop, mat, segments, axis_out=-RIGHT):
    """Lathes the closed outline `loop`, (radius, outward) pairs, into a
    solid about the axle."""
    start = shell.mark()
    lathe(shell, list(loop) + [loop[0]], mat, segments, axis_out)
    shell.orient_closed(start)


def disc(asm, name, centre, axis, r, depth, mat, sides=16):
    """A round boss `depth` thick standing out of a face along `axis`."""
    part(asm, name, loft([(centre, r, r), (centre + axis * depth, r, r),
                          (centre + axis * (depth * 1.4), r * 0.8,
                           r * 0.8)],
                         UP if abs(axis.dot(UP)) < 0.9 else RIGHT,
                         sides=sides), M[mat], levels=0)


def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    coll = bpy.data.collections.new("tractor")
    scene.collection.children.link(coll)
    for name, spec in MATERIALS.items():
        M[name] = make_material(name, **spec)

    wheels(coll)
    b = assembly("body", coll, V((0, 0, 0)), mesh="body")
    shell = Shell()
    tinwork(shell, b)
    grille_and_lamps(shell, b)
    dash(shell, b)
    engine(shell, b)
    front_axle(shell, b)
    transmission(shell, b)
    mudguards(shell, b)
    platform(shell, b)
    seat(shell, b)
    shell.build(b, "body_shell")
    hitch(coll)
    steering(coll)

    assembly("seat_driver", coll, SEAT, point="seat_driver")
    for s, tag in ((1, "left"), (-1, "right")):
        assembly(f"pedal_{tag}", coll, V((0.37 * s, 0.68, -0.40)),
                 point=f"pedal_{tag}")
        assembly(f"headlight_{tag}", coll, V((0.33 * s, 1.10, 1.30)),
                 point=f"headlight_{tag}")
    assembly("exhaust", coll, EXHAUST, point="exhaust")

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=OUT, compress=True)
    print(f"wrote {OUT}: {len(coll.objects)} objects")


# The wheels, each about its axle (x) with its face toward -x.

OUT_X = -RIGHT


def wheel_point(r, a, t):
    """The point `r` from the axle, `a` outward, `t` round from the top
    toward the front."""
    return OUT_X * a + UP * (r * math.cos(t)) + FORWARD * (r * math.sin(t))


def carcass(shell, half, segments):
    """A tyre's casing lathed from its half profile, (radius, outward)
    pairs from the bead to the crown's middle, mirrored."""
    prof = [(r, -a) for r, a in half] + \
        [(r, a) for r, a in reversed(half[:-1])]
    start = shell.mark()
    lathe(shell, prof, "tire", segments)
    core = (half[0][0] + half[-1][0]) / 2

    def outward(c):
        radial = c - OUT_X * c.dot(OUT_X)
        return c - radial.normalized() * core

    shell.orient(start, outward)


def interpolate(table, x):
    for (x0, y0), (x1, y1) in zip(table, table[1:]):
        if x0 >= x >= x1 or x0 <= x <= x1:
            t = (x - x0) / (x1 - x0) if x1 != x0 else 0.0
            return y0 + (y1 - y0) * t
    return table[-1][1] if abs(x - table[-1][0]) < abs(x - table[0][0]) \
        else table[0][1]


def rim_loop(outer, thickness):
    """A rim's closed section: `outer`, the side the tyre sits on, then
    the metal's other side, `thickness` in toward the axle."""
    return list(outer) + [(r - thickness, a * 0.96)
                          for r, a in reversed(outer[1:-1])]


def rear_wheel(asm):
    """A 12.4-28 on a cream rim: the casing, its bars, the rim, the
    dished centre bolted to the rim's clamps, and the hub."""
    shell = Shell()
    # The casing, from the bead round the sidewall to the crown.
    half = [(0.372, 0.135), (0.385, 0.148), (0.41, 0.160), (0.45, 0.168),
            (0.50, 0.171), (0.545, 0.168), (0.58, 0.158), (0.604, 0.142),
            (0.617, 0.122), (0.623, 0.095), (0.626, 0.060), (0.627, 0.030),
            (0.627, 0.0)]
    carcass(shell, half, 96)
    crown = [(a, r) for r, a in half[6:]]
    # A raised rib round each sidewall.
    for side in (-1, 1):
        start = shell.mark()
        lathe(shell, [(0.47, side * 0.168), (0.475, side * 0.176),
                      (0.49, side * 0.177), (0.495, side * 0.170)],
              "tire", 96)
        shell.orient(start, lambda c, side=side: OUT_X * side)

    # The bars: from each shoulder in past the middle, leaning back from
    # the way the tyre rolls, the rows staggered by half a pitch.
    bars = 21
    pitch = 2 * math.pi / bars
    lean = 0.30
    steps = 8
    for k in range(bars):
        for side in (-1, 1):
            t0 = pitch * (k + (0.5 if side > 0 else 0.0))
            rows = []
            for i in range(steps + 1):
                u = i / steps
                a = side * (0.168 - 0.188 * u)
                t = t0 + lean * (u + 0.2 * u * (1 - u))
                base = interpolate(crown, abs(a)) - 0.004
                top = base + 0.040 - 0.008 * u
                wb, wt = 0.034 / base, 0.024 / top
                rows.append([wheel_point(base, a, t - wb),
                             wheel_point(base, a, t + wb),
                             wheel_point(top, a, t + wt),
                             wheel_point(top, a, t - wt)])
            start = shell.mark()
            shell.grid(rows, "tire", wrap=True, smooth=False)
            shell.polygon(rows[0], "tire")
            shell.polygon(rows[-1], "tire")
            shell.orient_closed(start)

    # The rim: its flanges rolled outward, the bead seats and the well.
    rim = [(0.380, 0.160), (0.392, 0.150), (0.390, 0.140), (0.372, 0.134),
           (0.358, 0.128), (0.356, 0.060), (0.338, 0.045), (0.338, -0.045),
           (0.356, -0.060), (0.358, -0.128), (0.372, -0.134),
           (0.390, -0.140), (0.392, -0.150), (0.380, -0.160)]
    revolve(shell, rim_loop(rim, 0.008), "cream", 96)
    # The centre, dished outward to the hub, and its clamps to the rim.
    centre = [(0.334, 0.004), (0.300, 0.006), (0.272, 0.018),
              (0.215, 0.074), (0.190, 0.086), (0.150, 0.094),
              (0.128, 0.096), (0.128, 0.086), (0.150, 0.084),
              (0.185, 0.075), (0.210, 0.062), (0.265, 0.006),
              (0.295, -0.006), (0.334, -0.006)]
    revolve(shell, centre, "cream", 72)
    # A pressed ring round the dish.
    start = shell.mark()
    lathe(shell, [(0.255, 0.032), (0.248, 0.044), (0.238, 0.050),
                  (0.230, 0.050)], "cream", 72)
    shell.orient(start, lambda c: OUT_X)
    for k in range(8):
        t = 2 * math.pi * (k + 0.5) / 8
        radial = UP * math.cos(t) + FORWARD * math.sin(t)
        along = OUT_X.cross(radial)
        c = radial * 0.318 + OUT_X * 0.012
        obox(shell, c, (radial, along, OUT_X), (0.026, 0.040, 0.016),
             "cream")
        for d in (-0.022, 0.022):
            p = c + along * d + OUT_X * 0.016
            part(asm, f"clamp_bolt{k}{d}",
                 loft([(p, 0.011, 0.011), (p + OUT_X * 0.012, 0.011,
                                           0.011),
                       (p + OUT_X * 0.016, 0.007, 0.007)], radial,
                      sides=6), M["steel"], levels=0)
    # The hub: the half-shaft's flange, the boss, and its cap.
    hub = [(0.0, -0.17), (0.075, -0.17), (0.085, -0.10), (0.120, 0.090),
           (0.125, 0.104), (0.098, 0.112), (0.090, 0.170), (0.072, 0.200),
           (0.050, 0.215), (0.0, 0.218)]
    revolve(shell, hub, "iron", 36)
    for k in range(8):
        t = 2 * math.pi * k / 8
        c = OUT_X * 0.110 + UP * (0.110 * math.cos(t)) + \
            FORWARD * (0.110 * math.sin(t))
        part(asm, f"nut{k}", loft([(c, 0.014, 0.014),
                                   (c + OUT_X * 0.014, 0.014, 0.014),
                                   (c + OUT_X * 0.020, 0.009, 0.009)],
                                  UP, sides=6), M["steel"], levels=0)
    # The valve, through the rim's well.
    v = UP * 0.345 + OUT_X * 0.03
    part(asm, "valve", tube([v, v + UP * 0.02 + OUT_X * 0.03], 0.007,
                            sides=6), M["black"], levels=0)
    shell.build(asm, "rear_wheel_parts")


def front_wheel(asm):
    """A ribbed 6.00-16 on a cream disc wheel with an iron cap."""
    shell = Shell()
    half = [(0.212, 0.068), (0.225, 0.076), (0.250, 0.082), (0.280, 0.084),
            (0.310, 0.080), (0.335, 0.070), (0.352, 0.056), (0.362, 0.042),
            (0.368, 0.040), (0.371, 0.034), (0.371, 0.025), (0.358, 0.021),
            (0.358, 0.011), (0.371, 0.008), (0.371, 0.0)]
    carcass(shell, half, 72)
    rim = [(0.214, 0.075), (0.222, 0.069), (0.218, 0.062), (0.206, 0.060),
           (0.204, 0.045), (0.193, 0.036), (0.193, -0.036), (0.204, -0.045),
           (0.206, -0.060), (0.218, -0.062), (0.222, -0.069),
           (0.214, -0.075)]
    revolve(shell, rim_loop(rim, 0.007), "cream", 72)
    centre = [(0.192, 0.004), (0.160, 0.010), (0.110, 0.046),
              (0.075, 0.058), (0.058, 0.060), (0.058, 0.052),
              (0.075, 0.050), (0.105, 0.038), (0.155, 0.000),
              (0.192, -0.004)]
    revolve(shell, centre, "cream", 48)
    cap = [(0.0, 0.0), (0.060, 0.0), (0.062, 0.062), (0.056, 0.080),
           (0.044, 0.098), (0.024, 0.108), (0.0, 0.110)]
    revolve(shell, cap, "iron", 24)
    for k in range(6):
        t = 2 * math.pi * k / 6
        c = OUT_X * 0.056 + UP * (0.082 * math.cos(t)) + \
            FORWARD * (0.082 * math.sin(t))
        part(asm, f"nut{k}", loft([(c, 0.012, 0.012),
                                   (c + OUT_X * 0.012, 0.012, 0.012),
                                   (c + OUT_X * 0.017, 0.008, 0.008)],
                                  UP, sides=6), M["steel"], levels=0)
    nipple = OUT_X * 0.110
    part(asm, "grease_nipple", loft([(nipple, 0.010, 0.010),
                                     (nipple + OUT_X * 0.016, 0.008,
                                      0.008)], UP, sides=6),
         M["steel"], levels=0)
    v = UP * 0.20 + OUT_X * 0.02
    part(asm, "valve", tube([v, v + UP * 0.015 + OUT_X * 0.025], 0.006,
                            sides=6), M["black"], levels=0)
    shell.build(asm, "front_wheel_parts")


def wheels(coll):
    """The right-hand wheels export; the left-hand ones only display
    them."""
    pairs = (("rear_wheel", rear_wheel, REAR_TRACK, REAR_RADIUS, REAR_AXLE,
              "r"),
             ("front_wheel", front_wheel, FRONT_TRACK, FRONT_RADIUS,
              FRONT_AXLE, "f"))
    for name, make, track, radius, z, tag in pairs:
        first = assembly(name, coll, V((-track, radius, z)), mesh=name,
                         point=f"wheel_{tag}r")
        make(first)
        other = assembly(f"{name}_l", coll, V((track, radius, z)),
                         point=f"wheel_{tag}l")
        other.rotation_euler = (0, 0, math.pi)
        for child in first.children:
            dup = child.copy()
            coll.objects.link(dup)
            dup.parent = other


# The tinwork: the fuel tank, the bonnet and the grille shell, lofted as
# one; each a little proud of the next, with a gap between.

def tank_step(z):
    return 1.0 - smoothstep(Z_TANK - 0.006, Z_TANK, z)


def shell_step(z):
    return smoothstep(Z_GRILLE, Z_GRILLE + 0.006, z)


def bonnet_w(z):
    t = (z - Z_DASH) / (Z_NOSE - Z_DASH)
    return 0.266 - 0.016 * t + 0.006 * tank_step(z) + 0.008 * shell_step(z)


def bonnet_top(z):
    t = (z - Z_DASH) / (Z_NOSE - Z_DASH)
    return 1.278 - 0.014 * t + 0.006 * tank_step(z) + 0.008 * shell_step(z)


def bonnet_bottom(z):
    return H_BONNET + (H_SHELL - H_BONNET) * \
        smoothstep(Z_GRILLE + 0.006, Z_GRILLE + 0.03, z)


def crease(z):
    """The swage where the side panels turn into the top."""
    return bonnet_top(z) - 0.095


def side_x(z, h):
    """The side panel's half-width at h: swelling a little between the
    lip and the swage."""
    lo = bonnet_bottom(z) + 0.020
    hc = crease(z)
    t = min(1.0, max(0.0, (h - lo) / (hc - lo)))
    return bonnet_w(z) + 0.005 * math.sin(math.pi * t)


def bonnet_half(z):
    w, ht, hb, hc = bonnet_w(z), bonnet_top(z), bonnet_bottom(z), crease(z)
    # The underside, and the lip rolled in under the panel.
    pts = [(0.0, hb + 0.014), (w - 0.030, hb + 0.014),
           (w - 0.014, hb + 0.002), (w - 0.004, hb + 0.006),
           (w, hb + 0.020)]
    mid = (LOUVRE[1] + hc) / 2
    for h in (0.975, LOUVRE[0], 1.04, 1.07, 1.10, LOUVRE[1], mid, hc):
        pts.append((side_x(z, h), h))
    # The swage leans in at once, then the shoulder rounds over.
    pts += [(w - 0.006, hc + 0.018), (w - 0.016, hc + 0.040),
            (w - 0.032, hc + 0.060), (w - 0.055, hc + 0.077),
            (w - 0.085, hc + 0.088), (w - 0.12, hc + 0.093)]
    pts += [((w - 0.12) * k, ht - 0.002 * k * k) for k in (0.75, 0.5, 0.25)]
    pts += [(0.025, ht), (0.0, ht)]
    return pts


BONNET_TAGS = (["under"] + ["lip"] * 3 + ["side_lo"] * 2 +
               ["side_mid"] * 4 + ["side_hi"] * 2 + ["shoulder"] * 6 +
               ["top"] * 4 + ["stripe"])
SKIN = ("lip", "side_lo", "side_mid", "side_hi", "shoulder", "top",
        "stripe")
NOSE_ROUND = 0.045


def top_h(x, z):
    """The tinwork's top surface at x."""
    pts = bonnet_half(z)[12:]
    return interpolate(pts, abs(x))


def tinwork(shell, b):
    def paint(tag, z):
        if tag in SKIN and (Z_TANK < z < Z_TANK + FINE or
                            Z_GRILLE - FINE < z < Z_GRILLE):
            return "seam"
        if tag == "side_mid" and any(abs(z - c) < GAP / 2
                                     for c in LOUVRES):
            return "seam"
        if tag == "stripe" and Z_TANK + 0.05 < z < Z_GRILLE - 0.05:
            return "cream"
        return "paint"

    extra = [Z_TANK - 0.006, Z_TANK - 0.003, Z_TANK, Z_TANK + FINE,
             Z_TANK + 0.05, Z_GRILLE - 0.05, Z_GRILLE - FINE, Z_GRILLE,
             Z_GRILLE + 0.003, Z_GRILLE + 0.006]
    extra += [Z_GRILLE + 0.006 + 0.024 * i / 8 for i in range(9)]
    for c in LOUVRES:
        extra += [c - GAP / 2, c + GAP / 2]
    extra += end_samples(Z_NOSE, NOSE_ROUND, 1, 10)
    zs = samples(Z_DASH, Z_NOSE, 0.02, extra)

    def ring(z):
        ring, _ = mirrored(bonnet_half(z), BONNET_TAGS)
        d = rounding(Z_NOSE - z, NOSE_ROUND)
        return inset(ring, d) if d > 0 else ring

    _, tags = mirrored(bonnet_half(0.0), BONNET_TAGS)
    body_loft(shell, zs, ring, tags, paint, 0.0, caps=("paint", "paint"))

    # The tank's filler, and the rubber boot where the column goes in.
    z = 0.14
    h = top_h(0.12, z)
    part(b, "filler_neck", loft([(V((0.12, h - 0.01, z)), 0.046, 0.046),
                                 (V((0.12, h + 0.02, z)), 0.046, 0.046)],
                                RIGHT, sides=16), M["steel"], levels=0)
    part(b, "filler_cap", loft([(V((0.12, h + 0.02, z)), 0.056, 0.056),
                                (V((0.12, h + 0.034, z)), 0.056, 0.056),
                                (V((0.12, h + 0.042, z)), 0.044, 0.044)],
                               RIGHT, sides=16), M["chrome"], levels=0)
    part(b, "filler_ear", slab(V((0.12, h + 0.046, z)),
                               (0.042, 0.008, 0.009)), M["chrome"],
         levels=0, bevel=0.003)
    part(b, "column_boot", loft([
        (STEERING_WHEEL + COLUMN * 0.50, 0.032, 0.032),
        (STEERING_WHEEL + COLUMN * 0.555, 0.040, 0.040),
        (STEERING_WHEEL + COLUMN * 0.60, 0.060, 0.060)], RIGHT, sides=12),
        M["rubber"])

    # The exhaust stack on the right, up from the manifold through the
    # bonnet, with its silencer; the air cleaner's pipe on the left.
    x, z = EXHAUST.x, EXHAUST.z
    h = top_h(x, z)
    part(b, "exhaust_collar", loft([(V((x, h - 0.012, z)), 0.064, 0.064),
                                    (V((x, h + 0.010, z)), 0.056, 0.056)],
                                   RIGHT, sides=16), M["iron_dark"],
         levels=0)
    part(b, "exhaust_pipe", tube([V((x, 0.97, z)), V((x, 1.42, z))], 0.042,
                                 sides=14), M["black"], levels=0)
    part(b, "silencer", loft([(V((x, 1.40, z)), 0.042, 0.042),
                              (V((x, 1.45, z)), 0.066, 0.066),
                              (V((x, 1.70, z)), 0.066, 0.066),
                              (V((x, 1.75, z)), 0.040, 0.040)],
                             RIGHT, sides=16), M["black"])
    for y in (1.47, 1.68):
        part(b, f"silencer_band{y}", torus(V((x, y, z)), UP, RIGHT, 0.066,
                                           (0.006, 0.010), 24, 4),
             M["iron_dark"], levels=0)
    part(b, "exhaust_top", tube([V((x, 1.74, z)), EXHAUST - UP * 0.012],
                                0.038, sides=14), M["black"], levels=0)
    part(b, "exhaust_lip", torus(EXHAUST - UP * 0.012, UP, RIGHT, 0.040,
                                 (0.006, 0.012), 24, 6), M["iron_dark"],
         levels=0)
    part(b, "exhaust_soot", loft([(EXHAUST - UP * 0.03, 0.035, 0.035),
                                  (EXHAUST - UP * 0.025, 0.035, 0.035)],
                                 RIGHT, sides=14), M["rubber"], levels=0)
    x, z = -EXHAUST.x, 0.72
    h = top_h(x, z)
    part(b, "air_collar", loft([(V((x, h - 0.012, z)), 0.058, 0.058),
                                (V((x, h + 0.010, z)), 0.050, 0.050)],
                               RIGHT, sides=16), M["iron_dark"], levels=0)
    part(b, "air_pipe", tube([V((x, h, z)), V((x, 1.50, z))], 0.038,
                             sides=14), M["paint_dark"], levels=0)
    part(b, "air_bowl", loft([(V((x, 1.49, z)), 0.040, 0.040),
                              (V((x, 1.52, z)), 0.074, 0.074),
                              (V((x, 1.60, z)), 0.074, 0.074),
                              (V((x, 1.63, z)), 0.052, 0.052)],
                             RIGHT, sides=16), M["steel"])
    part(b, "air_cap", loft([(V((x, 1.625, z)), 0.056, 0.056),
                             (V((x, 1.655, z)), 0.050, 0.050),
                             (V((x, 1.67, z)), 0.020, 0.020)],
                            RIGHT, sides=16), M["black"])


def opening_x(h, x_open, h0, h1, rc):
    """The half-width of the rounded grille opening at height h."""
    dy = max(0.0, h0 + rc - h, h - (h1 - rc))
    if dy <= 0:
        return x_open
    return x_open - rc + math.sqrt(max(0.0, rc * rc - dy * dy))


def grille_and_lamps(shell, b):
    zf = Z_NOSE
    x_open, h0, h1, rc = 0.150, 0.79, 1.165, 0.04
    outline = rr(-x_open, x_open, h0, h1, rc, 5)
    flat(shell, [V((x, h, zf + 0.003)) for x, h in outline], "black",
         FORWARD)
    part(b, "grille_frame", loop_tube(
        [V((x, h, zf + 0.004)) for x, h in
         rr(-x_open - 0.006, x_open + 0.006, h0 - 0.006, h1 + 0.006,
            rc + 0.006, 5)], 0.009, sides=6), M["grille"], levels=0)
    # The bars, wide enough to hold together at the chase camera.
    for i in range(9):
        h = h0 + 0.0355 + 0.0405 * i
        xe = min(opening_x(h - 0.009, x_open, h0, h1, rc),
                 opening_x(h + 0.009, x_open, h0, h1, rc)) - 0.004
        obox(shell, V((0, h, zf + 0.009)), (RIGHT, UP, FORWARD),
             (xe, 0.009, 0.006), "grille")
    obox(shell, V((0, (h0 + h1) / 2, zf + 0.012)), (RIGHT, UP, FORWARD),
         (0.019, (h1 - h0) / 2, 0.009), "paint")
    # The badge above, and the starting handle's hole below.
    face_top = bonnet_top(zf) - NOSE_ROUND
    obox(shell, V((0, (h1 + 0.006 + face_top) / 2, zf + 0.004)),
         (RIGHT, UP, FORWARD), (0.062, 0.014, 0.004), "cream")
    # The radiator's cap on top of the shell.
    z = 1.34
    h = top_h(0, z)
    part(b, "radiator_neck", loft([(V((0, h - 0.01, z)), 0.040, 0.040),
                                   (V((0, h + 0.018, z)), 0.040, 0.040)],
                                  RIGHT, sides=16), M["steel"], levels=0)
    part(b, "radiator_cap", loft([(V((0, h + 0.018, z)), 0.050, 0.050),
                                  (V((0, h + 0.030, z)), 0.050, 0.050),
                                  (V((0, h + 0.040, z)), 0.036, 0.036)],
                                 RIGHT, sides=16), M["chrome"], levels=0)

    for s in (1, -1):
        # A cream badge on each side of the shell.
        x = side_x(1.36, 0.90)
        obox(shell, V((s * (x + 0.003), 0.90, 1.355)), (RIGHT, UP, FORWARD),
             (0.004, 0.021, 0.052), "cream")
        # The headlamps, on stalks from the shell's sides.
        lamp = V((0.33 * s, 1.10, 1.30))
        part(b, f"lamp_bowl{s}", loft([
            (lamp - FORWARD * 0.085, 0.020, 0.020),
            (lamp - FORWARD * 0.070, 0.055, 0.055),
            (lamp - FORWARD * 0.040, 0.080, 0.080),
            (lamp + FORWARD * 0.005, 0.088, 0.088),
            (lamp + FORWARD * 0.012, 0.086, 0.086)], UP, sides=20),
            M["paint"])
        part(b, f"lamp_rim{s}", torus(lamp + FORWARD * 0.014, FORWARD, UP,
                                      0.083, (0.009, 0.007), 28, 6),
             M["chrome"], levels=0)
        part(b, f"lamp_lens{s}", loft([
            (lamp + FORWARD * 0.010, 0.077, 0.077),
            (lamp + FORWARD * 0.024, 0.066, 0.066),
            (lamp + FORWARD * 0.032, 0.040, 0.040),
            (lamp + FORWARD * 0.034, 0.004, 0.004)], UP, sides=20),
            M["lens"], levels=0)
        xs = side_x(1.27, 1.00)
        part(b, f"lamp_stalk{s}", tube([
            V((0.33 * s, 1.03, 1.255)), V((0.32 * s, 0.995, 1.27)),
            V((s * (xs + 0.02), 0.985, 1.28)), V((s * (xs - 0.01), 0.985,
                                                  1.28))], 0.016,
            sides=8), M["iron_dark"], levels=0)


def dash(shell, b):
    """The instruments on the tank's back, facing the driver."""
    z = Z_DASH - 0.004
    obox(shell, V((0, 1.125, z)), (RIGHT, UP, FORWARD),
         (0.17, 0.072, 0.004), "black")
    for x in (-0.085, 0.085):
        c = V((x, 1.14, z - 0.004))
        part(b, f"dial{x}", loft([(c, 0.045, 0.045),
                                   (c - FORWARD * 0.004, 0.045, 0.045)],
                                  UP, sides=20), M["dial"], levels=0)
        part(b, f"dial_ring{x}", torus(c - FORWARD * 0.005, FORWARD, UP,
                                        0.048, (0.009, 0.006), 24, 4),
             M["chrome"], levels=0)
    for x, mat in ((-0.03, "chrome"), (0.03, "black")):
        c = V((x, 1.08, z - 0.004))
        part(b, f"switch{x}", loft([(c, 0.014, 0.014),
                                     (c - FORWARD * 0.02, 0.012, 0.012)],
                                    UP, sides=10), M[mat], levels=0)
    # The steering box under the tank, and its drop arm.
    obox(shell, V((0.20, 0.885, 0.04)), (RIGHT, UP, FORWARD),
         (0.05, 0.045, 0.07), "iron")
    part(b, "drop_arm", tube([V((0.25, 0.88, 0.06)), V((0.27, 0.72, 0.08))],
                              0.016, sides=8), M["iron_dark"], levels=0)
    part(b, "drag_link", tube([V((0.27, 0.72, 0.08)), V((0.36, 0.62, 0.50)),
                               V((0.48, 0.48, 0.97))], 0.016, sides=8),
         M["iron_dark"], levels=0)


def hull(points):
    """The convex hull of 2D points, counter-clockwise."""
    pts = sorted(set(points))

    def cross(o, a, b):
        return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])

    lower, upper = [], []
    for p in pts:
        while len(lower) >= 2 and cross(lower[-2], lower[-1], p) <= 0:
            lower.pop()
        lower.append(p)
    for p in reversed(pts):
        while len(upper) >= 2 and cross(upper[-2], upper[-1], p) <= 0:
            upper.pop()
        upper.append(p)
    return lower[:-1] + upper[:-1]


def cylinder(b, name, a, c, r, mat, sides=16, lip=0.0):
    """A drum from a to c, its ends a little chamfered."""
    d = (c - a).normalized()
    ref = UP if abs(d.dot(UP)) < 0.9 else RIGHT
    ch = min(0.006, r * 0.2)
    part(b, name, loft([(a, r - ch, r - ch), (a + d * ch, r + lip, r + lip),
                        (c - d * ch, r + lip, r + lip), (c, r - ch, r - ch)],
                       ref, sides=sides), M[mat], levels=0)


def engine(shell, b):
    """A four-cylinder diesel: block, head and rocker cover, sump, timing
    cover with its belt, and what hangs on its sides."""
    rblock(shell, 0.02, 1.19, rr(-0.19, 0.19, 0.56, 0.84, 0.025), "iron",
           ends=(0.0, 0.015))
    rblock(shell, 0.05, 1.16, rr(-0.196, 0.196, 0.835, 0.905, 0.012),
           "iron_dark", ends=(0.01, 0.01))
    rblock(shell, 0.10, 1.10, rr(-0.15, 0.15, 0.90, 0.925, 0.01), "iron",
           ends=(0.02, 0.02))
    rblock(shell, 0.12, 1.10, rr(-0.165, 0.165, 0.445, 0.575, 0.035),
           "iron_dark", ends=(0.03, 0.03))
    for z in (0.20, 0.40, 0.60, 0.80, 1.00):
        obox(shell, V((0, 0.565, z)), (RIGHT, UP, FORWARD),
             (0.172, 0.012, 0.012), "iron_dark")
    part(b, "drain_plug", loft([(V((0, 0.452, 0.95)), 0.018, 0.018),
                                 (V((0, 0.435, 0.95)), 0.018, 0.018)],
                                RIGHT, sides=6), M["steel"], levels=0)
    for s in (-1, 1):
        for z in (0.22, 0.52, 0.82):
            disc(b, f"core_plug{s}{z}", V((s * 0.19, 0.70, z)), RIGHT * s,
                 0.032, 0.006, "iron_dark")
    part(b, "dipstick", tube([V((-0.19, 0.60, 0.70)), V((-0.215, 0.66, 0.70)),
                              V((-0.215, 0.80, 0.68))], 0.007, sides=6),
         M["steel"], levels=0)
    # The bell housing's flange behind the block.
    rblock(shell, -0.03, 0.02, circle(0.205, 32, 0, 0.71), "iron_dark",
           ends=(0.0, 0.0))
    # The timing cover, and the belt round the crank, fan, and dynamo.
    rblock(shell, 1.19, 1.235, rr(-0.17, 0.17, 0.52, 0.86, 0.05), "iron",
           ends=(0.0, 0.012))
    zp = 1.235
    pulleys = ((0.0, 0.615, 0.072), (0.0, 0.80, 0.052), (0.19, 0.80, 0.040))
    for x, y, r in pulleys:
        cylinder(b, f"pulley{x}{y}", V((x, y, zp - 0.005)),
                 V((x, y, zp + 0.028)), r, "iron_dark", sides=20)
    ring = hull([(x + (r + 0.005) * math.cos(2 * math.pi * i / 24),
                  y + (r + 0.005) * math.sin(2 * math.pi * i / 24))
                 for x, y, r in pulleys for i in range(24)])
    part(b, "belt", loop_tube([V((x, y, zp + 0.012)) for x, y in ring],
                               0.009, sides=4), M["rubber"], levels=0)

    # The left side: the injection pump and its pipes, the fuel filter,
    # and the dynamo.
    rblock(shell, 0.30, 0.62, rr(0.19, 0.26, 0.64, 0.78, 0.015), "iron",
           ends=(0.01, 0.01))
    for i, z in enumerate((0.30, 0.55, 0.80, 1.05)):
        x = 0.222 - 0.006 * i
        y = 0.805 + 0.012 * i
        part(b, f"injector_pipe{i}", tube([
            V((x, 0.77, 0.40 + 0.05 * i)), V((x, y, 0.42 + 0.05 * i)),
            V((x, y, z - 0.03)), V((0.18, 0.875, z))], 0.0085, sides=6),
            M["steel"], levels=0)
    cylinder(b, "fuel_filter", V((0.235, 0.66, 0.74)), V((0.235, 0.80, 0.74)),
             0.042, "steel")
    part(b, "fuel_line", tube([V((0.235, 0.80, 0.74)), V((0.25, 0.84, 0.65)),
                               V((0.24, 0.80, 0.58))], 0.008, sides=6),
         M["black"], levels=0)
    cylinder(b, "dynamo", V((0.19, 0.80, 0.96)), V((0.19, 0.80, 1.20)),
             0.055, "black", sides=18)
    part(b, "dynamo_strap", tube([V((0.19, 0.745, 1.08)),
                                   V((0.17, 0.70, 1.08))], 0.012, sides=6),
         M["iron_dark"], levels=0)

    # The right side: the starter, the oil filter, and the exhaust
    # manifold leading up into the stack.
    cylinder(b, "starter", V((-0.20, 0.64, 0.04)), V((-0.20, 0.64, 0.30)),
             0.052, "black", sides=18)
    cylinder(b, "solenoid", V((-0.20, 0.70, 0.08)), V((-0.20, 0.70, 0.22)),
             0.026, "black", sides=12)
    cylinder(b, "oil_filter", V((-0.225, 0.62, 0.62)),
             V((-0.225, 0.76, 0.62)), 0.046, "cream", sides=18)
    part(b, "manifold", tube([V((-0.215, 0.85, 0.24)), V((-0.215, 0.85, 0.86)),
                              V((-0.19, 0.90, 0.92)), V((-0.17, 1.0, 0.92))],
                             0.028, sides=10), M["iron_dark"], levels=0)
    for z in (0.30, 0.55, 0.80):
        part(b, f"manifold_port{z}", tube([V((-0.19, 0.87, z)),
                                            V((-0.215, 0.85, z))], 0.022,
                                           sides=8), M["iron_dark"],
             levels=0)


def front_axle(shell, b):
    """The bolster under the radiator, the beam swinging from it, the
    king pins, the track rod, and the bumper bar."""
    rblock(shell, 0.96, 1.36, rr(-0.15, 0.15, 0.44, 0.70, 0.04), "iron",
           ends=(0.02, 0.03))
    rblock(shell, -0.52, 0.52, rr(-0.05, 0.05, -0.04, 0.04, 0.012), "iron",
           ends=(0.0, 0.0), warp=along_x(0.43, FRONT_AXLE))
    cylinder(b, "pivot", V((0, 0.45, FRONT_AXLE - 0.09)),
             V((0, 0.45, FRONT_AXLE + 0.09)), 0.05, "iron_dark")
    for s in (-1, 1):
        x = s * (FRONT_TRACK - 0.11)
        cylinder(b, f"kingpin{s}", V((x, 0.31, FRONT_AXLE)),
                 V((x, 0.49, FRONT_AXLE)), 0.036, "iron_dark")
        part(b, f"stub{s}", tube([V((x, FRONT_RADIUS, FRONT_AXLE)),
                                   V((s * 0.60, FRONT_RADIUS, FRONT_AXLE))],
                                  0.03, sides=10), M["iron_dark"], levels=0)
        part(b, f"steering_arm{s}", tube([V((x, 0.46, FRONT_AXLE)),
                                           V((s * 0.48, 0.46, 0.97))], 0.015,
                                          sides=6), M["iron_dark"],
             levels=0)
    part(b, "track_rod", tube([V((-0.48, 0.46, 0.97)), V((0.48, 0.46, 0.97))],
                               0.014, sides=8), M["iron_dark"], levels=0)
    rblock(shell, -0.30, 0.30, rr(-0.035, 0.035, -0.06, 0.06, 0.012),
           "iron_dark", ends=(0.02, 0.02), warp=along_x(0.58, 1.48))
    for s in (-1, 1):
        obox(shell, V((s * 0.11, 0.58, 1.40)), (RIGHT, UP, FORWARD),
             (0.02, 0.04, 0.06), "iron_dark")
    part(b, "tow_eye", torus(V((0, 0.50, 1.52)), RIGHT, UP, 0.035,
                              (0.012, 0.012), 16, 6), M["iron_dark"],
         levels=0)


def transmission(shell, b):
    """The gearbox, the rear axle's centre housing and its trumpets with
    the brake drums, and the lift housing on top."""
    rblock(shell, -0.62, -0.03, rr(-0.20, 0.20, 0.52, 0.90, 0.04), "iron",
           ends=(0.0, 0.02))
    for z in (-0.50, -0.38, -0.26, -0.14):
        for s in (-1, 1):
            obox(shell, V((s * 0.20, 0.71, z)), (RIGHT, UP, FORWARD),
                 (0.008, 0.16, 0.012), "iron")
    obox(shell, V((0, 0.905, -0.30)), (RIGHT, UP, FORWARD),
         (0.15, 0.008, 0.22), "iron_dark")
    rblock(shell, -0.30, 0.30, circle(0.25, 32), "iron",
           ends=(0.10, 0.10), warp=along_x(REAR_RADIUS, REAR_AXLE))
    rblock(shell, -1.17, -0.60, rr(-0.21, 0.21, 0.84, 1.00, 0.03), "iron",
           ends=(0.02, 0.02))
    obox(shell, V((0, 1.004, -0.88)), (RIGHT, UP, FORWARD),
         (0.17, 0.006, 0.22), "iron_dark")
    for s in (-1, 1):
        c = V((0, REAR_RADIUS, REAR_AXLE))
        part(b, f"trumpet{s}", loft([
            (c + RIGHT * s * 0.24, 0.17, 0.17),
            (c + RIGHT * s * 0.33, 0.115, 0.115),
            (c + RIGHT * s * 0.56, 0.088, 0.088),
            (c + RIGHT * s * 0.575, 0.12, 0.12),
            (c + RIGHT * s * 0.595, 0.12, 0.12)], UP, sides=20),
            M["iron"], levels=0)
        cylinder(b, f"brake{s}", c + RIGHT * s * 0.38, c + RIGHT * s * 0.47,
                 0.15, "iron_dark", sides=24)


def guard_section():
    """A mudguard's section, (across, radius) pairs: the flange turned
    down at the inner edge, the crowned top, and the roll at the outer
    edge, then back under it; and the tags of its segments."""
    R = GUARD_R
    top = [(GUARD_IN, R - 0.050), (GUARD_IN, R - 0.005),
           (GUARD_IN + 0.003, R + 0.012), (GUARD_IN + 0.012, R + 0.022),
           (GUARD_IN + 0.025, R + 0.027)]
    x0, x1 = GUARD_IN + 0.025, 0.92
    for i in range(1, 9):
        u = i / 8
        top.append((x0 + (x1 - x0) * u, R + 0.027 + 0.012 * math.sin(
            math.pi * u)))
    for a in (60, 30, 0, -30, -60):
        a = math.radians(a)
        top.append((x1 + 0.032 * math.cos(a), R - 0.005 + 0.032 *
                    math.sin(a)))
    under = []
    n = len(top)
    for i in range(n):
        p, q = V((*top[max(0, i - 1)], 0)), V((*top[min(n - 1, i + 1)], 0))
        t = (q - p).normalized()
        under.append((top[i][0] + t.y * 0.008, top[i][1] - t.x * 0.008))
    ring = top + list(reversed(under))
    tags = ["skin"] * (n - 1) + ["edge"] + ["under"] * (n - 1) + ["edge"]
    return ring, tags


def guard_point(s, x, r, t):
    return V((s * x, REAR_RADIUS + r * math.sin(t),
              REAR_AXLE + r * math.cos(t)))


def mudguards(shell, b):
    ring, tags = guard_section()
    t0, t1 = GUARD_ARC
    zs = samples(t0, t1, 0.03, end_samples(t0, 0.03, -1, 3) +
                 end_samples(t1, 0.03, 1, 3))
    for s in (-1, 1):
        body_loft(shell, zs, lambda t: ring, tags, lambda tag, t: "paint",
                  0.0, caps=("paint", "paint"),
                  warp=lambda p, s=s: guard_point(s, p.x, p.y, p.z))
        # The bead rolled along the outer edge.
        part(b, f"bead{s}", tube([guard_point(s, 0.948, GUARD_R - 0.034, t)
                                   for t in samples(t0, t1, 0.08)], 0.0095,
                                  sides=8), M["paint"], levels=0)
        # The skirt down to the platform, toward the seat.
        r = GUARD_R - 0.048
        arc = [(REAR_RADIUS + r * math.sin(t), REAR_AXLE + r * math.cos(t))
               for t in samples(t0, t1, 0.15)]
        skirt = arc + [(0.636, arc[-1][1]), (0.636, arc[0][1])]
        x = s * GUARD_IN
        part(b, f"skirt{s}", prism(skirt, x, x + s * 0.010), M["paint"],
             levels=0, bevel=0.003, smooth=False)
        # A grab handle along the guard's top, by the seat.
        hx = GUARD_IN + 0.06
        rail = [guard_point(s, hx, GUARD_R + 0.03, 1.40)]
        rail += [guard_point(s, hx, GUARD_R + 0.09, t)
                 for t in (1.50, 1.70, 1.90)]
        rail += [guard_point(s, hx, GUARD_R + 0.03, 2.00)]
        part(b, f"handle{s}", tube(rail, 0.012, sides=8), M["steel"],
             levels=0)
        # The rear lamps on the guards' backs: a stop and tail lamp under
        # an indicator.
        t = 2.55
        c = guard_point(s, 0.86, GUARD_R + 0.05, t) - FORWARD * 0.02
        obox(shell, c, (RIGHT, UP, FORWARD), (0.045, 0.06, 0.025),
             "paint_dark")
        obox(shell, c + V((0, -0.025, -0.026)), (RIGHT, UP, FORWARD),
             (0.036, 0.024, 0.004), "tail_light")
        obox(shell, c + V((0, 0.030, -0.026)), (RIGHT, UP, FORWARD),
             (0.036, 0.020, 0.004), "amber")
        part(b, f"lamp_bracket{s}", tube([
            c + V((0, 0, 0.02)), guard_point(s, 0.86, GUARD_R + 0.02, t - 0.03)],
            0.012, sides=6), M["iron_dark"], levels=0)


def triangle(shell, centre, size, mat, depth):
    """A flat triangle, point up, facing back (-z), `depth` thick."""
    start = shell.mark()
    h = size * math.sqrt(3) / 2
    pts = [centre + V((0, h * 2 / 3, 0)), centre + V((size / 2, -h / 3, 0)),
           centre + V((-size / 2, -h / 3, 0))]
    back = [p + FORWARD * depth for p in pts]
    shell.polygon(pts, mat)
    shell.polygon(back, mat)
    for i in range(3):
        j = (i + 1) % 3
        shell.polygon([pts[i], pts[j], back[j], back[i]], mat)
    shell.orient_closed(start)


def platform(shell, b):
    """The footplates, the pedals, the levers, and the slow-vehicle sign
    behind the seat."""
    for s in (-1, 1):
        x = s * 0.405
        obox(shell, V((x, 0.62, -0.28)), (RIGHT, UP, FORWARD),
             (0.125, 0.012, 0.36), "iron_dark")
        for i in range(9):
            obox(shell, V((x, 0.634, -0.58 + 0.075 * i)),
                 (RIGHT, UP, FORWARD), (0.105, 0.004, 0.012), "iron_dark")
        obox(shell, V((s * 0.525, 0.65, -0.28)), (RIGHT, UP, FORWARD),
             (0.006, 0.03, 0.36), "iron_dark")
        part(b, f"plate_bracket{s}", tube([V((s * 0.19, 0.60, -0.30)),
                                            V((s * 0.40, 0.60, -0.30))],
                                           0.02, sides=6), M["iron_dark"],
             levels=0)
    # The clutch on the left, the two brakes on the right.
    up = (UP - FORWARD * 0.6).normalized()
    for x in (0.31, -0.29, -0.36):
        sx = 0.20 if x > 0 else -0.20
        part(b, f"pedal_arm{x}", tube([V((sx, 0.70, -0.16)),
                                        V((x, 0.74, -0.06)),
                                        V((x, 0.79, -0.01))], 0.014,
                                       sides=6), M["iron_dark"], levels=0)
        part(b, f"pedal_pad{x}", slab(V((x, 0.80, 0.0)),
                                       (0.034, 0.04, 0.008),
                                       axes=(RIGHT, up, RIGHT.cross(up))),
             M["rubber"], levels=0, bevel=0.004)
    part(b, "brake_latch", tube([V((-0.29, 0.82, 0.0)),
                                  V((-0.36, 0.82, 0.0))], 0.006, sides=6),
         M["steel"], levels=0)
    # The gear lever between the knees, and the lift's lever by the seat
    # on its quadrant.
    part(b, "gear_boot", loft([(V((-0.06, 0.90, -0.45)), 0.05, 0.05),
                                (V((-0.065, 0.95, -0.46)), 0.025, 0.025)],
                               RIGHT, sides=10), M["rubber"])
    part(b, "gear_lever", tube([V((-0.065, 0.92, -0.46)),
                                 V((-0.10, 1.15, -0.52)),
                                 V((-0.15, 1.31, -0.60))], 0.012, sides=6),
         M["steel"], levels=0)
    part(b, "gear_knob", blob(V((-0.155, 1.33, -0.605)),
                               (0.03, 0.03, 0.03), 10, 6), M["black"])
    quad = V((0.215, 1.03, -0.80))
    part(b, "quadrant", torus(quad, RIGHT, UP, 0.14, (0.014, 0.004), 24, 4),
         M["iron_dark"], levels=0)
    part(b, "lift_lever", tube([quad, V((0.24, 1.22, -0.72))], 0.011,
                                sides=6), M["steel"], levels=0)
    part(b, "lift_knob", blob(V((0.242, 1.235, -0.715)),
                               (0.025, 0.025, 0.025), 10, 6), M["black"])
    # The slow-vehicle sign: fluorescent orange in a red border.
    c = V((0, 1.17, -1.33))
    triangle(shell, c, 0.36, "reflector_red", 0.008)
    triangle(shell, c - FORWARD * 0.002 + V((0, -0.008, 0)), 0.22,
             "reflector", 0.004)
    for s in (-1, 1):
        part(b, f"sign_post{s}", tube([V((s * 0.09, 0.99, -1.16)),
                                        V((s * 0.09, 1.08, -1.32))], 0.012,
                                       sides=6), M["iron_dark"], levels=0)


def seat(shell, b):
    """The pressed-steel pan seat, its back rising behind, on a leaf
    spring cantilevered from the gearbox and a coil under its back."""
    zc, half_len, w0 = SEAT.z - 0.02, 0.21, 0.225

    # Shaped after the ellipsoid is wound, so that the back's rise does
    # not turn its underside inward.
    pan = blob(V((0, 1.13, zc)), (w0, 0.028, half_len), 24, 10)
    for i, p in enumerate(pan.verts):
        k = p.x / w0
        lift = 0.045 * k ** 4 + 0.15 * max(
            0.0, (zc - 0.04 - p.z) / (half_len - 0.04)) ** 2
        pan.verts[i] = p + V((0, lift, 0))
    part(b, "seat_pan", pan, M["seat"], levels=1)
    obox(shell, V((0, 1.105, zc)), (RIGHT, UP, FORWARD),
         (0.06, 0.012, 0.11), "iron_dark")
    # The leaf spring, from its bracket on the gearbox up under the pan.
    for k, length in enumerate((1.0, 0.8, 0.6)):
        path = []
        for i in range(13):
            t = length * i / 12
            z = -0.42 + (zc + 0.06 + 0.42) * t
            h = 0.925 + 0.17 * t ** 1.6 - 0.010 * k
            path.append(V((0, h, z)))
        sweep(shell, path, [(-0.032, -0.0045), (0.032, -0.0045),
                            (0.032, 0.0045), (-0.032, 0.0045)], "steel")
    obox(shell, V((0, 0.92, -0.42)), (RIGHT, UP, FORWARD),
         (0.045, 0.02, 0.04), "iron_dark")
    # The coil under the back, on the lift housing.
    coil = []
    for i in range(65):
        t = i / 64
        a = 2 * math.pi * 4.5 * t
        coil.append(V((0.036 * math.cos(a), 1.005 + 0.09 * t,
                       zc - 0.13 + 0.036 * math.sin(a))))
    part(b, "coil", tube(coil, 0.0075, sides=6), M["black"], levels=0)


def hitch(coll):
    """The three-point linkage, the lift's arms, the power take-off, and
    the drawbar with its pin."""
    h = assembly("hitch", coll, V((0, 0, 0)), mesh="hitch")
    shell = Shell()
    back = HITCH_PIN.z
    y = HITCH_PIN.y - 0.04
    obox(shell, V((0, y, back)), (RIGHT, UP, FORWARD), (0.36, 0.018, 0.04),
         "iron_dark")
    obox(shell, V((0, y, (back - 0.98) / 2)), (RIGHT, UP, FORWARD),
         (0.045, 0.02, (0.98 + back) / -2 + 0.03), "iron_dark")
    cylinder(h, "pin", V((0, y - 0.03, back)), V((0, HITCH_PIN.y + 0.06,
                                                    back)),
             0.016, "steel", sides=10)
    part(h, "pin_head", loft([(V((0, HITCH_PIN.y + 0.06, back)), 0.026,
                                0.026),
                               (V((0, HITCH_PIN.y + 0.075, back)), 0.022,
                                0.022)], RIGHT, sides=12), M["steel"],
         levels=0)
    part(h, "pin_clip", torus(V((0.03, HITCH_PIN.y + 0.03, back)), FORWARD,
                               UP, 0.022, (0.004, 0.004), 12, 4),
         M["steel"], levels=0)
    for s in (-1, 1):
        end = V((s * 0.36, y, back))
        part(h, f"lower_link{s}", tube([V((s * 0.20, 0.52, REAR_AXLE - 0.08)),
                                         V((s * 0.33, y + 0.01,
                                            back + 0.04))], 0.028,
                                        sides=8), M["iron_dark"], levels=0)
        part(h, f"link_ball{s}", blob(end, (0.035, 0.035, 0.035), 10, 6),
             M["iron"])
        part(h, f"lift_arm{s}", tube([V((s * 0.15, 0.97, -1.10)),
                                       V((s * 0.20, 0.96, -1.30))], 0.022,
                                      sides=8), M["iron"], levels=0)
        part(h, f"lift_rod{s}", tube([V((s * 0.20, 0.96, -1.30)),
                                       V((s * 0.27, 0.71, -1.28)),
                                       V((s * 0.29, 0.48, -1.27))], 0.015,
                                      sides=6), M["iron_dark"], levels=0)
    cylinder(h, "cross_shaft", V((-0.20, 0.97, -1.10)),
             V((0.20, 0.97, -1.10)), 0.028, "iron", sides=12)
    part(h, "top_link", loft([(V((0, 0.93, -1.17)), 0.022, 0.022),
                               (V((0, 0.88, -1.27)), 0.022, 0.022),
                               (V((0, 0.865, -1.30)), 0.032, 0.032),
                               (V((0, 0.83, -1.37)), 0.032, 0.032),
                               (V((0, 0.82, -1.40)), 0.022, 0.022),
                               (V((0, 0.80, -1.45)), 0.022, 0.022)],
                              RIGHT, sides=10), M["iron"], levels=0)
    cylinder(h, "pto", V((0, 0.62, -1.05)), V((0, 0.62, -1.27)), 0.026,
             "steel", sides=12)
    part(h, "pto_shield", loft([(V((0, 0.62, -1.15)), 0.09, 0.09),
                                 (V((0, 0.62, -1.28)), 0.09, 0.09)],
                                UP, sides=12, turn=0.0), M["iron_dark"],
         levels=0)
    shell.build(h, "hitch_parts")


def steering(coll):
    """The wheel turns about its column; the column itself stays with the
    body."""
    column = assembly("column", coll, V((0, 0, 0)), mesh="column")
    part(column, "shaft", tube([STEERING_WHEEL + COLUMN * 0.03,
                                STEERING_WHEEL + COLUMN * 0.62], 0.024,
                               sides=12), M["iron_dark"], levels=0)
    part(column, "tube", loft([(STEERING_WHEEL + COLUMN * 0.12, 0.034, 0.034),
                               (STEERING_WHEEL + COLUMN * 0.56, 0.034,
                                0.034)], RIGHT, sides=14), M["iron_dark"],
         levels=0)
    # The hand throttle on its quadrant below the wheel.
    c = STEERING_WHEEL + COLUMN * 0.16
    side = RIGHT.cross(COLUMN).normalized()
    part(column, "throttle_quadrant", slab(c - RIGHT * 0.05,
                                            (0.035, 0.006, 0.03),
                                            axes=(RIGHT, side, COLUMN)),
         M["iron_dark"], levels=0, bevel=0.003)
    part(column, "throttle", tube([c - RIGHT * 0.05,
                                   c - RIGHT * 0.13 - side * 0.03], 0.008,
                                  sides=6), M["steel"], levels=0)

    w = assembly("steering_wheel", coll, STEERING_WHEEL,
                 mesh="steering_wheel", point="steering_hub")
    o = V((0, 0, 0))
    radius = WHEEL_RIM
    part(w, "rim", torus(o, COLUMN, RIGHT, radius, (0.018, 0.015), 40, 8),
         M["black"], levels=0)
    up = COLUMN.cross(RIGHT)
    spokes = []
    for k in range(3):
        a = 2 * math.pi * k / 3 + math.pi / 2
        d = RIGHT * math.cos(a) + up * math.sin(a)
        spokes.append(tube([COLUMN * 0.045 + d * 0.035,
                            COLUMN * 0.012 + d * (radius * 0.6),
                            d * (radius - 0.012)], 0.0095, sides=8))
    part(w, "spokes", merge(*spokes), M["steel"], levels=0)
    part(w, "boss", loft([(COLUMN * 0.07, 0.036, 0.036),
                          (COLUMN * 0.035, 0.044, 0.044),
                          (COLUMN * 0.005, 0.044, 0.044),
                          (COLUMN * -0.005, 0.034, 0.034)], RIGHT,
                         sides=16), M["black"], levels=0)
    part(w, "cap", loft([(COLUMN * -0.004, 0.026, 0.026),
                         (COLUMN * -0.010, 0.020, 0.020)], RIGHT, sides=16),
         M["cream"], levels=0)

    assembly("steering_column", coll, STEERING_WHEEL + COLUMN,
             point="steering_column")
    assembly("grip_left", coll, STEERING_WHEEL + RIGHT * radius,
             point="grip_left")
    assembly("grip_right", coll, STEERING_WHEEL - RIGHT * radius,
             point="grip_right")


if __name__ == "__main__":
    build()
