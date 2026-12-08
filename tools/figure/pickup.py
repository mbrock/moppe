"""Builds models/pickup.blend: a late-eighties body-on-frame 4x4 pickup
of the Toyota Hilux and Nissan King Cab kind, in two-tone blue, with a
chrome grille and bumpers, black bolted-on fender flares, tubular side
steps, an open bed with varnished timber side rails, and a black roll bar
behind the cab carrying two chrome spot lamps.

    build/blender-nix/bin/blender -b --factory-startup \\
      --python tools/figure/pickup.py

It is authored life size: 4.98 m over the bumpers, 1.78 m over the body
(1.92 m over the flares), a 2.96 m wheelbase, 1.89 m to the roof, on
31x10.5R15 all-terrain tyres. Its frame is the game's: x to the driver's
left, y up, z forward, the origin on the centre line midway between the
axles and at their height. Heights in this script are measured from the
ground, which lies a wheel radius below the origin; `P` places them.

The body is built as tools/figure/caddy.py builds the Caddy: lofted from
cross-sections taken every few centimetres along it. The nose (bonnet,
wings, the front wheel arches), the cab's tub (its doors, sills and
floor) and, apart from it behind a gap, the bed, whose section is a U --
its sides, the wheel housings standing in it, and its floor. Each section
is a ring of points whose runs -- the rolled lip under the sills and round
the arches, the break between the two blues, the shoulder crease under the
windows -- are kept apart so their edges stay crisp. The greenhouse is
planar: the windows lie in sides that lean in, the windscreen in one raked
plane, the roof is lofted between them, and the C-pillars and the cab's
back, with its window, are a solidified shell lofted round the cab in
plan. Panel gaps, the chrome strip between the blues, and the decals are
laid on the skin.

Assemblies, each exported in its empty's frame by
tools/figure/export_model.py: the body (with the frame, axles and
running gear under it, the bed's timber, the roll bar, and the cab's
interior); the glass; one wheel (the right front; the game draws it four
times, turned about for the left); the steering wheel, about its column;
the column; and the seats with the pedals. The empties marked as points
are the four axles, the seats (the cushion where the rider sits), the
pedals and the passenger's footrests, the steering wheel's hub, a point
down its column and its rim where the hands hold it, and the tow ball.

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
from bodywork import (M, Shell, arch_samples, box, clamp,  # noqa: E402
                      end_samples, inset, lathe, loop_tube, make_material,
                      mirrored, plate, prism, rounded_rect, samples,
                      smoothstep, sweep)
import bodywork  # noqa: E402

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "models", "pickup.blend")

# Key dimensions, metres; heights above the ground.
R = 0.40            # the wheel's radius, 31x10.5R15
AXLE = 1.48         # the origin to either axle
TRACK = 0.78        # the centre line to a wheel's centre
W = 0.89            # half the body's width, at the shoulder crease
Z_NOSE = 2.38       # the front of the body, before the bumper
Z_COWL = 0.96       # the windscreen's foot
Z_DOOR_F = 0.90     # the doors' front edge
Z_DOOR = -0.20      # the doors' back edge
Z_CAB = -0.44       # the back of the cab
Z_BED = -0.48       # the front of the bed, a gap behind the cab
Z_TAIL = -2.44      # the back of the bed
Z_HEADER = 0.56     # the windscreen's top
H_BELT = 1.16       # the window sills, and the bed's rails
H_TWO = 0.84        # where the darker blue below meets the lighter above
H_EAVE = 1.79       # where the roof meets the leaning sides
H_ROOF = 1.89
H_HEADER = 1.805
H_CAB_FLOOR = 0.64
H_CAB_UNDER = 0.50
H_BED = 0.76        # the bed's floor
H_BED_UNDER = 0.66
X_IN = 0.77         # the bed's inner walls, and the door cards
X_HOUSE = 0.60      # the inner faces of the rear wheel housings
XS0 = 0.81          # the leaning sides of the greenhouse at the sills
LEAN = 0.12         # ... and how far they lean in for each metre up
RC = 0.10           # the cab's back corners, in plan
SEAT = 0.40         # a seat's distance from the centre line
REGISTRATION = "KNG 486"
FINE = finest(8.4)  # panel gaps and pinstripes, seen from 8.4 m

FRONT_ARCH = (AXLE, 0.40, 0.47)     # centre, height of centre, radius
REAR_ARCH = (-AXLE, 0.40, 0.47)

STEERING_HUB = V((SEAT, 0.83, 0.54))
COLUMN = (V((SEAT, 0.56, 0.88)) - STEERING_HUB).normalized()
STEERING_RADIUS = 0.19


def P(x, h, z):
    """The model-space point `h` above the ground."""
    return V((x, h - R, z))


# Materials: a display-referred colour and the rest of a Principled BSDF.
# `unlit` marks surfaces the game draws at full brightness, like lamps.
MATERIALS = {
    # Two metallic blues under a clear coat: a light one above the
    # chrome strip, a deep one below it.
    "blue": dict(colour=(0.20, 0.42, 0.74), metallic=0.25, roughness=0.36,
                 coat=1.0),
    "blue_lower": dict(colour=(0.07, 0.17, 0.40), metallic=0.25,
                       roughness=0.38, coat=1.0),
    "black": dict(colour=(0.075, 0.075, 0.08), roughness=0.55),
    "flare": dict(colour=(0.06, 0.06, 0.065), roughness=0.75),
    "rubber": dict(colour=(0.045, 0.045, 0.05), roughness=0.85),
    # The shadow in a panel gap: the blue, nearly black.
    "seam": dict(colour=(0.05, 0.07, 0.11), roughness=0.9),
    "tyre": dict(colour=(0.075, 0.07, 0.07), roughness=0.92),
    "under": dict(colour=(0.10, 0.10, 0.10), roughness=0.9),
    "chassis": dict(colour=(0.08, 0.085, 0.09), metallic=0.3,
                    roughness=0.7),
    "bedliner": dict(colour=(0.095, 0.095, 0.10), roughness=0.92),
    "wood": dict(colour=(0.56, 0.34, 0.16), roughness=0.35, coat=0.8),
    "glass": dict(colour=(0.12, 0.16, 0.19), roughness=0.02,
                  transmission=1.0, ior=1.52, tint=(0.80, 0.88, 0.90)),
    "chrome": dict(colour=(0.85, 0.87, 0.89), metallic=1.0,
                   roughness=0.09),
    "mirror": dict(colour=(0.78, 0.80, 0.82), metallic=1.0,
                   roughness=0.02),
    "steel": dict(colour=(0.72, 0.73, 0.74), metallic=0.7,
                  roughness=0.35),
    "hub": dict(colour=(0.24, 0.24, 0.25), metallic=0.5, roughness=0.5),
    "drum": dict(colour=(0.20, 0.18, 0.16), metallic=0.6, roughness=0.75),
    "exhaust": dict(colour=(0.33, 0.29, 0.25), metallic=0.6,
                    roughness=0.7),
    "lens": dict(colour=(0.96, 0.95, 0.88), roughness=0.05,
                 transmission=0.6, emission=0.6, unlit=True),
    "amber": dict(colour=(1.0, 0.55, 0.10), roughness=0.1,
                  transmission=0.5, emission=0.6, unlit=True),
    "tail_light": dict(colour=(0.85, 0.10, 0.08), roughness=0.1,
                       transmission=0.5, emission=0.6, unlit=True),
    "tow_red": dict(colour=(0.70, 0.10, 0.08), roughness=0.4, coat=0.4),
    "decal": dict(colour=(0.93, 0.93, 0.90), roughness=0.4),
    "trim": dict(colour=(0.13, 0.12, 0.115), roughness=0.7),
    "dash": dict(colour=(0.09, 0.085, 0.085), roughness=0.6),
    "seat": dict(colour=(0.20, 0.18, 0.17), roughness=0.95, sheen=0.5),
    "seat_insert": dict(colour=(0.34, 0.30, 0.26), roughness=0.95,
                        sheen=0.6),
    "headliner": dict(colour=(0.72, 0.70, 0.64), roughness=0.9,
                      sheen=0.3),
    "mat": dict(colour=(0.06, 0.06, 0.06), roughness=0.9),
    "gauge": dict(colour=(0.03, 0.03, 0.035), roughness=0.1),
    "plate": dict(colour=(0.93, 0.93, 0.90), roughness=0.4),
    "ink": dict(colour=(0.04, 0.04, 0.04), roughness=0.5),
}


def body_loft(*args, **kwargs):
    return bodywork.body_loft(*args, ground=R, **kwargs)


def rounding(d, r):
    """How far a quarter round of radius r falls back, d into it."""
    d = min(r, max(0.0, d))
    return r - math.sqrt(r * r - d * d)


# Profiles of the body, as functions of the distance z along it.

def half_width(z):
    w = W
    if z > Z_NOSE - 0.06:
        w -= rounding(z - (Z_NOSE - 0.06), 0.06)
    if Z_CAB - 1e-6 <= z < Z_CAB + 0.03:
        w -= rounding(Z_CAB + 0.03 - z, 0.03)
    if Z_BED - 0.03 < z <= Z_BED + 1e-6:
        w -= rounding(z - (Z_BED - 0.03), 0.03)
    if z < Z_TAIL + 0.03:
        w -= rounding(Z_TAIL + 0.03 - z, 0.03)
    return w


def belt(z):
    """The top of the sides: the sills and rails, and forward of the
    windscreen the crest of the wings, falling a little to the nose."""
    if z <= Z_COWL:
        return H_BELT
    t = (z - Z_COWL) / (Z_NOSE - Z_COWL)
    return H_BELT - 0.05 * (0.7 * t + 0.3 * t * t)


def crease(z):
    """The shoulder crease, a hand under the windows."""
    return belt(z) - 0.085


def arch_top(z, arch):
    zc, hc, r = arch
    d = abs(z - zc)
    return hc + math.sqrt(r * r - d * d) if d < r else None


def sill(z):
    if z > AXLE:
        return 0.62
    if z < Z_CAB - 0.01:
        return 0.57
    return 0.50


def bottom(z):
    """The lower edge of the sides: the sills, and the arches over the
    wheels."""
    h = sill(z)
    for arch in (FRONT_ARCH, REAR_ARCH):
        top = arch_top(z, arch)
        if top is not None:
            h = max(h, top)
    return h


def ramp(z, zc, r1, r2):
    """1 within r1 of zc, falling smoothly to 0 at r2."""
    return 1.0 - smoothstep(r1, r2, abs(z - zc))


def front_well(z):
    return 0.33 * ramp(z, AXLE, 0.44, 0.50)


def rear_house(z):
    return 0.22 * ramp(z, -AXLE, 0.44, 0.50)


def outer(z):
    """The outer skin, bottom to top: the rolled lip under the sill (or
    round the arch), the lower panel in the deep blue to the strip, the
    panel above it swelling slightly to the crease, and above that the
    shoulder leaning in and rounding over."""
    w, hb, hc, ht = half_width(z), bottom(z), crease(z), belt(z)
    pts = [(w - 0.060, hb), (w - 0.040, hb + 0.004),
           (w - 0.027, hb + 0.013), (w - 0.020, hb + 0.028)]
    h0 = hb + 0.028
    h2 = max(H_TWO, h0 + 0.006)

    def panel(h):
        s = (h - h0) / (hc - h0)
        return w - 0.020 * (1 - s) ** 1.4

    for k in (1, 2):
        h = h0 + (h2 - h0) * k / 3
        pts.append((panel(h), h))
    for k in (0, 1, 2):
        h = h2 + (hc - h2) * k / 3
        pts.append((panel(h), h))
    h1 = ht - 0.016
    pts.append((w, hc))
    for s in (0.25, 0.5, 0.75, 1.0):
        pts.append((w - 0.005 * s - 0.010 * s ** 1.5, hc + (h1 - hc) * s))
    pts += [(w - 0.026, ht - 0.007), (w - 0.036, ht - 0.0015),
            (w - 0.064, ht)]
    return pts


OUTER_TAGS = ["lower"] * 6 + ["mid"] * 3 + ["upper"] * 8


def outer_paint(tag):
    return "blue_lower" if tag == "lower" else "blue"


def nose_half(z):
    w, ht = half_width(z), belt(z)
    well = 0.62 + front_well(z)
    under = [(0.0, 0.62), (0.59, 0.62), (0.59, well)]
    bonnet = [((w - 0.064) * k, ht + 0.015 * (1 - k * k))
              for k in (0.8, 0.6, 0.4, 0.2, 0.0)]
    return under + outer(z) + bonnet


NOSE_TAGS = ["under", "well", "well"] + OUTER_TAGS + ["bonnet"] * 4


def cab_half(z):
    ht = belt(z)
    under = [(0.0, H_CAB_UNDER), (0.70, H_CAB_UNDER)]
    rail = [(X_IN + 0.012, ht), (X_IN + 0.0035, ht - 0.0035),
            (X_IN, ht - 0.012)]
    inside = [(X_IN, H_CAB_FLOOR), (0.0, H_CAB_FLOOR)]
    return under + outer(z) + rail + inside


CAB_TAGS = ["under"] * 2 + OUTER_TAGS + ["rail", "rail", "inner", "floor"]


def bed_half(z):
    ht, hs = belt(z), rear_house(z)
    hu, hf = H_BED_UNDER, H_BED
    under = [(0.0, hu), (X_HOUSE + 0.03, hu), (X_HOUSE + 0.03, hu + hs)]
    rail = [(X_IN + 0.012, ht), (X_IN + 0.0035, ht - 0.0035),
            (X_IN, ht - 0.012)]
    inside = [(X_IN, hf + hs), (X_HOUSE, hf + hs), (X_HOUSE, hf), (0.0, hf)]
    return under + outer(z) + rail + inside


BED_TAGS = (["under", "well", "well"] + OUTER_TAGS +
            ["rail", "rail", "inner", "house_top", "house_wall", "floor"])


# The greenhouse.

def xs(h):
    """The leaning sides of the greenhouse, which hold the windows."""
    return XS0 - LEAN * (h - H_BELT)


SIDE_NORMAL = V((1, LEAN, 0)).normalized()
WS_SLOPE = (Z_COWL - Z_HEADER) / (H_HEADER - H_BELT)
WS_NORMAL = V((0, WS_SLOPE, 1)).normalized()


def zws(h):
    """The windscreen's plane."""
    return Z_COWL - (h - H_BELT) * WS_SLOPE


def zb(h):
    """The cab's back, leaning forward a little."""
    return Z_CAB + 0.04 * (h - H_BELT)


def skin_x(z, h):
    """The outer skin's x at height h, and its slope dx/dh."""
    prof = outer(z)
    for (x0, h0), (x1, h1) in zip(prof, prof[1:]):
        if h0 <= h <= h1 and h1 > h0:
            t = (h - h0) / (h1 - h0)
            return x0 + (x1 - x0) * t, (x1 - x0) / (h1 - h0)
    return prof[-1][0], 0.0


def skin_point(side, z, h, lift=0.0025):
    x, slope = skin_x(z, h)
    n = V((1, -slope, 0)).normalized()
    return P(side * (x + n.x * lift), h + n.y * lift, z)


def skin_strip(shell, side, path, width, mat, lift=0.0025):
    """A strip `width` wide along `path`, (z, h) pairs, laid on the
    outer skin: a panel gap, a pinstripe."""
    rows = []
    for i, (z, h) in enumerate(path):
        a = path[max(0, i - 1)]
        b = path[min(len(path) - 1, i + 1)]
        dz, dh = b[0] - a[0], b[1] - a[1]
        length = math.hypot(dz, dh)
        nz, nh = -dh / length * width / 2, dz / length * width / 2
        rows.append([skin_point(side, z + nz, h + nh, lift),
                     skin_point(side, z - nz, h - nh, lift)])
    start = shell.mark()
    shell.grid(rows, mat)
    shell.orient(start, lambda c: V((side, 0, 0)))


# Building.

def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    coll = bpy.data.collections.new("pickup")
    scene.collection.children.link(coll)
    for name, spec in MATERIALS.items():
        M[name] = make_material(name, **spec)

    body = assembly("body", coll, V((0, 0, 0)), mesh="body")
    shell = Shell()
    lofted_body(shell)
    greenhouse(shell, body)
    panel_lines(shell)
    flares_and_steps(shell, body)
    lamps_and_grille(shell, body)
    bumpers_and_plates(shell, body)
    bed(shell, body)
    roll_bar(shell, body)
    fittings(shell, body)
    underbody(shell, body)
    dashboard(shell, body)
    shell.build(body, "body_shell")

    glass(coll)
    wheels(coll)
    seats(coll)
    steering(coll)

    assembly("seat_driver", coll, P(SEAT, 0.84, 0.06), point="seat_driver")
    assembly("seat_passenger", coll, P(-SEAT, 0.84, 0.06),
             point="seat_passenger")
    for s, tag in ((1, "left"), (-1, "right")):
        assembly(f"pedal_{tag}", coll, P(SEAT + 0.11 * s, 0.74, 0.80),
                 point=f"pedal_{tag}")
        assembly(f"footrest_{tag}", coll, P(-SEAT + 0.11 * s, 0.70, 0.78),
                 point=f"footrest_{tag}")
    assembly("tow_ball", coll, P(0, 0.43, -2.60), point="tow_ball")

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=OUT, compress=True)
    print(f"wrote {OUT}: {len(coll.objects)} objects")


def lofted_body(shell):
    def paint_nose(tag, z):
        return "under" if tag in ("under", "well") else outer_paint(tag)

    nose_zs = samples(Z_COWL, Z_NOSE, 0.02,
                      arch_samples(FRONT_ARCH, 0.44, 0.50) +
                      end_samples(Z_NOSE, 0.06, 1, 14) +
                      end_samples(Z_NOSE, 0.02, 1, 8))

    def nose_ring(z):
        ring, _ = mirrored(nose_half(z), NOSE_TAGS)
        re = 0.02
        if z > Z_NOSE - re:
            ring = inset(ring, rounding(z - (Z_NOSE - re), re))
        return ring

    _, nose_tags = mirrored(nose_half(Z_COWL), NOSE_TAGS)
    body_loft(shell, nose_zs, nose_ring, nose_tags, paint_nose,
              caps=("dash", "blue"))

    def paint_cab(tag, z):
        if tag == "under":
            return "under"
        if tag == "inner":
            return "trim"
        if tag == "floor":
            return "mat"
        return outer_paint(tag)

    cab_zs = samples(Z_CAB, Z_COWL, 0.025,
                     end_samples(Z_CAB, 0.03, -1, 8) + [Z_DOOR, Z_DOOR_F])
    _, cab_tags = mirrored(cab_half(0), CAB_TAGS)
    body_loft(shell, cab_zs, lambda z: mirrored(cab_half(z), CAB_TAGS)[0],
              cab_tags, paint_cab, caps=("blue", None))

    def paint_bed(tag, z):
        if tag in ("under", "well"):
            return "under"
        if tag in ("inner", "house_top", "house_wall", "floor"):
            return "bedliner"
        return outer_paint(tag)

    bed_zs = samples(Z_TAIL, Z_BED, 0.025,
                     arch_samples(REAR_ARCH, 0.44, 0.50) +
                     end_samples(Z_TAIL, 0.03, -1, 8) +
                     end_samples(Z_BED, 0.03, 1, 8))
    _, bed_tags = mirrored(bed_half(-1), BED_TAGS)
    body_loft(shell, bed_zs, lambda z: mirrored(bed_half(z), BED_TAGS)[0],
              bed_tags, paint_bed, caps=("blue", "blue"))

    # The cab's back below the windows, in both blues toward the bed and
    # trimmed toward the seats.
    for h0, h1, mat in ((H_CAB_FLOOR, H_TWO, "blue_lower"),
                        (H_TWO, H_BELT, "blue")):
        box(shell, P(-X_IN, h0, Z_CAB), P(X_IN, h1, Z_CAB + 0.01), mat)
    box(shell, P(-X_IN, H_CAB_FLOOR, Z_CAB + 0.01),
        P(X_IN, H_BELT, Z_CAB + 0.02), "trim")


def greenhouse(shell, body):
    # The roof, lofted from the cab's back to past the windscreen and cut
    # off by its plane; its back corners round in plan as the cab's do.
    xe = xs(H_EAVE)
    z_back = zb(H_EAVE)

    def roof_half(z):
        pts = [(0.0, H_EAVE), (xe, H_EAVE)]
        for dh in (0.02, 0.04):
            pts.append((xs(H_EAVE + dh), H_EAVE + dh))
        xr = xs(H_EAVE + 0.05)
        pts += [(xr - 0.004, H_EAVE + 0.059), (xr - 0.013, H_EAVE + 0.071),
                (xr - 0.026, H_EAVE + 0.079)]
        xt = xr - 0.034
        pts += [(xt * k, H_ROOF - 0.018 * k * k)
                for k in (1.0, 0.8, 0.6, 0.4, 0.2, 0.0)]
        return pts

    roof_tags = ["headliner"] + ["roof"] * 11

    def roof_ring(z):
        half = roof_half(z)
        if z < z_back + RC:
            shrink = rounding(z_back + RC - z, RC)
            half = [(x * (xe - shrink) / xe, h) for x, h in half]
        ring, _ = mirrored(half, roof_tags)
        re = 0.045
        if z < z_back + re:
            weights = [clamp((h - H_EAVE - 0.035) / 0.02) for _, h in ring]
            ring = inset(ring, rounding(z_back + re - z, re), weights)
        return ring

    def clip(p):
        z = zws(p.y + R)
        return V((p.x, p.y, min(p.z, z)))

    _, tags = mirrored(roof_half(0), roof_tags)
    roof_zs = samples(z_back, Z_HEADER + 0.04, 0.02,
                      end_samples(z_back, RC, -1, 12) +
                      end_samples(z_back, 0.045, -1, 8))
    body_loft(shell, roof_zs, roof_ring, tags,
              lambda tag, z: "headliner" if tag == "headliner" else "blue",
              caps=("blue", "blue"), warp=clip)

    # The C-pillars and the cab's back with its window: horizontal
    # slices round the back of the cab, made a shell by a Solidify.
    rows_h = [H_BELT - 0.012, H_BELT, 1.21, 1.26, 1.34, 1.42, 1.50, 1.58,
              1.66, 1.73, H_EAVE]

    def wrap_path(h):
        x, zback = xs(h), zb(h)
        left = [(x, z) for z in (Z_DOOR, Z_DOOR - 0.06)]
        arc = [(x - RC + RC * math.cos(math.radians(a)),
                zback + RC - RC * math.sin(math.radians(a)))
               for a in (0, 15, 30, 45, 60, 75, 90)]
        back = [(xx, zback) for xx in (0.55, 0.37, 0.18)]
        half = left + arc + back
        mirror = [(-px, pz) for px, pz in reversed(half)]
        return half + [(0.0, zback)] + mirror

    rows = [[P(px, h, pz) for px, pz in wrap_path(h)] for h in rows_h]
    wrap = Shell()

    def window(i, j):
        a, b = rows[i][j], rows[i + 1][j + 1]
        cx, ch = (a.x + b.x) / 2, (a.y + b.y) / 2 + R
        cz = (a.z + b.z) / 2
        if abs(cx) < 0.55 and 1.26 < ch < 1.66 and cz < zb(ch) + 0.01:
            return None
        return "blue"

    wrap.grid(rows, window)
    wrap.orient(0, lambda c: c - V((0, c.y, 0.2)))
    obj = wrap.build(body, "cab_back", extra=("trim",))
    mod = obj.modifiers.new("shell", "SOLIDIFY")
    mod.thickness = 0.02
    mod.offset = -1.0
    mod.use_even_offset = True
    mod.material_offset = 1

    for s in (1, -1):
        # The A-pillars, along the edge between the windscreen and the
        # sides.
        side_n = V((s * SIDE_NORMAL.x, SIDE_NORMAL.y, 0))
        bis = (side_n + WS_NORMAL).normalized()
        across = (side_n - WS_NORMAL).normalized()
        path = [P(s * xs(h), h, zws(h)) + bis * 0.010
                for h in (H_BELT - 0.025, H_BELT + 0.03, 1.32, 1.48, 1.64,
                          H_EAVE + 0.035)]
        part(body, f"a_pillar{s}", loft([(p, 0.036, 0.018) for p in path],
                                        across, sides=8), M["blue"])
        # The drip rail along the roof's edge.
        hd = H_EAVE + 0.033
        part(body, f"drip_rail{s}", tube(
            [P(s * (xs(hd) + 0.004), hd, z)
             for z in (zws(hd) - 0.005, 0.3, 0.0, -0.25)] +
            [P(s * (xs(hd) + 0.004 - rounding(d, RC)), hd, zb(hd) + RC - d)
             for d in (0.03, 0.06, 0.085)],
            0.0045, sides=6), M["blue"], levels=0)
        # Black rubber along the sill under the window.
        part(body, f"sill_seal{s}", tube(
            [P(s * (half_width(z) - 0.069), H_BELT + 0.004, z)
             for z in (Z_DOOR + 0.005, 0.3, 0.6, Z_COWL - 0.01)],
            0.0085, sides=6), M["rubber"], levels=0)


def arch_clear(z, arch, margin):
    """Whether z is clear of the flare over `arch` by `margin`."""
    return abs(z - arch[0]) > margin


def strip_runs(z0, z1, step, margin):
    """The stretches of z0..z1 that keep clear of both flares and the gap
    between the cab and the bed."""
    runs, cur = [], []
    for z in samples(z0, z1, step):
        ok = (arch_clear(z, FRONT_ARCH, margin) and
              arch_clear(z, REAR_ARCH, margin) and
              not (Z_BED - 0.004 < z < Z_CAB + 0.004))
        if ok:
            cur.append(z)
        elif cur:
            runs.append(cur)
            cur = []
    if cur:
        runs.append(cur)
    return [r for r in runs if len(r) > 1]


def panel_lines(shell):
    """Panel gaps drawn on the skin, the chrome strip between the blues,
    the fuel filler, and the decals."""
    for s in (1, -1):
        for z in (Z_DOOR_F, Z_DOOR):
            skin_strip(shell, s, [(z, h) for h in
                                  (0.535, 0.62, 0.75, 0.90, 1.0, 1.07,
                                   1.12, 1.148)], FINE, "seam")
        skin_strip(shell, s, [(z, 0.542) for z in
                              (Z_DOOR - 0.003, 0.2, 0.6, Z_DOOR_F + 0.003)],
                   FINE, "seam")
        # The bonnet's shut line along the wing's crest.
        start = shell.mark()
        rows = []
        for z in samples(Z_COWL + 0.07, Z_NOSE - 0.03, 0.04):
            w, ht = half_width(z), belt(z)
            x = w - 0.071
            k = x / (w - 0.064)
            h = ht + 0.015 * (1 - k * k) + 0.002
            rows.append([P(s * (x - FINE / 2), h, z),
                         P(s * (x + FINE / 2), h, z)])
        shell.grid(rows, "seam")
        shell.orient(start, lambda c: UP)
        # The chrome strip where the blues meet, nose to tail, broken by
        # the flares.
        width = 0.022
        for run in strip_runs(Z_TAIL + 0.035, Z_NOSE - 0.045, 0.05, 0.36):
            skin_strip(shell, s, [(z, H_TWO) for z in run], width, "chrome",
                       0.003)
    # The bonnet's back edge, before the cowl.
    z = Z_COWL + 0.07
    w, ht = half_width(z), belt(z)
    rows = []
    for i in range(13):
        k = -1 + 2 * i / 12
        x = (w - 0.071) * k
        h = ht + 0.015 * (1 - (x / (w - 0.064)) ** 2) + 0.002
        rows.append([P(x, h, z + FINE / 2), P(x, h, z - FINE / 2)])
    start = shell.mark()
    shell.grid(rows, "seam")
    shell.orient(start, lambda c: UP)
    # The fuel filler, on the left of the bed ahead of the wheel.
    loop = rounded_rect(-0.86, -0.72, 0.93, 1.03, 0.014, 3)
    skin_strip(shell, 1, loop + [loop[0]], FINE, "seam")
    # "4x4" on the bed's sides, behind the wheels.
    verts, faces = bodywork.text("4x4", 0.17, 0.0012, resolution=4)
    for s in (1, -1):
        z, h = -2.15, 0.97
        along = -FORWARD * s
        out = along.cross(UP)
        x, _ = skin_x(z, h)
        origin = P(s * (x + 0.002), h, z)
        shell.mesh([origin + along * v.x + UP * v.y + out * (v.z + 0.0006)
                    for v in verts], faces, "decal")
        # A stripe under it, the length of the bed behind the wheel.
        skin_strip(shell, s, [(zz, 0.89) for zz in
                              samples(-2.38, -1.84, 0.06)], 0.022, "decal",
                   0.0025)


def flare(shell, s, arch, feet):
    """A bolted black flare over an arch, from the foot behind the wheel
    to the foot ahead of it (heights above the ground)."""
    zc, hc, r = arch
    section = [(-0.012, W - 0.035), (-0.012, W + 0.040), (-0.004, W + 0.058),
               (0.012, W + 0.068), (0.040, W + 0.066), (0.062, W + 0.056),
               (0.078, W + 0.030), (0.084, W - 0.004), (0.060, W - 0.012),
               (0.020, W - 0.030)]
    rm = r + 0.04
    a_r = math.pi - math.asin(clamp((feet[0] - hc) / rm, -1, 1))
    a_f = math.asin(clamp((feet[1] - hc) / rm, -1, 1))
    rows = []
    n = 36
    for i in range(n + 1):
        a = a_r + (a_f - a_r) * i / n
        rows.append([P(s * x, hc + (r + dr) * math.sin(a),
                       zc + (r + dr) * math.cos(a)) for dr, x in section])
    start = shell.mark()
    shell.grid(rows, "flare", wrap=True)
    shell.polygon(rows[0], "flare")
    shell.polygon(rows[-1], "flare")
    shell.orient_closed(start)
    # The bolts along its face.
    for i in range(1, 8):
        a = a_r + (a_f - a_r) * i / 8
        c = P(s * (W + 0.066), hc + (r + 0.03) * math.sin(a),
              zc + (r + 0.03) * math.cos(a))
        box(shell, c + V((-0.006, -0.009, -0.009)),
            c + V((0.006, 0.009, 0.009)), "steel")
    return a_r, a_f


def flares_and_steps(shell, body):
    for s in (1, -1):
        flare(shell, s, FRONT_ARCH, (0.50, 0.60))
        flare(shell, s, REAR_ARCH, (0.55, 0.55))
        # Mud flaps behind the wheels.
        for zc, foot in ((AXLE, 0.50), (-AXLE, 0.55)):
            z = zc - 0.555
            box(shell, P(s * 0.68, 0.24, z - 0.012),
                P(s * 0.92, foot + 0.02, z), "rubber")
        # The tubular side step under the doors, on brackets from the
        # frame, with rubber treads.
        path = [P(s * 0.48, 0.47, 0.78), P(s * 0.86, 0.42, 0.78),
                P(s * 0.93, 0.41, 0.72), P(s * 0.95, 0.405, 0.60),
                P(s * 0.95, 0.405, -0.20), P(s * 0.93, 0.41, -0.32),
                P(s * 0.86, 0.42, -0.38), P(s * 0.48, 0.47, -0.38)]
        part(body, f"step{s}", tube(path, 0.030, sides=10), M["chrome"])
        for z in (0.40, 0.0):
            part(body, f"tread{s}{z}", slab(P(s * 0.935, 0.438, z),
                                            (0.045, 0.008, 0.11)),
                 M["rubber"], levels=0, bevel=0.004)
        part(body, f"step_bracket{s}", tube([P(s * 0.48, 0.47, 0.20),
                                             P(s * 0.93, 0.41, 0.20)],
                                            0.018, sides=6), M["black"],
             levels=0)


def face_grid(shell, rect, z_of, mat, toward, n=6):
    """A grid over the rectangle rect = (x0, x1, h0, h1) on the front or
    back, standing out to z_of(u, v) (u, v from -1 to 1)."""
    x0, x1, h0, h1 = rect
    rows = []
    for i in range(n + 1):
        v = -1 + 2 * i / n
        rows.append([P(x0 + (x1 - x0) * j / n, h0 + (h1 - h0) * i / n,
                       z_of(-1 + 2 * j / n, v)) for j in range(n + 1)])
    start = shell.mark()
    shell.grid(rows, mat)
    shell.orient(start, lambda c: toward)


def lamps_and_grille(shell, body):
    zf = Z_NOSE
    # The black panel across the nose, which the grille and the lamps
    # stand in, and the deep blue under it.
    box(shell, P(-0.80, 0.795, zf - 0.02), P(0.80, 1.075, zf + 0.006),
        "black")
    box(shell, P(-0.83, 0.62, zf - 0.02), P(0.83, 0.795, zf + 0.003),
        "blue_lower")
    # The chrome grille: a frame round five broad bars, and the badge.
    part(body, "grille_frame", loop_tube(
        [P(u, v, zf + 0.016) for u, v in
         rounded_rect(-0.525, 0.525, 0.815, 1.055, 0.02, 3)], 0.013,
        sides=8), M["chrome"], levels=0)
    for i in range(5):
        h = 0.845 + i * 0.046
        part(body, f"grille_bar{i}", slab(P(0, h, zf + 0.012),
                                          (0.51, 0.011, 0.008)),
             M["chrome"], levels=0, bevel=0.004)
    for x in (-0.17, 0.17):
        box(shell, P(x - 0.009, 0.83, zf), P(x + 0.009, 1.04, zf + 0.010),
            "chrome")
    centre = P(0, 0.937, zf + 0.024)
    part(body, "badge", loft([(centre - FORWARD * 0.006, 0.13, 0.065),
                              (centre + FORWARD * 0.004, 0.12, 0.058)],
                             UP, sides=24), M["chrome"], levels=0)
    part(body, "badge_face", loft([(centre + FORWARD * 0.003, 0.10, 0.042),
                                   (centre + FORWARD * 0.006, 0.10,
                                    0.042)], UP, sides=24),
         M["blue_lower"], levels=0)

    for s in (1, -1):
        # Rectangular sealed-beam headlamps in chrome bezels.
        x0, x1 = (0.555, 0.785) if s > 0 else (-0.785, -0.555)
        cx = (x0 + x1) / 2
        part(body, f"lamp_bezel{s}", loop_tube(
            [P(cx + u, v, zf + 0.016) for u, v in
             rounded_rect(-0.118, 0.118, 0.855, 1.025, 0.016, 3)], 0.012,
            sides=8), M["chrome"], levels=0)
        face_grid(shell, (cx - 0.106, cx + 0.106, 0.866, 1.014),
                  lambda u, v: zf + 0.008 + 0.012 * (1 - u * u) *
                  (1 - v * v) ** 0.5, "lens", FORWARD)
        # Amber indicators wrapping round the corners of the wings.
        box(shell, P(s * 0.800, 0.875, zf - 0.012),
            P(s * 0.858, 1.005, zf + 0.008), "amber")
        xs_ = half_width(zf - 0.08) + 0.004
        box(shell, P(s * (xs_ - 0.012), 0.875, zf - 0.13),
            P(s * xs_, 1.005, zf - 0.05), "amber")
        # Tail lamps on the ends of the bed's sides: the stop and tail
        # lamp over the indicator and the reversing lamp, in black.
        xo = s * 0.826
        box(shell, P(xo - 0.050, 0.70, Z_TAIL - 0.008),
            P(xo + 0.050, 1.10, Z_TAIL + 0.004), "black")
        box(shell, P(xo - 0.042, 0.925, Z_TAIL - 0.016),
            P(xo + 0.042, 1.09, Z_TAIL - 0.006), "tail_light")
        box(shell, P(xo - 0.042, 0.812, Z_TAIL - 0.016),
            P(xo + 0.042, 0.917, Z_TAIL - 0.006), "amber")
        box(shell, P(xo - 0.042, 0.71, Z_TAIL - 0.016),
            P(xo + 0.042, 0.804, Z_TAIL - 0.006), "lens")


def bumpers_and_plates(shell, body):
    # The chrome front bumper, wrapping round the corners, with a black
    # rubber strip along its face.
    front = [(0.89, z) for z in (2.20, 2.26, 2.31)]
    for a in range(1, 9):
        t = math.radians(90 * a / 9)
        front.append((0.79 + 0.10 * math.cos(t), 2.31 + 0.10 * math.sin(t)))
    for x in (0.79, 0.4, 0.0, -0.4, -0.79):
        front.append((x, 2.41))
    h = 0.645
    path = [P(-x, h, z) for x, z in front]
    path += [P(x, h, z) for x, z in reversed(front[:-5])]
    profile = [(-0.06, -0.082), (0.035, -0.082), (0.052, -0.074),
               (0.062, -0.055), (0.066, -0.025), (0.066, 0.025),
               (0.062, 0.058), (0.050, 0.078), (0.030, 0.086),
               (-0.06, 0.086)]
    sweep(shell, path, profile, "chrome")
    sweep(shell, path, [(0.060, -0.014), (0.072, -0.012), (0.074, 0.0),
                        (0.072, 0.012), (0.060, 0.014)], "rubber")
    # The skid plate under it, and red recovery hooks.
    part(body, "skid_plate", slab(P(0, 0.50, 2.15), (0.40, 0.008, 0.22),
                                  axes=(RIGHT, V((0, 1, -0.25)).normalized(),
                                        V((0, 0.25, 1)).normalized())),
         M["chassis"], levels=0, bevel=0.004)
    for s in (1, -1):
        part(body, f"tow_hook{s}", torus(P(s * 0.40, 0.52, 2.40), RIGHT,
                                         FORWARD, 0.045, (0.013, 0.013), 12,
                                         6), M["tow_red"], levels=0)

    # The chrome step bumper behind, with a rubber tread along its top.
    rear = [(0.89, z) for z in (-2.33, -2.37, -2.41)]
    for a in range(1, 9):
        t = math.radians(90 * a / 9)
        rear.append((0.81 + 0.08 * math.cos(t),
                     -2.41 - 0.08 * math.sin(t)))
    for x in (0.81, 0.4, 0.0, -0.4, -0.81):
        rear.append((x, -2.49))
    h = 0.625
    path = [P(x, h, z) for x, z in rear]
    path += [P(-x, h, z) for x, z in reversed(rear[:-5])]
    profile = [(-0.035, -0.080), (0.035, -0.080), (0.050, -0.070),
               (0.058, -0.045), (0.060, 0.050), (0.054, 0.068),
               (0.040, 0.076), (-0.035, 0.076)]
    sweep(shell, path, profile, "chrome")
    box(shell, P(-0.55, h + 0.073, -2.54), P(0.55, h + 0.079, -2.46),
        "rubber")

    plate(shell, P(0, 0.645, 2.481), RIGHT, FORWARD, REGISTRATION)
    plate(shell, P(0, 0.615, -2.555), -RIGHT, -FORWARD, REGISTRATION)

    # The tow bar under the bumper, its tongue, and the ball.
    part(body, "towbar_cross", tube([P(-0.42, 0.50, -2.40),
                                     P(0.42, 0.50, -2.40)], 0.028, sides=4),
         M["black"], levels=0)
    part(body, "towbar_tongue", loft([(P(0, 0.47, -2.40), 0.05, 0.035),
                                      (P(0, 0.385, -2.63), 0.05, 0.03)],
                                     RIGHT, sides=4), M["black"], levels=0)
    part(body, "tow_neck", tube([P(0, 0.39, -2.60), P(0, 0.415, -2.60)],
                                0.014, sides=8), M["chrome"], levels=0)
    part(body, "tow_ball", blob(P(0, 0.43, -2.60), (0.025, 0.025, 0.025),
                                12, 8), M["chrome"])


def bed(shell, body):
    # The bed's front wall, painted toward the cab and lined toward the
    # load, and the tailgate in both blues.
    box(shell, P(-X_IN, H_BED, Z_BED - 0.008), P(X_IN, H_BELT, Z_BED),
        "blue")
    box(shell, P(-X_IN, H_BED, Z_BED - 0.028),
        P(X_IN, H_BELT - 0.004, Z_BED - 0.008), "bedliner")
    zt = Z_TAIL
    gap = 0.012
    box(shell, P(-X_IN + gap, H_BED_UNDER + 0.02, zt),
        P(X_IN - gap, H_TWO, zt + 0.012), "blue_lower")
    box(shell, P(-X_IN + gap, H_TWO, zt),
        P(X_IN - gap, H_BELT - 0.006, zt + 0.012), "blue")
    box(shell, P(-X_IN + gap, H_BED, zt + 0.012),
        P(X_IN - gap, H_BELT - 0.006, zt + 0.045), "bedliner")
    box(shell, P(-X_IN + gap + 0.004, H_TWO - 0.011, zt - 0.004),
        P(X_IN - gap - 0.004, H_TWO + 0.011, zt), "chrome")
    part(body, "tailgate_handle", slab(P(0, 1.06, zt - 0.006),
                                       (0.09, 0.022, 0.008)), M["chrome"],
         levels=0, bevel=0.004)
    # Ribs pressed in the bed's floor.
    for x in (-0.48, -0.32, -0.16, 0.0, 0.16, 0.32, 0.48):
        box(shell, P(x - 0.025, H_BED, Z_TAIL + 0.05),
            P(x + 0.025, H_BED + 0.014, Z_BED - 0.04), "bedliner")
    # Varnished timber rails on steel stakes along the bed's sides.
    for s in (1, -1):
        for z in (-1.04, -1.70, -2.36):
            part(body, f"stake{s}{z}", slab(P(s * 0.80, 1.33, z),
                                            (0.020, 0.17, 0.024)),
                 M["black"], levels=0, bevel=0.004)
        for h in (1.255, 1.405):
            part(body, f"plank{s}{h}", slab(P(s * 0.80, h, -1.705),
                                            (0.016, 0.048, 0.685)),
                 M["wood"], bevel=0.008)


def roll_bar(shell, body):
    z = -0.66
    top, corner = 1.96, 0.13
    half = [P(0.80, H_BELT + 0.005, z), P(0.795, 1.50, z)]
    for a in range(0, 91, 15):
        t = math.radians(a)
        half.append(P(0.66 + corner * math.cos(t),
                      top - corner + corner * math.sin(t), z))
    path = half + [P(-p.x, p.y + R, p.z) for p in reversed(half)]
    part(body, "hoop", tube(path, 0.034, sides=12), M["black"])
    for s in (1, -1):
        part(body, f"brace{s}", tube([P(s * 0.74, 1.90, z - 0.01),
                                      P(s * 0.80, H_BELT + 0.005, -0.98)],
                                     0.028, sides=10), M["black"])
        for zz in (z, -0.98):
            box(shell, P(s * 0.80 - 0.035, H_BELT, zz - 0.045),
                P(s * 0.80 + 0.035, H_BELT + 0.012, zz + 0.045), "black")
    # Two chrome spot lamps on the hoop.
    for x in (-0.36, 0.36):
        c = P(x, 2.10, z + 0.01)
        part(body, f"spot_stalk{x}", tube([P(x, top, z), c - UP * 0.07],
                                          0.014, sides=8), M["black"],
             levels=0)
        part(body, f"spot_body{x}", loft([
            (c - FORWARD * 0.075, 0.030, 0.030),
            (c - FORWARD * 0.055, 0.070, 0.070),
            (c - FORWARD * 0.020, 0.094, 0.094),
            (c + FORWARD * 0.012, 0.098, 0.098)], UP, sides=24),
            M["chrome"], levels=0)
        part(body, f"spot_rim{x}", torus(c + FORWARD * 0.012, FORWARD, UP,
                                         0.094, (0.008, 0.008), 24, 6),
             M["chrome"], levels=0)
        part(body, f"spot_lens{x}", loft([
            (c + FORWARD * 0.008, 0.090, 0.090),
            (c + FORWARD * 0.018, 0.084, 0.084),
            (c + FORWARD * 0.026, 0.060, 0.060),
            (c + FORWARD * 0.030, 0.010, 0.010)], UP, sides=24),
            M["lens"], levels=0)


def fittings(shell, body):
    for s in (1, -1):
        # Door handle: a chrome pull in the door's skin, and its lock.
        z0, z1, h = -0.165, -0.045, 1.035
        a, b = skin_point(s, z0, h, 0.004), skin_point(s, z1, h, 0.004)
        part(body, f"handle{s}", tube([a, (a + b) / 2 + V((s * 0.007, 0, 0)),
                                       b], 0.0095, sides=8), M["chrome"])
        lock = skin_point(s, -0.02, h, 0.002)
        part(body, f"lock{s}", loft([(lock, 0.010, 0.010),
                                     (lock + V((s * 0.005, 0, 0)), 0.009,
                                      0.009)], UP, sides=10), M["chrome"],
             levels=0)
        # The square black mirror on its arm at the window's front.
        foot = P(s * 0.80, H_BELT + 0.03, 0.84)
        part(body, f"mirror_foot{s}", slab(foot, (0.014, 0.030, 0.050)),
             M["black"], bevel=0.008)
        arm = [foot + V((s * 0.01, 0.01, 0)), P(s * 0.93, 1.27, 0.82),
               P(s * 0.97, 1.30, 0.82)]
        part(body, f"mirror_arm{s}", tube(arm, 0.010, sides=8),
             M["black"], levels=0)
        head = P(s * 1.01, 1.31, 0.815)
        part(body, f"mirror_head{s}", slab(head, (0.065, 0.085, 0.022)),
             M["black"], bevel=0.010)
        part(body, f"mirror_glass{s}", slab(head - FORWARD * 0.021,
                                            (0.056, 0.076, 0.004)),
             M["mirror"], levels=0, bevel=0.003)

    # The cowl's grille and the wipers parked along it.
    part(body, "cowl", prism([(H_BELT - R - 0.01, Z_COWL - 0.02),
                              (H_BELT - R + 0.012, Z_COWL - 0.012),
                              (H_BELT - R + 0.026, Z_COWL + 0.03),
                              (H_BELT - R + 0.018, Z_COWL + 0.065),
                              (H_BELT - R - 0.01, Z_COWL + 0.065)],
                             -0.78, 0.78), M["black"], levels=0)
    for x in (-0.46, 0.10):
        pivot = P(x, H_BELT + 0.03, Z_COWL + 0.04)
        part(body, f"wiper_pivot{x}", loft([(pivot, 0.013, 0.013),
                                            (pivot + UP * 0.012, 0.011,
                                             0.011)], FORWARD, sides=8),
             M["black"], levels=0)
        h0 = H_BELT + 0.04
        tip = P(x + 0.46, h0 + 0.02, zws(h0 + 0.02) + 0.012)
        part(body, f"wiper_arm{x}", tube([pivot + UP * 0.012,
                                          P(x + 0.06, h0 + 0.004,
                                            zws(h0) + 0.018), tip],
                                         0.0085, sides=6), M["black"],
             levels=0)
        blade = [P(x + 0.04, h0 + 0.002, zws(h0 + 0.002) + 0.009),
                 P(x + 0.50, h0 + 0.022, zws(h0 + 0.022) + 0.009)]
        part(body, f"wiper_blade{x}", tube(blade, 0.0085, sides=6),
             M["rubber"], levels=0)


def underbody(shell, body):
    # The ladder frame.
    for s in (1, -1):
        x0, x1 = sorted((s * 0.36, s * 0.48))
        box(shell, P(x0, 0.45, -2.42), P(x1, 0.58, 2.28), "chassis")
    for z in (2.18, 0.95, -0.30, -1.02, -2.38):
        box(shell, P(-0.42, 0.47, z - 0.04), P(0.42, 0.56, z + 0.04),
            "chassis")
    # The engine and gearbox, the transfer box, and the shafts.
    box(shell, P(-0.27, 0.50, 1.00), P(0.27, 0.64, 2.05), "under")
    part(body, "transfer", slab(P(0.0, 0.52, 0.30), (0.14, 0.08, 0.24)),
         M["black"], bevel=0.02)
    part(body, "shaft_front", tube([P(0.06, 0.50, 0.50),
                                    P(0.12, 0.43, AXLE - 0.14)], 0.028,
                                   sides=8), M["drum"], levels=0)
    part(body, "shaft_rear", tube([P(0.0, 0.50, 0.06),
                                   P(-0.06, 0.43, -AXLE + 0.14)], 0.032,
                                  sides=8), M["drum"], levels=0)
    # Live axles on leaf springs, front and back, with their dampers.
    for za, dx in ((AXLE, 0.12), (-AXLE, -0.06)):
        part(body, f"axle{za}", tube([P(-0.66, R, za), P(0.66, R, za)],
                                     0.045, sides=10), M["chassis"],
             levels=0)
        part(body, f"diff{za}", blob(P(dx, R, za), (0.13, 0.12, 0.13), 12,
                                     8), M["chassis"])
        for s in (1, -1):
            x = 0.42 * s
            for k, sag in enumerate((0.0, 0.015, 0.03)):
                path = []
                for i in range(9):
                    t = i / 8
                    h = 0.53 - 0.075 * math.sin(math.pi * t) - sag * \
                        math.sin(math.pi * t) ** 2
                    path.append(P(x, h, za - 0.58 + 1.16 * t))
                if k:
                    path = path[1:-1]
                part(body, f"leaf{za}{s}_{k}",
                     loft([(p, 0.030, 0.007) for p in path], RIGHT,
                          sides=4), M["under"], levels=0)
            part(body, f"damper{za}{s}", tube(
                [P(x + 0.10 * s, 0.38, za + 0.10),
                 P(x + 0.06 * s, 0.62, za + 0.20)], 0.025, sides=8),
                M["black"], levels=0)
    # The tank between the rails.
    part(body, "tank", slab(P(0.0, 0.56, -0.66), (0.30, 0.08, 0.26)),
         M["black"], bevel=0.03)
    # The exhaust, down the right side to its silencer and out behind.
    part(body, "exhaust_front", tube([P(-0.20, 0.50, 1.70),
                                      P(-0.28, 0.48, 1.00),
                                      P(-0.55, 0.50, 0.40),
                                      P(-0.55, 0.50, 0.25)], 0.026,
                                     sides=8), M["exhaust"], levels=0)
    part(body, "silencer", loft([(P(-0.55, 0.52, 0.25), 0.11, 0.07),
                                 (P(-0.55, 0.52, -0.40), 0.11, 0.07)],
                                RIGHT, sides=10), M["exhaust"])
    part(body, "tail_pipe", tube([P(-0.55, 0.52, -0.40),
                                  P(-0.55, 0.52, -1.05),
                                  P(-0.55, 0.60, -1.48),
                                  P(-0.55, 0.52, -1.95),
                                  P(-0.58, 0.50, -2.40),
                                  P(-0.58, 0.50, -2.47)], 0.024, sides=8),
         M["exhaust"], levels=0)
    # The spare wheel slung under the back of the bed.
    spare = P(0.0, 0.53, -1.98)
    part(body, "spare", torus(spare, UP, RIGHT, 0.23, (0.11, 0.11), 24, 8),
         M["tyre"])
    part(body, "spare_cradle", slab(spare - UP * 0.11,
                                    (0.20, 0.008, 0.20)), M["under"],
         levels=0)


def dashboard(shell, body):
    zf = 0.72
    part(body, "dash", prism([(0.93 - R, zf + 0.02), (1.10 - R, zf),
                              (1.14 - R, zf + 0.035), (1.165 - R, 0.85),
                              (1.168 - R, Z_COWL - 0.01),
                              (0.93 - R, Z_COWL - 0.01)], -0.74, 0.74),
         M["dash"], levels=0, bevel=0.008)
    part(body, "binnacle", slab(P(SEAT, 1.165, 0.76), (0.17, 0.035, 0.065)),
         M["dash"], bevel=0.02)
    for dx in (-0.075, 0.075):
        c = P(SEAT + dx, 1.05, zf - 0.002)
        part(body, f"dial{dx}", loft([(c + FORWARD * 0.004, 0.044, 0.044),
                                      (c, 0.042, 0.042)], UP, sides=16),
             M["gauge"], levels=0)
        part(body, f"dial_ring{dx}", torus(c - FORWARD * 0.002, FORWARD, UP,
                                           0.044, (0.005, 0.005), 20, 4),
             M["steel"], levels=0)
    part(body, "console", slab(P(0, 0.86, 0.69), (0.12, 0.22, 0.05)),
         M["dash"], bevel=0.02)
    part(body, "radio", slab(P(0, 0.99, zf - 0.03), (0.09, 0.025, 0.006)),
         M["black"], levels=0, bevel=0.003)
    for x in (-0.60, -0.16, 0.16, 0.64):
        part(body, f"vent{x}", slab(P(x, 1.075, zf - 0.004),
                                    (0.05, 0.022, 0.005)), M["black"],
             levels=0)
    part(body, "glovebox", slab(P(-0.38, 0.99, zf - 0.002),
                                (0.17, 0.065, 0.004)), M["trim"], levels=0,
         bevel=0.003)
    part(body, "rear_view", slab(P(0, 1.72, zws(1.72) - 0.06),
                                 (0.10, 0.03, 0.012)), M["black"],
         bevel=0.01)
    for s in (1, -1):
        part(body, f"visor{s}", slab(P(s * 0.32, 1.755, zws(1.755) - 0.08),
                                     (0.22, 0.008, 0.075)), M["headliner"],
             bevel=0.006)


def glass(coll):
    g = assembly("glass", coll, V((0, 0, 0)), mesh="glass")
    shell = Shell()
    # The windscreen, behind the pillars and under the roof's edge.
    rows = []
    for i in range(7):
        h = H_BELT - 0.01 + (H_EAVE + 0.008 - H_BELT + 0.01) * i / 6
        xe = xs(h) - 0.006
        rows.append([P(xe * (2 * j / 8 - 1), h, zws(h) - 0.005)
                     for j in range(9)])
    start = shell.mark()
    shell.grid(rows, "glass")
    shell.orient(start, lambda c: WS_NORMAL)
    # The door windows, in the leaning sides.
    for s in (1, -1):
        corners = [(Z_DOOR + 0.012, H_BELT - 0.01),
                   (zws(H_BELT - 0.01) - 0.028, H_BELT - 0.01),
                   (zws(H_EAVE - 0.004) - 0.028, H_EAVE - 0.004),
                   (Z_DOOR + 0.012, H_EAVE - 0.004)]
        pts = [P(s * (xs(h) - 0.008), h, z) for z, h in corners]
        start = shell.mark()
        shell.polygon(pts, "glass")
        shell.orient(start, lambda c, s=s: V((s, 0, 0)))
        seal = [P(s * (xs(h) - 0.002), h, z) for z, h in
                ((Z_DOOR + 0.010, H_BELT + 0.005),
                 (Z_DOOR + 0.010, H_EAVE - 0.006),
                 (zws(H_EAVE - 0.006) - 0.030, H_EAVE - 0.006),
                 (zws(H_BELT + 0.005) - 0.030, H_BELT + 0.005))]
        part(g, f"window_seal{s}", tube(seal, 0.0085, sides=6),
             M["rubber"], levels=0)
    # The window in the cab's back, with rounded corners and its rubber.
    outline = rounded_rect(-0.585, 0.585, 1.23, 1.69, 0.06, 5)
    pts = [P(x, h, zb(h) + 0.006) for x, h in outline]
    start = shell.mark()
    shell.polygon(pts, "glass")
    shell.orient(start, lambda c: -FORWARD)
    part(g, "rear_seal", loop_tube([P(x, h, zb(h) - 0.003)
                                    for x, h in rounded_rect(
                                        -0.555, 0.555, 1.26, 1.66, 0.05,
                                        5)], 0.0095),
         M["rubber"], levels=0)
    part(g, "screen_seal", tube([P(x, H_EAVE - 0.004,
                                   zws(H_EAVE - 0.004) + 0.003)
                                 for x in (-0.70, -0.35, 0.0, 0.35, 0.70)],
                                0.0085, sides=6), M["rubber"], levels=0)
    shell.build(g, "glass_panes")


def wheels(coll):
    """The right front wheel exports; the other three only display it."""
    first = assembly("wheel", coll, V((-TRACK, 0, AXLE)), mesh="wheel",
                     point="wheel_fr")
    shell = Shell()
    out = -RIGHT

    # The tyre: a tall sidewall rounding to a square shoulder.
    tyre = [(0.192, -0.112), (0.212, -0.124), (0.245, -0.131),
            (0.285, -0.134), (0.325, -0.133), (0.355, -0.128),
            (0.375, -0.120), (0.387, -0.108), (0.392, -0.090),
            (0.393, -0.04), (0.393, 0.0), (0.393, 0.04), (0.392, 0.090),
            (0.387, 0.108), (0.375, 0.120), (0.355, 0.128), (0.325, 0.133),
            (0.285, 0.134), (0.245, 0.131), (0.212, 0.124), (0.192, 0.112)]
    start = shell.mark()
    lathe(shell, [(r, -a) for r, a in tyre], "tyre", 72)
    shell.orient(start, lambda c: c - (c - out * c.dot(out)).normalized() *
                 0.29)
    # The all-terrain tread: staggered blocks across the crown, and
    # shoulder blocks running down onto the sidewalls.
    blocks = 30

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

    step = 2 * math.pi / blocks
    for k in range(blocks):
        t = step * k
        for side in (-1, 1):
            shift = 0.0 if side < 0 else 0.5
            t0 = t + step * shift
            block(0.390, 0.402, side * 0.020, side * 0.068, t0,
                  t0 + step * 0.62)
            block(0.388, 0.401, side * 0.075, side * 0.128,
                  t0 + step * 0.05, t0 + step * 0.55)
            block(0.355, 0.374, side * 0.124, side * 0.138,
                  t0 + step * 0.10, t0 + step * 0.50)
        block(0.390, 0.402, -0.012, 0.012, t + step * 0.30,
              t + step * 0.70)

    # The steel rim: the flange and barrel, then the dished disc with
    # six slots, the raised centre with six nuts, and the locking hub.
    rim = [(0.190, 0.104), (0.200, 0.113), (0.210, 0.116), (0.214, 0.111),
           (0.207, 0.104), (0.196, 0.100), (0.190, 0.086), (0.178, 0.079),
           (0.165, 0.075)]
    start = shell.mark()
    lathe(shell, rim, "steel", 72)
    shell.orient(start, lambda c: out + (c - out * c.dot(out)) * 2.0)

    def a_disc(r):
        return 0.075 + (r - 0.165) * 0.25

    holes = []
    for k in range(6):
        t = 2 * math.pi * (k + 0.5) / 6
        loop = []
        for i in range(16):
            u = 2 * math.pi * i / 16
            rr = 0.136 + 0.014 * math.cos(u)
            tt = t + 0.17 * math.sin(u)
            loop.append((rr, tt))
        holes.append(loop)
    circles = [[(r, 2 * math.pi * i / 72) for i in range(72)]
               for r in (0.165, 0.105)]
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
    centre = [(0.105, a_disc(0.105)), (0.099, 0.064), (0.090, 0.071),
              (0.080, 0.073), (0.056, 0.074), (0.054, 0.074)]
    start = shell.mark()
    lathe(shell, centre, "steel", 48)
    shell.orient(start, lambda c: out)
    hub = [(0.054, 0.074), (0.052, 0.094), (0.048, 0.104), (0.040, 0.108),
           (0.030, 0.109), (0.0, 0.110)]
    start = shell.mark()
    lathe(shell, hub, "hub", 24)
    shell.orient(start, lambda c: out)
    for k in range(6):
        t = 2 * math.pi * k / 6
        c = out * 0.073 + UP * (0.070 * math.cos(t)) + \
            FORWARD * (0.070 * math.sin(t))
        part(first, f"nut{k}", loft([(c, 0.011, 0.011),
                                     (c + out * 0.010, 0.011, 0.011),
                                     (c + out * 0.015, 0.007, 0.007)],
                                    UP, sides=6), M["steel"], levels=0)
    # The locking hub's dial.
    dial = out * 0.110
    part(first, "hub_dial", loft([(dial, 0.030, 0.030),
                                  (dial + out * 0.008, 0.028, 0.028)], UP,
                                 sides=12), M["chrome"], levels=0)
    part(first, "hub_knob", slab(dial + out * 0.010, (0.006, 0.024, 0.004),
                                 axes=(FORWARD, UP, out)), M["hub"],
         levels=0)
    # The drum behind, which the slots show.
    start = shell.mark()
    lathe(shell, [(0.0, 0.040), (0.150, 0.040), (0.153, 0.030),
                  (0.153, -0.060), (0.0, -0.060)], "drum", 32)
    shell.orient_closed(start)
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
    s_asm = assembly("seats", coll, V((0, 0, 0)), mesh="seats")
    back = (UP - FORWARD * 0.14).normalized()
    out = RIGHT.cross(back)
    for s in (-1, 1):
        x = SEAT * s
        part(s_asm, f"cushion{s}", slab(P(x, 0.77, 0.09),
                                        (0.235, 0.055, 0.24)), M["seat"],
             bevel=0.035)
        part(s_asm, f"cushion_insert{s}", slab(P(x, 0.826, 0.09),
                                               (0.13, 0.004, 0.19)),
             M["seat_insert"], bevel=0.003)
        part(s_asm, f"back{s}", slab(P(x, 1.12, -0.09), (0.23, 0.30, 0.06),
                                     axes=(RIGHT, back, out)), M["seat"],
             bevel=0.035)
        part(s_asm, f"back_insert{s}", slab(P(x, 1.13, -0.09) + out * 0.06,
                                            (0.13, 0.22, 0.004),
                                            axes=(RIGHT, back, out)),
             M["seat_insert"], bevel=0.003)
        part(s_asm, f"headrest{s}", slab(P(x, 1.53, -0.15),
                                         (0.13, 0.075, 0.05),
                                         axes=(RIGHT, back, out)),
             M["seat"], bevel=0.03)
        for dx in (-0.07, 0.07):
            part(s_asm, f"post{s}{dx}", tube([P(x + dx, 1.40, -0.13),
                                              P(x + dx, 1.47, -0.14)],
                                             0.006, sides=6), M["chrome"],
                 levels=0)
        part(s_asm, f"seat_base{s}", slab(P(x, 0.68, 0.09),
                                          (0.19, 0.045, 0.20)), M["black"],
             levels=0)
    # The gear lever, the transfer lever, and the handbrake.
    for x, z, top in ((0.0, 0.40, 1.02), (-0.08, 0.32, 0.94)):
        part(s_asm, f"boot{x}", blob(P(x, 0.66, z), (0.05, 0.03, 0.05), 10,
                                     5), M["black"])
        part(s_asm, f"lever{x}", tube([P(x, 0.66, z), P(x, top, z - 0.05)],
                                      0.008, sides=6), M["chrome"],
             levels=0)
        part(s_asm, f"knob{x}", blob(P(x, top + 0.02, z - 0.05),
                                     (0.022, 0.022, 0.022), 10, 6),
             M["black"])
    part(s_asm, "handbrake", tube([P(0.05, 0.68, 0.20), P(0.05, 0.74, 0.0)],
                                  0.012, sides=6), M["black"], levels=0)
    # Clutch, brake, and accelerator.
    for dx, w in ((0.115, 0.035), (0.035, 0.035), (-0.075, 0.025)):
        x = SEAT + dx
        part(s_asm, f"pedal{dx}", slab(P(x, 0.78, 0.80),
                                       (w, 0.035, 0.006),
                                       axes=(RIGHT, (UP - FORWARD * 0.5)
                                             .normalized(),
                                             (FORWARD + UP * 0.5)
                                             .normalized())),
             M["rubber"], levels=0, bevel=0.003)
        part(s_asm, f"pedal_arm{dx}", tube([P(x, 0.80, 0.81),
                                            P(x, 0.97, 0.82)], 0.007,
                                           sides=6), M["black"], levels=0)


def steering(coll):
    """The wheel turns about its column; the column itself stays."""
    hub = STEERING_HUB
    column = assembly("column", coll, V((0, 0, 0)), mesh="column")
    part(column, "shaft", tube([hub + COLUMN * 0.03, hub + COLUMN * 0.30],
                               0.024, sides=8), M["black"], levels=0)
    part(column, "shroud", loft([(hub + COLUMN * 0.06, 0.055, 0.05),
                                 (hub + COLUMN * 0.22, 0.055, 0.055)],
                                RIGHT, sides=8), M["dash"])

    w = assembly("steering_wheel", coll, hub, mesh="steering_wheel",
                 point="steering_hub")
    o = V((0, 0, 0))
    radius = STEERING_RADIUS
    part(w, "rim", torus(o, COLUMN, RIGHT, radius, (0.017, 0.017), 32, 8),
         M["dash"])
    down = RIGHT.cross(COLUMN).normalized()
    spokes = []
    for a in (10, 170, 90):
        t = math.radians(a)
        d = RIGHT * math.cos(t) + down * math.sin(t)
        spokes.append(tube([COLUMN * 0.035 + d * 0.05,
                            d * (radius - 0.008)], 0.011, sides=6))
    part(w, "spokes", merge(*spokes), M["steel"], levels=0)
    part(w, "pad", slab(COLUMN * 0.05, (0.07, 0.055, 0.025),
                        axes=(RIGHT, down, COLUMN)), M["dash"], bevel=0.02)
    part(w, "pad_badge", loft([(COLUMN * 0.024, 0.02, 0.012),
                               (COLUMN * 0.022, 0.02, 0.012)], RIGHT,
                              sides=16), M["chrome"], levels=0)

    assembly("steering_column", coll, hub + COLUMN, point="steering_column")
    assembly("grip_left", coll, hub + RIGHT * radius, point="grip_left")
    assembly("grip_right", coll, hub - RIGHT * radius, point="grip_right")


if __name__ == "__main__":
    build()
