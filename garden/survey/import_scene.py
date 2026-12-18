"""Compile a private, fixed Kalna study for the standalone planner.

Use a separate scratch directory for each survey and data revision.
A partial import never becomes the site's live geometry.
"""
import argparse
from pathlib import Path
import tempfile

from architecture import architecture
from cover import cover
from land import tiled_land
from places import places
from scan import scan
from source import Site, lidar
from structures import buildings
from trees import canopy, meta


def compile_site(site):
    cloud = lidar(site)
    buildings(site, cloud)
    architecture(site)
    tiled_land(site, cloud)
    meta(site)
    canopy(site, cloud)
    cover(site)
    places(site)
    scan(site)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('config', type=Path)
    parser.add_argument('--output', type=Path, help='new geometry directory')
    args = parser.parse_args()
    site = Site(args.config)
    dest = (args.output or site.out).resolve()
    dest.parent.mkdir(parents=True, exist_ok=True)
    if dest.exists() and any(dest.iterdir()):
        parser.error('Choose an empty --output to keep the current site intact')
    with tempfile.TemporaryDirectory(dir=dest.parent) as tmp:
        site.out = Path(tmp) / 'site'
        site.out.mkdir()
        compile_site(site)
        site.out.replace(dest)
    print(f'Imported {site.name} into {dest}')


if __name__ == '__main__':
    main()
