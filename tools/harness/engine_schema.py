"""Typed schemas, engine binary layouts, and validators for Nioh 3 (Steam v2.02.0).

Replaces prose rules and binary-pitfall warnings scattered across AGENTS.md, skills,
and research docs with executable types, constants, and validation helpers.
"""
from __future__ import annotations

import re
import struct
from dataclasses import dataclass
from enum import Enum
from pathlib import Path
from typing import Any

import yaml

IMAGE_BASE_V2020 = 0x140000000
RE_RVA_HEX = re.compile(r"^0x[0-9A-F]{8}$")
RE_HEX_VALUE = re.compile(r"^0x[0-9A-Fa-f]+$")
RE_YAML_ALIAS = re.compile(r"(?:^|\s)[&*]id\d+\b")

# Frozen ratchets enforced by lint_repo.py (enforces AGENTS.md §2.3, §2.4, §2.5)
APPROVED_GLOBAL_HOOK_IDS = frozenset({"H01", "H03", "H18", "H23", "H24"})
APPROVED_ID_REUSE_IDS = frozenset({"I01", "I02", "I03", "I04", "I05", "I06", "I07", "I08"})
ARBITER_EXCLUSIVE_NATIVES = frozenset({
    "fn_fsm_force_change_action",
    "fn_char_set_pos_full",
    "fn_char_set_yaw_deg",
})
EXPECTED_ARCHIVE_LAYERS = ("uss", "skates", "yokai")


class FunctionStatus(str, Enum):
    VERIFIED = "verified"
    INFERRED = "inferred"
    IMPORTED_UNREVIEWED = "imported_unreviewed"
    WRONG = "wrong"
    WRONG_NAME = "wrong_name"
    DUPLICATE_ENTRY = "duplicate_entry"
    VANISHED_FROM_CODE = "VANISHED_FROM_CODE"


class HijackScope(str, Enum):
    MOD_ONLY = "mod_only"
    GUARDED = "guarded"
    GLOBAL = "global"


class RiskLevel(str, Enum):
    LOW = "low"
    MED = "med"
    HIGH = "high"


class SharedWithVanilla(str, Enum):
    YES = "yes"
    NO = "no"
    UNKNOWN = "unknown"


def parse_shared_with_vanilla(raw: Any) -> SharedWithVanilla:
    """Handle PyYAML 1.1 unquoted yes/no booleans as well as explicit strings."""
    if isinstance(raw, bool):
        return SharedWithVanilla.YES if raw else SharedWithVanilla.NO
    s = str(raw).strip().lower()
    if s in ("yes", "true"):
        return SharedWithVanilla.YES
    if s in ("no", "false"):
        return SharedWithVanilla.NO
    if s == "unknown":
        return SharedWithVanilla.UNKNOWN
    raise ValueError(f"invalid shared_with_vanilla value: {raw!r}")


def ghidra_va(rva: int) -> int:
    """Convert Nioh3.exe RVA to default Ghidra x64 PE virtual address."""
    if rva < 0:
        raise ValueError(f"RVA must be non-negative: {rva}")
    return IMAGE_BASE_V2020 + rva


@dataclass(frozen=True)
class EngineFunction:
    name: str
    rva: str
    status: FunctionStatus
    evidence: tuple[str, ...]
    notes: str = ""
    source_spec: str = ""
    optional: bool = False


@dataclass(frozen=True)
class EngineId:
    name: str
    value: str
    status: FunctionStatus
    shared_with_vanilla: SharedWithVanilla
    evidence: tuple[str, ...]
    category: str = "uncategorized"


@dataclass(frozen=True)
class HookEntry:
    id: str
    owner: str
    target: str
    scope: HijackScope
    scope_verified: bool
    shared_with_vanilla: SharedWithVanilla
    risk: RiskLevel
    user_approved_reason: str = ""
    verification_evidence: str = ""


class CharacterParamLayout:
    """Typed layout for archive_03[0970] CharacterParam.

    Replaces prose warning: FixedTable03 miscomputes stride as 923 B because of
    the 3,066-byte trailer array. Always address rows at 8 + row * 0x398 and
    preserve the trailer verbatim.
    """

    HEADER_BYTES = 8
    ROW_STRIDE = 0x398  # 920 bytes
    ROW_COUNT = 1022
    TRAILER_BYTES = 3066
    EXPECTED_TOTAL_BYTES = HEADER_BYTES + ROW_COUNT * ROW_STRIDE + TRAILER_BYTES
    OFF_A02_LOOKUP = 0x218
    OFF_A01_LOOKUP = 0x21C

    @classmethod
    def row_offset(cls, row_idx: int) -> int:
        if not (0 <= row_idx < cls.ROW_COUNT):
            raise IndexError(f"CharacterParam row out of range [0, {cls.ROW_COUNT}): {row_idx}")
        return cls.HEADER_BYTES + row_idx * cls.ROW_STRIDE

    @classmethod
    def validate_blob(cls, blob: bytes | bytearray) -> None:
        if len(blob) != cls.EXPECTED_TOTAL_BYTES:
            raise ValueError(
                f"a03[0970] size mismatch: got {len(blob)} B, expected {cls.EXPECTED_TOTAL_BYTES} B "
                f"(8 + 1022*0x398 + 3066)"
            )

    @classmethod
    def read_row(cls, blob: bytes | bytearray, row_idx: int) -> bytes:
        cls.validate_blob(blob)
        off = cls.row_offset(row_idx)
        return bytes(blob[off : off + cls.ROW_STRIDE])

    @classmethod
    def write_row(cls, blob: bytes | bytearray, row_idx: int, row_bytes: bytes) -> bytes:
        cls.validate_blob(blob)
        if len(row_bytes) != cls.ROW_STRIDE:
            raise ValueError(f"row_bytes must be exactly {cls.ROW_STRIDE} B, got {len(row_bytes)} B")
        off = cls.row_offset(row_idx)
        trailer_start = cls.HEADER_BYTES + cls.ROW_COUNT * cls.ROW_STRIDE
        out = bytearray(blob)
        out[off : off + cls.ROW_STRIDE] = row_bytes
        # Invariant: trailer bytes untouched
        assert out[trailer_start:] == blob[trailer_start:]
        return bytes(out)


@dataclass(frozen=True)
class Sec2HitboxTiming:
    """Typed ActionFSM sec2 (stride 0xC0) timing & condition fields.

    Ghidra-verified in Sec2_GetEndFrame (0x140907FC0) and ActionFSM_TickSec2Hitboxes (0x14035A220).
    """

    STRIDE = 0xC0
    OFF_START_FRAME = 0x08
    OFF_EXPLICIT_END = 0x0A
    OFF_DURATION = 0x0C
    OFF_COND_FLAGS = 0x55
    OFF_COND_ID = 0xA0

    start_frame: int
    explicit_end_frame: int = 0xFFFF
    duration_frames: int = 0
    cond_id: int = -1
    cond_flags: int = 0

    def is_reactive_only(self) -> bool:
        return self.start_frame == 0xFFFF

    def end_frame(self) -> int:
        """Exact formula from FUN_140907FC0."""
        if self.explicit_end_frame != 0xFFFF:
            return self.explicit_end_frame
        return self.start_frame + self.duration_frames

    @classmethod
    def from_bytes(cls, entry: bytes) -> "Sec2HitboxTiming":
        if len(entry) != cls.STRIDE:
            raise ValueError(f"sec2 entry must be {cls.STRIDE} B, got {len(entry)} B")
        start, exp_end, dur = struct.unpack_from("<HHH", entry, cls.OFF_START_FRAME)
        cond_flags = entry[cls.OFF_COND_FLAGS]
        (cond_id,) = struct.unpack_from("<h", entry, cls.OFF_COND_ID)
        return cls(
            start_frame=start,
            explicit_end_frame=exp_end,
            duration_frames=dur,
            cond_id=cond_id,
            cond_flags=cond_flags,
        )


def tmg_hash_3f5cc0(key: int) -> int:
    """Exact TMG_PACK t3 open-addressing hash verified from FUN_1403F5CC0."""
    k = key & 0xFFFFFFFF
    h = (k * 9) & 0x7FFFFFFF
    t = h ^ (h >> 11)
    return ((((t << 15) & 0xFFFFFFFF) + t) + (k >> 16)) & 0x7FFFFFFF


def _next_prime(n: int) -> int:
    if n <= 2:
        return 2
    cand = n if n % 2 == 1 else n + 1
    while True:
        is_p = True
        d = 3
        while d * d <= cand:
            if cand % d == 0:
                is_p = False
                break
            d += 2
        if is_p:
            return cand
        cand += 2


def build_tmg_t3(entries: list[tuple[int, int]], existing_t3_blob: bytes | None = None) -> bytes:
    """Build or merge a TMG_PACK t3 open-addressing table at t3 + 8 with load factor <= 0.5."""
    merged: dict[int, int] = {}
    if existing_t3_blob is not None:
        if len(existing_t3_blob) < 8:
            raise ValueError("existing_t3_blob too short (< 8 bytes)")
        old_cnt, _pad = struct.unpack_from("<II", existing_t3_blob, 0)
        if len(existing_t3_blob) < 8 + old_cnt * 8:
            raise ValueError("existing_t3_blob truncated")
        for i in range(old_cnt):
            k, v = struct.unpack_from("<ii", existing_t3_blob, 8 + i * 8)
            if k != -1:
                merged[k] = v

    for mot_id, sub_idx in entries:
        if mot_id == -1:
            raise ValueError("motion_id cannot be sentinel -1")
        merged[int(mot_id)] = int(sub_idx)

    n_ent = len(merged)
    cnt_slots = _next_prime(max(2 * n_ent + 1, 3)) if n_ent > 0 else 1
    slots: list[tuple[int, int]] = [(-1, -1)] * cnt_slots
    for k, v in merged.items():
        idx = tmg_hash_3f5cc0(k) % cnt_slots
        while slots[idx][0] != -1:
            idx = (idx + 1) % cnt_slots
        slots[idx] = (k, v)

    out = bytearray(struct.pack("<II", cnt_slots, 0))
    for k, v in slots:
        out.extend(struct.pack("<ii", k, v))
    return bytes(out)


def lookup_tmg_t3(t3_blob: bytes, motion_id: int) -> int | None:
    """Lookup motion_id in a TMG_PACK t3 section starting at t3 + 8 (slot 0 included)."""
    if len(t3_blob) < 8:
        raise ValueError("t3_blob too short (< 8 bytes)")
    cnt_slots, _pad = struct.unpack_from("<II", t3_blob, 0)
    if cnt_slots == 0:
        return None
    needed = 8 + cnt_slots * 8
    if len(t3_blob) < needed:
        raise ValueError(f"t3_blob truncated: need {needed} B for {cnt_slots} slots, got {len(t3_blob)} B")
    idx = tmg_hash_3f5cc0(motion_id) % cnt_slots
    for _ in range(cnt_slots):
        k, val = struct.unpack_from("<ii", t3_blob, 8 + idx * 8)
        if k == -1:
            return None
        if k == motion_id:
            return val
        idx = (idx + 1) % cnt_slots
    return None


def pe_imported_dlls(pe_path: Path) -> list[str]:
    """Pure-Python PE32+ static import table parser (replaces dumpbin /IMPORTS)."""
    data = pe_path.read_bytes()
    if len(data) < 0x40 or data[:2] != b"MZ":
        raise ValueError(f"Not a valid PE file: {pe_path}")
    (pe_off,) = struct.unpack_from("<I", data, 0x3C)
    if data[pe_off : pe_off + 4] != b"PE\x00\x00":
        raise ValueError(f"Missing PE signature: {pe_path}")
    num_sections = struct.unpack_from("<H", data, pe_off + 6)[0]
    opt_size = struct.unpack_from("<H", data, pe_off + 20)[0]
    opt_off = pe_off + 24
    magic = struct.unpack_from("<H", data, opt_off)[0]
    if magic == 0x20B:  # PE32+
        import_rva, import_size = struct.unpack_from("<II", data, opt_off + 120)
    elif magic == 0x10B:  # PE32
        import_rva, import_size = struct.unpack_from("<II", data, opt_off + 104)
    else:
        raise ValueError(f"Unknown PE optional header magic 0x{magic:X}")
    if import_rva == 0 or import_size == 0:
        return []

    sec_off = opt_off + opt_size
    sections: list[tuple[int, int, int]] = []
    for i in range(num_sections):
        s = sec_off + i * 40
        vsize, vaddr, raw_size, raw_ptr = struct.unpack_from("<IIII", data, s + 8)
        sections.append((vaddr, max(vsize, raw_size), raw_ptr))

    def rva_to_off(rva: int) -> int:
        for vaddr, span, raw_ptr in sections:
            if vaddr <= rva < vaddr + span:
                return raw_ptr + (rva - vaddr)
        raise ValueError(f"RVA 0x{rva:X} not mapped to any PE section")

    dlls: list[str] = []
    desc = rva_to_off(import_rva)
    while desc + 20 <= len(data):
        orig_first, _ts, _fwd, name_rva, first_thunk = struct.unpack_from("<IIIII", data, desc)
        if orig_first == 0 and name_rva == 0 and first_thunk == 0:
            break
        noff = rva_to_off(name_rva)
        end = data.index(b"\x00", noff)
        dlls.append(data[noff:end].decode("ascii", errors="replace"))
        desc += 20
    return dlls


def _check_no_yaml_aliases(path: Path, raw_text: str, errors: list[str]) -> None:
    hits = RE_YAML_ALIAS.findall(raw_text)
    if hits:
        errors.append(f"{path.name}: contains {len(hits)} YAML alias token(s) ({hits[:3]}); re-dump with NoAliasDumper")


def validate_functions_yaml(path: Path) -> tuple[list[EngineFunction], list[str]]:
    errors: list[str] = []
    raw_text = path.read_text(encoding="utf-8")
    _check_no_yaml_aliases(path, raw_text, errors)
    data = yaml.safe_load(raw_text)
    if not isinstance(data, dict) or not isinstance(data.get("functions"), list):
        return [], [f"{path.name}: top-level must contain list 'functions'"]

    seen: set[str] = set()
    out: list[EngineFunction] = []
    for i, item in enumerate(data["functions"]):
        if not isinstance(item, dict):
            errors.append(f"{path.name}[{i}]: entry must be mapping")
            continue
        name = str(item.get("name", "")).strip()
        if not name:
            errors.append(f"{path.name}[{i}]: missing 'name'")
            continue
        if name in seen:
            errors.append(f"{path.name}: duplicate function name '{name}'")
        seen.add(name)

        rva = str(item.get("rva", "")).strip()
        if not RE_RVA_HEX.match(rva):
            errors.append(f"{path.name}:{name}: invalid rva '{rva}' (expected 0xXXXXXXXX uppercase)")

        raw_status = item.get("status")
        try:
            status = FunctionStatus(raw_status)
        except ValueError:
            errors.append(f"{path.name}:{name}: invalid status {raw_status!r}")
            continue

        ev_raw = item.get("evidence")
        if not isinstance(ev_raw, list):
            errors.append(f"{path.name}:{name}: 'evidence' must be a list")
            ev_tuple: tuple[str, ...] = ()
        else:
            ev_tuple = tuple(str(x) for x in ev_raw if str(x).strip())

        notes = str(item.get("notes", "") or "").strip()
        if status in (FunctionStatus.VERIFIED, FunctionStatus.WRONG, FunctionStatus.WRONG_NAME) and not ev_tuple:
            errors.append(f"{path.name}:{name}: status='{status.value}' requires non-empty evidence")
        if status == FunctionStatus.DUPLICATE_ENTRY and not (ev_tuple or notes):
            errors.append(f"{path.name}:{name}: status='duplicate_entry' requires evidence or notes")

        out.append(EngineFunction(
            name=name,
            rva=rva,
            status=status,
            evidence=ev_tuple,
            notes=notes,
            source_spec=str(item.get("source_spec", "")),
            optional=bool(item.get("optional", False)),
        ))
    return out, errors


def validate_ids_yaml(path: Path) -> tuple[list[EngineId], list[str]]:
    errors: list[str] = []
    raw_text = path.read_text(encoding="utf-8")
    _check_no_yaml_aliases(path, raw_text, errors)
    data = yaml.safe_load(raw_text)
    if not isinstance(data, dict) or not isinstance(data.get("ids"), list):
        return [], [f"{path.name}: top-level must contain list 'ids'"]

    seen: dict[tuple[str, str], str] = {}
    by_name_val: dict[str, tuple[str, str]] = {}
    out: list[EngineId] = []
    for i, item in enumerate(data["ids"]):
        if not isinstance(item, dict):
            errors.append(f"{path.name}[{i}]: entry must be mapping")
            continue
        name = str(item.get("name", "")).strip()
        project = str(item.get("project", "")).strip()
        if not name:
            errors.append(f"{path.name}[{i}]: missing 'name'")
            continue
        key = (project, name)
        if key in seen:
            errors.append(f"{path.name}: duplicate id name '{name}' in project '{project}'")
        val = str(item.get("value", "")).strip()
        seen[key] = val
        if name in by_name_val and by_name_val[name][1].lower() != val.lower():
            errors.append(
                f"{path.name}:{name}: cross-project value mismatch "
                f"({by_name_val[name][0]}={by_name_val[name][1]} vs {project}={val})"
            )
        by_name_val[name] = (project, val)
        if not RE_HEX_VALUE.match(val):
            errors.append(f"{path.name}:{name}: invalid hex value '{val}'")

        try:
            status = FunctionStatus(item.get("status"))
        except ValueError:
            errors.append(f"{path.name}:{name}: invalid status {item.get('status')!r}")
            continue

        try:
            swv = parse_shared_with_vanilla(item.get("shared_with_vanilla", "unknown"))
        except ValueError as ex:
            errors.append(f"{path.name}:{name}: {ex}")
            continue

        ev_raw = item.get("evidence")
        ev_tuple = tuple(str(x) for x in ev_raw if str(x).strip()) if isinstance(ev_raw, list) else ()
        if not isinstance(ev_raw, list):
            errors.append(f"{path.name}:{name}: 'evidence' must be a list")
        if status in (FunctionStatus.VERIFIED, FunctionStatus.WRONG) and not ev_tuple:
            errors.append(f"{path.name}:{name}: status='{status.value}' requires non-empty evidence")

        out.append(EngineId(
            name=name,
            value=val,
            status=status,
            shared_with_vanilla=swv,
            evidence=ev_tuple,
            category=str(item.get("category", "uncategorized")),
        ))
    return out, errors


def validate_hijacks_yaml(path: Path) -> tuple[dict[str, Any], list[str]]:
    errors: list[str] = []
    raw_text = path.read_text(encoding="utf-8")
    _check_no_yaml_aliases(path, raw_text, errors)
    data = yaml.safe_load(raw_text)
    if not isinstance(data, dict):
        return {}, [f"{path.name}: root must be a mapping"]

    owners = set((data.get("meta") or {}).get("owners", {}).keys()) | {"*"}
    if not owners - {"*"}:
        errors.append(f"{path.name}: meta.owners must be non-empty")

    seen_ids: set[str] = set()
    for h in data.get("hooks", []):
        hid = str(h.get("id", "")).strip()
        if not hid or hid in seen_ids:
            errors.append(f"{path.name}: missing or duplicate hook id '{hid}'")
        seen_ids.add(hid)
        if h.get("owner") not in owners:
            errors.append(f"{path.name}:{hid}: unknown owner '{h.get('owner')}'")
        try:
            scope = HijackScope(h.get("scope"))
        except ValueError:
            errors.append(f"{path.name}:{hid}: invalid scope {h.get('scope')!r}")
            continue
        try:
            RiskLevel(h.get("risk"))
        except ValueError:
            errors.append(f"{path.name}:{hid}: invalid risk {h.get('risk')!r}")
        try:
            swv = parse_shared_with_vanilla(h.get("shared_with_vanilla"))
        except ValueError as ex:
            errors.append(f"{path.name}:{hid}: {ex}")
            swv = SharedWithVanilla.UNKNOWN

        if scope == HijackScope.GLOBAL and hid not in APPROVED_GLOBAL_HOOK_IDS and not str(h.get("user_approved_reason", "")).strip():
            errors.append(
                f"{path.name}:{hid}: unapproved global-scope hook (requires user_approved_reason or narrowing to guarded/mod_only)"
            )
        if bool(h.get("scope_verified")) and swv == SharedWithVanilla.YES and not str(h.get("verification_evidence", "")).strip():
            errors.append(
                f"{path.name}:{hid}: scope_verified=true on vanilla-shared hook requires non-empty verification_evidence"
            )

    for section in ("ctx_mutations", "mem_writes"):
        for item in data.get(section, []):
            iid = str(item.get("id", "")).strip()
            if not iid or iid in seen_ids:
                errors.append(f"{path.name}: missing or duplicate {section} id '{iid}'")
            seen_ids.add(iid)
            if item.get("owner") not in owners:
                errors.append(f"{path.name}:{iid}: unknown owner '{item.get('owner')}'")
            if not item.get("internal"):
                try:
                    HijackScope(item.get("scope"))
                except ValueError:
                    errors.append(f"{path.name}:{iid}: invalid scope {item.get('scope')!r}")

    mut = data.get("native_mutating", {})
    for sym, spec in mut.items():
        allowed = spec.get("allowed_owners", [])
        for o in allowed:
            if o not in owners:
                errors.append(f"{path.name}:native_mutating.{sym}: unknown allowed_owner '{o}'")
        if sym in ARBITER_EXCLUSIVE_NATIVES and allowed != ["yokai.arbiter"]:
            errors.append(
                f"{path.name}:native_mutating.{sym}: arbiter-exclusive native must have allowed_owners=['yokai.arbiter'], got {allowed}"
            )

    layers = tuple(data.get("archive_layers", []))
    if layers != EXPECTED_ARCHIVE_LAYERS:
        errors.append(f"{path.name}: archive_layers must be {list(EXPECTED_ARCHIVE_LAYERS)}, got {list(layers)}")

    for item in data.get("id_reuse", []):
        iid = str(item.get("id", "")).strip()
        if not iid or iid in seen_ids:
            errors.append(f"{path.name}: missing or duplicate id_reuse id '{iid}'")
        seen_ids.add(iid)
        if iid not in APPROVED_ID_REUSE_IDS:
            errors.append(f"{path.name}:{iid}: new vanilla ID borrowing forbidden (use new KTID/cloned FSM row)")

    return data, errors
