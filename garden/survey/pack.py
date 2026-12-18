"""Array storage shared with garden/survey.cc. All streams are little endian."""
import numpy as np


def mesh(path, xyz, indices, norms, rgb=None, uv=None):
    """Metres relative to the survey origin, colour in display space."""
    xyz = np.asarray(xyz).reshape(-1, 3)
    indices = np.asarray(indices).reshape(-1)
    if not len(indices) or len(indices) % 3 or indices.max() >= len(xyz):
        raise ValueError(f'Bad triangle index in {path.name}')
    v = np.empty(len(xyz), dtype=[('xyz', '<f4', 3), ('n', '<f4', 3),
                                  ('uv', '<f4', 2), ('rgba', 'u1', 4)])
    v['xyz'] = xyz
    v['n'] = np.asarray(norms).reshape(-1, 3)
    v['uv'] = 0 if uv is None else np.asarray(uv).reshape(-1, 2)
    if not all(np.isfinite(v[k]).all() for k in ('xyz', 'n', 'uv')):
        raise ValueError(f'Non-finite vertex in {path.name}')
    v['rgba'] = 255
    if rgb is not None:
        v['rgba'][:, :3] = np.clip(np.asarray(rgb).reshape(-1, 3), 0, 255)
    with path.open('wb') as f:
        np.asarray([len(xyz), len(indices)], '<u4').tofile(f)
        v.tofile(f)
        indices.astype('<u4').tofile(f)
    print(path.name, len(xyz), 'vertices,', len(indices)//3, 'triangles')


def texture(path, pixels):
    h, w, c = pixels.shape
    assert c == 3 and pixels.dtype == np.uint8
    with path.open('wb') as f:
        np.asarray([w, h], '<u4').tofile(f)
        pixels.tofile(f)


def triangle_soup(path, tri, rgb=None, uv=None, normals=None):
    tri = np.asarray(tri, dtype='f4').reshape(-1, 3, 3)
    n = np.cross(tri[:, 1]-tri[:, 0], tri[:, 2]-tri[:, 0])
    area = np.linalg.norm(n, axis=1)
    valid = area > .000001
    if normals is None:
        normals = n / np.maximum(area[:, None], 1e-10)
    norm = (normals[valid] if normals.ndim == 3 else
            np.repeat(normals[valid], 3, axis=0))
    if rgb is not None:
        rgb = rgb[valid] if rgb.ndim == 3 else np.repeat(rgb[valid], 3, axis=0)
    if uv is not None:
        uv = uv[valid]
    mesh(path, tri[valid], np.arange(3*valid.sum()), norm, rgb, uv)
