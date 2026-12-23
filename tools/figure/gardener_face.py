"""Portrait modelling, oral articulation, ear details and wire sunglasses."""

from math import cos, pi, sin, sqrt, tau
from random import Random

from gardener_form import (SIDES, V, X, Y, Z, curve, gauss, mix_bones,
                           rings, smooth, sweep)


# (height, half width, back, front), including the submental plane.
PROFILE = curve([
    (1.566, .014, .030, .068), (1.567, .023, .017, .080),
    (1.570, .033, .002, .089), (1.575, .041, -.016, .093),
    (1.581, .048, -.031, .095), (1.586, .052, -.040, .095),
    (1.593, .056, -.051, .094), (1.601, .059, -.058, .096),
    (1.610, .062, -.063, .100), (1.618, .064, -.067, .101),
    (1.625, .066, -.071, .101), (1.632, .068, -.076, .100),
    (1.637, .069, -.080, .099), (1.641, .070, -.083, .098),
    (1.645, .071, -.086, .097), (1.650, .072, -.088, .097),
    (1.657, .073, -.092, .097), (1.667, .074, -.094, .098),
    (1.677, .074, -.096, .098), (1.687, .073, -.097, .099),
    (1.697, .073, -.096, .102), (1.708, .074, -.094, .103),
    (1.722, .074, -.091, .101), (1.738, .073, -.087, .096),
    (1.754, .070, -.079, .087), (1.769, .062, -.068, .073),
    (1.781, .046, -.052, .054), (1.789, .028, -.034, .033),
    (1.792, .010, -.017, .015)], 3)


def model(p):
    """Continuous cheek, lips, nasal bridge and brow displacement."""
    x0, y, z = p
    if z < .012:
        return p
    # Millimetres from the smile centre.
    x, h = x0*1000, (y-1.611)*1000
    xx = abs(x)
    u = xx-.45*h/90
    relief = 6.6*gauss(xx-40, 22)*gauss(h-43, 25)
    relief += 3.2*gauss(xx-26, 23)*gauss(h-15, 23)
    relief -= 1.4*gauss(xx-28+.38*(h-6), 4.3)*gauss(h-6, 15)
    relief += 1.7*gauss(x, 20)*gauss(h+26, 13)
    relief -= 1.3*gauss(x, 15)*gauss(h+13, 5)
    relief += 2.1*gauss(x, 24)*gauss(h-3, 14)
    relief += 1.4*gauss(xx-3.8, 2.05)*gauss(h-13, 6)
    relief -= .7*gauss(x, 1.8)*gauss(h-13, 6)
    # Narrow root, sloped dorsum, soft tip and flared wings.
    relief += 14.5*gauss(u, 9.2)*gauss(h-52, 23)
    relief += 20.2*gauss(u, 10.6)*gauss(h-34, 10.6)
    relief += 4.1*gauss(u, 4.1)*gauss(h-26, 5.2)
    relief += 11.8*gauss(u-11.7, 5.7)*gauss(h-29, 6.9)
    relief -= 1.6*gauss(u-17.5, 2.8)*gauss(h-28, 8.2)
    relief -= 3.4*gauss(u-8, 4.1)*gauss(h-25, 2.5)
    relief -= 6.2*gauss(xx-30, 18)*gauss(h-71, 11)
    relief += 3.4*gauss(xx-28, 20)*gauss(h-86, 9)
    relief += 2*gauss(x, 15)*gauss(h-84, 13)
    return p+Z*(.001*relief*smooth(.018, .065, z))


def surface(x, y):
    """Project a detail onto the same facial profile used by the head."""
    for r, t in zip(PROFILE, PROFILE[1:]):
        if r[0] <= y <= t[0]:
            f = (y-r[0])/(t[0]-r[0])
            w, back, front = (a*(1-f)+b*f for a, b in zip(r[1:], t[1:]))
            z = sqrt(max(0, 1-(x/w)**2))
            return model(V((x, y, (front-back)*z*.5+(back+front)*.5)))
    raise ValueError(f"Outside head profile at {x}, {y}")


def bite(p):
    f = smooth(1.624, 1.603, p.y) * smooth(-.009, .090, p.z)
    return p - V((0, .011*f, .0026*f))


def neck(s):
    s.group = "face"
    def weight(p):
        return mix_bones("chest", "head", smooth(1.495, 1.584, p.y))

    def contour(t, a):
        edge = s.neckline(a)
        nape = V((.052*sin(a), 1.529, .049*cos(a)+.002))
        p = edge.lerp(nape, t)
        p.z += .002*sin(t*pi)*gauss(abs(a)-1.04, .38)
        p.x *= 1-.098*sin(t*pi)
        return p

    def collar(row, a):
        t, y, w, depth = row
        if t < 0:
            return V((w*sin(a), y, depth*cos(a)+.003))
        return contour(t, a)

    rows = [(i/8, 0, 0, 0) for i in range(9)]
    rows += [(-1, 1.551, .048, .051), (-1, 1.569, .047, .052),
             (-1, 1.592, .048, .051), (-1, 1.611, .051, .053)]
    s.add("Neck", rings(rows, 56, collar), "skin", weight)
    cord = []
    for i in range(56):
        a = i*tau/56-pi
        t = .72-.565*max(0, cos(a))**3
        p = contour(t, a)
        cord.append(p+V((sin(a), .28, cos(a)))*.00096)
    s.wire("Chain", "wire", cord, .00057, weight, 5, Y, True)


def portrait(s):
    s.group = "smile"

    def skull(row, a):
        y, width, back, front = row
        # Place more edge loops around the nasal and oral contours.
        a -= .51*sin(a)
        x = width*sin(a)
        z = (front-back)*cos(a)*.5 + (back+front)*.5
        jaw = smooth(1.628, 1.565, y)
        raised = (.006*abs(sin(a))**2 + .007*(1-cos(a)))*jaw
        return model(V((x, y+raised, z)))

    def warmth(p):
        x, y = abs(p.x), p.y
        t = .7*gauss(x-.046, .022)*gauss(y-1.645, .017)
        t += .49*gauss(x, .015)*gauss(y-1.643, .012)
        t += .16*gauss(x, .019)*gauss(y-1.586, .012)
        t -= .28*gauss(x-.033, .021)*gauss(y-1.678, .012)
        t -= .44*gauss(x-.014, .008)*gauss(y-1.637, .003)
        t *= smooth(.005, .051, p.z)
        return t-.34*smooth(1.614, 1.572, y)*smooth(.071, .037, p.z)

    grid = rings(PROFILE, 100, skull, (True, True))
    s.complexion(s.add("Portrait", grid, "skin", "head", morph=bite), warmth)
    # Warm nostril rims set into the sculpted underside of the tip.
    for side, tag in SIDES:
        path = [surface(side*x, y)+Z*.00012 for x, y in (
            (.0046, 1.636), (.0062, 1.6367), (.008, 1.6372),
            (.010, 1.6377), (.0118, 1.6382))]
        s.wire("Nostril", "mouth", path, [.0007, .0018, .00215, .0018, .0006],
               "head", 8, Y)
    rng = Random(31)
    for i in range(36):
        x = rng.choice((-1, 1))*rng.uniform(.021, .055)
        y = rng.uniform(1.626, 1.665)
        r = rng.uniform(.00028, .00076)
        p = surface(x, y)-Z*r*.21
        s.oval("Freckle", "freckle", p, (r, .85*r, r), "head", 6, 3)
    smile(s)


def smile(s):
    # A shallow smile follows the curve of the bite. The upper teeth
    # stay with the skull. The lower lip follows the jaw.
    steps = 32
    scale = .0265
    axis = [i/steps*2-1 for i in range(steps+1)]

    def opening(t):
        return 1.615+.0022*t*t-.0006*t

    def top(t):
        return opening(t)+.00225*(1-t*t)

    def bottom(t):
        return opening(t)-.00215*(1-t*t)

    def skin(t, dy):
        p = surface(scale*t, opening(t))
        return V((p.x, p.y+dy, p.z))

    def lower(p):
        return p-V((0, .0105, .0026))*smooth(scale, .010, abs(p.x))

    inner, opened = [], []
    for t in axis:
        centre = skin(t, 0)+Z*.00135
        inner.append(centre)
        opened.append((lower(centre)+centre)*.5)
    radii = [(.0020, max(.0004, .00345*(1-t*t))) for t in axis]
    opening_radii = [(d, r+.0056*smooth(1., .42, abs(t)))
                     for t, (d, r) in zip(axis, radii)]
    aperture = sweep(inner, radii, 12, Z)
    gap = sweep(opened, opening_radii, 12, Z)
    s.add("Smile", aperture, "mouth", "head", morph=gap.verts)
    for upper in (True, False):
        path, radii = [], []
        for t in axis:
            k = (1-t*t)**.65
            cupid = .00094*gauss(abs(t)-.224, .155)
            h = (.0026*k+cupid) if upper else .0033*k
            r = (top(t)+h if upper else bottom(t)-h)
            path.append(skin(t, r-opening(t))+Z*(.00085+.0012*k))
            radii.append((.0005+.0025*k, .0004+h))
        s.wire("Upper lip" if upper else "Lower lip",
               "lips" if upper else "rose", path, radii, "head", 12, Z,
               morph=None if upper else lower)
    for side, _ in SIDES:
        x = .00003
        for w in (.0078, .0064, .0051, .0033):
            t = (x+w*.5)/scale*side
            centre = skin(t, .00065+.0009*abs(t))+Z*(.0024-.0011*t*t)
            v = V((1, .17*t, -.43*t)).normalized()
            n = v.cross(Y).normalized()
            s.box("Incisor", "teeth", centre, (w*1.028, .0053-.003*t*t,
                                                .00285), "head", .0012,
                  axes=(v, n.cross(v), n))
            x += w


def eye(s, side):
    s.group = "eyes"
    x = .031*side
    p = surface(x, 1.683)
    s.oval("Eye", "sclera", p-Z*.003,
           (.014, .0048, .004), "head", 14, 8)
    s.oval("Iris", "iris", p+Z*.0017,
           (.0051, .0051, .0011), "head", 14, 6)
    s.oval("Pupil", "pupil", p+Z*.0026,
           (.0026, .0026, .00065), "head")
    s.oval("Catchlight", "eye_light", p+V((.001, .002, .003)),
           (.0008, .0008, .0008), "head")
    brow = [surface(side*u, y) for u, y in (
        (.012, 1.698), (.023, 1.702), (.037, 1.703),
        (.046, 1.703), (.054, 1.701), (.058, 1.699))]
    s.wire("Brow", "hair", brow, [.0015, .0022, .0025, .002, .0012, .0003],
           "head", 7, Y)
    for sign in (-1, 1):
        path = []
        for i in range(13):
            t = i/6-1
            q = p+V((t*.014, sign*.0048*(1-t*t)+side*.001*t,
                     .002-.003*t*t))
            path.append(q)
        s.wire("Eyelid", "eyelash" if sign == 1 else "blush",
               path, .0013, "head", 6, Y)


def ear(s, side):
    s.group = "face"
    p = V((.071*side, 1.643, -.0015))
    s.oval("Outer ear", "blush", p, (.009, .029, .016), "head", 18, 12)
    s.oval("Concha", "skin_shadow", p+X*.007*side,
           (.0026, .018, .009), "head", 14, 8)
    path = [(side*(.078+v*.06), 1.643+v, -.0015+w-.18*v)
            for v, w in [(-.022, .003), (-.018, -.003), (-.008, -.012),
                         (.011, -.015), (.023, -.011), (.028, -.001),
                         (.025, .009), (.014, .013), (.005, .006)]]
    s.wire("Helix", "skin", curve(path, 3), .0036, "head", 8)
    path = [p+V((side*.009, v, w)) for v, w in (
        (-.015, -.004), (-.005, -.006), (.008, -.004), (.013, .003))]
    s.wire("Antihelix", "blush", curve(path), .0026, "head", 7)
    s.oval("Tragus", "skin", p+V((.009*side, -.007, .008)),
           (.0036, .005, .005), "head")
    stud = p+V((.006*side, -.023, .005))
    s.oval("Stud", "silver", stud, (.0026, .0026, .0026), "head")
    if side == -1:
        loop = [stud+V((.001, .007*sin(tau*i/14)-.007,
                       .005*cos(tau*i/14))) for i in range(14)]
        s.wire("Drop earring", "wire", loop, .00077, "head", 6, X, True)
        s.oval("Silver drop", "silver", stud-Y*.017,
               (.0033, .004, .0033), "head")


def glasses(s):
    s.group = "shades"
    for side, _ in SIDES:
        centre = V((side*.03465, 1.685, .1125))
        u = V((1, 0, -side*.214)).normalized()
        n = u.cross(Y).normalized()
        v = (Y+.052*n).normalized()
        n = u.cross(v)
        r = .0269

        def lens(x, y):
            return centre+u*x+v*y+n*(.0032*(1-(x*x+y*y)/(r*r)))

        # Convex blue lenses with a graduated lower reflection.
        # Latitudes follow a shallow arc. The frame hides the joins.
        from gardener_form import paint, swatches
        from shapes import Cage
        blue = swatches("lens_blue", "839fce", "464f92", 8, "plain")
        indigo = swatches("lens_dusk", "444988", "312d55", 9, "plain")
        bands = blue+indigo
        mesh = Cage()
        for j in range(len(bands)+1):
            t = j/len(bands)
            y = -.998+1.996*(t**1.67)
            for i in range(17):
                x = (2*i/16-1)*sqrt(1-y*y)
                arc = (.18*x*x-.175*x)*(1-x*x-y*y)
                mesh.verts.append(lens(r*x, r*(y+arc)))
                if i*j:
                    k = j*17+i
                    mesh.faces.append((k-18, k-17, k, k-1))
        mirror = s.add("Mirror glass", mesh, bands[0], "head")
        for key in bands[1:]:
            if key not in s.paints:
                s.paints[key] = paint(key)
            mirror.data.materials.append(s.paints[key])
        for f in mirror.data.polygons:
            f.material_index = f.index//16
        ring = [lens(r*cos(tau*i/48), r*sin(tau*i/48)) for i in range(48)]
        s.wire("Rolled wire", "wire", ring, .00132, "head", 8, n, True)
        glint = [lens(r*cos(a)*.917, r*sin(a)*.917)+n*.00018
                 for a in (4.11, 4.26, 4.44, 4.61, 4.83, 4.97)]
        s.wire("Blue glint", "glint", glint,
               [.0001, .00035, .00048, .0004, .0003, .0001],
               "head", 5, Y)
        p = lens(side*r, .002)
        s.wire("Hinge bar", "gold", [p, p+u*side*.006,
                                      V((side*.072, 1.687, .101))],
               .00168, "head", 8, Y)
        s.oval("Hinge screw", "screw", p+u*side*.006,
               (.0018, .0022, .0018), "head", 8, 5)
        path = [(side*.072, 1.687, .101), (side*.076, 1.684, .074),
                (side*.078, 1.677, .031), (side*.078, 1.674, .018)]
        s.wire("Temple", "gold", path, .00131, "head", 8, Y)
        path = [path[-1], (side*.078, 1.673, -.004),
                (side*.077, 1.665, -.019), (side*.076, 1.648, -.024)]
        s.wire("Acetate tip", "hair_band", curve(path), .00225, "head", 8)
        s.oval("Nose pad", "bone", (side*.0091, 1.679, .108),
               (.0019, .0046, .003), "head")
        s.wire("Pad arm", "gold", [(side*.009, 1.688, .118),
                                   (side*.009, 1.682, .115),
                                   (side*.009, 1.679, .108)], .001,
               "head", 6)
    path = [(-.009, 1.690, .118), (-.005, 1.693, .119),
            (0, 1.6935, .120), (.005, 1.693, .119), (.009, 1.690, .118)]
    s.wire("Saddle bridge", "wire", curve(path, 3), .00126, "head", 8, Y)


def face(s):
    neck(s)
    portrait(s)
    for side, _ in SIDES:
        eye(s, side)
        ear(s, side)
    glasses(s)
