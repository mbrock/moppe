"""Optional close studies of the garden, built only for a local survey."""
import numpy as np

import pack
from cover import read_grid
from .finishes import atlas
from .geometry import Yard
from . import terrace, slabs, playhouse

STUDIES = {
    'terrace': terrace,
    'playhouse': playhouse,
    'slabs': slabs,
}


def places(site):
    names = site.config.get('places', [])
    if not names:
        return
    if not isinstance(names, list) or len(set(names)) != len(names):
        raise ValueError('Specify each place once')
    for name in names:
        if name not in STUDIES:
            raise ValueError(f'Unknown survey place {name}')
    yard = Yard(read_grid(site.out/'plot.height'))
    for name in names:
        yard.rng = np.random.default_rng(list(STUDIES).index(name)+327)
        STUDIES[name].build(yard)
    # Old playhouse bakes already contain a static digger. The marker
    # enables the moving substitute only on rebaked sites.
    if 'playhouse' in names:
        names = [*names, 'digger']
    yard.write(site.out, names)
    pack.texture(site.out/'places.rgb', atlas())
