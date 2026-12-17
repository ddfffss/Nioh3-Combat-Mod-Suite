"""只读检查三代武技成品中的默认收尾和三种取消。用法见 docs/武技设计与验收.md。"""
from __future__ import annotations

import argparse
import hashlib
from pathlib import Path
import struct
import sys
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parent))
from independent_parsers import LfmbArchive, LoadInf, WeaponAction01


def read_table(folder: Path, entry: int) -> WeaponAction01:
    arc = LfmbArchive(folder / "archive_01.bin")
    index = LoadInf(folder / "load_inf_01.bin")
    errors = arc.errors + index.errors or index.verify_against_archive(arc)
    if errors:
        raise ValueError(errors[0])
    if not 0 <= entry < arc.entry_count:
        raise ValueError(f"01[{entry}] 不存在")
    data = arc.decompress_entry(entry)
    table = WeaponAction01(data, f"01[{entry}]")
    if table.errors:
        raise ValueError(table.errors[0])
    print(f"{folder}  01[{entry}] 解压 SHA-256 {hashlib.sha256(data).hexdigest()}")
    return table


def edges(table, code):
    ids = table.code_to_action_idxs.get(code, [])
    if len(ids) != 1:
        raise ValueError(f"动作 {code:04X} 匹配 {len(ids)} 条，无法唯一对照")
    return [table.rules[n] for n in table.state_lists[ids[0]][1]]


def inputs(rule):
    return tuple(pair for pair in rule.inps if pair[0] != 0xFFFF)


def final_defaults(rules):
    # v2.02 的结束分发会跳过这些记录的条件，并记住最后一条。
    defaults = [r for r in rules if r.raw[0x19] == 1 and r.fr_end == 32767 and r.raw[0x48] & 4]
    if len(defaults) > 1 or any(inputs(r) or r.conds or r.sk3c >= 0 for r in defaults):
        return "默认收尾 " + " / ".join(
            f"#{r.idx}→{r.target_code:04X}"
            + (f" 输入{inputs(r)}" if inputs(r) else "")
            + (f" 条件{r.conds}" if r.conds else "")
            + (f" 技能{r.sk3c:X}" if r.sk3c >= 0 else "")
            for r in defaults
        )
    return None


def channel(rule):
    # 仅看单个新按。普通道具、一直按住和 LT 模组路径不能证明主动取消。
    keys = inputs(rule)
    if len(keys) != 1 or keys[0][1] != 1:
        return None
    key = keys[0][0]
    if key == 0x18 and (rule.target_code == 0x0C5E or rule.sk3c == 0xEDC9):
        return "使役符"
    if key in (0xA3, 0xB5):
        return "守护灵"
    if key in (0xA8, 0xAA):
        return "转心"
    return None


def compare(rules, native):
    # 比较记录字节而非规则行号，换表重排仍可重放。保留重复次数及跨通道先后。
    actual = [r for r in rules if channel(r)]
    expected = [r for r in native if channel(r)]
    issues = []
    for name in ("使役符", "守护灵", "转心"):
        wanted = [r for r in expected if channel(r) == name]
        got = [r for r in actual if channel(r) == name]
        if not wanted and not got:
            issues.append(f"{name} 对照和候选均无可识别分支")
        elif [r.raw for r in wanted] != [r.raw for r in got]:
            detail = f"{name} 对照{[r.idx for r in wanted]} 候选{[r.idx for r in got]}"
            if len(wanted) == len(got):
                a, b = next((a, b) for a, b in zip(wanted, got) if a.raw != b.raw)
                diff = [f"+0x{i:02X} {x:02X}→{y:02X}" for i, (x, y) in enumerate(zip(a.raw, b.raw)) if x != y]
                detail += f" 首处异项 #{a.idx}→#{b.idx} " + ", ".join(diff[:4])
            issues.append(detail)
    if not issues and [r.raw for r in actual] != [r.raw for r in expected]:
        issues.append("三种取消的相对顺序有差异")
    # 只比较取消记录会漏过错误提前的退架。仅报告列表顺序，仍需判断具体帧是否相交。
    for pos, r in enumerate(rules):
        if (r.raw[0x19] == 0 and r.fr_end == 32767 and r.sk3c == -1
                and not r.conds and not inputs(r)):
            later = [s.idx for s in rules[pos+1:] if channel(s)]
            if later:
                issues.append(f"无条件转移 #{r.idx}→{r.target_code:04X} 起点{r.fr_start} 排在取消{later}前")
                break
    return issues


def pairs(specs):
    result = {}
    for spec in specs:
        left, right = spec.split("=")
        for token in left.split(","):
            code = int(token, 16)
            if code in result:
                raise ValueError(f"重复指定对照 {code:04X}")
            result[code] = int(right, 16)
    return result


def trace(table, specs):
    """按实际顺序列出指定的直接派生，保留原始帧标记与条件。"""
    missing = False
    for spec in specs:
        src, dst = (int(s, 16) for s in spec.split(":"))
        rules = edges(table, src)
        action = table.actions[table.code_to_action_idxs[src][0]]
        offsets = (0x100, 0x24, 0x102, 0xE8, 0xEA, 0x120)
        fields = " ".join(f"+{i:X}={struct.unpack_from('<h', action.raw, i)[0]}" for i in offsets)
        print(f"{src:04X}→{dst:04X} mot={action.motion_id}  sec1 {fields}")
        found = False
        for order, r in enumerate(rules):
            if r.target_code == dst:
                found = True
                print(f"  [{order}] #{r.idx} 输入{inputs(r)} 窗口{r.fr_start}..{r.fr_end} "
                      f"模式{r.raw[0x19]} +48={r.raw[0x48]:02X} +3C={r.sk3c:X} 条件{r.conds}")
        if not found:
            missing = True
            print("  未找到直接主目标，另查备用目标或中间分发")
    print("仅列直接派生，未模拟预输入或判定是否能执行。")
    return int(missing)


def audit(table, base, owners, refs):
    actions = [a for a in table.actions if a.owner_skill_id in owners and a.motion_id >= 0]
    absent = set(owners) - {a.owner_skill_id for a in actions}
    if absent:
        raise ValueError(f"未找到有动作的技能 {[f'{sid:04X}' for sid in sorted(absent)]}")
    extra = set(refs) - {a.action_code for a in actions}
    if extra:
        raise ValueError(f"指定的对照不属于本次动作 {[f'{c:04X}' for c in sorted(extra)]}")
    for owner in sorted(set(owners)):
        links = [f"{a.action_code:04X}→{r.target_code:04X}" for a in table.actions
                 for i in table.state_lists[a.idx][1] if (r := table.rules[i]).sk3c == owner]
        print(f"技能 {owner:04X}  条件 +3C 引用 {links}（入口与优先级需另核）")
    pending = 0
    for a in actions:
        code = a.action_code
        rules = edges(table, code)
        issue = final_defaults(rules)
        issues = [issue] if issue else []
        counts = len(table.state_lists[a.idx][0])
        pulse = sum(any(op == 751 for op, *_ in r.conds) for r in rules)
        label = f"{a.owner_skill_id:04X}/{code:04X} mot={a.motion_id} 接触记录={counts} 残心条件751={pulse}"
        if code in refs:
            donor = refs[code]
            if donor == code and table.blob == base.blob:
                raise ValueError(f"不能用同一张表的动作 {code:04X} 自身作对照")
            label += f" 对照={donor:04X}"
            issues.extend(compare(rules, edges(base, donor)))
        else:
            issues.append("未指定同阶段对照")
        print(label + ("  需复核 " + " | ".join(issues) if issues else "  本项相符"))
        pending += bool(issues)
    print(f"共 {len(actions)} 个动作态，需复核 {pending} 个。仅查默认收尾和三种取消记录，未验证实际可达性或实机行为。")
    return int(bool(pending))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path, help="成品 archive 目录，含 01 和配套索引")
    parser.add_argument("--entry", type=int, required=True, help="武器动作表下标，十进制")
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--owner", nargs="+", action="extend", type=lambda s: int(s, 16), help="技能号，十六进制")
    mode.add_argument("--trace", nargs="+", action="extend", help="只列直接派生，起点:目标，十六进制")
    parser.add_argument("--base", type=Path, help="原生对照所在的基线 archive 目录")
    parser.add_argument("--like", nargs="+", action="extend", default=[], help="候选动作号[,候选动作号]=基线动作号，十六进制")
    args = parser.parse_args()
    if args.trace and (args.base or args.like):
        parser.error("--trace 只读指定成品，不与 --base 或 --like 混用")
    if bool(args.like) != bool(args.base):
        parser.error("--like 和 --base 需配套使用")
    try:
        table = read_table(args.archive, args.entry)
        if args.trace:
            return trace(table, args.trace)
        base = read_table(args.base, args.entry) if args.like else None
        return audit(table, base, args.owner, pairs(args.like))
    except (OSError, ValueError, IndexError, struct.error, zlib.error) as error:
        parser.error(str(error))


if __name__ == "__main__":
    sys.exit(main())
