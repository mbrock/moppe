"""Rebuild the editable gardener from the stock walking armature.

  blender -b --factory-startup --python-exit-code 1 -P tools/figure/gardener.py

The process starts with an empty file. No linked libraries or reference
images are required. The model is in metres with soles at zero.
"""

from argparse import ArgumentParser
from pathlib import Path
import sys

import bpy
from mathutils import Quaternion

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
sys.path.insert(0, str(HERE))

from gardener_body import body
from gardener_clothes import clothes
from gardener_face import face
from gardener_form import Studio
from gardener_hat import hair, hat


def build(path):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.preferences.filepaths.save_version = 0
    s = Studio(ROOT/"models/hiker.blend")
    for layer in (body, clothes, face, hair, hat):
        layer(s)
    for name, collection in s.layers.items():
        vertices = sum(len(o.data.vertices) for o in collection.objects)
        count = len(collection.objects)
        print(f"{name:10}  {count:3} parts {vertices:6} verts")
    bpy.context.view_layer.update()
    bpy.data.batch_remove(ids=[ws for ws in bpy.data.workspaces
                               if ws != bpy.context.workspace])
    bpy.data.orphans_purge(do_recursive=True)
    bpy.data.batch_remove(ids=list(bpy.data.libraries))
    assert not bpy.utils.blend_paths()
    assert not bpy.data.libraries and not bpy.data.texts
    assert not any(i.source == "FILE" for i in bpy.data.images)
    for screen in bpy.data.screens:
        for area in screen.areas:
            if area.type != "VIEW_3D":
                continue
            view = area.spaces.active
            view.overlay.show_overlays = False
            view.shading.color_type = "MATERIAL"
            view.shading.show_cavity = True
            view.region_3d.view_distance = 2.45
            view.region_3d.view_location = (0, 0, .94)
            view.region_3d.view_rotation = Quaternion((.7071, .7071, 0, 0))
            view.region_3d.view_perspective = "ORTHO"
    bpy.ops.wm.save_as_mainfile(filepath=str(path), compress=True)


if __name__ == "__main__":
    cli = ArgumentParser()
    cli.add_argument("--out", type=Path, default=ROOT/"models/gardener.blend")
    flags = sys.argv[sys.argv.index("--")+1:] if "--" in sys.argv else []
    build(cli.parse_args(flags).out.resolve())
