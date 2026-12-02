"""Builds models/harvester.blend: a Scandinavian 4x4 forestry harvester.

    Blender -b --factory-startup --python tools/figure/harvester.py

A heavy-duty Nordic cut-to-length forest machine (Ponsse / Rottne class):
massive 0.62 m deep-lug forestry tyres on reinforced yellow steel rims,
high-clearance articulated-look charcoal steel chassis with front log-push
dozer blade, sloped yellow diesel engine bay with tall chrome-tipped exhaust
stack, panoramic glass forestry cab with black ROPS/FOPS branch-guard bars
and roof LED work floodlights, plus a 3-part articulated hydraulic forestry
crane (`crane_boom`, `crane_stick`, `harvester_head`) with delimbing grapple
claws, spiked feed rollers, and chainsaw bar.

Model space is the game's frame -- x to the operator's left, y up, z forward
-- with origin midway between the axles at axle height (road at y = -0.62 m).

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
OUT = os.path.join(ROOT, "models", "harvester.blend")

# Key dimensions (metres); y = 0 is axle height (road at y = -WHEEL_RADIUS).
WHEEL_RADIUS = 0.62
TRACK = 1.06
AXLE = 1.72

W_FRAME = 0.72       # half width of heavy steel lower frame
W_HOOD = 0.86        # half width of rear engine hood
W_CAB = 0.78         # half width of panoramic forestry cab at beltline
W_ROOF = 0.68        # half width of cab roof (tumblehome)

Y_BELLY = 0.16       # high forestry ground clearance (0.78 m above road)
Y_DECK = 0.64        # main upper deck / cab floor base
Y_BELT = 1.18        # cab lower window sill
Y_HOOD_TOP = 1.48    # engine hood crown
Y_EAVE = 2.18        # cab roof eave
Y_ROOF = 2.28        # cab roof crown

Z_BLADE = 2.52       # front log-push dozer blade
Z_DECK_FRONT = 2.12  # front nose deck / crane mount
Z_CAB_FRONT = 1.18   # cab front window foot
Z_CAB_HEADER = 0.94  # cab front roof header
Z_CAB_BACK = -0.34   # cab rear wall
Z_HOOD_FRONT = -0.42 # engine bay front
Z_TAIL = -2.44       # rear counterweight face

# Single-operator centered panoramic forestry cab.
SEAT_X = 0.0
SEAT_Y = 1.06
SEAT_Z = 0.34
STEERING_HUB = V((SEAT_X, 1.44, 0.80))
COLUMN = (V((SEAT_X, 1.12, 1.04)) - STEERING_HUB).normalized()
STEERING_RADIUS = 0.17

# Articulated front forestry crane joints (world-model space).
CRANE_BASE = V((0.0, 0.92, 1.62))
CRANE_ELBOW_REL = V((0.0, 1.72, 1.42))
CRANE_ELBOW = CRANE_BASE + CRANE_ELBOW_REL
CRANE_TIP_REL = V((0.0, -0.82, 1.72))
CRANE_TIP = CRANE_ELBOW + CRANE_TIP_REL

PALETTE = {
    "yellow": (0.90, 0.68, 0.08),
    "yellow_dark": (0.72, 0.52, 0.05),
    "orange": (0.92, 0.34, 0.06),
    "charcoal": (0.13, 0.14, 0.16),
    "chassis": (0.09, 0.095, 0.11),
    "dark_steel": (0.18, 0.19, 0.21),
    "steel": (0.58, 0.60, 0.64),
    "chrome": (0.86, 0.88, 0.91),
    "tire": (0.06, 0.062, 0.068),
    "rubber": (0.05, 0.052, 0.058),
    "seat": (0.16, 0.16, 0.17),
    "dash": (0.11, 0.12, 0.13),
    "glass": (0.14, 0.20, 0.22),
    "headlight": (1.0, 0.97, 0.88),
    "work_light": (0.96, 0.98, 1.0),
    "amber": (1.0, 0.60, 0.06),
    "tail_light": (0.96, 0.11, 0.08),
    "saw_steel": (0.76, 0.78, 0.80),
}

LAMPS = ("headlight", "work_light", "amber", "tail_light")

FINISH = {
    "yellow": dict(metallic=0.16, roughness=0.28, coat=0.72, coat_roughness=0.05),
    "yellow_dark": dict(metallic=0.16, roughness=0.34, coat=0.55),
    "orange": dict(metallic=0.10, roughness=0.34, coat=0.55),
    "charcoal": dict(metallic=0.35, roughness=0.56),
    "chassis": dict(metallic=0.30, roughness=0.70),
    "dark_steel": dict(metallic=0.50, roughness=0.46),
    "steel": dict(metallic=0.80, roughness=0.28),
    "chrome": dict(metallic=1.0, roughness=0.08),
    "tire": dict(roughness=0.92),
    "rubber": dict(roughness=0.88),
    "seat": dict(roughness=0.70, sheen=0.30),
    "dash": dict(roughness=0.55),
    "glass": dict(roughness=0.02, transmission=1.0, ior=1.52,
                  tint=(0.82, 0.90, 0.92)),
    "saw_steel": dict(metallic=0.92, roughness=0.22),
}

O = V((0, 0, 0))


def make_materials():
    return {name: material(name, col, emit=name in LAMPS, **FINISH.get(name, {}))
            for name, col in PALETTE.items()}


def prism_x(yz_pts, x0, x1):
    """Extrudes a 2D (y, z) polygon cleanly between x0 and x1."""
    cage = Cage()
    n = len(yz_pts)
    for y, z in yz_pts:
        cage.verts.append(V((x0, y, z)))
    for y, z in yz_pts:
        cage.verts.append(V((x1, y, z)))
    cage.faces.append(list(range(n)))
    cage.faces.append(list(reversed(range(n, 2 * n))))
    for i in range(n):
        j = (i + 1) % n
        cage.faces.append([i, j, n + j, n + i])
    cy = sum(p[0] for p in yz_pts) / n
    cz = sum(p[1] for p in yz_pts) / n
    cage.orient(lambda _: V((0.5 * (x0 + x1), cy, cz)))
    return cage


def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    m = make_materials()
    coll = bpy.data.collections.new("harvester")
    bpy.context.scene.collection.children.link(coll)

    body(coll, m)
    crane_boom(coll, m)
    crane_stick(coll, m)
    harvester_head(coll, m)
    wheel(coll, m)
    seats(coll, m)
    steering(coll, m)
    glass(coll, m)

    # Four wheel-centre points (fl, fr, rl, rr).
    for tag, z in (("f", AXLE), ("r", -AXLE)):
        for side, x in (("l", TRACK), ("r", -TRACK)):
            assembly(f"wheel_{tag}{side}", coll, V((x, 0.0, z)),
                     point=f"wheel_{tag}{side}")

    # Operator cabin & controls points.
    assembly("seat_driver", coll, V((SEAT_X, SEAT_Y, SEAT_Z)),
             point="seat_driver")
    assembly("seat_passenger", coll, V((SEAT_X, SEAT_Y, SEAT_Z)),
             point="seat_passenger")
    assembly("pedal_left", coll, V((SEAT_X + 0.14, Y_DECK + 0.18, 0.94)),
             point="pedal_left")
    assembly("pedal_right", coll, V((SEAT_X - 0.14, Y_DECK + 0.18, 0.94)),
             point="pedal_right")
    assembly("footrest_left", coll, V((SEAT_X + 0.16, Y_DECK + 0.16, 0.92)),
             point="footrest_left")
    assembly("footrest_right", coll, V((SEAT_X - 0.16, Y_DECK + 0.16, 0.92)),
             point="footrest_right")

    # Crane kinematics reference points & roof beacon / work-light glows.
    assembly("crane_elbow", coll, CRANE_ELBOW, point="crane_elbow")
    assembly("crane_tip", coll, CRANE_TIP, point="crane_tip")
    assembly("beacon", coll, V((0.0, Y_ROOF + 0.22, 0.25)), point="beacon")
    for side, s in (("l", 1), ("r", -1)):
        assembly(f"work_light_{side}", coll,
                 V((0.46 * s, Y_ROOF - 0.02, Z_CAB_HEADER + 0.10)),
                 point=f"work_light_{side}")

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=OUT)
    print(f"wrote {OUT}")


def body(coll, m):
    """Heavy forestry chassis, rear diesel hood, panoramic cab, ROPS cage,
    exhaust stack, roof work lights, beacon, and front log-push blade."""
    b = assembly("body", coll, O, mesh="body")

    # 1. Heavy steel articulated lower frame, belly pan, axles & diffs.
    part(b, "belly_pan",
         slab(V((0.0, 0.5 * (Y_BELLY + Y_DECK), -0.10)),
              (W_FRAME * 0.72, 0.5 * (Y_DECK - Y_BELLY), 2.24)),
         m["chassis"], levels=0, bevel=0.04)

    for z_ax, tag in ((AXLE, "f"), (-AXLE, "r")):
        part(b, f"axle_{tag}",
             loft([(V((-TRACK + 0.14, 0.0, z_ax)), 0.13, 0.13),
                   (V((TRACK - 0.14, 0.0, z_ax)), 0.13, 0.13)],
                  UP, sides=12),
             m["chassis"], levels=0)
        part(b, f"diff_{tag}",
             slab(V((0.0, 0.02, z_ax)), (0.28, 0.24, 0.26)),
             m["dark_steel"], levels=0, bevel=0.05)

    # Center articulation joint & twin steering hydraulic rams.
    part(b, "articulation_joint",
         loft([(V((0.0, Y_BELLY + 0.04, -0.32)), 0.26, 0.26),
               (V((0.0, Y_DECK + 0.04, -0.32)), 0.26, 0.26)],
              RIGHT, sides=14),
         m["dark_steel"], levels=0)
    for s in (-1, 1):
        part(b, f"steer_ram_{s}",
             tube([V((0.44 * s, Y_BELLY + 0.18, 0.20)),
                   V((0.46 * s, Y_BELLY + 0.18, -0.82))], 0.048, sides=8),
             m["chrome"], levels=0)

    # 2. Heavy front log-push dozer blade & push arms.
    part(b, "push_blade",
         prism_x([
             (0.06, Z_BLADE),
             (0.04, Z_BLADE - 0.14),
             (0.58, Z_BLADE - 0.24),
             (0.76, Z_BLADE - 0.10),
             (0.72, Z_BLADE + 0.04),
             (0.28, Z_BLADE + 0.08),
         ], -1.16, 1.16),
         m["yellow_dark"], levels=0, smooth=False)
    # Dark steel wear cutting edge at bottom of blade.
    part(b, "blade_edge",
         slab(V((0.0, 0.05, Z_BLADE + 0.02)), (1.17, 0.05, 0.06)),
         m["dark_steel"], levels=0)
    for s in (-1, 1):
        part(b, f"blade_arm_{s}",
             slab(V((0.56 * s, 0.34, 2.02)), (0.09, 0.11, 0.44)),
             m["charcoal"], levels=0, bevel=0.015)

    # 3. Forward crane deck & heavy slewing pedestal.
    part(b, "front_deck",
         slab(V((0.0, Y_DECK + 0.14, 1.56)), (W_FRAME + 0.06, 0.16, 0.62)),
         m["charcoal"], levels=0, bevel=0.025)
    part(b, "crane_pedestal",
         loft([(V((0.0, Y_DECK + 0.26, CRANE_BASE.z)), 0.36, 0.36),
               (V((0.0, CRANE_BASE.y + 0.02, CRANE_BASE.z)), 0.28, 0.28)],
              RIGHT, sides=16),
         m["dark_steel"], levels=0)
    # Front twin road headlights recessed into the front deck nose.
    for s in (-1, 1):
        part(b, f"headlight_box_{s}",
             slab(V((0.54 * s, Y_DECK + 0.16, Z_DECK_FRONT + 0.04)),
                  (0.11, 0.08, 0.06)),
             m["charcoal"], levels=0)
        part(b, f"headlight_{s}",
             slab(V((0.54 * s, Y_DECK + 0.16, Z_DECK_FRONT + 0.08)),
                  (0.085, 0.055, 0.018)),
             m["headlight"], levels=0)

    # 4. Rear powerhouse diesel engine hood (sloped Nordic forestry yellow!).
    part(b, "engine_hood",
         prism_x([
             (Y_DECK, Z_HOOD_FRONT),
             (Y_HOOD_TOP + 0.04, Z_HOOD_FRONT),
             (Y_HOOD_TOP, -1.78),
             (Y_DECK + 0.52, Z_TAIL + 0.06),
             (Y_DECK + 0.06, Z_TAIL),
             (Y_DECK, Z_TAIL + 0.12),
         ], -W_HOOD, W_HOOD),
         m["yellow"], levels=0, smooth=False)

    # Dark top radiator intake grille & side engine cooling louvers.
    part(b, "top_grille",
         slab(V((0.0, Y_HOOD_TOP + 0.035, -1.14)), (0.58, 0.025, 0.56)),
         m["charcoal"], levels=0, bevel=0.01)
    for s in (-1, 1):
        # Side dark charcoal vent recess + safety-orange forestry stripe!
        part(b, f"side_vent_{s}",
             slab(V(((W_HOOD + 0.008) * s, 1.14, -1.30)), (0.018, 0.22, 0.62)),
             m["charcoal"], levels=0, bevel=0.008)
        part(b, f"stripe_{s}",
             slab(V(((W_HOOD + 0.012) * s, 0.80, -1.38)), (0.014, 0.065, 0.88)),
             m["orange"], levels=0)
        # Rear heavy mudguard fenders over rear tyres.
        part(b, f"rear_fender_{s}",
             slab(V((1.02 * s, 0.72, -AXLE)), (0.28, 0.04, 0.66)),
             m["charcoal"], levels=0, bevel=0.015)

    # Rear counterweight bumper, grille & LED taillights.
    part(b, "rear_bumper",
         slab(V((0.0, Y_DECK + 0.12, Z_TAIL - 0.04)), (W_HOOD + 0.04, 0.18, 0.12)),
         m["charcoal"], levels=0, bevel=0.025)
    for s in (-1, 1):
        part(b, f"taillight_{s}",
             slab(V((0.62 * s, Y_DECK + 0.24, Z_TAIL - 0.06)),
                  (0.11, 0.055, 0.03)),
             m["tail_light"], levels=0)
        part(b, f"rear_amber_{s}",
             slab(V((0.76 * s, Y_DECK + 0.24, Z_TAIL - 0.06)),
                  (0.05, 0.055, 0.03)),
             m["amber"], levels=0)

    # Tall vertical diesel exhaust stack & air pre-cleaner snorkel behind cab.
    part(b, "exhaust_muffler",
         loft([(V((-0.66, Y_HOOD_TOP - 0.10, -0.62)), 0.10, 0.10),
               (V((-0.66, Y_EAVE + 0.16, -0.62)), 0.10, 0.10)],
              RIGHT, sides=12),
         m["charcoal"], levels=0)
    part(b, "exhaust_pipe",
         tube([V((-0.66, Y_EAVE + 0.12, -0.62)),
               V((-0.66, Y_ROOF + 0.42, -0.62)),
               V((-0.70, Y_ROOF + 0.56, -0.74))], 0.046, sides=10),
         m["chrome"], levels=0)
    part(b, "snorkel_pipe",
         tube([V((0.66, Y_HOOD_TOP - 0.06, -0.62)),
               V((0.66, Y_ROOF + 0.18, -0.62))], 0.055, sides=10),
         m["charcoal"], levels=0)
    part(b, "snorkel_cap",
         loft([(V((0.66, Y_ROOF + 0.16, -0.62)), 0.11, 0.11),
               (V((0.66, Y_ROOF + 0.28, -0.62)), 0.11, 0.11)],
              RIGHT, sides=12),
         m["dark_steel"], levels=0)

    # 5. Panoramic forestry cab: lower yellow tub, pillars, yellow roof &
    #    protective black steel ROPS/FOPS forestry guard cage.
    part(b, "cab_base",
         slab(V((0.0, 0.5 * (Y_DECK + Y_BELT), 0.5 * (Z_CAB_FRONT + Z_CAB_BACK))),
              (W_CAB, 0.5 * (Y_BELT - Y_DECK), 0.5 * (Z_CAB_FRONT - Z_CAB_BACK))),
         m["yellow"], levels=0, bevel=0.03)
    # Cab interior floor & dark side skirt sills + boarding steps.
    part(b, "cab_floor",
         slab(V((0.0, Y_DECK + 0.08, 0.42)), (W_CAB - 0.08, 0.04, 0.68)),
         m["dash"], levels=0)
    for s in (-1, 1):
        # Boarding ladder & grated access steps between wheels.
        part(b, f"step_top_{s}",
             slab(V(((W_CAB + 0.12) * s, Y_DECK + 0.02, 0.30)),
                  (0.14, 0.025, 0.44)),
             m["dark_steel"], levels=0)
        part(b, f"step_low_{s}",
             slab(V(((W_CAB + 0.14) * s, 0.26, 0.30)), (0.12, 0.022, 0.30)),
             m["steel"], levels=0)
        for rz in (0.14, 0.46):
            part(b, f"step_rail_{s}_{rz:.2f}",
                 tube([V(((W_CAB + 0.16) * s, 0.24, rz)),
                       V(((W_CAB + 0.12) * s, Y_DECK + 0.02, rz))],
                      0.018, sides=6),
                 m["charcoal"], levels=0)

    # Cab roof canopy (angled yellow armoured roof).
    part(b, "cab_roof",
         prism_x([
             (Y_EAVE, Z_CAB_HEADER + 0.12),
             (Y_ROOF, Z_CAB_HEADER - 0.08),
             (Y_ROOF, Z_CAB_BACK + 0.08),
             (Y_EAVE, Z_CAB_BACK - 0.02),
         ], -W_ROOF, W_ROOF),
         m["yellow"], levels=0, smooth=False)

    # Four sturdy corner cab pillars (A-pillars & B-pillars) + rear header.
    for s in (-1, 1):
        part(b, f"pillar_a_{s}",
             tube([V(((W_CAB - 0.04) * s, Y_BELT - 0.04, Z_CAB_FRONT - 0.04)),
                   V(((W_ROOF - 0.03) * s, Y_EAVE + 0.02, Z_CAB_HEADER + 0.02))],
                  0.042, sides=8),
             m["charcoal"], levels=0)
        part(b, f"pillar_b_{s}",
             tube([V(((W_CAB - 0.04) * s, Y_BELT - 0.04, Z_CAB_BACK + 0.05)),
                   V(((W_ROOF - 0.03) * s, Y_EAVE + 0.02, Z_CAB_BACK + 0.05))],
                  0.044, sides=8),
             m["charcoal"], levels=0)
        # External ROPS/FOPS branch-guard cage rails wrapping the roof & sides.
        part(b, f"rops_bar_{s}",
             tube([V(((W_CAB + 0.02) * s, Y_BELT + 0.02, Z_CAB_FRONT - 0.02)),
                   V(((W_ROOF + 0.03) * s, Y_ROOF + 0.05, Z_CAB_HEADER + 0.06)),
                   V(((W_ROOF + 0.03) * s, Y_ROOF + 0.05, Z_CAB_BACK + 0.02)),
                   V(((W_CAB + 0.02) * s, Y_BELT + 0.02, Z_CAB_BACK + 0.02))],
                  0.026, sides=8),
             m["charcoal"], levels=0)
        # Side mirrors.
        part(b, f"mirror_{s}",
             slab(V(((W_CAB + 0.14) * s, 1.72, 1.04)), (0.04, 0.14, 0.06)),
             m["charcoal"], levels=0, bevel=0.01)

    # Roof cross-guards, 4 LED forestry work floodlights & amber rotating beacon.
    for rz in (Z_CAB_HEADER + 0.06, 0.36, Z_CAB_BACK + 0.04):
        part(b, f"rops_cross_{rz:.2f}",
             tube([V((-(W_ROOF + 0.03), Y_ROOF + 0.05, rz)),
                   V((W_ROOF + 0.03, Y_ROOF + 0.05, rz))], 0.024, sides=8),
             m["charcoal"], levels=0)

    for sx in (-0.48, -0.22, 0.22, 0.48):
        part(b, f"work_housing_{sx:.2f}",
             slab(V((sx, Y_ROOF - 0.01, Z_CAB_HEADER + 0.09)),
                  (0.08, 0.055, 0.045)),
             m["charcoal"], levels=0)
        part(b, f"work_lens_{sx:.2f}",
             slab(V((sx, Y_ROOF - 0.01, Z_CAB_HEADER + 0.13)),
                  (0.065, 0.040, 0.014)),
             m["work_light"], levels=0)

    # Amber rotating forestry safety beacon on top of cab roof.
    part(b, "beacon_base",
         loft([(V((0.0, Y_ROOF, 0.25)), 0.085, 0.085),
               (V((0.0, Y_ROOF + 0.08, 0.25)), 0.075, 0.075)],
              RIGHT, sides=12),
         m["charcoal"], levels=0)
    part(b, "beacon_dome",
         loft([(V((0.0, Y_ROOF + 0.08, 0.25)), 0.072, 0.072),
               (V((0.0, Y_ROOF + 0.23, 0.25)), 0.062, 0.062),
               (V((0.0, Y_ROOF + 0.26, 0.25)), 0.020, 0.020)],
              RIGHT, sides=12),
         m["amber"], levels=0)

    # Dashboard inside front of cab.
    part(b, "dashboard",
         slab(V((0.0, Y_BELT - 0.06, 0.98)), (0.62, 0.14, 0.18)),
         m["dash"], levels=0, bevel=0.02)


def crane_boom(coll, m):
    """Main hydraulic lifting boom in its own frame about CRANE_BASE."""
    cb = assembly("crane_boom", coll, CRANE_BASE,
                  mesh="crane_boom", point="crane_base")
    e = CRANE_ELBOW_REL
    # Slewing turret yoke at boom root.
    part(cb, "turret_yoke",
         slab(V((0.0, 0.14, 0.02)), (0.24, 0.22, 0.24)),
         m["dark_steel"], levels=0, bevel=0.025)
    # Tapered box-section main forestry yellow lifting boom with slight arch!
    mid = V((0.0, e.y * 0.64 + 0.18, e.z * 0.48))
    boom_axis_1 = (mid - V((0.0, 0.12, 0.04))).normalized()
    boom_up_1 = RIGHT.cross(boom_axis_1).normalized()
    part(cb, "boom_lower",
         slab(0.5 * (V((0.0, 0.12, 0.04)) + mid),
              (0.14, 0.15, 0.5 * (mid - V((0.0, 0.12, 0.04))).length + 0.06),
              axes=(RIGHT, boom_up_1, boom_axis_1)),
         m["yellow"], levels=0, bevel=0.02)
    boom_axis_2 = (e - mid).normalized()
    boom_up_2 = RIGHT.cross(boom_axis_2).normalized()
    part(cb, "boom_upper",
         slab(0.5 * (mid + e),
              (0.12, 0.12, 0.5 * (e - mid).length + 0.06),
              axes=(RIGHT, boom_up_2, boom_axis_2)),
         m["yellow"], levels=0, bevel=0.02)
    # Main hydraulic lift cylinder + chrome piston rod.
    c0 = V((0.0, 0.02, 0.24))
    c1 = mid + V((0.0, -0.14, 0.16))
    cm = c0.lerp(c1, 0.55)
    part(cb, "lift_barrel", tube([c0, cm], 0.072, sides=10),
         m["charcoal"], levels=0)
    part(cb, "lift_rod", tube([cm, c1], 0.044, sides=10),
         m["chrome"], levels=0)
    # Heavy pivot pin at elbow.
    part(cb, "elbow_pin",
         loft([(e + V((-0.18, 0.0, 0.0)), 0.065, 0.065),
               (e + V((0.18, 0.0, 0.0)), 0.065, 0.065)],
              UP, sides=10),
         m["steel"], levels=0)


def crane_stick(coll, m):
    """Outer articulated jib stick in its own frame about CRANE_ELBOW."""
    cs = assembly("crane_stick", coll, CRANE_ELBOW, mesh="crane_stick")
    tip = CRANE_TIP_REL
    axis = tip.normalized()
    up_s = RIGHT.cross(axis).normalized()
    part(cs, "stick_arm",
         slab(0.5 * tip,
              (0.095, 0.105, 0.5 * tip.length + 0.06),
              axes=(RIGHT, up_s, axis)),
         m["yellow_dark"], levels=0, bevel=0.018)
    # Stick cylinder riding along the spine of the stick.
    p0 = V((0.0, 0.18, -0.06))
    p1 = tip * 0.52 + V((0.0, 0.16, 0.0))
    pm = p0.lerp(p1, 0.58)
    part(cs, "stick_barrel", tube([p0, pm], 0.056, sides=10),
         m["charcoal"], levels=0)
    part(cs, "stick_rod", tube([pm, p1], 0.036, sides=10),
         m["chrome"], levels=0)
    # Black flexible hydraulic hose arch & rotator clevis at tip.
    part(cs, "hose_loop",
         tube([V((0.11, 0.08, 0.0)),
               tip * 0.45 + V((0.14, 0.14, 0.0)),
               tip + V((0.08, 0.06, 0.0))], 0.022, sides=6),
         m["rubber"], levels=0)
    part(cs, "tip_clevis",
         slab(tip + V((0.0, -0.04, 0.0)), (0.10, 0.10, 0.10)),
         m["dark_steel"], levels=0, bevel=0.015)


def harvester_head(coll, m):
    """Cut-to-length forestry harvester grapple head hanging below CRANE_TIP."""
    hh = assembly("harvester_head", coll, CRANE_TIP, mesh="harvester_head")

    # Hydraulic rotator canister at top.
    part(hh, "rotator",
         loft([(V((0.0, -0.06, 0.0)), 0.11, 0.11),
               (V((0.0, -0.26, 0.0)), 0.12, 0.12)],
              RIGHT, sides=12),
         m["charcoal"], levels=0)
    # Main harvester head chassis body (yellow & safety orange!).
    part(hh, "head_body",
         slab(V((0.0, -0.62, -0.08)), (0.28, 0.36, 0.22)),
         m["yellow"], levels=0, bevel=0.03)
    part(hh, "head_guard",
         slab(V((0.0, -0.44, -0.20)), (0.30, 0.16, 0.08)),
         m["orange"], levels=0, bevel=0.02)

    # Twin curved delimbing grapple knives / claws wrapping forward.
    for s in (-1, 1):
        for y_claw in (-0.42, -0.78):
            part(hh, f"claw_{s}_{y_claw:.2f}",
                 tube([V((0.24 * s, y_claw, -0.04)),
                       V((0.40 * s, y_claw, 0.16)),
                       V((0.24 * s, y_claw, 0.38)),
                       V((0.10 * s, y_claw, 0.42))], 0.042, sides=8),
                 m["orange"], levels=0)
        # Spiked steel vertical feed rollers flanking the grapple opening.
        part(hh, f"roller_{s}",
             loft([(V((0.26 * s, -0.78, 0.16)), 0.11, 0.11),
                   (V((0.26 * s, -0.46, 0.16)), 0.11, 0.11)],
                  RIGHT, sides=10),
             m["dark_steel"], levels=0)

    # Chainsaw box & protruding steel chainsaw bar at the bottom of the head!
    part(hh, "saw_box",
         slab(V((0.0, -1.02, -0.04)), (0.26, 0.10, 0.20)),
         m["charcoal"], levels=0, bevel=0.02)
    part(hh, "chainsaw_bar",
         slab(V((0.18, -1.04, 0.24)), (0.09, 0.016, 0.38)),
         m["saw_steel"], levels=0, bevel=0.005)


def wheel(coll, m):
    """Massive 0.62 m radius chunky deep-lug forestry tyre on a yellow heavy
    steel wheel rim (built for right-hand side; game mirrors for left)."""
    w = assembly("wheel", coll, O, mesh="wheel")
    r_out = WHEEL_RADIUS
    r_rim = 0.34
    half_w = 0.27

    # Solid chunky forestry tyre carcass (torus guarantees outward normals).
    r_tube = 0.5 * (r_out - r_rim + 0.04)
    r_mid = r_out - r_tube
    part(w, "tyre",
         torus(O, RIGHT, UP, r_mid, (r_tube, half_w), 28, 14),
         m["tire"], levels=0)

    # 18 bold deep-lug forestry mud tread bars around the circumference!
    lugs = []
    for i in range(18):
        ang = 2.0 * math.pi * i / 18.0
        ca, sa = math.cos(ang), math.sin(ang)
        rad = V((0.0, ca, sa))
        tan = V((0.0, -sa, ca))
        pos = rad * (r_out - 0.015)
        lugs.append(slab(pos, (half_w - 0.04, 0.032, 0.052),
                         axes=(RIGHT, rad, tan)))
    part(w, "tread_lugs", merge(*lugs), m["tire"], levels=0)

    # Heavy yellow forestry steel rim barrel, outer flange & reinforced hub!
    rim_pts = [
        (V((-half_w + 0.05, 0, 0)), r_rim + 0.02, r_rim + 0.02),
        (V((half_w - 0.05, 0, 0)), r_rim + 0.02, r_rim + 0.02),
    ]
    part(w, "rim_barrel", loft(rim_pts, UP, sides=20),
         m["yellow"], levels=0)
    part(w, "rim_lip",
         torus(V((-half_w + 0.06, 0, 0)), RIGHT, UP, r_rim + 0.01,
               (0.028, 0.028), 20, 8),
         m["yellow_dark"], levels=0)
    part(w, "rim_disc",
         loft([(V((-0.14, 0, 0)), r_rim - 0.01, r_rim - 0.01),
               (V((0.08, 0, 0)), r_rim - 0.01, r_rim - 0.01)],
              UP, sides=18),
         m["yellow_dark"], levels=0)
    # Heavy planetary final-drive centre hub & 10 steel lug bolts.
    part(w, "hub_cap",
         loft([(V((-0.24, 0, 0)), 0.14, 0.14),
               (V((0.12, 0, 0)), 0.16, 0.16)],
              UP, sides=14),
         m["dark_steel"], levels=0)
    bolts = []
    for i in range(10):
        ang = 2.0 * math.pi * i / 10.0
        bolts.append(slab(V((-0.17, 0.21 * math.cos(ang), 0.21 * math.sin(ang))),
                          (0.03, 0.022, 0.022)))
    part(w, "lug_bolts", merge(*bolts), m["steel"], levels=0)


def seats(coll, m):
    """High-back forestry operator suspension seat + twin joystick armrests."""
    s_asm = assembly("seats", coll, O, mesh="seats")
    # Suspension pedestal base.
    part(s_asm, "seat_base",
         slab(V((SEAT_X, 0.5 * (Y_DECK + SEAT_Y), SEAT_Z)), (0.20, 0.20, 0.20)),
         m["charcoal"], levels=0)
    # Cushion & high contoured backrest.
    part(s_asm, "seat_cushion",
         slab(V((SEAT_X, SEAT_Y - 0.04, SEAT_Z + 0.04)), (0.26, 0.07, 0.24)),
         m["seat"], levels=0, bevel=0.025)
    part(s_asm, "seat_back",
         slab(V((SEAT_X, SEAT_Y + 0.32, SEAT_Z - 0.18)), (0.25, 0.34, 0.07)),
         m["seat"], levels=0, bevel=0.025)
    # Twin forestry crane control armrest joysticks!
    for s in (-1, 1):
        part(s_asm, f"armrest_{s}",
             slab(V((SEAT_X + 0.30 * s, SEAT_Y + 0.22, SEAT_Z + 0.08)),
                  (0.06, 0.045, 0.22)),
             m["charcoal"], levels=0, bevel=0.01)
        part(s_asm, f"joystick_{s}",
             tube([V((SEAT_X + 0.30 * s, SEAT_Y + 0.25, SEAT_Z + 0.24)),
                   V((SEAT_X + 0.30 * s, SEAT_Y + 0.39, SEAT_Z + 0.28))],
                  0.018, sides=8),
             m["dark_steel"], levels=0)


def steering(coll, m):
    """Compact steering column and wheel inside the forestry cockpit."""
    col = assembly("column", coll, O, mesh="column")
    part(col, "shaft",
         tube([STEERING_HUB + COLUMN * 0.06, STEERING_HUB + COLUMN * 0.42],
              0.036, sides=10),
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
    part(w, "rim", tube(ring_pts, 0.018, sides=8), m["rubber"], levels=0)
    spokes = [
        tube([O, RIGHT * (STEERING_RADIUS - 0.01)], 0.014, sides=6),
        tube([O, -RIGHT * (STEERING_RADIUS - 0.01)], 0.014, sides=6),
        tube([O, -up_w * (STEERING_RADIUS - 0.01)], 0.016, sides=6),
    ]
    part(w, "spokes", merge(*spokes), m["steel"], levels=0)
    part(w, "boss",
         loft([(COLUMN * 0.04, 0.052, 0.052),
               (COLUMN * -0.02, 0.058, 0.058)], RIGHT, sides=12),
         m["dash"], levels=0)

    assembly("steering_column", coll, STEERING_HUB + COLUMN,
             point="steering_column")
    assembly("grip_left", coll, STEERING_HUB + RIGHT * STEERING_RADIUS,
             point="grip_left")
    assembly("grip_right", coll, STEERING_HUB - RIGHT * STEERING_RADIUS,
             point="grip_right")


def glass(coll, m):
    """Panoramic 360-degree curved forestry cab safety glass."""
    g = assembly("glass", coll, O, mesh="glass")
    ws_dir = V((0.0, Y_EAVE - Y_BELT, Z_CAB_HEADER - Z_CAB_FRONT)).normalized()
    ws_fwd = RIGHT.cross(ws_dir).normalized()
    ws_len = (V((0.0, Y_EAVE, Z_CAB_HEADER)) -
              V((0.0, Y_BELT, Z_CAB_FRONT))).length
    part(g, "windshield",
         slab(V((0.0, 0.5 * (Y_BELT + Y_EAVE),
                 0.5 * (Z_CAB_FRONT + Z_CAB_HEADER))),
              (W_ROOF - 0.03, 0.48 * ws_len, 0.008),
              axes=(RIGHT, ws_dir, ws_fwd)),
         m["glass"], levels=0)

    # Side panoramic cab windows.
    for s in (-1, 1):
        side_up = V(((W_ROOF - W_CAB + 0.02) * s, Y_EAVE - Y_BELT, 0.0)).normalized()
        side_out = (FORWARD.cross(side_up) * s).normalized()

        def side_pt(y, z, off=0.0):
            t = (y - Y_BELT) / (Y_EAVE - Y_BELT)
            x = ((W_CAB - 0.03) * (1.0 - t) + (W_ROOF - 0.01) * t) * s
            return V((x, y, z)) + side_out * off

        yz_corners = [
            (Y_BELT + 0.02, Z_CAB_BACK + 0.08),
            (Y_EAVE - 0.02, Z_CAB_BACK + 0.08),
            (Y_EAVE - 0.02, Z_CAB_HEADER),
            (Y_BELT + 0.02, Z_CAB_FRONT - 0.04),
        ]
        cage = Cage()
        n = len(yz_corners)
        for y, z in yz_corners:
            cage.verts.append(side_pt(y, z, -0.006))
        for y, z in yz_corners:
            cage.verts.append(side_pt(y, z, 0.006))
        cage.faces.append(list(range(n)))
        cage.faces.append(list(reversed(range(n, 2 * n))))
        for i in range(n):
            j = (i + 1) % n
            cage.faces.append([i, j, n + j, n + i])
        cy = sum(p[0] for p in yz_corners) / n
        cz = sum(p[1] for p in yz_corners) / n
        cage.orient(lambda _: side_pt(cy, cz, 0.0))
        part(g, f"side_glass_{s}", cage, m["glass"], levels=0, smooth=False)

    # Rear cab window looking over the yellow diesel engine bay.
    part(g, "rear_window",
         slab(V((0.0, 0.5 * (Y_BELT + Y_EAVE), Z_CAB_BACK + 0.05)),
              (W_ROOF - 0.06, 0.46 * (Y_EAVE - Y_BELT), 0.008)),
         m["glass"], levels=0)


if __name__ == "__main__":
    build()
