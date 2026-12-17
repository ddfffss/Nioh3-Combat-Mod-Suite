"""Check the release inputs against the local cross-generation reports.

Only reads JSON. The reports describe the locally supplied game data and
are intentionally excluded from the player package.
"""
from collections import Counter
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
DATA = ROOT / "dist/diagnostics"
RELEASE = ROOT / "tools/release/combat"


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def check(ok, label):
    if not ok:
        raise ValueError(f"Evidence differs: {label}")


def compare_actions():
    combo = read(DATA / "combo-studies/combo_windows.json")
    rows = []
    for c in combo["patch_candidates"]:
        rules = [[r["index"], r["sha256"]] for r in c["n3_rules"] if r["phase"] == 2]
        rows.append(dict(weapon=c["wid"], state=c["state"], action=c["action"],
                         motion=c["motion"], slot=c["slot"], start=c["original_start"],
                         execute=c["original_buffer_end"], earlier=c["new_start"],
                         nioh2=[c["n2_entry"], c["n2_state"]], rules=rules))
    check(rows == read(RELEASE / "combo_sources.json"), "combo_sources.json")
    lead = [r["start"] - r["earlier"] for r in rows]
    check(len(rows) == 23 and sum(len(r["rules"]) for r in rows) == 42 and
          (min(lead), max(lead)) == (3, 20), "combo scope")
    for game, expected in (("n2_recoil", 25), ("n3_recoil", 31)):
        states = combo[game]
        check(len(states) == expected and all(r["gates"] == [20, 20] for r in states), game)
    follow = [r for s in combo["n3_recoil"] for r in s.get("follow", [])]
    check(len(follow) == 44 and all(r["n2_gates"] == r["n3_gates"] for r in follow), "recovery")

    stance = read(DATA / "guard-studies/guard_sources.json")
    selected = {}
    counts = Counter()
    for wid, weapon in stance["weapons"].items():
        for i in weapon["eligible_states"]:
            action, motion, start, owner, refs = weapon["states"][str(i)]
            check(owner is None and refs, f"skill ownership or missing recoil rule {wid}/{i}")
            selected.setdefault(wid, []).append([i, int(action, 16), motion, start, refs])
            counts[start] += 1
    check(counts == {0: 22, 1: 58, 2: 42, 4: 244}, "stance sources")
    check(selected == read(RELEASE / "stance_sources.json"), "stance_sources.json")
    print("23 combo states, 42 early routes, 366 stance sources. All 56 recovery gates and 44 pairs match.")


def compare_visuals():
    n2 = read(DATA / "n2-effects/nioh2.json")
    pairs = read(DATA / "n2-effects/comparison.json")
    n3 = read(DATA / "effects-map/catalog.json")
    files = read(RELEASE / "visual/visual.json")["files"]
    check(len(files) == 3, "unexpected G1E assets")
    def timed_cues(row):
        return row["motion"], [(c["char_effect_id"], c["frame"], c["duration"])
                               for c in row["cues"] if c["frame"] > 0]
    check([timed_cues(r) for r in n2["fists"]["rows"]] ==
          [timed_cues(r) for r in n3["tmg_archive02"]["fists_timing"]], "Beyond Infinity cues")
    check(int(n3["fists_g1e"], 16) not in {f["id"] for f in files}, "changed hand cues")
    timeline = n2["player"]["timeline"]["99100"]["effects"]
    check([(r["effect"], r["frame"], r["bone"]) for r in timeline] ==
          [(3510, 0, 9), (99003, 0, 9)], "N2 pulse hint")
    for key in ("10530", "65300"):
        cues = n3["tmg_archive02"]["raw_effect_rows"][key]
        check(any((r["entry"], r["key"], r["frame"], r["bone"]) == (971, 99100, 0, 9)
                  for r in cues), f"N3 pulse hint {key}")

    soft = n3["type0_native_soft_texture_example"]
    check(soft["texture"] == "0x711A15B3" and soft["reference"] == 65885, "N3 soft sprite")
    match = pairs["comparison"]["matches"]["711A15B3"]
    check(match["best_n2"] == "0x16" and match["mae32"] < 0.1, "N2 soft sprite")
    for new_id, old_id, spec in zip(("10500", "10510", "10530"), ("3506", "3507", "3510"), files):
        ref = n3["effects"][new_id]
        old = n2["common_bank"][old_id]["colors"]
        check((spec["id"], spec["offset"], spec["stored"], spec["size"], spec["fdata"]) ==
              (int(ref["g1e"], 16), int(ref["entry_offset"], 16), ref["entry_size"],
               ref["size"], int(ref["fdata"].split(".")[0], 16)), f"location {new_id}")
        expected = []
        if new_id == "10530":
            emitters = pairs["prompt_3510_to_10530"]["pairs"]
            check(len(emitters) == 10, "hint emitter count")
            for pair in emitters:
                a, b = pair["n2"], pair["n3"]
                check(any(r["offset"] == a["color_offset"] and r["argb"] == a["argb"]
                          for r in old), "hint source")
                if a["argb"] != b["argb"]:
                    expected.append([int(b["color_offset"], 16), int(b["argb"], 16), int(a["argb"], 16)])
        else:
            # The light blue core is an artistic choice. Pin the source
            # colour independently but do not assume equal particle shapes.
            for rgb, target in (("B4E6FA", "B4E6FA"), ("AAC8FF", "AAC8FF"), ("588DE7", "C8E0FF")):
                [(p, tint)] = [(k, t) for k, t in ref["tints"].items() if t["argb"].endswith(rgb)]
                [color] = [c["argb"] for c in old if c["argb"].endswith(target)]
                expected.append([int(p, 16), int(tint["argb"], 16), int(color, 16)])
            layer = pairs[f"type0_{old_id}_to_{new_id}"]
            mat = ref["type0_material_trial"]
            check(mat["old_g1t"][0] == "0x010D4D10" and mat["new_g1t"][0] == soft["texture"]
                  and mat["new_g1t"][1:] == mat["old_g1t"][1:], "type 0 texture channels")
            pos = int(layer["n3_color_offset"], 16)
            check(pos - 4 == int(mat["byte_offset"], 16) and
                  layer["changes"]["0x28c"][0] == "40100016", "type 0 texture selector")
            expected.append([pos - 4, int(layer["changes"]["0x28c"][1], 16),
                             0x40100000 | int(mat["to"], 16)])
            if layer["n2_argb"] != layer["n3_argb"]:
                expected.append([pos, int(layer["n3_argb"], 16), int(layer["n2_argb"], 16)])
        check(sorted(expected) == spec["ops"], f"visual recipe {new_id}")
    print("3 pulse effects, 15 parameter edits. All 12 fists states match the N2 timing cues.")
    print("In-game rendering remains unverified.")


if __name__ == "__main__":
    compare_actions()
    compare_visuals()
