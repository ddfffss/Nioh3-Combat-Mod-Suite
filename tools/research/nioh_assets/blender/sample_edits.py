"""Make small controlled edits inside Blender for the separate check_blender.py runner."""
from pathlib import Path
import sys

import bpy

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from nioh_assets.files import new_path
from nioh_assets.fx_edit.shared import PART


def save(name):
    target = new_path(root / (name + ".blend"))
    bpy.ops.wm.save_as_mainfile(filepath=str(target), compress=True, copy=True)


def open_file(name):
    bpy.ops.wm.open_mainfile(filepath=str(root / (name + ".blend")), load_ui=False, use_scripts=False)
    return next(obj.data for obj in bpy.context.scene.objects if obj[PART] == 0)


if __name__ == "__main__":
    root = Path(sys.argv[sys.argv.index("--") + 1])
    if not bpy.app.background or bpy.data.filepath:
        raise ValueError("请从空白的 Blender 后台环境执行")
    for name in ("ordinary", "streamed"):
        data = open_file(name)
        # Uniform 0.1% X shrink about the local centre. No UV or topology edits.
        xs = [v.co.x for v in data.vertices]
        x = (min(xs) + max(xs)) * 0.5
        for vertex in data.vertices:
            vertex.co.x = x + (vertex.co.x - x) * .999
        data.update()
        save(name + "-points")
    data = open_file("ordinary")
    data.uv_layers.active.uv[0].vector[0] += .125
    save("bad-uv")
    data = open_file("ordinary")
    data.polygons[0].flip()
    save("bad-face")
    data = open_file("streamed")
    data.vertices[0].co.x += 1e5
    save("bad-range")
