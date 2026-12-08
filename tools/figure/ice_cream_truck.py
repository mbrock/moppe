"""Builds models/ice_cream_truck.blend: a glassbil, a bonneted van of the
sixties turned ice cream truck -- mint below and vanilla above a pink
stripe, a serving hatch in either flank under a striped awning, the
menu's flavours beneath it, fairy lights along the eaves, and a giant
soft-serve cone turning on the roof.

    Blender -b --factory-startup --python tools/figure/ice_cream_truck.py

It stands on the pickup's rig (mov::pickup_rig): 0.40 m wheels 1.56 m
apart on a 2.96 m wheelbase, the driver's hip at mov::pickup_rig.seat.
The front wheels sit under the bonnet, the cab between the axles, and
the box behind it over the rear pair.

The body is lofted like the police car's (tools/figure/bodywork.py), from
sections every few centimetres whose runs -- the rolled lip under the
sills and round the arches, the two-tone flank, the hatch's band, the
shoulder -- are bands of their own: the bonnet closed, the cab a U of
doors and floor, the box closed but for the hatches. The greenhouse and
the roof over cab and box together are planar like the police car's.
Panel gaps and trim are no narrower than shapes.finest of the chase
camera's 10.2 m.

Assemblies: the body; the glass; one wheel; the steering wheel and its
column; the seats; and the roof cone, turning about its own upright
axis. The frame is the game's -- x to the driver's left, y up, z forward
-- with the origin on the centre line midway between the axles at their
height; heights in this script are from the ground, which `P` places.

Rebuilding discards hand edits to the .blend.
"""

import math
import os
import sys

import bpy
from mathutils import Vector

sys.path.insert(0, os.path.dirname(__file__))
from shapes import (V, RIGHT, UP, FORWARD, assembly, blob,  # noqa: E402
                    finest, loft, merge, part, slab, torus, tube)
from bodywork import (M, Shell, arch_samples, box, decal,  # noqa: E402
                      end_samples, inset, lathe, make_material, mirrored,
                      plate, prism, samples, smoothstep, text)
import bodywork  # noqa: E402

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "models", "ice_cream_truck.blend")
FONT = os.path.join(ROOT, "fonts", "Geomini-SemiBold.ttf")
# Panel gaps and fine trim, at the chase camera's 10.2 m.
FINE = finest(10.2)

# The rig's measures (mov::pickup_rig).
R = 0.40            # the wheel's radius
AXLE = 1.48         # the origin to either axle
TRACK = 0.78        # the centre line to a wheel's centre
SEAT = 0.40         # the driver's hip from the centre line
HIP = 0.84          # and above the ground (0.44 above the axles)
HIP_Z = 0.06

W = 1.00            # half the body's width
Z_NOSE = 2.46       # the front of the body, behind the bumper
Z_COWL = 1.02       # the windscreen's foot, and the doors' front edge
Z_CAB = -0.46       # the cab's back, the box's bulkhead
Z_TAIL = -2.56      # the rear doors
H_UNDER = 0.42
X_HOUSE = 0.60      # the wheel housings' inner walls
H_FLOOR = 0.52
X_IN = 0.90         # the door cards
H_BELT = 1.24       # the cab's sills under its windows
H_STRIPE = 0.98     # the pink stripe between mint and vanilla
H_COUNTER = 1.24    # the hatches' sills
H_HATCH = 1.80      # and tops
H_EAVE = 2.06       # where the roof sits on the sides
H_ROOF = 2.30
WS_SLOPE = 0.34     # the windscreen's run per unit of rise
Z_HATCH = (-2.22, -0.72)
REGISTRATION = "GLS 123"

FRONT_ARCH = (AXLE, 0.40, 0.49)    # centre, height of centre, radius
REAR_ARCH = (-AXLE, 0.40, 0.49)

STEERING_HUB = (1.20, 0.50)        # height and z
COLUMN = V((0, -0.55, 0.84)).normalized()
STEERING_RADIUS = 0.21

CONE_Z = -1.30      # the cone's upright axis on the roof
FLAVOURS = ("pink", "lemon", "sky", "vanilla_ice", "mint_ice")


def P(x, h, z):
    """The model-space point `h` above the ground."""
    return V((x, h - R, z))


def body_loft(*args, **kwargs):
    return bodywork.body_loft(*args, ground=R, **kwargs)


MATERIALS = {
    # Mint: the body's colour, a solid gloss under a clear coat.
    "paint": dict(colour=(0.52, 0.88, 0.76), metallic=0.05,
                  roughness=0.30, coat=1.0),
    # Vanilla and pink have a little sheen, which keeps the paint
    # customizer from taking either for the body's colour.
    "cream": dict(colour=(0.97, 0.94, 0.84), roughness=0.32, coat=1.0,
                  sheen=0.2),
    "pink": dict(colour=(0.95, 0.38, 0.60), roughness=0.32, coat=1.0,
                 sheen=0.2),
    "hot_pink": dict(colour=(0.93, 0.20, 0.50), roughness=0.6, sheen=0.4),
    "canvas": dict(colour=(0.97, 0.95, 0.90), roughness=0.8, sheen=0.4),
    "lemon": dict(colour=(0.98, 0.85, 0.24), roughness=0.4, sheen=0.3),
    "sky": dict(colour=(0.36, 0.70, 0.96), roughness=0.4, sheen=0.3),
    "vanilla_ice": dict(colour=(0.98, 0.93, 0.78), roughness=0.5,
                        sheen=0.3),
    "mint_ice": dict(colour=(0.55, 0.92, 0.72), roughness=0.5, sheen=0.3),
    "waffle": dict(colour=(0.84, 0.60, 0.30), roughness=0.7, sheen=0.3),
    "waffle_dark": dict(colour=(0.62, 0.40, 0.18), roughness=0.7,
                        sheen=0.3),
    "cherry": dict(colour=(0.82, 0.06, 0.10), roughness=0.15, coat=1.0,
                   sheen=0.2),
    "black": dict(colour=(0.075, 0.075, 0.08), roughness=0.55),
    "rubber": dict(colour=(0.045, 0.045, 0.05), roughness=0.85),
    "seam": dict(colour=(0.30, 0.38, 0.35), roughness=0.9),
    "tyre": dict(colour=(0.075, 0.07, 0.07), roughness=0.92),
    "whitewall": dict(colour=(0.92, 0.91, 0.88), roughness=0.7),
    "under": dict(colour=(0.10, 0.10, 0.10), roughness=0.9),
    "glass": dict(colour=(0.11, 0.15, 0.17), roughness=0.02,
                  transmission=1.0, ior=1.52, tint=(0.80, 0.88, 0.90)),
    "chrome": dict(colour=(0.84, 0.85, 0.87), metallic=1.0,
                   roughness=0.10),
    "mirror": dict(colour=(0.78, 0.80, 0.82), metallic=1.0,
                   roughness=0.02),
    "hub": dict(colour=(0.24, 0.24, 0.25), metallic=0.5, roughness=0.5),
    "lens": dict(colour=(0.97, 0.96, 0.88), roughness=0.05,
                 transmission=0.6, emission=0.6, unlit=True),
    "amber": dict(colour=(1.0, 0.55, 0.10), roughness=0.1,
                  transmission=0.5, emission=0.6, unlit=True),
    "tail_light": dict(colour=(0.85, 0.10, 0.08), roughness=0.1,
                       transmission=0.5, emission=0.6, unlit=True),
    "bulb": dict(colour=(1.0, 0.92, 0.70), roughness=0.1,
                 transmission=0.4, emission=0.8, unlit=True),
    "trim": dict(colour=(0.86, 0.84, 0.78), roughness=0.7),
    "steel": dict(colour=(0.70, 0.72, 0.74), metallic=0.8, roughness=0.35),
    "dash": dict(colour=(0.12, 0.12, 0.13), roughness=0.6),
    "seat": dict(colour=(0.80, 0.30, 0.40), roughness=0.5, sheen=0.3),
    "seat_insert": dict(colour=(0.96, 0.92, 0.84), roughness=0.5,
                        sheen=0.3),
    "headliner": dict(colour=(0.90, 0.88, 0.82), roughness=0.9,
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
    rn = 0.16
    if z > Z_NOSE - rn:
        d = min(rn, z - (Z_NOSE - rn))
        w -= rn - math.sqrt(rn * rn - d * d)
    rt = 0.08
    if z < Z_TAIL + rt:
        d = min(rt, (Z_TAIL + rt) - z)
        w -= rt - math.sqrt(rt * rt - d * d)
    return w


def belt(z):
    """The top of the sides: the bonnet's edge falling to the nose, the
    cab's sills, and the box's shoulder under the roof."""
    if z > Z_COWL:
        t = (z - Z_COWL) / (Z_NOSE - Z_COWL)
        return H_BELT - 0.16 * (0.5 * t + 0.5 * t * t)
    if z > Z_CAB:
        return H_BELT
    return H_EAVE


def arch_top(z, arch):
    zc, hc, r = arch
    d = abs(z - zc)
    return hc + math.sqrt(r * r - d * d) if d < r else None


def sill(z):
    return 0.56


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
    return 0.52 * max(ramp(z, AXLE, 0.50, 0.54), ramp(z, -AXLE, 0.50, 0.54))


def outer(z):
    """The outer skin, bottom to top, and the tag of each point's run:
    the rolled lip, the mint flank to the stripe, the vanilla above it,
    in the box the hatch's band, and the shoulder rounding over."""
    w, hb, ht = half_width(z), bottom(z), belt(z)
    pts = [(w - 0.075, hb), (w - 0.058, hb + 0.004),
           (w - 0.046, hb + 0.013), (w - 0.039, hb + 0.028)]
    # Each point's tag names the run from it to the next.
    tags = ["lip"] * 3 + ["mint"]
    h0 = hb + 0.028
    hs = min(H_STRIPE, ht - 0.12)
    for s in (0.25, 0.5, 0.75, 1.0):
        pts.append((w - 0.039 * (1 - s) ** 1.4, h0 + (hs - h0) * s))
        tags.append("mint" if s < 1 else "cream")
    if ht > H_HATCH:
        for h, tag in ((H_COUNTER - 0.06, "cream"), (H_COUNTER, "band"),
                       (H_HATCH, "cream"), (ht - 0.10, "cream")):
            pts.append((w, h))
            tags.append(tag)
    else:
        for s in (0.33, 0.66, 1.0):
            pts.append((w, hs + (ht - 0.04 - hs) * s))
            tags.append("cream")
    pts += [(w - 0.010, ht - 0.016), (w - 0.026, ht - 0.005),
            (w - 0.044, ht)]
    tags += ["cream"] * 3
    return pts, tags[:-1]


def under_half(z):
    return [(0.0, H_UNDER), (X_HOUSE, H_UNDER), (X_HOUSE,
                                                 H_UNDER + well(z))]


def closed_half(z):
    """A section of the bonnet or the box: the pan, the wheel well, the
    flank, and the bonnet or the roof's seat across the top."""
    pts, _ = outer(z)
    w, ht = half_width(z), belt(z)
    top = [((w - 0.044) * k, ht + 0.03 * (1 - k * k) * (z > 0))
           for k in (0.8, 0.6, 0.4, 0.2, 0.0)]
    return under_half(z) + pts + top


def closed_tags(z):
    _, tags = outer(z)
    return ["under", "well", "well"] + tags + ["top"] * 5


def top_at(x, z):
    """The bonnet's height over (x, z)."""
    k = min(1.0, abs(x) / (half_width(z) - 0.044))
    return belt(z) + 0.03 * (1 - k * k)


def cabin_half(z):
    """A section of the cab: the pan, the doors, the door cards, and the
    floor."""
    pts, _ = outer(z)
    ht = belt(z)
    rail = [(X_IN + 0.012, ht), (X_IN + 0.0035, ht - 0.0035),
            (X_IN, ht - 0.012)]
    inside = [(X_IN, H_FLOOR), (0.0, H_FLOOR)]
    return under_half(z) + pts + rail + inside


def cabin_tags(z):
    _, tags = outer(z)
    return (["under", "well", "well"] + tags + ["rail"] * 3 +
            ["inner", "floor"])


# The greenhouse.

def xs(h):
    """The cab's sides above the sills, which hold its windows, leaning
    in a little."""
    return (W - 0.044) - 0.05 * (h - H_BELT)


SIDE_NORMAL = V((1, 0.05, 0)).normalized()
WS_NORMAL = V((0, WS_SLOPE, 1)).normalized()


def zws(h):
    """The windscreen's plane."""
    return Z_COWL - (h - H_BELT) * WS_SLOPE


def skin_x(z, h):
    """The outer skin's x at height h, and its slope dx/dh."""
    prof, _ = outer(z)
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
    """A strip `width` wide along `path`, (z, h) pairs, on the skin."""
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
    """A strip along `path`, (x, z) pairs, on the bonnet."""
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


def lettering(shell, body, size, depth, origin, along, up, mat):
    bodywork.lettering(shell, body, size, depth, origin, along, up, mat,
                       font=FONT)


# Building.

def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    coll = bpy.data.collections.new("ice_cream_truck")
    bpy.context.scene.collection.children.link(coll)
    for name, spec in MATERIALS.items():
        M[name] = make_material(name, **spec)

    body = assembly("body", coll, V((0, 0, 0)), mesh="body")
    shell = Shell()
    lofted_body(shell)
    roof(shell, body)
    cab_sides(shell, body)
    panel_lines(shell, body)
    hatches(shell, body)
    front_end(shell, body)
    rear_end(shell, body)
    bumpers(shell)
    fittings(shell, body)
    underbody(shell, body)
    dashboard(shell, body)
    shell.build(body, "body_shell")

    glass(coll)
    wheels(coll)
    seats(coll)
    steering(coll)
    cone(coll)

    assembly("seat_driver", coll, P(SEAT, HIP, HIP_Z), point="seat_driver")
    assembly("seat_passenger", coll, P(-SEAT, HIP, HIP_Z),
             point="seat_passenger")
    for s, tag in ((1, "l"), (-1, "r")):
        side = "left" if s > 0 else "right"
        assembly(f"pedal_{side}", coll, P(SEAT + 0.095 * s, 0.60, 0.68),
                 point=f"pedal_{side}")
        assembly(f"footrest_{side}", coll, P(-SEAT + 0.095 * s, 0.60, 0.70),
                 point=f"footrest_{side}")
        assembly(f"headlight_{tag}", coll, P(0.66 * s, 0.92, Z_NOSE - 0.02),
                 point=f"headlight_{tag}")
        assembly(f"taillight_{tag}", coll, P(0.86 * s, 0.86, Z_TAIL - 0.02),
                 point=f"taillight_{tag}")
    # The fairy lights' string runs along the left eave between these;
    # the right's mirrors it.
    assembly("fairy_front", coll, P(W + 0.02, H_EAVE - 0.03, Z_CAB - 0.10),
             point="fairy_front")
    assembly("fairy_back", coll, P(W + 0.02, H_EAVE - 0.03, Z_TAIL + 0.12),
             point="fairy_back")

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=OUT, compress=True)
    print(f"wrote {OUT}: {len(coll.objects)} objects")


def lofted_body(shell):
    arches = (arch_samples(FRONT_ARCH, 0.50, 0.54) +
              arch_samples(REAR_ARCH, 0.50, 0.54))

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
        if tag in ("lip", "mint"):
            return "paint"
        if tag == "band":
            return None if Z_HATCH[0] < z < Z_HATCH[1] else "cream"
        if tag in ("inner", "rail"):
            return "trim"
        if tag == "floor":
            return "mat"
        return "cream"

    def loft_closed(zs, caps):
        _, tags = mirrored(closed_half(zs[len(zs) // 2]),
                           closed_tags(zs[len(zs) // 2]))
        body_loft(shell, zs,
                  lambda z: rounded(mirrored(closed_half(z),
                                             closed_tags(z))[0], z),
                  tags, paint, caps=caps)

    # The bonnet over the front wheels.
    loft_closed(samples(Z_COWL, Z_NOSE, 0.02,
                        arches + end_samples(Z_NOSE, 0.16, 1, 14) +
                        end_samples(Z_NOSE, 0.03, 1, 8)), ("dash", "cream"))
    # The cab: the doors and the floor.
    _, tags = mirrored(cabin_half(0), cabin_tags(0))
    body_loft(shell, samples(Z_CAB + 0.001, Z_COWL, 0.025),
              lambda z: mirrored(cabin_half(z), cabin_tags(z))[0],
              tags, paint, caps=(None, None))
    # The box: its bulkhead behind the cab, the flanks and their hatches,
    # and the rear doors.
    loft_closed(samples(Z_TAIL, Z_CAB - 0.001, 0.025,
                        arches + list(Z_HATCH) +
                        end_samples(Z_TAIL, 0.08, -1, 12) +
                        end_samples(Z_TAIL, 0.03, -1, 8)), ("cream", "trim"))


def roof(shell, body):
    """The roof over cab and box, its edge a drip rail over the box's
    shoulder, cut off by the windscreen's plane in front."""
    def roof_half(z):
        xe = W - 0.03
        pts = [(0.0, H_EAVE), (xe, H_EAVE), (xe + 0.006, H_EAVE + 0.02),
               (xe + 0.002, H_EAVE + 0.05), (xe - 0.012, H_EAVE + 0.10),
               (xe - 0.040, H_EAVE + 0.16), (xe - 0.080, H_EAVE + 0.20)]
        xt = xe - 0.12
        pts += [(xt * k, H_ROOF - 0.02 + 0.02 * (1 - k * k))
                for k in (1.0, 0.8, 0.6, 0.4, 0.2, 0.0)]
        return pts

    roof_tags = ["headliner", "rail"] + ["roof"] * 10

    def clip(p):
        h = p.y + R
        return V((p.x, p.y, min(p.z, zws(h))))

    _, tags = mirrored(roof_half(0), roof_tags)
    zs = samples(Z_TAIL - 0.02, zws(H_EAVE) + 0.10, 0.025,
                 end_samples(Z_TAIL - 0.02, 0.10, -1, 8))
    body_loft(shell, zs, lambda z: mirrored(roof_half(z), roof_tags)[0],
              tags,
              lambda tag, z: {"headliner": "headliner",
                              "rail": "steel"}.get(tag, "cream"),
              caps=("cream", "cream"), warp=clip)
    # The headboard over the windscreen, where the van's name is lit.
    hb = P(0, H_EAVE + 0.10, zws(H_EAVE + 0.10) + 0.01)
    part(body, "headboard", slab(hb, (0.62, 0.09, 0.02),
                                 axes=(RIGHT, (UP - FORWARD * WS_SLOPE)
                                       .normalized(), WS_NORMAL)),
         M["pink"], levels=0, bevel=0.015)
    lettering(shell, "GLASS", 0.13, 0.004, hb + WS_NORMAL * 0.02,
              RIGHT, (UP - FORWARD * WS_SLOPE).normalized(), "cream")
    # The fairy lights' string along both eaves, bulb by bulb.
    for s in (1, -1):
        zs = [Z_CAB - 0.10 + (Z_TAIL + 0.12 - Z_CAB + 0.10) * i / 15
              for i in range(16)]
        part(body, f"fairy_wire{s}", tube(
            [P(s * (W + 0.02), H_EAVE - 0.02 - 0.02 * (i % 2), z)
             for i, z in enumerate(zs)], 0.006, sides=5), M["black"],
             levels=0)
        for i, z in enumerate(zs):
            part(body, f"bulb{s}{i}", blob(P(s * (W + 0.03),
                                             H_EAVE - 0.05, z),
                                           (0.022, 0.030, 0.022), 8, 5),
                 M["bulb"], levels=0)


def cab_sides(shell, body):
    for s in (1, -1):
        side_n = V((s * SIDE_NORMAL.x, SIDE_NORMAL.y, 0))

        def on_side(z, h, lift=0.004):
            return P(s * xs(h), h, z) + side_n * lift

        # The A-pillar along the windscreen's edge.
        bis = (side_n + WS_NORMAL).normalized()
        across = (side_n - WS_NORMAL).normalized()
        hs = [H_BELT + 0.01 + (H_EAVE - 0.01 - H_BELT) * i / 6
              for i in range(7)]
        path = [P(s * xs(h), h, zws(h)) + bis * 0.014 for h in hs]
        part(body, f"a_pillar{s}", loft([(p, 0.045, 0.02) for p in path],
                                        across, sides=8), M["cream"])
        # The panel behind the door's window, to the bulkhead.
        start = shell.mark()
        shell.polygon([on_side(z, h, 0.006) for z, h in
                       ((Z_CAB + 0.002, H_BELT), (Z_CAB + 0.30, H_BELT),
                        (Z_CAB + 0.30, H_EAVE), (Z_CAB + 0.002, H_EAVE))],
                      "cream")
        shell.orient(start, lambda c, n=side_n: n)
        part(body, f"b_pillar{s}", tube([on_side(Z_CAB + 0.30, H_BELT, 0.01),
                                         on_side(Z_CAB + 0.30, H_EAVE,
                                                 0.01)], 0.020, sides=6),
             M["chrome"], levels=0)
        part(body, f"sill_seal{s}", tube(
            [P(s * (xs(H_BELT) + 0.004), H_BELT + 0.004, z)
             for z in (Z_CAB + 0.30, 0.3, Z_COWL - 0.02)],
            0.008, sides=6), M["rubber"], levels=0)
    # The cowl and the wipers.
    part(body, "cowl", prism([(H_BELT - R - 0.01, Z_COWL - 0.02),
                              (H_BELT - R + 0.012, Z_COWL - 0.012),
                              (H_BELT - R + 0.026, Z_COWL + 0.03),
                              (H_BELT - R + 0.016, Z_COWL + 0.07),
                              (H_BELT - R - 0.01, Z_COWL + 0.07)],
                             -0.92, 0.92), M["black"], levels=0)
    for x in (-0.52, 0.10):
        h0 = H_BELT + 0.03
        part(body, f"wiper_arm{x}", tube(
            [P(x, H_BELT + 0.02, Z_COWL + 0.035),
             P(x + 0.06, h0 + 0.004, zws(h0) + 0.016),
             P(x + 0.46, h0 + 0.02, zws(h0 + 0.02) + 0.012)], 0.010,
            sides=6), M["black"], levels=0)
        part(body, f"wiper_blade{x}", tube(
            [P(x + 0.04, h0 + 0.002, zws(h0 + 0.002) + 0.010),
             P(x + 0.49, h0 + 0.022, zws(h0 + 0.022) + 0.010)], 0.011,
            sides=6), M["rubber"], levels=0)


def panel_lines(shell, body):
    """The pink stripe, the doors' gaps and handles, the bonnet's shut
    lines, and the box's corner pillars."""
    for s in (1, -1):
        # The stripe from the nose round to the tail, over the arches'
        # tops.
        skin_strip(shell, s, [(z, H_STRIPE) for z in
                              samples(Z_TAIL + 0.04, Z_NOSE - 0.04, 0.05)],
                   0.075, "pink", 0.004)
        # The cab's doors.
        for z in (Z_COWL - 0.03, Z_CAB + 0.30):
            skin_strip(shell, s, [(z, h) for h in
                                  (0.60, 0.75, 0.90, 1.05, 1.20,
                                   H_BELT - 0.01)], FINE, "seam")
        a = skin_point(s, Z_CAB + 0.42, 1.10, 0.004)
        b = skin_point(s, Z_CAB + 0.56, 1.10, 0.004)
        part(body, f"handle{s}", tube([a, (a + b) / 2 + V((s * 0.008, 0, 0)),
                                       b], 0.011, sides=8), M["chrome"])
        # The bonnet's shut line along the wing's crest.
        top_strip(shell, [(s * (half_width(z) - 0.06), z) for z in
                          samples(Z_COWL + 0.08, Z_NOSE - 0.05, 0.05)],
                  FINE, "seam")
        # Chrome corner caps up the box's back edges, and the side
        # repeater on the wing.
        part(body, f"corner{s}", tube([P(s * (half_width(Z_TAIL + 0.03) -
                                              0.01), h, Z_TAIL + 0.03)
                                       for h in (0.60, 1.3, H_EAVE)],
                                      0.022, sides=8), M["chrome"],
             levels=0)
        p = skin_point(s, 1.15, 0.80, 0.004)
        box(shell, p + V((-0.004, -0.012, -0.025)),
            p + V((0.004, 0.012, 0.025)), "amber")
    top_strip(shell, [(x, Z_COWL + 0.08) for x in
                      (-0.90, -0.4, 0.0, 0.4, 0.90)], FINE, "seam")


def tile(shell, place, flavour, outward):
    """A menu tile: a vanilla square in a pink frame with a cone of
    `flavour` on it."""
    frame = [(-0.075, -0.075), (0.075, -0.075), (0.075, 0.075),
             (-0.075, 0.075)]
    decal(shell, frame, lambda u, v: place(u, v, 0.0), "pink", 1, outward)
    decal(shell, [(u * 0.82, v * 0.82) for u, v in frame],
          lambda u, v: place(u, v, 0.0015), "vanilla_ice", 1, outward)
    decal(shell, [(-0.035, 0.005), (0.035, 0.005), (0.0, -0.068)],
          lambda u, v: place(u, v, 0.003), "waffle", 1, outward)
    decal(shell, [(0.042 * math.cos(math.pi * i / 10),
                   0.008 + 0.042 * math.sin(math.pi * i / 10))
                  for i in range(11)],
          lambda u, v: place(u, v, 0.003), flavour, 1, outward)


def hatches(shell, body):
    """Each flank's serving hatch: its chrome frame, a counter under it,
    the menu below that, the striped awning over it, and the freezers
    and shelves inside."""
    z0, z1 = Z_HATCH
    for s in (1, -1):
        def at(z, h, lift=0.004):
            return P(s * (W + lift), h, z)

        frame = [at(z, h, 0.012) for z, h in
                 ((z0, H_COUNTER), (z1, H_COUNTER), (z1, H_HATCH),
                  (z0, H_HATCH), (z0, H_COUNTER))]
        part(body, f"hatch_frame{s}", tube(frame, 0.016, sides=6),
             M["chrome"], levels=0)
        # The sliding sashes' rail and the meeting stile.
        zm = (z0 + z1) / 2
        part(body, f"stile{s}", tube([at(zm, H_COUNTER + 0.25, 0.02),
                                      at(zm, H_HATCH, 0.02)], 0.012,
                                     sides=6), M["chrome"], levels=0)
        # The counter, a lemon shelf on brackets.
        part(body, f"counter{s}", slab(P(s * (W + 0.11), H_COUNTER - 0.02,
                                         zm), (0.13, 0.025,
                                               (z1 - z0) / 2 + 0.03)),
             M["lemon"], levels=0, bevel=0.012)
        for z in (z0 + 0.10, z1 - 0.10):
            part(body, f"bracket{s}{z}", tube([at(z, H_COUNTER - 0.20),
                                               P(s * (W + 0.20),
                                                 H_COUNTER - 0.045, z)],
                                              0.012, sides=6),
                 M["chrome"], levels=0)
        # The menu: a row of flavours between stripe and counter.
        for i, flavour in enumerate(FLAVOURS):
            z = z1 - 0.20 - 0.27 * i

            def place(u, v, d, z=z):
                return at(z - s * u, 1.105 + v, 0.004 + d)
            tile(shell, place, flavour, lambda c, s=s: V((s, 0, 0)))
        # The awning: alternating pink and canvas stripes sloping out
        # from over the hatch, with a scalloped valance.
        n = 6
        out = 0.55
        h_top, drop = H_HATCH + 0.16, 0.16
        dz = (z1 - z0 + 0.16) / n
        slope = (UP * -drop + RIGHT * (s * out)).normalized()
        for k in range(n):
            za = z0 - 0.08 + dz * k
            mat = "hot_pink" if k % 2 == 0 else "canvas"
            c = P(s * (W + out / 2), h_top - drop / 2, za + dz / 2)
            part(body, f"awning{s}{k}", slab(
                c, (math.hypot(out, drop) / 2, 0.006, dz / 2),
                axes=(slope, FORWARD.cross(slope).normalized(), FORWARD)),
                M[mat], levels=0)
            # The valance: a scalloped skirt hanging from the edge.
            edge = P(s * (W + out + 0.004), h_top - drop, za)
            pts = [(0.0, 0.0), (dz, 0.0)]
            pts += [(dz / 2 + dz / 2 * math.cos(math.pi * i / 8),
                     -0.07 - 0.035 * math.sin(math.pi * i / 8))
                    for i in range(9)]
            for face, d in ((1, 0.003), (-1, -0.003)):
                decal(shell, pts, lambda u, v, edge=edge, d=d:
                      edge + FORWARD * u + UP * v + RIGHT * (s * d),
                      mat, 1, lambda c, f=face: RIGHT * (s * f))
        # The awning's arms back to the wall.
        for z in (z0 - 0.06, z1 + 0.06):
            part(body, f"awning_arm{s}{z}", tube(
                [at(z, H_HATCH + 0.02), P(s * (W + out), h_top - drop, z)],
                0.010, sides=6), M["chrome"], levels=0)
    # Inside: the freezer chests along the floor between the hatches,
    # a shelf of cones, and a white partition down the middle.
    box(shell, P(-0.92, 0.60, z0 - 0.06), P(0.92, H_COUNTER - 0.10,
                                            z1 + 0.06), "trim")
    box(shell, P(-0.92, H_COUNTER - 0.10, z0 - 0.06),
        P(0.92, H_COUNTER - 0.08, z1 + 0.06), "steel")
    box(shell, P(-0.05, H_COUNTER - 0.08, z0 - 0.06),
        P(0.05, H_EAVE - 0.01, z1 + 0.06), "trim")
    box(shell, P(-0.92, H_COUNTER - 0.08, z0 - 0.08),
        P(0.92, H_EAVE - 0.01, z0 - 0.06), "trim")
    box(shell, P(-0.92, H_COUNTER - 0.08, z1 + 0.06),
        P(0.92, H_EAVE - 0.01, z1 + 0.08), "trim")
    box(shell, P(-0.92, H_EAVE - 0.02, z0 - 0.06),
        P(0.92, H_EAVE - 0.01, z1 + 0.06), "headliner")
    for s in (1, -1):
        box(shell, P(min(0.05 * s, 0.30 * s), 1.55, z0),
            P(max(0.05 * s, 0.30 * s), 1.57, z1), "steel")
        for i in range(9):
            z = z0 + 0.10 + 0.16 * i
            part(body, f"shelf_cone{s}{i}", loft(
                [(P(0.18 * s, 1.57, z), 0.012, 0.012),
                 (P(0.18 * s, 1.70, z), 0.04, 0.04)], RIGHT, sides=8),
                M["waffle"], levels=0)


def front_end(shell, body):
    zf = Z_NOSE
    # The grille: an oval of chrome bars, round headlamps either side.
    gc = P(0, 0.88, zf + 0.004)
    rows = []
    for i in range(7):
        h = -0.10 + 0.20 * i / 6
        half = 0.34 * math.sqrt(max(0.0, 1 - (h / 0.12) ** 2))
        rows.append(half)
        box(shell, gc + V((-half, h - 0.009, -0.01)),
            gc + V((half, h + 0.009, 0.012)), "chrome")
    part(body, "grille_back", slab(gc + V((0, 0, -0.012)),
                                   (0.36, 0.12, 0.008)), M["black"],
         levels=0)
    part(body, "grille_ring", torus(gc + V((0, 0, 0.01)), FORWARD, RIGHT,
                                    0.34, (0.016, 0.012), 40, 6),
         M["chrome"], levels=0)
    for s in (1, -1):
        c = P(0.66 * s, 0.92, zf - 0.02)
        part(body, f"lamp_bowl{s}", loft([(c - FORWARD * 0.04, 0.10, 0.10),
                                          (c + FORWARD * 0.03, 0.115,
                                           0.115)], UP, sides=24),
             M["cream"], levels=0)
        part(body, f"lamp_ring{s}", torus(c + FORWARD * 0.03, FORWARD, UP,
                                          0.105, (0.012, 0.010), 24, 6),
             M["chrome"], levels=0)
        part(body, f"lamp_lens{s}", blob(c + FORWARD * 0.02,
                                         (0.095, 0.095, 0.03), 16, 6),
             M["lens"], levels=0)
        box(shell, P(min(0.50 * s, 0.62 * s), 0.70, zf - 0.01),
            P(max(0.50 * s, 0.62 * s), 0.76, zf + 0.012), "amber")
    lettering(shell, "GLASS", 0.10, 0.004,
              P(0, top_at(0, zf - 0.20) + 0.003, zf - 0.20), RIGHT,
              -FORWARD, "pink")
    plate(shell, P(0, 0.67, zf + 0.012), RIGHT, FORWARD, REGISTRATION)


def rear_end(shell, body):
    zt = Z_TAIL
    back = -FORWARD
    for s in (1, -1):
        xi, xo = 0.78 * s, 0.92 * s
        lo, hi = min(xi, xo), max(xi, xo)
        box(shell, P(lo - 0.008, 0.66, zt - 0.006), P(hi + 0.008, 1.10,
                                                      zt + 0.004), "chrome")
        for h0, h1, mat in ((0.90, 1.09, "tail_light"),
                            (0.80, 0.895, "amber"),
                            (0.67, 0.795, "lens")):
            box(shell, P(lo, h0, zt - 0.014), P(hi, h1, zt - 0.004), mat)
        # The rear doors' windows and handles.
        x0, x1 = 0.10 * s, 0.66 * s
        box(shell, P(min(x0, x1) - 0.02, 1.48, zt - 0.006),
            P(max(x0, x1) + 0.02, 1.88, zt + 0.002), "rubber")
        part(body, f"rear_handle{s}", slab(P(0.08 * s, 1.08, zt - 0.012),
                                           (0.012, 0.06, 0.010)),
             M["chrome"], levels=0, bevel=0.004)
    g = FINE / 2
    box(shell, P(-g, 0.58, zt - 0.003), P(g, H_EAVE - 0.03, zt + 0.001),
        "seam")
    for s in (1, -1):
        box(shell, P(s * 0.74 - g, 0.58, zt - 0.003),
            P(s * 0.74 + g, H_EAVE - 0.03, zt + 0.001), "seam")
    lettering(shell, "GLASS", 0.20, 0.005, P(0, 1.30, zt - 0.003),
              -RIGHT, UP, "pink")
    plate(shell, P(0, 0.70, zt - 0.008), -RIGHT, back, REGISTRATION)
    # A step under the rear doors.
    part(body, "step", slab(P(0, 0.42, zt - 0.14), (0.40, 0.02, 0.10)),
         M["steel"], levels=0, bevel=0.008)


def bumper_path(z_end, sign, h, xr=0.98, rc=0.16):
    half = [(xr, z_end - sign * 0.26), (xr, z_end - sign * rc)]
    for a in range(1, 7):
        t = math.radians(90 * a / 7)
        half.append((xr - rc + rc * math.cos(t),
                     z_end - sign * rc + sign * rc * math.sin(t)))
    across = [(x, z_end) for x in (xr - rc, 0.4, 0.0, -0.4, -(xr - rc))]
    ring = half + across
    if sign > 0:
        return ([P(-x, h, z) for x, z in ring] +
                [P(x, h, z) for x, z in reversed(half)])
    return ([P(x, h, z) for x, z in ring] +
            [P(-x, h, z) for x, z in reversed(half)])


def bumpers(shell):
    profile = [(-0.04, -0.07), (0.025, -0.07), (0.045, -0.055),
               (0.055, -0.025), (0.058, 0.0), (0.055, 0.025),
               (0.045, 0.055), (0.025, 0.07), (-0.04, 0.07)]
    for z_end, sign in ((Z_NOSE + 0.06, 1), (Z_TAIL - 0.06, -1)):
        bodywork.sweep(shell, bumper_path(z_end, sign, 0.52), profile,
                       "chrome")


def fittings(shell, body):
    for s in (1, -1):
        # A round mirror on a long arm from the door's front.
        foot = P(s * 0.96, H_BELT + 0.10, Z_COWL - 0.12)
        head = P(s * 1.14, H_BELT + 0.28, Z_COWL - 0.18)
        part(body, f"mirror_arm{s}", tube([foot, head], 0.011, sides=6),
             M["chrome"], levels=0)
        part(body, f"mirror_head{s}", loft([(head + FORWARD * 0.02, 0.075,
                                             0.075),
                                            (head - FORWARD * 0.03, 0.08,
                                             0.08)], UP, sides=20),
             M["chrome"])
        part(body, f"mirror_glass{s}", loft([(head - FORWARD * 0.031,
                                              0.07, 0.07),
                                             (head - FORWARD * 0.034,
                                              0.068, 0.068)], UP,
                                            sides=20), M["mirror"],
             levels=0)


def underbody(shell, body):
    box(shell, P(-0.40, 0.42, 1.30), P(0.40, 0.70, 2.10), "under")
    for s in (1, -1):
        part(body, f"rail{s}", slab(P(0.48 * s, 0.38, 0.0),
                                    (0.04, 0.05, 2.30)), M["under"],
             levels=0)
    for tag, az in (("f", AXLE), ("r", -AXLE)):
        part(body, f"axle_{tag}", tube([P(-0.66, R, az), P(0.66, R, az)],
                                       0.04, sides=8), M["under"],
             levels=0)
    part(body, "diff", blob(P(0.08, R, -AXLE), (0.13, 0.12, 0.13), 10, 6),
         M["under"])
    part(body, "tail_pipe", tube([P(-0.30, 0.34, -0.6), P(-0.50, 0.34, -2.1),
                                  P(-0.52, 0.36, Z_TAIL - 0.05)], 0.026,
                                 sides=10), M["hub"], levels=0)


def dashboard(shell, body):
    zf = 0.86
    part(body, "dash", prism([(0.96 - R, zf + 0.02), (1.18 - R, zf),
                              (1.22 - R, zf + 0.035), (1.24 - R, 0.96),
                              (1.25 - R, Z_COWL - 0.02),
                              (0.96 - R, Z_COWL - 0.02)], -0.88, 0.88),
         M["cream"], levels=0, bevel=0.008)
    c = P(SEAT, 1.17, zf - 0.002)
    part(body, "dial", loft([(c + FORWARD * 0.004, 0.07, 0.07),
                             (c, 0.068, 0.068)], UP, sides=20),
         M["gauge"], levels=0)
    part(body, "dial_ring", torus(c - FORWARD * 0.002, FORWARD, UP, 0.07,
                                  (0.006, 0.006), 24, 4), M["chrome"],
         levels=0)
    part(body, "rear_view", slab(P(0, H_EAVE - 0.08,
                                   zws(H_EAVE - 0.08) - 0.08),
                                 (0.12, 0.035, 0.012)), M["black"],
         bevel=0.01)


def glass(coll):
    g = assembly("glass", coll, V((0, 0, 0)), mesh="glass")
    shell = Shell()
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
    for s in (1, -1):
        top = H_EAVE - 0.004
        hb = H_BELT - 0.01
        corners = [(zws(hb) - 0.02, hb), (Z_CAB + 0.30, hb),
                   (Z_CAB + 0.30, top), (zws(top) - 0.02, top)]
        start = shell.mark()
        shell.polygon([P(s * (xs(h) - 0.008), h, z) for z, h in corners],
                      "glass")
        shell.orient(start, lambda c, s=s: V((s, 0, 0)))
        # The hatch's two sashes, the rear one slid open over the front.
        z0, z1 = Z_HATCH
        zm = (z0 + z1) / 2
        for za, zb, lift in ((zm, z1, 0.0), (z0 + 0.25, zm + 0.04, 0.014)):
            start = shell.mark()
            shell.polygon([P(s * (W + 0.006 + lift), h, z) for z, h in
                           ((za, H_COUNTER + 0.25), (zb, H_COUNTER + 0.25),
                            (zb, H_HATCH), (za, H_HATCH))], "glass")
            shell.orient(start, lambda c, s=s: V((s, 0, 0)))
        # The rear doors' windows.
        x0, x1 = 0.10 * s, 0.66 * s
        start = shell.mark()
        shell.polygon([P(x, h, Z_TAIL - 0.008) for x, h in
                       ((x0, 1.50), (x1, 1.50), (x1, 1.86), (x0, 1.86))],
                      "glass")
        shell.orient(start, lambda c: -FORWARD)
    shell.build(g, "glass_panes")


def wheels(coll):
    """The right front wheel exports; the other three only display it."""
    first = assembly("wheel", coll, V((-TRACK, 0, AXLE)), mesh="wheel",
                     point="wheel_fr")
    shell = Shell()
    out = -RIGHT

    def axis_dist(c):
        return c - out * c.dot(out)

    # The tyre, its whitewall on the outer sidewall, and the tread.
    tyre = [(0.205, -0.095), (0.22, -0.106), (0.26, -0.112),
            (0.31, -0.113), (0.355, -0.108), (0.378, -0.097),
            (0.390, -0.080), (0.392, -0.04), (0.392, 0.0), (0.392, 0.04),
            (0.390, 0.080), (0.378, 0.097), (0.355, 0.108)]
    start = shell.mark()
    lathe(shell, tyre, "tyre", 72)
    shell.orient(start, lambda c: c - axis_dist(c).normalized() * 0.30)
    start = shell.mark()
    lathe(shell, [(0.355, 0.108), (0.31, 0.113), (0.26, 0.112)],
          "whitewall", 72)
    shell.orient(start, lambda c: out)
    start = shell.mark()
    lathe(shell, [(0.26, 0.112), (0.22, 0.106), (0.205, 0.095)], "tyre",
          72)
    shell.orient(start, lambda c: out)
    blocks = 48
    for k in range(blocks):
        for a0, a1, shift in ((-0.088, -0.030, 0.0), (-0.022, 0.022, 0.5),
                              (0.030, 0.088, 0.0)):
            t0 = 2 * math.pi * (k + shift) / blocks
            t1 = t0 + 2 * math.pi * 0.74 / blocks
            pts = [out * -a + UP * (r * math.cos(t)) + FORWARD *
                   (r * math.sin(t)) for r in (0.391, 0.40)
                   for a in (a0, a1) for t in (t0, t1)]
            start = shell.mark()
            for f in ((0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1),
                      (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)):
                shell.polygon([pts[i] for i in f], "tyre")
            shell.orient_closed(start)
    # The steel wheel in vanilla, a chrome trim ring, and a domed hubcap.
    rim = [(0.205, 0.090), (0.212, 0.096), (0.208, 0.102), (0.198, 0.098),
           (0.190, 0.086)]
    start = shell.mark()
    lathe(shell, rim, "chrome", 72)
    shell.orient(start, lambda c: out + axis_dist(c) * 2.0)
    start = shell.mark()
    lathe(shell, [(0.190, 0.086), (0.172, 0.070), (0.150, 0.062),
                  (0.128, 0.072), (0.112, 0.080)], "cream", 72)
    shell.orient(start, lambda c: out)
    start = shell.mark()
    lathe(shell, [(0.112, 0.080), (0.108, 0.088), (0.095, 0.100),
                  (0.07, 0.110), (0.04, 0.116), (0.0, 0.118)], "chrome",
          40)
    shell.orient(start, lambda c: out)
    start = shell.mark()
    lathe(shell, [(0.196, 0.086), (0.196, -0.09), (0.205, -0.095)],
          "cream", 48)
    shell.orient(start, lambda c: -axis_dist(c))
    for k in range(6):
        t = 2 * math.pi * (k + 0.5) / 6
        c = out * 0.064 + UP * (0.152 * math.cos(t)) + FORWARD * (
            0.152 * math.sin(t))
        part(first, f"vent{k}", loft([(c, 0.022, 0.022),
                                      (c + out * 0.004, 0.022, 0.022)],
                                     out.cross(UP), sides=12),
             M["under"], levels=0)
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
    back = (UP - FORWARD * 0.12).normalized()
    out = RIGHT.cross(back)
    for s in (-1, 1):
        x = SEAT * s
        part(s_asm, f"cushion{s}", slab(P(x, HIP - 0.06, HIP_Z + 0.04),
                                        (0.23, 0.05, 0.24)), M["seat"],
             bevel=0.035)
        part(s_asm, f"cushion_insert{s}", slab(P(x, HIP - 0.008,
                                                 HIP_Z + 0.04),
                                               (0.12, 0.004, 0.18)),
             M["seat_insert"], bevel=0.003)
        part(s_asm, f"back{s}", slab(P(x, HIP + 0.28, HIP_Z - 0.20),
                                     (0.23, 0.32, 0.06),
                                     axes=(RIGHT, back, out)), M["seat"],
             bevel=0.035)
        part(s_asm, f"back_insert{s}", slab(P(x, HIP + 0.28, HIP_Z - 0.20) +
                                            out * 0.06, (0.12, 0.22, 0.004),
                                            axes=(RIGHT, back, out)),
             M["seat_insert"], bevel=0.003)
        part(s_asm, f"seat_base{s}", slab(P(x, (H_FLOOR + HIP) / 2 - 0.04,
                                            HIP_Z + 0.04),
                                          (0.18, (HIP - H_FLOOR) / 2 - 0.08,
                                           0.20)), M["black"], levels=0)
    part(s_asm, "lever", tube([P(0, H_FLOOR, 0.42), P(0, H_FLOOR + 0.40,
                                                       0.34)], 0.009,
                              sides=6), M["chrome"], levels=0)
    part(s_asm, "knob", blob(P(0, H_FLOOR + 0.42, 0.34),
                             (0.03, 0.03, 0.03), 10, 6), M["pink"])
    for dx, w in ((0.115, 0.035), (0.035, 0.035), (-0.075, 0.025)):
        part(s_asm, f"pedal{dx}", slab(P(SEAT + dx, 0.62, 0.70),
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
    part(column, "shaft", tube([hub + COLUMN * 0.03, hub + COLUMN * 0.32],
                               0.022, sides=8), M["cream"], levels=0)
    w = assembly("steering_wheel", coll, hub, mesh="steering_wheel",
                 point="steering_hub")
    o = V((0, 0, 0))
    radius = STEERING_RADIUS
    part(w, "rim", torus(o, COLUMN, RIGHT, radius, (0.014, 0.014), 32, 8),
         M["cream"])
    down = RIGHT.cross(COLUMN).normalized()
    spokes = []
    for a in (90, 210, 330):
        t = math.radians(a)
        d = RIGHT * math.cos(t) + down * math.sin(t)
        spokes.append(tube([d * 0.03, d * (radius - 0.008)], 0.008,
                           sides=6))
    part(w, "spokes", merge(*spokes), M["chrome"], levels=0)
    part(w, "boss", loft([(COLUMN * 0.02, 0.04, 0.04),
                          (COLUMN * -0.015, 0.035, 0.035)], RIGHT,
                         sides=16), M["pink"])
    assembly("steering_column", coll, hub + COLUMN, point="steering_column")
    assembly("grip_left", coll, hub + RIGHT * radius, point="grip_left")
    assembly("grip_right", coll, hub - RIGHT * radius, point="grip_right")


def cone(coll):
    """The giant soft-serve cone on the roof, in its own frame on its
    upright axis: a pink pedestal, a waffle cone, a swirl of strawberry,
    vanilla, and mint, sprinkles, and a cherry."""
    base = P(0, H_ROOF - 0.01, CONE_Z)
    c = assembly("roof_cone", coll, base, mesh="roof_cone",
                 point="cone_base")
    shell = Shell()

    def Q(r, h, t):
        return V((r * math.cos(t), h, r * math.sin(t)))

    # The pedestal.
    start = shell.mark()
    rows = [[Q(r, h, 2 * math.pi * k / 32) for k in range(32)]
            for r, h in ((0.0, 0.0), (0.30, 0.0), (0.31, 0.02),
                         (0.30, 0.10), (0.26, 0.12), (0.14, 0.14),
                         (0.10, 0.18))]
    shell.grid(rows, "pink", wrap=True)
    shell.orient(start, lambda q: V((q.x, 0, q.z)) + UP * 0.3)
    # The cone, its waffle a diamond lattice of two golds.
    n, m = 24, 12
    h0, h1 = 0.16, 1.05
    rows = []
    for i in range(m + 1):
        h = h0 + (h1 - h0) * i / m
        r = 0.09 + (0.40 - 0.09) * (i / m)
        rows.append([Q(r, h, 2 * math.pi * (k + 0.5 * i) / n)
                     for k in range(n)])
    start = shell.mark()
    shell.grid(rows, lambda i, k: "waffle" if (k + i) % 2 else
               "waffle_dark", wrap=True)
    shell.orient(start, lambda q: V((q.x, -0.2, q.z)))
    # The rolled rim at its mouth.
    part(c, "cone_rim", torus(V((0, h1, 0)), UP, RIGHT, 0.40,
                              (0.035, 0.03), 32, 8), M["waffle"])
    # The soft serve's base, a dome filling the cone's mouth.
    start = shell.mark()
    shell.grid([[Q(r, h, 2 * math.pi * k / 32) for k in range(32)]
                for r, h in ((0.40, h1), (0.34, h1 + 0.10),
                             (0.20, h1 + 0.17), (0.0, h1 + 0.20))],
               "pink", wrap=True)
    shell.orient(start, lambda q: UP + V((q.x, 0, q.z)))
    shell.build(c, "cone_shell")
    # The swirl: three coils of tapering soft serve.
    for i, (mat, lo, hi, r0, r1, t0) in enumerate((
            ("pink", 1.10, 1.36, 0.30, 0.25, 0.0),
            ("vanilla_ice", 1.32, 1.56, 0.22, 0.16, 1.5),
            ("mint_ice", 1.52, 1.74, 0.13, 0.05, 3.0))):
        k = 28
        path = []
        for j in range(k + 1):
            t = j / k
            a = t0 + 2 * math.pi * 1.1 * t
            path.append(Q(r0 + (r1 - r0) * t, lo + (hi - lo) * t, a))
        size = 0.14 - 0.035 * i
        sections = [(p, size * (1 - 0.35 * j / k), size * 0.8 *
                     (1 - 0.35 * j / k)) for j, p in enumerate(path)]
        part(c, f"swirl{i}", loft(sections, UP, sides=10), M[mat])
    part(c, "tip", blob(V((0, 1.74, 0)), (0.07, 0.08, 0.07), 10, 6),
         M["mint_ice"])
    part(c, "cherry", blob(V((0, 1.86, 0)), (0.075, 0.07, 0.075), 12, 8),
         M["cherry"])
    part(c, "stem", tube([V((0, 1.92, 0)), V((0.02, 2.00, 0.01)),
                          V((0.07, 2.06, 0.03))], 0.008, sides=6),
         M["waffle_dark"], levels=0)
    # Sprinkles over the swirl.
    colours = ("lemon", "sky", "hot_pink", "mint_ice", "cherry")
    for k in range(40):
        a = k * 2.39996
        h = 1.14 + 0.55 * ((k * 0.618) % 1.0)
        r = 0.43 - 0.52 * (h - 1.10)
        p = V((r * math.cos(a), h, r * math.sin(a)))
        d = V((math.cos(a + 1.2 * k), 0.6 * math.sin(k), math.sin(a + k)))
        part(c, f"sprinkle{k}", tube([p - d.normalized() * 0.022,
                                      p + d.normalized() * 0.022], 0.009,
                                     sides=5), M[colours[k % 5]],
             levels=0)
    assembly("cone_top", coll, base + V((0, 2.0, 0)), point="cone_top")


if __name__ == "__main__":
    build()
