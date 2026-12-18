"""A broken maple for the orchard. The game fits it to the local slope."""

from math import ceil, cos, pi, sin
from random import Random

from mathutils import Vector


BARK = {
    "fissure": "3d342d", "furrow": "504338", "rind": "635649",
    "plate": "766a59", "lichen": "8c9170", "patch": "60633e",
    "cambium": "ae794f", "sapwood": "deb783", "heartwood": "b38459",
}

# Blender XY, height above soil, radius. The two forks support the crown
# where the trunk arches slightly. The break at the stump is still attached.
TRUNK = [
    (3.750, 6.677, .34, .35), (4.217, 6.482, .325, .34),
    (5.365, 6.771, .305, .275), (7.343, 8.059, .208, .224),
    (9.891, 10.223, .166, .178), (10.382, 12.436, .175, .136),
    (11.376, 14.008, .102, .107),
]
FORKS = [
    [TRUNK[3][:3]+(.154,), (8.53, 7.72, .173, .124),
     (9.94, 7.82, .13, .079), (11.325, 7.53, .042, .042)],
    [TRUNK[4][:3]+(.143,), (11.43, 10.09, .212, .109),
     (12.50, 10.48, .073, .079), (13.893, 10.571, .084, .057)],
]
STUMP = [
    (3.75, 6.677, -.13, .47), (3.75, 6.677, .12, .39),
    (3.74, 6.671, .42, .35), (3.68, 6.64, .70, .313),
]
# Side shoots and snapped branch collars. Short twigs disappear first.
SHOOTS = [
    [(5.43, 6.81, .29, .124), (5.55, 7.19, .492, .078)],
    [(6.33, 7.40, .26, .109), (6.70, 7.22, .61, .082)],
    [(8.36, 8.93, .19, .11), (8.42, 9.18, .46, .084)],
    [(10.27, 11.88, .18, .104), (10.66, 12.19, .39, .061)],
    [(10.39, 12.46, .17, .082), (9.86, 13.34, .13, .043),
     (9.16, 13.68, .019, .025)],
    [(10.94, 13.32, .134, .057), (11.48, 13.47, .24, .038),
     (11.79, 13.97, .06, .021)],
    [(8.52, 7.72, .17, .076), (8.97, 7.24, .24, .048),
     (9.26, 6.76, .11, .028), (9.82, 6.64, .024, .022)],
    [(9.92, 7.82, .13, .049), (10.47, 7.97, .36, .032)],
    [(10.85, 10.14, .194, .063), (11.30, 9.89, .41, .042)],
    [(12.49, 10.48, .073, .062), (12.93, 10.88, .14, .035),
     (13.60, 11.08, .027, .026)],
    [(11.48, 13.47, .24, .031), (11.83, 13.30, .32, .016)],
    [(8.97, 7.24, .24, .031), (9.29, 7.25, .48, .017)],
    [(9.86, 13.34, .13, .031), (9.89, 13.97, .19, .015)],
    [(12.94, 10.89, .14, .028), (13.24, 11.39, .17, .017)],
]


def sections(points, spacing):
    """Add bark stations between the fixed bends."""
    last = Vector(points[0])
    yield last.xyz, last.w
    for station in points[1:]:
        p = Vector(station)
        n = ceil((p.xyz-last.xyz).length / spacing)
        for i in range(1, n+1):
            q = last.lerp(p, i/n)
            yield q.xyz, q.w
        last = p


def limb(batch, path, grade, level, rng):
    """Transport a ridged cross-section along each bend, peeling the bark
    back to a broken edge and exposing concentric rings of lighter wood.
    """
    sides = ((32, 14, 8) if path[0][3] > .25 else
             (18, 9, 6) if path[0][3] > .13 else (10, 6, 5))[level]
    spine = list(sections(path, (.29, .87, 4.)[level]))
    vertices, faces, colours = [], [], []

    def face(key, *corners):
        faces.append(corners)
        colours.append("k_" + key)

    groove = [rng.random() for _ in range(sides)]
    shade = ["fissure", "furrow", "rind", "rind", "plate"]
    up = Vector((0, 0, 1))
    u = Vector((0, 1, 0))
    for j, (centre, radius) in enumerate(spine):
        before = spine[max(0, j-1)][0]
        after = spine[min(j+1, len(spine)-1)][0]
        tangent = ((centre-before).normalized()
                   + (after-centre).normalized()).normalized()
        if not j and abs(u.dot(tangent)) > .90:
            u = up
        v = tangent.cross(u).normalized()
        u = v.cross(tangent)
        base = len(vertices)
        end = j == len(spine)-1
        for i in range(sides):
            if rng.random() < .37:
                groove[i] = rng.random()
            ridge = groove[i]
            turn = i + .21*sin(j*.7+i*.52) + rng.uniform(-.09, .09)
            angle = 2*pi*turn/sides
            outward = u*cos(angle) + v*sin(angle)
            r = radius * (.926+.134*ridge+.035*sin(5*angle+.4*j))
            split = rng.uniform(-.21, .46) if end else rng.uniform(-.093, .093)
            p = centre + outward*r + tangent*(split*min(.32, radius))
            p.z += grade
            vertices.append(p)
            if not j:
                continue
            tone = shade[int(ridge*len(shade))]
            if outward.z > .1 and rng.random() < .09:
                tone = "patch" if ridge < .67 else "lichen"
            a, b = base+i, base+(i+1) % sides
            face(tone, a-sides, b-sides, b, a)
    # Radial fracture lines and sapwood show on the stump and larger breaks.
    centre = centre + grade*up
    if radius > .06 and level == 0:
        for fraction, key in [(.87, "cambium"), (.57, "sapwood"),
                              (.48, "heartwood"), (.32, "sapwood")]:
            start = len(vertices)
            for i in range(sides):
                p = vertices[base+i]
                vertices.append(centre.lerp(p, fraction))
                a, b = base+i, base+(i+1) % sides
                face("furrow" if i % 13 == 3 else key, a, b,
                     b+sides, a+sides)
            base = start
    hub = len(vertices)
    vertices.append(centre)
    for i in range(sides):
        face("heartwood" if radius > .05 else "sapwood",
             base+i, base+(i+1) % sides, hub)
    # Every limb starts inside a larger branch, the stump below the soil.
    batch.append(vertices, faces, colours)


def leaves(batch, grade, rng):
    """Five-lobed leaves on a pair of new shoots around the stump."""
    side = [(.43, -.35), (.40, -.19), (.93, .05), (.68, .14),
            (.76, .35), (.38, .23), (.56, .76), (.30, .65),
            (.24, .93)]
    shape = [(0, -.26), *side, (0, 1.26)]
    shape.extend((-x, y) for x, y in reversed(side))
    for angle in (2.68, 4.93):
        x, y = 3.75+.42*cos(angle), 6.677+.42*sin(angle)
        shoot = [(x, y, .056, .022), (x, y, .46, .009)]
        limb(batch, shoot, grade, 0, rng)
        for i in range(8):
            az = 2.45*i + angle
            u = Vector((-sin(az), cos(az), 0)) * rng.uniform(.066, .105)
            v = Vector((cos(az), sin(az), rng.uniform(-.24, .84))) * .112
            p = Vector((x, y, grade+.17+i*.041)) + v*.23
            vertices = [p+Vector((0, 0, .018))]
            vertices += [p+v*b-u*a for a, b in shape]
            faces = [(0, i+1, (i+1) % len(shape)+1)
                     for i in range(len(shape))]
            batch.solid(vertices, faces, rng.choice(("k_fresh", "k_leaf")))


def build(batch, level, origin):
    rng = Random(26075)
    for path in [STUMP, TRUNK, *FORKS, *SHOOTS[:(14, 10, 4)[level]]]:
        limb(batch, path, origin[1], level, rng)
    if level == 2:
        return
    for i in range(6):
        a = i*pi/3 + .58
        root = [(3.75+cos(a)*r, 6.677+sin(a)*r, z, width)
                for r, z, width in [(.22, .21, .166), (.447, .066, .118),
                                    (rng.uniform(.61, .82), -.072, .052)]]
        limb(batch, root, origin[1], level, rng)
    if level == 0:
        leaves(batch, origin[1], rng)
