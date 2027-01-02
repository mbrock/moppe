"""Read the shipped Arrow palettes and their generated C++ assembly ranges."""
import csv
from pathlib import Path
import re
import sys

import pyarrow as pa
import pyarrow.compute as pc


root = Path(__file__).resolve().parents[2]
bundles = root / 'data/models'
models = {p.stem for p in (root / 'models').glob('*.blend')}
if models != {p.name for p in bundles.iterdir() if p.is_dir()}:
    raise SystemExit('Blender sources and exported bundles differ')

out = csv.writer(sys.stdout)
slots = tagged = detailed = triangles = 0
for model in sorted(models):
    folder = bundles / model
    header, = (root / 'moppe').glob(f'*/{model}_model.hh')
    source = header.read_text()
    tags = re.findall(r'SurfaceDetail::(\w+)', source)
    names = {int(i): name for name, i in re.findall(
        r'unsigned paint_(\w+)\s*=\s*(\d+)', source)}
    if named := re.search(r'palette_names\s*\{([^}]+)', source):
        names = dict(enumerate(re.findall(r'"([^"]+)"', named[1])))

    def read(table):
        with pa.ipc.open_stream(str(folder / f'{table}.arrows')) as stream:
            data = stream.read_all()
        return data.rename_columns([c.split('::')[-1] for c in data.column_names])

    palette = read('paints')
    ids = read('triangles')['paint_index']
    vertices = read('vertices')
    ao = vertices['ambient_occlusion']
    if not slots:
        columns = palette.column_names
        out.writerow(['model', 'slot', 'named_paint', 'export_tag', 'triangles',
                      'assemblies', 'model_film', 'model_normals', 'model_AO',
                      *columns])
    if palette.column_names != columns or (tags and len(tags) != len(palette)):
        raise ValueError(f'{model}: check palette schema or tag count')
    if pc.max(ids).as_py() >= len(palette):
        raise ValueError(f'{model}: invalid paint index')
    parts = [[] for _ in range(len(palette))]
    # The skinned body and its removable pieces can overlap. Count triangles
    # from the bundle once, independent of the named views onto that array.
    for name, start, size in re.findall(
            rf'Mesh\s+(\w+)\s*\{{\s*"{model}",\s*\d+u,\s*\d+u,\s*'
            r'(\d+)u,\s*(\d+)u,', source):
        for index in pc.unique(ids.slice(int(start), int(size))).to_pylist():
            parts[index].append(name)
    counts = {v['values']: v['counts'] for v in pc.value_counts(ids).to_pylist()}
    if any(not parts[i] for i in counts):
        raise ValueError(f'{model}: missing assembly ranges')
    normals = 'vertex_normal' in vertices.column_names
    visibility = 'varying' if pc.min(ao).as_py() != pc.max(ao).as_py() else 'constant'
    for index, paint in enumerate(palette.to_pylist()):
        tag = tags[index] if tags else 'Plain'
        out.writerow([model, index, names.get(index, ''), tag, counts.get(index, 0),
                      ' '.join(parts[index]), (folder / 'film.arrows').exists(),
                      normals, visibility, *paint.values()])
        tagged += tag != 'Plain'
    detailed += bool(tags)
    slots += len(palette)
    triangles += len(ids)
print(f'{len(models)} models, {triangles:,} stored triangles, '
      f'{tagged}/{slots} tagged slots across {detailed} palettes', file=sys.stderr)
