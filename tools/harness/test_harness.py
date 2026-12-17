#!/usr/bin/env python3
"""Unit and regression tests for tools/harness (100% offline, clean-worktree safe)."""
from __future__ import annotations

import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_hijacks  # noqa: E402
import common  # noqa: E402
import engine_schema as es  # noqa: E402
import lint_repo  # noqa: E402
import log_stats  # noqa: E402


class TestEngineSchemaAndBinaryLayouts(unittest.TestCase):
    def test_parse_shared_with_vanilla_handles_yaml_bools(self):
        self.assertEqual(es.parse_shared_with_vanilla(True), es.SharedWithVanilla.YES)
        self.assertEqual(es.parse_shared_with_vanilla(False), es.SharedWithVanilla.NO)
        self.assertEqual(es.parse_shared_with_vanilla("yes"), es.SharedWithVanilla.YES)
        self.assertEqual(es.parse_shared_with_vanilla("no"), es.SharedWithVanilla.NO)
        self.assertEqual(es.parse_shared_with_vanilla("unknown"), es.SharedWithVanilla.UNKNOWN)
        with self.assertRaises(ValueError):
            es.parse_shared_with_vanilla("maybe")

    def test_check_hijacks_boolean_regression(self):
        # Regression test: PyYAML parses `shared_with_vanilla: yes` as True, not "yes"
        self.assertTrue(check_hijacks.is_shared_with_vanilla(True))
        self.assertTrue(check_hijacks.is_shared_with_vanilla("yes"))
        self.assertFalse(check_hijacks.is_shared_with_vanilla(False))
        self.assertFalse(check_hijacks.is_shared_with_vanilla("no"))
        self.assertFalse(check_hijacks.is_shared_with_vanilla("unknown"))

    def test_ghidra_va(self):
        self.assertEqual(es.ghidra_va(0x0066C4A8), 0x14066C4A8)
        with self.assertRaises(ValueError):
            es.ghidra_va(-1)

    def test_character_param_layout_stride_0x398_preserves_trailer(self):
        L = es.CharacterParamLayout
        self.assertEqual(L.ROW_STRIDE, 920)
        self.assertEqual(L.row_offset(0), 8)
        self.assertEqual(L.row_offset(805), 8 + 805 * 0x398)
        blob = bytearray(L.EXPECTED_TOTAL_BYTES)
        trailer_off = L.HEADER_BYTES + L.ROW_COUNT * L.ROW_STRIDE
        blob[trailer_off:] = bytes((i % 251 for i in range(L.TRAILER_BYTES)))
        new_row = bytes([0x5A] * L.ROW_STRIDE)
        updated = L.write_row(blob, 805, new_row)
        self.assertEqual(L.read_row(updated, 805), new_row)
        self.assertEqual(updated[trailer_off:], bytes(blob[trailer_off:]))
        with self.assertRaises(IndexError):
            L.row_offset(L.ROW_COUNT)
        with self.assertRaises(ValueError):
            L.validate_blob(b"short")

    def test_sec2_hitbox_timing_ghidra_formula(self):
        # When explicit_end == 0xFFFF -> start + duration
        buf = bytearray(es.Sec2HitboxTiming.STRIDE)
        struct.pack_into("<HHH", buf, 0x08, 22, 0xFFFF, 10)
        struct.pack_into("<h", buf, 0xA0, -1)
        t = es.Sec2HitboxTiming.from_bytes(bytes(buf))
        self.assertFalse(t.is_reactive_only())
        self.assertEqual(t.end_frame(), 32)
        self.assertEqual(t.cond_id, -1)

        # When explicit_end != 0xFFFF -> explicit_end directly
        struct.pack_into("<HHH", buf, 0x08, 10, 27, 5)
        t2 = es.Sec2HitboxTiming.from_bytes(bytes(buf))
        self.assertEqual(t2.end_frame(), 27)

        # Reactive-only sentinel 0xFFFF at +0x08
        struct.pack_into("<HHH", buf, 0x08, 0xFFFF, 0xFFFF, 0)
        t3 = es.Sec2HitboxTiming.from_bytes(bytes(buf))
        self.assertTrue(t3.is_reactive_only())

    def test_tmg_hash_and_slot0_lookup(self):
        # Regression test: slot 0 at t3 + 8 (not t3 + 16) must be found!
        cnt = 11
        slots = [(-1, -1)] * cnt
        for mot_id, sub_idx in [(0, 0), (28000, 42), (5200, 7), (5201, 8)]:
            idx = es.tmg_hash_3f5cc0(mot_id) % cnt
            while slots[idx][0] != -1:
                idx = (idx + 1) % cnt
            slots[idx] = (mot_id, sub_idx)
        self.assertEqual(slots[0], (0, 0))  # key 0 hashes to 0 -> slot 0!
        blob = bytearray(struct.pack("<II", cnt, 0))
        for k, v in slots:
            blob.extend(struct.pack("<ii", k, v))
        self.assertEqual(es.lookup_tmg_t3(bytes(blob), 0), 0)
        self.assertEqual(es.lookup_tmg_t3(bytes(blob), 28000), 42)
        self.assertEqual(es.lookup_tmg_t3(bytes(blob), 5200), 7)
        self.assertEqual(es.lookup_tmg_t3(bytes(blob), 5201), 8)
        self.assertIsNone(es.lookup_tmg_t3(bytes(blob), 99999))

    def test_build_tmg_t3_slot0_merge_wraparound_and_stress2000(self):
        # Slot 0 + duplicate-key last-wins + merge onto existing blob
        base = es.build_tmg_t3([(0, 0), (5200, 11), (28000, 99), (5200, 12)])
        cnt_slots, _ = struct.unpack_from("<II", base, 0)
        self.assertGreaterEqual(cnt_slots, 6)
        self.assertEqual(struct.unpack_from("<ii", base, 8), (0, 0))
        self.assertEqual(es.lookup_tmg_t3(base, 0), 0)
        self.assertEqual(es.lookup_tmg_t3(base, 5200), 12)
        merged = es.build_tmg_t3([(5201, 13), (28000, 100)], existing_t3_blob=base)
        self.assertEqual(es.lookup_tmg_t3(merged, 0), 0)
        self.assertEqual(es.lookup_tmg_t3(merged, 5201), 13)
        self.assertEqual(es.lookup_tmg_t3(merged, 28000), 100)

        # Explicit wraparound stress: 2,000 entries -> 100% lookup recall, load factor <= 0.5
        pairs = [(0, 0)] + [(i * 17 + 3, i) for i in range(1, 2000)]
        big = es.build_tmg_t3(pairs)
        big_slots, _ = struct.unpack_from("<II", big, 0)
        self.assertGreaterEqual(big_slots, 4000)
        for k, v in pairs:
            self.assertEqual(es.lookup_tmg_t3(big, k), v)
        self.assertIsNone(es.lookup_tmg_t3(big, 9999999))


class TestLogStatsReusableAPI(unittest.TestCase):
    def test_parse_real_v41_playtest_exact_counts(self):
        real_log = common.ROOT / "logs" / "live_v41_playtest" / "YokaiMorphRevival.log"
        if not real_log.exists():
            self.skipTest("live_v41_playtest log absent")
        res = log_stats.parse_yokai_log(real_log)
        self.assertEqual(res.tags["WATCHDOG"]["count"], 6063)
        self.assertEqual(res.tags["MORPH ENTER"]["count"], 10)
        by_label = {f.label: (f.numerator, f.denominator) for f in res.funnels}
        self.assertEqual(by_label["burst success / cast"], (4, 104))
        self.assertEqual(by_label["ult GS release / cast"], (41, 43))
        self.assertEqual(by_label["ult GS ki-pulse cancel / cast"], (15, 43))
        self.assertTrue(any(s.tag == "WATCHDOG" and s.count == 6063 for s in res.spam))

    def test_midnight_rollover_spam_cadence(self):
        # Regression test for ablation-discovered midnight wraparound bug
        lines = []
        base_sec = 23 * 3600 + 59 * 60 + 50
        for i in range(250):
            total_ms = base_sec * 1000 + i * 200
            total_s, ms = divmod(total_ms, 1000)
            total_s %= 86400
            h, rem = divmod(total_s, 3600)
            m, s = divmod(rem, 60)
            lines.append(f"[{h:02d}:{m:02d}:{s:02d}.{ms:03d}] [WATCHDOG] tick {i}")
        res = log_stats.parse_yokai_log_lines(lines)
        self.assertEqual(len(res.spam), 1)
        self.assertAlmostEqual(res.spam[0].median_interval_s, 0.200, places=3)

    def test_loose_file_loader_found_vs_loaded(self):
        with tempfile.TemporaryDirectory() as td:
            d = Path(td)
            lp = d / "LooseFileLoader.log"
            lp.write_text(
                "[2026-12-08 08:10:28.800][info][1] Found mod asset: 0xDEADBEEF | Type: G1AFile\n"
                "[2026-12-08 08:10:46.881][info][1] Loaded mod asset successfully: 0xCAFEBABE | Type: G1AFile | mods\\A\\0xCAFEBABE.g1a\n"
                "[2026-12-08 08:11:00.221][info][1] Redirect streaming file path: a.fdata -> mods/B/0x11223344.g1ts\n",
                encoding="utf-8",
            )
            mp = d / "manifest.json"
            mp.write_text('{"files":[{"rid":"0xCAFEBABE"},{"rid":"0xDEADBEEF"},{"rid":"0x55667788"}]}', encoding="utf-8")
            out = log_stats.parse_loose_file_loader_log(lp, mp)
            self.assertEqual(out.loaded_ktids, ["0x11223344", "0xCAFEBABE"])
            self.assertEqual(out.found_never_loaded_ktids, ["0x55667788", "0xDEADBEEF"])


class TestYamlAndLintEnforcement(unittest.TestCase):
    def test_dump_yaml_never_emits_aliases(self):
        shared: list[str] = []
        obj = {"a": shared, "b": shared}
        with tempfile.TemporaryDirectory() as td:
            p = Path(td) / "out.yaml"
            common.dump_yaml(obj, p)
            txt = p.read_text(encoding="utf-8")
            self.assertNotIn("&id", txt)
            self.assertNotIn("*id", txt)

    def test_validate_functions_rejects_verified_without_evidence_and_aliases(self):
        bad_yaml = (
            "game_build: 2.0.2.0\n"
            "functions:\n"
            "- name: Foo\n"
            "  rva: '0x00123456'\n"
            "  status: verified\n"
            "  evidence: &id001 []\n"
            "- name: Bar\n"
            "  rva: '0x00123457'\n"
            "  status: imported_unreviewed\n"
            "  evidence: *id001\n"
        )
        with tempfile.TemporaryDirectory() as td:
            p = Path(td) / "functions.yaml"
            p.write_text(bad_yaml, encoding="utf-8")
            _, errs = es.validate_functions_yaml(p)
            joined = "\n".join(errs)
            self.assertIn("YAML alias", joined)
            self.assertIn("requires non-empty evidence", joined)

    def test_validate_hijacks_enforces_ratchets(self):
        bad_hijacks = (
            "meta:\n"
            "  owners:\n"
            "    yokai.arbiter: arbiter\n"
            "    yokai.morph: morph\n"
            "hooks:\n"
            "  - id: H99\n"
            "    owner: yokai.morph\n"
            "    target: Fake\n"
            "    scope: global\n"
            "    scope_verified: true\n"
            "    shared_with_vanilla: yes\n"
            "    risk: high\n"
            "ctx_mutations: []\n"
            "mem_writes: []\n"
            "native_mutating:\n"
            "  fn_fsm_force_change_action:\n"
            "    allowed_owners: [yokai.arbiter, yokai.morph]\n"
            "    risk: high\n"
            "native_readonly: []\n"
            "archive_layers: [skates, uss, yokai]\n"
            "id_reuse:\n"
            "  - id: I99\n"
            "    owner: yokai.morph\n"
            "    what: borrowed\n"
        )
        with tempfile.TemporaryDirectory() as td:
            p = Path(td) / "hijacks.yaml"
            p.write_text(bad_hijacks, encoding="utf-8")
            _, errs = es.validate_hijacks_yaml(p)
            joined = "\n".join(errs)
            self.assertIn("unapproved global-scope hook", joined)
            self.assertIn("requires non-empty verification_evidence", joined)
            self.assertIn("arbiter-exclusive native", joined)
            self.assertIn("archive_layers must be", joined)
            self.assertIn("new vanilla ID borrowing forbidden", joined)

    def test_l01_catches_new_version_dir(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            (root / "proj" / "re_yokai_v5").mkdir(parents=True)
            errs = lint_repo.check_l01_no_new_version_dirs(root)
            self.assertEqual(len(errs), 1)
            self.assertIn("re_yokai_v5", errs[0])

    def test_l10_and_l11_catch_duplicate_regex_and_stale_handoff(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            hdir = root / "tools" / "harness"
            hdir.mkdir(parents=True)
            (hdir / "bad_triage.py").write_text(r'RE_L = re.compile(r"^\[(\d\d:\d\d:\d\d\.\d{3})\]")' + "\n", encoding="utf-8")
            (root / "HANDOFF_FOR_NEXT_AGENT.md").write_text("# stale\n", encoding="utf-8")
            e10 = lint_repo.check_l10_no_duplicate_harness_parsers(root)
            e11 = lint_repo.check_l11_no_stale_handoff_files(root)
            self.assertEqual(len(e10), 1)
            self.assertIn("L10", e10[0])
            self.assertEqual(len(e11), 1)
            self.assertIn("HANDOFF_FOR_NEXT_AGENT.md", e11[0])

    def test_real_engine_db_passes_schema(self):
        _, f_err = es.validate_functions_yaml(common.ENGINE_DB / "functions.yaml")
        _, i_err = es.validate_ids_yaml(common.ENGINE_DB / "ids.yaml")
        _, h_err = es.validate_hijacks_yaml(common.ENGINE_DB / "hijacks.yaml")
        self.assertEqual(f_err, [])
        self.assertEqual(i_err, [])
        self.assertEqual(h_err, [])


if __name__ == "__main__":
    unittest.main()
