"""Small offline checks for the Blender command. No Blender binaries or game inputs needed."""
from __future__ import annotations

from contextlib import redirect_stderr
import io
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "research"))
import martial_assets
from nioh_assets import blender, mesh, model, texture
from nioh_assets.mesh.tests import SAMPLE


def container(count, *, last=None):
    chunks = [struct.pack("<8sI", b"SM1G2300", 12)]
    segments = b"".join(struct.pack("<III", 0x10001+i if i != count-1 or last is None else last,
                                    12, 0) for i in range(count))
    chunks.append(struct.pack("<8sI4sI6fI", b"GM1G5400", 48+len(segments), b"DX11", 0,
                              0, 0, 0, 1, 1, 1, count) + segments)
    return struct.pack("<8sIIII", b"_M1G9300", 24+sum(map(len, chunks)), 24, 0, 2) + b"".join(chunks)


class ModelTests(unittest.TestCase):
    def test_skeleton_does_not_identify_streaming(self):
        for count, kind in ((9, "G1M"), (22, "G1MS")):
            data = container(count)
            off, payload, detected = model.geometry(data)
            self.assertEqual((off, detected, payload), (36, kind, data[36:]))

    def test_bad_sections_do_not_fall_back_to_ordinary(self):
        for blob in (container(22, last=0x10009), container(10), container(9)[:-1],
                     container(9).replace(b"DX11", b"TEST")):
            with self.assertRaises(ValueError):
                model.geometry(blob)

    def test_triangle_references_are_collapsed_only_for_display(self):
        self.assertEqual(model._faces([2, 1, 0, 0, 2, 1, 0, 1, 2, 1, 2, 3], 4),
                         [[2, 1, 0], [1, 2, 3]])
        for ids in ([0, 1], [1, 2, 3], [0, 0, 1], [-1, 2, 0]):
            with self.assertRaises(ValueError):
                model._faces(ids, 3)

    def test_moving_a_point_cannot_collapse_or_invert_a_face(self):
        positions = [(0, 0, 0), (1, 0, 0), (0, 1, 0)]
        for y in (0, -1):
            with self.assertRaisesRegex(ValueError, "退化或反向"):
                model._check_changed_faces(positions, [*positions[:2], (0, y, 0)], [(0, 1, 2)])
        model._check_changed_faces(positions, [*positions[:2], (0, .6, .1)], [(0, 1, 2)])

    def test_quantization_overflow_rejected_before_upstream_clamp(self):
        src = model.Model.__new__(model.Model)
        src.streamed = True
        src.quant = {"data": [{"center": (0, 0, 0), "radius": 4}]}
        with self.assertRaisesRegex(ValueError, "量化范围"):
            src._pack([[4.1, 1., 1.]])

    def test_buffer_cannot_cross_the_section_boundary(self):
        with self.assertRaisesRegex(ValueError, "边界"):
            model._check_region(dict(offset=100, size=48, type="VERTEX_BUFFERS"),
                                dict(offset=120, count=1, stride=32))

    def test_uv_span_and_point_samples_are_different(self):
        # A 2 by 2, 32-bit RGBA DDS. UV 1 and 0 target the same address with repeat wrapping.
        header = struct.pack("<4s7I44x8I5I", b"DDS ", 124, 0x100F, 2, 2, 8, 0, 0,
                             32, 0x41, 0, 32, 0xff, 0xff00, 0xff0000, 0xff000000, 0x1000, 0, 0, 0, 0)
        data = mesh.encode(json.loads(SAMPLE.read_bytes()))
        layer = texture.uv_windows(data, header+bytes(range(16)))["layers"][0]
        self.assertEqual(layer["span_texels"], [2., 2.])
        self.assertEqual((layer["unique_addresses"], layer["unique_values"]), (1, 1))
        self.assertEqual(layer["channel_min"], [0, 1, 2, 3])


class BlenderCliTests(unittest.TestCase):
    def test_bad_target_or_unsupported_source_never_spawns_blender(self):
        with tempfile.TemporaryDirectory() as work, patch.object(blender, "invoke") as worker:
            root = Path(work)
            bad = root / "bad.g1em"
            bad.write_bytes(b"other")
            for name in ("bad.g1em", "work.blend"):
                with redirect_stderr(io.StringIO()):
                    code = martial_assets.main(["blender", "export", str(bad), "--out", str(root/name),
                                                "--blender", sys.executable])
                self.assertEqual(code, 2)
            self.assertEqual(bad.read_bytes(), b"other")
            self.assertFalse((root / "work.blend").exists())
            worker.assert_not_called()

    def test_read_only_game_path_and_failure_without_an_output(self):
        with tempfile.TemporaryDirectory() as work, patch.object(blender, "invoke") as worker:
            root = Path(work)
            source = root / "work.blend"
            source.write_bytes(b"untouched")
            game = root / "game"
            game.mkdir()
            (game / "Nioh3.exe").touch()
            worker.side_effect = ValueError("测试错误")
            for directory in (game, root):
                target = directory / "new.g1em"
                with redirect_stderr(io.StringIO()):
                    rc = martial_assets.main(["blender", "new", str(source), "--object", "A",
                                              "--out", str(target), "--blender", sys.executable])
                self.assertEqual(rc, 2)
                self.assertFalse(target.exists())
            self.assertEqual(worker.call_count, 1)
            self.assertEqual(source.read_bytes(), b"untouched")

    def test_worker_launch_and_error_reason(self):
        with tempfile.TemporaryDirectory() as work, patch("subprocess.run") as run:
            tmp = Path(work)
            run.return_value.returncode = 1
            run.return_value.stdout = "ValueError: 网格错误\nError: script failed\n"
            with self.assertRaisesRegex(ValueError, "网格错误"):
                blender.invoke(Path("blender"), tmp/"worker.py", [tmp], tmp)
            args, kwargs = run.call_args
            for flag in ("--background", "--offline-mode", "--factory-startup", "--disable-autoexec"):
                self.assertIn(flag, args[0])
            self.assertEqual(kwargs["env"]["BLENDER_USER_RESOURCES"], str(tmp / "profile"))


if __name__ == "__main__":
    unittest.main()
