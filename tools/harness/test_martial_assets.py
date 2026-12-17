"""Resource-free regression checks for the shared weapon-asset command."""
from contextlib import redirect_stdout, redirect_stderr
import io
import json
from pathlib import Path
import struct
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "research"))
import martial_assets
from nioh_assets import audit, build, emitter, files, mesh, preview, resources, routes, texture, timeline
from nioh_assets.emitter import tests as emitter_tests
from nioh_assets.mesh import tests as mesh_tests
from nioh_assets.motion import tests as motion_tests
from nioh_assets.kids import Kids


def load_tests(loader, tests, pattern):
    for module in (emitter_tests, mesh_tests, motion_tests):
        tests.addTests(loader.loadTestsFromModule(module))
    return tests


def event_record(raw=90, serial=0):
    record = bytearray(140)
    struct.pack_into("<I", record, 0, raw)
    struct.pack_into("<4fI", record, 28, 1, 1, 1, 1, 22)
    struct.pack_into("<IH", record, 120, 0xFFFFFFFF, serial)
    return bytes(record)


def motion_data(events, stamps):
    begin = 40 + 12 * len(stamps)
    end = begin + len(events) * 140
    return (struct.pack("<10I", 1, len(stamps), 40, begin, *([end] * 6))
            + b"".join(struct.pack("<III", *v) for v in stamps) + b"".join(events))


def fx_db():
    rec = motion_tests.record
    one = 0x3F800000
    return Kids(motion_tests.kids(
        rec(10, 0x11A85121, (0xE1773A02, [11], 5)),
        rec(11, timeline.FX, (timeline.EFFECT, [42], 5),
            (0x71DD9B9A, [11], 5), (0x3807D594, [22], 4), (0x7867BF0E, [], 5),
            (0xB68C798F, [0, 0, 0], 8), (0x9A6003BE, [0, 0, 0, one], 8),
            (0xB278F6D6, [one] * 3, 8), (timeline.TIMES, [one, 0x40000000], 8),
            (timeline.TYPES, [0xCC6674FE, 0x2F1A65], 5))))


class TimelineTests(unittest.TestCase):
    def test_hash_table_rejected_even_with_intact_bytes(self):
        data = bytearray(128)
        struct.pack_into("<8s10I", data, 0, b"TMG_PACK", 0x01010000, 48, 128, 1, 1, 0, 48, 52, 56, 0)
        struct.pack_into("<4I6i", data, 48, 88, 40, 3, 0, 1, 0, -1, -1, -1, -1)
        self.assertEqual(timeline.pack(data)[1], bytes(40))
        data[64:80] = data[72:80] + data[64:72]
        with self.assertRaisesRegex(ValueError, "哈希"):
            timeline.pack(data)

    def test_order_and_serial_control_same_frame_replacement(self):
        stamps = [(1, 0, 0), (3, 0, 1), (3, 1, 0), (5, 1, 1)]
        def replay(serial=0):
            return timeline.decode(motion_data([event_record(), event_record(serial=serial)], stamps))
        self.assertEqual(replay()["collisions"], [dict(frame=3, raw=90, serial=0, stop=0, new=1)])
        self.assertFalse(replay(1)["collisions"])
        stamps[1:3] = reversed(stamps[1:3])
        self.assertFalse(replay()["collisions"])

    def test_effect_key_frames_and_transform_must_match_kids(self):
        db = fx_db()
        info = timeline.decode(motion_data([event_record()], [(1, 0, 0), (2, 1, 0)]))
        table = {90: (100, 42, 0)}
        self.assertEqual(timeline.compare(info, db, 10, table), [])
        info["effects"][0]["times"][0] += 1
        info["effects"][0]["scale"][1] = 2.
        issues = timeline.compare(info, db, 10, {90: (100, 43, 0)})
        self.assertEqual(set(issues[0]["fields"]), {"times", "effect", "scale"})

    def test_out_of_range_mark_or_backward_time(self):
        for stamps in ([(0, 0, 1)], [(5, 0, 0), (4, 1, 0)], [(4, 20, 0)]):
            with self.assertRaises(ValueError):
                timeline.decode(motion_data([event_record()], stamps))

    def test_missing_scene_is_an_error_despite_existing_preload(self):
        rec = motion_tests.record
        master = Kids(motion_tests.kids(rec(42, 0xEC5647E9, (0x96D20025, [7], 5))))
        table = {90: (100, 42, 0)}
        for visible in (False, True):
            scene = motion_tests.kids(rec(100 if visible else 101, 0xE736B039,
                                         (timeline.EFFECT, [42], 5)))
            pkg = SimpleNamespace(read=lambda rid, kind: scene)
            errors = []
            seen, _ = routes.inspect(pkg, master, table, {90}, {}, errors, [])
            self.assertEqual(seen[90]["preload"], "0x0000002A")
            self.assertEqual([e["code"] for e in errors], [] if visible else ["scene_binding"])

    def test_carry_requires_both_start_ids(self):
        times = {m: {"effects": [dict(raw=4, oid=m+20, kinds=[0])]} for m in (1, 2)}
        times[3] = {"effects": [dict(raw=4, carry=4, links=[22, 21], kinds=[1])]}
        errors = []
        audit.check_carry(times, {4: {"3": [1, 2]}}, errors)
        self.assertFalse(errors)
        times[3]["effects"][0]["links"].pop()
        audit.check_carry(times, {4: {"3": [1, 2]}}, errors)
        self.assertEqual(errors[0]["code"], "carry_sources")

    def test_contact_intervals_use_running_count_across_all_rows(self):
        row = SimpleNamespace(action_code=10, motion_id=20, owner_skill_id=7, raw=bytes(256))
        section = bytearray(192)
        struct.pack_into("<HHH", section, 8, 9, 0xFFFF, 5)
        table = SimpleNamespace(sections=[bytes(8) + struct.pack("<HH", 1, 192), None, section],
                                actions=[row, row], state_lists=[[[0]], [[0]]])
        errors = []
        rows, summary = audit.contacts(table, [20], errors)
        self.assertEqual(summary["out_of_range"], 1)
        self.assertEqual(rows[20][0]["hits"], [[9, 14]])
        self.assertEqual(rows[20][1]["hits"], [])
        self.assertEqual([e["code"] for e in errors], ["contact_range", "contact_total"])


class OfflineAssetTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)

    def test_existing_or_live_output_rejected(self):
        path = self.root / "offline.bin"
        files.write_new(path, b"old")
        with self.assertRaises(FileExistsError):
            files.write_new(path, b"new")
        self.assertEqual(path.read_bytes(), b"old")
        (self.root / "Nioh3.exe").touch()
        with self.assertRaises(ValueError):
            files.write_new(self.root / "mods" / "asset", b"new")
        self.assertFalse((self.root / "mods").exists())

    def test_partial_package_borrows_only_named_missing_streams(self):
        base = self.root / "stock"
        base.mkdir()
        for folder in (self.root, base):
            (folder / "root.rdx").write_bytes(struct.pack("<hhI", 7, 0, 0xDADA))
        name = "0x0000dada.fdata"
        (base / name).write_bytes(b"old")
        record = SimpleNamespace(resource_id=44, type_id=70, location=struct.pack("<HIIHB", 0x401, 0, 3, 7, 0))
        def read(root, entry, limit):
            self.assertIs(entry, record)
            raw = (root / name).read_bytes()
            if raw == b"bad":
                raise ValueError("损坏")
            return raw, {}
        stub = SimpleNamespace(rdb_entries=lambda f: [record], read_host_asset=read)
        with patch.object(resources, "load_tool", return_value=stub):
            with self.assertRaises(FileNotFoundError):
                resources.Package(self.root, codec=self.root, base=base).read(44)
            pkg = resources.Package(self.root, codec=self.root, base=base, streams=[7])
            self.assertEqual(pkg.read(44), b"old")
            self.assertTrue(pkg.sources[files.hx(44)]["external"])
            (self.root / name).write_bytes(b"bad")
            with self.assertRaisesRegex(ValueError, "损坏"):
                pkg.read(44)
            (base / "root.rdx").write_bytes(bytes(8))
            with self.assertRaisesRegex(ValueError, "root.rdx"):
                resources.Package(self.root, codec=self.root, base=base, streams=[7])

    def test_equal_size_side_table_and_bad_slots(self):
        data = b"".join(struct.pack("<II", i, 44) for i in range(10))
        compressed = zlib.compress(data)
        block = (struct.pack("<I", len(compressed)) + compressed).ljust(len(data), b"\0")
        for raw in (data, block):
            self.assertEqual(resources.texture_slots(raw), [44] * 10)
        for raw in (block[:-1] + b"!", data[:8] * 2, data[:-1]):
            with self.assertRaises(ValueError):
                resources.texture_slots(raw)

    def test_registry_duplicates_and_counts(self):
        row = struct.pack("<4I", 9, 10, 11, 12) + bytes(88)
        header = struct.pack("<II", 0, 1)
        self.assertEqual(timeline.effect_table(header + row), {9: (10, 11, 12)})
        with self.assertRaises(ValueError):
            timeline.effect_table(header + row * 2)
        with self.assertRaises(ValueError):
            timeline.effect_table(struct.pack("<II", 0, 2) + row * 2)

    def test_external_texture_map_keeps_ambiguity(self):
        path = self.root / "mapping.json"
        matches = [dict(g1m_hash="0x1C", ktid_hashes=i) for i in ("0x1", "0x2")]
        path.write_text(json.dumps(dict(mappings=matches)))
        self.assertEqual(texture.lookup(path, 28)["matches"], matches)
        self.assertFalse(texture.lookup(path, 27)["ok"])

    def test_reference_model_resolves_slot_object_to_texture_file(self):
        rec = motion_tests.record
        lib = self.root / "common.kidsobjdb"
        lib.write_bytes(motion_tests.kids(
            rec(1, 0xD40B3C8F, (0x8AB68B3F, [8], 5), (0xF92C5190, [2], 5)),
            rec(2, 0x3059B9C3, (0x7A1E1EF8, [9], 5)),
            rec(3, 0xFF7DBFD4, (0x6C7321D2, [10], 5))))
        data = {(8, 0x563BDEF1): struct.pack("<8sI12x", b"_M1G9300", 24),
                (9, 0x8E39AA37): struct.pack("<II", 0, 3),
                (10, 0xAD57EBBA): struct.pack("<8sIIII8x", b"GT1G6600", 32, 28, 1, 10)}
        pkg = SimpleNamespace(read=lambda rid, kind: data[rid, kind])
        db = self.root / "mapping.json"
        for expected, matches in (("0x0000000A", True), ("0x00000003", False)):
            db.write_text(json.dumps({"mappings": [{"g1m_hash": "0x08", "ktid_hashes": "0x09",
                                                   "g1t_hashes": {"0": expected}}]}))
            found = routes.model_reference(pkg, lib, 1, db)
            self.assertEqual(found["matches_database"], matches)
            self.assertEqual(found["textures"][0]["g1t"], "0x0000000A")

    def test_reference_controls_reject_empty_or_ambiguous_pairs(self):
        path = self.root / "check.json"
        example = Path(martial_assets.__file__).parent / "nioh_assets/examples/katana.json"
        spec = json.loads(example.read_bytes())
        spec["controls"]["like"] = []
        path.write_text(json.dumps(spec))
        with self.assertRaisesRegex(ValueError, "controls"):
            audit.read_spec(path)
        spec["controls"]["like"] = ["6FA0=62F7", "6FA0=6311"]
        path.write_text(json.dumps(spec))
        src = audit.read_spec(path)
        donor = SimpleNamespace(blob=b"baseline")
        with patch("check_martial_art.read_table", return_value=donor):
            with self.assertRaisesRegex(ValueError, "重复指定"):
                audit.check_controls(None, 404, src["controls"])

    def test_authoring_rebinds_after_storage_precision(self):
        template = emitter_tests.fixture()
        sample = json.loads(mesh_tests.SAMPLE.read_bytes())
        sample["meshes"][0]["vertices"][2]["position"][1] = 1.0123
        blob, layers = build.compose(template, sample, {100: dict(index=0, power=18)})
        layer = emitter.summary(layers[100])
        self.assertEqual(layer["bounds"], mesh.summary(blob)["meshes"][0]["bounds"])
        self.assertNotEqual(layer["bounds"][1], 1.0123)
        self.assertEqual(layer["power"], 18)
        with self.assertRaisesRegex(ValueError, "子网格"):
            build.compose(template, sample, {100: dict(index=0), 101: dict(index=1)})

    def test_viewer_must_agree_on_selected_mesh_and_draws(self):
        model = mesh.summary(mesh.encode(json.loads(mesh_tests.SAMPLE.read_bytes())))
        text = "c0/e0/m0: models 0, tex 0\n#0 2 tris · buf 0 v0+4"
        layer = {"index": 0, "slot": 0}
        self.assertEqual(preview.verify_draws(text, model, layer), [2])
        for bad in (text.replace("2 tris", "3 tris"), text.replace("tex 0", "tex 1"), ""):
            with self.assertRaises(ValueError):
                preview.verify_draws(bad, model, layer)

    def test_cli_writes_new_results_only_and_rejects_bad_specs(self):
        output = self.root / "file.g1em"
        args = ["mesh", "import", str(mesh_tests.SAMPLE), str(output)]
        with redirect_stdout(io.StringIO()), redirect_stderr(io.StringIO()):
            self.assertEqual(martial_assets.main(args), 0)
            self.assertEqual(martial_assets.main(args), 2)
            self.assertEqual(martial_assets.main(["audit", str(mesh_tests.SAMPLE)]), 2)
            self.assertEqual(martial_assets.main(["mesh", "inspect", str(output)]), 0)

    def test_malformed_master_and_missing_property(self):
        with self.assertRaises(ValueError):
            Kids(motion_tests.MASTER[:-1])
        with self.assertRaises(ValueError):
            Kids(motion_tests.MASTER).one(23, 100000)


if __name__ == "__main__":
    unittest.main()
