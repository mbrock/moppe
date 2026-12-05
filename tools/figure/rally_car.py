"""Builds models/rally_car.blend: a classic Nordic AWD forest rally coupe.

    Blender -b --factory-startup --python tools/figure/rally_car.py

An iconic 1980s/90s Group B / Scandinavian gravel rally racer: low, wide
box-flared fenders, aggressive sloped bonnet with a quad round rally light
pod and turbo hood vent, roof intake scoop, twin-pillar rear rally wing,
red gravel mudflaps behind all four wheels, visible interior tubular roll
cage with racing bucket seats, twin chrome exhaust tips, and deep-dish
gold multi-spoke rally wheels wrapped in chunky gravel tyres.

Model space is the game's frame -- x to the driver's left, y up, z forward
-- with origin midway between the axles at axle height (road at y = -0.34 m).

Rebuilding discards hand edits to the .blend.
"""

import math
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(__file__))
from shapes import (V, RIGHT, UP, FORWARD, Cage, assembly,  # noqa
                    blender, loft, material, merge, part, slab, torus, tube)

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "models", "rally_car.blend")

# Key dimensions (metres); y = 0 is axle height (road at y = -WHEEL_RADIUS).
WHEEL_RADIUS = 0.34
TRACK = 0.80
AXLE = 1.32

Z_NOSE = 2.08
Z_TAIL = -2.02
W_BODY = 0.84
W_FLARE = 0.94

Y_SILL = -0.10
Y_BELT = 0.44
Y_HOOD_FRONT = 0.34
Y_HOOD_REAR = 0.48
Y_ROOF = 0.98

Z_WIND_BOT = 0.84
Z_WIND_TOP = 0.26
Z_ROOF_REAR = -0.74
Z_REAR_BOT = -1.46
W_ROOF = 0.62

# Seating (left-hand drive + co-driver seat).
SEAT_X = 0.36
SEAT_Y = 0.12
SEAT_Z = -0.22

STEERING_HUB = V((SEAT_X, 0.46, 0.32))
COLUMN = V((0.0, -0.14, 0.54)).normalized()
STEERING_RADIUS = 0.165

O = V((0.0, 0.0, 0.0))

COLOURS = {
    "rally_blue":  (0.055, 0.215, 0.660),  # Iconic Nordic rally royal blue
    "blue_dark":   (0.035, 0.145, 0.470),  # Shaded blue trim / flares
    "rally_gold":  (0.950, 0.720, 0.075),  # Swedish rally gold livery & rims
    "gold_dark":   (0.720, 0.510, 0.055),  # Inner wheel dish gold
    "white":       (0.920, 0.925, 0.910),  # Door number plate & roof accents
    "mudflap_red": (0.820, 0.105, 0.095),  # Rally mudflaps, tow hook, seats
    "charcoal":    (0.110, 0.115, 0.130),  # Grille, bumper trim, diffuser
    "chassis":     (0.075, 0.078, 0.088),  # Underbody & wheel wells
    "steel":       (0.460, 0.485, 0.520),  # Skidplate & roll-cage hardware
    "chrome":      (0.840, 0.865, 0.900),  # Exhaust tips & light bezels
    "tire":        (0.055, 0.057, 0.062),  # Chunky gravel rally rubber
    "rubber":      (0.085, 0.088, 0.095),  # Window seals, steering rim
    "seat":        (0.145, 0.140, 0.150),  # Bucket seat bolsters
    "dash":        (0.115, 0.118, 0.125),  # Flocked anti-glare rally dash
    "cage_white":  (0.820, 0.830, 0.840),  # Welded tubular roll cage
    "glass":       (0.280, 0.400, 0.460),  # Tinted rally safety glass
    "headlight":   (1.000, 0.970, 0.840),  # Warm xenon headlights
    "rally_pod":   (1.000, 0.960, 0.780),  # Quad rally spot lenses
    "tail_light":  (0.920, 0.080, 0.060),  # Rear brake lamps
    "amber":       (0.980, 0.560, 0.050),  # Front indicators
}

METALS = {"steel", "chrome", "rally_gold", "gold_dark"}
GLOSS = {"rally_blue", "blue_dark", "white", "rally_gold", "mudflap_red"}
LAMPS = {"headlight", "rally_pod", "tail_light", "amber"}


def materials():
    out = {}
    for name, col in COLOURS.items():
        if name == "glass":
            out[name] = material(
                name, col, roughness=0.02, metallic=0.0,
                transmission=1.0, ior=1.52, tint=(0.82, 0.90, 0.92),
            )
        elif name in LAMPS:
            out[name] = material(
                name, col, roughness=0.14, metallic=0.0, coat=0.5, emit=True,
            )
        elif name in METALS:
            out[name] = material(
                name, col,
                roughness=0.18 if name == "chrome" else 0.30,
                metallic=0.92 if name == "chrome" else 0.78,
                coat=0.35 if "gold" in name else 0.1,
            )
        elif name in GLOSS:
            out[name] = material(
                name, col, roughness=0.22, metallic=0.14,
                coat=0.75, coat_roughness=0.07,
            )
        else:
            out[name] = material(
                name, col,
                roughness=0.84 if name in ("tire", "rubber", "dash") else 0.56,
                metallic=0.08 if name in ("charcoal", "chassis") else 0.0,
            )
    return out


def prism_x(profile_yz, x0, x1):
    """Extrude a 2D (y, z) polygon cleanly along X from x0 to x1."""
    cage = Cage()
    n = len(profile_yz)
    for y, z in profile_yz:
        cage.verts.append(V((x0, y, z)))
    for y, z in profile_yz:
        cage.verts.append(V((x1, y, z)))
    cage.faces.append(list(range(n)))
    cage.faces.append(list(reversed(range(n, 2 * n))))
    for i in range(n):
        j = (i + 1) % n
        cage.faces.append([i, j, n + j, n + i])
    cy = sum(p[0] for p in profile_yz) / n
    cz = sum(p[1] for p in profile_yz) / n
    cage.orient(lambda _: V((0.5 * (x0 + x1), cy, cz)))
    return cage


def quad_pane(pts):
    """Thin double-sided glass pane from 4 model-space corner tuples."""
    cage = Cage()
    for p in pts:
        cage.verts.append(V(p))
    cage.faces.append([0, 1, 2, 3])
    cage.faces.append([3, 2, 1, 0])
    return cage


def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    coll = bpy.context.scene.collection
    m = materials()

    body(coll, m)
    wheel(coll, m)
    seats(coll, m)
    steering(coll, m)
    glass(coll, m)

    # Wheel hub positions.
    for tag, sx, sz in (
        ("fl", 1, 1),
        ("fr", -1, 1),
        ("rl", 1, -1),
        ("rr", -1, -1),
    ):
        assembly(f"wheel_{tag}", coll, V((sx * TRACK, 0.0, sz * AXLE)),
                 point=f"wheel_{tag}")

    # Seating & pedal reference points.
    assembly("seat_driver", coll, V((SEAT_X, SEAT_Y, SEAT_Z)),
             point="seat_driver")
    assembly("seat_passenger", coll, V((-SEAT_X, SEAT_Y, SEAT_Z)),
             point="seat_passenger")
    assembly("pedal_left", coll, V((SEAT_X + 0.12, -0.02, 0.66)),
             point="pedal_left")
    assembly("pedal_right", coll, V((SEAT_X - 0.12, -0.02, 0.66)),
             point="pedal_right")
    assembly("footrest_left", coll, V((-SEAT_X + 0.16, -0.04, 0.64)),
             point="footrest_left")
    assembly("footrest_right", coll, V((-SEAT_X - 0.16, -0.04, 0.64)),
             point="footrest_right")

    # Quad rally light pods, headlights, taillights, and twin exhaust tips!
    for tag, x_pos in (("pod_ll", 0.42), ("pod_l", 0.15),
                       ("pod_r", -0.15), ("pod_rr", -0.42)):
        assembly(tag, coll, V((x_pos, 0.46, 1.97)), point=tag)
    for tag, s in (("l", 1), ("r", -1)):
        assembly(f"headlight_{tag}", coll, V((0.62 * s, 0.24, Z_NOSE + 0.01)),
                 point=f"headlight_{tag}")
        assembly(f"taillight_{tag}", coll, V((0.60 * s, 0.30, Z_TAIL - 0.01)),
                 point=f"taillight_{tag}")
        assembly(f"exhaust_{tag}", coll, V((0.46 * s, -0.03, Z_TAIL - 0.09)),
                 point=f"exhaust_{tag}")

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=OUT, compress=True)
    print(f"wrote {OUT}")


def body(coll, m):
    """Wide-body Group B rally coupe shell, box flares, quad rally light pod,
    rear wing, red mudflaps, skidplate, roll cage, and twin exhaust."""
    b = assembly("body", coll, O, mesh="body")

    # 1. Underbody chassis floorpan & front alloy rally skidplate (hasplåt).
    part(b, "floorpan",
         slab(V((0.0, Y_SILL + 0.06, 0.02)), (W_BODY - 0.10, 0.07, 1.88)),
         m["chassis"], levels=0)
    # Front angled alloy sump guard skidplate!
    part(b, "skidplate",
         prism_x([
             (Y_SILL - 0.02, 1.25),
             (Y_SILL + 0.02, 1.25),
             (0.06, Z_NOSE - 0.04),
             (0.00, Z_NOSE - 0.02),
         ], -0.46, 0.46),
         m["steel"], levels=0, smooth=False)

    # 2. Main sculpted rally lower body hull (sloped bonnet -> cabin waist ->
    #    crisp boxy rear deck, avoiding the wheel-well arches).
    # Center fuselage between the axles (sills + doors + hood + rear deck).
    part(b, "mid_tub",
         prism_x([
             (Y_SILL, -0.84),
             (Y_BELT, -0.84),
             (Y_BELT, 0.84),
             (Y_SILL, 0.84),
         ], -W_BODY, W_BODY),
         m["rally_blue"], levels=0, smooth=False)

    # Upper deck spanning full length above the wheel arches (clear of tyres!).
    part(b, "upper_hood",
         prism_x([
             (0.24, Z_NOSE - 0.02),
             (Y_HOOD_FRONT, Z_NOSE - 0.06),
             (Y_HOOD_REAR, Z_WIND_BOT + 0.02),
             (0.26, Z_WIND_BOT + 0.02),
         ], -W_BODY, W_BODY),
         m["rally_blue"], levels=0, smooth=False)

    part(b, "upper_tail",
         prism_x([
             (0.24, Z_TAIL + 0.02),
             (Y_BELT + 0.04, Z_TAIL + 0.04),
             (Y_BELT + 0.03, -0.84),
             (0.24, -0.84),
         ], -W_BODY, W_BODY),
         m["rally_blue"], levels=0, smooth=False)

    # Narrow inner fender spine between the wheels front & rear.
    part(b, "front_bay_core",
         slab(V((0.0, 0.14, AXLE)), (0.48, 0.22, 0.56)),
         m["chassis"], levels=0)
    part(b, "rear_bay_core",
         slab(V((0.0, 0.14, -AXLE)), (0.48, 0.22, 0.56)),
         m["chassis"], levels=0)

    # Front nose apron & rear bumper apron (inset 6 mm in X to avoid coplanar
    # overlap with upper_hood / upper_tail side walls).
    part(b, "front_nose",
         prism_x([
             (0.02, Z_NOSE - 0.04),
             (Y_HOOD_FRONT + 0.01, Z_NOSE),
             (Y_HOOD_FRONT + 0.01, Z_NOSE - 0.36),
             (0.02, Z_NOSE - 0.36),
         ], -(W_BODY - 0.006), W_BODY - 0.006),
         m["rally_blue"], levels=0, smooth=False)
    part(b, "rear_apron",
         prism_x([
             (0.02, Z_TAIL + 0.02),
             (0.32, Z_TAIL),
             (0.32, Z_TAIL + 0.34),
             (0.02, Z_TAIL + 0.34),
         ], -(W_BODY - 0.006), W_BODY - 0.006),
         m["rally_blue"], levels=0, smooth=False)

    # 3. Signature Group B Wide Box-Flare Fenders (front & rear, left & right)!
    for s in (-1, 1):
        # Side skirt rocker panel connecting front & rear box flares.
        part(b, f"rocker_{s}",
             slab(V((0.89 * s, Y_SILL + 0.07, 0.0)), (0.06, 0.08, 0.84)),
             m["blue_dark"], levels=0, bevel=0.015)

        for z_ax, tag in ((AXLE, "f"), (-AXLE, "r")):
            # Pressed arch with an outboard return lip. Each station
            # shares its edge with the next around the tyre opening.
            arch = Cage()
            for i in range(13):
                angle = math.radians(-12 + 204 * i / 12)
                for width, radius in ((0.81, 0.455), (W_FLARE, 0.420),
                                      (W_FLARE, 0.375), (0.81, 0.375)):
                    arch.verts.append(V((width * s, radius * math.sin(angle),
                                         z_ax + radius * math.cos(angle))))
                if i:
                    for j in range(4):
                        k = (j + 1) % 4
                        face = [4*i-4+j, 4*i-4+k, 4*i+k, 4*i+j]
                        arch.faces.append(face if s == 1 else face[::-1])
            arch.faces.extend(([0, 3, 2, 1], [48, 49, 50, 51]))
            def inside_arch(point):
                radial = V((0, point.y, point.z - z_ax)).normalized()
                return V((0.875 * s, 0, z_ax)) + radial * 0.402
            arch.orient(inside_arch)
            part(b, f"flare_{tag}_{s}", arch, m["rally_blue"],
                 levels=0, smooth=False)
            # Bold RED rally mudflap hanging cleanly behind every wheel!
            part(b, f"mudflap_{tag}_{s}",
                 slab(V((TRACK * s, -0.10, z_ax - 0.42)),
                      (0.16, 0.16, 0.012)),
                 m["mudflap_red"], levels=0)

        # Scandinavian Rally Gold racing stripe & Arctic White race number square!
        part(b, f"gold_stripe_mid_{s}",
             slab(V(((W_BODY + 0.006) * s, 0.16, 0.0)), (0.008, 0.065, 0.83)),
             m["rally_gold"], levels=0)
        part(b, f"gold_stripe_hi_{s}",
             slab(V(((W_BODY + 0.006) * s, 0.26, 0.0)), (0.008, 0.025, 0.83)),
             m["rally_gold"], levels=0)
        part(b, f"door_plate_{s}",
             slab(V(((W_BODY + 0.014) * s, 0.20, 0.06)), (0.008, 0.16, 0.22)),
             m["white"], levels=0)

        # A competition seven, facing the reader on either door.
        for n, profile in enumerate((
            [(0.306, 0.15), (0.306, -0.035), (0.266, -0.035), (0.266, 0.15)],
            [(0.278, -0.035), (0.278, 0.020), (0.086, 0.115), (0.086, 0.057)],
        )):
            profile = [(y, 0.06 + s * (z - 0.06)) for y, z in profile]
            x = s * (W_BODY + 0.024)
            part(b, f"number_{s}_{n}", prism_x(profile, x - 0.001, x + 0.001),
                 m["charcoal"], levels=0, smooth=False)

    # 4. Aggressive Rally Front Fascia: matte grille, splitter, headlights,
    #    red tow hook, hood turbo scoop, AND the iconic Quad Rally Light Pod!
    part(b, "front_splitter",
         slab(V((0.0, 0.02, Z_NOSE + 0.02)), (W_BODY + 0.05, 0.035, 0.14)),
         m["charcoal"], levels=0, bevel=0.01)
    part(b, "front_grille",
         slab(V((0.0, 0.23, Z_NOSE - 0.01)), (0.46, 0.09, 0.04)),
         m["charcoal"], levels=0)
    # Gold rally badge bar across grille.
    part(b, "grille_bar",
         slab(V((0.0, 0.23, Z_NOSE + 0.015)), (0.14, 0.022, 0.015)),
         m["rally_gold"], levels=0)
    # Front red steel recovery tow hook!
    part(b, "tow_hook_f",
         torus(V((0.46, 0.03, Z_NOSE + 0.09)), UP, FORWARD, 0.048,
               (0.014, 0.014), 12, 6),
         m["mudflap_red"], levels=0)

    for s in (-1, 1):
        # Twin square rally headlights + amber corner indicators.
        part(b, f"headlight_{s}",
             slab(V((0.62 * s, 0.24, Z_NOSE - 0.005)), (0.14, 0.075, 0.03)),
             m["headlight"], levels=0)
        part(b, f"indicator_{s}",
             slab(V((0.79 * s, 0.24, Z_NOSE - 0.02)), (0.045, 0.070, 0.03)),
             m["amber"], levels=0)

    # Hood turbo intercooler scoop & side louvers.
    part(b, "hood_scoop",
         prism_x([
             (0.41, 1.56),
             (0.50, 1.54),
             (0.47, 1.10),
             (0.44, 1.10),
         ], -0.24, 0.24),
         m["rally_blue"], levels=0, smooth=False)
    part(b, "hood_scoop_mouth",
         slab(V((0.0, 0.455, 1.56)), (0.21, 0.038, 0.02)),
         m["charcoal"], levels=0)
    for s in (-1, 1):
        part(b, f"hood_vent_{s}",
             slab(V((0.48 * s, 0.44, 1.24)), (0.12, 0.014, 0.16)),
             m["charcoal"], levels=0)

    # ICONIC QUAD RALLY LIGHT POD BAR across the bonnet nose!
    part(b, "pod_housing",
         slab(V((0.0, 0.42, 1.84)), (0.58, 0.075, 0.13)),
         m["charcoal"], levels=0, bevel=0.025)
    for idx, x_pos in enumerate((0.42, 0.15, -0.15, -0.42)):
        # Round lamp housing bucket + chrome bezel + bright rally lens!
        part(b, f"pod_can_{idx}",
             loft([(V((x_pos, 0.46, 1.80)), 0.105, 0.105),
                   (V((x_pos, 0.46, 1.94)), 0.115, 0.115)],
                  RIGHT, sides=16),
             m["charcoal"], levels=0)
        part(b, f"pod_bezel_{idx}",
             torus(V((x_pos, 0.46, 1.95)), FORWARD, UP, 0.108,
                   (0.014, 0.014), 16, 6),
             m["chrome"], levels=0)
        part(b, f"pod_lens_{idx}",
             loft([(V((x_pos, 0.46, 1.94)), 0.098, 0.098),
                   (V((x_pos, 0.46, 1.965)), 0.088, 0.088)],
                  RIGHT, sides=14),
             m["rally_pod"], levels=0)

    # 5. Sleek Rally Coupe Greenhouse Roof, Pillars, Roof Scoop & Wing Mirrors!
    part(b, "roof_panel",
         prism_x([
             (Y_ROOF - 0.04, Z_ROOF_REAR),
             (Y_ROOF, Z_ROOF_REAR + 0.08),
             (Y_ROOF, Z_WIND_TOP - 0.04),
             (Y_ROOF - 0.04, Z_WIND_TOP + 0.04),
         ], -W_ROOF, W_ROOF),
         m["rally_blue"], levels=0, smooth=False)
    # White roof air intake scoop!
    part(b, "roof_scoop",
         prism_x([
             (Y_ROOF - 0.01, 0.18),
             (Y_ROOF + 0.085, 0.15),
             (Y_ROOF + 0.06, -0.22),
             (Y_ROOF - 0.01, -0.28),
         ], -0.14, 0.14),
         m["white"], levels=0, smooth=False)
    part(b, "roof_scoop_mouth",
         slab(V((0.0, Y_ROOF + 0.038, 0.175)), (0.11, 0.036, 0.015)),
         m["charcoal"], levels=0)
    # Whip rally radio antenna on rear roof.
    part(b, "antenna",
         tube([V((0.0, Y_ROOF, -0.58)), V((0.0, Y_ROOF + 0.48, -0.82))],
              0.008, sides=6),
         m["charcoal"], levels=0)

    # A, B, and C pillars framing the cabin glass + wing mirrors.
    for s in (-1, 1):
        # A-pillar (raked windshield post).
        part(b, f"a_pillar_{s}",
             tube([V(((W_BODY - 0.06) * s, Y_BELT + 0.01, Z_WIND_BOT)),
                   V(((W_ROOF - 0.02) * s, Y_ROOF - 0.02, Z_WIND_TOP))],
                  0.036, sides=8),
             m["rally_blue"], levels=0)
        # B-pillar (blackout center post).
        part(b, f"b_pillar_{s}",
             tube([V(((W_BODY - 0.06) * s, Y_BELT + 0.01, -0.26)),
                   V(((W_ROOF - 0.02) * s, Y_ROOF - 0.02, -0.30))],
                  0.034, sides=8),
             m["charcoal"], levels=0)
        # Wide boxy Group B C-pillar!
        part(b, f"c_pillar_{s}",
             prism_x([
                 (Y_BELT, Z_REAR_BOT + 0.02),
                 (Y_BELT, Z_REAR_BOT + 0.42),
                 (Y_ROOF - 0.02, Z_ROOF_REAR + 0.16),
                 (Y_ROOF - 0.02, Z_ROOF_REAR - 0.04),
             ], min(0.70 * s, 0.62 * s), max(0.70 * s, 0.62 * s)),
             m["rally_blue"], levels=0, smooth=False)
        # Compact white rally aero wing mirrors.
        part(b, f"mirror_arm_{s}",
             slab(V(((W_BODY + 0.04) * s, Y_BELT + 0.08, 0.50)),
                  (0.06, 0.02, 0.03)),
             m["charcoal"], levels=0)
        part(b, f"mirror_cap_{s}",
             slab(V(((W_BODY + 0.11) * s, Y_BELT + 0.11, 0.48)),
                  (0.075, 0.055, 0.055)),
             m["white"], levels=0, bevel=0.018)

    # 6. Visible Welded White Interior Tubular Roll Cage & Flocked Rally Dash!
    part(b, "dashboard",
         slab(V((0.0, 0.36, 0.56)), (W_BODY - 0.12, 0.16, 0.24)),
         m["dash"], levels=0, bevel=0.02)
    # Main rear hoop & diagonal X-brace behind seats (visible through glass!).
    for s in (-1, 1):
        part(b, f"cage_upright_{s}",
             tube([V((0.56 * s, 0.06, -0.44)),
                   V((0.52 * s, Y_ROOF - 0.08, -0.44))], 0.024, sides=8),
             m["cage_white"], levels=0)
        part(b, f"cage_backstay_{s}",
             tube([V((0.52 * s, Y_ROOF - 0.08, -0.44)),
                   V((0.52 * s, 0.34, -1.24))], 0.022, sides=8),
             m["cage_white"], levels=0)
        part(b, f"cage_roofrail_{s}",
             tube([V((0.52 * s, Y_ROOF - 0.08, -0.44)),
                   V((0.52 * s, Y_ROOF - 0.09, 0.22))], 0.022, sides=8),
             m["cage_white"], levels=0)
    part(b, "cage_crossbar",
         tube([V((-0.52, Y_ROOF - 0.08, -0.44)),
               V((0.52, Y_ROOF - 0.08, -0.44))], 0.024, sides=8),
         m["cage_white"], levels=0)
    part(b, "cage_diag",
         tube([V((-0.52, Y_ROOF - 0.08, -0.44)),
               V((0.54, 0.12, -0.44))], 0.020, sides=8),
         m["cage_white"], levels=0)

    # 7. Big Twin-Pillar Group B Rear Rally Wing, Taillights, Diffuser & Twin Exhaust!
    part(b, "wing_blade",
         prism_x([
             (0.84, -1.78),
             (0.90, -1.78),
             (0.94, -2.06),
             (0.88, -2.06),
         ], -0.82, 0.82),
         m["rally_blue"], levels=0, smooth=False)
    for s in (-1, 1):
        # Twin vertical wing uprights + bold gold-trimmed side endplates!
        part(b, f"wing_upright_{s}",
             slab(V((0.54 * s, 0.67, -1.86)), (0.032, 0.21, 0.12)),
             m["rally_blue"], levels=0, bevel=0.008)
        part(b, f"wing_endplate_{s}",
             slab(V((0.83 * s, 0.89, -1.92)), (0.018, 0.14, 0.18)),
             m["rally_gold"], levels=0, bevel=0.005)
        # Wide rally taillight cluster.
        part(b, f"taillight_{s}",
             slab(V((0.60 * s, 0.30, Z_TAIL - 0.005)), (0.18, 0.068, 0.03)),
             m["tail_light"], levels=0)
        # Twin chrome rally exhaust pipes!
        part(b, f"exhaust_{s}",
             loft([(V((0.46 * s, -0.03, Z_TAIL + 0.16)), 0.044, 0.044),
                   (V((0.46 * s, -0.03, Z_TAIL - 0.10)), 0.048, 0.048)],
                  RIGHT, sides=12),
             m["chrome"], levels=0)
    # Matte black rear taillight panel & lower diffuser (clear of taillights).
    part(b, "rear_blackout",
         slab(V((0.0, 0.30, Z_TAIL - 0.002)), (0.415, 0.064, 0.022)),
         m["charcoal"], levels=0)
    part(b, "rear_diffuser",
         slab(V((0.0, 0.01, Z_TAIL + 0.02)), (0.68, 0.05, 0.10)),
         m["charcoal"], levels=0, bevel=0.01)


def wheel(coll, m):
    """Chunky 0.34 m gravel rally tyre on a deep-dish 10-spoke Rally Gold rim."""
    w = assembly("wheel", coll, O, mesh="wheel")
    r_out = WHEEL_RADIUS
    r_rim = 0.21
    half_w = 0.135

    # Solid watertight torus tyre carcass (guaranteed outward normals!).
    r_tube = 0.5 * (r_out - r_rim + 0.025)
    r_mid = r_out - r_tube
    part(w, "tyre",
         torus(O, RIGHT, UP, r_mid, (r_tube, half_w), 28, 14),
         m["tire"], levels=0)

    # 20 staggered chunky gravel rally tread blocks!
    lugs = []
    for i in range(20):
        ang = 2.0 * math.pi * i / 20.0
        for sx in (-0.068, 0.068):
            a2 = ang + (0.0 if sx < 0 else math.pi / 20.0)
            ca, sa = math.cos(a2), math.sin(a2)
            rad = V((0.0, ca, sa))
            tan = V((0.0, -sa, ca))
            lugs.append(
                slab(V((sx, 0.0, 0.0)) + rad * (r_out - 0.010),
                     (0.044, 0.016, 0.036), axes=(RIGHT, rad, tan)))
    part(w, "tread_lugs", merge(*lugs), m["tire"], levels=0)

    # Deep-dish Rally Gold multi-spoke alloy rim!
    part(w, "rim_barrel",
         loft([(V((-half_w + 0.02, 0, 0)), r_rim + 0.005, r_rim + 0.005),
               (V((half_w - 0.02, 0, 0)), r_rim + 0.005, r_rim + 0.005)],
              UP, sides=28, close=(False, False)),
         m["gold_dark"], levels=0)
    part(w, "rim_lip",
         torus(V((-half_w + 0.028, 0, 0)), RIGHT, UP, r_rim,
               (0.016, 0.016), 20, 8),
         m["rally_gold"], levels=0)
    part(w, "rim_inner_disc",
         loft([(V((-0.02, 0, 0)), r_rim - 0.02, r_rim - 0.02),
               (V((0.06, 0, 0)), r_rim - 0.02, r_rim - 0.02)],
              UP, sides=16),
         m["steel"], levels=0)
    # 10 iconic crisp rally spokes!
    spokes = []
    for i in range(10):
        ang = 2.0 * math.pi * i / 10.0
        ca, sa = math.cos(ang), math.sin(ang)
        rad = V((0.0, ca, sa))
        tan = V((0.0, -sa, ca))
        spokes.append(
            slab(V((-0.065, 0.0, 0.0)) + rad * 0.115,
                 (0.022, 0.085, 0.014), axes=(RIGHT, rad, tan)))
    part(w, "spokes", merge(*spokes), m["rally_gold"], levels=0)
    for i in range(5):
        a = 2 * math.pi * i / 5
        y, z = 0.039 * math.cos(a), 0.039 * math.sin(a)
        part(w, f"wheel_nut_{i}",
             loft([(V((-0.125, y, z)), 0.011, 0.011),
                   (V((-0.110, y, z)), 0.011, 0.011)], UP, sides=6),
             m["steel"], levels=0, smooth=False)
    # Centre boss.

    part(w, "hub_cap",
         loft([(V((-0.115, 0, 0)), 0.052, 0.052),
               (V((0.02, 0, 0)), 0.058, 0.058)],
              UP, sides=12),
         m["charcoal"], levels=0)


def seats(coll, m):
    """Pair of deep-bolster racing bucket seats (driver + co-driver)."""
    s_asm = assembly("seats", coll, O, mesh="seats")
    for tag, sx in (("driver", SEAT_X), ("pass", -SEAT_X)):
        part(s_asm, f"cushion_{tag}",
             slab(V((sx, SEAT_Y - 0.03, SEAT_Z + 0.06)), (0.23, 0.06, 0.24)),
             m["seat"], levels=0, bevel=0.02)
        part(s_asm, f"back_{tag}",
             slab(V((sx, SEAT_Y + 0.30, SEAT_Z - 0.16)), (0.22, 0.34, 0.06)),
             m["mudflap_red"], levels=0, bevel=0.022)
        part(s_asm, f"headrest_{tag}",
             slab(V((sx, SEAT_Y + 0.62, SEAT_Z - 0.18)), (0.14, 0.10, 0.055)),
             m["seat"], levels=0, bevel=0.02)


def steering(coll, m):
    """Deep-dish 3-spoke suede rally steering wheel with yellow top marker."""
    col = assembly("column", coll, O, mesh="column")
    part(col, "shaft",
         tube([STEERING_HUB + COLUMN * 0.04, STEERING_HUB + COLUMN * 0.44],
              0.028, sides=10),
         m["charcoal"], levels=0)

    w = assembly("steering_wheel", coll, STEERING_HUB,
                 mesh="steering_wheel", point="steering_hub")
    up_w = COLUMN.cross(RIGHT).normalized()
    ring_pts = []
    for i in range(20):
        a = 2.0 * math.pi * i / 20.0
        ring_pts.append(RIGHT * (STEERING_RADIUS * math.cos(a)) +
                        up_w * (STEERING_RADIUS * math.sin(a)))
    ring_pts.append(ring_pts[0])
    part(w, "rim", tube(ring_pts, 0.017, sides=8), m["rubber"], levels=0)
    # Yellow 12-o'clock rally centering band at top of wheel!
    part(w, "top_marker",
         slab(up_w * STEERING_RADIUS, (0.022, 0.022, 0.022)),
         m["rally_gold"], levels=0)
    spokes = [
        tube([O, RIGHT * (STEERING_RADIUS - 0.01)], 0.014, sides=6),
        tube([O, -RIGHT * (STEERING_RADIUS - 0.01)], 0.014, sides=6),
        tube([O, -up_w * (STEERING_RADIUS - 0.01)], 0.015, sides=6),
    ]
    part(w, "spokes", merge(*spokes), m["steel"], levels=0)
    part(w, "boss",
         loft([(COLUMN * 0.05, 0.042, 0.042),
               (COLUMN * -0.02, 0.048, 0.048)], RIGHT, sides=12),
         m["charcoal"], levels=0)

    assembly("steering_column", coll, STEERING_HUB + COLUMN,
             point="steering_column")
    assembly("grip_left", coll, STEERING_HUB + RIGHT * STEERING_RADIUS,
             point="grip_left")
    assembly("grip_right", coll, STEERING_HUB - RIGHT * STEERING_RADIUS,
             point="grip_right")


def glass(coll, m):
    """Raked rally windshield, side windows, and fastback rear glass."""
    g = assembly("glass", coll, O, mesh="glass")
    # Front windshield.
    w_bot = W_BODY - 0.08
    w_top = W_ROOF - 0.03
    ws_verts = [
        (w_bot, Y_BELT + 0.01, Z_WIND_BOT),
        (-w_bot, Y_BELT + 0.01, Z_WIND_BOT),
        (-w_top, Y_ROOF - 0.02, Z_WIND_TOP),
        (w_top, Y_ROOF - 0.02, Z_WIND_TOP),
    ]
    part(g, "windshield", quad_pane(ws_verts), m["glass"],
         levels=0, smooth=False)

    # Rear fastback glass.
    rg_verts = [
        (-w_bot + 0.04, Y_BELT + 0.03, Z_REAR_BOT),
        (w_bot - 0.04, Y_BELT + 0.03, Z_REAR_BOT),
        (w_top, Y_ROOF - 0.02, Z_ROOF_REAR),
        (-w_top, Y_ROOF - 0.02, Z_ROOF_REAR),
    ]
    part(g, "rear_glass", quad_pane(rg_verts), m["glass"],
         levels=0, smooth=False)

    # Side windows (left & right).
    for s in (-1, 1):
        v = [
            (w_bot * s, Y_BELT + 0.02, Z_WIND_BOT - 0.06),
            (w_bot * s, Y_BELT + 0.02, Z_REAR_BOT + 0.44),
            (w_top * s, Y_ROOF - 0.02, Z_ROOF_REAR + 0.14),
            (w_top * s, Y_ROOF - 0.02, Z_WIND_TOP),
        ]
        part(g, f"side_glass_{s}", quad_pane(v), m["glass"],
             levels=0, smooth=False)


if __name__ == "__main__":
    build()
