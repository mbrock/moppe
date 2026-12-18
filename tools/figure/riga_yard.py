"""Garden fittings and working parts in local game metres, Y up.

The study supplies positions and the surrounding buildings. These pieces
need access from inside, independent axles and hinges, or a particular
walking surface. The play system uses the same dimensions.
"""

from math import cos, pi, sin

from mathutils import Vector

from riga_layout import ORIGINS, PLAY, STORE, TUNNEL


PALETTE = {
    "painted": "b94a36", "tub": "3a7776", "rim": "ced1c7",
    "rubber": "22262a", "mortar": "72726c", "cement": "b4b1a3",
    "grip": "3d4c47", "seat": "ae4038", "tread": "343638",
    "ply": "bc8d57", "plumwood": "9e6142", "cobalt": "386b94",
    "jade": "51a592", "cold": "f5f4e3",
}


class Part:
    """Combine local solids while keeping the mesh origin at its pivot."""

    def __init__(self, batches, level, name, angle=0):
        self.target = batches[name, level]
        self.level = level
        self.origin = ORIGINS[name]
        self.angle = angle
        self.c, self.s = cos(angle), sin(angle)

    def point(self, x, y, z):
        a, b, d = self.origin
        return a + self.c*x + self.s*z, -d + self.s*x - self.c*z, b + y

    def box(self, key, x, y, z, width, height, depth, yaw=0):
        self.target.box("k_" + key, self.point(x, y, z),
                        (width, depth, height), self.angle+yaw)

    def mesh(self, key, points, faces, smooth=None):
        vertices = [self.point(*p) for p in points]
        self.target.append(vertices, faces, ["k_" + key]*len(faces), smooth)

    def rod(self, key, start, end, radius, sides=None, top=None):
        """A round tube or a square beam. Radius is half the beam width."""
        a, b = Vector(start), Vector(end)
        axis = (b-a).normalized()
        ref = (0, 0, 1) if abs(axis.z) < .85 else (0, 1, 0)
        u = axis.cross(Vector(ref)).normalized()
        v = axis.cross(u)
        n = sides or (10, 7, 5)[self.level]
        if n == 4:
            rim = [u+v, v-u, -u-v, u-v]
        else:
            rim = [u*cos(i*2*pi/n) + v*sin(i*2*pi/n) for i in range(n)]
        vertices = [p+r*d for p, r in [(a, radius), (b, top or radius)]
                    for d in rim]
        faces = [(i, (i+1) % n, n+(i+1) % n, n+i) for i in range(n)]
        # Fan caps from their centres to keep the rim on the export grid.
        vertices.extend((a, b))
        faces += [(2*n, (i+1) % n, i) for i in range(n)]
        faces += [(2*n+1, n+i, n+(i+1) % n) for i in range(n)]
        self.mesh(key, vertices, faces, [n > 4]*n+[False]*(2*n))

    def pipe(self, key, radius, *points):
        for a, b in zip(points, points[1:]):
            self.rod(key, a, b, radius)

    def beam(self, key, thickness, a, b):
        self.rod(key, a, b, thickness/2, 4)


def store_door(d, side):
    # The origin sits on the hinge pin. Positive X is the outer face.
    z = -.566 * side
    d.box("dark", -.085, 1.306, z, .045, 2.295, 1.130)
    d.box("enamel", -.068, 1.306, z, .058, 2.258, 1.089)
    if d.level < 2:
        for i in range(4):
            h = .46 + .555*i
            d.box("cream", -.031, h, z, .026, .089, .993)
            d.box("ivory", -.102, h, z, .023, .074, 1.014)
        for h in (.298, .957, 1.633, 2.292):
            d.box("enamel", -.030, h, -.104*side, .072, .114, .218)
            d.rod("tin", (0, h-.088, 0), (0, h+.088, 0), .025)
    for t, turn in ((.236, 1), (.931, -1)):
        line = -t*side
        d.rod("tin", (.007, .112, line), (.007, 2.482, line), .018)
        d.box("iron", .025, 1.06, line-.128*turn*side, .049, .041, .26)
        if d.level:
            continue
        for h in (.182, .498, 1.643, 2.163, 2.418):
            d.box("cream", -.003, h, line, .069, .081, .070)
        for h in (.129, 2.46):
            d.box("iron", .002, h, line, .052, .043, .096)
        d.box("zinc", .025, 1.06, line-.195*turn*side, .068, .14, .054)
        d.box("rust", .057, 1.078, line-.195*turn*side, .013, .041, .035)
    if side == 1 and not d.level:
        d.box("iron", -.03, .336, z, .016, .135, .245)
        for i in range(3):
            d.box("tin", -.019, .300+.035*i, z, .009, .014, .192)


def shed_details(p, roof):
    # Shelves, a peg board, stacked boxes and the hand tools live against
    # the far wall, leaving a clear path for the wheelbarrow.
    for x in (-2.84, -2.472):
        for s in (-1, 1):
            p.box("iron", x, 1.027, s*.995, .041, 1.751, .042)
    for h in (.308, .815, 1.335, 1.824):
        p.box("ply", -2.661, h, 0, .455, .039, 2.074)
        if p.level:
            continue
        for j in range(3):
            z = -.71 + j*.67
            if (j + int(h*8)) % 3:
                p.box(("teal", "graywood", "cobalt")[j], -2.639, h+.135, z,
                      .391, .238, .524)
                p.box("dark", -2.438, h+.164, z, .019, .044, .166)
                p.box("tub", -2.639, h+.246, z, .418, .037, .539)
            else:
                for s in (-1, 1):
                    p.rod("pot", (-2.626, h+.03, z+s*.13),
                          (-2.626, h+.23, z+s*.13), .086, 12, .114)
                    p.rod("soil", (-2.626, h+.229, z+s*.13),
                          (-2.626, h+.235, z+s*.13), .098)
    p.box("brown", -.68, .928, -.946, 2.248, .070, .397)
    for x in (-1.68, .336):
        p.box("pine", x, .53, -.815, .083, .775, .083)
    p.box("ply", -.68, 1.604, -1.119, 2.183, .987, .043)
    if p.level:
        return
    for i in range(7):
        x = -1.515+i*.267
        p.box("iron", x, 1.913, -1.072, .034, .038, .084)
        y = 1.22+i%3*.082
        p.rod("wood", (x, y, -1.040), (x, 1.95, -1.040), .022)
        if i % 2:
            p.box("tin", x, y, -1.040, .109, .145, .023)
        else:
            p.box("zinc", x, y, -1.040, .19, .062, .043)
            for j in range(5):
                p.box("iron", x+(j-2)*.037, y-.058, -1.040, .013, .083, .012)
    for i, key in enumerate(("painted", "tub", "enamel")):
        x = -.1 + .21*i
        p.rod(key, (x, .969, -.844), (x, 1.184, -.844), .087, 16)
        p.rod("tin", (x, 1.181, -.844), (x, 1.198, -.844), .094, 16)
    for x in (-1.18, -.07, 1.04):
        roof.box("tin", x, 2.475, 0, .112, .055, 1.326)
        roof.box("cold", x, 2.431, 0, .092, .04, 1.258)


def container(batches, level):
    p = Part(batches, level, "k_container", STORE)
    roof = Part(batches, level, "k_container_roof", STORE)
    # 20 ft dry box. Continuous floor at 162 mm and open at the door end.
    p.box("iron", 0, .087, 0, 6.028, .129, 2.375)
    for i in range(8):
        p.box("ply" if i % 3 else "wood", 0, .145, (i-3.5)*.291,
              5.968, .034, .288)
    p.box("cream", -2.966, 1.301, 0, .069, 2.368, 2.296)
    roof.box("enamel", 0, 2.527, 0, 5.963, .058, 2.313)
    if level < 2:
        for i in range(24):
            roof.box("cream", (i-11.5)*.239, 2.563, 0, .104, .048, 2.199)
        for i in range(10):
            p.box("enamel", -3.008, 1.286, (i-4.5)*.211, .042, 2.275, .118)
    for s in (-1, 1):
        p.box("cream", 0, 1.283, s*1.17, 5.844, 2.297, .035)
        for t in (-1, 1):
            x, z = t*2.965, s*1.152
            p.box("stone", t*2.839, -.126, s*1.048, .345, .266, .323)
            p.box("enamel", x, 1.295, z, .126, 2.415, .132)
            for y in (.059, 2.532):
                p.box("cream", t*2.943, y, s*1.138, .172, .118, .162)
                if not level:
                    p.box("iron", t*2.944, y, s*1.219, .069, .047, .006)
                    p.box("iron", t*3.029, y, s*1.138, .005, .045, .066)
            if not level:
                p.box("scarlet", t*2.785, 2.325, s*1.207, .083, .112, .012)
        for h in (.086, 2.508):
            p.box("enamel", 0, h, s*1.161, 5.858, .143, .103)
            p.box("cream", s*2.965, h, 0, .096, .139, 2.246)
        if level < 2:
            for i in range(28):
                x = (i-13.5)*.206
                # One-piece corrugations with inclined webs and solid ends.
                edge = [(-.081, 1.183), (-.046, 1.212),
                        (.046, 1.212), (.081, 1.183)]
                verts = [(x+u, y, s*z)
                         for y in (.157, 2.448) for u, z in edge]
                faces = [(0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6),
                         (0, 3, 2, 1), (4, 5, 6, 7)]
                if s < 0:
                    faces = [f[::-1] for f in faces]
                p.mesh("cream", verts, faces)
                if not level:
                    p.box("ivory", x, 1.30, s*1.139, .069, 2.3, .035)
        door = "k_left_door" if s > 0 else "k_right_door"
        store_door(Part(batches, level, door, STORE), s)
    if level < 2:
        shed_details(p, roof)
        # Reclaimed timber worktop against the outer north wall.
        for x in (-1.80, -.13):
            for z in (-1.76, -1.315):
                p.box("wood", x, .296, z, .095, 1.034, .095)
        for i in range(5):
            p.box("graywood", -.966, .811, -1.797+i*.13, 2.12, .076, .124)
        p.rod("enamel", (-.41, .85, -1.55), (-.41, 1.058, -1.55),
              .142, 14, .201)
        p.rod("soil", (-.41, 1.055, -1.55), (-.41, 1.067, -1.55), .18)


def wheel(p):
    # Revolve the tyre and its steel dish around local X at the axle.
    n = (28, 16, 10)[p.level]
    ring = [(cos(2*pi*i/n), sin(2*pi*i/n)) for i in range(n)]
    tyre = [(-.033, .097), (-.055, .129), (-.046, .173), (-.022, .191),
            (.022, .191), (.046, .173), (.055, .129), (.033, .097)]
    if p.level:
        tyre = [(-.043, .096), (-.038, .195), (.038, .195), (.043, .096)]
    vertices = [(x, c*r, s*r) for x, r in tyre for c, s in ring]
    faces = [(j*n+i, j*n+(i+1) % n, (j+1)*n+(i+1) % n, (j+1)*n+i)
             for j in range(len(tyre)-1) for i in range(n)]
    p.mesh("rubber", vertices, faces, [True]*len(faces))
    p.rod("painted", (-.036, 0, 0), (.036, 0, 0), .106, n)
    p.rod("iron", (-.07, 0, 0), (.07, 0, 0), .038)
    if p.level:
        return
    for side in (-1, 1):
        for c, s in ring[::4]:
            p.rod("zinc", (side*.034, c*.068, s*.068),
                  (side*.043, c*.068, s*.068), .014, 6)
        for i, (c, s) in enumerate(ring):
            a, b = ring[(i+1) % n]
            p.beam("tread", .010, (0, c*.189, s*.189),
                   (.031*side, (.53*c+.47*a)*.187, (.53*s+.47*b)*.187))


def barrow(batches, level):
    p = Part(batches, level, "k_barrow")
    wheel(Part(batches, level, "k_wheel"))
    # Flared tub. The double skin folds over into a galvanised rolled lip.
    section = [(.223, .345, .087, .322), (.237, .369, .091, .361),
               (.334, .486, .096, .647), (.342, .490, .096, .655),
               (.342, .490, .096, .676), (.318, .467, .096, .676),
               (.318, .464, .096, .653), (.220, .362, .091, .378),
               (.204, .321, .087, .351)]
    n = (24, 16, 8)[level]
    if level:
        section = [section[i] for i in (0, 3, 5, 8)]

    def corner(c):
        return (-1 if c < 0 else 1) * abs(c)**.58

    vertices = []
    for w, length, shift, y in section:
        for i in range(n):
            angle = i*2*pi/n
            u, v = corner(sin(angle)), corner(cos(angle))
            vertices.append((w*u*(.933+.067*v), y, shift+length*v))
    for j in range(len(section)-1):
        rim = j == 1 if level else 2 <= j <= 5
        a = j*n
        faces = [(i, (i+1) % n, n+(i+1) % n, n+i)
                 for i in range(n)]
        p.mesh("rim" if rim else "tub", vertices[a:a+2*n], faces)
    p.mesh("tub", vertices[:n], [tuple(reversed(range(n)))])
    p.mesh("tub", vertices[-n:], [tuple(range(n))])
    p.rod("iron", (-.118, .195, .515), (.118, .195, .515), .022)
    for s in (-1, 1):
        p.pipe("painted", .025, (s*.260, .570, -.809),
               (s*.205, .323, -.190), (s*.101, .263, .375),
               (s*.095, .195, .515), (s*.102, .175, .674))
        p.pipe("painted", .019, (s*.209, .348, -.217),
               (s*.226, .018, -.30), (s*.221, .018, -.086),
               (s*.157, .298, .068))
        p.rod("grip", (s*.260, .570, -.820),
              (s*.245, .513, -.661), .034)
        p.rod("iron", (s*.127, .207, .502), (s*.208, .613, .495), .016)
        if level:
            continue
        p.box("rubber", s*.222, .012, -.196, .059, .023, .238)
        for i in range(6):
            z = -.798+i*.022
            q = (z+.82)/.159
            x, y = s*(.260-.015*q), .570-.057*q
            p.rod("rubber", (x, y, z), (x, y-.0025, z+.007), .036)
        p.beam("painted", .032, (s*.158, .298, .083),
               (s*.285, .555, .083))
        for y, x in [(.456, .252), (.547, .280)]:
            p.rod("tin", (s*(x-.018), y, .083),
                  (s*(x+.021), y, .083), .014, 6)
    for y, z, r in [(.175, .674, .102), (.306, .116, .205),
                    (.312, -.176, .208), (.037, -.253, .218)]:
        p.rod("painted", (-r, y, z), (r, y, z), .021)


def toilet(batches, level):
    p = Part(batches, level, "k_toilet", STORE)
    roof = Part(batches, level, "k_toilet_roof", STORE)
    d = Part(batches, level, "k_toilet_door", STORE)
    # A small portable privy with a pale, stepped cap and high louvres.
    p.box("rubber", 0, -.076, 0, 1.243, .348, 1.194)
    p.box("tub", -.586, 1.109, 0, .068, 2.048, 1.171)
    p.box("teal", .584, 2.057, 0, .082, .156, 1.144)
    roof.box("enamel", 0, 2.142, 0, 1.308, .109, 1.237)
    roof.box("ivory", 0, 2.211, 0, 1.161, .063, 1.09)
    roof.box("enamel", 0, 2.246, 0, 1.04, .048, .959)
    for s in (-1, 1):
        p.box("tub", 0, 1.12, s*.566, 1.197, 2.038, .049)
        p.box("tub", .580, 1.103, s*.519, .087, 2.048, .143)
        if level < 2:
            for j in range(5):
                p.box("jade", -.463+j*.228, .990, s*.591, .117, 1.552, .022)
            p.box("dark", 0, 1.923, s*.59, .827, .174, .017)
            for i in range(4):
                p.box("teal", 0, 1.853+.042*i, s*.602, .844, .023, .015)
    p.box("tub", -.331, .291, 0, .443, .386, 1.095)
    p.rod("enamel", (-.267, .310, 0), (-.267, .540, 0),
          .169, 16 if not level else 8, .231)
    p.rod("dark", (-.267, .539, 0), (-.267, .545, 0), .151, 14)
    d.box("tub", -.045, 1.05, -.458, .069, 1.863, .906)
    d.box("jade", -.011, 1.047, -.441, .036, 1.611, .681)
    d.box("dark", .012, 1.154, -.812, .082, .195, .110)
    d.box("white", .061, 1.205, -.812, .02, .036, .064)
    if level < 2:
        for h in (.33, 1.063, 1.810):
            d.rod("tin", (0, h-.051, 0), (0, h+.051, 0), .024)
        d.pipe("tin", .021, (.047, 1.11, -.813), (.112, 1.11, -.813),
               (.112, 1.11, -.652))
        d.box("ivory", .024, 1.627, -.456, .027, .205, .201)
        d.rod("teal", (.032, 1.676, -.456), (.042, 1.676, -.456), .028)
        d.box("teal", .042, 1.588, -.456, .012, .094, .064)
        p.rod("enamel", (-.231, .956, -.503), (-.096, .956, -.503), .076)
        p.rod("tin", (-.246, .956, -.503), (-.083, .956, -.503), .029)
        p.box("ivory", -.162, .870, -.433, .121, .141, .009)


def plants(p, x, y, z, seed):
    if p.level == 2:
        return
    h = .232+.059*(seed % 4)
    if not p.level and seed % 3 == 2:
        p.rod("pine", (x+.057, y, z), (x+.057, y+.57, z), .012, 5)
    p.rod("fern", (x, y, z), (x, y+h, z), .011, 5)
    for i in range(7 if not p.level else 3):
        t = i*2.39+seed
        length = .184-.011*i
        u = Vector((cos(t), .32, sin(t)))*length
        v = Vector((sin(t), 0, -cos(t)))*.32*length
        a = Vector((x, y+h*(.12+i*.138), z))
        b = a + .6*u
        p.mesh(("leaf", "fresh", "fern", "sprout")[i % 4],
               [a, b-v, b+Vector((0, .036, 0)), b+v, a+u],
               [(0, 1, 2), (0, 2, 3), (2, 1, 4), (2, 4, 3)])


def greenhouse(batches, level):
    p = Part(batches, level, "k_tunnel", TUNNEL)
    r = Part(batches, level, "k_tunnel_roof", TUNNEL)
    d = Part(batches, level, "k_tunnel_door", TUNNEL)
    # The whole arched part lifts off, leaving the jambs and seed beds.
    n = (18, 12, 6)[level]
    arc = [(1.224+.993*sin(i*pi/n), -.993*cos(i*pi/n))
           for i in range(n+1)]
    points = [(x, y, z) for x in (-1.506, 1.506) for y, z in arc]
    r.mesh("greenhouse", points,
           [(i, i+1, i+n+2, i+n+1) for i in range(n)])
    for i in range(5 if level < 2 else 3):
        x = -1.506+i*(.753 if level < 2 else 1.506)
        for s in (-1, 1):
            p.rod("ivory", (x, -.181, s*.993), (x, 1.224, s*.993), .021, 6)
        r.pipe("ivory", .021, *((x, y, z) for y, z in arc))
    r.rod("tin", (-1.506, 2.221, 0), (1.506, 2.221, 0), .021)
    for s in (-1, 1):
        for h in (.014, 1.224):
            p.rod("tin", (-1.506, h, s*.993), (1.506, h, s*.993), .021)
        face = (0, 1, 2, 3)
        p.mesh("greenhouse", [(x, y, s*.994) for x, y in
                               [(-1.51, -.094), (1.51, -.094),
                                (1.51, 1.224), (-1.51, 1.224)]],
               [face if s > 0 else face[::-1]])
        # Split the front gable at the two upper corners of the door.
        a = [(-1.506, y, z*s) for y, z in arc[:n//3+1]]
        a += [(-1.506, 1.224, -.500*s)]
        order = tuple(range(len(a)))
        r.mesh("mesh", a, [order if s < 0 else order[::-1]])
        p.rod("teal", (-1.527, -.101, s*.50), (-1.527, 2.08, s*.50),
              .026)
        p.mesh("mesh", [(-1.506, y, z*s) for y, z in
                        [(-.082, .50), (1.224, .50),
                         (1.224, .993), (-.082, .993)]],
               [face if s < 0 else face[::-1]])
        if level < 2:
            for x in (-.934, 0, .934):
                z = s*1.126
                p.mesh("mesh", [(x-.348, .677, z), (x+.348, .677, z),
                                (x+.348, 1.103, 1.005*s),
                                (x-.348, 1.103, 1.005*s)],
                       [face if s > 0 else face[::-1]])
                p.rod("teal", (x-.35, .677, z), (x+.35, .677, z), .014)
        # A metre of free passage between the beds, including their rails.
        z, h = s*.722, .334 if s < 0 else .414
        p.box("soil", 0, h/2-.118, z, 2.648, h+.157, .384)
        for q in (-1, 1):
            p.box("pine", q*1.319, h/2-.105, z, .043, h+.21, .433)
            for i in range(2):
                p.box(("graywood", "wood")[i], 0,
                      (h+.195)*(.25+.50*i)-.195, z+q*.196,
                      2.662, (h+.195)*.5-.007, .041)
        for j in range(8):
            x = -1.117+j*.315
            plants(p, x, h-.04, z, j+s)
            if not level and j % 4 == 0:
                p.box("pine", x, h+.06, z-s*.143, .024, .189, .012)
                p.box("ivory", x, h+.141, z-s*.143, .127, .068, .013)
                p.box("fern", x, h+.141, z-s*.153, .084, .013, .011)
    r.mesh("mesh", [(1.506, y, z) for y, z in arc],
           [tuple(range(n+1))])
    top = arc[n//3:2*n//3+1]
    r.mesh("mesh", [(-1.506, y, z) for y, z in top],
           [tuple(reversed(range(len(top))))])
    p.mesh("mesh", [(1.506, y, z) for y, z in
                    [(-.134, -.993), (1.224, -.993),
                     (1.224, .993), (-.134, .993)]], [(0, 1, 2, 3)])
    p.rod("tin", (-1.532, 2.074, -.514), (-1.532, 2.074, .514), .024)
    # The flap has a light lower kick rail and a bow handle.
    d.mesh("mesh", [(0, y, z) for y, z in
                    [(.024, .02), (2.05, .02), (2.05, .981), (.024, .981)]],
           [(3, 2, 1, 0)])
    for z in (.013, .983):
        d.rod("teal", (0, .018, z), (0, 2.054, z), .023)
    for y in (.044, 1.004, 2.028):
        d.rod("ivory", (0, y, .01), (0, y, .983), .018)
    if level < 2:
        d.pipe("tin", .016, (0, .92, .916), (-.074, .92, .916),
               (-.074, 1.147, .916), (0, 1.147, .916))
        for y in (.291, 1.823):
            d.rod("tin", (0, y-.062, 0), (0, y+.062, 0), .032)


def sandpit(batches, level):
    # The game fills this 1.98 x 1.74 m aperture with deformable sand.
    p = Part(batches, level, "k_sand", .177)
    for s in (-1, 1):
        p.box("wood", 0, -.048, .91*s, 2.14, .356, .08)
        p.box("graywood", 1.03*s, -.048, 0, .08, .356, 1.74)
        p.box("pine", 0, .151, .91*s, 2.14, .048, .08)
        p.box("ply", 1.03*s, .151, 0, .08, .048, 1.74)
        if level == 2:
            continue
        for t in (-1, 1):
            p.box("tin", .988*t, .017, .955*s, .17, .245, .013)
            p.box("tin", 1.074*t, .017, .875*s, .016, .245, .168)
            if not level:
                for h in (.031, .105):
                    p.rod("iron", (t*.936, h, s*.952),
                          (t*.936, h, s*.977), .014, 6)
                    p.rod("iron", (t*1.075, h, s*.828),
                          (t*1.096, h, s*.828), .014, 6)


def chair(p, x, y, z):
    # Slatted seats face the orchard. The upper face is .452 m above stone.
    for s in (-1, 1):
        a = x+s*.312
        for d in (-1, 1):
            p.beam("plumwood", .052, (a, y-.011, z+d*.248),
                   (a, y+.419, z+d*.174))
        p.beam("wine", .063, (a, y+.397, z-.172), (a, y+.944, z-.361))
        p.box("wine", a, y+.375, z, .065, .080, .553)
        if p.level < 2:
            p.box("seat", a, y+.597, z+.120, .043, .268, .057)
            p.box("seat", a, y+.716, z, .081, .049, .538)
    for i in range(5):
        h = y+.427-.008*abs(2-i)
        p.box("seat", x, h, z+(i-2)*.103, .734, .05, .096)
    for i in range(4):
        h = y+.533+i*.108
        p.box("seat", x, h, z-.189-.036*i, .76, .097, .045)
        if not p.level:
            for s in (-1, 1):
                p.rod("tin", (x+s*.311, h, z-.171-.036*i),
                      (x+s*.311, h, z-.157-.036*i), .009, 6)


def platforms(batches, level):
    p = Part(batches, level, "k_platforms", PLAY)
    # The low wall, the higher bank of blocks, the narrow spine supporting
    # the hut and the crosspiece at the back form four separate landings.
    for x, z, w, d, h in [(-3.771, -.126, 3.28, 1.18, .849),
                          (-3.897, -2.002, 3.35, 1.20, 1.899),
                          (-1.094, -1.157, 1.26, 3.31, 1.249),
                          (-2.203, -3.639, 5.85, 1.42, 1.219)]:
        p.box("mortar", x, h/2-.229, z, w-.15, h+.259, d-.15)
        p.box("cement", x, h-.084, z, w, .168, d)
        if level == 2:
            continue
        rows = round(h/.346)
        for i in range(rows):
            top = h-.172-i*.328
            p.box("stone" if i % 2 else "slab", x, top-.159, z,
                  w-.078, .320, d-.078)
            if level:
                continue
            for j in range(1, round(w/1.35)):
                a = x-w*.5 + j*1.35-(.45 if i % 2 else 0)
                p.box("mortar", a, top-.159, z+d/2-.038, .017, .32, .012)
    p.box("slab", -2.502, 1.374, -3.619, 2.95, .31, .78)
    chair(p, -3.830, 1.899, -2.00)
    chair(p, -.345, 1.219, -3.72)
    # A short step up to the cap, then across to the high chair.
    for side in (-1, 1):
        p.box("plumwood", -2.01+side*.321, 1.277, -3.08, .08, .120, .333)
        p.box("wood", -3.16+side*.283, 1.597, -2.90, .087, .162, .657)
        p.box("iron", -3.16+side*.283, 1.71, -2.599, .055, .27, .034)
    for i in range(2):
        p.box("pine", -2.01, 1.35, -3.158+i*.166, .81, .048, .157)
    for i in range(4):
        p.box("graywood", -3.16, 1.687, -3.15+i*.165, .71, .046, .159)
    # Six treads on two stringers lead up to the narrow spine and slide.
    for s in (-1, 1):
        x = -1.37+s*.284
        p.beam("wood", .096, (x, -.054, 1.753), (x, 1.148, .403))
    for j in range(6):
        p.box("pine", -1.37, .1575+.18*j, 1.61-.20*j, .68, .055, .211)
    p.beam("wood", .051, (-1.735, .856, 1.695), (-1.735, 1.89, .558))
    for i in (0, 3, 5):
        p.box("plumwood", -1.735, .426+.18*i, 1.61-.2*i, .063, 1.012, .064)
    if not level:
        # Keep the worn apron clear and put the little planter on the rear
        # of the low bank with the pots tucked at its end.
        p.box("zinc", -4.463, 1.003, -.432, 1.172, .314, .372)
        p.box("soil", -4.463, 1.153, -.432, 1.141, .034, .336)
        for j in range(4):
            plants(p, -4.864+j*.264, 1.168, -.432, j)
            x = -3.581+.227*j
            p.rod("pot", (x, .847, -.506), (x, 1.048, -.506),
                  .073, 10, .104)
            p.rod("soil", (x, 1.038, -.506), (x, 1.056, -.506), .087)


def slide(batches, level):
    p = Part(batches, level, "k_slide", PLAY)
    path = [(-.690, 1.304), (-.420, 1.290), (-.160, 1.200),
            (1.270, .290), (1.620, .132), (1.990, .110)]
    # Sweep the polished bed and raised sides continuously through the
    # two changes of grade. No gaps or projecting steps in the runout.
    def strip(key, centre, half, high, low):
        outline = [(high, -half), (high, half), (low, half), (low, -half)]
        verts = [(x, y+h, -1.30+centre+v)
                 for x, y in path for h, v in outline]
        end = len(verts)-4
        faces = [(4*i+j, 4*i+(j+1) % 4, 4*i+4+(j+1) % 4, 4*i+4+j)
                 for i in range(len(path)-1) for j in range(4)]
        faces += [(3, 2, 1, 0), (end, end+1, end+2, end+3)]
        p.mesh(key, verts, faces)

    strip("rim", 0, .289, 0, -.052)
    for s in (-1, 1):
        z = -1.30+s*.307
        strip("wood", s*.307, .033, .096, -.055)
        strip("pine", s*.307, .034, .111, .077)
        p.box("graywood", 1.68, -.045, z, .128, .289, .084)
        if level < 2:
            p.pipe("painted", .024, (-.649, 1.38, z), (-.628, 1.72, z),
                   (-.564, 1.768, z), (-.384, 1.727, z),
                   (-.196, 1.521, z), (-.162, 1.268, z))
        if not level:
            for x, y in path:
                p.rod("iron", (x, y+.025, z), (x, y+.025, z+.046*s),
                      .012, 6)


def build(batches, level):
    for make in (container, barrow, toilet, greenhouse, sandpit, platforms,
                 slide):
        make(batches, level)
