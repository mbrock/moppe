"""Sample a local, georeferenced height raster in a garden's metric grid."""
from dataclasses import dataclass
from pathlib import Path

import numpy as np
from pyproj import CRS, Proj, Transformer
import rasterio
from rasterio.windows import Window
from scipy import ndimage as ndi


def horizontal(crs):
    # National height models can identify both a projection and a vertical
    # datum, e.g. EPSG:5845. Transform only horizontal coordinates. Orthometric
    # heights stay in their published datum, including on a different grid.
    if crs.is_compound:
        return next(c for c in crs.sub_crs_list if not c.is_vertical)
    return crs


@dataclass(frozen=True)
class Frame:
    crs: CRS
    east: float
    north: float
    height: float

    @classmethod
    def from_spec(cls, cfg):
        crs = horizontal(CRS.from_epsg(cfg['epsg']))
        if (not crs.is_projected or crs.to_epsg() is None or
                any(a.unit_conversion_factor != 1 for a in crs.axis_info)):
            raise ValueError('Use a projected EPSG grid in metres')
        if len(cfg['origin']) != 3 or not np.isfinite(cfg['origin']).all():
            raise ValueError('Expected easting, northing, height in metres')
        return cls(crs, *map(float, cfg['origin']))

    def local(self, point):
        east, north = map(float, point)
        if not np.isfinite([east, north]).all():
            raise ValueError('Expected finite easting and northing')
        return east-self.east, self.north-north

    def location(self):
        lon, lat = Transformer.from_crs(self.crs, 4326, always_xy=True
                                       ).transform(self.east, self.north,
                                                   errcheck=True)
        angle = Proj(self.crs).get_factors(lon, lat).meridian_convergence
        if not np.isfinite([lat, lon, angle]).all() or abs(angle) > 180:
            raise ValueError('Invalid projection at the garden origin')
        return lat, lon, angle

    def pixels(self, src, x, z):
        if not src.crs:
            raise ValueError('Raster has no coordinate reference system')
        crs = horizontal(CRS.from_wkt(src.crs.to_wkt()))
        to_source = Transformer.from_crs(self.crs, crs, always_xy=True)
        east, north = to_source.transform(self.east+x, self.north-z,
                                          errcheck=True)
        # Affine origin is the upper left pixel *corner*. Interpolate at
        # centres, also for rasters with a rotation or negative row step.
        # Affine 2 uses * and Affine 3 uses @. Both expose the same
        # coefficients and need no homogeneous array for a large tile.
        inv = ~src.transform
        col = inv.a*east + inv.b*north + inv.c
        row = inv.d*east + inv.e*north + inv.f
        return row-.5, col-.5

    def sample(self, path, x, z, bands=(1,), metric=False):
        """Read only the needed window. No extrapolation across data gaps."""
        if not Path(path).is_file():
            raise ValueError(f'Expected a local raster at {path}')
        with rasterio.open(path) as src:
            if metric:
                unit = (src.units[0] or '').lower()
                if unit not in ('', 'm', 'metre', 'metres', 'meter', 'meters'):
                    raise ValueError('Supply terrain elevations in metres')
            x, z = np.broadcast_arrays(x, z)
            if not (x.size and np.isfinite(x).all() and np.isfinite(z).all()):
                raise ValueError('Expected finite sample coordinates')
            row, col = self.pixels(src, x.ravel(), z.ravel())
            if not (np.isfinite(row).all() and np.isfinite(col).all()):
                raise ValueError('Invalid transformation to raster pixels')

            def span(axis, size):
                # Discard only sub-micropixel roundoff on exact grid lines.
                axis[:] = np.where(abs(axis-np.rint(axis)) < 1e-6,
                                   np.rint(axis), axis)
                lo, hi = int(np.floor(axis.min())), int(np.ceil(axis.max()))
                if lo < 0 or hi >= size:
                    raise ValueError(f'Grid extends beyond {Path(path).name}')
                axis -= lo
                return lo, hi-lo+1

            top, h = span(row, src.height)
            left, w = span(col, src.width)
            if w*h > 64000000:
                raise ValueError('Crop or resample the source window first')
            window = Window(left, top, w, h)
            for band in bands:
                if band not in src.indexes:
                    raise ValueError(f'Missing band {band} in {Path(path).name}')
                values = src.read(band, window=window, masked=True,
                                  out_dtype='float64')
                valid = ~np.ma.getmaskarray(values) & np.isfinite(values.data)

                def interpolate(data):
                    return ndi.map_coordinates(data, [row, col], order=1)

                if not valid.all():
                    weight = interpolate(valid.astype(float))
                    if weight.min() < 1-1.e-9:
                        raise ValueError(f'Missing samples in {Path(path).name}')
                raw = interpolate(np.where(valid, values.data, 0.))
                result = raw * src.scales[band-1] + src.offsets[band-1]
                if not np.isfinite(result).all():
                    raise ValueError('Non-finite raster values')
                yield result.reshape(x.shape)

    def heights(self, path, x, z):
        values, = self.sample(path, x, z, metric=True)
        return values - self.height
