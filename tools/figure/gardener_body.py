"""Articulated limbs, feet and gripping hands for the gardener."""

from math import cos, sin, tau

from gardener_form import (SIDES, V, Y, Z, curve, gauss, mix_bones,
                           rings, section, smooth, sweep)


def legs(s, side, tag, *, sportswear=None):
    s.group = "legs"
    thigh, shin, foot = (part+"."+tag for part in ("thigh", "shin", "foot"))

    def weights(p):
        if p.y < .21:
            return mix_bones(foot, shin, smooth(.047, .134, p.y))
        return mix_bones(shin, thigh, smooth(.435, .588, p.y))

    def shape(p, a):
        # Patella above a narrow shin ridge, two distinct calf heads.
        front = max(0, cos(a))
        back = max(0, -cos(a))
        p.z += .013 * gauss(p.y-.508, .036) * front**5
        p.z -= .004 * gauss(p.y-.482, .013) * front**4
        p.z += .005 * gauss(p.y-.533, .021) * front**7
        p.z += .004 * gauss(p.y-.494, .016) * front**11
        p.x += .005 * gauss(p.y-.5, .022) * sin(a)**3
        p.x -= .004 * gauss(p.y-.561, .031) * side
        p.z += .003 * gauss(p.y-.331, .12) * front**14
        p.z -= .006 * gauss(p.y-.363, .068) * back**4
        return p

    limb = [
        (.133, .110, -.004, .031, .040),
        (.205, .111, -.005, .040, .047),
        (.283, .111, -.013, .054, .061),
        (.347, .108, -.016, .061, .067),
        (.386, .106, -.015, .060, .065),
        (.438, .102, -.007, .052, .054),
        (.471, .101, -.001, .052, .052),
        (.491, .101, .001, .054, .052),
        (.515, .100, .003, .056, .055),
        (.540, .099, .004, .058, .059),
        (.572, .095, .002, .062, .067),
        (.643, .097, .002, .071, .079),
        (.719, .098, .001, .081, .087),
        (.814, .099, -.003, .089, .096),
        (.880, .098, -.008, .087, .090)]
    # Mirror the centres only so both meshes retain outward winding.
    strip = [(y, x*side, z, w, d) for y, x, z, w, d in curve(limb)]

    def leg_tone(p):
        a = gauss(abs(p.x)-.100, .046)
        front = smooth(-.015, .048, p.z)
        knee = gauss(p.y-.507, .041)
        inner = smooth(.115, .052, abs(p.x))
        return .39*a*front*knee-.2*inner*gauss(p.y-.66, .16)

    if sportswear:
        sportswear(s, strip, shape, weights, side, tag)
        return
    calf = section(strip, 20, shape, caps=(False, True))
    s.complexion(s.add("Calf and thigh", calf, "skin", weights), leg_tone)
    shorts = [
        (.749, .096*side, .000, .085, .092),
        (.766, .096*side, .000, .088, .096),
        (.818, .094*side, -.003, .092, .098),
        (.894, .085*side, -.003, .101, .105),
        (.966, .079*side, -.003, .088, .096),
        (1.01, .075*side, -.003, .077, .083)]
    s.add("Stretch shorts", section(shorts), "shorts",
          lambda p: mix_bones(thigh, "pelvis", smooth(.786, .96, p.y)))

    s.group = "feet"
    # Bend the station planes from the leg's last horizontal loop to the
    # ball of the foot. A single surface includes heel, arch and instep.
    # Stations are back (later sole) yz, front (later instep) yz, width.
    instep = [
        (.133, -.044, .133, .036, .031),
        (.113, -.044, .112, .038, .031),
        (.097, -.046, .096, .041, .032),
        (.076, -.051, .082, .049, .035),
        (.055, -.054, .075, .059, .034),
        (.033, -.051, .068, .068, .034),
        (.016, -.043, .063, .080, .034),
        (.006, -.028, .060, .092, .034),
        (.003, -.011, .057, .104, .035),
        (.003, .006, .055, .116, .036),
        (.004, .028, .054, .125, .038),
        (.005, .051, .052, .133, .042),
        (.005, .075, .049, .140, .046),
        (.004, .099, .047, .147, .049),
        (.003, .117, .045, .153, .049),
        (.004, .132, .041, .159, .047),
        (.006, .146, .036, .163, .042),
        (.012, .154, .031, .165, .032)]

    def contour(row, a):
        by, bz, fy, fz, width = row
        x = .110*side+sin(a)*width
        t = .5+.5*cos(a)
        y = by+(fy-by)*t
        z = bz+(fz-bz)*t
        boot = smooth(.133, .107, y)
        outer = side*sin(a)
        inner = max(0, -outer)
        bump = gauss(y-.079+.007*outer, .012)
        x += .005*sin(a)**5*gauss(z, .021)*bump
        y += .012*gauss(z-.064, .045)*inner*smooth(.054, .009, y)
        # Tendons over the instep and behind the ankle.
        y += .0013*gauss(z-.093, .05)*max(0, cos(a))**4*cos(a*14)
        z -= .003*gauss(y-.099, .029)*max(0, -cos(a))**7*boot
        x -= .004*side*smooth(.092, .158, z)
        return V((x, max(.003, y), z))

    foot_mesh = rings(curve(instep)[::-1], 20, contour, (True, False))
    for k in range(20):
        foot_mesh.verts[k-20] = calf.verts[k]
    obj = s.add("Heel and instep", foot_mesh, "skin", weights)
    s.complexion(obj, lambda p: .29*gauss(p.y-.021, .023) +
                 .23*gauss(p.y-.079, .02)*gauss(p.z, .025))
    for i, (x, r, length) in enumerate((
            (.072, .0142, .206), (.097, .0105, .205), (.117, .0093, .200),
            (.135, .0084, .191), (.151, .0077, .178))):
        rows = [(0., .84), (.33, 1.), (.62, .83), (.78, .97),
                (.90, .91), (.976, .63), (1., .28)]
        path = [V(((x-.006*(1-t))*side,
                   .003+r+sin(t*3)*.003, .127+(length-.127)*t))
                for t, _ in rows]
        skin = s.wire("Toe", "skin", path, [r*f for t, f in rows],
                      foot, 10)
        s.complexion(skin, lambda p: .25+.24*smooth(.153, .207, p.z))
        s.oval("Toenail", "nail", path[4]+Y*r*.77,
               (r*.64, r*.176, r*.69), foot, 8, 4)


def arms(s, side, tag):
    s.group = "arms"
    upper, fore, hand = (part+"."+tag for part in
                         ("upper_arm", "forearm", "hand"))
    wrist = s.joint(hand)
    rows = [
        (.911, .286, .059, .022, .030),
        (.945, .283, .051, .0225, .029),
        (1.00, .276, .039, .026, .032),
        (1.084, .265, .021, .036, .042),
        (1.131, .260, .012, .0385, .044),
        (1.169, .255, .000, .034, .039),
        (1.205, .250, -.003, .037, .044),
        (1.267, .232, -.005, .042, .049),
        (1.334, .217, -.006, .045, .052),
        (1.385, .202, -.005, .047, .054),
        (1.416, .189, -.003, .041, .047),
        (1.434, .176, -.003, .021, .030)]
    rows = [(y, x*side, z, w, d) for y, x, z, w, d in curve(rows)]

    def weights(p):
        if p.y < 1:
            return mix_bones(hand, fore, smooth(.886, .943, p.y))
        return mix_bones(fore, upper, smooth(1.115, 1.229, p.y))

    arm = section(rows, 20, caps=(False, True))
    arm_mesh = s.add("Arm", arm, "skin", weights)
    s.complexion(arm_mesh, lambda p: .36*gauss(p.y-1.17, .044)
                 *smooth(.033, -.026, p.z))
    if side == -1:
        for i in range(2):
            path = []
            for j in range(24):
                a = tau*j/24
                path.append(wrist+V((.0247*sin(a), .017+.003*i +
                                     .009*sin(a+i*.6), .0312*cos(a)-.003)))
            s.wire("Bracelet", ("gold", "wire")[i], path,
                   .00138 if i == 0 else .00075, weights, 6, Y, True)
        s.oval("Bracelet clasp", "brass", path[20], (.004, .004, .004),
               weights)

    s.group = "grip"

    def local(inward, down, forward):
        return wrist+V((-side*inward, -down, forward+.2*down))

    palm = [(.000, .022, .030), (.019, .022, .034),
            (.045, .022, .043), (.069, .017, .043),
            (.083, .015, .041), (.093, .010, .034),
            (.099, .006, .024)]

    def contour(row, a):
        t, d, w = row
        p = local(-d*side*sin(a), t, w*cos(a)-.06*t)
        p.x += side*.0018*gauss(t-.067, .032)*sin(11*a)*max(0, side*sin(a))
        return p

    grip = rings(curve(palm)[::-1], 20, contour, (True, False))
    for k in range(20):
        grip.verts[k-20] = arm.verts[k]
    palm_mesh = s.add("Palm", grip, "skin", weights)
    s.complexion(palm_mesh, lambda p: .34*gauss(p.y-.835, .029))
    for i, (length, width, offset) in enumerate((
            (.078, .0098, .026), (.086, .0102, .006),
            (.079, .0096, -.014), (.061, .0085, -.032))):
        fan = (.005-.0028*i)
        shape = [(0., 1.), (.28, .99), (.47, .93), (.63, .85),
                 (.77, .87), (.91, .82), (.98, .58), (1., .22)]
        rest, close = [], []
        for t, _ in shape:
            reach = .079+length*t
            rest.append(local(.002+(.027+.005*i)*t**2,
                              reach-.016*t**3, offset+fan*t))
            a = 2.92*t
            r = length*.34
            close.append(local(.003+r*(1-cos(a)), .078+r*sin(a),
                               offset+.002*t))
        radii = [r*width for _, r in shape]
        finger = sweep(rest, radii, 9, Z)
        curled = sweep(close, radii, 9, Z)
        obj = s.add("Finger", finger, "skin", hand, morph=curled.verts)
        s.complexion(obj, lambda p: .25+.15*gauss(p.y-.801, .016))
        def nail(path):
            from shapes import blob
            forward = (path[-2]-path[-4]).normalized()
            normal = Z.cross(forward).normalized()*side
            across = normal.cross(forward)
            centre = path[-3].lerp(path[-4], .23) + normal*(width*.773)
            ellipsoid = blob(V((0, 0, 0)), (.0058, .006, .0014), 8, 4)
            for k, v in enumerate(ellipsoid.verts):
                ellipsoid.verts[k] = (centre+forward*v.x+across*v.y
                                      +normal*v.z)
            return ellipsoid

        s.add("Fingernail", nail(rest), "nail", hand,
              morph=nail(close).verts)
    rows = [(.002, .037, .015), (.008, .050, .029), (.014, .066, .040),
            (.020, .080, .044), (.026, .094, .046),
            (.030, .103, .044), (.031, .107, .042)]
    radii = [.016, .018, .015, .012, .011, .009, .004]
    thumb = sweep([local(*p) for p in rows], radii, 10)
    grip = sweep([local(x*1.12, y, z-.035*(y/.108)**2)
                  for x, y, z in rows], radii, 10)
    s.add("Thumb", thumb, "skin", hand, morph=grip.verts)


def body(s):
    for side, tag in SIDES:
        legs(s, side, tag)
        arms(s, side, tag)
