"""Import an optional, registered Polycam OBJ as a dated reference layer."""
import sys
from pathlib import Path

import numpy as np
from PIL import Image
from scipy.spatial.transform import Rotation

import pack
from source import Site


def read_mesh(path):
    """The phone export shares its indices and splits at texture seams."""
    vertices, uv, normals, faces = [], [], [], []
    for line in path.open():
        row = line.split()
        if not row:
            continue
        if row[0] == 'v':
            vertices.append(row[1:4])
        elif row[0] == 'vn':
            normals.append(row[1:4])
        elif row[0] == 'vt':
            uv.append(row[1:3])
        elif row[0] == 'f':
            if len(row) != 4:
                raise ValueError('Expected triangulated Polycam OBJ')
            faces.append([part.split('/') for part in row[1:]])
    indices = np.asarray(faces, dtype=np.int32)-1
    if (indices.min() < 0 or not (indices == indices[:, :, :1]).all()
            or len(vertices) != len(uv) or len(uv) != len(normals)):
        raise ValueError('Expected one UV and one normal per vertex')
    return (np.asarray(vertices, float), np.asarray(normals, float),
            np.asarray(uv, float), indices[:, :, 0])


def scan(site):
    cfg = site.config.get('scan')
    if not cfg:
        return
    path = site.scratch / cfg['mesh']
    v, n, uv, f = read_mesh(path)
    # A rigid fit, in metres. Scan-local x points roughly north.
    rot = Rotation.from_rotvec(cfg['rotation_vector']).as_matrix()
    if not np.isclose(np.linalg.det(rot), 1.):
        raise ValueError('Invalid scan registration')
    v = v @ rot.T + np.asarray(cfg['offset'])
    n = n @ rot.T
    uv[:, 1] = 1 - uv[:, 1]
    pack.mesh(site.out / 'scan.mesh', v, f, n, uv=uv)
    with Image.open(site.scratch / cfg['texture']) as tex:
        tex.thumbnail((4096, 4096), Image.Resampling.LANCZOS)
        pack.texture(site.out / 'scan.rgb', np.asarray(tex.convert('RGB')))
    with (site.out / 'scan.txt').open('w') as stream:
        print(cfg['date'], file=stream)
        print(*cfg['focus'], file=stream)


if __name__ == '__main__':
    scan(Site(sys.argv[1]))
