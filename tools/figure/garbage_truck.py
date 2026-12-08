"""Builds models/garbage_truck.blend: a Swedish rear-loading refuse truck
(sopbil) of the nineties, a white forward-control Volvo cab with a green
band before a green compactor body, RENHÅLLNING along its white stripe,
and at the back the tailgate over the hopper's mouth with a bin lifter.

    Blender -b --factory-startup --python tools/figure/garbage_truck.py

The cab, chassis, and wheels are tools/figure/lorry.py's, on
mov::fire_truck_rig's measures. The body is lofted like the cab, a box
whose upper corners round over broadly; the tailgate behind it is lofted
too, its back leaning in over the hopper, whose mouth is its end.

Assemblies: the body; the glass; the seats; the column; the steering
wheel, about its hub; the right front wheel and the right rear twins
(wheel, wheel_rear); the lifter, about its pivot at the hopper's sill,
which tips forward over it; and the bin the lifter carries, in the same
frame. Points: the seats, pedals, footrests, steering, the four wheels,
the lamps, the three amber beacons, the lifter's pivot, and the hopper.

Rebuilding discards hand edits to the .blend.
"""

import math
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(__file__))
from shapes import (V, RIGHT, UP, FORWARD, assembly, blob,  # noqa: E402
                    loft, merge, part, slab, torus, tube)
from bodywork import (M, Shell, box, end_samples, inset,  # noqa: E402
                      loop_tube, mirrored, samples)
import lorry  # noqa: E402
from lorry import (P, FINE, R, AXLE, H_ROOF, body_loft,  # noqa: E402
                   conformed)

OUT = os.path.join(lorry.ROOT, "models", "garbage_truck.blend")
REGISTRATION = "SOP 204"

BAND = (1.27, 1.44)
WB = 1.24           # half the body's width
HB = 1.30           # the body's underside
HT = 3.00           # its roof
Z_BODY_F = 0.98
Z_GATE = -2.55      # the tailgate's hinge line
Z_MOUTH = -3.30     # the hopper's mouth
PIVOT = P(0, 1.30, -3.36)
Z_BAR = -3.24

MATERIALS = {
    # Municipal white, a solid gloss under a clear coat.
    "cab": dict(colour=(0.93, 0.935, 0.925), metallic=0.04, roughness=0.3,
                coat=1.0),
    "band": dict(colour=(0.10, 0.46, 0.22), roughness=0.32, coat=0.8),
    "body": dict(colour=(0.12, 0.50, 0.24), roughness=0.34, coat=0.7),
    "stripe": dict(colour=(0.92, 0.925, 0.91), roughness=0.35, coat=0.5,
                   sheen=0.2),
    "yellow": dict(colour=(0.96, 0.76, 0.08), roughness=0.4, coat=0.3,
                   sheen=0.2),
    "warn_red": dict(colour=(0.82, 0.10, 0.08), roughness=0.4, sheen=0.2),
    "bumper": dict(colour=(0.26, 0.27, 0.28), roughness=0.6),
    "rim": dict(colour=(0.76, 0.77, 0.78), metallic=0.3, roughness=0.45),
    "hopper": dict(colour=(0.05, 0.05, 0.05), roughness=0.95),
    "bin": dict(colour=(0.14, 0.36, 0.17), roughness=0.6, sheen=0.2),
    "bin_lid": dict(colour=(0.10, 0.11, 0.11), roughness=0.6),
}


def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    coll = bpy.data.collections.new("garbage_truck")
    bpy.context.scene.collection.children.link(coll)
    lorry.make_materials(MATERIALS)

    body = assembly("body", coll, V((0, 0, 0)), mesh="body")
    shell = Shell()
    lorry.cab(shell, body, BAND,
              lambda tag: "band" if tag == "band" else "cab")
    lorry.front_end(shell, body, "chrome", "VOLVO", REGISTRATION)
    lorry.chassis(shell, body, Z_BAR, tank_z=(-1.20, 0.80))
    lorry.rear_guards(shell, body)
    lorry.rear_bar(shell, body, Z_BAR, REGISTRATION)
    compactor(shell, body)
    tailgate(shell, body)
    roof_gear(shell, body)
    shell.build(body, "body_shell")

    lorry.glass(coll)
    lorry.wheels(coll, "rim")
    lorry.seats(coll)
    lorry.steering(coll)
    lifter(coll)
    lorry.points(coll)
    for s, tag in ((1, "l"), (-1, "r")):
        assembly(f"taillight_{tag}", coll, P(0.87 * s, 0.70, Z_BAR - 0.05),
                 point=f"taillight_{tag}")
    for s, side in ((1, "left"), (-1, "right")):
        assembly(f"beacon_{side}", coll, P(0.80 * s, H_ROOF + 0.13, 2.55),
                 point=f"beacon_{side}")
    assembly("beacon_rear", coll, P(0, HT + 0.12, -2.38),
             point="beacon_rear")
    assembly("lifter_pivot", coll, PIVOT, point="lifter_pivot")
    assembly("hopper", coll, P(0, 1.55, Z_MOUTH - 0.05), point="hopper")

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=OUT, compress=True)
    print(f"wrote {OUT}: {len(coll.objects)} objects")


def section(hb, ht, rb=0.04, rt=0.30, w=WB, band=None):
    """Half a section of the body or the tailgate, bottom centre round to
    the top's, as runs of (tag, points): the underside, the rolled lower
    corner, the yellow rubbing strip, the green side with the white stripe
    across it when `band` is given, and the broad shoulder."""
    pts = [(0.0, hb)]
    tags = []

    def run(tag, ps):
        pts.extend(ps)
        tags.extend([tag] * len(ps))

    run("bottom", [(w - rb, hb)])
    run("skirt", [(w - rb + rb * math.sin(math.radians(a)),
                   hb + rb - rb * math.cos(math.radians(a)))
                  for a in (30, 60, 90)] + [(w, hb + 0.12)])
    if band:
        b0, b1 = band
        run("side", [(w, (hb + b0) / 2), (w, b0)])
        run("stripe", [(w, (b0 + b1) / 2), (w, b1)])
        run("side", [(w, ht - rt)])
    else:
        run("side", [(w, hb + 0.12 + (ht - rt - hb - 0.12) * k)
                     for k in (0.25, 0.5, 0.75, 1.0)] + [(w, ht - rt)])
    run("shoulder", [(w - rt + rt * math.cos(math.radians(a)),
                      ht - rt + rt * math.sin(math.radians(a)))
                     for a in (15, 30, 45, 60, 75, 90)])
    run("roof", [((w - rt) * k, ht + 0.01 * (1 - k * k))
                 for k in (0.66, 0.33, 0.0)])
    return pts, tags


STRIPE = (2.02, 2.40)


def paint(tag, z=None):
    return {"bottom": "under", "skirt": "yellow", "stripe": "stripe"}.get(
        tag, "body")


def rounded_ends(ring, z, z0, z1, r0, r1):
    for end, r, sign in ((z1, r1, 1), (z0, r0, -1)):
        d = (z - (end - sign * r)) * sign
        if d > 0:
            d = min(r, d)
            ring = inset(ring, r - math.sqrt(r * r - d * d))
    return ring


def compactor(shell, body):
    z0, z1 = Z_GATE, Z_BODY_F

    def ring(z):
        r, _ = mirrored(*section(HB, HT, band=STRIPE))
        return rounded_ends(r, z, z0, z1, 0.02, 0.06)

    _, tags = mirrored(*section(HB, HT, band=STRIPE))
    body_loft(shell, samples(z0, z1, 0.06, end_samples(z1, 0.06, 1, 8) +
                             end_samples(z0, 0.02, -1, 4)),
              ring, tags, paint, caps=("body", "body"))
    # The subframe it sits on, and the seams of its side panels.
    for s in (1, -1):
        lo, hi = sorted((0.36 * s, 0.52 * s))
        box(shell, P(lo, 1.06, -3.10), P(hi, HB, 0.95), "frame")
        for z in (-1.40, -0.25):
            lo, hi = sorted((s * (WB - 0.002), s * (WB + 0.003)))
            box(shell, P(lo, HB + 0.16, z - FINE / 2),
                P(hi, HT - 0.32, z + FINE / 2), "seam")
        # RENHÅLLNING along the stripe.
        place = lambda u, v, d, s=s: P(s * (WB + 0.003 + d), 2.21 + v,
                                       -0.78 - s * u)
        conformed(shell, "RENHÅLLNING", 0.25, 0.002, place, "body")
        # The side markers along the skirt.
        for z in (-2.3, -1.0, 0.3):
            lo, hi = sorted((s * (WB - 0.01), s * (WB + 0.012)))
            box(shell, P(lo, 1.35, z - 0.04), P(hi, 1.40, z + 0.04),
                "amber")
        # The tailgate's ram, from the body's flank up to its top.
        part(body, f"ram{s}", tube([P(s * (WB + 0.05), 1.62, -2.20),
                                    P(s * (WB + 0.05), 2.62, -2.62)], 0.045,
                                   sides=10), M["black"], levels=0)
        part(body, f"ram_rod{s}", tube([P(s * (WB + 0.05), 2.30, -2.48),
                                        P(s * (WB + 0.05), 2.85, -2.70)],
                                       0.022, sides=8), M["chrome"],
             levels=0)
        part(body, f"hinge{s}", slab(P(s * 0.95, HT + 0.02, Z_GATE),
                                     (0.06, 0.05, 0.08)), M["frame"],
             levels=0, bevel=0.01)
    # The exhaust's stack, up behind the cab on the right.
    part(body, "stack", tube([P(-1.00, 1.02, 1.05), P(-1.00, 1.10, 1.05),
                              P(-1.00, 3.06, 1.05)], 0.055, sides=12),
         M["black"], levels=0)
    part(body, "stack_shield", tube([P(-1.00, 2.0, 1.05),
                                     P(-1.00, 2.75, 1.05)], 0.068,
                                    sides=12), M["chrome"], levels=0)


def top(z):
    t = (Z_GATE - z) / (Z_GATE - Z_MOUTH)
    if t <= 0.2:
        return HT
    return HT - 1.20 * ((t - 0.2) / 0.8) ** 1.25


def under(z):
    t = max(0.0, min(1.0, (Z_GATE - z) / (Z_GATE - Z_MOUTH)))
    return HB - 0.24 * math.sin(math.pi * t) ** 0.7


def tailgate(shell, body):
    z0, z1 = Z_MOUTH, Z_GATE - 0.004

    def half(z):
        ht, hb = top(z), under(z)
        return section(hb, ht, rt=min(0.30, (ht - hb) * 0.4))

    def ring(z):
        return rounded_ends(mirrored(*half(z))[0], z, z0, z1, 0.03, 0.01)

    _, tags = mirrored(*half(Z_GATE))
    body_loft(shell, samples(z0, z1, 0.02, end_samples(z0, 0.03, -1, 5)),
              ring, tags, lambda tag, z: "under" if tag == "bottom" else
              ("yellow" if tag == "skirt" else "body"),
              caps=("hopper", "body"))
    # The seal round the tailgate where it shuts on the body.
    pts = [P(x, h, Z_GATE) for x, h in
           mirrored(*section(HB, HT + 0.005, w=WB + 0.008, band=STRIPE))[0]]
    part(body, "gate_seal", loop_tube(pts, 0.014), M["rubber"], levels=0)
    # The sill over the lifter, yellow, and warning blocks down the
    # tailgate's back, red and yellow.
    box(shell, P(-1.02, 1.24, Z_MOUTH - 0.06), P(1.02, 1.32, Z_MOUTH + 0.02),
        "yellow")
    for s in (1, -1):
        lo, hi = sorted((0.82 * s, 1.14 * s))
        n = 6
        for k in range(n):
            za = Z_MOUTH + 0.01 + (0.58 * k / n)
            zb = Z_MOUTH + 0.01 + (0.58 * (k + 1) / n)
            pts = [P(x, top(z) + 0.006, z) for x, z in
                   ((lo, za), (hi, za), (hi, zb), (lo, zb))]
            start = shell.mark()
            shell.polygon(pts, "warn_red" if k % 2 else "yellow")
            shell.orient(start, lambda c: V((0, 1, -0.4)))
        # The tail lamps high on the tailgate's flanks.
        lo, hi = sorted((s * (WB - 0.02), s * (WB + 0.012)))
        box(shell, P(lo, 1.62, Z_MOUTH + 0.10), P(hi, 1.74, Z_MOUTH + 0.20),
            "tail_light")


def roof_gear(shell, body):
    """The two amber beacons on the cab's roof and the third on the body,
    the work lamps at the back, and a ladder up the body's front."""
    for name, c in (("beacon_l", P(0.80, H_ROOF + 0.02, 2.55)),
                    ("beacon_r", P(-0.80, H_ROOF + 0.02, 2.55)),
                    ("beacon_b", P(0, HT + 0.01, -2.38))):
        part(body, f"{name}_base", loft([(c, 0.085, 0.085),
                                         (c + UP * 0.04, 0.08, 0.08)],
                                        RIGHT, sides=24), M["black"],
             levels=0)
        part(body, name, loft([(c + UP * (0.04 + dh), r, r) for dh, r in
                               ((0.0, 0.072), (0.07, 0.07), (0.12, 0.058),
                                (0.15, 0.035), (0.16, 0.004))], RIGHT,
                              sides=24), M["beacon"], levels=0)
    for s in (1, -1):
        c = P(s * 0.70, HT - 0.10, -2.60)
        part(body, f"work_lamp{s}", slab(c, (0.08, 0.06, 0.04)), M["black"],
             levels=0, bevel=0.01)
        box(shell, c + V((-0.065, -0.045, -0.05)), c + V((0.065, 0.045,
                                                          -0.035)), "lens")
    for x in (0.55, 0.85):
        part(body, f"ladder_rail{x}", tube([P(x, 1.40, Z_BODY_F + 0.04),
                                            P(x, 2.95, Z_BODY_F + 0.04)],
                                           0.018, sides=6), M["alu"],
             levels=0)
    for h in (1.55, 1.85, 2.15, 2.45, 2.75):
        part(body, f"rung{h}", tube([P(0.55, h, Z_BODY_F + 0.04),
                                     P(0.85, h, Z_BODY_F + 0.04)], 0.014,
                                    sides=6), M["alu"], levels=0)


def lifter(coll):
    """The bin lifter on its pivot at the sill: two arms down to a comb
    that holds a bin's lip, and, as an assembly of its own, the bin it
    holds, a green 240 litre wheelie bin with its lid shut."""
    asm = assembly("lifter", coll, PIVOT, mesh="lifter")

    def rel(p):
        return p - PIVOT

    for s in (1, -1):
        part(asm, f"arm{s}", slab(rel(P(s * 0.36, 1.12, -3.40)),
                                  (0.035, 0.20, 0.035)), M["yellow"],
             levels=0, bevel=0.008)
        part(asm, f"knuckle{s}", loft([(rel(P(s * 0.32, 1.30, -3.36)), 0.06,
                                        0.06),
                                       (rel(P(s * 0.42, 1.30, -3.36)), 0.06,
                                        0.06)], UP, sides=12),
             M["frame"], levels=0)
        part(asm, f"ram{s}", tube([rel(P(s * 0.48, 0.70, -3.30)),
                                   rel(P(s * 0.48, 1.18, -3.36))], 0.035,
                                  sides=8), M["black"], levels=0)
    part(asm, "comb", slab(rel(P(0, 0.98, -3.43)), (0.42, 0.09, 0.03)),
         M["yellow"], levels=0, bevel=0.01)
    part(asm, "teeth", merge(*[
        slab(rel(P(x, 1.08, -3.47)), (0.03, 0.015, 0.035))
        for x in (-0.30, -0.10, 0.10, 0.30)]), M["frame"], levels=0)

    bin_asm = assembly("bin", coll, PIVOT, mesh="bin")
    shell = Shell()
    # The bin's tub, narrowing to its foot, from just behind the comb.
    zf, h1 = -3.47, 1.06

    def tub(h):
        k = (h1 - h) / (h1 - 0.20)
        return 0.29 - 0.04 * k, 0.36 - 0.05 * k

    rows = []
    for h in (0.20, 0.24, 0.45, 0.70, 0.95, h1):
        w, d = tub(h)
        zc = zf - d
        ring = []
        for i in range(24):
            a = 2 * math.pi * i / 24
            cx, cz = math.cos(a), math.sin(a)
            # A superellipse: a box with rounded corners.
            px = w * math.copysign(abs(cx) ** 0.35, cx)
            pz = d * math.copysign(abs(cz) ** 0.35, cz)
            ring.append(rel(P(px, h, zc + pz)))
        rows.append(ring)
    start = shell.mark()
    shell.grid(rows, "bin", wrap=True)
    shell.polygon(rows[0], "bin")
    shell.orient_closed(start)
    w, d = tub(h1)
    part(bin_asm, "lid", slab(rel(P(0, h1 + 0.03, zf - d)),
                              (w + 0.03, 0.03, d + 0.03)), M["bin_lid"],
         levels=0, bevel=0.012)
    part(bin_asm, "handle", tube([rel(P(-0.22, 1.02, zf + 0.01)),
                                  rel(P(0.22, 1.02, zf + 0.01))], 0.018,
                                 sides=8), M["bin"], levels=0)
    for s in (1, -1):
        c = rel(P(s * 0.27, 0.30, zf - 0.08))
        part(bin_asm, f"bin_wheel{s}", loft([(c - RIGHT * 0.025, 0.10, 0.10),
                                             (c + RIGHT * 0.025, 0.10,
                                              0.10)], UP, sides=16),
             M["rubber"], levels=0)
    shell.build(bin_asm, "bin_tub")


if __name__ == "__main__":
    build()
