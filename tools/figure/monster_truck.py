"""Builds models/monster_truck.blend: a show monster truck -- a
cab-forward pickup in candy purple with hot-rod flames down its flanks,
lifted on cyan coil-overs over four balloon tyres, a chrome supercharger
through the bonnet, twin exhaust stacks and a roll bar behind the cab,
and a bar of four lamps on the roof.

    Blender -b --factory-startup --python tools/figure/monster_truck.py

It stands on the fire truck's rig (mov::fire_truck_rig): 0.50 m wheels
2.08 m apart on a 3.70 m wheelbase, the driver's hip over the front
axle at mov::fire_truck_rig.seat. So the cab sits forward over the front
wheels, its stubby bonnet ahead of them, and the bed behind runs back
over the rear pair.

The body is lofted like the police car's (tools/figure/bodywork.py), from
sections every few centimetres whose runs -- the rolled lip under the
sills and round the arches, the flank, the shoulder -- are bands of their
own: the nose closed, the cab a U of doors and floor, the bed a U of
sides and floor, a gap between cab and bed. The greenhouse is planar.
The flames are laid on the skin, panel gaps and trim no narrower than
shapes.finest of the chase camera's 10.6 m.

The frame is the game's -- x to the driver's left, y up, z forward --
with the origin on the centre line midway between the axles at their
height; heights in this script are from the ground, which `P` places.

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
from bodywork import (M, Shell, arch_samples, box, decal,  # noqa: E402
                      end_samples, inset, lathe, make_material, mirrored,
                      plate, prism, samples, smoothstep, text)
import bodywork  # noqa: E402

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "models", "monster_truck.blend")
FONT = os.path.join(ROOT, "fonts", "Geomini-SemiBold.ttf")
# Panel gaps and fine trim, at the chase camera's 10.6 m.
FINE = finest(10.6)

# The rig's measures (mov::fire_truck_rig).
R = 0.50            # the wheel's radius
AXLE = 1.85         # the origin to either axle
TRACK = 1.04        # the centre line to a wheel's centre
SEAT = 0.52         # the driver's hip from the centre line
HIP = 1.42          # and above the ground (0.92 above the axles)
HIP_Z = 1.85        # over the front axle

W = 1.00            # half the body's width
Z_NOSE = 2.90       # the front of the body, behind the bumper
Z_COWL = 2.45       # the windscreen's foot, and the doors' front edge
Z_CAB = 1.08        # the cab's back
Z_BED = 1.045       # the bed's front, a gap behind the cab
Z_TAIL = -2.72      # the tailgate
H_UNDER = 0.90      # the cab's pan underside, between the tyres
H_PAN = 1.20        # the nose's and the bed's
X_TUB = 0.72        # the pan's sides, inside the tyres
H_SILL = 1.26
H_BELT = 1.86       # the door tops, the bed rails, the wings' crest
H_EAVE = 2.40
H_ROOF = H_EAVE + 0.072
H_FLOOR = 0.98      # the cab's floor
H_STEP = 1.44       # the shelf inside the doors, over the wheel tubs
X_IN = 0.88         # the door cards and the bed's inner sides
H_BED = 1.46        # the bed's floor
WS_SLOPE = 0.50     # the windscreen's run per unit of rise
RG_SLOPE = 0.08     # the back window's lean forward per unit of rise
REGISTRATION = "BIG 444"

# Arches: centre along the body, height of centre, radius.
FRONT_ARCH = (AXLE, 0.70, 0.70)
REAR_ARCH = (-AXLE, 0.70, 0.70)

STEERING_HUB = (1.80, 2.18)     # height and z
COLUMN = V((0, -0.62, 0.78)).normalized()
STEERING_RADIUS = 0.20

LAMP_XS = (-0.54, -0.18, 0.18, 0.54)
LAMP_Z = 1.80
STACK_X = 0.70
STACK_Z = 0.86
STACK_TOP = 3.02


def P(x, h, z):
    """The model-space point `h` above the ground."""
    return V((x, h - R, z))


def body_loft(*args, **kwargs):
    return bodywork.body_loft(*args, ground=R, **kwargs)


MATERIALS = {
    # Candy purple: a metallic base under a deep clear coat.
    "paint": dict(colour=(0.36, 0.11, 0.62), metallic=0.55,
                  roughness=0.28, coat=1.0),
    # The flames' colours have a little sheen, which keeps the paint
    # customizer from taking any of them for the body's.
    "flame_pink": dict(colour=(0.96, 0.16, 0.52), roughness=0.3, coat=1.0,
                       sheen=0.2),
    "flame_orange": dict(colour=(0.99, 0.50, 0.08), roughness=0.3,
                         coat=1.0, sheen=0.2),
    "flame_yellow": dict(colour=(0.99, 0.86, 0.16), roughness=0.3,
                         coat=1.0, sheen=0.2),
    "neon": dict(colour=(0.10, 0.86, 0.94), metallic=0.3, roughness=0.2,
                 coat=1.0, sheen=0.2),
    "black": dict(colour=(0.07, 0.07, 0.075), roughness=0.5),
    "liner": dict(colour=(0.09, 0.09, 0.095), roughness=0.95),
    "rubber": dict(colour=(0.045, 0.045, 0.05), roughness=0.85),
    "seam": dict(colour=(0.12, 0.04, 0.20), roughness=0.9),
    "tyre": dict(colour=(0.07, 0.068, 0.068), roughness=0.95),
    "under": dict(colour=(0.10, 0.10, 0.11), roughness=0.9),
    "frame": dict(colour=(0.13, 0.13, 0.15), metallic=0.4, roughness=0.5),
    "glass": dict(colour=(0.08, 0.10, 0.13), roughness=0.02,
                  transmission=1.0, ior=1.52, tint=(0.70, 0.76, 0.82)),
    "chrome": dict(colour=(0.84, 0.85, 0.87), metallic=1.0,
                   roughness=0.10),
    "mirror": dict(colour=(0.78, 0.80, 0.82), metallic=1.0,
                   roughness=0.02),
    "rim": dict(colour=(0.86, 0.87, 0.89), metallic=1.0, roughness=0.16),
    "hub": dict(colour=(0.24, 0.24, 0.25), metallic=0.5, roughness=0.5),
    "lens": dict(colour=(0.97, 0.96, 0.88), roughness=0.05,
                 transmission=0.6, emission=0.6, unlit=True),
    "amber": dict(colour=(1.0, 0.55, 0.10), roughness=0.1,
                  transmission=0.5, emission=0.6, unlit=True),
    "tail_light": dict(colour=(0.85, 0.10, 0.08), roughness=0.1,
                       transmission=0.5, emission=0.6, unlit=True),
    "trim": dict(colour=(0.14, 0.14, 0.15), roughness=0.7),
    "dash": dict(colour=(0.09, 0.09, 0.095), roughness=0.6),
    "seat": dict(colour=(0.10, 0.10, 0.11), roughness=0.9, sheen=0.4),
    "seat_insert": dict(colour=(0.62, 0.10, 0.40), roughness=0.9,
                        sheen=0.5),
    "headliner": dict(colour=(0.30, 0.30, 0.31), roughness=0.9,
                      sheen=0.3),
    "mat": dict(colour=(0.06, 0.06, 0.06), roughness=0.9),
    "gauge": dict(colour=(0.03, 0.03, 0.035), roughness=0.1),
    "plate": dict(colour=(0.93, 0.93, 0.90), roughness=0.4),
    "ink": dict(colour=(0.04, 0.04, 0.04), roughness=0.5),
}


# Profiles of the body, as functions of the distance z along it.

def half_width(z):
    w = W
    rn = 0.12
    if z > Z_NOSE - rn:
        d = min(rn, z - (Z_NOSE - rn))
        w -= rn - math.sqrt(rn * rn - d * d)
    rt = 0.05
    if z < Z_TAIL + rt:
        d = min(rt, (Z_TAIL + rt) - z)
        w -= rt - math.sqrt(rt * rt - d * d)
    return w


def belt(z):
    """The top of the sides: level along the doors and the bed, and
    forward of the windscreen the bonnet's edge falling to the nose."""
    if z > Z_COWL:
        t = (z - Z_COWL) / (Z_NOSE - Z_COWL)
        return H_BELT - 0.07 * t * t
    return H_BELT


def crease(z):
    """The shoulder's crease, a hand under the belt all along."""
    return belt(z) - 0.16


def arch_top(z, arch):
    zc, hc, r = arch
    d = abs(z - zc)
    return hc + math.sqrt(r * r - d * d) if d < r else None


def bottom(z):
    """The lower edge of the sides: the sills, and the arches."""
    h = H_SILL
    for arch in (FRONT_ARCH, REAR_ARCH):
        top = arch_top(z, arch)
        if top is not None:
            h = max(h, top)
    return h


def outer(z):
    """The outer skin, bottom to top: the rolled lip under the sill (or
    round the arch), the flank swelling a little to the crease, and above
    it the shoulder leaning in and rounding over."""
    w, hb, hc, ht = half_width(z), bottom(z), crease(z), belt(z)
    lower = [(w - 0.075, hb), (w - 0.058, hb + 0.004),
             (w - 0.046, hb + 0.013), (w - 0.039, hb + 0.028)]
    h0 = hb + 0.028
    for s in (0.2, 0.4, 0.6, 0.8, 1.0):
        lower.append((w - 0.039 * (1 - s) ** 1.4, h0 + (hc - h0) * s))
    h1 = ht - 0.026
    upper = [(w, hc)]
    for s in (0.25, 0.5, 0.75, 1.0):
        upper.append((w - 0.004 * s - 0.016 * s ** 1.5,
                      hc + (h1 - hc) * s))
    upper += [(w - 0.036, ht - 0.011), (w - 0.050, ht - 0.003),
              (w - 0.066, ht)]
    return lower, upper


OUTER_TAGS = ["lower"] * 8 + ["upper"] * 7


def under(z):
    """The pan's underside: low under the cab, for the riders' legs, and
    tucked up close to the sills under the nose and the bed."""
    return H_UNDER if Z_CAB - 0.001 <= z <= Z_COWL + 0.001 else H_PAN


def under_half(z):
    hb = bottom(z)
    return [(0.0, under(z)), (X_TUB, under(z)), (X_TUB, hb - 0.02)]


def closed_half(z):
    """A section of the nose: the pan, the flank, and the bonnet."""
    lower, upper = outer(z)
    w, ht = half_width(z), belt(z)
    top = [((w - 0.066) * k, ht + 0.026 * (1 - k * k))
           for k in (0.8, 0.6, 0.4, 0.2, 0.0)]
    return under_half(z) + lower + upper[1:] + top


CLOSED_TAGS = ["under", "under", "well"] + OUTER_TAGS + ["top"] * 5


def top_at(x, z):
    """The bonnet's height over (x, z)."""
    k = min(1.0, abs(x) / (half_width(z) - 0.066))
    return belt(z) + 0.026 * (1 - k * k)


def open_half(z, floor, step):
    """A section of the cab or the bed: the pan, the doors or sides, and
    inside them the cards or liner down to a shelf and the floor."""
    lower, upper = outer(z)
    ht = belt(z)
    rail = [(X_IN + 0.012, ht), (X_IN + 0.0035, ht - 0.0035),
            (X_IN, ht - 0.012)]
    inside = [(X_IN, step), (X_TUB - 0.02, step), (X_TUB - 0.02, floor),
              (0.0, floor)]
    if step <= floor:
        inside = [(X_IN, floor), (0.0, floor)]
    return under_half(z) + lower + upper[1:] + rail + inside


def open_tags(stepped):
    inside = (["inner", "shelf", "tub", "floor"] if stepped
              else ["inner", "floor"])
    return (["under", "under", "well"] + OUTER_TAGS + ["rail"] * 3 +
            inside)


# The greenhouse.

def xs(h):
    """The leaning sides of the greenhouse, which hold the windows."""
    return (W - 0.09) - 0.16 * (h - H_BELT)


SIDE_NORMAL = V((1, 0.16, 0)).normalized()
WS_NORMAL = V((0, WS_SLOPE, 1)).normalized()
RG_NORMAL = V((0, RG_SLOPE, -1)).normalized()


def zws(h):
    """The windscreen's plane."""
    return Z_COWL - (h - H_BELT) * WS_SLOPE


def zrg(h):
    """The back window's plane."""
    return Z_CAB + (h - H_BELT) * RG_SLOPE


def skin_x(z, h):
    """The outer skin's x at height h, and its slope dx/dh."""
    lower, upper = outer(z)
    prof = lower + upper[1:]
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
    outer skin: a panel gap, a stripe."""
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


def top_strip(shell, path, width, mat, lift=0.002):
    """A strip along `path`, (x, z) pairs, laid on the bonnet."""
    rows = []
    for i, (x, z) in enumerate(path):
        a = path[max(0, i - 1)]
        b = path[min(len(path) - 1, i + 1)]
        dx, dz = b[0] - a[0], b[1] - a[1]
        length = math.hypot(dx, dz)
        nx, nz = -dz / length * width / 2, dx / length * width / 2
        rows.append([P(x + nx, top_at(x + nx, z + nz) + lift, z + nz),
                     P(x - nx, top_at(x - nx, z - nz) + lift, z - nz)])
    start = shell.mark()
    shell.grid(rows, mat)
    shell.orient(start, lambda c: UP)


# Building.

def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    coll = bpy.data.collections.new("monster_truck")
    bpy.context.scene.collection.children.link(coll)
    for name, spec in MATERIALS.items():
        M[name] = make_material(name, **spec)

    body = assembly("body", coll, V((0, 0, 0)), mesh="body")
    shell = Shell()
    lofted_body(shell)
    greenhouse(shell, body)
    panel_lines(shell, body)
    flames(shell)
    front_end(shell, body)
    rear_end(shell, body)
    bumpers(shell, body)
    roof_lamps(shell, body)
    bed_gear(shell, body)
    fittings(shell, body)
    chassis(shell, body)
    dashboard(shell, body)
    shell.build(body, "body_shell")

    glass(coll)
    wheels(coll)
    seats(coll)
    steering(coll)

    assembly("seat_driver", coll, P(SEAT, HIP, HIP_Z), point="seat_driver")
    assembly("seat_passenger", coll, P(-SEAT, HIP, HIP_Z),
             point="seat_passenger")
    for s, tag in ((1, "l"), (-1, "r")):
        side = "left" if s > 0 else "right"
        assembly(f"pedal_{side}", coll, P(SEAT + 0.095 * s, 1.12, 2.42),
                 point=f"pedal_{side}")
        assembly(f"footrest_{side}", coll,
                 P(-SEAT + 0.095 * s, 1.12, 2.42), point=f"footrest_{side}")
        assembly(f"headlight_{tag}", coll, P(0.70 * s, 1.60, Z_NOSE + 0.03),
                 point=f"headlight_{tag}")
        assembly(f"taillight_{tag}", coll, P(0.88 * s, 1.62, Z_TAIL - 0.03),
                 point=f"taillight_{tag}")
        assembly(f"exhaust_{tag}", coll, P(STACK_X * s, STACK_TOP + 0.06,
                                           STACK_Z), point=f"exhaust_{tag}")
    for i, x in enumerate(LAMP_XS):
        assembly(f"roof_lamp_{i}", coll, P(x, H_ROOF + 0.17, LAMP_Z + 0.09),
                 point=f"roof_lamp_{i}")
    assembly("underglow", coll, P(0, 0.80, 0), point="underglow")

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=OUT, compress=True)
    print(f"wrote {OUT}: {len(coll.objects)} objects")


def lofted_body(shell):
    arches = (arch_samples(FRONT_ARCH, 0.70, 0.74) +
              arch_samples(REAR_ARCH, 0.70, 0.74))

    def rounded(ring, z):
        re = 0.03
        for end, sign in ((Z_NOSE, 1), (Z_TAIL, -1)):
            d = (z - (end - sign * re)) * sign
            if d > 0:
                d = min(re, d)
                ring = inset(ring, re - math.sqrt(re * re - d * d))
        return ring

    def paint(tag, z):
        if tag in ("under", "well"):
            return "under"
        if tag in ("inner", "rail", "shelf", "tub"):
            return "trim" if z > Z_CAB else "liner"
        if tag == "floor":
            return "mat" if z > Z_CAB else "liner"
        return "paint"

    # The nose, over the front of the front wheels.
    _, closed_tags = mirrored(closed_half(Z_COWL), CLOSED_TAGS)
    nose_zs = samples(Z_COWL, Z_NOSE, 0.02,
                      arches + end_samples(Z_NOSE, 0.12, 1, 14) +
                      end_samples(Z_NOSE, 0.03, 1, 8))
    body_loft(shell, nose_zs,
              lambda z: rounded(mirrored(closed_half(z), CLOSED_TAGS)[0], z),
              closed_tags, paint, caps=("dash", "paint"))

    # The cab: the doors, the floor, and the shelves over the wheel tubs.
    cab_tags = open_tags(True)
    _, tags = mirrored(open_half(0, H_FLOOR, H_STEP), cab_tags)
    body_loft(shell, samples(Z_CAB, Z_COWL, 0.025, arches),
              lambda z: mirrored(open_half(z, H_FLOOR, H_STEP),
                                 cab_tags)[0],
              tags, paint, caps=("paint", None))
    # The cab's pan's front, where the nose's pan steps up.
    box(shell, P(-X_TUB, H_UNDER, Z_COWL - 0.02),
        P(X_TUB, H_PAN, Z_COWL), "under")
    # The cab's back wall inside, under the back window.
    box(shell, P(-X_IN, H_FLOOR, Z_CAB), P(X_IN, H_BELT, Z_CAB + 0.03),
        "trim")

    # The bed: its sides, liner, and floor over the rear wheels.
    bed_tags = open_tags(False)
    _, tags = mirrored(open_half(0, H_BED, 0), bed_tags)
    body_loft(shell, samples(Z_TAIL, Z_BED, 0.025,
                             arches + end_samples(Z_TAIL, 0.05, -1, 8)),
              lambda z: rounded(mirrored(open_half(z, H_BED, 0),
                                         bed_tags)[0], z),
              tags, paint, caps=("paint", "paint"))
    # The bed's front wall and the tailgate between the sides.
    box(shell, P(-X_IN, H_BED, Z_BED - 0.05), P(X_IN, H_BELT - 0.004, Z_BED),
        "paint")
    box(shell, P(-X_IN, H_BED, Z_TAIL), P(X_IN, H_BELT - 0.004,
                                          Z_TAIL + 0.05), "paint")


def greenhouse(shell, body):
    # The roof, lofted past both windows and cut off by their planes.
    xe = xs(H_EAVE)

    def roof_half(z):
        pts = [(0.0, H_EAVE), (xe, H_EAVE)]
        for dh in (0.020, 0.040):
            pts.append((xs(H_EAVE + dh), H_EAVE + dh))
        xr = xs(H_EAVE + 0.050)
        pts += [(xr - 0.005, H_EAVE + 0.058), (xr - 0.015, H_EAVE + 0.064),
                (xr - 0.030, H_EAVE + 0.068)]
        xt = xr - 0.040
        pts += [(xt * k, H_ROOF + 0.014 * (1 - k * k))
                for k in (1.0, 0.8, 0.6, 0.4, 0.2, 0.0)]
        return pts

    roof_tags = ["headliner"] + ["roof"] * 11

    def clip(p):
        h = p.y + R
        return V((p.x, p.y, max(zrg(h), min(p.z, zws(h)))))

    _, tags = mirrored(roof_half(0), roof_tags)
    roof_zs = samples(zrg(H_EAVE) - 0.06, zws(H_EAVE) + 0.06, 0.02)
    body_loft(shell, roof_zs, lambda z: mirrored(roof_half(z), roof_tags)[0],
              tags,
              lambda tag, z: "headliner" if tag == "headliner" else "paint",
              caps=("paint", "paint"), warp=clip)

    # The back panel round the back window, in the cab's back plane.
    def back(x, h, lift=0.0):
        return P(x, h, zrg(h)) - RG_NORMAL * lift

    def back_quad(x0, x1, h0, h1, mat, lift=0.002):
        start = shell.mark()
        shell.polygon([back(x0, h0, lift), back(x1, h0, lift),
                       back(x1, h1, lift), back(x0, h1, lift)], mat)
        shell.orient(start, lambda c: RG_NORMAL)

    hw0, hw1, xw = H_BELT + 0.07, H_EAVE - 0.06, 0.62
    xb = xs(H_BELT)
    start = shell.mark()
    shell.polygon([back(-xb, H_BELT), back(xb, H_BELT),
                   back(xs(hw0), hw0), back(-xs(hw0), hw0)], "paint")
    shell.polygon([back(-xs(hw1), hw1), back(xs(hw1), hw1),
                   back(xe, H_EAVE), back(-xe, H_EAVE)], "paint")
    for s in (1, -1):
        shell.polygon([back(s * xw, hw0), back(s * xs(hw0), hw0),
                       back(s * xs(hw1), hw1), back(s * xw, hw1)], "paint")
    shell.orient(start, lambda c: RG_NORMAL)
    # Its rubber seal, a hand inside the opening.
    for x0, x1, h0, h1 in ((-xw, xw, hw0, hw0 + 0.025),
                           (-xw, xw, hw1 - 0.025, hw1),
                           (-xw, -xw + 0.025, hw0, hw1),
                           (xw - 0.025, xw, hw0, hw1)):
        back_quad(x0, x1, h0, h1, "rubber", 0.004)

    for s in (1, -1):
        side_n = V((s * SIDE_NORMAL.x, SIDE_NORMAL.y, 0))

        def on_side(z, h, lift=0.004):
            return P(s * xs(h), h, z) + side_n * lift

        # The A-pillar along the windscreen's edge, and the cab's back
        # corner along the back plane.
        for name, z_of, normal, mat, h0 in (
                ("a_pillar", zws, WS_NORMAL, "paint", H_BELT + 0.01),
                ("c_edge", zrg, RG_NORMAL, "paint", H_BELT + 0.01)):
            bis = (side_n + normal).normalized()
            across = (side_n - normal).normalized()
            hs = [h0 + (H_EAVE - 0.012 - h0) * i / 6 for i in range(7)]
            path = [P(s * xs(h), h, z_of(h)) + bis * 0.012 for h in hs]
            part(body, f"{name}{s}", loft([(p, 0.04, 0.02) for p in path],
                                          across, sides=8), M[mat])

        # The back quarter of the cab's side, painted; then the door's
        # window frame and the quarter vent's divider.
        start = shell.mark()
        shell.polygon([on_side(z, h, 0.006) for z, h in
                       ((zrg(H_BELT) + 0.01, H_BELT),
                        (zrg(H_BELT) + 0.24, H_BELT),
                        (zrg(H_EAVE) + 0.20, H_EAVE),
                        (zrg(H_EAVE) + 0.01, H_EAVE))], "paint")
        shell.orient(start, lambda c, n=side_n: n)
        part(body, f"eave_rail{s}", tube(
            [on_side(z, H_EAVE - 0.006, 0.010) for z in
             (zws(H_EAVE) - 0.02, 1.7, zrg(H_EAVE) + 0.02)], 0.011,
            sides=6), M["black"], levels=0)
        part(body, f"divider{s}", tube(
            [on_side(z, h, 0.008) for z, h in
             ((zws(H_BELT + 0.01) - 0.20, H_BELT + 0.01),
              (zws(H_EAVE - 0.02) - 0.12, H_EAVE - 0.02))], FINE,
            sides=6), M["black"], levels=0)
        part(body, f"sill_seal{s}", tube(
            [P(s * (xs(H_BELT) + 0.004), H_BELT + 0.004, z)
             for z in (zrg(H_BELT) + 0.24, 1.8, Z_COWL - 0.02)],
            0.008, sides=6), M["rubber"], levels=0)

    # The cowl and the wipers parked on it.
    part(body, "cowl", prism([(H_BELT - R - 0.01, Z_COWL - 0.02),
                              (H_BELT - R + 0.012, Z_COWL - 0.012),
                              (H_BELT - R + 0.026, Z_COWL + 0.03),
                              (H_BELT - R + 0.016, Z_COWL + 0.07),
                              (H_BELT - R - 0.01, Z_COWL + 0.07)],
                             -0.90, 0.90), M["black"], levels=0)
    for x in (-0.55, 0.12):
        pivot = P(x, H_BELT + 0.03, Z_COWL + 0.035)
        h0 = H_BELT + 0.035
        part(body, f"wiper_arm{x}", tube([pivot, P(x + 0.06, h0 + 0.004,
                                                   zws(h0) + 0.016),
                                          P(x + 0.50, h0 + 0.010,
                                            zws(h0 + 0.010) + 0.012)],
                                         0.010, sides=6), M["black"],
             levels=0)
        part(body, f"wiper_blade{x}", tube(
            [P(x + 0.04, h0 + 0.002, zws(h0 + 0.002) + 0.010),
             P(x + 0.53, h0 + 0.012, zws(h0 + 0.012) + 0.010)], 0.011,
            sides=6), M["rubber"], levels=0)


def panel_lines(shell, body):
    """The doors' gaps, handles, and the bonnet's and tailgate's shut
    lines, laid on the skin."""
    hs_door = [H_SILL + 0.02, 1.40, 1.55, 1.70, 1.80, H_BELT - 0.01]
    for s in (1, -1):
        for z in (Z_COWL - 0.06, Z_CAB + 0.16):
            skin_strip(shell, s, [(z, h) for h in hs_door if
                                  h >= bottom(z) + 0.02], FINE, "seam")
        skin_strip(shell, s, [(z, bottom(z) + 0.035) for z in
                              samples(Z_CAB + 0.16, Z_COWL - 0.06, 0.08)],
                   FINE, "seam")
        # The door's handle, a chrome pull under the window.
        a = skin_point(s, Z_CAB + 0.34, 1.76, 0.004)
        b = skin_point(s, Z_CAB + 0.52, 1.76, 0.004)
        part(body, f"handle{s}", tube([a, (a + b) / 2 + V((s * 0.008, 0, 0)),
                                       b], 0.012, sides=8), M["chrome"])
        # The bonnet's shut line along the wing's crest.
        top_strip(shell, [(s * (half_width(z) - 0.08), z) for z in
                          samples(Z_COWL + 0.075, Z_NOSE - 0.04, 0.05)],
                  FINE, "seam")
        # The fuel filler on the bed's side.
        loop = [(-0.40 + 0.075 * math.cos(math.radians(a)),
                 1.66 + 0.075 * math.sin(math.radians(a)))
                for a in range(0, 361, 20)]
        skin_strip(shell, s, loop, FINE, "seam")
    top_strip(shell, [(x, Z_COWL + 0.075) for x in
                      (-0.92, -0.4, 0.0, 0.4, 0.92)], FINE, "seam")


def flame_outline(layer):
    """The flames' outline in (z, h) on the flank: a body from the nose
    breaking into four tongues that lick back along the doors and the
    bed. `layer` 0 is the outermost, pink; 1 orange; 2 yellow."""
    s = layer
    lo, hi = 1.43 + 0.022 * s, 1.80 - 0.022 * s
    zf = Z_NOSE - 0.10 - 0.10 * s
    zb = 2.10 - 0.06 * s
    tips = (0.55, -0.55, 0.05, -1.20)
    n = len(tips)
    hw = (hi - lo) / (2 * n)
    pts = [(zf, lo)]
    for i in reversed(range(n)):
        hc = lo + hw * (2 * i + 1)
        zt = tips[i] + 0.42 * s
        steps = 16
        for k in range(steps + 1):
            t = k / steps
            if i < n - 1 and k == 0:
                continue
            z = zb + (zt - zb) * t
            curl = 0.045 * math.sin(math.pi * t * 1.3 + 0.6 * i) * t
            pts.append((z, hc + curl - hw * 0.96 * (1 - t) ** 0.75))
        for k in reversed(range(steps)):
            t = k / steps
            z = zb + (zt - zb) * t
            curl = 0.045 * math.sin(math.pi * t * 1.3 + 0.6 * i) * t
            pts.append((z, hc + curl + hw * 0.96 * (1 - t) ** 0.75))
    pts.append((zf, hi))
    # The front rounds off over the nose.
    for k in range(1, 6):
        a = math.pi * k / 6
        pts.append((zf + 0.06 * math.sin(a),
                    (hi + lo) / 2 + (hi - lo) / 2 * math.cos(a)))
    return pts


def flames(shell):
    """Hot-rod flames down both flanks: pink, orange inside it, yellow
    inside that, each a little proud of the last."""
    for s in (1, -1):
        for layer, mat in enumerate(("flame_pink", "flame_orange",
                                     "flame_yellow")):
            lift = 0.003 + 0.0015 * layer
            outline = flame_outline(layer)
            if s < 0:
                outline = list(reversed(outline))
            decal(shell, outline,
                  lambda z, h, s=s, lift=lift: skin_point(s, z, h, lift),
                  mat, steps=4, outward=lambda c, s=s: V((s, 0, 0)))


def front_end(shell, body):
    zf = Z_NOSE
    # The grille: a chrome surround, a black mesh, and bright bars across.
    box(shell, P(-0.50, 1.44, zf - 0.02), P(0.50, 1.74, zf + 0.006),
        "black")
    for i in range(4):
        h = 1.49 + 0.065 * i
        box(shell, P(-0.48, h - 0.012, zf), P(0.48, h + 0.012, zf + 0.014),
            "chrome")
    for lo, hi in (((-0.52, 1.735), (0.52, 1.765)),
                   ((-0.52, 1.415), (0.52, 1.445)),
                   ((-0.52, 1.415), (-0.49, 1.765)),
                   ((0.49, 1.415), (0.52, 1.765))):
        part(body, f"grille_frame{lo}", slab(
            P((lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, zf + 0.014),
            ((hi[0] - lo[0]) / 2, (hi[1] - lo[1]) / 2, 0.014)),
            M["chrome"], levels=0, bevel=0.005)
    for s in (1, -1):
        # Square twin headlamps in chrome bezels, an amber marker under.
        for x in (0.62 * s, 0.82 * s):
            c = P(x, 1.62, zf + 0.004)
            part(body, f"lamp_bezel{x}", slab(c, (0.088, 0.078, 0.012)),
                 M["chrome"], levels=0, bevel=0.012)
            box(shell, c + V((-0.07, -0.06, 0.008)),
                c + V((0.07, 0.06, 0.016)), "lens")
        box(shell, P(min(0.58 * s, 0.86 * s), 1.47, zf - 0.006),
            P(max(0.58 * s, 0.86 * s), 1.52, zf + 0.012), "amber")
    lettering(shell, "MONSTER", 0.09, 0.004, P(0, 1.81, zf + 0.004),
              RIGHT, UP, "chrome")
    plate(shell, P(0, 1.30, zf + 0.12), RIGHT, FORWARD, REGISTRATION)


def lettering(shell, body, size, depth, origin, along, up, mat):
    bodywork.lettering(shell, body, size, depth, origin, along, up, mat,
                       font=FONT)


def rear_end(shell, body):
    zt = Z_TAIL
    back = -FORWARD
    for s in (1, -1):
        # Tall tail lamps on the bed sides' ends: tail, indicator, reverse.
        xi, xo = 0.80 * s, 0.95 * s
        lo, hi = min(xi, xo), max(xi, xo)
        box(shell, P(lo - 0.008, 1.36, zt - 0.008),
            P(hi + 0.008, 1.82, zt + 0.004), "chrome")
        for h0, h1, mat in ((1.58, 1.80, "tail_light"),
                            (1.48, 1.575, "amber"),
                            (1.38, 1.475, "lens")):
            box(shell, P(lo, h0, zt - 0.016), P(hi, h1, zt - 0.006), mat)
    # The tailgate's gaps and its lettering.
    g = FINE / 2
    for lo, hi in (((-X_IN - g, H_BED), (-X_IN + g, H_BELT)),
                   ((X_IN - g, H_BED), (X_IN + g, H_BELT))):
        box(shell, P(lo[0], lo[1], zt - 0.003), P(hi[0], hi[1], zt + 0.001),
            "seam")
    lettering(shell, "MONSTER", 0.22, 0.006, P(0, 1.68, zt - 0.003),
              -RIGHT, UP, "flame_yellow")
    part(body, "tail_handle", slab(P(0, 1.80, zt - 0.008),
                                   (0.12, 0.012, 0.008)), M["chrome"],
         levels=0, bevel=0.004)
    plate(shell, P(0, 1.27, zt - 0.10), -RIGHT, back, REGISTRATION)


def bumper_path(z_end, sign, h, xr=0.98, rc=0.14):
    """The bumpers' line in plan round the nose (sign 1) or the tail."""
    half = [(xr, z_end - sign * 0.30), (xr, z_end - sign * rc)]
    for a in range(1, 6):
        t = math.radians(90 * a / 6)
        half.append((xr - rc + rc * math.cos(t),
                     z_end - sign * rc + sign * rc * math.sin(t)))
    across = [(x, z_end) for x in (xr - rc, 0.4, 0.0, -0.4, -(xr - rc))]
    ring = half + across
    if sign > 0:
        return ([P(-x, h, z) for x, z in ring] +
                [P(x, h, z) for x, z in reversed(half)])
    return ([P(x, h, z) for x, z in ring] +
            [P(-x, h, z) for x, z in reversed(half)])


def bumpers(shell, body):
    """Chrome bumpers round both ends, and a tube bull bar ahead."""
    profile = [(-0.04, -0.10), (0.03, -0.10), (0.05, -0.085),
               (0.058, -0.05), (0.06, 0.0), (0.058, 0.05), (0.05, 0.085),
               (0.03, 0.10), (-0.04, 0.10)]
    for z_end, sign in ((Z_NOSE + 0.07, 1), (Z_TAIL - 0.07, -1)):
        bodywork.sweep(shell, bumper_path(z_end, sign, 1.30), profile,
                       "chrome")
    zb = Z_NOSE + 0.26
    hoop = [P(x, h, zb) for x, h in ((-0.62, 1.20), (-0.60, 1.66),
                                     (-0.48, 1.78), (0.48, 1.78),
                                     (0.60, 1.66), (0.62, 1.20))]
    part(body, "bull_hoop", tube(hoop, 0.036, sides=10), M["chrome"],
         levels=0)
    part(body, "bull_cross", tube([P(-0.60, 1.50, zb), P(0.60, 1.50, zb)],
                                  0.03, sides=10), M["chrome"], levels=0)
    for s in (1, -1):
        part(body, f"bull_leg{s}", tube([P(0.62 * s, 1.22, zb),
                                         P(0.62 * s, 1.22, Z_NOSE + 0.08)],
                                        0.036, sides=10), M["chrome"],
             levels=0)
    # The tow hooks under the bumper.
    for s in (1, -1):
        part(body, f"hook{s}", torus(P(0.40 * s, 1.13, Z_NOSE + 0.10),
                                     RIGHT, UP, 0.05, (0.014, 0.014), 12,
                                     6), M["flame_pink"], levels=0)


def roof_lamps(shell, body):
    """A black bar across the roof's front with four round lamps."""
    top = H_ROOF + 0.014
    for x in (-0.66, 0.66):
        part(body, f"lamp_foot{x}", slab(P(x, top + 0.04, LAMP_Z),
                                         (0.03, 0.04, 0.05)), M["black"],
             levels=0, bevel=0.006)
    part(body, "lamp_bar", tube([P(-0.74, top + 0.09, LAMP_Z),
                                 P(0.74, top + 0.09, LAMP_Z)], 0.028,
                                sides=10), M["black"], levels=0)
    for x in LAMP_XS:
        c = P(x, H_ROOF + 0.17, LAMP_Z + 0.02)
        part(body, f"lamp_can{x}", loft([(c - FORWARD * 0.06, 0.07, 0.07),
                                         (c + FORWARD * 0.02, 0.105, 0.105),
                                         (c + FORWARD * 0.07, 0.105,
                                          0.105)], UP, sides=20),
             M["black"])
        part(body, f"lamp_lens{x}", loft([(c + FORWARD * 0.066, 0.092,
                                           0.092),
                                          (c + FORWARD * 0.072, 0.088,
                                           0.088)], UP, sides=20),
             M["lens"], levels=0)
        part(body, f"lamp_ring{x}", torus(c + FORWARD * 0.07, FORWARD, UP,
                                          0.098, (0.010, 0.008), 24, 6),
             M["chrome"], levels=0)
        part(body, f"lamp_stem{x}", tube([c - UP * 0.06,
                                          P(x, top + 0.09, LAMP_Z)], 0.016,
                                         sides=6), M["black"], levels=0)


def bed_gear(shell, body):
    """The roll bar and the exhaust stacks behind the cab."""
    zr = Z_BED - 0.26
    hoop = [P(x, h, zr) for x, h in ((-0.82, H_BELT), (-0.80, 2.42),
                                     (-0.68, 2.56), (0.68, 2.56),
                                     (0.80, 2.42), (0.82, H_BELT))]
    part(body, "roll_hoop", tube(hoop, 0.040, sides=12), M["chrome"],
         levels=0)
    for s in (1, -1):
        part(body, f"roll_foot{s}", slab(P(0.82 * s, H_BELT + 0.01, zr),
                                         (0.06, 0.012, 0.07)),
             M["chrome"], levels=0, bevel=0.006)
        part(body, f"roll_brace{s}", tube([P(0.80 * s, 2.42, zr),
                                           P(0.82 * s, H_BELT, -1.10)],
                                          0.032, sides=10), M["chrome"],
             levels=0)
        # The exhaust stacks, flared at the top and cut on a slant.
        foot = P(STACK_X * s, H_BED, STACK_Z)
        top = P(STACK_X * s, STACK_TOP, STACK_Z)
        part(body, f"stack{s}", loft([(foot, 0.07, 0.07),
                                      (foot + UP * 0.10, 0.07, 0.07),
                                      (top - UP * 0.25, 0.075, 0.075),
                                      (top, 0.088, 0.088)], RIGHT,
                                     sides=16, close=(True, False)),
             M["chrome"], levels=0)
        part(body, f"stack_bore{s}", loft([(top - UP * 0.004, 0.074,
                                            0.074),
                                           (top - UP * 0.08, 0.066,
                                            0.066)], RIGHT, sides=16),
             M["black"], levels=0)
        part(body, f"heat_shield{s}", loft([(top - UP * 0.95, 0.084,
                                             0.084),
                                            (top - UP * 0.35, 0.084,
                                             0.084)], RIGHT, sides=16),
             M["black"], levels=0)
    # The supercharger through the bonnet: its chrome case, belt drive,
    # and pink scoop.
    zc = 2.66
    hb = top_at(0, zc)
    part(body, "blower", slab(P(0, hb + 0.12, zc), (0.20, 0.14, 0.24)),
         M["chrome"], bevel=0.03)
    for i in range(5):
        part(body, f"blower_rib{i}", slab(P(0, hb + 0.12,
                                            zc - 0.18 + 0.09 * i),
                                          (0.212, 0.142, 0.012)),
             M["chrome"], levels=0, bevel=0.006)
    part(body, "scoop", slab(P(0, hb + 0.36, zc - 0.02),
                             (0.22, 0.10, 0.25)), M["flame_pink"],
         bevel=0.03)
    part(body, "scoop_mouth", slab(P(0, hb + 0.37, zc + 0.23),
                                   (0.17, 0.06, 0.012)), M["black"],
         levels=0, bevel=0.01)
    part(body, "blower_belt", loft([(P(0, hb + 0.04, zc + 0.27), 0.11,
                                     0.06),
                                    (P(0, hb + 0.04, zc + 0.31), 0.11,
                                     0.06)], UP, sides=12), M["black"])


def fittings(shell, body):
    for s in (1, -1):
        # A big chrome West Coast mirror on two stays.
        for h in (H_BELT + 0.05, H_BELT + 0.30):
            part(body, f"mirror_stay{s}{h}", tube(
                [P(s * 0.93, h, Z_COWL - 0.10), P(s * 1.10, h + 0.03,
                                                    Z_COWL - 0.14)],
                0.012, sides=6), M["chrome"], levels=0)
        head = P(s * 1.12, H_BELT + 0.20, Z_COWL - 0.15)
        part(body, f"mirror_head{s}", slab(head, (0.05, 0.19, 0.03)),
             M["chrome"], bevel=0.016)
        part(body, f"mirror_glass{s}", slab(head - FORWARD * 0.032,
                                            (0.04, 0.175, 0.004)),
             M["mirror"], levels=0, bevel=0.003)
        # A tube step under the door.
        part(body, f"step{s}", tube([P(s * 0.90, H_SILL - 0.02, 1.35),
                                     P(s * 0.98, 1.06, 1.38),
                                     P(s * 0.98, 1.06, 1.25),
                                     P(s * 0.90, H_SILL - 0.02, 1.25)],
                                    0.022, sides=8), M["chrome"],
             levels=0)


def coil(top, foot, radius, turns, wire):
    """A helical spring from `foot` to `top`."""
    axis = top - foot
    u = axis.cross(RIGHT if abs(axis.normalized().x) < 0.9 else UP)
    u.normalize()
    v = axis.normalized().cross(u)
    pts = []
    n = int(turns * 12)
    for i in range(n + 1):
        t = i / n
        a = 2 * math.pi * turns * t
        pts.append(foot + axis * t + (u * math.cos(a) + v * math.sin(a)) *
                   radius)
    return tube(pts, wire, sides=6, close=(True, True))


def chassis(shell, body):
    """The frame, the axles on their links, and the coil-overs, all on
    show under the lifted body."""
    for s in (1, -1):
        part(body, f"rail{s}", slab(P(0.50 * s, 0.84, 0.0),
                                    (0.05, 0.08, 2.65)), M["frame"],
             levels=0, bevel=0.01)
        part(body, f"neon{s}", tube([P(0.56 * s, 0.80, -2.3),
                                     P(0.56 * s, 0.80, 2.4)], 0.018,
                                    sides=8), M["neon"], levels=0)
    for z in (-2.55, -1.25, 0.0, 1.25, 2.55):
        part(body, f"cross{z}", slab(P(0, 0.84, z), (0.50, 0.05, 0.05)),
             M["frame"], levels=0, bevel=0.008)
    for tag, az in (("f", AXLE), ("r", -AXLE)):
        part(body, f"axle_{tag}", tube([P(-0.86, R, az), P(0.86, R, az)],
                                       0.07, sides=12), M["frame"],
             levels=0)
        part(body, f"diff_{tag}", blob(P(0.10, R, az), (0.19, 0.18, 0.19),
                                       12, 8), M["chrome"])
        lead = 1 if az > 0 else -1
        for s in (1, -1):
            # Two trailing links from the axle to the frame.
            for h in (0.42, 0.66):
                part(body, f"link_{tag}{s}{h}", tube(
                    [P(0.50 * s, h, az), P(0.50 * s, 0.80,
                                           az - lead * 0.95)],
                    0.03, sides=8), M["chrome"], levels=0)
            # Two coil-overs at each corner: a chrome body inside a
            # cyan spring.
            for dz in (-0.20, 0.20):
                foot = P(0.70 * s, 0.56, az + dz)
                top = P(0.62 * s, 1.18, az + dz * 0.8)
                part(body, f"shock_{tag}{s}{dz}", tube([foot, top], 0.034,
                                                       sides=10),
                     M["chrome"], levels=0)
                part(body, f"spring_{tag}{s}{dz}",
                     coil(top - (top - foot) * 0.12, foot +
                          (top - foot) * 0.30, 0.062, 5.5, 0.013),
                     M["neon"], levels=0)
    # The drive shafts and the engine's sump under the nose.
    part(body, "shaft_f", tube([P(0, 0.80, 1.0), P(0.10, R, AXLE)], 0.04,
                               sides=8), M["chrome"], levels=0)
    part(body, "shaft_r", tube([P(0, 0.80, 0.6), P(0.10, R, -AXLE)], 0.04,
                               sides=8), M["chrome"], levels=0)
    box(shell, P(-0.34, 0.80, 0.6), P(0.34, 0.98, 1.20), "under")
    # The tie rod between the front wheels.
    part(body, "tie_rod", tube([P(-0.92, 0.42, AXLE + 0.22),
                                P(0.92, 0.42, AXLE + 0.22)], 0.025,
                               sides=8), M["frame"], levels=0)


def dashboard(shell, body):
    zf = 2.20
    part(body, "dash", prism([(1.58 - R, zf + 0.02), (1.80 - R, zf),
                              (1.84 - R, zf + 0.035), (1.86 - R, 2.32),
                              (1.87 - R, Z_COWL - 0.02),
                              (1.58 - R, Z_COWL - 0.02)], -0.86, 0.86),
         M["dash"], levels=0, bevel=0.008)
    for dx in (-0.08, 0.08):
        c = P(SEAT + dx, 1.80, zf - 0.002)
        part(body, f"dial{dx}", loft([(c + FORWARD * 0.004, 0.05, 0.05),
                                      (c, 0.048, 0.048)], UP, sides=16),
             M["gauge"], levels=0)
        part(body, f"dial_ring{dx}", torus(c - FORWARD * 0.002, FORWARD, UP,
                                           0.05, (0.005, 0.005), 20, 4),
             M["chrome"], levels=0)
    part(body, "rear_view", slab(P(0, H_EAVE - 0.07,
                                   zws(H_EAVE - 0.07) - 0.07),
                                 (0.12, 0.035, 0.012)), M["black"],
         bevel=0.01)


def glass(coll):
    g = assembly("glass", coll, V((0, 0, 0)), mesh="glass")
    shell = Shell()
    # The windscreen, behind the pillars and under the roof's edge.
    rows = []
    h0 = H_BELT - 0.01
    for i in range(7):
        h = h0 + (H_EAVE + 0.008 - h0) * i / 6
        xe = xs(h) - 0.006
        rows.append([P(xe * (2 * j / 8 - 1), h, zws(h) - 0.005)
                     for j in range(9)])
    start = shell.mark()
    shell.grid(rows, "glass")
    shell.orient(start, lambda c: WS_NORMAL)
    # The back window, in its seal.
    hw0, hw1, xw = H_BELT + 0.07, H_EAVE - 0.06, 0.62
    start = shell.mark()
    shell.polygon([P(x, h, zrg(h)) - RG_NORMAL * 0.003 for x, h in
                   ((-xw, hw0), (xw, hw0), (xw, hw1), (-xw, hw1))],
                  "glass")
    shell.orient(start, lambda c: RG_NORMAL)
    # The doors' windows.
    for s in (1, -1):
        top = H_EAVE - 0.004
        hb = H_BELT - 0.01
        corners = [(zws(hb) - 0.02, hb), (zrg(hb) + 0.22, hb),
                   (zrg(top) + 0.18, top), (zws(top) - 0.02, top)]
        pts = [P(s * (xs(h) - 0.008), h, z) for z, h in corners]
        start = shell.mark()
        shell.polygon(pts, "glass")
        shell.orient(start, lambda c, s=s: V((s, 0, 0)))
    shell.build(g, "glass_panes")


def wheels(coll):
    """The right front wheel exports; the other three only display it."""
    first = assembly("wheel", coll, V((-TRACK, 0, AXLE)), mesh="wheel",
                     point="wheel_fr")
    shell = Shell()
    out = -RIGHT

    def axis_dist(c):
        return c - out * c.dot(out)

    # The balloon tyre's carcass: bead, bulging sidewalls, and a flat
    # crown under the lugs.
    half = 0.29
    crown = 0.468
    tyre = [(0.282, -0.24), (0.30, -0.262), (0.34, -0.282), (0.38, -0.29),
            (0.42, -0.287), (0.448, -0.275), (0.463, -0.255),
            (crown, -0.22), (crown, -0.10), (crown, 0.0), (crown, 0.10),
            (crown, 0.22), (0.463, 0.255), (0.448, 0.275), (0.42, 0.287),
            (0.38, 0.29), (0.34, 0.282), (0.30, 0.262), (0.282, 0.24)]
    start = shell.mark()
    lathe(shell, tyre, "tyre", 72)
    shell.orient(start, lambda c: c - axis_dist(c).normalized() * 0.38)

    def carcass(a):
        """The carcass's radius at the distance `a` across the tread."""
        a = abs(a)
        if a <= 0.22:
            return crown
        k = (a - 0.22) / (half - 0.22)
        return crown - 0.07 * k ** 1.8

    # The paddle lugs, a chevron of two rows of 18, running over the
    # shoulders onto the sidewalls.
    lugs = 18
    for k in range(lugs):
        for side in (-1, 1):
            t0 = 2 * math.pi * (k + (0.5 if side > 0 else 0.0)) / lugs
            stations = [side * (0.025 + (0.285 - 0.025) * i / 6)
                        for i in range(7)]
            width = 2 * math.pi * 0.36 / lugs
            rows = []
            for a in stations:
                skew = 0.55 * abs(a)
                r_in = carcass(a) - 0.004
                r_out = R - 0.0 if abs(a) < 0.215 else \
                    carcass(a) + 0.032 - 0.4 * (abs(a) - 0.215) ** 1.3
                row = []
                for r, t in ((r_in, t0 + skew), (r_in, t0 + skew + width),
                             (r_out, t0 + skew + width),
                             (r_out, t0 + skew)):
                    row.append(out * -a + UP * (r * math.cos(t)) +
                               FORWARD * (r * math.sin(t)))
                rows.append(row)
            start = shell.mark()
            shell.grid(rows, "tyre", wrap=True, smooth=False)
            shell.polygon(rows[0], "tyre")
            shell.polygon(rows[-1], "tyre")
            shell.orient_closed(start)

    # The beadlock wheel: a chrome lip ring bolted round, the barrel, and
    # a dished face with eight round holes, the hub and its nuts.
    lip = [(0.262, 0.245), (0.300, 0.250), (0.312, 0.262), (0.306, 0.276),
           (0.288, 0.280), (0.262, 0.276), (0.255, 0.262)]
    start = shell.mark()
    lathe(shell, lip, "rim", 72)
    shell.orient(start, lambda c: out + axis_dist(c) * 2.0)
    for k in range(16):
        t = 2 * math.pi * (k + 0.5) / 16
        c = out * 0.278 + UP * (0.284 * math.cos(t)) + \
            FORWARD * (0.284 * math.sin(t))
        part(first, f"bead_bolt{k}", loft([(c, 0.011, 0.011),
                                           (c + out * 0.010, 0.011, 0.011),
                                           (c + out * 0.013, 0.007,
                                            0.007)], UP, sides=6),
             M["chrome"], levels=0)
    start = shell.mark()
    lathe(shell, [(0.256, 0.255), (0.256, -0.24), (0.27, -0.25)],
          "rim", 48)
    shell.orient(start, lambda c: -axis_dist(c))
    face_a = 0.17
    r0, r1 = 0.256, 0.085
    holes = []
    for k in range(8):
        t = 2 * math.pi * (k + 0.5) / 8
        cx, cy = 0.17 * math.cos(t), 0.17 * math.sin(t)
        holes.append([(cx + 0.045 * math.cos(2 * math.pi * i / 20),
                       cy + 0.045 * math.sin(2 * math.pi * i / 20))
                      for i in range(20)])
    circles = [[(r * math.cos(2 * math.pi * i / 72),
                 r * math.sin(2 * math.pi * i / 72)) for i in range(72)]
               for r in (r0, r1)]
    flat = [[Vector((x, y, 0)) for x, y in lp] for lp in circles + holes]
    tris = geometry.tessellate_polygon(flat)
    allpts = [p for lp in flat for p in lp]

    def disc_point(p, back=0.0):
        r = math.hypot(p.x, p.y)
        return out * (face_a + (r0 - r) * 0.12 - back) + UP * p.x + \
            FORWARD * p.y

    start = shell.mark()
    shell.mesh([disc_point(p) for p in allpts], tris, "paint", smooth=True)
    shell.orient(start, lambda c: out)
    start = shell.mark()
    shell.mesh([disc_point(p, 0.008) for p in allpts],
               [list(reversed(t)) for t in tris], "paint", smooth=True)
    shell.orient(start, lambda c: -out)
    for loop in holes:
        ring = [Vector((x, y, 0)) for x, y in loop]
        start = shell.mark()
        shell.grid([[disc_point(p) for p in ring],
                    [disc_point(p, 0.008) for p in ring]], "paint",
                   wrap=True)
        c = disc_point(sum(ring, Vector((0, 0, 0))) / len(ring))
        shell.orient(start, lambda q, c=c: c - q)
    a1 = face_a + (r0 - r1) * 0.12
    start = shell.mark()
    lathe(shell, [(r1, a1), (0.08, a1 + 0.02), (0.07, a1 + 0.05),
                  (0.05, a1 + 0.065), (0.0, a1 + 0.07)], "chrome", 32)
    shell.orient(start, lambda c: out)
    for k in range(8):
        t = 2 * math.pi * k / 8
        c = out * (a1 + 0.008) + UP * (0.105 * math.cos(t)) + \
            FORWARD * (0.105 * math.sin(t))
        part(first, f"nut{k}", loft([(c, 0.013, 0.013),
                                     (c + out * 0.014, 0.013, 0.013),
                                     (c + out * 0.018, 0.008, 0.008)],
                                    UP, sides=6), M["chrome"], levels=0)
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
        z = HIP_Z + 0.05
        part(s_asm, f"cushion{s}", slab(P(x, HIP - 0.06, z),
                                        (0.23, 0.055, 0.24)), M["seat"],
             bevel=0.035)
        part(s_asm, f"cushion_insert{s}", slab(P(x, HIP - 0.003, z),
                                               (0.12, 0.004, 0.18)),
             M["seat_insert"], bevel=0.003)
        part(s_asm, f"back{s}", slab(P(x, HIP + 0.30, z - 0.22),
                                     (0.23, 0.33, 0.06),
                                     axes=(RIGHT, back, out)), M["seat"],
             bevel=0.035)
        part(s_asm, f"back_insert{s}", slab(P(x, HIP + 0.30, z - 0.22) +
                                            out * 0.06,
                                            (0.12, 0.24, 0.004),
                                            axes=(RIGHT, back, out)),
             M["seat_insert"], bevel=0.003)
        part(s_asm, f"seat_base{s}", slab(P(x, (H_FLOOR + HIP) / 2 - 0.04,
                                            z),
                                          (0.18, (HIP - H_FLOOR) / 2 - 0.08,
                                           0.20)), M["black"], levels=0)
    part(s_asm, "gear_boot", blob(P(0, H_FLOOR + 0.12, 2.20),
                                  (0.06, 0.04, 0.06), 10, 5), M["black"])
    part(s_asm, "lever", tube([P(0, H_FLOOR + 0.12, 2.20),
                               P(0, H_FLOOR + 0.40, 2.12)], 0.009,
                              sides=6), M["chrome"], levels=0)
    part(s_asm, "knob", blob(P(0, H_FLOOR + 0.42, 2.12),
                             (0.03, 0.03, 0.03), 10, 6), M["flame_pink"])
    for dx, w in ((0.115, 0.035), (0.035, 0.035), (-0.075, 0.025)):
        part(s_asm, f"pedal{dx}", slab(P(SEAT + dx, 1.14, 2.44),
                                       (w, 0.04, 0.006),
                                       axes=(RIGHT, (UP - FORWARD * 0.5)
                                             .normalized(),
                                             (FORWARD + UP * 0.5)
                                             .normalized())),
             M["rubber"], levels=0, bevel=0.003)


def steering(coll):
    """The wheel turns about its column; the column itself stays."""
    hub = P(SEAT, *STEERING_HUB)
    column = assembly("column", coll, V((0, 0, 0)), mesh="column")
    part(column, "shaft", tube([hub + COLUMN * 0.03, hub + COLUMN * 0.30],
                               0.024, sides=8), M["black"], levels=0)
    part(column, "shroud", loft([(hub + COLUMN * 0.06, 0.05, 0.045),
                                 (hub + COLUMN * 0.20, 0.05, 0.05)],
                                RIGHT, sides=8), M["dash"])

    w = assembly("steering_wheel", coll, hub, mesh="steering_wheel",
                 point="steering_hub")
    o = V((0, 0, 0))
    radius = STEERING_RADIUS
    part(w, "rim", torus(o, COLUMN, RIGHT, radius, (0.017, 0.017), 32, 8),
         M["dash"])
    down = RIGHT.cross(COLUMN).normalized()
    spokes = []
    for a in (90, 210, 330):
        t = math.radians(a)
        d = RIGHT * math.cos(t) + down * math.sin(t)
        spokes.append(tube([COLUMN * 0.03 + d * 0.04,
                            d * (radius - 0.008)], 0.012, sides=6))
    part(w, "spokes", merge(*spokes), M["chrome"], levels=0)
    part(w, "boss", loft([(COLUMN * 0.03, 0.05, 0.05),
                          (COLUMN * -0.01, 0.045, 0.045)], RIGHT,
                         sides=16), M["flame_pink"])

    assembly("steering_column", coll, hub + COLUMN, point="steering_column")
    assembly("grip_left", coll, hub + RIGHT * radius, point="grip_left")
    assembly("grip_right", coll, hub - RIGHT * radius, point="grip_right")


if __name__ == "__main__":
    build()
