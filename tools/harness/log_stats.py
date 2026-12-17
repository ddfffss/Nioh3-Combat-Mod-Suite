#!/usr/bin/env python3
"""Live-playtest log triage: typed reusable parsers + CLI for YokaiMorphRevival.log & LooseFileLoader.log.

Every claim about live behaviour MUST come from this module (or an equivalent script),
never from memory. Downstream tools should import parse_yokai_log / parse_loose_file_loader_log
instead of re-implementing regexes or timestamp math.

Usage:
  python tools/harness/log_stats.py logs/live_v41_playtest/YokaiMorphRevival.log [--json out.json] [--markdown out.md]
"""
from __future__ import annotations

import argparse
import json
import re
from collections import Counter, OrderedDict
from dataclasses import dataclass
from datetime import datetime
from pathlib import Path

RE_LINE = re.compile(r"^\[(\d\d:\d\d:\d\d\.\d{3})\]\s?(.*)$")
RE_TAG = re.compile(r"^\[([A-Z][A-Z0-9 _]*?)(?: v[\d.]+)?\]")
RE_ERROR = re.compile(r"\b(ERROR|FATAL|EXCEPTION|exception|failed)\b")
RE_LOOSE_LOADED = re.compile(
    r"(?:Loaded mod asset successfully:\s*(0x[0-9A-Fa-f]{8})|Redirect streaming file path:.*?->.*?[/\\](0x[0-9A-Fa-f]{8})\.)",
    re.IGNORECASE,
)
RE_LOOSE_FOUND = re.compile(r"\bFound mod asset:\s*(0x[0-9A-Fa-f]{8})\b", re.IGNORECASE)

FUNNELS = [  # (label, key, numerator tag prefix, denominator tag prefix)
    ("burst success / cast", "burst", "BURST SUCCESS", "BURST CAST"),
    ("ult GS release / cast", "ult_gs_release", "ULT GS RELEASE", "ULT GS CAST"),
    ("ult GS ki-pulse cancel / cast", "ult_gs_kipulse", "ULT GS KIPULSE CANCEL", "ULT GS CAST"),
]


@dataclass(frozen=True)
class FunnelMetric:
    label: str
    numerator: int
    denominator: int

    @property
    def ratio(self) -> str:
        return f"{100 * self.numerator / self.denominator:.1f}%" if self.denominator else "n/a"


@dataclass(frozen=True)
class SpamEntry:
    tag: str
    count: int
    median_interval_s: float


@dataclass(frozen=True)
class YokaiLogSummary:
    lines: int
    first: str | None
    last: str | None
    tags: dict[str, dict]
    funnels: list[FunnelMetric]
    spam: list[SpamEntry]
    errors: list[str]


@dataclass(frozen=True)
class LooseAssetSummary:
    loaded_ktids: list[str]
    found_ktids: list[str]
    found_never_loaded_ktids: list[str]


def ts(s: str) -> datetime:
    return datetime.strptime(s, "%H:%M:%S.%f")


def _delta_seconds_midnight_safe(a: str, b: str) -> float:
    """Compute seconds elapsed from a to b, handling 23:59 -> 00:00 midnight rollover."""
    dt = (ts(b) - ts(a)).total_seconds()
    if dt < -43200.0:  # crossed midnight (e.g. 23:59:59 -> 00:00:01 => -86398s)
        dt += 86400.0
    return dt


def parse_yokai_log_lines(lines: list[str], spam_min_count: int = 200) -> YokaiLogSummary:
    tags: "OrderedDict[str, dict]" = OrderedDict()
    msgs: Counter[str] = Counter()
    errors: list[str] = []
    first = last = None
    for raw in lines:
        m = RE_LINE.match(raw)
        if not m:
            continue
        t, body = m.groups()
        first = first or t
        last = t
        tm = RE_TAG.match(body)
        tag = tm.group(1).strip() if tm else "(untagged)"
        d = tags.setdefault(tag, dict(count=0, first=t, last=t, times=[]))
        d["count"] += 1
        d["last"] = t
        if len(d["times"]) < 4000:
            d["times"].append(t)
        msgs[re.sub(r"0x[0-9A-Fa-f]+|\d+(\.\d+)?", "#", body)] += 1
        if RE_ERROR.search(body):
            errors.append(f"[{t}] {body}")

    spam: list[SpamEntry] = []
    for tag, d in tags.items():
        if d["count"] >= spam_min_count and len(d["times"]) > 10:
            gaps = [_delta_seconds_midnight_safe(a, b) for a, b in zip(d["times"], d["times"][1:])]
            gaps = [g for g in gaps if g >= 0.0]
            if gaps:
                med = sorted(gaps)[len(gaps) // 2]
                spam.append(SpamEntry(tag=tag, count=d["count"], median_interval_s=med))

    funnels: list[FunnelMetric] = []
    for label, _key, num, den in FUNNELS:
        n = sum(d["count"] for tg, d in tags.items() if tg.startswith(num))
        dd = sum(d["count"] for tg, d in tags.items() if tg.startswith(den))
        funnels.append(FunnelMetric(label=label, numerator=n, denominator=dd))

    clean_tags = {
        tag: dict(count=d["count"], first=d["first"], last=d["last"])
        for tag, d in tags.items()
    }
    return YokaiLogSummary(
        lines=len(lines),
        first=first,
        last=last,
        tags=clean_tags,
        funnels=funnels,
        spam=sorted(spam, key=lambda x: -x.count),
        errors=errors,
    )


def parse_yokai_log(path: Path, spam_min_count: int = 200) -> YokaiLogSummary:
    if not path.exists():
        return parse_yokai_log_lines([], spam_min_count=spam_min_count)
    lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    return parse_yokai_log_lines(lines, spam_min_count=spam_min_count)


def parse_loose_file_loader_log(
    log_path: Path | None, manifest_path: Path | None = None
) -> LooseAssetSummary:
    loaded: set[str] = set()
    found: set[str] = set()

    if manifest_path is not None and manifest_path.exists():
        data = json.loads(manifest_path.read_text(encoding="utf-8", errors="replace"))
        for item in data.get("files", []):
            if isinstance(item, dict) and item.get("rid"):
                found.add("0x" + str(item["rid"]).upper().removeprefix("0X"))

    if log_path is not None and log_path.exists():
        for line in log_path.read_text(encoding="utf-8", errors="replace").splitlines():
            ml = RE_LOOSE_LOADED.search(line)
            if ml:
                rid = (ml.group(1) or ml.group(2)).upper()
                loaded.add("0x" + rid.removeprefix("0X"))
            mf = RE_LOOSE_FOUND.search(line)
            if mf:
                rid = mf.group(1).upper()
                found.add("0x" + rid.removeprefix("0X"))

    never_loaded = sorted(found - loaded)
    return LooseAssetSummary(
        loaded_ktids=sorted(loaded),
        found_ktids=sorted(found),
        found_never_loaded_ktids=never_loaded,
    )


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("log", type=Path)
    ap.add_argument("--json", type=Path)
    ap.add_argument("--markdown", type=Path, help="Write verified markdown summary table for reports")
    a = ap.parse_args()

    res = parse_yokai_log(a.log)
    print(f"log: {a.log}  lines={res.lines}  span={res.first}..{res.last}")
    print("\n== tag counts ==")
    for tag, d in sorted(res.tags.items(), key=lambda kv: -kv[1]["count"]):
        print(f"{d['count']:7d}  [{tag}]  {d['first']} .. {d['last']}")
    print("\n== funnels ==")
    for fr in res.funnels:
        print(f"  {fr.label}: {fr.numerator}/{fr.denominator}" + (f" = {fr.ratio}" if fr.denominator else ""))
    print("\n== spam (>=200 lines, median interval) ==")
    for sp in res.spam:
        print(f"  [{sp.tag}] x{sp.count}, every ~{sp.median_interval_s:.3f}s")
    print(f"\n== error-like lines: {len(res.errors)} ==")
    for e in res.errors[:30]:
        print("  " + e)

    if a.markdown:
        md = [
            f"# Verified Playtest Log Summary (`{a.log.as_posix()}`)",
            "",
            f"- lines: **{res.lines}**, span: `{res.first}` .. `{res.last}`, error-like lines: **{len(res.errors)}**",
            "",
            "## Funnels",
            "",
            "| metric | count | ratio |",
            "|---|---|---|",
        ]
        for fr in res.funnels:
            md.append(f"| {fr.label} | {fr.numerator}/{fr.denominator} | {fr.ratio} |")
        md += ["", "## Top Tags", "", "| tag | count | first | last |", "|---|---:|---|---|"]
        for tag, d in sorted(res.tags.items(), key=lambda kv: -kv[1]["count"])[:15]:
            md.append(f"| `{tag}` | {d['count']} | `{d['first']}` | `{d['last']}` |")
        if res.spam:
            md += ["", "## Spam (>=200 lines)", ""]
            for sp in res.spam:
                md.append(f"- `[{sp.tag}]` x**{sp.count}** (median interval ~{sp.median_interval_s:.3f}s)")
        a.markdown.write_text("\n".join(md) + "\n", encoding="utf-8", newline="\n")

    if a.json:
        a.json.write_text(
            json.dumps(
                dict(
                    lines=res.lines,
                    first=res.first,
                    last=res.last,
                    funnels=[
                        dict(label=fr.label, numerator=fr.numerator, denominator=fr.denominator, ratio=fr.ratio)
                        for fr in res.funnels
                    ],
                    tags=res.tags,
                    spam=[[sp.tag, sp.count, sp.median_interval_s] for sp in res.spam],
                    errors=res.errors[:200],
                ),
                ensure_ascii=False,
                indent=1,
            ),
            encoding="utf-8",
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
