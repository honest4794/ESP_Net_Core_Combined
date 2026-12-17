"""NCDICT：統一 cache key 字典（`/cache/keys.ncst`，v1）parser／validator。

同 firmware `components/sys/cache_tbl/nc_cache_dict.c` 一對一（只讀；唔依賴裝置）：

    Header 32 B (LE)
      0  magic[8] = "NCDICT\\0\\0"
      8  ver u16 = 1
      10 hdr_size u16 = 32
      12 rec_size u16 = 84
      14 reserved u16 = 0
      16 count u32
      20 generation u32
      24 crc u32                 CRC32 over `count * rec_size` record bytes
      28 updated_ms u32          uptime ms when saved（診斷用）

    Record 84 B (LE)
      0  kind u16 | 2 flags u16 | 4 owner u16 | 6 state u8 | 7 payload_ver u8
      8  id u32 | 12 source_fp u32 | 16 payload_size u32 | 20 payload_crc u32
      24 gen u32 | 28 built_us u32 | 32 updated_ms u32 | 36 attr[4] u32
      52 payload[32]               basename inside `/cache`; "" allowed（MODE）

設計取態：
  · `parse()` **唔會為壞資料拋例外**：回結構化 dict（`ok`／`issues`／已解到的
    entry）；HTTP 層可以直接把結果交給 UI／AI。
  · 驗證規則盡量照 firmware `load_file()`：magic／ver／header size／record size／
    count 上限／長度／CRC／record 合法性／重複 `(kind, id)`／payload 名安全。
  · payload 名比 firmware 更嚴少少（只准 `[A-Za-z0-9][A-Za-z0-9._-]{0,30}`）：
    呢度只會將佢砌成 `/cache/<payload>`，唔會接受任何奇怪字元。
  · `encode()` 係測試／fixture 用（同 parser 對稱），唔係畀 firmware 用。

注意：`keys.ncst` 自己係字典索引，唔入 NCMANIF；WebMaster 直接讀 `/cache/keys.ncst`。
"""

from __future__ import annotations

import re
import struct
import zlib
from typing import Any

MAGIC = b"NCDICT\0\0"
VER = 1
HDR_SIZE = 32
REC_SIZE = 84
MAX_ENTRIES = 1024
PAYLOAD_MAX = 32
PAYLOAD_NAME_MAX = PAYLOAD_MAX - 1        # 31；第 32 byte 永遠係 NUL

_HDR = struct.Struct("<8sHHHHIIII")
_REC = struct.Struct("<HHHBB11I32s")
_PAYLOAD_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._-]{0,30}$")

# ── kind（同 nc_cache_dict.h 的 nc_cache_kind_t）─────────────────────────
KIND_NONE = 0
KIND_CFG = 1
KIND_STATE = 2
KIND_STORE = 3
KIND_UI_REGISTRY = 4
KIND_SCHEDULE = 5
KIND_MODE_CATALOG = 6
KIND_NAME_DICT = 7
KIND_FILE_INDEX = 8
KIND_LAYOUT = 9
KIND_MODE = 10
KIND_TFT = 11

KIND_NAMES: dict[int, str] = {
    KIND_NONE: "none",
    KIND_CFG: "cfg",
    KIND_STATE: "state",
    KIND_STORE: "store",
    KIND_UI_REGISTRY: "ui_registry",
    KIND_SCHEDULE: "schedule",
    KIND_MODE_CATALOG: "mode_catalog",
    KIND_NAME_DICT: "name_dict",
    KIND_FILE_INDEX: "file_index",
    KIND_LAYOUT: "layout",
    KIND_MODE: "mode",
    KIND_TFT: "tft",
}
KIND_ORDER = [
    KIND_CFG, KIND_STATE, KIND_STORE, KIND_UI_REGISTRY, KIND_SCHEDULE,
    KIND_MODE_CATALOG, KIND_NAME_DICT, KIND_FILE_INDEX, KIND_LAYOUT, KIND_MODE, KIND_TFT,
]
FIXED_KINDS = frozenset({
    KIND_CFG, KIND_STATE, KIND_STORE, KIND_UI_REGISTRY, KIND_SCHEDULE,
    KIND_MODE_CATALOG, KIND_NAME_DICT, KIND_FILE_INDEX, KIND_TFT,
})
# fixed descriptor 的 payload 名（同 firmware k_fixed[] 一致；只作展示／核對用）
FIXED_PAYLOADS: dict[int, str] = {
    KIND_CFG: "cfg.ncst",
    KIND_STATE: "state.ncst",
    KIND_STORE: "store.ncst",
    KIND_UI_REGISTRY: "ui_registry.ncst",
    KIND_SCHEDULE: "schedule.ncst",
    KIND_MODE_CATALOG: "modes.ncst",
    KIND_NAME_DICT: "names.ncst",
    KIND_FILE_INDEX: "manifest.ncst",
    KIND_TFT: "tft.ncst",
}
# MODE entry 的 attr[4] 標籤（nc_cache_dict.h `NC_CACHE_MODE_ATTR_*`）
MODE_ATTR_LABELS = ["name_id", "mapping_id", "assets_hash", "layout_key"]

# ── flags（同 nc_cache_dict.h）────────────────────────────────────────────
FLAG_PREDECLARED = 1 << 0
FLAG_PINNED = 1 << 1
FLAG_DYNAMIC = 1 << 2
FLAG_EVICTABLE = 1 << 3
FLAG_AUTHORITATIVE = 1 << 4
FLAG_INDEX = 1 << 5
FLAG_DERIVED = 1 << 6

FLAG_ROWS: list[tuple[int, str]] = [
    (FLAG_PREDECLARED, "predeclared"),
    (FLAG_PINNED, "pinned"),
    (FLAG_DYNAMIC, "dynamic"),
    (FLAG_EVICTABLE, "evictable"),
    (FLAG_AUTHORITATIVE, "authoritative"),
    (FLAG_INDEX, "index"),
    (FLAG_DERIVED, "derived"),
]
KNOWN_FLAGS = 0
for _bit, _name in FLAG_ROWS:
    KNOWN_FLAGS |= _bit

# ── owner（同 nc_cache_tbl.h 的 nc_cache_tbl_owner_t）─────────────────────
OWNER_NAMES: dict[int, str] = {
    0: "none",
    1: "boot",
    2: "lvgl",
    3: "pixel_paint",
    4: "pixel_effect",
    5: "mode",
    6: "file_action",
    7: "state",
    8: "sched",
    9: "test",
    10: "tft",
}

# ── state（同 nc_cache_tbl.h 的 nc_cache_tbl_state_t）─────────────────────
STATE_EMPTY = 0
STATE_VALID = 1
STATE_STALE = 2
STATE_DEFAULT = 3
STATE_NAMES: dict[int, str] = {
    STATE_EMPTY: "empty",
    STATE_VALID: "valid",
    STATE_STALE: "stale",
    STATE_DEFAULT: "default",
}
STATE_ORDER = [STATE_EMPTY, STATE_VALID, STATE_STALE, STATE_DEFAULT]

# ── payload header sniff（常見 `.ncst` magic／ver）───────────────────────
# (magic[8], format 名, 預期 kind 名, ver 寬度, ver offset)
_PAYLOAD_FORMAT_ROWS: list[tuple[bytes, str, str | None, str, int]] = [
    (b"NCCFGC\0\0", "nccfg", "cfg", "u16", 8),
    (b"NCSTATE\0", "ncstate", "state", "u16", 8),
    (b"NCSTORE\0", "ncstore", "store", "u16", 8),
    (b"NCRED\0\0\0", "ncred", "ui_registry", "u16", 8),
    (b"NCSCHED\0", "ncsched", "schedule", "u16", 8),
    (b"NCMODES\0", "ncmodes", "mode_catalog", "u16", 8),
    (b"NCNAMES\0", "ncnames", "name_dict", "u16", 8),
    (b"NCMANIF\0", "ncmanif", "file_index", "u16", 8),
    (b"NCLAYOUT", "nclayout", "layout", "u32", 8),
    (b"NCTFT\0\0\0", "nctft", "tft", "u16", 8),
    (b"NCDICT\0\0", "ncdict", "dictionary", "u16", 8),
]

PAYLOAD_FORMATS: dict[bytes, dict[str, Any]] = {}
_FORMAT_BY_NAME: dict[str, dict[str, Any]] = {}
for _magic, _fmt, _kind_name, _vwidth, _voff in _PAYLOAD_FORMAT_ROWS:
    _row = {
        "magic": _magic,
        "magic_text": _magic.decode("ascii", "replace").rstrip("\0"),
        "magic_hex": _magic.hex(),
        "format": _fmt,
        "expected_kind": _kind_name,
        "version_width": _vwidth,
        "version_offset": _voff,
    }
    PAYLOAD_FORMATS[_magic] = _row
    _FORMAT_BY_NAME[_fmt] = _row

KIND_FORMATS: dict[int, str] = {
    KIND_CFG: "nccfg",
    KIND_STATE: "ncstate",
    KIND_STORE: "ncstore",
    KIND_UI_REGISTRY: "ncred",
    KIND_SCHEDULE: "ncsched",
    KIND_MODE_CATALOG: "ncmodes",
    KIND_NAME_DICT: "ncnames",
    KIND_FILE_INDEX: "ncmanif",
    KIND_LAYOUT: "nclayout",
    KIND_TFT: "nctft",
    # KIND_MODE：冇 payload，所以冇格式
}


# ── 小工具 ────────────────────────────────────────────────────────────────
def hex32(value: int) -> str:
    """32-bit 無符號值 → `0x????????`（診斷／UI 用）。"""
    return f"0x{int(value) & 0xFFFFFFFF:08x}"


def _decode_magic(raw: bytes) -> str:
    return raw.decode("ascii", "replace").rstrip("\0")


def kind_name(kind: int) -> str:
    return KIND_NAMES.get(int(kind), "?")


def owner_name(owner: int) -> str:
    return OWNER_NAMES.get(int(owner), "?")


def state_name(state: int) -> str:
    return STATE_NAMES.get(int(state), "?")


def flag_names(flags: int) -> list[str]:
    """已知 flag bit → 名（跟 firmware `nc_cache_dict_flag_name` 次序）。"""
    bits = int(flags) & 0xFFFF
    return [name for bit, name in FLAG_ROWS if bits & bit]


def unknown_flags(flags: int) -> int:
    return int(flags) & ~KNOWN_FLAGS & 0xFFFF


def flag_text(flags: int) -> str:
    names = flag_names(flags)
    rest = unknown_flags(flags)
    if rest:
        names = names + [f"0x{rest:x}"]
    return "|".join(names) if names else "-"


def is_fixed_kind(kind: int) -> bool:
    return int(kind) in FIXED_KINDS


def expected_payload_format(kind: int) -> dict[str, Any] | None:
    """該 kind 嘅 payload 應該係咩 magic／ver（未知 → None）。"""
    fmt = KIND_FORMATS.get(int(kind))
    row = _FORMAT_BY_NAME.get(fmt) if fmt else None
    if row is None:
        return None
    return {k: v for k, v in row.items() if k != "magic"}


def safe_payload_name(name: Any, *, allow_empty: bool = True) -> str | None:
    """安全 payload basename（`""` 代表冇 payload）。

    回傳原名；唔合法就回 None。規則比 firmware 嚴：只准
    `[A-Za-z0-9][A-Za-z0-9._-]{0,30}`，亦一定冇 `/`、`\\`、`..`。
    """
    if not isinstance(name, str):
        return None
    if name == "":
        return "" if allow_empty else None
    if ".." in name or "/" in name or "\\" in name:
        return None
    if not _PAYLOAD_RE.fullmatch(name):
        return None
    return name


def payload_logical_path(payload: Any) -> str | None:
    """payload basename → 裝置邏輯路徑 `/cache/<payload>`（唔安全／空 → None）。"""
    name = safe_payload_name(payload, allow_empty=False)
    return f"/cache/{name}" if name else None


def sniff_payload(data: bytes | bytearray | memoryview) -> dict[str, Any]:
    """嗅一個 payload 檔頭：認得就回 magic／format／ver／預期 kind。

    唔會解成個 payload；只睇檔頭 8 B magic ＋（有足夠 bytes 時）ver。
    唔認得都照回 dict（`known=False`），方便 UI／verify 顯示「係咩 magic」。
    """
    raw = bytes(data or b"")
    magic8 = raw[:8]
    out: dict[str, Any] = {
        "known": False,
        "magic": _decode_magic(magic8),
        "magic_hex": magic8.hex(),
        "format": None,
        "expected_kind": None,
        "ver": None,
        "version_width": None,
        "version_offset": None,
        "size": len(raw),
    }
    row = PAYLOAD_FORMATS.get(magic8)
    if row is None:
        return out
    out.update({
        "known": True,
        "format": row["format"],
        "expected_kind": row["expected_kind"],
        "version_width": row["version_width"],
        "version_offset": row["version_offset"],
    })
    off = int(row["version_offset"])
    width = 4 if row["version_width"] == "u32" else 2
    if len(raw) >= off + width:
        out["ver"] = int.from_bytes(raw[off:off + width], "little")
    return out


# ── summary ──────────────────────────────────────────────────────────────
def empty_summary() -> dict[str, Any]:
    """0 entry 的 summary（同 parse() 的形狀一致）。"""
    return {
        "total": 0,
        "declared": 0,
        "fixed": 0,
        "dynamic": 0,
        "removable": 0,
        "payload_count": 0,
        "payload_bytes": 0,
        "by_kind": {kind_name(k): 0 for k in KIND_ORDER},
        "by_state": {state_name(s): 0 for s in STATE_ORDER},
        "by_owner": {name: 0 for name in OWNER_NAMES.values()},
    }


def _summarize(entries: list[dict[str, Any]], declared: int | None) -> dict[str, Any]:
    out = empty_summary()
    out["declared"] = int(declared or 0)
    out["total"] = len(entries)
    for e in entries:
        out["fixed"] += 1 if e.get("fixed") else 0
        out["dynamic"] += 1 if e.get("dynamic") else 0
        out["removable"] += 1 if e.get("removable") else 0
        if e.get("payload"):
            out["payload_count"] += 1
            out["payload_bytes"] += int(e.get("payload_size") or 0)
        kname = e.get("kind_name") or kind_name(e.get("kind", -1))
        if kname == "?":
            kname = f"kind_{int(e.get('kind', 0))}"
        out["by_kind"][kname] = out["by_kind"].get(kname, 0) + 1
        sname = e.get("state_name") or state_name(e.get("state", -1))
        if sname == "?":
            sname = f"state_{int(e.get('state', 0))}"
        out["by_state"][sname] = out["by_state"].get(sname, 0) + 1
        oname = e.get("owner_name") or owner_name(e.get("owner", -1))
        if oname == "?":
            oname = f"owner_{int(e.get('owner', 0))}"
        out["by_owner"][oname] = out["by_owner"].get(oname, 0) + 1
    return out


def _entry_payload(raw: bytes) -> str:
    """32 B payload 欄位 → c-string（同 firmware 一樣：最多 31 B，NUL 結尾）。"""
    if b"\0" in raw:
        raw = raw.split(b"\0", 1)[0]
    else:
        raw = raw[:PAYLOAD_NAME_MAX]
    return raw.decode("utf-8", "replace")


def _make_entry(index: int, rec: bytes, issues: list[dict[str, Any]]) -> dict[str, Any] | None:
    (kind, flags, owner, state, payload_ver, entry_id, source_fp, payload_size,
     payload_crc, gen, built_us, updated_ms, a0, a1, a2, a3, payload_raw) = _REC.unpack_from(rec, 0)
    attr = [a0, a1, a2, a3]

    def add(level: str, code: str, msg: str, **extra: Any) -> None:
        item = {"level": level, "code": code, "msg": msg, "index": index}
        item.update(extra)
        issues.append(item)

    if int(kind) not in KIND_NAMES or int(kind) == KIND_NONE:
        add("error", "bad_kind", f"第 {index} 筆 kind={int(kind)} 唔合法")
        return None
    if int(kind) in FIXED_KINDS and int(entry_id) != 0:
        add("warn", "fixed_kind_nonzero_id",
            f"第 {index} 筆 fixed kind {kind_name(kind)} 但 id={int(entry_id)}（fixed 應該係 id=0）")

    payload = _entry_payload(payload_raw)
    safe_name = safe_payload_name(payload, allow_empty=True)
    if safe_name is None:
        add("error", "unsafe_payload",
            f"第 {index} 筆 payload 名唔安全：{payload!r}（只准 basename、冇 / \\ ..）")
        return None

    unknown_flag_bits = unknown_flags(flags)
    if unknown_flag_bits:
        add("warn", "unknown_flags",
            f"第 {index} 筆 flags 有未知 bit 0x{unknown_flag_bits:x}（flags=0x{int(flags):04x}）")
    if int(owner) not in OWNER_NAMES:
        add("warn", "unknown_owner", f"第 {index} 筆 owner={int(owner)} 未登記")
    if int(state) not in STATE_NAMES:
        add("warn", "unknown_state", f"第 {index} 筆 state={int(state)} 未登記")

    fixed = int(kind) in FIXED_KINDS and int(entry_id) == 0
    dynamic = bool(int(flags) & FLAG_DYNAMIC)
    pinned = bool(int(flags) & FLAG_PINNED)
    predeclared = bool(int(flags) & FLAG_PREDECLARED)
    removable = (not fixed) and dynamic and not pinned and not predeclared
    attrs_named: dict[str, int] | None = None
    if int(kind) == KIND_MODE:
        attrs_named = {label: int(value) for label, value in zip(MODE_ATTR_LABELS, attr)}

    path = payload_logical_path(payload)
    return {
        "index": index,
        "kind": int(kind),
        "kind_name": kind_name(kind),
        "flags": int(flags),
        "flag_names": flag_names(flags),
        "unknown_flags": unknown_flag_bits,
        "owner": int(owner),
        "owner_name": owner_name(owner),
        "state": int(state),
        "state_name": state_name(state),
        "payload_ver": int(payload_ver),
        "id": int(entry_id),
        "source_fp": int(source_fp),
        "source_fp_hex": hex32(source_fp),
        "payload_size": int(payload_size),
        "payload_crc": int(payload_crc),
        "payload_crc_hex": hex32(payload_crc),
        "gen": int(gen),
        "built_us": int(built_us),
        "updated_ms": int(updated_ms),
        "attr": attr,
        "attrs_named": attrs_named,
        "payload": payload,
        "payload_safe": safe_name is not None,
        "path": path,
        "fixed": fixed,
        "dynamic": dynamic,
        "pinned": pinned,
        "predeclared": predeclared,
        "evictable": bool(int(flags) & FLAG_EVICTABLE),
        "authoritative": bool(int(flags) & FLAG_AUTHORITATIVE),
        "index_flag": bool(int(flags) & FLAG_INDEX),
        "derived": bool(int(flags) & FLAG_DERIVED),
        "removable": removable,
    }


def _finish(ok: bool, dictionary: dict[str, Any], entries: list[dict[str, Any]],
            declared: int | None, issues: list[dict[str, Any]], raw_size: int) -> dict[str, Any]:
    summary = _summarize(entries, declared)
    dictionary["ok"] = bool(ok)
    dictionary["valid"] = bool(ok)
    out = {
        "ok": bool(ok),
        "valid": bool(ok),
        "size": int(raw_size),
        "dictionary": dictionary,
        "entries": entries,
        "summary": summary,
        "issues": issues,
    }
    return out


# ── parser ────────────────────────────────────────────────────────────────
def parse(blob: bytes | bytearray | memoryview) -> dict[str, Any]:
    """解 NCDICT v1；永不因壞資料拋例外（回 `ok=False` ＋ `issues`）。"""
    raw = bytes(blob or b"")
    issues: list[dict[str, Any]] = []

    def add(level: str, code: str, msg: str, **extra: Any) -> None:
        item = {"level": level, "code": code, "msg": msg}
        item.update(extra)
        issues.append(item)

    dictionary: dict[str, Any] = {
        "magic": _decode_magic(raw[:8]) if len(raw) >= 8 else None,
        "magic_hex": raw[:8].hex() if raw else "",
        "ver": None,
        "hdr_size": None,
        "rec_size": None,
        "reserved": None,
        "count": None,
        "generation": None,
        "crc": None,
        "crc_ok": None,
        "updated_ms": None,
        "size": len(raw),
        "records_trusted": False,
    }

    if len(raw) < HDR_SIZE:
        add("error", "short_header", f"NCDICT header 太短：{len(raw)} B < {HDR_SIZE} B")
        return _finish(False, dictionary, [], None, issues, len(raw))

    (magic, ver, hdr_size, rec_size, reserved, count, generation,
     crc, updated_ms) = _HDR.unpack_from(raw, 0)
    dictionary.update({
        "magic": _decode_magic(magic),
        "magic_hex": magic.hex(),
        "ver": int(ver),
        "hdr_size": int(hdr_size),
        "rec_size": int(rec_size),
        "reserved": int(reserved),
        "count": int(count),
        "generation": int(generation),
        "crc": int(crc),
        "updated_ms": int(updated_ms),
    })

    if magic != MAGIC:
        add("error", "bad_magic", f"magic 唔對：{magic!r}（預期 {MAGIC!r}）")
        return _finish(False, dictionary, [], count, issues, len(raw))

    structural_bad = False
    if int(ver) != VER:
        add("error", "bad_version", f"NCDICT 版本 {int(ver)}（只識 {VER}）")
        structural_bad = True
    if int(hdr_size) != HDR_SIZE:
        add("error", "bad_hdr_size", f"hdr_size={int(hdr_size)}（預期 {HDR_SIZE}）")
        structural_bad = True
    if int(rec_size) != REC_SIZE:
        add("error", "bad_rec_size", f"rec_size={int(rec_size)}（預期 {REC_SIZE}）")
        structural_bad = True
    if int(reserved) != 0:
        add("warn", "reserved_nonzero", f"reserved={int(reserved)}（預期 0）")
    if int(count) > MAX_ENTRIES:
        add("error", "too_many_entries", f"count={int(count)} > 上限 {MAX_ENTRIES}")
        structural_bad = True

    if structural_bad:
        return _finish(False, dictionary, [], int(count), issues, len(raw))

    rec_bytes = int(count) * REC_SIZE
    avail = len(raw) - HDR_SIZE
    complete = avail >= rec_bytes
    if not complete:
        add("error", "truncated",
            f"記錄區唔夠長：要 {rec_bytes} B，實際得 {max(0, avail)} B（count={int(count)}）")
        rec_count = max(0, avail // REC_SIZE)
    else:
        rec_count = int(count)
        extra = avail - rec_bytes
        if extra > 0:
            add("warn", "trailing_bytes", f"檔尾多咗 {extra} B（CRC 只覆蓋 count*rec_size）")

    crc_ok: bool | None = None
    if complete:
        calc = zlib.crc32(raw[HDR_SIZE:HDR_SIZE + rec_bytes]) & 0xFFFFFFFF
        crc_ok = bool(calc == int(crc))
        if not crc_ok and int(count) > 0:
            add("error", "bad_crc",
                f"記錄 CRC 唔對：header 寫 0x{int(crc):08x}，計到 0x{calc:08x}")
        elif not crc_ok:
            add("warn", "crc_nonzero_empty",
                f"count=0 但 header crc=0x{int(crc):08x}（預期 0）")
        dictionary["crc_ok"] = crc_ok
        dictionary["records_trusted"] = bool(crc_ok)
    else:
        dictionary["crc_ok"] = False
        dictionary["records_trusted"] = False

    entries: list[dict[str, Any]] = []
    seen: dict[tuple[int, int], int] = {}
    for i in range(rec_count):
        rec = raw[HDR_SIZE + i * REC_SIZE:HDR_SIZE + (i + 1) * REC_SIZE]
        entry = _make_entry(i, rec, issues)
        if entry is None:
            continue
        key = (entry["kind"], entry["id"])
        if key in seen:
            issues.append({
                "level": "error", "code": "duplicate_key", "index": i,
                "msg": f"第 {i} 筆 (kind={entry['kind_name']}, id={entry['id']}) 重複（第一次喺第 {seen[key]} 筆）",
            })
            continue
        seen[key] = i
        entries.append(entry)

    ok = not any(it.get("level") == "error" for it in issues)
    if not complete:
        ok = False
    dictionary["ok"] = ok
    return _finish(ok, dictionary, entries, int(count), issues, len(raw))


def validate(blob: bytes | bytearray | memoryview) -> dict[str, Any]:
    """`parse()` 的別名（語意上係 validator）。"""
    return parse(blob)


def errors(result: dict[str, Any]) -> list[dict[str, Any]]:
    return [it for it in (result.get("issues") or []) if it.get("level") == "error"]


def warnings(result: dict[str, Any]) -> list[dict[str, Any]]:
    return [it for it in (result.get("issues") or []) if it.get("level") == "warn"]


# ── fixture／測試用 encoder（同 parse 對稱）───────────────────────────────
def encode(entries: list[dict[str, Any]], *, generation: int = 0,
           updated_ms: int = 0) -> bytes:
    """把 parser 形狀（或最少欄位）的 entries 砌成 NCDICT v1 bytes。

    只為測試／工具整 fixture；唔會驗 payload 名安全（要整壞 fixture 都得），
    但會照 firmware 方式截 payload 做 31 B ＋ NUL。
    """
    body = bytearray()
    for e in entries:
        attr = list(e.get("attr") or e.get("attrs") or [])[:4]
        attr += [0] * (4 - len(attr))
        payload = str(e.get("payload", "") or "").encode("utf-8")[:PAYLOAD_NAME_MAX]
        body += _REC.pack(
            int(e.get("kind", 0)), int(e.get("flags", 0)),
            int(e.get("owner", 0)), int(e.get("state", 0)),
            int(e.get("payload_ver", 0)), int(e.get("id", 0)),
            int(e.get("source_fp", 0)), int(e.get("payload_size", 0)),
            int(e.get("payload_crc", 0)), int(e.get("gen", 0)),
            int(e.get("built_us", 0)), int(e.get("updated_ms", 0)),
            int(attr[0]), int(attr[1]), int(attr[2]), int(attr[3]),
            payload,
        )
    crc = zlib.crc32(body) & 0xFFFFFFFF if body else 0
    hdr = _HDR.pack(
        MAGIC, VER, HDR_SIZE, REC_SIZE, 0, len(entries),
        int(generation) & 0xFFFFFFFF, crc, int(updated_ms) & 0xFFFFFFFF,
    )
    return hdr + bytes(body)
