"""Builds models/rally_car.blend: a Nordic forest rally car of the late
eighties, a two-door saloon of the Volvo 240 and Opel Ascona kind in
Group A trim -- royal blue with a gold stripe, box flares over wide gravel
tyres on gold multi-spoke wheels, a pod of four spot lamps on the bonnet,
red mudflaps, a wing on the boot lid, a roll cage, and the number 7 on
white roundels.

    Blender -b --factory-startup --python tools/figure/rally_car.py

It is built as tools/figure/caddy.py and tools/figure/police_car.py are:
the body lofted from cross sections every few centimetres
(tools/figure/bodywork.py), each run of a section a band of its own so
the shoulder crease, the flares' ledges, and the arches' rolled lips stay
crisp; the nose and the boot closed, and the cabin between them a U of
doors and floor. The greenhouse is planar: side windows in sides that
lean in, the windscreen and the rear window each in one raked plane, and
the roof lofted between them and cut off by both. The stripe, the panel
gaps, and the numbers are laid on the skin, the bumpers swept round the
ends, and the lettering set in Geomini.

The frame is the game's -- x to the driver's left, y up, z forward --
with the origin on the centre line midway between the axles at their
height. Heights in this script are measured from the ground, a wheel
radius below the origin; `P` places them. The wheels, the seats, the
steering wheel, and the pedals stand where mov::rally_car_rig has them.

The gold has a little sheen, which keeps the paint customizer from taking
it for the body's colour.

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
from bodywork import (M, Shell, arch_samples, box,  # noqa: E402
                      end_samples, inset, lathe, make_material,
                      mirrored, plate, prism, samples, smoothstep, sweep,
                      text)
import bodywork  # noqa: E402

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "models", "rally_car.blend")
FONT = os.path.join(ROOT, "fonts", "Geomini-SemiBold.ttf")
# Panel gaps and fine trim, at the chase camera's 7.4 m.
FINE = finest(7.4)

# Key dimensions, metres; heights above the ground.
R = 0.34            # the wheel's radius, a gravel tyre on a 15 in rim
AXLE = 1.32         # the origin to either axle
TRACK_F = 0.80      # the centre line to a wheel's centre
TRACK_R = 0.80
W = 0.86            # half the body's width, between the flares
FLARE = 0.08        # how far the box flares stand out over the wheels
Z_NOSE = 2.08       # the front of the body, behind the bumper
Z_TAIL = -2.02      # the back of the boot lid
Z_COWL = 0.80       # the windscreen's foot, and the doors' front edge
Z_B = -0.38         # the doors' back edge, under the B-pillar
Z_RQ = -0.78        # the quarter windows' back edge
Z_PARCEL = -1.02    # the cabin's back, behind the cage's main hoop
Z_DECK = -1.34      # the rear window's foot on the boot lid
H_DECK = 0.975
H_EAVE = 1.355      # where the roof meets the leaning sides
H_ROOF = 1.415
H_FLOOR = 0.32
X_IN = 0.74         # the door cards
X_HOUSE = 0.52      # the inner faces of the rear wheel housings
SEAT = 0.36         # a front seat's distance from the centre line
WS_SLOPE = 1.40     # the windscreen's run per unit of rise
REGISTRATION = "GRA 777"
NUMBER = "7"

FRONT_ARCH = (AXLE, 0.34, 0.40)     # centre, height of centre, radius
REAR_ARCH = (-AXLE, 0.34, 0.40)

STEERING_HUB_H = 0.80
STEERING_HUB_Z = 0.32
COLUMN = V((0, -0.14, 0.54)).normalized()
STEERING_RADIUS = 0.165

POD_Z = 1.86        # the spot lamps' pod on the bonnet
POD_H = 0.955
WING_Z = -1.86      # the wing's pillars on the boot lid


def P(x, h, z):
    """The model-space point `h` above the ground."""
    return V((x, h - R, z))


def body_loft(*args, **kwargs):
    return bodywork.body_loft(*args, ground=R, **kwargs)


MATERIALS = {
    # Rally blue: a solid gloss under a clear coat.
    "paint": dict(colour=(0.06, 0.22, 0.66), metallic=0.10,
                  roughness=0.26, coat=1.0),
    # The livery's gold, white, and red have a little sheen, which keeps
    # the paint customizer from taking them for the body's colour.
    "gold": dict(colour=(0.95, 0.72, 0.08), metallic=0.5, roughness=0.30,
                 coat=0.7, sheen=0.2),
    "white": dict(colour=(0.93, 0.93, 0.91), roughness=0.35, coat=0.6,
                  sheen=0.2),
    "mudflap": dict(colour=(0.82, 0.10, 0.09), roughness=0.75, sheen=0.2),
    "cage": dict(colour=(0.84, 0.85, 0.86), roughness=0.45, sheen=0.2),
    "black": dict(colour=(0.075, 0.075, 0.08), roughness=0.55),
    "rubber": dict(colour=(0.045, 0.045, 0.05), roughness=0.85),
    # A panel gap at the chase camera's distance is the shadow in the
    # groove between rounded panel edges more than the gap itself.
    "seam": dict(colour=(0.03, 0.10, 0.30), roughness=0.9),
    "tyre": dict(colour=(0.075, 0.07, 0.07), roughness=0.92),
    "under": dict(colour=(0.10, 0.10, 0.10), roughness=0.9),
    "glass": dict(colour=(0.11, 0.14, 0.17), roughness=0.02,
                  transmission=1.0, ior=1.52, tint=(0.80, 0.86, 0.90)),
    "chrome": dict(colour=(0.82, 0.83, 0.85), metallic=1.0,
                   roughness=0.12),
    "mirror": dict(colour=(0.78, 0.80, 0.82), metallic=1.0,
                   roughness=0.02),
    # The gold multi-spoke wheels.
    "alloy": dict(colour=(0.93, 0.70, 0.10), metallic=0.7,
                  roughness=0.28, coat=0.4),
    "hub": dict(colour=(0.24, 0.24, 0.25), metallic=0.5, roughness=0.5),
    "disc": dict(colour=(0.36, 0.34, 0.32), metallic=0.7, roughness=0.6),
    "lens": dict(colour=(0.96, 0.95, 0.88), roughness=0.05,
                 transmission=0.6, emission=0.6, unlit=True),
    "spot": dict(colour=(1.0, 0.96, 0.78), roughness=0.05,
                 transmission=0.6, emission=0.8, unlit=True),
    "amber": dict(colour=(1.0, 0.55, 0.10), roughness=0.1,
                  transmission=0.5, emission=0.6, unlit=True),
    "tail_light": dict(colour=(0.85, 0.10, 0.08), roughness=0.1,
                       transmission=0.5, emission=0.6, unlit=True),
    "reverse": dict(colour=(0.92, 0.92, 0.90), roughness=0.1,
                    transmission=0.5, emission=0.4, unlit=True),
    "trim": dict(colour=(0.16, 0.16, 0.165), roughness=0.7),
    "dash": dict(colour=(0.09, 0.09, 0.095), roughness=0.6),
    "seat": dict(colour=(0.17, 0.17, 0.18), roughness=0.95, sheen=0.5),
    "seat_insert": dict(colour=(0.62, 0.10, 0.09), roughness=0.95,
                        sheen=0.6),
    "headliner": dict(colour=(0.30, 0.30, 0.31), roughness=0.9,
                      sheen=0.3),
    "mat": dict(colour=(0.06, 0.06, 0.06), roughness=0.9),
    "gauge": dict(colour=(0.03, 0.03, 0.035), roughness=0.1),
    "plate": dict(colour=(0.93, 0.93, 0.90), roughness=0.4),
    "ink": dict(colour=(0.04, 0.04, 0.04), roughness=0.5),
}


# Profiles of the body, as functions of the distance z along it.

def ramp(z, zc, r1, r2):
    """1 within r1 of zc, falling smoothly to 0 at r2."""
    return 1.0 - smoothstep(r1, r2, abs(z - zc))


def half_width(z):
    w = W
    rn = 0.10
    if z > Z_NOSE - rn:
        d = min(rn, z - (Z_NOSE - rn))
        w -= rn - math.sqrt(rn * rn - d * d)
    rt = 0.08
    if z < Z_TAIL + rt:
        d = min(rt, (Z_TAIL + rt) - z)
        w -= rt - math.sqrt(rt * rt - d * d)
    return w


def flare(z):
    """How far the box flares stand out over the wheels at z."""
    return FLARE * max(ramp(z, AXLE, 0.45, 0.60), ramp(z, -AXLE, 0.45, 0.60))


def belt(z):
    """The top of the sides: the window sills rising toward the boot, the
    boot lid nearly level behind the rear window, and forward of the
    windscreen the crest of the wings, falling to the nose."""
    if z > Z_COWL:
        t = (z - Z_COWL) / (Z_NOSE - Z_COWL)
        return 0.905 - 0.105 * (0.6 * t + 0.4 * t * t)
    if z > Z_DECK:
        return 0.905 + 0.05 * (Z_COWL - z) / (Z_COWL - Z_DECK)
    return 0.955 + 0.01 * smoothstep(Z_DECK, Z_TAIL, z)


def crease(z):
    """The shoulder's crease, a hand under the belt all along."""
    return belt(z) - 0.11


def arch_top(z, arch):
    zc, hc, r = arch
    d = abs(z - zc)
    return hc + math.sqrt(r * r - d * d) if d < r else None


def sill(z):
    if z > 0:
        return 0.27 + 0.06 * smoothstep(1.75, 2.05, z)
    return 0.27 + 0.08 * smoothstep(-1.75, -2.0, z)


def bottom(z):
    """The lower edge of the sides: the sills, and the arches."""
    h = sill(z)
    for arch in (FRONT_ARCH, REAR_ARCH):
        top = arch_top(z, arch)
        if top is not None:
            h = max(h, top)
    return h


def well(z):
    """How high the wheel wells rise over the underside."""
    return 0.42 * max(ramp(z, AXLE, 0.40, 0.44),
                      ramp(z, -AXLE, 0.40, 0.44))


def rear_house(z):
    return 0.34 * ramp(z, -AXLE, 0.40, 0.44)


H_UNDER = 0.28


def outer(z):
    """The outer skin, bottom to top: the rolled lip under the sill (or
    round the arch), the flank swelling a little to the crease, and above
    it the shoulder leaning in and rounding over."""
    w, hb, hc, ht = half_width(z), bottom(z), crease(z), belt(z)
    # Below the crease the flares stand out; the step back in to the
    # shoulder is the flares' level top.
    wl = w + flare(z)
    lower = [(wl - 0.075, hb), (wl - 0.058, hb + 0.004),
             (wl - 0.046, hb + 0.013), (wl - 0.039, hb + 0.028)]
    h0 = hb + 0.028
    for s in (0.2, 0.4, 0.6, 0.8, 1.0):
        lower.append((wl - 0.039 * (1 - s) ** 1.4, h0 + (hc - h0) * s))
    h1 = ht - 0.022
    upper = [(w, hc)]
    for s in (0.25, 0.5, 0.75, 1.0):
        upper.append((w - 0.004 * s - 0.022 * s ** 1.5,
                      hc + (h1 - hc) * s))
    upper += [(w - 0.038, ht - 0.009), (w - 0.050, ht - 0.002),
              (w - 0.064, ht)]
    return lower, upper


OUTER_TAGS = ["lower"] * 8 + ["upper"] * 7


def closed_half(z):
    """A section of the nose or the boot: the underside, the wheel well,
    the flank, and the bonnet or the lid across the top."""
    lower, upper = outer(z)
    w, ht = half_width(z), belt(z)
    under = [(0.0, H_UNDER), (X_HOUSE + 0.03, H_UNDER),
             (X_HOUSE + 0.03, H_UNDER + well(z))]
    top = [((w - 0.064) * k, ht + 0.022 * (1 - k * k))
           for k in (0.8, 0.6, 0.4, 0.2, 0.0)]
    return under + lower + upper[1:] + top


CLOSED_TAGS = ["under", "well", "well"] + OUTER_TAGS + ["top"] * 5


def top_at(x, z):
    """The bonnet's or the boot lid's height over (x, z)."""
    k = min(1.0, abs(x) / (half_width(z) - 0.064))
    return belt(z) + 0.022 * (1 - k * k)


def cabin_half(z):
    """A section of the cabin: the floor pan, the doors, and inside them
    the door cards and the floor, stepping over the rear wheels."""
    lower, upper = outer(z)
    ht, hs = belt(z), rear_house(z)
    under = [(0.0, H_UNDER), (X_HOUSE + 0.03, H_UNDER),
             (X_HOUSE + 0.03, H_UNDER + well(z))]
    rail = [(X_IN + 0.012, ht), (X_IN + 0.0035, ht - 0.0035),
            (X_IN, ht - 0.012)]
    inside = [(X_IN, H_FLOOR + hs), (X_HOUSE, H_FLOOR + hs),
              (X_HOUSE, H_FLOOR), (0.0, H_FLOOR)]
    return under + lower + upper[1:] + rail + inside


CABIN_TAGS = (["under", "well", "well"] + OUTER_TAGS + ["rail"] * 3 +
              ["inner", "house_top", "house_wall", "floor"])


# The greenhouse.

def xs(h):
    """The leaning sides of the greenhouse, which hold the windows."""
    return 0.80 - 0.30 * (h - 0.905)


SIDE_NORMAL = V((1, 0.30, 0)).normalized()
WS_NORMAL = V((0, WS_SLOPE, 1)).normalized()
RG_SLOPE = 1.20
RG_NORMAL = V((0, RG_SLOPE, -1)).normalized()


def zws(h):
    """The windscreen's plane."""
    return Z_COWL - (h - 0.905) * WS_SLOPE


def zrg(h):
    """The rear window's plane."""
    return Z_DECK + (h - H_DECK) * RG_SLOPE


def window_back(h):
    """The rear doors' windows' back edge, leaning forward as it rises."""
    t = (h - belt(Z_RQ)) / (H_EAVE - belt(Z_RQ))
    return Z_RQ + 0.10 * t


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
    outer skin: a panel gap, a rubbing strip."""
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
    """A strip along `path`, (x, z) pairs, laid on the bonnet or the lid."""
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


def on_door(side, z0, h0, lift=0.003):
    """Places lettering on a door: u along it toward the back of the car
    (read from beside it), v up, d out of the skin."""
    def place(u, v, d):
        z, h = z0 - side * u, h0 + v
        return P(side * (skin_x(z, h)[0] + lift + d), h, z)
    return place


def conformed(shell, body, size, depth, place, mat):
    """Sets `body` in Geomini through `place`, which maps the text's own
    frame (along, up, out of the face) onto a surface."""
    verts, faces = text(body, size, depth, font=FONT, resolution=4)
    shell.mesh([place(v.x, v.y, v.z + depth / 2) for v in verts], faces,
               mat)


# Building.

def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    coll = bpy.data.collections.new("police_car")
    scene.collection.children.link(coll)
    for name, spec in MATERIALS.items():
        M[name] = make_material(name, **spec)

    body = assembly("body", coll, V((0, 0, 0)), mesh="body")
    shell = Shell()
    lofted_body(shell)
    greenhouse(shell, body)
    panel_lines(shell, body)
    livery(shell, body)
    front_end(shell, body)
    rear_end(shell, body)
    bumpers(shell)
    roof_and_wing(shell, body)
    fittings(shell, body)
    underbody(shell, body)
    dashboard(shell, body)
    shell.build(body, "body_shell")

    glass(coll)
    wheels(coll)
    seats(coll)
    steering(coll)

    # The points mov::rally_car_rig and the game's lamps read.
    assembly("seat_driver", coll, P(SEAT, 0.46, -0.22), point="seat_driver")
    assembly("seat_passenger", coll, P(-SEAT, 0.46, -0.22),
             point="seat_passenger")
    for s, tag in ((1, "l"), (-1, "r")):
        side = "left" if s > 0 else "right"
        assembly(f"pedal_{side}", coll, P(SEAT + 0.12 * s, 0.32, 0.66),
                 point=f"pedal_{side}")
        assembly(f"footrest_{side}", coll, P(-SEAT + 0.16 * s, 0.30, 0.64),
                 point=f"footrest_{side}")
        assembly(f"headlight_{tag}", coll, P(0.47 * s, 0.685, Z_NOSE + 0.03),
                 point=f"headlight_{tag}")
        assembly(f"taillight_{tag}", coll, P(0.62 * s, 0.86, Z_TAIL - 0.02),
                 point=f"taillight_{tag}")
        assembly(f"exhaust_{tag}", coll, P(0.46 * s, 0.31, Z_TAIL - 0.09),
                 point=f"exhaust_{tag}")
        assembly(f"pod_{tag}", coll, P(0.13 * s, POD_H, POD_Z + 0.07),
                 point=f"pod_{tag}")
        assembly(f"pod_{tag}{tag}", coll, P(0.38 * s, POD_H, POD_Z + 0.07),
                 point=f"pod_{tag}{tag}")

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=OUT, compress=True)
    print(f"wrote {OUT}: {len(coll.objects)} objects")


def lofted_body(shell):
    arches = []
    for arch in (FRONT_ARCH, REAR_ARCH):
        arches += arch_samples(arch, 0.40, 0.44) + arch_samples(arch, 0.45,
                                                                0.60)

    def closed_ring(z):
        ring, _ = mirrored(closed_half(z), CLOSED_TAGS)
        re = 0.03
        for end, sign in ((Z_NOSE, 1), (Z_TAIL, -1)):
            d = (z - (end - sign * re)) * sign
            if d > 0:
                d = min(re, d)
                ring = inset(ring, re - math.sqrt(re * re - d * d))
        return ring

    _, closed_tags = mirrored(closed_half(Z_COWL), CLOSED_TAGS)

    def paint_nose(tag, z):
        return "under" if tag in ("under", "well") else "paint"

    nose_zs = samples(Z_COWL, Z_NOSE, 0.02,
                      arches + end_samples(Z_NOSE, 0.10, 1, 14) +
                      end_samples(Z_NOSE, 0.03, 1, 8))
    body_loft(shell, nose_zs, closed_ring, closed_tags, paint_nose,
              caps=("dash", "paint"))

    def paint_cabin(tag, z):
        if tag in ("under", "well"):
            return "under"
        if tag in ("inner", "rail"):
            return "trim"
        if tag in ("floor", "house_top", "house_wall"):
            return "mat"
        return "paint"

    cabin_zs = samples(Z_PARCEL, Z_COWL, 0.025, arches + [Z_RQ])
    _, cabin_tags = mirrored(cabin_half(0), CABIN_TAGS)
    body_loft(shell, cabin_zs,
              lambda z: mirrored(cabin_half(z), CABIN_TAGS)[0],
              cabin_tags, paint_cabin, caps=(None, None))

    # The boot, and the parcel shelf under the rear window.
    def paint_boot(tag, z):
        if tag in ("under", "well"):
            return "under"
        if tag == "top":
            return "trim" if z > Z_DECK else "paint"
        return "paint"

    boot_zs = samples(Z_TAIL, Z_PARCEL, 0.025,
                      arches + [Z_DECK] + end_samples(Z_TAIL, 0.08, -1, 12) +
                      end_samples(Z_TAIL, 0.03, -1, 8))
    body_loft(shell, boot_zs, closed_ring, closed_tags, paint_boot,
              caps=("paint", "trim"))


def greenhouse(shell, body):
    # The roof, lofted past both windows and cut off by their planes.
    xe = xs(H_EAVE)

    def roof_half(z):
        pts = [(0.0, H_EAVE), (xe, H_EAVE)]
        for h in (1.372, 1.388):
            pts.append((xs(h), h))
        xr = xs(1.396)
        pts += [(xr - 0.004, 1.404), (xr - 0.013, 1.410),
                (xr - 0.026, 1.414)]
        xt = xr - 0.034
        pts += [(xt * k, H_ROOF + 0.012 * (1 - k * k))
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

    for s in (1, -1):
        side_n = V((s * SIDE_NORMAL.x, SIDE_NORMAL.y, 0))

        def on_side(z, h, lift=0.004):
            return P(s * xs(h), h, z) + side_n * lift

        # The A-pillars, black like the window frames, along the edge
        # between the windscreen and the sides; and the C-pillars' edge
        # along the rear window.
        for name, z_of, normal, mat, h0 in (
                ("a_pillar", zws, WS_NORMAL, "black", 0.915),
                ("c_edge", zrg, RG_NORMAL, "paint", H_DECK + 0.01)):
            bis = (side_n + normal).normalized()
            across = (side_n - normal).normalized()
            hs = [h0, 1.04, 1.12, 1.22, 1.30, 1.35, 1.385]
            path = [P(s * xs(h), h, z_of(h)) + bis * 0.010 for h in hs]
            part(body, f"{name}{s}", loft([(p, 0.032, 0.015) for p in path],
                                          across, sides=8), M[mat])

        # The C-pillar's sail from the quarter window back to the rear
        # window; the B-pillar behind the door's window, black.
        def flat(points, mat, lift):
            start = shell.mark()
            shell.polygon([on_side(z, h, lift) for z, h in points], mat)
            shell.orient(start, lambda c, n=side_n: n)

        sail = [(window_back(h), h) for h in
                (belt(Z_RQ), 1.10, 1.25, H_EAVE)]
        sail += [(zrg(h) + 0.004, h) for h in (H_EAVE, 1.20, 1.05)]
        sail += [(z, belt(z) + 0.002) for z in
                 (zrg(belt(Z_DECK - 0.01)) + 0.004, -1.20, -1.00,
                  Z_RQ - 0.002)]
        flat(sail, "paint", 0.006)
        flat([(Z_B + 0.045, belt(Z_B) + 0.002), (Z_B - 0.045,
                                                 belt(Z_B) + 0.002),
              (Z_B - 0.075, H_EAVE), (Z_B + 0.015, H_EAVE)], "black",
             0.006)

        # The window frames: a black rail under the roof's edge, and
        # rubber along the sills.
        part(body, f"eave_rail{s}", tube(
            [on_side(z, H_EAVE - 0.004, 0.008) for z in
             (zws(H_EAVE) - 0.02, 0.0, -0.4,
              zrg(H_EAVE) + 0.02)], 0.009, sides=6), M["black"], levels=0)
        part(body, f"sill_seal{s}", tube(
            [P(s * (xs(belt(z)) + 0.004), belt(z) + 0.004, z)
             for z in (Z_RQ - 0.01, -0.6, -0.2, 0.3, Z_COWL - 0.02)],
            0.007, sides=6), M["rubber"], levels=0)

    # The cowl's black grille and the wipers parked along it.
    part(body, "cowl", prism([(0.905 - R - 0.01, Z_COWL - 0.02),
                              (0.905 - R + 0.012, Z_COWL - 0.012),
                              (0.905 - R + 0.026, Z_COWL + 0.03),
                              (0.905 - R + 0.016, Z_COWL + 0.07),
                              (0.905 - R - 0.01, Z_COWL + 0.07)],
                             -0.74, 0.74), M["black"], levels=0)
    for x in (-0.46, 0.10):
        pivot = P(x, 0.935, Z_COWL + 0.035)
        h0 = 0.94
        part(body, f"wiper_arm{x}", tube([pivot, P(x + 0.06, h0 + 0.004,
                                                   zws(h0) + 0.016),
                                          P(x + 0.44, h0 + 0.015,
                                            zws(h0 + 0.015) + 0.012)],
                                         0.006, sides=6), M["black"],
             levels=0)
        part(body, f"wiper_blade{x}", tube(
            [P(x + 0.04, h0 + 0.002, zws(h0 + 0.002) + 0.008),
             P(x + 0.47, h0 + 0.018, zws(h0 + 0.018) + 0.008)], 0.007,
            sides=6), M["rubber"], levels=0)


def panel_lines(shell, body):
    """Panel gaps on the skin, the door's handle, and the shut lines of
    the bonnet and the boot lid."""
    for s in (1, -1):
        for z, hs in ((Z_COWL + 0.003, (0.31, 0.42, 0.56, 0.68, 0.79, 0.86,
                                        0.895)),
                      (Z_B, (0.31, 0.42, 0.56, 0.68, 0.79, 0.86, 0.92))):
            skin_strip(shell, s, [(z, h) for h in hs], FINE, "seam")
        skin_strip(shell, s, [(z, 0.322) for z in
                              (Z_B, -0.1, 0.3, Z_COWL)], FINE, "seam")
        # The pull handle at the back of the door, and its lock.
        a, b = skin_point(s, -0.30, 0.845, 0.004), skin_point(s, -0.16, 0.845,
                                                              0.004)
        part(body, f"handle{s}", tube(
            [a, (a + b) / 2 + V((s * 0.006, 0, 0)), b], 0.0085,
            sides=8), M["black"])
        lock = skin_point(s, -0.13, 0.845, 0.002)
        part(body, f"lock{s}", loft([(lock, 0.009, 0.009),
                                     (lock + V((s * 0.005, 0, 0)), 0.008,
                                      0.008)], UP, sides=10), M["chrome"],
             levels=0)
        # The bonnet's shut line along the wing's crest, and the boot
        # lid's along the quarter's.
        top_strip(shell, [(s * (half_width(z) - 0.074), z) for z in
                          samples(Z_COWL + 0.075, Z_NOSE - 0.03, 0.05)],
                  FINE, "seam")
        top_strip(shell, [(s * (half_width(z) - 0.074), z) for z in
                          samples(Z_TAIL + 0.03, Z_DECK - 0.04, 0.05)],
                  FINE, "seam")
    top_strip(shell, [(x, Z_COWL + 0.075) for x in
                      (-0.78, -0.4, 0.0, 0.4, 0.78)], FINE, "seam")
    top_strip(shell, [(x, Z_DECK - 0.04) for x in
                      (-0.78, -0.4, 0.0, 0.4, 0.78)], FINE, "seam")
    # The fuel filler, on the right quarter behind the quarter window.
    loop = [(-1.50 + 0.06 * math.cos(math.radians(a)),
             0.86 + 0.06 * math.sin(math.radians(a)))
            for a in range(0, 361, 20)]
    skin_strip(shell, -1, loop, FINE, "seam")


def livery(shell, body):
    """The gold stripe along the shoulder, nose to tail, and the number
    on a white roundel on each door and on the bonnet."""
    for s in (1, -1):
        for h, width in ((0.035, 0.045), (0.072, FINE)):
            skin_strip(shell, s, [(z, crease(z) + h) for z in
                                  samples(Z_TAIL + 0.06, Z_NOSE - 0.08,
                                          0.05)], width, "gold", 0.003)
        place = on_door(s, 0.22, 0.56)

        def flat(points, mat, d):
            start = shell.mark()
            shell.polygon([place(u, v, d) for u, v in points], mat)
            shell.orient(start, lambda c, s=s: V((s, 0, 0)))

        flat([(0.15 * math.cos(math.radians(a)),
               0.15 * math.sin(math.radians(a))) for a in range(0, 360, 10)],
             "white", 0.001)
        conformed(shell, NUMBER, 0.24, 0.0015,
                  lambda u, v, d: place(u, v, d + 0.002), "ink")

    def on_bonnet(u, v, d):
        x, z = u, 1.30 - v
        return P(x, top_at(x, z) + 0.0015 + d, z)

    start = shell.mark()
    shell.polygon([on_bonnet(0.13 * math.cos(math.radians(a)),
                             0.13 * math.sin(math.radians(a)), 0)
                   for a in range(0, 360, 10)], "white")
    shell.orient(start, lambda c: UP)
    conformed(shell, NUMBER, 0.20, 0.0015,
              lambda u, v, d: on_bonnet(u, v, d + 0.002), "ink")


def front_end(shell, body):
    zf = Z_NOSE
    # The grille: a black panel and its bars between the headlamps.
    box(shell, P(-0.27, 0.575, zf - 0.02), P(0.27, 0.765, zf + 0.006),
        "black")
    for i in range(6):
        h = 0.60 + 0.03 * i
        box(shell, P(-0.25, h - FINE / 2, zf), P(0.25, h + FINE / 2,
                                                 zf + 0.012), "trim")
    for s in (1, -1):
        # The headlamps in black bezels, and the indicators beside them.
        x0, x1 = 0.300 * s, 0.640 * s
        box(shell, P(min(x0, x1) - 0.01, 0.605, zf - 0.01),
            P(max(x0, x1) + 0.01, 0.765, zf + 0.008), "black")
        box(shell, P(min(x0, x1), 0.617, zf), P(max(x0, x1), 0.753,
                                                 zf + 0.016), "lens")
        box(shell, P(min(0.655 * s, 0.74 * s), 0.617, zf - 0.004),
            P(max(0.655 * s, 0.74 * s), 0.753, zf + 0.010), "amber")
    # The intake under the plate, and the plate.
    box(shell, P(-0.42, 0.315, zf + 0.05), P(0.42, 0.335, zf + 0.067),
        "black")
    plate(shell, P(0, 0.395, zf + 0.072), RIGHT, FORWARD, REGISTRATION)
    # The pod of four spot lamps on the front of the bonnet.
    pod = P(0, POD_H, POD_Z)
    part(body, "pod", slab(pod, (0.50, 0.075, 0.06)), M["black"],
         bevel=0.03)
    for s in (1, -1):
        part(body, f"pod_foot{s}", slab(P(0.30 * s, POD_H - 0.08, POD_Z),
                                        (0.03, 0.03, 0.04)), M["black"],
             levels=0, bevel=0.008)
        for x in (0.13, 0.38):
            c = P(x * s, POD_H, POD_Z + 0.06)
            part(body, f"spot_rim{s}{x}", torus(c, FORWARD, UP, 0.064,
                                                (0.008, 0.008), 28, 6),
                 M["chrome"], levels=0)
            part(body, f"spot{s}{x}", loft([(c - FORWARD * 0.006, 0.062,
                                             0.062),
                                            (c + FORWARD * 0.004, 0.058,
                                             0.058),
                                            (c + FORWARD * 0.008, 0.030,
                                             0.030)], UP, sides=24),
                 M["spot"], levels=0)


def rear_end(shell, body):
    zt = Z_TAIL
    back = -FORWARD
    for s in (1, -1):
        # The tail lamps in their black frames: the tail and stop lamp,
        # the indicator, the reversing lamp.
        xi, xo = 0.48 * s, 0.765 * s
        lo, hi = min(xi, xo), max(xi, xo)
        box(shell, P(lo - 0.008, 0.692, zt - 0.006),
            P(hi + 0.008, 0.918, zt + 0.004), "black")
        for h0, h1, mat in ((0.812, 0.908, "tail_light"),
                            (0.756, 0.806, "amber"),
                            (0.700, 0.750, "reverse")):
            box(shell, P(lo, h0, zt - 0.014), P(hi, h1, zt - 0.004), mat)
        # Twin tail pipes under the bumper.
        tip = P(0.46 * s, 0.31, zt - 0.09)
        part(body, f"tail_pipe{s}", tube([P(0.30 * s, 0.27, -1.2),
                                          P(0.44 * s, 0.29, -1.9), tip],
                                         0.034, sides=12), M["chrome"],
             levels=0)
        # The red mudflaps behind each wheel.
        for z in (AXLE - 0.42, -AXLE - 0.42):
            part(body, f"mudflap{s}{z}", slab(P(0.82 * s, 0.22, z),
                                              (0.10, 0.15, 0.006)),
                 M["mudflap"], levels=0, bevel=0.004)
    # The boot lid's gap round the plate panel between the lamps.
    g = FINE / 2
    for lo, hi in (((-0.47 - g, 0.7 - g), (0.47 + g, 0.7 + g)),
                   ((-0.47 - g, 0.7), (-0.47 + g, 0.93)),
                   ((0.47 - g, 0.7), (0.47 + g, 0.93))):
        box(shell, P(lo[0], lo[1], zt - 0.003), P(hi[0], hi[1], zt + 0.001),
            "seam")
    box(shell, P(-0.29, 0.645, zt - 0.004), P(0.29, 0.795, zt + 0.002),
        "black")
    plate(shell, P(0, 0.72, zt - 0.008), -RIGHT, back, REGISTRATION)
    part(body, "tail_handle", slab(P(0, 0.815, zt - 0.006),
                                   (0.09, 0.008, 0.005)), M["chrome"],
         levels=0, bevel=0.003)


def bumper_path(z_end, sign, h):
    """The bumpers' line in plan round the nose (sign 1) or the tail
    (-1), from one wheel arch round to the other."""
    xr, rc = 0.83, 0.20
    half = [(xr, sign * z) for z in (1.76, abs(z_end) - rc)]
    for a in range(1, 9):
        t = math.radians(90 * a / 9)
        half.append((xr - rc + rc * math.cos(t),
                     z_end - sign * rc + sign * rc * math.sin(t)))
    across = [(x, z_end) for x in (xr - rc, 0.3, 0.0, -0.3, -(xr - rc))]
    ring = half + across
    if sign > 0:
        return ([P(-x, h, z) for x, z in ring] +
                [P(x, h, z) for x, z in reversed(half)])
    return ([P(x, h, z) for x, z in ring] +
            [P(-x, h, z) for x, z in reversed(half)])


def bumpers(shell):
    """Body-coloured bumpers wrapping round to the arches, with a black
    lip under each."""
    body = [(-0.05, -0.13), (0.035, -0.13), (0.05, -0.115), (0.058, -0.08),
            (0.06, -0.03), (0.06, 0.06), (0.056, 0.10), (0.045, 0.122),
            (0.025, 0.13), (-0.05, 0.13)]
    lip = [(-0.04, -0.018), (0.04, -0.018), (0.045, 0.0), (0.04, 0.018),
           (-0.04, 0.018)]
    for z_end, sign in ((Z_NOSE + 0.005, 1), (Z_TAIL - 0.005, -1)):
        sweep(shell, bumper_path(z_end, sign, 0.43), body, "paint")
        sweep(shell, bumper_path(z_end, sign, 0.30), lip, "black")


def roof_and_wing(shell, body):
    """The roof's air scoop and aerial, and the wing on the boot lid."""
    part(body, "scoop", prism([(H_ROOF + 0.010 - R, 0.05),
                               (H_ROOF + 0.012 - R, -0.30),
                               (H_ROOF + 0.060 - R, -0.30),
                               (H_ROOF + 0.040 - R, -0.12)], -0.16, 0.16),
         M["paint"], levels=0, bevel=0.01)
    part(body, "scoop_mouth", slab(P(0, H_ROOF + 0.036, -0.302),
                                   (0.14, 0.018, 0.004)), M["black"],
         levels=0)
    foot = P(0.24, H_ROOF + 0.006, -0.60)
    part(body, "aerial_base", loft([(foot, 0.016, 0.016),
                                    (foot + UP * 0.03, 0.010, 0.010)],
                                   RIGHT, sides=10), M["black"])
    part(body, "aerial", tube([foot + UP * 0.03,
                               foot + UP * 0.55 - FORWARD * 0.05], 0.004,
                              sides=6), M["black"], levels=0)
    top = top_at(0.55, WING_Z)
    for s in (1, -1):
        part(body, f"wing_post{s}", slab(P(0.55 * s, top + 0.09, WING_Z),
                                         (0.018, 0.09, 0.07)), M["black"],
             levels=0, bevel=0.008)
        part(body, f"wing_end{s}", slab(P(0.80 * s, top + 0.20,
                                          WING_Z - 0.04),
                                        (0.008, 0.07, 0.14)), M["gold"],
             levels=0, bevel=0.006)
    tilt = (FORWARD + UP * 0.12).normalized()
    part(body, "wing", slab(P(0, top + 0.19, WING_Z - 0.04),
                            (0.79, 0.014, 0.13),
                            axes=(RIGHT, tilt.cross(RIGHT) * -1, tilt)),
         M["paint"], levels=0, bevel=0.010)


def fittings(shell, body):
    for s in (1, -1):
        # The wing mirror at the front window's corner: a black foot and
        # arm, a housing in the body's colour, and its glass.
        foot = P(s * 0.80, 0.955, Z_COWL - 0.09)
        part(body, f"mirror_foot{s}", slab(foot, (0.014, 0.034, 0.05)),
             M["black"], bevel=0.008)
        part(body, f"mirror_arm{s}", tube([foot + V((s * 0.01, 0.01, 0)),
                                           P(s * 0.88, 0.99, 0.70)], 0.012,
                                          sides=8), M["black"])
        head = P(s * 0.945, 1.005, 0.69)
        part(body, f"mirror_head{s}", slab(head, (0.08, 0.055, 0.032)),
             M["paint"], bevel=0.014)
        part(body, f"mirror_glass{s}", slab(head - FORWARD * 0.030,
                                            (0.068, 0.044, 0.004)),
             M["mirror"], levels=0, bevel=0.003)


def underbody(shell, body):
    # The engine and gearbox across the front, the shafts to the wheels,
    # and the rear axle.
    box(shell, P(-0.40, 0.29, 1.30), P(0.40, 0.60, 1.95), "under")
    for s in (1, -1):
        part(body, f"driveshaft{s}", tube([P(0.10 * s, R, AXLE),
                                           P(0.66 * s, R, AXLE)], 0.022,
                                          sides=8), M["disc"], levels=0)
    part(body, "rear_axle", tube([P(-0.64, R, -AXLE), P(0.64, R, -AXLE)],
                                 0.035, sides=8), M["under"], levels=0)


def dashboard(shell, body):
    zf = 0.50
    part(body, "dash", prism([(0.60 - R, zf + 0.02), (0.86 - R, zf),
                              (0.895 - R, zf + 0.035), (0.905 - R, 0.64),
                              (0.91 - R, Z_COWL - 0.03),
                              (0.60 - R, Z_COWL - 0.03)], -0.72, 0.72),
         M["dash"], levels=0, bevel=0.008)
    part(body, "binnacle", slab(P(SEAT, 0.925, 0.56), (0.17, 0.03, 0.06)),
         M["dash"], bevel=0.02)
    for dx in (-0.075, 0.075):
        c = P(SEAT + dx, 0.865, zf - 0.002)
        part(body, f"dial{dx}", loft([(c + FORWARD * 0.004, 0.046, 0.046),
                                      (c, 0.044, 0.044)], UP, sides=16),
             M["gauge"], levels=0)
        part(body, f"dial_ring{dx}", torus(c - FORWARD * 0.002, FORWARD, UP,
                                           0.046, (0.004, 0.004), 20, 4),
             M["chrome"], levels=0)
    part(body, "console", slab(P(0, 0.62, 0.46), (0.12, 0.24, 0.05)),
         M["dash"], bevel=0.02)
    # The co-driver's trip meter on the dash before the passenger.
    part(body, "tripmeter", slab(P(-SEAT, 0.93, 0.52), (0.09, 0.03, 0.04)),
         M["black"], bevel=0.006)
    part(body, "tripmeter_face", slab(P(-SEAT, 0.93, 0.479),
                                      (0.075, 0.02, 0.003)), M["gauge"],
         levels=0)
    for x in (-0.55, -0.16, 0.16, 0.58):
        part(body, f"vent{x}", slab(P(x, 0.84, zf - 0.004),
                                    (0.05, 0.022, 0.005)), M["black"],
             levels=0)
    part(body, "rear_view", slab(P(0, 1.29, zws(1.29) - 0.06),
                                 (0.11, 0.03, 0.012)), M["black"],
         bevel=0.01)
    for s in (1, -1):
        part(body, f"visor{s}", slab(P(s * 0.32, 1.33, zws(1.33) - 0.08),
                                     (0.23, 0.008, 0.075)), M["headliner"],
             bevel=0.006)


def glass(coll):
    g = assembly("glass", coll, V((0, 0, 0)), mesh="glass")
    shell = Shell()
    # The windscreen and the rear window, behind the pillars and under
    # the roof's edges.
    for z_of, normal, h0, dz in ((zws, WS_NORMAL, 0.895, -0.005),
                                 (zrg, RG_NORMAL, H_DECK - 0.01, 0.005)):
        rows = []
        for i in range(7):
            h = h0 + (H_EAVE + 0.008 - h0) * i / 6
            xe = xs(h) - 0.006
            rows.append([P(xe * (2 * j / 8 - 1), h, z_of(h) + dz)
                         for j in range(9)])
        start = shell.mark()
        shell.grid(rows, "glass")
        shell.orient(start, lambda c, n=normal: n)
    # The side windows, one pane each side in the leaning sides, which
    # the pillars stand on.
    for s in (1, -1):
        top = H_EAVE - 0.004
        corners = [(zws(belt(Z_COWL) - 0.01) - 0.02, belt(Z_COWL) - 0.01)]
        corners += [(z, belt(z) - 0.01) for z in (0.3, -0.3, -0.9, -1.3)]
        hb = belt(-1.55) - 0.01
        corners += [(zrg(hb) + 0.02, hb), (zrg(top) + 0.02, top),
                    (zws(top) - 0.02, top)]
        pts = [P(s * (xs(h) - 0.008), h, z) for z, h in corners]
        start = shell.mark()
        shell.polygon(pts, "glass")
        shell.orient(start, lambda c, s=s: V((s, 0, 0)))
    shell.build(g, "glass_panes")


def wheels(coll):
    """The right front wheel exports; the other three only display it."""
    first = assembly("wheel", coll, V((-TRACK_F, 0, AXLE)), mesh="wheel",
                     point="wheel_fr")
    shell = Shell()
    out = -RIGHT
    grow = R / 0.3075  # drawn at the saloon's size, then scaled

    def wpart(name, cage, mat, **kw):
        cage.verts = [v * grow for v in cage.verts]
        part(first, name, cage, mat, **kw)

    def facing(start, toward):
        shell.orient(start, toward)

    def axis_dist(c):
        return c - out * c.dot(out)

    # The tyre, its sidewalls rounding to the tread, and the tread blocks.
    tyre = [(0.186, -0.082), (0.198, -0.092), (0.222, -0.097),
            (0.250, -0.098), (0.276, -0.093), (0.292, -0.083),
            (0.299, -0.068), (0.300, -0.03), (0.300, 0.0), (0.300, 0.03),
            (0.299, 0.068), (0.292, 0.083), (0.276, 0.093), (0.250, 0.098),
            (0.222, 0.097), (0.198, 0.092), (0.186, 0.082)]
    start = shell.mark()
    lathe(shell, tyre, "tyre", 72)
    facing(start, lambda c: c - axis_dist(c).normalized() * 0.243)
    blocks = 56
    for k in range(blocks):
        for row, (a0, a1, shift) in enumerate(((-0.088, -0.034, 0.0),
                                               (-0.026, 0.026, 0.5),
                                               (0.034, 0.088, 0.0))):
            t0 = 2 * math.pi * (k + shift) / blocks
            t1 = t0 + 2 * math.pi * 0.78 / blocks
            start = shell.mark()
            pts = []
            for r in (0.2995, 0.3075):
                for a in (a0, a1):
                    for t in (t0, t1):
                        pts.append(out * -a + UP * (r * math.cos(t)) +
                                   FORWARD * (r * math.sin(t)))
            for f in ((0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1),
                      (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)):
                shell.polygon([pts[i] for i in f], "tyre")
            shell.orient_closed(start)

    # The alloy: its lip and barrel, then a dished face of five broad
    # spokes between five openings, the hub with its nuts, and a cap.
    rim = [(0.182, 0.070), (0.191, 0.080), (0.199, 0.082), (0.202, 0.078),
           (0.197, 0.072), (0.188, 0.070), (0.182, 0.060), (0.174, 0.055),
           (0.168, 0.054)]
    start = shell.mark()
    lathe(shell, rim, "alloy", 72)
    facing(start, lambda c: out + axis_dist(c) * 2.0)
    start = shell.mark()
    lathe(shell, [(0.186, 0.060), (0.186, -0.080), (0.196, -0.086)],
          "alloy", 48)
    facing(start, lambda c: -axis_dist(c))
    r0, r1 = 0.168, 0.068

    def dish(r):
        return 0.054 + (r0 - r) * 0.07

    holes = []
    for k in range(5):
        t = 2 * math.pi * (k + 0.5) / 5
        loop = []
        for i in range(20):
            u = 2 * math.pi * i / 20
            rr = 0.124 + 0.035 * math.cos(u)
            half = 0.22 + 2.2 * (rr - 0.089)
            loop.append((rr, t + half * math.sin(u)))
        holes.append(loop)
    circles = [[(r, 2 * math.pi * i / 72) for i in range(72)]
               for r in (r0, r1)]
    flat = [[Vector((r * math.cos(t), r * math.sin(t), 0)) for r, t in lp]
            for lp in circles + holes]
    tris = geometry.tessellate_polygon(flat)
    allpts = [p for lp in flat for p in lp]

    def disc_point(p, back=0.0):
        r = math.hypot(p.x, p.y)
        return out * (dish(r) - back) + UP * p.x + FORWARD * p.y

    start = shell.mark()
    shell.mesh([disc_point(p) for p in allpts], tris, "alloy", smooth=True)
    facing(start, lambda c: out)
    start = shell.mark()
    shell.mesh([disc_point(p, 0.006) for p in allpts],
               [list(reversed(t)) for t in tris], "alloy", smooth=True)
    facing(start, lambda c: -out)
    # The openings' sides, so the spokes have depth.
    for loop in holes:
        ring = [Vector((r * math.cos(t), r * math.sin(t), 0)) for r, t in loop]
        start = shell.mark()
        shell.grid([[disc_point(p) for p in ring],
                    [disc_point(p, 0.006) for p in ring]], "alloy",
                   wrap=True)
        c = sum(ring, Vector((0, 0, 0))) / len(ring)
        facing(start, lambda q, c=disc_point(c): c - q)
    centre = [(r1, dish(r1)), (0.064, dish(r1) + 0.004),
              (0.056, dish(r1) + 0.008), (0.046, dish(r1) + 0.010)]
    start = shell.mark()
    lathe(shell, centre, "alloy", 48)
    facing(start, lambda c: out)
    cap = [(0.046, dish(r1) + 0.010), (0.040, dish(r1) + 0.013),
           (0.028, dish(r1) + 0.015), (0.0, dish(r1) + 0.016)]
    start = shell.mark()
    lathe(shell, cap, "hub", 32)
    facing(start, lambda c: out)
    for k in range(5):
        t = 2 * math.pi * k / 5
        c = out * (dish(r1) + 0.008) + UP * (0.052 * math.cos(t)) + \
            FORWARD * (0.052 * math.sin(t))
        wpart(f"nut{k}", loft([(c, 0.0085, 0.0085),
                                     (c + out * 0.008, 0.0085, 0.0085),
                                     (c + out * 0.011, 0.005, 0.005)],
                                    UP, sides=6), M["chrome"], levels=0)
    # The brake disc and its caliper behind the spokes.
    start = shell.mark()
    lathe(shell, [(0.0, 0.020), (0.145, 0.020), (0.148, 0.012),
                  (0.148, -0.010), (0.0, -0.010)], "disc", 40)
    shell.orient_closed(start)
    wpart("caliper", slab(out * 0.008 + UP * 0.10 - FORWARD * 0.10,
                                (0.025, 0.05, 0.035),
                                axes=(RIGHT, (UP - FORWARD).normalized(),
                                      (UP + FORWARD).normalized())),
         M["black"], bevel=0.008)
    shell.verts = [v * grow for v in shell.verts]
    shell.build(first, "wheel_parts")

    for tag, x, z in (("fl", TRACK_F, AXLE), ("rr", -TRACK_R, -AXLE),
                      ("rl", TRACK_R, -AXLE)):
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
    back = (UP - FORWARD * 0.10).normalized()
    out = RIGHT.cross(back)
    for s in (-1, 1):
        x = SEAT * s
        # A bucket: the cushion and back between high side bolsters.
        part(s_asm, f"cushion{s}", slab(P(x, 0.41, -0.19),
                                        (0.22, 0.05, 0.23)), M["seat"],
             bevel=0.035)
        part(s_asm, f"cushion_insert{s}", slab(P(x, 0.461, -0.19),
                                               (0.12, 0.004, 0.18)),
             M["seat_insert"], bevel=0.003)
        part(s_asm, f"back{s}", slab(P(x, 0.80, -0.38), (0.22, 0.36, 0.06),
                                     axes=(RIGHT, back, out)), M["seat"],
             bevel=0.035)
        part(s_asm, f"back_insert{s}", slab(P(x, 0.78, -0.38) + out * 0.06,
                                            (0.11, 0.24, 0.004),
                                            axes=(RIGHT, back, out)),
             M["seat_insert"], bevel=0.003)
        for b in (1, -1):
            part(s_asm, f"bolster{s}{b}", slab(
                P(x + 0.20 * b, 0.82, -0.36) + out * 0.06,
                (0.03, 0.30, 0.07), axes=(RIGHT, back, out)), M["seat"],
                bevel=0.025)
        part(s_asm, f"seat_base{s}", slab(P(x, 0.34, -0.19),
                                          (0.17, 0.02, 0.19)), M["black"],
             levels=0)
    # The gear lever and the hydraulic handbrake between the seats.
    part(s_asm, "gear_boot", blob(P(0, 0.34, 0.20), (0.05, 0.03, 0.05), 10,
                                  5), M["black"])
    part(s_asm, "lever", tube([P(0, 0.34, 0.20), P(0, 0.56, 0.16)],
                              0.008, sides=6), M["black"], levels=0)
    part(s_asm, "knob", blob(P(0, 0.58, 0.16), (0.024, 0.024, 0.024), 10,
                             6), M["black"])
    part(s_asm, "handbrake", tube([P(0.12, 0.34, 0.06), P(0.12, 0.62, 0.0)],
                                  0.012, sides=6), M["mudflap"], levels=0)
    for dx, w in ((0.115, 0.035), (0.035, 0.035), (-0.075, 0.025)):
        x = SEAT + dx
        part(s_asm, f"pedal{dx}", slab(P(x, 0.38, 0.68),
                                       (w, 0.035, 0.006),
                                       axes=(RIGHT, (UP - FORWARD * 0.5)
                                             .normalized(),
                                             (FORWARD + UP * 0.5)
                                             .normalized())),
             M["rubber"], levels=0, bevel=0.003)
    # The roll cage: the main hoop behind the seats, its diagonal, the
    # stays back to the rear wheel housings, and the bars along the
    # windscreen's pillars to the front of the floor.
    hoop_z = -0.60
    xb, xt, ht = 0.66, 0.54, H_EAVE - 0.06
    hoop = ([P(xb, H_FLOOR, hoop_z), P(xt, ht - 0.06, hoop_z)] +
            [P(xt * math.cos(math.radians(a)), ht, hoop_z)
             for a in (20, 60, 90, 120, 160)] +
            [P(-xt, ht - 0.06, hoop_z), P(-xb, H_FLOOR, hoop_z)])
    bars = [tube(hoop, 0.020, sides=8),
            tube([P(xb, H_FLOOR + 0.02, hoop_z), P(-xt, ht - 0.06, hoop_z)],
                 0.018, sides=8)]
    for s in (1, -1):
        bars.append(tube([P(s * (xt - 0.02), ht - 0.04, hoop_z),
                          P(s * 0.56, H_DECK - 0.02, Z_PARCEL - 0.10)],
                         0.018, sides=8))
        bars.append(tube([P(s * (xt - 0.01), ht - 0.02, hoop_z + 0.02),
                          P(s * (xs(ht) - 0.07), ht - 0.02,
                            zws(ht) - 0.10),
                          P(s * 0.66, H_FLOOR + 0.30, Z_COWL - 0.12),
                          P(s * 0.66, H_FLOOR, Z_COWL - 0.18)], 0.018,
                         sides=8))
        # The door bar, crossing the door's opening low down.
        bars.append(tube([P(s * 0.66, H_FLOOR + 0.18, hoop_z + 0.02),
                          P(s * 0.66, H_FLOOR + 0.24, Z_COWL - 0.18)],
                         0.016, sides=8))
    part(s_asm, "cage", merge(*bars), M["cage"], levels=0)


def steering(coll):
    """The wheel turns about its column; the column itself stays."""
    hub = P(SEAT, STEERING_HUB_H, STEERING_HUB_Z)
    column = assembly("column", coll, V((0, 0, 0)), mesh="column")
    part(column, "shaft", tube([hub + COLUMN * 0.03, hub + COLUMN * 0.30],
                               0.022, sides=8), M["black"], levels=0)
    part(column, "shroud", loft([(hub + COLUMN * 0.06, 0.05, 0.045),
                                 (hub + COLUMN * 0.22, 0.05, 0.05)],
                                RIGHT, sides=8), M["dash"])

    w = assembly("steering_wheel", coll, hub, mesh="steering_wheel",
                 point="steering_hub")
    o = V((0, 0, 0))
    radius = STEERING_RADIUS
    part(w, "rim", torus(o, COLUMN, RIGHT, radius, (0.016, 0.016), 32, 8),
         M["dash"])
    down = RIGHT.cross(COLUMN).normalized()
    spokes = []
    for a in (12, 168, 68, 112):
        t = math.radians(a)
        d = RIGHT * math.cos(t) + down * math.sin(t)
        spokes.append(tube([COLUMN * 0.035 + d * 0.05,
                            d * (radius - 0.008)], 0.010, sides=6))
    part(w, "spokes", merge(*spokes), M["dash"], levels=0)
    part(w, "pad", slab(COLUMN * 0.05, (0.075, 0.06, 0.025),
                        axes=(RIGHT, down, COLUMN)), M["dash"], bevel=0.02)

    assembly("steering_column", coll, hub + COLUMN, point="steering_column")
    assembly("grip_left", coll, hub + RIGHT * radius, point="grip_left")
    assembly("grip_right", coll, hub - RIGHT * radius, point="grip_right")


if __name__ == "__main__":
    build()
