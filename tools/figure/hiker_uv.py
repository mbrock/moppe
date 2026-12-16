"""Rest-space UV charts for the articulated hiker, in metres.

The V axis follows the material from the root to the tip of a lock,
or along a seam. A column keeps its U even where the lock tapers so
the fibres bend with its shape. Charts can cross tile boundaries.
"""


def _distance(points, loop=False):
    """Arc lengths at each point, plus the seam for a closed ring."""
    offsets = [0.]
    for a, b in zip(points, points[1:] + points[:int(loop)]):
        offsets.append(offsets[-1] + (b-a).length)
    return offsets


def _cloth(verts, rows, loop=False):
    """Unroll longitudinal rails. Keep the weft fairly square on bends
    by measuring it on every rail and averaging the distances."""
    around = [_distance([verts[k].co for k in row], loop) for row in rows]
    along = [_distance([verts[k].co for k in col]) for col in zip(*rows)]
    u = [sum(col)/len(col) for col in zip(*around)]
    v = [sum(row)/len(row) for row in zip(*along)]
    return u, v


def _map(obj, rows, loop=False):
    """Write connected panels. Only a closed sweep needs split UVs at
    the meridian and at its planar end caps. Do not split the mesh,
    which must keep one smooth normal and one blend weight there.
    """
    mesh = obj.data
    coords = mesh.uv_layers.new(name="film", do_init=False).data
    verts = mesh.vertices
    u, v = _cloth(verts, rows, loop)
    addresses = {k: (i, j) for j, row in enumerate(rows)
                 for i, k in enumerate(row)}
    if len(addresses) != len(verts):
        raise ValueError(f"{obj.name}: incomplete material chart")
    last = len(rows[0])-1
    for face in mesh.polygons:
        at = [addresses[k] for k in face.vertices]
        if loop and all(j == at[0][1] for i, j in at):
            # A flat end cap has no extent along the centreline.
            # Give it its own undistorted island.
            side = face.normal.orthogonal().normalized()
            up = face.normal.cross(side)
            for k, point in zip(face.loop_indices, face.vertices):
                delta = verts[point].co - face.center
                coords[k].uv = delta.dot(side), delta.dot(up)
            continue
        closing = loop and max(i for i, j in at)-min(i for i, j in at) == last
        for k, (i, j) in zip(face.loop_indices, at):
            coords[k].uv = u[-1] if closing and not i else u[i], v[j]


def sweep(obj, sides):
    """The sign records which end of the loft is tied to the root."""
    count = len(obj.data.vertices)
    n = abs(sides)
    if n < 3 or count % n:
        raise ValueError(f"{obj.name}: incomplete rings of {n}")
    rows = [list(range(i, i+n)) for i in range(0, count, n)]
    _map(obj, rows if sides > 0 else rows[::-1], loop=True)


def beard(obj, height):
    """A single chart follows the two cheeks, around the jaw, then
    folds under the chin. The cheek-to-throat meridians are columns.
    """
    count = len(obj.data.vertices)
    _map(obj, [list(range(i, count, height)) for i in range(height)])


def strands(obj):
    """Each tapered strand has two parallel rails and four stations."""
    mesh = obj.data
    coords = mesh.uv_layers.new(name="film", do_init=False).data
    for i in range(0, len(mesh.vertices), 8):
        rows = [[k, k+1] for k in range(i, i+8, 2)]
        u, v = _cloth(mesh.vertices, rows)
        # Phase each ribbon from its actual root. Adjacent wisps
        # should not all start at the same strand of the texture.
        root = mesh.vertices[i].co
        first = 3*(i//8)
        for face in mesh.polygons[first:first+3]:
            for loop, point in zip(face.loop_indices, face.vertices):
                row, side = divmod(point-i, 2)
                coords[loop].uv = u[side]+root.x, v[row]+root.z


def crown(obj, sides=36, pitch=6):
    """Cut the crown on its actual six sewn seams. Unroll each gore from
    its centre out so the grain narrows smoothly towards the top button.
    """
    mesh = obj.data
    coords = mesh.uv_layers.new(name="film", do_init=False).data
    verts = mesh.vertices
    count = len(verts)//sides
    panels = {}

    def row(j, k):
        return j*sides + k % sides

    for first in range(pitch//2, sides, pitch):
        rows = [[row(j, first+k) for k in range(pitch+1)]
                for j in range(count)]
        _, v = _cloth(verts, rows)
        panel = {}
        for j, indices in enumerate(rows):
            u = _distance([verts[k].co for k in indices])
            for i, index in enumerate(indices):
                panel[index] = (u[i]-u[pitch//2], v[j])
        for i in range(pitch):
            panels[(first+i) % sides] = panel
    for face in mesh.polygons:
        columns = {i % sides for i in face.vertices}
        if len(columns) == 2:
            index = next(k for k in columns if (k+1) % sides in columns)
            for loop, point in zip(face.loop_indices, face.vertices):
                coords[loop].uv = panels[index][point]
        else:
            for loop, point in zip(face.loop_indices, face.vertices):
                coords[loop].uv = verts[point].co.xy


def visor(obj, width):
    """Continuous weave from the top of the peak around the edge and
    back to the underside. Flatten the two short hems separately.
    """
    mesh = obj.data
    coords = mesh.uv_layers.new(name="film", do_init=False).data
    verts = mesh.vertices
    count = len(verts)//width
    uv = {}
    for i in range(width):
        indices = [j*width+i for j in range(count)]
        along = _distance([verts[k].co for k in indices])
        for j, k in enumerate(indices):
            p = verts[k].co
            uv[k] = (p.x, along[j])
    for face in mesh.polygons:
        side = len({v % width for v in face.vertices}) == 1
        for loop, point in zip(face.loop_indices, face.vertices):
            p = verts[point].co
            coords[loop].uv = (p.y, p.z) if side else uv[point]


def _rows(verts, rows, bias=.25):
    """Cut each pattern piece with a straight centre line. A little
    variation across rows accommodates taper without bending the weave
    all the way around every pleat and wrinkle in the draped cloth.
    """
    u, v = _cloth(verts, rows)
    for indices, length in zip(rows, v):
        across = _distance([verts[k].co for k in indices])
        for k, x, t in zip(indices, u, across):
            width = (1-bias)*(x-u[-1]*.5) + bias*(t-across[-1]*.5)
            yield k, (width, length)


def _pattern(mesh, index):
    # A crease changes shading. Restore the original numbering here so
    # a continuous piece of cloth stays continuous across the fold.
    verts = [None]*(max(index)+1)
    for k, v in zip(index, mesh.vertices):
        verts[k] = v
    return verts


def _tube(obj, sides, index, seam, pieces):
    mesh = obj.data
    coords = mesh.uv_layers.new(name="film", do_init=False).data
    verts = _pattern(mesh, index)
    if len(verts) % sides or sides % pieces:
        raise ValueError(f"{obj.name}: incomplete pattern")
    pitch = sides//pieces

    def key(i, j):
        return j*sides + (seam+i) % sides

    # Place the seam on the inside of a strap, at the underside of an
    # arm, or on both actual side seams of a shirt. The grain follows
    # the whole course of each strip even as it rolls over a shoulder.
    panels = []
    for first in range(0, sides, pitch):
        rows = [[key(first+i, j) for i in range(pitch+1)]
                for j in range(len(verts)//sides)]
        panels.append([uv for _, uv in _rows(verts, rows)])
    for face in mesh.polygons:
        points = [index[k] for k in face.vertices]
        if len({k//sides for k in points}) == 1:
            side = face.normal.orthogonal().normalized()
            up = face.normal.cross(side)
            for loop, point in zip(face.loop_indices, points):
                p = verts[point].co - face.center
                coords[loop].uv = p.dot(side), p.dot(up)
            continue
        columns = {(k-seam) % sides for k in points}
        start = next(c for c in columns if (c+1) % sides in columns)
        piece, col = divmod(start, pitch)
        for loop, point in zip(face.loop_indices, points):
            end = (point-seam) % sides != start
            offset = (point//sides)*(pitch+1) + col + end
            coords[loop].uv = panels[piece][offset]


def fabric(cage, sides, seam=0, pieces=1):
    """Mark a loft's cutting pattern before baking the Blender mesh."""
    def chart(obj):
        index = getattr(cage, "pattern", range(len(cage.verts)))
        _tube(obj, sides, index, seam, pieces)

    cage.chart = chart
    return cage


def ribbon(obj, closed):
    """Follow stitched rails all the way around a hem or a cuff."""
    mesh = obj.data
    coords = mesh.uv_layers.new(name="film", do_init=False).data
    rows = [list(range(i, i+3)) for i in range(0, len(mesh.vertices), 3)]
    if closed:
        rows.append(rows[0])
    uv = [p for _, p in _rows(mesh.vertices, rows)]
    for face in mesh.polygons:
        closing = closed and max(face.vertices)-min(face.vertices) > 4
        for loop, point in zip(face.loop_indices, face.vertices):
            if closing and point < 3:
                point += len(mesh.vertices)
            coords[loop].uv = uv[point]


def collar(obj, width, border, index):
    """Unfold the standing and turned-over faces of the collar. Give the
    narrow bound edge a single strip running around both lapel tips.
    """
    mesh = obj.data
    coords = mesh.uv_layers.new(name="film", do_init=False).data
    verts = _pattern(mesh, index)
    layer = len(verts)//2
    uv = {}
    for start in (0, layer):
        rows = [list(range(i, i+width))
                for i in range(start, start+layer, width)]
        uv.update(_rows(verts, rows))
    edge = [p for _, p in _rows(verts, [[k, k+layer] for k in border])]
    position = {k: i for i, k in enumerate(border[:-1])}
    for face in mesh.polygons:
        points = [index[k] for k in face.vertices]
        if min(points) < layer <= max(points):
            stations = [position[k % layer] for k in points]
            closing = max(stations)-min(stations) > 1
            for loop, k, row in zip(face.loop_indices, points, stations):
                if not row and closing:
                    row = len(border)-1
                coords[loop].uv = edge[row*2+k//layer]
        else:
            for loop, k in zip(face.loop_indices, points):
                coords[loop].uv = uv[k]



def facets(obj):
    """Flat cut-outs, patches and small fasteners. Align the grain with
    the long edge of each flat face before the bevel is applied.
    """
    mesh = obj.data
    coords = mesh.uv_layers.new(name="film", do_init=False).data
    for face in mesh.polygons:
        pts = [mesh.vertices[k].co for k in face.vertices]
        axis = max((b-a for a, b in zip(pts, pts[1:] + pts[:1])),
                   key=lambda a: a.length_squared).normalized()
        across = face.normal.cross(axis)
        for k, point in zip(face.loop_indices, pts):
            d = point-face.center
            coords[k].uv = d.dot(across), d.dot(axis)
