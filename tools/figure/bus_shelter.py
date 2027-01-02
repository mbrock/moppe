"""Build models/bus_shelter.blend from a factory-empty Blender scene.

Metres in the stop's frame: +z faces the road. The game supplies the
lettering on the fascia and timetable and the light under the eaves.
"""

import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(__file__))
from shapes import V, RIGHT, UP, FORWARD, assembly, material, part, slab, tube

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "../.."))
bpy.ops.wm.read_factory_settings(use_empty=True)
collection = bpy.context.scene.collection


def wood(name, colour, roughness=.83):
    mat = material(name, colour, roughness=roughness)
    mat["moppe_surface"] = "wood"
    return mat


red = wood("Falu", (.59, .205, .135))
sun = wood("Faded boards", (.64, .25, .17))
dark = wood("Sill", (.45, .145, .10))
white = wood("Linseed white", (.90, .875, .79), .61)
pine = wood("Planed pine", (.79, .57, .34), .49)
heart = wood("Heartwood", (.69, .44, .245), .58)
iron = material("Forged iron", (.23, .235, .22), metallic=.68, roughness=.57)
tin = material("Folded zinc", (.30, .34, .35), metallic=.72, roughness=.48)
for metal in (iron, tin):
    metal["moppe_surface"] = "metal"
stone = material("Aggregate", (.49, .465, .43), roughness=.95)
paper = material("Paper", (.965, .95, .89))
yellow = material("Line yellow", (.99, .78, .14))
opal = material("Milk glass", (.98, .89, .67), roughness=.25)


def shelter(detail):
    name = "shelter" if detail else "shelter_far"
    frame = assembly(name, collection, V((0 if detail else 6, 0, 0)), mesh=name)

    def board(label, mat, centre, size, edge=.006, axes=(RIGHT, UP, FORWARD)):
        bevel = edge if detail else 0
        part(frame, label, slab(V(centre), V(size) * .5, axes), mat,
             levels=0, bevel=bevel, smooth=bool(bevel))

    def rod(label, mat, a, b, radius, sides=8):
        part(frame, label, tube([V(a), V(b)], radius, sides=sides), mat,
             levels=0, smooth=False)

    board("Pad", stone, (0, -.20, 0), (3.6, .50, 2), .025)
    board("Rear sill", dark, (0, .145, -.75), (3.12, .14, .12))
    board("Rear plate", red, (0, 2.005, -.75), (3.12, .16, .12))
    # The two side lights start below seated eye height. The deep lintel
    # carries the name on its road face, 5 mm behind the lettering.
    board("Name board", white, (0, 2.20, .68), (3.33, .205, .14))
    for s in (-1, 1):
        x = s * 1.585
        for z, top in ((-.75, 2.07), (.68, 2.10)):
            board("Stile", white, (x, (top + .05)/2, z), (.14, top-.05, .14))
            if detail:
                board("Shoe", tin, (x, .123, z), (.153, .146, .153))
        board("Window ledge", white, (x, .98, -.035), (.20, .075, 1.30))
        board("Bottom rail", dark, (x, .145, -.035), (.12, .14, 1.29))
        if detail:
            for i in range(9):
                board("Apron", sun if i in (2, 7) else red,
                      (x, .576, -.68 + (i+.5)*1.29/9), (.086, .74, .143))
            for z, sign in ((-.54, 1), (.47, -1)):
                axis = (UP + FORWARD * sign).normalized()
                board("Knee", white, (x, 1.98 + .12*z, z), (.092, .49, .086),
                      axes=(RIGHT, axis, RIGHT.cross(axis)))
        else:
            board("Apron", red, (x, .576, -.035), (.086, .74, 1.29))

    if detail:
        for i in range(20):
            x = (i - 9.5) * .152
            board("Weatherboard", sun if i in (1, 4, 9, 11, 16) else red,
                  (x, 1.07, -.75), (.152, 1.72, .074))
            if i:
                board("Cover strip", red, (x-.076, 1.07, -.798),
                      (.042, 1.72, .024), .003)
    else:
        board("Boarding", red, (0, 1.07, -.75), (3.04, 1.72, .074))

    # Rafter tails, tongue-and-groove soffit and standing seams all
    # follow the same fall, shedding rain away from the boarding edge.
    fall = (FORWARD + UP * .14).normalized()
    axes = (RIGHT, fall.cross(RIGHT), fall)
    for x in ([-1.585, -.8, 0, .8, 1.585] if detail else [-1.585, 1.585]):
        board("Rafter", red, (x, 2.23, 0), (.115, .094, 2.04), axes=axes)
    board("Deck", heart, (0, 2.30, 0), (3.56, .052, 2.08), axes=axes)
    board("Roof", tin, (0, 2.344, 0), (3.62, .044, 2.13), axes=axes)
    for s in (-1, 1):
        board("Bargeboard", white, (1.746*s, 2.235, 0),
              (.075, .184, 2.09), axes=axes)
        board("Drip", iron, (0, 2.291 + .146*s, 1.035*s), (3.60, .09, .038))
    if detail:
        for i in range(-4, 5):
            board("Fold", tin, (.42*i, 2.38, 0), (.019, .036, 2.13),
                  .003, axes)
        for i in range(-4, 5):
            board("Soffit", pine, (0, 2.265+.0315*i, .225*i),
                  (3.41, .026, .226), .003, axes)

    for x in (-1.1, 1.1):
        board("Standard", iron, (x, .24, -.47), (.07, .37, .10))
        board("Foot", iron, (x, .076, -.45), (.12, .05, .40))
        board("Bearer", iron, (x, .40, -.45), (.075, .056, .39))
        if detail:
            rod("Back iron", iron, (x, .37, -.61), (x, .85, -.67), .024)
    if detail:
        for i in range(4):
            board("Seat slat", heart if i == 2 else pine,
                  (0, .454, -.60 + .10*i), (2.8, .055, .092), .009)
            for x in (-1.1, 1.1):
                rod("Coach bolt", iron, (x, .48, -.60+.10*i),
                    (x, .485, -.60+.10*i), .009)
        for i in range(2):
            board("Backrest", pine, (0, .70+.122*i, -.615-.014*i),
                  (2.8, .108, .05), .009, axes)
    else:
        board("Seat", pine, (0, .454, -.45), (2.8, .055, .40))
        board("Backrest", pine, (0, .76, -.62), (2.8, .23, .05))

    board("Case", iron, (-.82, 1.32, -.692), (.58, .72, .048), .012)
    board("Schedule", paper, (-.82, 1.32, -.664), (.51, .62, .012), 0)
    if not detail:
        return
    board("Heading", yellow, (-.82, 1.56, -.658), (.51, .10, .004), 0)
    for x in (-1.092, -.548):
        board("Bead", tin, (x, 1.32, -.662), (.029, .694, .035), .004)
        for y in (1.025, 1.615):
            rod("Screw", iron, (x, y, -.648), (x, y, -.64), .008)
    board("Hood", tin, (-.82, 1.68, -.66), (.62, .025, .115))
    for y in (1.35, 1.105):
        board("Rule", iron, (-.82, y, -.658), (.44, .004, .004), 0)

    for y, height, radius, mat in ((2.21, .10, .026, iron),
                                   (2.16, .066, .123, iron),
                                   (2.06, .14, .085, opal),
                                   (1.98, .026, .096, iron)):
        rod("Lantern", mat, (0, y-height/2, .34), (0, y+height/2, .34),
            radius, 12)
    board("Bin post", iron, (1.88, .34, .12), (.07, .79, .07))
    board("Liner", iron, (1.88, .48, .30), (.28, .42, .26))
    for i in range(5):
        board("Bin slat", heart, (1.76 + .06*i, .48, .44), (.052, .38, .028))
    board("Bin hood", tin, (1.88, .755, .28), (.35, .038, .34), axes=axes)


shelter(True)
shelter(False)
bpy.ops.wm.save_as_mainfile(filepath=os.path.join(ROOT, "models", "bus_shelter.blend"),
                            compress=True)
