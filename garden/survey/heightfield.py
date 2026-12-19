"""Common ground samples for the garden and its surroundings."""
import numpy as np
from scipy import ndimage as ndi


class Grid:
    """Samples are at x,z + integer multiples of spacing, including endpoints."""
    def __init__(self, data, x, z, spacing):
        self.data, self.x, self.z, self.spacing = data, x, z, spacing

    def __call__(self, x, z, order=1):
        col, row = np.broadcast_arrays((x-self.x)/self.spacing,
                                        (z-self.z)/self.spacing)
        v = ndi.map_coordinates(self.data, [row.ravel(), col.ravel()],
                                order=order, mode='nearest')
        return v.reshape(row.shape)

    def triangle(self, x, z):
        """Column, row and weight of the vertices used by Grid::sample."""
        nz, nx = self.data.shape
        u, v = (x-self.x)/self.spacing, (z-self.z)/self.spacing
        if not (0 <= u <= nx-1 and 0 <= v <= nz-1):
            raise ValueError(f'Outside plot grid at {x}, {z}')
        i, j = min(int(u), nx-2), min(int(v), nz-2)
        u, v = u-i, v-j
        if u+v <= 1:
            return (i, j, 1-u-v), (i+1, j, u), (i, j+1, v)
        return (i+1, j, 1-v), (i, j+1, 1-u), (i+1, j+1, u+v-1)

    def level(self, x, z):
        """Height on the triangles, including the outer row and column."""
        return float(sum(self.data[j, i]*w for i, j, w in self.triangle(x, z)))

    def mesh(self):
        rows, cols = self.data.shape
        return np.meshgrid(self.x+np.arange(cols)*self.spacing,
                           self.z+np.arange(rows)*self.spacing)

    def bounds(self):
        return (self.x, self.z,
                self.x+(self.data.shape[1]-1)*self.spacing,
                self.z+(self.data.shape[0]-1)*self.spacing)

    def join(self, parent):
        """Meet the coarser tile on its exact edges, fading over one cell."""
        x, z = self.mesh()
        a, b, c, d = self.bounds()
        blend = np.minimum.reduce([x-a, c-x, z-b, d-z])
        w = np.clip(1.-blend/parent.spacing, 0., 1.)
        self.data += (parent(x, z)-self.data)*w

    def serialize(self, name):
        with np.errstate(over='ignore'):
            samples = self.data.astype('<f4')
        if not np.all(np.isfinite(samples)):
            raise ValueError(f'Missing samples in {name}')
        with open(name, 'wb') as f:
            np.asarray([self.data.shape[1], self.data.shape[0]], '<u4').tofile(f)
            np.asarray([self.x, self.z, self.spacing], '<f4').tofile(f)
            samples.tofile(f)
