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
