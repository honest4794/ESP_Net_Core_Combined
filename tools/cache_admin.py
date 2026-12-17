#!/usr/bin/env python3
"""cache_admin.py — 統一 cache key 字典（NCDICT v1）＋ `.ncst` payload 離線檢查工具。

Option A 之後所有 cache 檔都係 `/data/cache/*.ncst`：
  · `keys.ncst` = NCDICT v1 共用字典（fixed 9＋dynamic MODE／LAYOUT）；
  · payload = ID-addressed `.ncst`（cfg／state／store／ui_registry／schedule／modes／
 names／manifest／tft／layout_<mode_id:04x>）；
  · TFT：kind `tft`（11）／owner `tft`（10）／fixed 9／payload `tft.ncst`
（NCTFT ver 1：48 B header＋N 個 profile entry；boot 由 `/data/tft/*.json` 打包，
多 profile cache；見 `ports/panels/README.md`）；
  · 舊 `.ncc`／`.ncr`／`.layout`／`.ncd` 已退役，目錄模式會 warn。

用法（唔使板；純 Python stdlib；只讀檔）：

  # 1) 只睇字典（header／entries／CRC／flags／kinds／owners／issues）
  python3 tools/cache_admin.py /cache/keys.ncst

  # 2) 下載成個 cache 目錄，cross-check 字典＋payload＋legacy（manifest.ncst 當 payload 驗 format）
  python3 tools/cache_admin.py /path/to/cache_dir

  # 3) 單一或多個 payload
  python3 tools/cache_admin.py /cache/cfg.ncst /cache/ui_registry.ncst
  python3 tools/cache_admin.py /cache/tft.ncst
  python3 tools/cache_admin.py /cache/layout_0001.ncst

  # 4) 內建 fixture selftest（唔需要任何裝置檔）
  python3 tools/cache_admin.py --selftest

由板下載（WebMaster API 可直接拿；或用 tools/nc4_file.py）：

  python3 tools/nc4_file.py --port <PORT> get /cache/keys.ncst ./keys.ncst
  python3 tools/cache_admin.py ./keys.ncst

目錄模式行為：
  · 搵 keys.ncst；parse／validate NCDICT（header、CRC、records、fixed drift、flags）；
  · 逐 entry 檢查 payload 存在／大小／magic／ver／header CRC（known formats）／payload CRC；
  · layout header key 要等於字典 source_fp；
  · 列出唔屬於字典嘅 orphan `.ncst`；warn legacy `.ncc`／`.ncr`／`.layout`／`.ncd`；
  · 空 state 但缺 fixed payload 唔當 error（同 WebMaster verify 語義一致）；
  · 有 error → 非 0 exit；legacy／warning → warn 但可以 exit 0。

Exit code：0 = 全部有效（容許 warning）；1 = 有 invalid input／validation error；
2 = CLI 用法錯誤。
"""

from __future__ import annotations

import argparse
import contextlib
import json
import re
import shutil
import struct
import sys
import tempfile
import uuid
import zlib
from pathlib import Path
from typing import Any, Callable

TOOL_VERSION = "2.0"

# ── NCDICT v1 constants（同 firmware nc_cache_dict.h／nccachedict.py）────────
NCDICT_MAGIC = b"NCDICT\0\0"
NCDICT_VER = 1
NCDICT_HDR = 32
NCDICT_REC = 84
NCDICT_MAX_ENTRIES = 1024
PAYLOAD_FIELD_MAX = 32

# ── kinds（nc_cache_kind_t）──────────────────────────────────────────────
KIND_NAMES: dict[int, str] = {
    0: "none",
    1: "cfg",
    2: "state",
    3: "store",
    4: "ui_registry",
    5: "schedule",
    6: "mode_catalog",
    7: "name_dict",
    8: "file_index",
    9: "layout",
    10: "mode",
    11: "tft",
}
KIND_ORDER = [
    "cfg", "state", "store", "ui_registry", "schedule",
    "mode_catalog", "name_dict", "file_index", "layout", "mode", "tft",
]
KIND_FIXED = {1, 2, 3, 4, 5, 6, 7, 8, 11}

# ── flags（nc_cache_dict.h）───────────────────────────────────────────────
F_PREDECLARED = 1 << 0
F_PINNED = 1 << 1
F_DYNAMIC = 1 << 2
F_EVICTABLE = 1 << 3
F_AUTHORITATIVE = 1 << 4
F_INDEX = 1 << 5
F_DERIVED = 1 << 6
FLAG_ROWS = [
    (F_PREDECLARED, "predeclared"),
    (F_PINNED, "pinned"),
    (F_DYNAMIC, "dynamic"),
    (F_EVICTABLE, "evictable"),
    (F_AUTHORITATIVE, "authoritative"),
    (F_INDEX, "index"),
    (F_DERIVED, "derived"),
]
KNOWN_FLAGS = 0
for _bit, _name in FLAG_ROWS:
    KNOWN_FLAGS |= _bit

# ── owner／state ──────────────────────────────────────────────────────────
OWNER_NAMES: dict[int, str] = {
    0: "none", 1: "boot", 2: "lvgl", 3: "pixel_paint", 4: "pixel_effect",
    5: "mode", 6: "file_action", 7: "state", 8: "sched", 9: "test", 10: "tft",
}
STATE_NAMES: dict[int, str] = {0: "empty", 1: "valid", 2: "stale", 3: "default"}

# ── fixed descriptors（同 nc_cache_dict.c k_fixed[]）───────────────────────
# kind -> (payload, owner, flags, payload_ver)
FIXED: dict[int, dict[str, Any]] = {
    1: {"payload": "cfg.ncst", "owner": 1, "flags": F_PREDECLARED | F_DERIVED, "ver": 2},
    2: {"payload": "state.ncst", "owner": 7, "flags": F_PREDECLARED | F_DERIVED, "ver": 2},
    3: {"payload": "store.ncst", "owner": 7,
        "flags": F_PREDECLARED | F_PINNED | F_AUTHORITATIVE, "ver": 2},
    4: {"payload": "ui_registry.ncst", "owner": 2, "flags": F_PREDECLARED | F_DERIVED, "ver": 2},
    5: {"payload": "schedule.ncst", "owner": 8, "flags": F_PREDECLARED | F_DERIVED, "ver": 1},
    6: {"payload": "modes.ncst", "owner": 5, "flags": F_PREDECLARED | F_DERIVED, "ver": 3},
    7: {"payload": "names.ncst", "owner": 3, "flags": F_PREDECLARED | F_DERIVED, "ver": 1},
    8: {"payload": "manifest.ncst", "owner": 6,
        "flags": F_PREDECLARED | F_DERIVED | F_INDEX, "ver": 1},
    11: {"payload": "tft.ncst", "owner": 10,
         "flags": F_PREDECLARED | F_DERIVED, "ver": 1},
}
MODE_ATTR_LABELS = ["name_id", "mapping_id", "assets_hash", "layout_key"]

WEB_PAYLOAD_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._-]{0,30}$")
LEGACY_SUFFIXES = (
    ".ncc", ".ncr", ".layout", ".ncd",
    ".ncc.bak", ".ncc.tmp", ".ncr.bak", ".ncr.tmp",
)
IGNORED_DIR_SUFFIXES = (".tmp", ".bak", ".part", ".esptmp")

# ── 細工具 ────────────────────────────────────────────────────────────────
def _crc32(data: bytes) -> int:
    return zlib.crc32(data) & 0xFFFFFFFF


def _hex32(v: int) -> str:
    return f"0x{int(v) & 0xFFFFFFFF:08x}"


def _u16(b: bytes, off: int) -> int:
    return struct.unpack_from("<H", b, off)[0]


def _u32(b: bytes, off: int) -> int:
    return struct.unpack_from("<I", b, off)[0]


def _add_issue(issues: list[dict[str, Any]], level: str, code: str, msg: str,
               **extra: Any) -> None:
    item: dict[str, Any] = {"level": level, "code": code, "msg": msg}
    item.update(extra)
    issues.append(item)


def _flag_names(flags: int) -> list[str]:
    return [name for bit, name in FLAG_ROWS if flags & bit]


def _flag_text(flags: int) -> str:
    names = _flag_names(flags)
    rest = flags & ~KNOWN_FLAGS & 0xFFFF
    if rest:
        names.append(f"0x{rest:x}")
    return "|".join(names) if names else "-"


def _payload_name_ok(name: str) -> bool:
    """同 firmware payload_name_ok()：empty 允許；<32 B；冇 / \\ ..；唔可以 / 開頭。"""
    if name == "":
        return True
    if len(name) >= PAYLOAD_FIELD_MAX or name.startswith("/"):
        return False
    if "/" in name or "\\" in name or ".." in name:
        return False
    return True


class _Rep:
    """一個 payload validator 嘅工作報告。"""

    def __init__(self, fmt: str, kind: str, ver: int | None,
                 current_ver: int | None) -> None:
        self.fmt = fmt
        self.kind = kind
        self.ver = ver
        self.current_ver = current_ver
        self.fields: dict[str, Any] = {}
        self.checks: list[dict[str, Any]] = []
        self.issues: list[dict[str, Any]] = []

    def check(self, name: str, ok: bool, detail: str = "") -> bool:
        self.checks.append({"name": name, "ok": bool(ok), "detail": detail})
        return bool(ok)

    def err(self, code: str, msg: str, **extra: Any) -> None:
        _add_issue(self.issues, "error", code, msg, **extra)

    def warn(self, code: str, msg: str, **extra: Any) -> None:
        _add_issue(self.issues, "warn", code, msg, **extra)


# ── payload parsers／validators ───────────────────────────────────────────
# 每個 parser 只做格式驗證；magic／expected kind／ver cross-check 由
# validate_payload() 做。

def _parse_cfg(data: bytes) -> _Rep:
    r = _Rep("nccfg", "cfg", None, 2)
    if len(data) < 76:
        r.err("short_header", f"NCCFGC header 太短：{len(data)} B < 76 B")
        return r
    (magic, ver, hdr_size, key_all, key_hw_drv, n_files, payload_bytes,
     total_bytes, crc) = struct.unpack_from("<8sHHIIIIII", data, 0)
    sizes = list(struct.unpack_from("<10I", data, 36))
    r.ver = int(ver)
    r.fields = {
        "hdr_size": int(hdr_size), "key_all": int(key_all),
        "key_hw_drv": int(key_hw_drv), "n_files": int(n_files),
        "payload_bytes": int(payload_bytes), "total_bytes": int(total_bytes),
        "crc": int(crc), "sizes": sizes,
    }
    r.check("magic", magic == b"NCCFGC\0\0")
    r.check("ver", int(ver) == 2, f"ver={int(ver)}（預期 2）")
    r.check("hdr_size", int(hdr_size) == 76, f"hdr_size={int(hdr_size)}（預期 76）")
    r.check("total_bytes", int(total_bytes) == len(data),
            f"header total_bytes={int(total_bytes)}，實際 {len(data)}")
    r.check("payload_bytes", int(payload_bytes) == len(data) - 76,
            f"header payload_bytes={int(payload_bytes)}，實際 {len(data) - 76}")
    r.check("sizes_sum", sum(sizes) == int(payload_bytes),
            f"sum(sizes)={sum(sizes)}，payload_bytes={int(payload_bytes)}")
    payload = data[76:]
    got_crc = _crc32(payload)
    r.check("payload_crc", got_crc == int(crc),
            f"header={_hex32(crc)}，計到={_hex32(got_crc)}")
    if magic != b"NCCFGC\0\0":
        r.err("bad_magic", "magic 唔係 NCCFGC\\0\\0")
    if int(ver) != 2:
        r.err("bad_version", f"NCCFGC 版本 {int(ver)}（只支援 2）")
    if int(hdr_size) != 76:
        r.err("bad_header_size", f"hdr_size={int(hdr_size)}（預期 76）")
    if int(total_bytes) != len(data) or int(payload_bytes) != len(data) - 76:
        r.err("bad_length", "NCCFGC 長度欄位同實際檔大細唔夾")
    if sum(sizes) != int(payload_bytes):
        r.err("bad_sizes", f"sizes[] 總和 {sum(sizes)} != payload_bytes {int(payload_bytes)}")
    if got_crc != int(crc):
        r.err("payload_crc", f"payload CRC 唔對：header={_hex32(crc)}，計到={_hex32(got_crc)}")
    return r


def _parse_envelope(data: bytes, magic: bytes, fmt: str, kind: str) -> _Rep:
    r = _Rep(fmt, kind, None, 2)
    if len(data) < 30:
        r.err("short_header", f"{magic.decode('ascii', 'replace').rstrip(chr(0))} header 太短：{len(data)} B < 30 B")
        return r
    (got_magic, ver, flags, count, file_fp, src_hash, payload_len,
     payload_crc) = struct.unpack_from("<8sHHHIIII", data, 0)
    r.ver = int(ver)
    r.fields = {
        "flags": int(flags), "count": int(count),
        "file_fp": int(file_fp), "src_hash": int(src_hash),
        "payload_len": int(payload_len), "payload_crc": int(payload_crc),
    }
    if kind == "store":
        r.fields["store_gen"] = int(flags)
    r.check("magic", got_magic == magic)
    r.check("ver", int(ver) == 2, f"ver={int(ver)}（預期 2）")
    r.check("payload_len", int(payload_len) == len(data) - 30,
            f"header payload_len={int(payload_len)}，實際 {len(data) - 30}")
    payload = data[30:]
    got_crc = _crc32(payload)
    r.check("payload_crc", got_crc == int(payload_crc),
            f"header={_hex32(payload_crc)}，計到={_hex32(got_crc)}")
    if got_magic != magic:
        r.err("bad_magic", f"magic 唔係 {magic.decode('ascii', 'replace').rstrip(chr(0))}")
    if int(ver) != 2:
        r.err("bad_version", f"{fmt} 版本 {int(ver)}（只支援 2）")
    if int(payload_len) != len(data) - 30:
        r.err("bad_length", f"payload_len={int(payload_len)} != {len(data) - 30}")
    if got_crc != int(payload_crc):
        r.err("payload_crc", f"payload CRC 唔對：header={_hex32(payload_crc)}，計到={_hex32(got_crc)}")
    return r


def _parse_state(data: bytes) -> _Rep:
    return _parse_envelope(data, b"NCSTATE\0", "ncstate", "state")


def _parse_store(data: bytes) -> _Rep:
    return _parse_envelope(data, b"NCSTORE\0", "ncstore", "store")


def _parse_ncred(data: bytes) -> _Rep:
    r = _Rep("ncred", "ui_registry", None, 2)
    if len(data) < 32:
        r.err("short_header", f"NCRED header 太短：{len(data)} B < 32 B")
        return r
    (magic, ver, codec, rsv, src_size, src_mtime, payload_len,
     payload_crc, hdr_crc) = struct.unpack_from("<8sHBBIIIII", data, 0)
    r.ver = int(ver)
    r.fields = {
        "codec": int(codec), "reserved": int(rsv), "src_size": int(src_size),
        "src_mtime": int(src_mtime), "payload_len": int(payload_len),
        "payload_crc": int(payload_crc), "hdr_crc": int(hdr_crc),
    }
    r.check("magic", magic == b"NCRED\0\0\0")
    r.check("ver", int(ver) == 2, f"ver={int(ver)}（預期 2）")
    got_hdrcrc = _crc32(data[:28])
    r.check("header_crc", got_hdrcrc == int(hdr_crc),
            f"header={_hex32(hdr_crc)}，計到={_hex32(got_hdrcrc)}")
    r.check("payload_len", int(payload_len) == len(data) - 32,
            f"header payload_len={int(payload_len)}，實際 {len(data) - 32}")
    payload = data[32:]
    got_pcrc = _crc32(payload)
    r.check("payload_crc", got_pcrc == int(payload_crc),
            f"header={_hex32(payload_crc)}，計到={_hex32(got_pcrc)}")
    if magic != b"NCRED\0\0\0":
        r.err("bad_magic", "magic 唔係 NCRED\\0\\0\\0")
    if int(ver) != 2:
        r.err("bad_version", f"NCRED 版本 {int(ver)}（只支援 2）")
    if int(codec) != 0:
        r.warn("unsupported_codec", f"codec={int(codec)}（firmware 只支援 0=none）")
    if int(rsv) != 0:
        r.warn("reserved_nonzero", f"reserved={int(rsv)}（預期 0）")
    if got_hdrcrc != int(hdr_crc):
        r.err("header_crc", f"header CRC 唔對：header={_hex32(hdr_crc)}，計到={_hex32(got_hdrcrc)}")
    if int(payload_len) != len(data) - 32:
        r.err("bad_length", f"payload_len={int(payload_len)} != {len(data) - 32}")
    if got_pcrc != int(payload_crc):
        r.err("payload_crc", f"payload CRC 唔對：header={_hex32(payload_crc)}，計到={_hex32(got_pcrc)}")
    return r


def _parse_sched(data: bytes) -> _Rep:
    r = _Rep("ncsched", "schedule", None, 1)
    if len(data) < 32:
        r.err("short_header", f"NCSCHED header 太短：{len(data)} B < 32 B")
        return r
    (magic, ver, n_items, repeat, rsv, src_size, src_mtime, frames_len,
     crc) = struct.unpack_from("<8sHHhHIIII", data, 0)
    r.ver = int(ver)
    r.fields = {
        "n_items": int(n_items), "repeat": int(repeat), "reserved": int(rsv),
        "src_size": int(src_size), "src_mtime": int(src_mtime),
        "frames_len": int(frames_len), "crc": int(crc),
    }
    r.check("magic", magic == b"NCSCHED\0")
    r.check("ver", int(ver) == 1, f"ver={int(ver)}（預期 1）")
    expect_len = 32 + int(n_items) * 8 + int(frames_len)
    r.check("length", expect_len == len(data),
            f"expect={expect_len}（32 + {int(n_items)}×8 + {int(frames_len)}），實際 {len(data)}")
    items_ok = True
    off = 0
    for i in range(int(n_items)):
        base = 32 + i * 8
        if base + 8 > len(data):
            items_ok = False
            break
        ms, foff, flen = struct.unpack_from("<IHH", data, base)
        if foff != off or flen < 13 or foff + flen > int(frames_len):
            items_ok = False
            break
        off = foff + flen
    if off != int(frames_len):
        items_ok = False
    r.check("items", items_ok,
            f"item 表範圍／順序唔啱（n={int(n_items)}、frames_len={int(frames_len)}）")
    if len(data) >= 32:
        body = data[:28] + data[32:]
        got = _crc32(body)
    else:
        got = 0
    r.check("blob_crc", got == int(crc),
            f"header={_hex32(crc)}，計到={_hex32(got)}")
    if magic != b"NCSCHED\0":
        r.err("bad_magic", "magic 唔係 NCSCHED\\0")
    if int(ver) != 1:
        r.err("bad_version", f"NCSCHED 版本 {int(ver)}（只支援 1）")
    if expect_len != len(data):
        r.err("bad_length", f"預期 {expect_len} B，實際 {len(data)} B")
    if not items_ok:
        r.err("bad_items", "NCSCHED item 表範圍／順序／幀長度唔合法")
    if got != int(crc):
        r.err("blob_crc", f"NCSCHED CRC 唔對：header={_hex32(crc)}，計到={_hex32(got)}")
    return r


def _parse_modes(data: bytes) -> _Rep:
    r = _Rep("ncmodes", "mode_catalog", None, 3)
    if len(data) < 20:
        r.err("short_header", f"NCMODES header 太短：{len(data)} B < 20 B")
        return r
    magic, ver, source, rsv, count, records_crc = struct.unpack_from("<8sHBBII", data, 0)
    r.ver = int(ver)
    r.fields = {
        "source": int(source), "reserved": int(rsv), "count": int(count),
        "records_crc": int(records_crc),
    }
    r.check("magic", magic == b"NCMODES\0")
    r.check("ver", int(ver) in (1, 2, 3), f"ver={int(ver)}（支援 1／2／3）")
    if int(rsv) != 0:
        r.warn("reserved_nonzero", f"reserved={int(rsv)}（預期 0）")
    if int(ver) < 3:
        r.warn("old_version", f"NCMODES ver {int(ver)}（現行 3；firmware 讀得但會重寫 ver 3）")
    records = data[20:]
    got = _crc32(records)
    r.check("records_crc", got == int(records_crc),
            f"header={_hex32(records_crc)}，計到={_hex32(got)}")
    names: list[str] = []
    parse_ok = True
    off = 0
    if int(count) > 64:
        parse_ok = False
    if parse_ok:
        for _i in range(int(count)):
            if off + 3 > len(records):
                parse_ok = False
                break
            if int(ver) >= 3:
                if off + 9 > len(records):
                    parse_ok = False
                    break
                name_len = records[off + 8]
                name_off = off + 9
            elif int(ver) == 2:
                if off + 7 > len(records):
                    parse_ok = False
                    break
                name_len = records[off + 6]
                name_off = off + 7
            else:
                name_len = records[off + 2]
                name_off = off + 3
            if name_len > 32 or name_off + name_len > len(records):
                parse_ok = False
                break
            names.append(records[name_off:name_off + name_len].decode("utf-8", "replace"))
            off = name_off + name_len
    if parse_ok and off != len(records):
        parse_ok = False
    r.check("records", parse_ok, f"record 結構／範圍唔啱（count={int(count)}）")
    r.fields["names"] = names
    if magic != b"NCMODES\0":
        r.err("bad_magic", "magic 唔係 NCMODES\\0")
    if int(ver) not in (1, 2, 3):
        r.err("bad_version", f"NCMODES 版本 {int(ver)}（只支援 1／2／3）")
    if int(count) > 64:
        r.err("too_many_records", f"count={int(count)} > 64")
    if got != int(records_crc):
        r.err("records_crc", f"records CRC 唔對：header={_hex32(records_crc)}，計到={_hex32(got)}")
    if not parse_ok:
        r.err("bad_records", "NCMODES record 結構／長度唔合法")
    return r


def _parse_names(data: bytes) -> _Rep:
    r = _Rep("ncnames", "name_dict", None, 1)
    if len(data) < 24:
        r.err("short_header", f"NCNAMES header 太短：{len(data)} B < 24 B")
        return r
    magic, ver, flags, count, strings_bytes, payload_crc = struct.unpack_from(
        "<8sHHIII", data, 0)
    r.ver = int(ver)
    r.fields = {
        "flags": int(flags), "count": int(count),
        "strings_bytes": int(strings_bytes), "payload_crc": int(payload_crc),
    }
    r.check("magic", magic == b"NCNAMES\0")
    r.check("ver", int(ver) == 1, f"ver={int(ver)}（預期 1）")
    r.check("strings_bytes", int(strings_bytes) == len(data) - 24,
            f"header={int(strings_bytes)}，實際 {len(data) - 24}")
    payload = data[24:]
    got = _crc32(payload)
    r.check("payload_crc", got == int(payload_crc),
            f"header={_hex32(payload_crc)}，計到={_hex32(got)}")
    names: list[str] = []
    parse_ok = True
    off = 0
    for i in range(int(count)):
        if off + 8 > len(payload):
            parse_ok = False
            break
        eid = _u32(payload, off)
        elen = _u16(payload, off + 4)
        off += 8
        if eid != i or off + elen > len(payload):
            parse_ok = False
            break
        names.append(payload[off:off + elen].decode("utf-8", "replace"))
        off += elen
    if parse_ok and off != len(payload):
        parse_ok = False
    r.check("records", parse_ok, f"record（id 順序／長度）唔啱（count={int(count)}）")
    r.fields["names"] = names
    if magic != b"NCNAMES\0":
        r.err("bad_magic", "magic 唔係 NCNAMES\\0")
    if int(ver) != 1:
        r.err("bad_version", f"NCNAMES 版本 {int(ver)}（只支援 1）")
    if int(count) == 0:
        r.err("empty_dict", "count=0（firmware 會當壞檔）")
    if int(strings_bytes) != len(data) - 24:
        r.err("bad_length", f"strings_bytes={int(strings_bytes)} != {len(data) - 24}")
    if got != int(payload_crc):
        r.err("payload_crc", f"payload CRC 唔對：header={_hex32(payload_crc)}，計到={_hex32(got)}")
    if not parse_ok:
        r.err("bad_records", "NCNAMES record 結構／id 順序／長度唔合法")
    return r


def _parse_manif(data: bytes) -> _Rep:
    r = _Rep("ncmanif", "file_index", None, 1)
    if len(data) < 16:
        r.err("short_header", f"NCMANIF header 太短：{len(data)} B < 16 B")
        return r
    magic, ver, rsv16, rsv32 = struct.unpack_from("<8sHHI", data, 0)
    r.ver = int(ver)
    r.fields = {
        "reserved16": int(rsv16), "reserved32": int(rsv32),
        "records": 0, "set": 0, "del": 0, "flag": 0, "entries": [],
    }
    r.check("magic", magic == b"NCMANIF\0")
    r.check("ver", int(ver) == 1, f"ver={int(ver)}（預期 1）")
    if int(rsv16) != 0 or int(rsv32) != 0:
        r.warn("reserved_nonzero", f"reserved={int(rsv16)}/{int(rsv32)}（預期 0／0）")
    entries: list[dict[str, Any]] = []
    off = 16
    parse_ok = True
    stop_code = "bad_record"
    while off < len(data):
        if off + 3 > len(data):
            parse_ok = False
            break
        rtype = data[off]
        plen = _u16(data, off + 1)
        if plen == 0 or plen > 192:
            parse_ok = False
            break
        if rtype == 1:
            paylen = 37
        elif rtype == 2:
            paylen = 0
        elif rtype == 3:
            paylen = 1
        else:
            parse_ok = False
            break
        end = off + 3 + plen + paylen + 4
        if end > len(data):
            parse_ok = False
            break
        body = data[off:end - 4]
        got = _crc32(body)
        stored = _u32(data, end - 4)
        if got != stored:
            parse_ok = False
            stop_code = "record_crc"
            break
        path_raw = data[off + 3:off + 3 + plen]
        if not path_raw or path_raw[0:1] != b"/" or b"\0" in path_raw:
            parse_ok = False
            stop_code = "bad_path"
            break
        path = path_raw.decode("utf-8", "replace")
        ent: dict[str, Any] = {"type": rtype, "path": path}
        if rtype == 1:
            p = off + 3 + plen
            ent["size"] = _u32(data, p)
            ent["sha256"] = data[p + 4:p + 36].hex()
            ent["flags"] = data[p + 36]
            r.fields["set"] += 1
        elif rtype == 3:
            ent["flags"] = data[off + 3 + plen]
            r.fields["flag"] += 1
        else:
            r.fields["del"] += 1
        r.fields["records"] += 1
        entries.append(ent)
        off = end
    if parse_ok and off != len(data):
        parse_ok = False
    r.fields["entries"] = entries
    r.check("records", parse_ok,
            f"records={r.fields['records']}；parse={'OK' if parse_ok else 'BAD'}")
    if magic != b"NCMANIF\0":
        r.err("bad_magic", "magic 唔係 NCMANIF\\0")
    if int(ver) != 1:
        r.err("bad_version", f"NCMANIF 版本 {int(ver)}（只支援 1）")
    if not parse_ok:
        r.err(stop_code, "NCMANIF record 壞／截斷／CRC 唔對／path 唔合法")
    return r


def _parse_layout(data: bytes) -> _Rep:
    r = _Rep("nclayout", "layout", None, 5)
    if len(data) < 44:
        r.err("short_header", f"NCLAYOUT header 太短：{len(data)} B < 44 B")
        return r
    (magic, ver, key, px, naprog, njobs, nruns, nvals, payload_bytes,
     crc) = struct.unpack_from("<8s9I", data, 0)
    r.ver = int(ver)
    r.fields = {
        "key": int(key), "px": int(px), "naprog": int(naprog),
        "njobs": int(njobs), "nruns": int(nruns), "nvals": int(nvals),
        "payload_bytes": int(payload_bytes), "crc": int(crc),
    }
    r.check("magic", magic == b"NCLAYOUT")
    r.check("ver", int(ver) == 5, f"ver={int(ver)}（預期 5）")
    r.check("payload_bytes", int(payload_bytes) == len(data) - 44,
            f"header payload_bytes={int(payload_bytes)}，實際 {len(data) - 44}")
    payload = data[44:]
    got = _crc32(payload)
    r.check("payload_crc", got == int(crc),
            f"header={_hex32(crc)}，計到={_hex32(got)}")
    if magic != b"NCLAYOUT":
        r.err("bad_magic", "magic 唔係 NCLAYOUT")
    if int(ver) != 5:
        r.err("bad_version", f"NCLAYOUT 版本 {int(ver)}（只支援 5）")
    if int(payload_bytes) != len(data) - 44:
        r.err("bad_length", f"payload_bytes={int(payload_bytes)} != {len(data) - 44}")
    if got != int(crc):
        r.err("payload_crc", f"payload CRC 唔對：header={_hex32(crc)}，計到={_hex32(got)}")
    return r


def _parse_tft(data: bytes) -> _Rep:
    """NCTFT ver 1：48 B header＋N 個 {profile, source_crc, json_len, json_crc, JSON}。"""
    r = _Rep("nctft", "tft", None, 1)
    if len(data) < 48:
        r.err("short_header", f"NCTFT header 太短：{len(data)} B < 48 B")
        return r
    magic, ver, hdr_size, count, rsv, payload_len, payload_crc = struct.unpack_from(
        "<8sHHHHII", data, 0)
    r.ver = int(ver)
    r.fields = {
        "hdr_size": int(hdr_size), "count": int(count), "payload_len": int(payload_len),
        "payload_crc": int(payload_crc), "profiles": [],
    }
    r.check("magic", magic == b"NCTFT\0\0\0")
    r.check("ver", int(ver) == 1, f"ver={int(ver)}（預期 1）")
    r.check("hdr_size", int(hdr_size) == 48, f"hdr_size={int(hdr_size)}（預期 48）")
    r.check("count", 0 <= int(count) <= 32, f"count={int(count)}（預期 0..32）")
    r.check("payload_len", int(payload_len) == len(data) - 48,
            f"header payload_len={int(payload_len)}，實際 {len(data) - 48}")
    body = data[48:48 + int(payload_len)]
    got_crc = _crc32(body)
    r.check("payload_crc", got_crc == int(payload_crc),
            f"header={_hex32(payload_crc)}，計到={_hex32(got_crc)}")
    if magic != b"NCTFT\0\0\0":
        r.err("bad_magic", "magic 唔係 NCTFT\\0\\0\\0")
    if int(ver) != 1:
        r.err("bad_version", f"NCTFT 版本 {int(ver)}（只支援 1）")
    if int(hdr_size) != 48:
        r.err("bad_header_size", f"hdr_size={int(hdr_size)}（預期 48）")
    if not (0 <= int(count) <= 32):
        r.err("bad_count", f"count={int(count)}")
    if int(payload_len) != len(data) - 48:
        r.err("bad_length", f"檔大細 {len(data)} != 48+payload_len {48 + int(payload_len)}")
    if got_crc != int(payload_crc):
        r.err("payload_crc", f"payload CRC 唔對：header={_hex32(payload_crc)}，計到={_hex32(got_crc)}")
    off = 48
    seen: set[str] = set()
    for i in range(int(count)):
        if off + 36 > len(data):
            r.err("truncated_entry", f"entry[{i}] header 越界（off={off}）")
            break
        prof_raw = data[off:off + 24]
        prof = prof_raw.split(b"\0", 1)[0].decode("utf-8", "replace")
        src_crc, json_len, json_crc = struct.unpack_from("<III", data, off + 24)
        json = data[off + 36:off + 36 + int(json_len)]
        r.fields["profiles"].append(prof)
        ok_entry = True
        if re.fullmatch(r"[A-Za-z0-9_-]{1,23}", prof) is None:
            r.err("bad_profile", f"entry[{i}] profile 唔合法：{prof!r}")
            ok_entry = False
        if prof in seen:
            r.err("dup_profile", f"entry[{i}] profile 重複：{prof!r}")
            ok_entry = False
        seen.add(prof)
        if not (0 < int(json_len) <= 16384):
            r.err("bad_json_len", f"entry[{i}] json_len={int(json_len)}")
            ok_entry = False
        if off + 36 + int(json_len) > len(data):
            r.err("truncated_entry", f"entry[{i}] JSON 越界")
            break
        got_jc = _crc32(json)
        if got_jc != int(json_crc):
            r.err("json_crc",
                  f"entry[{i}] JSON CRC 唔對：header={_hex32(json_crc)}，計到={_hex32(got_jc)}")
            ok_entry = False
        r.check(f"entry[{i}].{prof}", ok_entry,
                f"src={_hex32(src_crc)} len={int(json_len)}")
        off += 36 + int(json_len)
    if off != len(data):
        r.err("bad_length", f"entry 總長 {off} != 檔大細 {len(data)}")
    return r


FORMATS: dict[bytes, dict[str, Any]] = {
    b"NCCFGC\0\0": {"format": "nccfg", "kind": "cfg", "parser": _parse_cfg},
    b"NCSTATE\0": {"format": "ncstate", "kind": "state", "parser": _parse_state},
    b"NCSTORE\0": {"format": "ncstore", "kind": "store", "parser": _parse_store},
    b"NCRED\0\0\0": {"format": "ncred", "kind": "ui_registry", "parser": _parse_ncred},
    b"NCSCHED\0": {"format": "ncsched", "kind": "schedule", "parser": _parse_sched},
    b"NCMODES\0": {"format": "ncmodes", "kind": "mode_catalog", "parser": _parse_modes},
    b"NCNAMES\0": {"format": "ncnames", "kind": "name_dict", "parser": _parse_names},
    b"NCMANIF\0": {"format": "ncmanif", "kind": "file_index", "parser": _parse_manif},
    b"NCLAYOUT": {"format": "nclayout", "kind": "layout", "parser": _parse_layout},
    b"NCTFT\0\0\0": {"format": "nctft", "kind": "tft", "parser": _parse_tft},
}
KIND_FORMAT = {row["kind"]: row["format"] for row in FORMATS.values()}


def validate_payload(data: bytes, *, expected_kind: str | None = None,
                     expected_ver: int | None = None,
                     label: str | None = None) -> dict[str, Any]:
    """驗一個 payload 檔（任何已知 magic）。唔會拋例外。"""
    issues: list[dict[str, Any]] = []
    magic8 = data[:8]
    base: dict[str, Any] = {
        "kind": "payload", "payload_ok": False, "size": len(data),
        "magic": magic8.decode("ascii", "replace").rstrip("\0"),
        "magic_hex": magic8.hex(),
        "format": None, "expected_kind": expected_kind,
        "expected_ver": expected_ver,
        "ver": None, "current_ver": None,
        "fields": {}, "checks": [], "issues": issues,
    }
    if label:
        base["label"] = label
    if len(data) < 8:
        _add_issue(issues, "error", "short_header",
                   f"檔案太短（{len(data)} B）；連 magic 都未夠 8 B")
        return base
    row = FORMATS.get(magic8)
    if row is None:
        _add_issue(issues, "error", "unknown_magic",
                   f"唔認得 magic {magic8!r}（hex {magic8.hex()}）")
        return base
    rep = row["parser"](data)
    base["format"] = rep.fmt
    base["kind"] = rep.kind
    base["ver"] = rep.ver
    base["current_ver"] = rep.current_ver
    base["fields"] = rep.fields
    base["checks"] = rep.checks
    issues.extend(rep.issues)
    if expected_kind is not None and rep.kind != expected_kind:
        _add_issue(issues, "error", "magic_mismatch",
                   f"payload format 係 {rep.fmt}（kind {rep.kind}），預期 kind {expected_kind}")
    if expected_ver is not None and expected_ver != 0 and rep.ver is not None:
        if int(rep.ver) != int(expected_ver):
            _add_issue(issues, "error", "version_mismatch",
                       f"payload 檔頭 ver={rep.ver}，字典 payload_ver={expected_ver}")
        elif rep.current_ver is not None and int(rep.ver) != int(rep.current_ver):
            _add_issue(issues, "warn", "old_version",
                       f"payload ver={rep.ver}（現行 {rep.current_ver}）")
    elif rep.ver is not None and rep.current_ver is not None and int(rep.ver) != int(rep.current_ver):
        _add_issue(issues, "warn", "old_version",
                   f"payload ver={rep.ver}（現行 {rep.current_ver}）")
    base["payload_ok"] = not any(i["level"] == "error" for i in issues)
    return base


# ── NCDICT parser ─────────────────────────────────────────────────────────
_HDR_STRUCT = struct.Struct("<8sHHHHIIII")
_REC_STRUCT = struct.Struct("<HHHBB11I32s")


def _dict_summary(entries: list[dict[str, Any]]) -> dict[str, Any]:
    by_kind = {name: 0 for name in KIND_ORDER}
    by_state = {name: 0 for name in STATE_NAMES.values()}
    by_owner = {name: 0 for name in OWNER_NAMES.values()}
    out: dict[str, Any] = {
        "total": len(entries), "fixed": 0, "dynamic": 0, "removable": 0,
        "payload_count": 0, "payload_bytes": 0,
        "by_kind": by_kind, "by_state": by_state, "by_owner": by_owner,
    }
    for e in entries:
        out["fixed"] += 1 if e["fixed"] else 0
        out["dynamic"] += 1 if e["dynamic"] else 0
        out["removable"] += 1 if e["removable"] else 0
        if e["payload"]:
            out["payload_count"] += 1
            out["payload_bytes"] += int(e["payload_size"] or 0)
        by_kind[e["kind_name"]] = by_kind.get(e["kind_name"], 0) + 1
        by_state[e["state_name"]] = by_state.get(e["state_name"], 0) + 1
        by_owner[e["owner_name"]] = by_owner.get(e["owner_name"], 0) + 1
    return out


def parse_dictionary(blob: bytes) -> dict[str, Any]:
    """解 NCDICT v1；永不拋例外（回 ok=False＋issues＋已解到嘅 entries）。"""
    raw = bytes(blob or b"")
    issues: list[dict[str, Any]] = []
    header: dict[str, Any] = {
        "magic": raw[:8].decode("ascii", "replace").rstrip("\0") if len(raw) >= 8 else None,
        "magic_hex": raw[:8].hex() if raw else "",
        "ver": None, "hdr_size": None, "rec_size": None, "reserved": None,
        "count": None, "generation": None, "crc": None, "crc_ok": None,
        "updated_ms": None, "size": len(raw),
    }
    empty: dict[str, Any] = {
        "ok": False, "size": len(raw), "dictionary": header,
        "entries": [], "summary": _dict_summary([]), "issues": issues,
    }
    if len(raw) < NCDICT_HDR:
        _add_issue(issues, "error", "short_header",
                   f"NCDICT header 太短：{len(raw)} B < {NCDICT_HDR} B")
        return empty
    (magic, ver, hdr_size, rec_size, reserved, count, generation, crc,
     updated_ms) = _HDR_STRUCT.unpack_from(raw, 0)
    header.update({
        "magic": magic.decode("ascii", "replace").rstrip("\0"),
        "magic_hex": magic.hex(), "ver": int(ver), "hdr_size": int(hdr_size),
        "rec_size": int(rec_size), "reserved": int(reserved),
        "count": int(count), "generation": int(generation),
        "crc": int(crc), "updated_ms": int(updated_ms),
    })
    if magic != NCDICT_MAGIC:
        _add_issue(issues, "error", "bad_magic",
                   f"magic 唔對：{magic!r}（預期 {NCDICT_MAGIC!r}）")
        return empty
    structural_bad = False
    if int(ver) != NCDICT_VER:
        _add_issue(issues, "error", "bad_version", f"NCDICT 版本 {int(ver)}（只識 {NCDICT_VER}）")
        structural_bad = True
    if int(hdr_size) != NCDICT_HDR:
        _add_issue(issues, "error", "bad_hdr_size", f"hdr_size={int(hdr_size)}（預期 {NCDICT_HDR}）")
        structural_bad = True
    if int(rec_size) != NCDICT_REC:
        _add_issue(issues, "error", "bad_rec_size", f"rec_size={int(rec_size)}（預期 {NCDICT_REC}）")
        structural_bad = True
    if int(reserved) != 0:
        _add_issue(issues, "warn", "reserved_nonzero", f"reserved={int(reserved)}（預期 0）")
    if int(count) > NCDICT_MAX_ENTRIES:
        _add_issue(issues, "error", "too_many_entries",
                   f"count={int(count)} > 上限 {NCDICT_MAX_ENTRIES}")
        structural_bad = True
    if structural_bad:
        return empty

    rec_bytes = int(count) * NCDICT_REC
    avail = len(raw) - NCDICT_HDR
    complete = avail >= rec_bytes
    if not complete:
        _add_issue(issues, "error", "truncated",
                   f"記錄區唔夠長：要 {rec_bytes} B，實際得 {max(0, avail)} B（count={int(count)}）")
        rec_count = max(0, avail // NCDICT_REC)
    else:
        rec_count = int(count)
        extra = avail - rec_bytes
        if extra > 0:
            _add_issue(issues, "warn", "trailing_bytes",
                       f"檔尾多咗 {extra} B（CRC 只覆蓋 count*rec_size）")
    crc_ok: bool | None = None
    if complete:
        calc = _crc32(raw[NCDICT_HDR:NCDICT_HDR + rec_bytes])
        crc_ok = calc == int(crc)
        if not crc_ok and int(count) > 0:
            _add_issue(issues, "error", "bad_crc",
                       f"記錄 CRC 唔對：header={_hex32(crc)}，計到={_hex32(calc)}")
        elif not crc_ok:
            _add_issue(issues, "warn", "crc_nonzero_empty",
                       f"count=0 但 header crc={_hex32(crc)}（預期 0）")
    header["crc_ok"] = crc_ok

    entries: list[dict[str, Any]] = []
    seen: dict[tuple[int, int], int] = {}
    for i in range(rec_count):
        rec = raw[NCDICT_HDR + i * NCDICT_REC:NCDICT_HDR + (i + 1) * NCDICT_REC]
        (kind, flags, owner, state, payload_ver, eid, source_fp, payload_size,
         payload_crc, gen, built_us, updated_ms_e, a0, a1, a2, a3,
         payload_raw) = _REC_STRUCT.unpack_from(rec, 0)
        attr = [a0, a1, a2, a3]
        if kind not in KIND_NAMES or kind == 0:
            _add_issue(issues, "error", "bad_kind",
                       f"第 {i} 筆 kind={kind} 唔合法", index=i)
            continue
        if kind in KIND_FIXED and eid != 0:
            _add_issue(issues, "warn", "fixed_kind_nonzero_id",
                       f"第 {i} 筆 fixed kind {KIND_NAMES[kind]} 但 id={eid}（fixed 應 id=0）",
                       index=i)
        payload_bytes = payload_raw.split(b"\0", 1)[0]
        payload = payload_bytes.decode("utf-8", "replace")
        if not _payload_name_ok(payload):
            _add_issue(issues, "error", "unsafe_payload",
                       f"第 {i} 筆 payload 名唔安全：{payload!r}（只准 basename、冇 / \\ ..）",
                       index=i)
            continue
        web_safe = payload == "" or bool(WEB_PAYLOAD_RE.fullmatch(payload))
        if not web_safe:
            _add_issue(issues, "warn", "web_payload_strict",
                       f"第 {i} 筆 payload 名 firmware 接受但 WebMaster 較嚴：{payload!r}",
                       index=i)
        unknown_flags = flags & ~KNOWN_FLAGS & 0xFFFF
        if unknown_flags:
            _add_issue(issues, "warn", "unknown_flags",
                       f"第 {i} 筆 flags 有未知 bit 0x{unknown_flags:x}", index=i)
        if owner not in OWNER_NAMES:
            _add_issue(issues, "warn", "unknown_owner",
                       f"第 {i} 筆 owner={owner} 未登記", index=i)
        if state not in STATE_NAMES:
            _add_issue(issues, "warn", "unknown_state",
                       f"第 {i} 筆 state={state} 未登記", index=i)
        fixed = kind in KIND_FIXED and eid == 0
        dynamic = bool(flags & F_DYNAMIC)
        pinned = bool(flags & F_PINNED)
        predeclared = bool(flags & F_PREDECLARED)
        removable = (not fixed) and dynamic and (not pinned) and (not predeclared)
        desc = FIXED.get(kind)
        if fixed and desc is not None:
            drift: list[str] = []
            if payload != desc["payload"]:
                drift.append(f"payload {payload!r} != {desc['payload']!r}")
            if owner != desc["owner"]:
                drift.append(f"owner {OWNER_NAMES.get(owner, owner)} != {OWNER_NAMES[desc['owner']]}")
            if flags != desc["flags"]:
                drift.append(f"flags {_flag_text(flags)} != {_flag_text(desc['flags'])}")
            if payload_ver != desc["ver"]:
                drift.append(f"payload_ver {payload_ver} != {desc['ver']}")
            if drift:
                _add_issue(issues, "warn", "fixed_descriptor_drift",
                           f"第 {i} 筆 fixed {KIND_NAMES[kind]} 同 firmware descriptor 唔夾："
                           + "；".join(drift), index=i)
        key = (kind, eid)
        if key in seen:
            _add_issue(issues, "error", "duplicate_key",
                       f"第 {i} 筆 (kind={KIND_NAMES[kind]}, id={eid}) 重複"
                       f"（第一次喺第 {seen[key]} 筆）", index=i)
            continue
        seen[key] = i
        attrs_named = None
        if kind == 10:  # MODE
            attrs_named = {lbl: int(val) for lbl, val in zip(MODE_ATTR_LABELS, attr)}
        entries.append({
            "index": i, "kind": int(kind), "kind_name": KIND_NAMES[kind],
            "flags": int(flags), "flag_names": _flag_names(flags),
            "unknown_flags": int(unknown_flags),
            "owner": int(owner), "owner_name": OWNER_NAMES.get(owner, "?"),
            "state": int(state), "state_name": STATE_NAMES.get(state, "?"),
            "payload_ver": int(payload_ver), "id": int(eid),
            "source_fp": int(source_fp), "source_fp_hex": _hex32(source_fp),
            "payload_size": int(payload_size),
            "payload_crc": int(payload_crc), "payload_crc_hex": _hex32(payload_crc),
            "gen": int(gen), "built_us": int(built_us),
            "updated_ms": int(updated_ms_e), "attr": [int(x) for x in attr],
            "attrs_named": attrs_named,
            "payload": payload, "payload_safe": True,
            "path": f"/cache/{payload}" if payload else None,
            "fixed": bool(fixed), "dynamic": bool(dynamic),
            "pinned": bool(pinned), "predeclared": bool(predeclared),
            "evictable": bool(flags & F_EVICTABLE),
            "authoritative": bool(flags & F_AUTHORITATIVE),
            "index_flag": bool(flags & F_INDEX),
            "derived": bool(flags & F_DERIVED),
            "removable": bool(removable),
        })
    if not complete:
        crc_ok = False
    ok = (not any(it["level"] == "error" for it in issues)) and complete
    header["crc_ok"] = crc_ok
    return {
        "ok": bool(ok), "size": len(raw), "dictionary": header,
        "entries": entries, "summary": _dict_summary(entries), "issues": issues,
    }


# ── 檔案／目錄分析 ────────────────────────────────────────────────────────
def _is_legacy_name(name: str) -> bool:
    lower = name.lower()
    return lower.endswith(LEGACY_SUFFIXES)


def _file_result(path: Path, kind: str, ok: bool, **extra: Any) -> dict[str, Any]:
    out: dict[str, Any] = {"input": str(path), "type": kind, "ok": bool(ok)}
    out.update(extra)
    return out


def inspect_file(path: Path) -> dict[str, Any]:
    """檢查單一檔案：keys.ncst／任意 .ncst／legacy。"""
    try:
        data = path.read_bytes()
    except OSError as e:
        res = _file_result(path, "error", False)
        res["issues"] = [{"level": "error", "code": "read_failed",
                          "msg": f"讀唔到檔：{e}"}]
        return res
    if _is_legacy_name(path.name):
        res = _file_result(path, "legacy", False)
        res["issues"] = [{
            "level": "error", "code": "legacy_file",
            "msg": f"舊 cache 檔名 {path.name}（新系統只用 .ncst；boot 會清走）",
        }]
        return res
    if path.name == "keys.ncst" or data[:8] == NCDICT_MAGIC:
        parsed = parse_dictionary(data)
        res = _file_result(path, "dictionary", bool(parsed["ok"]))
        res.update(parsed)
        res["input"] = str(path)
        return res
    val = validate_payload(data)
    res = _file_result(path, "payload", bool(val["payload_ok"]))
    res.update(val)
    res["input"] = str(path)
    return res


def _entry_ref(entry: dict[str, Any]) -> dict[str, Any]:
    return {
        "kind": entry["kind"], "kind_name": entry["kind_name"],
        "id": entry["id"], "state": entry["state"],
        "state_name": entry["state_name"], "payload": entry["payload"],
        "path": entry["path"], "payload_ver": entry["payload_ver"],
        "payload_size": entry["payload_size"], "source_fp": entry["source_fp"],
    }


def inspect_directory(path: Path) -> dict[str, Any]:
    """檢查 cache 目錄：keys.ncst＋payload cross-check＋legacy warning。"""
    issues: list[dict[str, Any]] = []
    try:
        files = sorted(p for p in path.iterdir() if p.is_file())
    except OSError as e:
        return _file_result(path, "directory", False,
                            issues=[{"level": "error", "code": "read_failed",
                                     "msg": f"讀唔到目錄：{e}"}])
    by_name = {p.name: p for p in files}
    legacy = [p for p in files if _is_legacy_name(p.name)]
    out: dict[str, Any] = {
        "input": str(path), "type": "directory", "ok": False,
        "dictionary": None, "dictionary_issues": [],
        "payload_checks": [], "orphan_files": [], "legacy_files": [],
        "issues": issues,
    }
    dict_path = by_name.get("keys.ncst")
    entries: list[dict[str, Any]] = []
    refs: dict[str, dict[str, Any]] = {}
    if dict_path is not None:
        try:
            blob = dict_path.read_bytes()
        except OSError as e:
            _add_issue(issues, "error", "read_failed", f"讀唔到 keys.ncst：{e}")
            blob = b""
        parsed = parse_dictionary(blob)
        out["dictionary"] = {
            "input": str(dict_path), "ok": bool(parsed["ok"]),
            "size": parsed["size"], "dictionary": parsed["dictionary"],
            "entries": parsed["entries"], "summary": parsed["summary"],
            "issues": parsed["issues"],
        }
        entries = parsed["entries"]
        for e in entries:
            if e["payload"]:
                refs[e["payload"]] = e
        for it in parsed["issues"]:
            if it["level"] == "error":
                issues.append(dict(it, source="keys.ncst"))
    else:
        _add_issue(issues, "warn", "missing_dictionary",
                   "目錄冇 keys.ncst：只檢查 payload／legacy（冇 dictionary cross-check）")

    checked_names: set[str] = set()
    for name in sorted(refs):
        entry = refs[name]
        f = by_name.get(name)
        check: dict[str, Any] = {
            "payload": name, "entry": _entry_ref(entry), "exists": f is not None,
            "size": None, "size_ok": None, "payload_result": None,
            "layout_key_ok": None, "issues": [],
        }
        cissues = check["issues"]
        if f is None:
            if entry["state"] == 0:  # empty
                check["size_ok"] = None
                check["note"] = "state=empty；payload 未有（可接受）"
            else:
                _add_issue(cissues, "error", "missing_payload",
                           f"字典話有 payload（state={entry['state_name']}），但目錄冇 {name}",
                           kind=entry["kind_name"], id=entry["id"], path=f"/cache/{name}")
        else:
            checked_names.add(name)
            try:
                data = f.read_bytes()
            except OSError as e:
                data = b""
                _add_issue(cissues, "error", "read_failed",
                           f"讀唔到 {name}：{e}", kind=entry["kind_name"], id=entry["id"])
            check["size"] = len(data)
            actual = len(data)
            expect = int(entry["payload_size"] or 0)
            if expect == 0 and actual > 0:
                check["size_ok"] = False
                _add_issue(cissues, "warn", "size_unrecorded",
                           f"字典 payload_size=0（未知），實際 {actual} B",
                           kind=entry["kind_name"], id=entry["id"])
            elif expect != actual:
                check["size_ok"] = False
                _add_issue(cissues, "error", "size_mismatch",
                           f"字典 payload_size={expect} B，實際 {actual} B",
                           kind=entry["kind_name"], id=entry["id"])
            else:
                check["size_ok"] = True
            val = validate_payload(
                data, expected_kind=entry["kind_name"],
                expected_ver=int(entry["payload_ver"] or 0), label=name)
            check["payload_result"] = val
            for it in val["issues"]:
                item = dict(it)
                item.setdefault("kind", entry["kind_name"])
                item.setdefault("id", entry["id"])
                item.setdefault("payload", name)
                cissues.append(item)
            if entry["kind_name"] == "layout":
                hkey = (val.get("fields") or {}).get("key")
                if hkey is not None:
                    if int(hkey) != int(entry["source_fp"]):
                        check["layout_key_ok"] = False
                        _add_issue(cissues, "error", "layout_key_mismatch",
                                   f"NCLAYOUT header key={_hex32(hkey)} != 字典 source_fp="
                                   f"{_hex32(entry['source_fp'])}",
                                   kind="layout", id=entry["id"], payload=name)
                    else:
                        check["layout_key_ok"] = True
        out["payload_checks"].append(check)
        issues.extend(cissues)

    # 冇 dictionary entry 嘅 payload（或冇字典時所有 .ncst）
    for p in files:
        if p.name in checked_names or p.name == "keys.ncst":
            continue
        if p.name in refs:
            continue
        if p.name.lower().endswith(IGNORED_DIR_SUFFIXES):
            continue
        if p.suffix.lower() != ".ncst":
            continue
        if _is_legacy_name(p.name):
            continue
        try:
            data = p.read_bytes()
        except OSError as e:
            _add_issue(issues, "error", "read_failed", f"讀唔到 {p.name}：{e}")
            continue
        val = validate_payload(data, label=p.name)
        ocheck = {
            "payload": p.name, "exists": True, "size": len(data),
            "payload_result": val, "issues": list(val["issues"]),
        }
        out["orphan_files"].append(ocheck)
        if dict_path is not None:
            _add_issue(issues, "warn", "orphan_cache_file",
                       f"目錄有 .ncst 但字典冇登記：{p.name}", path=f"/cache/{p.name}")
        issues.extend(val["issues"])

    for p in legacy:
        out["legacy_files"].append(p.name)
        _add_issue(issues, "warn", "legacy_cache_file",
                   f"舊 cache 檔（boot 會清走）：{p.name}（{p.stat().st_size} B）",
                   path=str(p.relative_to(path).as_posix()))
    out["legacy_files"] = sorted(out["legacy_files"])

    if dict_path is None and not out["payload_checks"] and not out["orphan_files"]:
        _add_issue(issues, "error", "nothing_to_inspect",
                   "目錄冇 keys.ncst、冇可檢查嘅 .ncst（只有 legacy 檔唔算有效 cache）")
    out["ok"] = not any(it["level"] == "error" for it in issues)
    return out


def inspect_path(path: Path) -> dict[str, Any]:
    if not path.exists():
        return _file_result(path, "error", False,
                            issues=[{"level": "error", "code": "not_found",
                                     "msg": f"搵唔到：{path}"}])
    if path.is_dir():
        return inspect_directory(path)
    return inspect_file(path)


def collect_paths(paths: list[str]) -> dict[str, Any]:
    results = [inspect_path(Path(p)) for p in paths]
    ok = all(r.get("ok") for r in results)
    return {"ok": bool(ok), "tool": "cache_admin", "version": TOOL_VERSION,
            "results": results}


# ── 文字輸出 ──────────────────────────────────────────────────────────────
def _print_issues(issues: list[dict[str, Any]], indent: str = "  ") -> None:
    if not issues:
        return
    for it in issues:
        tag = it.get("level", "?").upper()
        print(f"{indent}[{tag}] {it.get('code', '?')}: {it.get('msg', '')}")


def _print_validate(val: dict[str, Any], indent: str = "  ") -> None:
    checks = val.get("checks") or []
    if checks:
        text = " ".join(
            f"{c['name']}={'OK' if c['ok'] else 'BAD'}" for c in checks)
        print(f"{indent}checks: {text}")
    fields = val.get("fields") or {}
    shown: list[str] = []
    for key in ("key", "key_all", "key_hw_drv", "n_files", "px", "naprog",
                "njobs", "nruns", "nvals", "payload_bytes", "total_bytes",
                "src_size", "src_mtime", "count", "n_items", "repeat",
                "frames_len", "source", "strings_bytes", "records",
                "set", "del", "flag", "store_gen", "file_fp", "src_hash"):
        if key in fields and fields[key] not in (None, 0, ""):
            v = fields[key]
            shown.append(f"{key}={_hex32(v) if key in ('key', 'key_all', 'key_hw_drv', 'file_fp', 'src_hash', 'source_fp') else v}")
    for key in ("sizes",):
        if key in fields:
            shown.append(f"{key}={fields[key]}")
    if shown:
        print(f"{indent}fields: {' '.join(shown)}")
    if "names" in fields:
        names = fields["names"]
        print(f"{indent}names ({len(names)}): {', '.join(names[:12])}"
              + (" …" if len(names) > 12 else ""))
    if "entries" in fields and fields["entries"]:
        ents = fields["entries"]
        print(f"{indent}manifest entries ({len(ents)}): "
              + ", ".join(f"{e.get('type')}:{e.get('path')}" for e in ents[:8])
              + (" …" if len(ents) > 8 else ""))


def print_file_result(res: dict[str, Any]) -> None:
    kind = res.get("type")
    if kind == "dictionary":
        d = res.get("dictionary") or {}
        s = res.get("summary") or {}
        print(f"== {res['input']}（NCDICT v{d.get('ver')}）==")
        print(f"  file: {res.get('size', 0)} B；magic={d.get('magic')} ver={d.get('ver')} "
              f"hdr_size={d.get('hdr_size')} rec_size={d.get('rec_size')} "
              f"count={d.get('count')} generation={d.get('generation')} "
              f"updated_ms={d.get('updated_ms')}")
        crc_ok = d.get("crc_ok")
        print(f"  records CRC: {'OK' if crc_ok else ('BAD' if crc_ok is False else 'N/A')}"
              f"（header {_hex32(d.get('crc') or 0)}）")
        print(f"  entries: total={s.get('total', 0)} fixed={s.get('fixed', 0)} "
              f"dynamic={s.get('dynamic', 0)} removable={s.get('removable', 0)} "
              f"payloads={s.get('payload_count', 0)} ({s.get('payload_bytes', 0)} B)")
        bk = s.get("by_kind") or {}
        bs = s.get("by_state") or {}
        bo = s.get("by_owner") or {}
        print("  by kind: " + " ".join(f"{k}={v}" for k, v in bk.items() if v))
        print("  by state: " + " ".join(f"{k}={v}" for k, v in bs.items() if v))
        print("  by owner: " + " ".join(f"{k}={v}" for k, v in bo.items() if v))
        issues = res.get("issues") or []
        if issues:
            print(f"  issues ({len(issues)}):")
            _print_issues(issues)
        entries = res.get("entries") or []
        if entries:
            print("  entries:")
            for e in entries:
                payload = e.get("payload") or "-"
                extra = ""
                if e.get("attrs_named"):
                    extra = " attrs=" + ",".join(
                        f"{k}=0x{v:08x}" if k not in ("name_id", "mapping_id") else f"{k}={v}"
                        for k, v in e["attrs_named"].items())
                print(f"    [{e.get('index')}] {e.get('kind_name')}/{e.get('id')} "
                      f"state={e.get('state_name')} owner={e.get('owner_name')} "
                      f"flags={_flag_text(e.get('flags', 0))} ver={e.get('payload_ver')} "
                      f"payload={payload} size={e.get('payload_size')} "
                      f"source_fp={e.get('source_fp_hex')} gen={e.get('gen')}{extra}")
        print(f"  result: {'OK' if res.get('ok') else 'FAIL'}")
    elif kind == "payload":
        print(f"== {res['input']}（{res.get('format') or '?'}／{res.get('kind') or '?'}）==")
        print(f"  file: {res.get('size', 0)} B；magic={res.get('magic')!r} "
              f"ver={res.get('ver')}（現行 {res.get('current_ver')}）")
        _print_validate(res)
        issues = res.get("issues") or []
        if issues:
            print(f"  issues ({len(issues)}):")
            _print_issues(issues)
        print(f"  result: {'OK' if res.get('ok') else 'FAIL'}")
    else:
        print(f"== {res['input']} ==")
        for it in res.get("issues") or []:
            tag = it.get("level", "?").upper()
            print(f"  [{tag}] {it.get('code', '?')}: {it.get('msg', '')}")
        print(f"  result: {'OK' if res.get('ok') else 'FAIL'}")


def print_directory(res: dict[str, Any]) -> None:
    print(f"== 目錄 {res['input']} ==")
    d = res.get("dictionary")
    if d is not None:
        s = d.get("summary") or {}
        hdr = d.get("dictionary") or {}
        print(f"  keys.ncst: {'OK' if d.get('ok') else 'FAIL'} "
              f"count={hdr.get('count')} generation={hdr.get('generation')} "
              f"fixed={s.get('fixed')} dynamic={s.get('dynamic')} "
              f"payloads={s.get('payload_count')} ({s.get('payload_bytes')} B)")
        if d.get("issues"):
            print(f"  dictionary issues ({len(d['issues'])}):")
            _print_issues(d["issues"], indent="    ")
    else:
        print("  keys.ncst: 冇（只檢查 payload／legacy）")
    checks = res.get("payload_checks") or []
    if checks:
        print(f"  payload checks ({len(checks)}):")
        for c in checks:
            e = c.get("entry") or {}
            if c.get("exists") is False and e.get("state") == 0:
                print(f"    {c['payload']}: SKIP（state=empty；未有 payload）")
                continue
            state = "OK" if not any(i.get("level") == "error" for i in c.get("issues", [])) else "FAIL"
            v = c.get("payload_result") or {}
            size_txt = f"{c.get('size')} B" if c.get("size") is not None else "missing"
            print(f"    {c['payload']}: {state} [{e.get('kind_name')}/{e.get('id')}] "
                  f"size={size_txt} format={v.get('format')} ver={v.get('ver')}"
                  + (" layout_key=OK" if c.get("layout_key_ok") else
                     " layout_key=BAD" if c.get("layout_key_ok") is False else ""))
            if c.get("issues"):
                _print_issues(c["issues"], indent="      ")
    orphans = res.get("orphan_files") or []
    if orphans:
        print(f"  orphan .ncst（字典冇登記）({len(orphans)}):")
        for o in orphans:
            v = o.get("payload_result") or {}
            print(f"    {o['payload']}: {'OK' if v.get('payload_ok') else 'FAIL'} "
                  f"size={o.get('size')} format={v.get('format')}")
    legacy = res.get("legacy_files") or []
    if legacy:
        print(f"  legacy 檔（boot sweep 會清）({len(legacy)}): " + ", ".join(legacy))
    if res.get("issues"):
        print(f"  issues ({len(res['issues'])}):")
        _print_issues(res["issues"])
    print(f"  result: {'OK' if res.get('ok') else 'FAIL'}")


def print_results(payload: dict[str, Any]) -> None:
    for res in payload["results"]:
        if res.get("type") == "directory":
            print_directory(res)
        else:
            print_file_result(res)
        print()


# ── selftest fixture builders（只用 stdlib；同 firmware 格式對齊）────────────
def _mk_cfg() -> bytes:
    payload = b"CFG-BYTES"
    sizes = [len(payload)] + [0] * 9
    crc = _crc32(payload)
    return struct.pack("<8sHHIIIIII10I", b"NCCFGC\0\0", 2, 76,
                       0x11223344, 0x55667788, 5, len(payload), 76 + len(payload),
                       crc, *sizes) + payload


def _mk_envelope(magic: bytes, flags: int, count: int, file_fp: int,
                 src_hash: int) -> bytes:
    payload = b"\x01\x01\x01\x01" if count else b""
    crc = _crc32(payload)
    return struct.pack("<8sHHHIIII", magic, 2, flags, count, file_fp, src_hash,
                       len(payload), crc) + payload


def _mk_ncred() -> bytes:
    payload = struct.pack("<HH", 2, 0) + b"\x00" * 8
    pcrc = _crc32(payload)
    head = struct.pack("<8sHBBIIII", b"NCRED\0\0\0", 2, 0, 0, 0xAA, 3,
                       len(payload), pcrc)
    hcrc = _crc32(head)
    return head + struct.pack("<I", hcrc) + payload


def _mk_sched() -> bytes:
    frame = b"\x01" * 13
    items = struct.pack("<IHH", 0, 0, len(frame))
    body = items + frame
    head = struct.pack("<8sHHhHIIII", b"NCSCHED\0", 1, 1, 0, 0, 10, 20,
                       len(frame), 0)
    crc = _crc32(head[:28] + body)
    return head[:28] + struct.pack("<I", crc) + body


def _mk_modes() -> bytes:
    rec = struct.pack("<HHIB", 1, 2, 3, 4) + b"demo"
    hdr = struct.pack("<8sHBBII", b"NCMODES\0", 3, 1, 0, 1, _crc32(rec))
    return hdr + rec


def _mk_names() -> bytes:
    payload = struct.pack("<IHH", 0, 3, 0) + b"foo"
    hdr = struct.pack("<8sHHIII", b"NCNAMES\0", 1, 0, 1, len(payload),
                      _crc32(payload))
    return hdr + payload


def _manif_rec_set(path: str, size: int, sha: bytes, flags: int = 0) -> bytes:
    body = bytes([1]) + struct.pack("<H", len(path)) + path.encode() + \
        struct.pack("<I", size) + sha + bytes([flags])
    return body + struct.pack("<I", _crc32(body))


def _manif_rec_del(path: str) -> bytes:
    body = bytes([2]) + struct.pack("<H", len(path)) + path.encode()
    return body + struct.pack("<I", _crc32(body))


def _mk_manif() -> bytes:
    hdr = struct.pack("<8sHHI", b"NCMANIF\0", 1, 0, 0)
    recs = _manif_rec_set("/pixel/modes/demo.json", 123, bytes(range(32))) + \
        _manif_rec_del("/cache/old.ncst")
    return hdr + recs


def _mk_layout(key: int = 0xCAFEBABE) -> bytes:
    payload = b"LAYOUT7"
    crc = _crc32(payload)
    hdr = struct.pack("<8s9I", b"NCLAYOUT", 5, key, 64, 1, 1, 1, 2,
                      len(payload), crc)
    return hdr + payload


def _mk_nctft() -> bytes:
    """NCTFT ver 1：48 B header＋2 個 profile entry（ST7789／GC9A01）。"""
    entries = b""
    for prof, js in (("ST7789", b'{"version":2}'),
                     ("GC9A01", b'{"version":2,"panel":{}}')):
        jc = _crc32(js)
        entries += prof.encode().ljust(24, b"\0") + \
            struct.pack("<III", jc, len(js), jc) + js
    hdr = struct.pack("<8sHHHHII", b"NCTFT\0\0\0", 1, 48, 2, 0,
                      len(entries), _crc32(entries)) + b"\0" * 24
    return hdr + entries


def _dict_record(kind: int, flags: int, owner: int, state: int, pver: int,
                 eid: int, source_fp: int, payload_size: int, payload_crc: int,
                 gen: int, built_us: int, updated_ms: int,
                 attrs: list[int], payload: str) -> bytes:
    attr = list(attrs[:4]) + [0] * (4 - len(attrs))
    return _REC_STRUCT.pack(
        kind, flags, owner, state, pver, eid, source_fp, payload_size,
        payload_crc, gen, built_us, updated_ms, attr[0], attr[1], attr[2],
        attr[3], payload.encode("utf-8"))


def _mk_dictionary(sizes: dict[str, int], empty_kinds: set[int] | None = None) -> bytes:
    empty_kinds = empty_kinds or set()
    now = 9000
    recs: list[bytes] = []
    fixed_data = [
        (1, "cfg.ncst", 2, 0x11223344, F_PREDECLARED | F_DERIVED, 1, 0),
        (2, "state.ncst", 2, 0x22334455, F_PREDECLARED | F_DERIVED, 7, 0),
        (3, "store.ncst", 2, 1, F_PREDECLARED | F_PINNED | F_AUTHORITATIVE, 7, 0),
        (4, "ui_registry.ncst", 2, 0x33445566, F_PREDECLARED | F_DERIVED, 2, 0),
        (5, "schedule.ncst", 1, 0x44556677, F_PREDECLARED | F_DERIVED, 8, 0),
        (6, "modes.ncst", 3, 1, F_PREDECLARED | F_DERIVED, 5, 0),
        (7, "names.ncst", 1, 1, F_PREDECLARED | F_DERIVED, 3, 0),
        (8, "manifest.ncst", 1, 0x55667788, F_PREDECLARED | F_DERIVED | F_INDEX, 6, 0),
        (11, "tft.ncst", 1, 0x66778899, F_PREDECLARED | F_DERIVED, 10, 0),
    ]
    for kind, payload, pver, sfp, flags, owner, pcrc in fixed_data:
        empty = kind in empty_kinds
        recs.append(_dict_record(kind, flags, owner, 0 if empty else 1, pver, 0, sfp,
                                 0 if empty else sizes.get(payload, 0),
                                 pcrc, 1, 0, now,
                                 [], payload))
    recs.append(_dict_record(10, F_DYNAMIC | F_DERIVED, 5, 1, 0, 1,
                             0x11111111, 0, 0, 2, 0, now,
                             [42, 43, 0x22222222, 0xCAFEBABE], ""))
    recs.append(_dict_record(9, F_DYNAMIC | F_DERIVED | F_EVICTABLE, 3, 1, 5, 1,
                             0xCAFEBABE, sizes.get("layout_0001.ncst", 0), 0, 1, 0,
                             now, [], "layout_0001.ncst"))
    body = b"".join(recs)
    crc = _crc32(body)
    hdr = _HDR_STRUCT.pack(NCDICT_MAGIC, 1, 32, 84, 0, len(recs), 7, crc, now)
    return hdr + body


@contextlib.contextmanager
def _selftest_tempdir():
    """Selftest 臨時目錄：普通 mkdir（受限沙箱入面 tempfile.mkdtemp 嘅 dir 可能冇寫入權）；
    系統 temp 寫唔到就 fallback repo 的 `.devtmp/`（已 gitignore），用完清走。"""
    name = f"cache_admin_selftest_{uuid.uuid4().hex[:8]}"
    for base in (Path(tempfile.gettempdir()), Path(__file__).resolve().parent.parent / ".devtmp"):
        d = base / name
        try:
            d.mkdir(parents=True, exist_ok=True)
            probe = d / ".write_test"
            probe.write_text("x", encoding="utf-8")
            probe.unlink()
        except OSError:
            shutil.rmtree(d, ignore_errors=True)
            continue
        try:
            yield str(d)
        finally:
            shutil.rmtree(d, ignore_errors=True)
        return
    raise RuntimeError("cache_admin selftest: 系統 temp 同 .devtmp/ 都寫唔到")


def _selftest() -> int:
    fails = 0
    checks = 0

    def check(cond: bool, msg: str) -> None:
        nonlocal fails, checks
        checks += 1
        if not cond:
            fails += 1
            print(f"FAIL selftest: {msg}")

    with _selftest_tempdir() as td:
        d = Path(td)
        payloads = {
            "cfg.ncst": _mk_cfg(),
            "state.ncst": _mk_envelope(b"NCSTATE\0", 5, 1, 0xAA11, 0xBB22),
            "store.ncst": _mk_envelope(b"NCSTORE\0", 1, 1, 0xCC33, 0xDD44),
            "ui_registry.ncst": _mk_ncred(),
            "schedule.ncst": _mk_sched(),
            "modes.ncst": _mk_modes(),
            "names.ncst": _mk_names(),
            "manifest.ncst": _mk_manif(),
            "tft.ncst": _mk_nctft(),
            "layout_0001.ncst": _mk_layout(),
        }
        sizes = {name: len(data) for name, data in payloads.items()}
        for name, data in payloads.items():
            (d / name).write_bytes(data)
        (d / "keys.ncst").write_bytes(_mk_dictionary(sizes))

        # 1) 乾淨目錄：全部 OK、11 entries（9 fixed＋MODE/1＋LAYOUT/1）
        clean = inspect_directory(d)
        check(clean["ok"], "乾淨目錄要 OK")
        dres = clean["dictionary"] or {}
        s = dres.get("summary") or {}
        check(s.get("total") == 11, f"entries total 應 11（實得 {s.get('total')}）")
        check(s.get("fixed") == 9, f"fixed 應 9（實得 {s.get('fixed')}）")
        check(s.get("dynamic") == 2, f"dynamic 應 2（實得 {s.get('dynamic')}）")
        check(s.get("removable") == 2, f"removable 應 2（實得 {s.get('removable')}）")
        check(s.get("payload_count") == 10, f"payload 應 10（實得 {s.get('payload_count')}）")
        check(len(clean["payload_checks"]) == 10, "payload checks 應 10")
        check(all(not any(i["level"] == "error" for i in c["issues"])
                  for c in clean["payload_checks"]), "payload checks 唔應該有 error")
        lay = [c for c in clean["payload_checks"] if c["payload"] == "layout_0001.ncst"]
        check(len(lay) == 1 and lay[0].get("layout_key_ok") is True,
              "layout header key 要等於 source_fp")

        # 2) 單檔：keys.ncst／cfg.ncst
        rk = inspect_file(d / "keys.ncst")
        check(rk["ok"] and rk["type"] == "dictionary", "單檔 keys.ncst 要 OK")
        rc = inspect_file(d / "cfg.ncst")
        check(rc["ok"] and rc["type"] == "payload" and rc["format"] == "nccfg",
              "單檔 cfg.ncst 要 OK＋nccfg")
        rl = inspect_file(d / "layout_0001.ncst")
        check(rl["ok"] and rl["fields"].get("key") == 0xCAFEBABE, "layout key 欄位")
        rm = inspect_file(d / "manifest.ncst")
        check(rm["ok"] and rm["fields"].get("records") == 2, "manifest records=2")
        rt = inspect_file(d / "tft.ncst")
        check(rt["ok"] and rt["type"] == "payload" and rt["format"] == "nctft",
              "單檔 tft.ncst 要 OK＋nctft")
        check(rt["fields"].get("count") == 2
              and rt["fields"].get("profiles") == ["ST7789", "GC9A01"],
              "NCTFT profiles=ST7789/GC9A01")
        tm = validate_payload(payloads["tft.ncst"], expected_kind="tft", expected_ver=1)
        check(tm["payload_ok"], "tft.ncst 當 kind tft／ver 1 要 OK")
        bad_tft = bytearray(payloads["tft.ncst"])
        bad_tft[-1] ^= 0xFF
        badt_dir = d / "bad_nctft"
        badt_dir.mkdir()
        (badt_dir / "tft.ncst").write_bytes(bytes(bad_tft))
        rb = inspect_file(badt_dir / "tft.ncst")
        check(not rb["ok"] and any(i["code"] in ("json_crc", "payload_crc")
                                   for i in rb["issues"]),
              "壞 NCTFT CRC 要 FAIL")

        # 3) legacy 檔：目錄 warn＋ok；單獨傳入要 FAIL
        for name, data in {
            "names.ncc": b"old", "deadbeef.ncc": b"old", "ui_registry.ncr": b"old",
            "old.layout": b"old", "names.ncd": b"old",
        }.items():
            (d / name).write_bytes(data)
        with_legacy = inspect_directory(d)
        legacy_codes = [i["code"] for i in with_legacy["issues"]]
        check(with_legacy["ok"], "legacy warning 唔應該令目錄 FAIL")
        check(legacy_codes.count("legacy_cache_file") == 5,
              f"legacy warning 應 5（實得 {legacy_codes.count('legacy_cache_file')}）")
        rleg = inspect_file(d / "names.ncc")
        check(not rleg["ok"] and rleg["type"] == "legacy", "單獨 legacy 檔要 FAIL")

        # 4) 壞 payload CRC：目錄要 FAIL
        bad = d / "layout_0001.ncst"
        raw = bytearray(bad.read_bytes())
        raw[-1] ^= 0xFF
        bad.write_bytes(bytes(raw))
        corrupt = inspect_directory(d)
        codes = [i["code"] for i in corrupt["issues"]]
        check(not corrupt["ok"], "壞 layout CRC 目錄要 FAIL")
        check("payload_crc" in codes, "壞 layout CRC 要有 payload_crc issue")
        bad.write_bytes(payloads["layout_0001.ncst"])

        # 5) 壞字典 CRC：單檔 FAIL
        kd = d / "keys.ncst"
        raw = bytearray(kd.read_bytes())
        raw[-1] ^= 0xFF
        kd.write_bytes(bytes(raw))
        rkbad = inspect_file(kd)
        check(not rkbad["ok"], "壞 NCDICT CRC 要 FAIL")
        check(any(i["code"] == "bad_crc" for i in rkbad["issues"]),
              "壞 NCDICT CRC 要有 bad_crc")
        kd.write_bytes(_mk_dictionary(sizes))

        # 6) 未知 magic／太短
        (d / "weird.ncst").write_bytes(b"NOT-A-CACHE-FILE")
        rw = inspect_file(d / "weird.ncst")
        check(not rw["ok"] and any(i["code"] == "unknown_magic" for i in rw["issues"]),
              "未知 magic 要 FAIL＋unknown_magic")
        (d / "short.ncst").write_bytes(b"NCLAYOUT")
        rs = inspect_file(d / "short.ncst")
        check(not rs["ok"], "太短 payload 要 FAIL")
        (d / "weird.ncst").unlink()
        (d / "short.ncst").unlink()

        # 7) payload 名 traversal：parser 要 FAIL
        bad_rec = _dict_record(9, F_DYNAMIC | F_DERIVED, 3, 1, 5, 9, 1, 0, 0, 1,
                               0, 1, [], "../evil.ncst")
        body = bad_rec
        hdr = _HDR_STRUCT.pack(NCDICT_MAGIC, 1, 32, 84, 0, 1, 1, _crc32(body), 0)
        pbad = parse_dictionary(hdr + body)
        check(not pbad["ok"] and any(i["code"] == "unsafe_payload" for i in pbad["issues"]),
              "payload traversal 要 FAIL＋unsafe_payload")

        # 8) 缺 dictionary：只有 payload 嘅目錄要 warn 但 OK
        d2 = d / "no_dict"
        d2.mkdir()
        (d2 / "cfg.ncst").write_bytes(payloads["cfg.ncst"])
        r2 = inspect_directory(d2)
        check(r2["ok"], "冇 keys.ncst 但有有效 payload 要 OK")
        check(any(i["code"] == "missing_dictionary" for i in r2["issues"]),
              "冇 keys.ncst 要有 missing_dictionary warning")

        # 9) 空 state fixed payload 缺失：可接受
        d3 = d / "empty_state"
        d3.mkdir()
        sizes3 = dict(sizes)
        # 唔放 state.ncst，字典照樣寫
        for name, data in payloads.items():
            if name != "state.ncst":
                (d3 / name).write_bytes(data)
        (d3 / "keys.ncst").write_bytes(_mk_dictionary(sizes3, empty_kinds={2}))
        r3 = inspect_directory(d3)
        check(r3["ok"], "state.ncst 缺失（fixed）唔應該令目錄 FAIL")
        check(not any(i["code"] == "missing_payload" for i in r3["issues"]),
              "state=empty 缺 payload 唔應該有 missing_payload")

        # 10) collect_paths 嘅 exit code 語義
        coll = collect_paths([str(d), str(d / "cfg.ncst")])
        check(coll["ok"], "collect_paths 乾淨輸入要 ok")
        coll_bad = collect_paths([str(d / "weird.ncst")])
        check(not coll_bad["ok"], "collect_paths 壞輸入要 not ok")
        coll_missing = collect_paths([str(d / "nope.ncst")])
        check(not coll_missing["ok"], "collect_paths 缺檔要 not ok")

        # 11) expected kind／ver cross-check
        mm = validate_payload(payloads["cfg.ncst"], expected_kind="layout",
                              expected_ver=5)
        check(not mm["payload_ok"] and any(i["code"] == "magic_mismatch"
                                           for i in mm["issues"]),
              "cfg payload 當 layout 要 FAIL＋magic_mismatch")
        vm = validate_payload(payloads["layout_0001.ncst"], expected_kind="layout",
                              expected_ver=4)
        check(not vm["payload_ok"] and any(i["code"] == "version_mismatch"
                                           for i in vm["issues"]),
              "layout ver 5 對字典 ver 4 要 FAIL＋version_mismatch")

        # 12) 只有 legacy 檔嘅目錄：warn＋FAIL（冇有效 cache）
        d4 = d / "legacy_only"
        d4.mkdir()
        (d4 / "names.ncc").write_bytes(b"old")
        r4 = inspect_directory(d4)
        check(not r4["ok"] and any(i["code"] == "nothing_to_inspect"
                                   for i in r4["issues"]),
              "只有 legacy 檔嘅目錄要 FAIL")

    if fails == 0:
        print(f"[selftest] OK（{checks} checks）")
        return 0
    print(f"[selftest] FAIL（{fails}/{checks}）")
    return 1


# ── CLI ───────────────────────────────────────────────────────────────────
def _build_parser() -> argparse.ArgumentParser:
    ap = argparse.ArgumentParser(
        prog="cache_admin.py",
        description="檢查統一 cache key 字典（NCDICT v1）、.ncst payload、目錄 legacy 檔。",
        epilog="例：python3 tools/cache_admin.py /cache/keys.ncst；"
               "python3 tools/cache_admin.py /path/to/cache_dir；"
               "python3 tools/cache_admin.py --selftest",
    )
    ap.add_argument("paths", nargs="*", help="檔案或目錄（目錄會搵 keys.ncst）")
    ap.add_argument("--json", action="store_true", help="輸出 JSON（machine-readable）")
    ap.add_argument("--selftest", action="store_true", help="跑內建 fixture selftest")
    ap.add_argument("--version", action="version", version=f"cache_admin {TOOL_VERSION}")
    return ap


def _ensure_utf8_stdio() -> None:
    """Windows 預設 stdout 可能係 cp950／cp936；統一用 UTF-8，避免中文輸出爛碼。"""
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(encoding="utf-8", errors="replace")  # type: ignore[attr-defined]
        except (AttributeError, ValueError):
            pass


def main(argv: list[str]) -> int:
    _ensure_utf8_stdio()
    ap = _build_parser()
    args = ap.parse_args(argv)
    if args.selftest:
        return _selftest()
    if not args.paths:
        ap.print_usage(sys.stderr)
        print("cache_admin.py: 要俾至少一個檔案或目錄（或者用 --selftest）", file=sys.stderr)
        return 2
    payload = collect_paths(args.paths)
    if args.json:
        print(json.dumps(payload, ensure_ascii=False, indent=2))
    else:
        print_results(payload)
    return 0 if payload["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
