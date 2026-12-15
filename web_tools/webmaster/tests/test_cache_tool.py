"""WebMaster 快取字典（NCDICT v1）＋ `/api/cache*` 測試。

- parser／validator：照 spec 用 struct/zlib 手砌 golden bytes，再測壞檔、round-trip、
  payload sniff、安全 payload 名。
- API：用 sim（`SimDevice`）做 device；fixture 用 `nccachedict.encode()` 砌
  `/cache/keys.ncst`，payload 用真 `.ncst` 檔頭（NCCFGC／NCLAYOUT…）。
- 全部用 `conftest.py` 的 `workdir`（唔用 pytest `tmp_path`）。
"""

from __future__ import annotations

import hashlib
import struct
import sys
import zlib
from pathlib import Path

import pytest
from fastapi.testclient import TestClient

sys.path.insert(0, str(Path(__file__).resolve().parent))

import nccachedict  # noqa: E402
from link import LinkError  # noqa: E402
from server import create_app  # noqa: E402

# payload magic（同 firmware 一致）
M_CFG = b"NCCFGC\0\0"
M_STATE = b"NCSTATE\0"
M_STORE = b"NCSTORE\0"
M_UI = b"NCRED\0\0\0"
M_SCHED = b"NCSCHED\0"
M_MODES = b"NCMODES\0"
M_NAMES = b"NCNAMES\0"
M_MANIF = b"NCMANIF\0"
M_LAYOUT = b"NCLAYOUT"

# kind（同 nc_cache_dict.h）
K_CFG, K_STATE, K_STORE, K_UI = 1, 2, 3, 4
K_SCHED, K_MODES, K_NAMES, K_MANIF = 5, 6, 7, 8
K_LAYOUT, K_MODE = 9, 10

# flags
F_PREDECLARED = 1 << 0
F_PINNED = 1 << 1
F_DYNAMIC = 1 << 2
F_EVICTABLE = 1 << 3
F_AUTHORITATIVE = 1 << 4
F_INDEX = 1 << 5
F_DERIVED = 1 << 6

FIXED_FLAGS = F_PREDECLARED | F_DERIVED
DYNAMIC_FLAGS = F_DYNAMIC | F_DERIVED


# ── 砌 bytes 的 helper（唔經 nccachedict.encode，用嚟釘死格式）────────────
def pblob(magic: bytes, ver: int, *, width: str = "u16", size: int = 48) -> bytes:
    """一個有 magic＋ver 的最小 payload（長度夠 verify 嗅頭 64 B）。"""
    out = bytearray(max(16, size))
    out[:8] = magic
    if width == "u32":
        struct.pack_into("<I", out, 8, ver)
    else:
        struct.pack_into("<H", out, 8, ver)
    return bytes(out)


def rec(kind=K_CFG, flags=0, owner=0, state=1, pver=0, id=0, src=0, psize=0,
        pcrc=0, gen=0, built=0, upd=0, attrs=(0, 0, 0, 0),
        payload: bytes = b"cfg.ncst") -> bytes:
    payload = payload.ljust(32, b"\0")[:32]
    return struct.pack(
        "<HHHBB11I32s", kind, flags, owner, state, pver, id, src, psize,
        pcrc, gen, built, upd, *attrs, payload,
    )


def mkdict(records, *, generation=7, updated_ms=1234, count=None, crc=None,
           magic=b"NCDICT\0\0", ver=1, hdr=32, rec_size=84, reserved=0) -> bytes:
    body = b"".join(records)
    if count is None:
        count = len(records)
    if crc is None:
        crc = zlib.crc32(body) & 0xFFFFFFFF
    header = struct.pack("<8sHHHHIIII", magic, ver, hdr, rec_size, reserved,
                         count, generation, crc, updated_ms)
    return header + body


def E(kind, id=0, **kw):
    """nccachedict.encode() 用的一條 entry（最少欄位＋預設）。"""
    base = dict(
        kind=kind, id=id, flags=0, owner=0, state=1, payload_ver=0,
        source_fp=0, payload_size=0, payload_crc=0, gen=1, built_us=0,
        updated_ms=0, attr=[0, 0, 0, 0], payload="",
    )
    base.update(kw)
    return base


# ── sim client＋fixture helper ─────────────────────────────────────────
@pytest.fixture()
def client(workdir):
    app = create_app(sim_root=workdir / "fs")
    with TestClient(app) as c:
        r = c.post("/api/connect", json={"sim": True})
        assert r.status_code == 200, r.text
        yield c


def put(client, path: str, data: bytes) -> dict:
    r = client.put(f"/api/file?path={path}", content=data)
    assert r.status_code == 200, r.text
    return r.json()


def ncmanif_blob(files) -> bytes:
    """砌一個 NCMANIF（SET records）畀 verify 用真 firmware 路徑。"""
    out = bytearray(b"NCMANIF\0" + struct.pack("<HHI", 1, 0, 0))
    for path, data in files:
        pb = path.encode()
        body = (bytes([1]) + struct.pack("<H", len(pb)) + pb
                + struct.pack("<I", len(data)) + hashlib.sha256(data).digest()
                + bytes([0]))
        out += body + struct.pack("<I", zlib.crc32(body) & 0xFFFFFFFF)
    return bytes(out)


def sim_root(client) -> Path:
    return client.app.state.esp.sim_root


def clean_fixture(client) -> dict:
    """cfg(fixed)＋layout(dynamic)＋mode(dynamic)；payload 檔頭／ver 都對。"""
    cfg = pblob(M_CFG, 2, size=48)
    layout = pblob(M_LAYOUT, 5, width="u32", size=64)
    entries = [
        E(K_CFG, flags=FIXED_FLAGS, owner=1, payload_ver=2, source_fp=0x11112222,
          payload_size=len(cfg), payload="cfg.ncst", gen=4, built_us=1200, updated_ms=1000),
        E(K_LAYOUT, id=7, flags=DYNAMIC_FLAGS | F_EVICTABLE, owner=3, payload_ver=5,
          source_fp=0x33334444, payload_size=len(layout), payload="layout_0007.ncst",
          gen=2, built_us=2300, updated_ms=2000),
        E(K_MODE, id=7, flags=DYNAMIC_FLAGS, owner=5, source_fp=0x55556666,
          attr=[11, 22, 0x77778888, 0x33334444], payload=""),
    ]
    blob = nccachedict.encode(entries, generation=9, updated_ms=3000)
    put(client, "/cache/keys.ncst", blob)
    put(client, "/cache/cfg.ncst", cfg)
    put(client, "/cache/layout_0007.ncst", layout)
    assert client.post("/api/scan").status_code == 200
    return {"blob": blob, "entries": entries, "cfg": cfg, "layout": layout}


# ══════════════════════════════════════════════════════════════════════
# 1. Parser / validator
# ══════════════════════════════════════════════════════════════════════
def test_parse_manual_golden_bytes():
    cfg = pblob(M_CFG, 2, size=48)
    layout = pblob(M_LAYOUT, 5, width="u32", size=64)
    r1 = rec(K_CFG, FIXED_FLAGS, 1, 1, 2, 0, 0x01020304, len(cfg), 0xAABBCCDD,
             3, 100, 500, (0, 0, 0, 0), b"cfg.ncst")
    r2 = rec(K_LAYOUT, DYNAMIC_FLAGS | F_EVICTABLE, 3, 1, 5, 7, 0x12345678,
             len(layout), 0, 2, 200, 600, (0, 0, 0, 0), b"layout_0007.ncst")
    r3 = rec(K_MODE, DYNAMIC_FLAGS, 5, 1, 0, 7, 0x55556666, 0, 0, 1, 300, 700,
             (5, 6, 0xAAAABBBB, 0xCCCCDDDD), b"")
    blob = mkdict([r1, r2, r3], generation=42, updated_ms=777)

    # header 的 CRC 真係 zlib.crc32 over record bytes
    assert blob[24:28] == struct.pack("<I", zlib.crc32(r1 + r2 + r3) & 0xFFFFFFFF)

    res = nccachedict.parse(blob)
    assert res["ok"] is True and res["valid"] is True
    assert res["issues"] == []
    assert res["size"] == len(blob)

    d = res["dictionary"]
    assert d["magic"] == "NCDICT" and d["magic_hex"] == b"NCDICT\0\0".hex()
    assert d["ver"] == 1 and d["hdr_size"] == 32 and d["rec_size"] == 84
    assert d["reserved"] == 0 and d["count"] == 3 and d["generation"] == 42
    assert d["crc_ok"] is True and d["updated_ms"] == 777
    assert d["records_trusted"] is True and d["ok"] is True

    e1, e2, e3 = res["entries"]
    assert (e1["index"], e1["kind"], e1["kind_name"]) == (0, K_CFG, "cfg")
    assert e1["flag_names"] == ["predeclared", "derived"]
    assert e1["owner_name"] == "boot" and e1["state_name"] == "valid"
    assert e1["payload"] == "cfg.ncst" and e1["path"] == "/cache/cfg.ncst"
    assert e1["source_fp_hex"] == "0x01020304" and e1["payload_crc_hex"] == "0xaabbccdd"
    assert e1["fixed"] is True and e1["removable"] is False and e1["dynamic"] is False
    assert e1["attrs_named"] is None

    assert e2["kind_name"] == "layout" and e2["id"] == 7
    assert e2["flag_names"] == ["dynamic", "evictable", "derived"]
    assert e2["owner_name"] == "pixel_paint" and e2["removable"] is True
    assert e2["payload_ver"] == 5 and e2["payload_size"] == len(layout)

    assert e3["kind_name"] == "mode" and e3["payload"] == "" and e3["path"] is None
    assert e3["attrs_named"] == {
        "name_id": 5, "mapping_id": 6,
        "assets_hash": 0xAAAABBBB, "layout_key": 0xCCCCDDDD,
    }
    assert e3["removable"] is True

    s = res["summary"]
    assert s["total"] == 3 and s["declared"] == 3
    assert s["fixed"] == 1 and s["dynamic"] == 2 and s["removable"] == 2
    assert s["payload_count"] == 2 and s["payload_bytes"] == len(cfg) + len(layout)
    assert s["by_kind"]["cfg"] == 1 and s["by_kind"]["layout"] == 1
    assert s["by_kind"]["mode"] == 1 and s["by_kind"]["state"] == 0
    assert s["by_state"]["valid"] == 3 and s["by_state"]["stale"] == 0
    assert s["by_owner"]["boot"] == 1 and s["by_owner"]["pixel_paint"] == 1
    assert s["by_owner"]["mode"] == 1

    # encode() 對稱：parse 出的 entries 砌返一模一樣的 bytes
    assert nccachedict.encode(res["entries"], generation=42, updated_ms=777) == blob


def test_parse_empty_dictionary_roundtrip():
    blob = nccachedict.encode([], generation=0, updated_ms=0)
    assert len(blob) == nccachedict.HDR_SIZE
    res = nccachedict.parse(blob)
    assert res["ok"] is True and res["entries"] == []
    assert res["dictionary"]["count"] == 0 and res["dictionary"]["crc_ok"] is True
    assert res["summary"] == nccachedict.empty_summary()
    assert res["summary"]["by_kind"]["layout"] == 0
    assert nccachedict.encode([]) == blob


@pytest.mark.parametrize("blob,code", [
    (b"", "short_header"),
    (b"NCDICT", "short_header"),
    (b"NOTDICT\0" + bytes(24), "bad_magic"),
    (mkdict([], ver=2), "bad_version"),
    (mkdict([], hdr=31), "bad_hdr_size"),
    (mkdict([], rec_size=80), "bad_rec_size"),
    (mkdict([], count=1025), "too_many_entries"),
])
def test_parse_bad_header(blob, code):
    res = nccachedict.parse(blob)
    assert res["ok"] is False and res["valid"] is False
    assert res["entries"] == []
    assert code in [i["code"] for i in res["issues"]]
    assert res["summary"]["total"] == 0


def test_parse_reserved_nonzero_is_warning_not_error():
    res = nccachedict.parse(mkdict([], reserved=3))
    assert res["ok"] is True
    assert [i["code"] for i in res["issues"]] == ["reserved_nonzero"]
    assert res["dictionary"]["reserved"] == 3


def test_parse_truncated_and_trailing_bytes():
    r1 = rec(K_CFG, FIXED_FLAGS, 1, 1, 2, 0, 1, 48, 0, 1, 10, 20, payload=b"cfg.ncst")
    r2 = rec(K_LAYOUT, DYNAMIC_FLAGS, 3, 1, 5, 7, 2, 64, 0, 1, 30, 40,
             payload=b"layout_0007.ncst")
    blob = mkdict([r1, r2], generation=3, updated_ms=99)

    tr = nccachedict.parse(blob[:-10])
    assert tr["ok"] is False
    assert "truncated" in [i["code"] for i in tr["issues"]]
    assert tr["dictionary"]["crc_ok"] is False
    assert tr["dictionary"]["records_trusted"] is False
    assert len(tr["entries"]) == 1 and tr["entries"][0]["kind_name"] == "cfg"

    extra = nccachedict.parse(blob + b"junk")
    assert extra["ok"] is True
    assert [i["code"] for i in extra["issues"]] == ["trailing_bytes"]
    assert extra["dictionary"]["crc_ok"] is True
    assert len(extra["entries"]) == 2


def test_parse_bad_crc_keeps_entries_but_invalid():
    r1 = rec(K_LAYOUT, DYNAMIC_FLAGS, 3, 1, 5, 7, 2, 64, 0, 1, 30, 40,
             payload=b"layout_0007.ncst")
    blob = bytearray(mkdict([r1], generation=3, updated_ms=99))
    blob[nccachedict.HDR_SIZE + 31] ^= 0xFF          # 改 built_us 的最後 byte
    res = nccachedict.parse(bytes(blob))
    assert res["ok"] is False
    assert [i["code"] for i in res["issues"]] == ["bad_crc"]
    assert res["dictionary"]["crc_ok"] is False
    assert res["dictionary"]["records_trusted"] is False
    assert len(res["entries"]) == 1                # 仍然解到 entry，方便診斷


def test_parse_record_validation():
    bad_kind = nccachedict.parse(mkdict([rec(kind=99, payload=b"x.ncst")]))
    assert bad_kind["ok"] is False
    assert "bad_kind" in [i["code"] for i in bad_kind["issues"]]
    assert bad_kind["entries"] == []

    unsafe = nccachedict.parse(mkdict([rec(K_LAYOUT, DYNAMIC_FLAGS, payload=b"../evil.ncst")]))
    assert unsafe["ok"] is False
    assert "unsafe_payload" in [i["code"] for i in unsafe["issues"]]
    assert unsafe["entries"] == []

    dup = nccachedict.parse(mkdict([
        rec(K_LAYOUT, DYNAMIC_FLAGS, 3, 1, 5, 7, 0, 0, 0, 1, 1, 1, payload=b"layout_0007.ncst"),
        rec(K_LAYOUT, DYNAMIC_FLAGS, 3, 1, 5, 7, 0, 0, 0, 1, 2, 2, payload=b"layout_0007.ncst"),
    ]))
    assert dup["ok"] is False
    assert "duplicate_key" in [i["code"] for i in dup["issues"]]
    assert len(dup["entries"]) == 1

    unknown = nccachedict.parse(mkdict([
        rec(K_LAYOUT, 0x80, 99, 9, 5, 1, 0, 0, 0, 1, 0, 0, payload=b"layout_0001.ncst"),
    ]))
    assert unknown["ok"] is True                  # 未知 owner／state／flag 只 warning
    codes = {i["code"] for i in unknown["issues"]}
    assert {"unknown_flags", "unknown_owner", "unknown_state"} <= codes
    e = unknown["entries"][0]
    assert e["flag_names"] == [] and e["unknown_flags"] == 0x80
    assert e["owner_name"] == "?" and e["state_name"] == "?"
    assert unknown["summary"]["by_owner"]["owner_99"] == 1
    assert unknown["summary"]["by_state"]["state_9"] == 1

    fixed_id = nccachedict.parse(mkdict([
        rec(K_CFG, FIXED_FLAGS, 1, 1, 2, 5, 0, 0, 0, 1, 0, 0, payload=b"cfg.ncst"),
    ]))
    assert fixed_id["ok"] is True
    assert "fixed_kind_nonzero_id" in [i["code"] for i in fixed_id["issues"]]
    assert fixed_id["entries"][0]["fixed"] is False
    assert fixed_id["entries"][0]["removable"] is False


def test_payload_name_safety():
    for good in ("cfg.ncst", "layout_0007.ncst", "names.ncst", "a-b_c.1.ncst"):
        assert nccachedict.safe_payload_name(good) == good
    assert nccachedict.safe_payload_name("") == ""
    assert nccachedict.safe_payload_name("", allow_empty=False) is None
    for bad in ("../evil.ncst", "a/b.ncst", "a\\b.ncst", "/abs.ncst", "a b.ncst",
                "x" * 32, "café.ncst", ".hidden", "a..b", None, 7):
        assert nccachedict.safe_payload_name(bad) is None, bad
    assert nccachedict.payload_logical_path("cfg.ncst") == "/cache/cfg.ncst"
    assert nccachedict.payload_logical_path("") is None
    assert nccachedict.payload_logical_path("../evil.ncst") is None


def test_sniff_payload_and_expected_formats():
    cases = [
        (M_CFG, "nccfg", "cfg", "u16", 2),
        (M_STATE, "ncstate", "state", "u16", 2),
        (M_STORE, "ncstore", "store", "u16", 2),
        (M_UI, "ncred", "ui_registry", "u16", 2),
        (M_SCHED, "ncsched", "schedule", "u16", 1),
        (M_MODES, "ncmodes", "mode_catalog", "u16", 3),
        (M_NAMES, "ncnames", "name_dict", "u16", 1),
        (M_MANIF, "ncmanif", "file_index", "u16", 1),
        (M_LAYOUT, "nclayout", "layout", "u32", 5),
    ]
    for magic, fmt, kind, width, ver in cases:
        s = nccachedict.sniff_payload(pblob(magic, ver, width=width, size=40))
        assert s["known"] is True and s["format"] == fmt
        assert s["expected_kind"] == kind and s["ver"] == ver, (magic, s)
        assert s["version_width"] == width

    unk = nccachedict.sniff_payload(b"NOTMAGIC" + bytes(32))
    assert unk["known"] is False and unk["format"] is None
    assert unk["magic"] == "NOTMAGIC" and unk["ver"] is None
    short = nccachedict.sniff_payload(b"NC")
    assert short["known"] is False and short["ver"] is None

    assert nccachedict.expected_payload_format(K_LAYOUT)["format"] == "nclayout"
    assert nccachedict.expected_payload_format(K_MODE) is None
    assert nccachedict.expected_payload_format(999) is None


def test_names_and_helpers():
    assert nccachedict.kind_name(0) == "none"
    assert nccachedict.kind_name(K_UI) == "ui_registry"
    assert nccachedict.kind_name(99) == "?"
    assert nccachedict.owner_name(7) == "state" and nccachedict.owner_name(8) == "sched"
    assert nccachedict.owner_name(99) == "?"
    assert nccachedict.state_name(0) == "empty" and nccachedict.state_name(3) == "default"
    assert nccachedict.state_name(99) == "?"
    assert nccachedict.flag_names(F_PREDECLARED | F_PINNED) == ["predeclared", "pinned"]
    assert nccachedict.flag_text(F_DYNAMIC | 0x800) == "dynamic|0x800"
    assert nccachedict.unknown_flags(F_DYNAMIC | 0x800) == 0x800
    assert nccachedict.hex32(0x1) == "0x00000001"
    assert nccachedict.hex32(0xFFFFFFFF) == "0xffffffff"


# ══════════════════════════════════════════════════════════════════════
# 2. API：GET /api/cache
# ══════════════════════════════════════════════════════════════════════
def test_cache_requires_connection(workdir):
    app = create_app(sim_root=workdir / "fs")
    with TestClient(app) as c:
        assert c.get("/api/cache").status_code == 409
        assert c.post("/api/cache/scan").status_code == 409
        assert c.post("/api/cache/delete", json={"kind": "layout", "id": 1}).status_code == 409
        assert c.post("/api/cache/verify").status_code == 409
        # fixed 項喺讀字典之前已經否決（唔使連線）
        r = c.post("/api/cache/delete", json={"kind": "cfg", "id": 0})
        assert r.status_code == 409
        assert r.json()["detail"]["kind"] == "fixed_entry"


def test_cache_get_missing_dictionary(client):
    r = client.get("/api/cache")
    assert r.status_code == 200
    j = r.json()
    assert j["ok"] is False and j["valid"] is False
    assert j["path"] == "/cache/keys.ncst"
    assert j["detail"]["kind"] == "not_found"
    assert j["dictionary"] is None
    assert j["entries"] == []
    assert j["summary"]["total"] == 0
    assert [i["code"] for i in j["issues"]] == ["missing_dictionary"]
    assert "舊 firmware" in j["hint"]

    v = client.post("/api/cache/verify")
    assert v.status_code == 200
    vj = v.json()
    assert vj["ok"] is False and vj["detail"]["kind"] == "not_found"
    assert vj["checks"] == [] and vj["summary"]["errors"] == 1

    d = client.post("/api/cache/delete", json={"kind": "layout", "id": 1})
    assert d.status_code == 404
    assert d.json()["detail"]["kind"] == "not_found"


def test_cache_get_corrupt_dictionary(client):
    put(client, "/cache/keys.ncst", b"NOTDICT!" + bytes(32))
    r = client.get("/api/cache")
    assert r.status_code == 200
    j = r.json()
    assert j["ok"] is False
    assert j["detail"]["kind"] == "corrupt"
    assert j["dictionary"]["magic"] == "NOTDICT!"
    assert j["entries"] == []
    assert "bad_magic" in [i["code"] for i in j["issues"]]
    assert "重建" in j["hint"]

    v = client.post("/api/cache/verify").json()
    assert v["ok"] is False and v["detail"]["kind"] == "corrupt"
    assert v["checks"] == []

    d = client.post("/api/cache/delete", json={"kind": "layout", "id": 1})
    assert d.status_code == 409
    assert d.json()["detail"]["kind"] == "bad_dictionary"


def test_cache_get_fixture_entries_and_summary(client):
    clean_fixture(client)
    r = client.get("/api/cache")
    assert r.status_code == 200
    j = r.json()
    assert j["ok"] is True and j["valid"] is True
    assert j["path"] == "/cache/keys.ncst"
    assert j["dictionary"]["generation"] == 9 and j["dictionary"]["count"] == 3
    assert j["dictionary"]["crc_ok"] is True
    assert j["summary"]["total"] == 3
    assert j["summary"]["by_kind"]["cfg"] == 1
    assert j["summary"]["by_kind"]["layout"] == 1
    assert j["summary"]["by_kind"]["mode"] == 1
    assert j["summary"]["by_state"]["valid"] == 3
    assert j["summary"]["payload_bytes"] == 48 + 64

    entries = j["entries"]
    assert [e["kind_name"] for e in entries] == ["cfg", "layout", "mode"]
    assert [e["removable"] for e in entries] == [False, True, True]
    assert [e["deletable"] for e in entries] == [False, True, False]
    assert entries[1]["path"] == "/cache/layout_0007.ncst"
    assert entries[2]["payload"] == "" and entries[2]["path"] is None
    assert entries[2]["attrs_named"]["name_id"] == 11
    assert entries[2]["attrs_named"]["layout_key"] == 0x33334444


# ══════════════════════════════════════════════════════════════════════
# 3. API：POST /api/cache/scan
# ══════════════════════════════════════════════════════════════════════
def test_cache_scan_triggers_both_commands(client):
    clean_fixture(client)
    r = client.post("/api/cache/scan")
    assert r.status_code == 200
    j = r.json()
    assert j["ok"] is True and j["partial"] is False
    assert j["sent"] == {"reload": True, "scan": True}
    assert j["reload"]["cmd"] == "0xF06F"
    assert j["reload"]["reply_cmd"] == "0xF070"
    assert j["reload"]["json"]["ok"] == 1
    assert j["scan"]["cmd"] == "0x200B" and j["scan"]["sent"] is True
    assert j["issues"] == []
    # 0x200B 冇 ack：manifest 應該已經重建，見到 layout payload；keys.ncst 係索引，唔入 manifest
    m = client.get("/api/manifest").json()["data"]
    assert "/cache/keys.ncst" not in m
    assert "/cache/layout_0007.ncst" in m


def test_cache_scan_safe_when_reload_fails(client, monkeypatch):
    link = client.app.state.esp.dev.link
    real = link.request

    def fake(cmd, payload=b"", **kw):
        if cmd == 0xF06F:
            raise LinkError("timeout waiting 0xF06F → [0xF070]")
        return real(cmd, payload, **kw)

    monkeypatch.setattr(link, "request", fake)
    r = client.post("/api/cache/scan")
    assert r.status_code == 200
    j = r.json()
    assert j["ok"] is False and j["partial"] is True
    assert j["reload"]["ok"] is False and j["reload"]["ack"] is False
    assert j["scan"]["ok"] is True and j["sent"]["scan"] is True
    assert [i["code"] for i in j["issues"]] == ["reload_failed"]
    assert j["detail"]["kind"] == "partial"
    # 即使 reload 失敗，FILE_SCAN 仍然送出咗（sim log 有 FILE_SCAN）
    tail = client.get("/api/log/tail?n=100").json()["events"]
    assert any("FILE_SCAN" in str(ev.get("text") or "") for ev in tail)


# ══════════════════════════════════════════════════════════════════════
# 4. API：POST /api/cache/delete
# ══════════════════════════════════════════════════════════════════════
def test_cache_delete_dynamic_layout(client):
    clean_fixture(client)
    assert (sim_root(client) / "cache" / "layout_0007.ncst").is_file()
    r = client.post("/api/cache/delete", json={"kind": "layout", "id": 7})
    assert r.status_code == 200
    j = r.json()
    assert j["ok"] is True and j["partial"] is False
    assert j["kind"] == K_LAYOUT and j["kind_name"] == "layout" and j["id"] == 7
    assert j["payload"] == {
        "name": "layout_0007.ncst", "path": "/cache/layout_0007.ncst",
        "existed": True, "deleted": True,
    }
    assert j["reload"]["reply_cmd"] == "0xF070"
    assert j["entry"]["payload"] == "layout_0007.ncst"
    assert not (sim_root(client) / "cache" / "layout_0007.ncst").exists()
    assert client.get("/api/file?path=/cache/layout_0007.ncst").status_code == 404
    m = client.get("/api/manifest").json()["data"]
    assert "/cache/layout_0007.ncst" not in m


def test_cache_delete_accepts_numeric_string_kind_and_id(client):
    clean_fixture(client)
    r = client.post("/api/cache/delete", json={"kind": "9", "id": "7"})
    assert r.status_code == 200, r.text
    assert r.json()["kind"] == K_LAYOUT and r.json()["id"] == 7
    assert not (sim_root(client) / "cache" / "layout_0007.ncst").exists()


def test_cache_delete_mode_entry_without_payload(client):
    clean_fixture(client)
    r = client.post("/api/cache/delete", json={"kind": "mode", "id": 7})
    assert r.status_code == 409
    det = r.json()["detail"]
    assert det["kind"] == "mode_entry_not_deletable"
    assert "/pixel/modes/" in det["msg"]
    # 字典／來源不變：MODE entry 仍然在
    entries = client.get("/api/cache").json()["entries"]
    assert any(e["kind_name"] == "mode" and e["id"] == 7 for e in entries)


def test_cache_delete_rejects_layout_payload_not_matching_id(client):
    lay = pblob(M_LAYOUT, 5, width="u32")
    entries = [
        E(K_LAYOUT, id=7, flags=DYNAMIC_FLAGS, owner=3, payload_ver=5,
          payload_size=len(lay), payload="layout_0008.ncst"),
        E(K_LAYOUT, id=8, flags=DYNAMIC_FLAGS, owner=3, payload_ver=5,
          payload_size=len(lay), payload="layout_0008.ncst"),
    ]
    put(client, "/cache/keys.ncst", nccachedict.encode(entries, generation=1))
    put(client, "/cache/layout_0008.ncst", lay)
    assert client.post("/api/scan").status_code == 200

    r = client.post("/api/cache/delete", json={"kind": "layout", "id": 7})
    assert r.status_code == 409
    det = r.json()["detail"]
    assert det["kind"] == "unsafe_payload"
    assert "layout_0007.ncst" in det["msg"]
    # 真正嘅 layout_0008.ncst 唔可以被 id=7 嘅畸形 entry 刪走
    assert (sim_root(client) / "cache" / "layout_0008.ncst").is_file()


def test_cache_delete_already_missing_payload(client):
    clean_fixture(client)
    r = client.post("/api/file/delete", json={"path": "/cache/layout_0007.ncst"})
    assert r.status_code == 200
    r = client.post("/api/cache/delete", json={"kind": "layout", "id": 7})
    assert r.status_code == 200
    j = r.json()
    assert j["ok"] is True
    assert j["payload"]["existed"] is False and j["payload"]["deleted"] is False
    assert j["reload"]["ok"] is True


def test_cache_delete_rejects_fixed_pinned_and_non_dynamic(client):
    cfg = pblob(M_CFG, 2)
    store = pblob(M_STORE, 2)
    lay = pblob(M_LAYOUT, 5, width="u32")
    entries = [
        E(K_CFG, flags=FIXED_FLAGS, owner=1, payload_ver=2, payload_size=len(cfg), payload="cfg.ncst"),
        E(K_STORE, flags=FIXED_FLAGS | F_PINNED | F_AUTHORITATIVE, owner=7,
          payload_ver=2, payload_size=len(store), payload="store.ncst"),
        E(K_LAYOUT, id=1, flags=DYNAMIC_FLAGS | F_PINNED, owner=3, payload_ver=5,
          payload_size=len(lay), payload="layout_0001.ncst"),
        E(K_LAYOUT, id=2, flags=F_DERIVED, owner=3, payload_ver=5,
          payload_size=len(lay), payload="layout_0002.ncst"),
    ]
    put(client, "/cache/keys.ncst", nccachedict.encode(entries, generation=1))
    for name, data in (("cfg.ncst", cfg), ("store.ncst", store),
                       ("layout_0001.ncst", lay), ("layout_0002.ncst", lay)):
        put(client, f"/cache/{name}", data)
    assert client.post("/api/scan").status_code == 200

    r = client.post("/api/cache/delete", json={"kind": "cfg", "id": 0})
    assert r.status_code == 409 and r.json()["detail"]["kind"] == "fixed_entry"
    r = client.post("/api/cache/delete", json={"kind": "store", "id": 0})
    assert r.status_code == 409 and r.json()["detail"]["kind"] == "fixed_entry"

    r = client.post("/api/cache/delete", json={"kind": "layout", "id": 1})
    assert r.status_code == 409
    det = r.json()["detail"]
    assert det["kind"] == "protected_entry" and "pinned" in det["msg"]
    assert "pinned" in det["flags"]

    r = client.post("/api/cache/delete", json={"kind": "layout", "id": 2})
    assert r.status_code == 409
    det = r.json()["detail"]
    assert det["kind"] == "protected_entry" and "非 dynamic" in det["msg"]

    # 全部被拒：檔案一個都冇少
    for name in ("cfg.ncst", "store.ncst", "layout_0001.ncst", "layout_0002.ncst"):
        assert (sim_root(client) / "cache" / name).is_file()


def test_cache_delete_bad_requests_and_unknown_entry(client):
    clean_fixture(client)
    assert client.post("/api/cache/delete", json={}).status_code == 400
    assert client.post("/api/cache/delete", json={"kind": "bogus", "id": 1}).status_code == 400
    assert client.post("/api/cache/delete", json={"kind": "layout", "id": -1}).status_code == 400
    assert client.post("/api/cache/delete", json={"kind": "layout", "id": "abc"}).status_code == 400
    assert client.post("/api/cache/delete", json={"kind": "mode", "id": 0}).status_code == 404
    # fixed kind 但 id != 0：字典冇呢條 → 404 no_entry
    r = client.post("/api/cache/delete", json={"kind": "cfg", "id": 5})
    assert r.status_code == 404 and r.json()["detail"]["kind"] == "no_entry"


def test_cache_delete_unsafe_dictionary_payload_never_touches_disk(client):
    evil = sim_root(client) / "evil.ncst"
    inside = sim_root(client) / "cache" / "evil.ncst"
    evil.parent.mkdir(parents=True, exist_ok=True)
    (sim_root(client) / "cache").mkdir(parents=True, exist_ok=True)
    evil.write_bytes(b"keep-root")
    inside.write_bytes(b"keep-cache")
    blob = nccachedict.encode([
        E(K_LAYOUT, id=1, flags=DYNAMIC_FLAGS, owner=3, payload_ver=5,
          payload_size=9, payload="../evil.ncst"),
    ])
    put(client, "/cache/keys.ncst", blob)

    j = client.get("/api/cache").json()
    assert j["ok"] is False
    assert "unsafe_payload" in [i["code"] for i in j["issues"]]

    r = client.post("/api/cache/delete", json={"kind": "layout", "id": 1})
    assert r.status_code == 409
    det = r.json()["detail"]
    assert det["kind"] == "bad_dictionary"
    assert "unsafe_payload" in [i["code"] for i in det["issues"]]
    assert evil.read_bytes() == b"keep-root"
    assert inside.read_bytes() == b"keep-cache"


def test_cache_delete_partial_when_reload_fails(client, monkeypatch):
    clean_fixture(client)
    link = client.app.state.esp.dev.link
    real = link.request

    def fake(cmd, payload=b"", **kw):
        if cmd == 0xF06F:
            raise LinkError("timeout waiting 0xF06F → [0xF070]")
        return real(cmd, payload, **kw)

    monkeypatch.setattr(link, "request", fake)
    r = client.post("/api/cache/delete", json={"kind": "layout", "id": 7})
    assert r.status_code == 200
    j = r.json()
    assert j["ok"] is False and j["partial"] is True
    assert j["payload"]["deleted"] is True
    assert j["reload"]["ok"] is False
    assert j["detail"]["kind"] == "reload_failed"
    assert [i["code"] for i in j["issues"]] == ["reload_failed"]
    assert not (sim_root(client) / "cache" / "layout_0007.ncst").exists()


# ══════════════════════════════════════════════════════════════════════
# 5. API：POST /api/cache/verify
# ══════════════════════════════════════════════════════════════════════
def test_cache_verify_clean_fixture(client):
    clean_fixture(client)
    r = client.post("/api/cache/verify")
    assert r.status_code == 200
    j = r.json()
    assert j["ok"] is True, j["issues"]
    assert j["issues"] == []
    s = j["summary"]
    assert s["entries"] == 3 and s["checked"] == 3 and s["payloads"] == 2
    assert s["missing"] == 0 and s["size_mismatch"] == 0
    assert s["header_issues"] == 0 and s["manifest_issues"] == 0
    assert s["errors"] == 0 and s["warnings"] == 0
    assert j["manifest"]["available"] is True and j["manifest"]["count"] > 0

    checks = {(c["kind_name"], c["id"]): c for c in j["checks"]}
    cfg = checks[("cfg", 0)]
    assert cfg["exists"] is True and cfg["size_ok"] is True
    assert cfg["sniff"]["known"] is True and cfg["sniff"]["ver"] == 2
    assert cfg["in_manifest"] is True and cfg["issues"] == []
    lay = checks[("layout", 7)]
    assert lay["exists"] is True and lay["size_ok"] is True
    assert lay["sniff"]["format"] == "nclayout" and lay["sniff"]["ver"] == 5
    mode = checks[("mode", 7)]
    assert mode["exists"] is None and mode["payload"] == "" and mode["issues"] == []


def test_cache_verify_reports_all_issue_types(client):
    cfg_badver = pblob(M_CFG, 1, size=48)          # 字典話 ver 2 → version_mismatch
    state_missing = pblob(M_STATE, 2, size=40)     # 唔上傳 → missing_payload
    lay7 = pblob(M_STATE, 2, size=40)              # layout 但 NCSTATE magic → magic_mismatch
    lay8 = pblob(M_LAYOUT, 5, width="u32", size=64) # 字典 size 細 4 B → size_mismatch
    lay9 = b"UNKNOWN!" + bytes(40)                 # 未知 magic → warning
    entries = [
        E(K_CFG, flags=FIXED_FLAGS, owner=1, payload_ver=2, payload_size=len(cfg_badver),
          payload="cfg.ncst"),
        E(K_STATE, flags=FIXED_FLAGS, owner=7, payload_ver=2, payload_size=len(state_missing),
          payload="state.ncst"),
        E(K_LAYOUT, id=7, flags=DYNAMIC_FLAGS | F_EVICTABLE, owner=3, payload_ver=5,
          payload_size=len(lay7), payload="layout_0007.ncst"),
        E(K_LAYOUT, id=8, flags=DYNAMIC_FLAGS | F_EVICTABLE, owner=3, payload_ver=5,
          payload_size=len(lay8) - 4, payload="layout_0008.ncst"),
        E(K_LAYOUT, id=9, flags=DYNAMIC_FLAGS | F_EVICTABLE, owner=3, payload_ver=5,
          payload_size=len(lay9), payload="layout_0009.ncst"),
    ]
    put(client, "/cache/keys.ncst", nccachedict.encode(entries, generation=1))
    put(client, "/cache/cfg.ncst", cfg_badver)
    put(client, "/cache/layout_0007.ncst", lay7)
    put(client, "/cache/layout_0008.ncst", lay8)
    put(client, "/cache/layout_0009.ncst", lay9)
    put(client, "/cache/orphan.ncst", b"orphan")
    put(client, "/cache/legacy.ncc", b"legacy")
    put(client, "/cache/legacy.layout", b"legacy")
    assert client.post("/api/scan").status_code == 200

    r = client.post("/api/cache/verify")
    assert r.status_code == 200
    j = r.json()
    assert j["ok"] is False
    codes = {i["code"] for i in j["issues"]}
    assert {"missing_payload", "size_mismatch", "magic_mismatch",
            "version_mismatch"} <= codes
    assert {"unknown_payload_magic", "orphan_cache_file",
            "legacy_cache_file"} <= codes
    s = j["summary"]
    assert s["missing"] == 1 and s["size_mismatch"] == 1
    assert s["header_issues"] == 3              # magic + version + unknown magic
    assert s["errors"] == 4 and s["warnings"] == 4
    assert s["orphans"] == 1 and s["legacy"] == 2
    assert j["detail"]["kind"] == "verify_failed"

    checks = {(c["kind_name"], c["id"]): c for c in j["checks"]}
    assert [i["code"] for i in checks[("state", 0)]["issues"]] == ["missing_payload"]
    assert "version_mismatch" in [i["code"] for i in checks[("cfg", 0)]["issues"]]
    assert "magic_mismatch" in [i["code"] for i in checks[("layout", 7)]["issues"]]
    assert "size_mismatch" in [i["code"] for i in checks[("layout", 8)]["issues"]]
    assert [i["code"] for i in checks[("layout", 9)]["issues"]] == ["unknown_payload_magic"]


def test_cache_verify_empty_fixed_payload_missing_is_ok(client):
    """fixed key 未有 payload（state=empty）係正常，唔應該當 missing_payload error。"""
    cfg = pblob(M_CFG, 2, size=48)
    entries = [
        E(K_CFG, flags=FIXED_FLAGS, owner=1, payload_ver=2,
          payload_size=len(cfg), payload="cfg.ncst"),
        E(K_STORE, flags=FIXED_FLAGS | F_PINNED | F_AUTHORITATIVE, owner=7,
          state=0, payload="store.ncst", payload_size=0),
        E(K_SCHED, flags=FIXED_FLAGS, owner=8, state=0,
          payload="schedule.ncst", payload_size=0),
    ]
    put(client, "/cache/keys.ncst", nccachedict.encode(entries, generation=1))
    put(client, "/cache/cfg.ncst", cfg)
    assert client.post("/api/scan").status_code == 200

    r = client.post("/api/cache/verify")
    assert r.status_code == 200
    j = r.json()
    assert j["ok"] is True, j["issues"]
    assert j["issues"] == []
    assert j["summary"]["missing"] == 0
    checks = {(c["kind_name"], c["id"]): c for c in j["checks"]}
    store = checks[("store", 0)]
    assert store["exists"] is False and store["issues"] == []
    sched = checks[("schedule", 0)]
    assert sched["exists"] is False and sched["issues"] == []


def test_cache_verify_manifest_unavailable_is_warning_only(client):
    clean_fixture(client)
    manifest = sim_root(client) / "manifest.json"
    assert manifest.is_file()
    manifest.unlink()
    r = client.post("/api/cache/verify")
    assert r.status_code == 200
    j = r.json()
    assert j["ok"] is True, j["issues"]
    assert j["manifest"]["available"] is False
    assert [i["code"] for i in j["issues"]] == ["manifest_unavailable"]
    assert j["summary"]["warnings"] == 1 and j["summary"]["errors"] == 0
    assert j["summary"]["manifest_issues"] == 1
    # 冇 manifest 都照做直接探測
    assert all(c["exists"] is True for c in j["checks"] if c["payload"])


def _manifest_fixture(client, manifest_paths=("cfg", "layout")) -> dict:
    """真 firmware 路徑：`/cache/manifest.ncst`（NCMANIF）＋ FILE_INDEX entry。"""
    cfg = pblob(M_CFG, 2, size=48)
    layout = pblob(M_LAYOUT, 5, width="u32", size=64)
    all_files = {"cfg": ("/cache/cfg.ncst", cfg), "layout": ("/cache/layout_0007.ncst", layout)}
    entries = [
        E(K_CFG, flags=FIXED_FLAGS, owner=1, payload_ver=2, payload_size=len(cfg),
          payload="cfg.ncst"),
        E(K_LAYOUT, id=7, flags=DYNAMIC_FLAGS | F_EVICTABLE, owner=3, payload_ver=5,
          payload_size=len(layout), payload="layout_0007.ncst"),
    ]
    manifest_files = [all_files[k] for k in manifest_paths]
    manif = ncmanif_blob(manifest_files)
    entries.append(E(
        K_MANIF, flags=FIXED_FLAGS | F_INDEX, owner=6, payload_ver=1,
        payload_size=len(manif), payload="manifest.ncst",
    ))
    put(client, "/cache/keys.ncst", nccachedict.encode(entries, generation=4))
    put(client, "/cache/cfg.ncst", cfg)
    put(client, "/cache/layout_0007.ncst", layout)
    put(client, "/cache/manifest.ncst", manif)
    return {"entries": entries, "manifest": manif, "cfg": cfg, "layout": layout}


def test_cache_verify_uses_ncmanif_manifest(client):
    _manifest_fixture(client)
    r = client.post("/api/cache/verify")
    assert r.status_code == 200
    j = r.json()
    assert j["ok"] is True, j["issues"]
    assert j["issues"] == []
    assert j["manifest"]["available"] is True and j["manifest"]["count"] == 2

    checks = {(c["kind_name"], c["id"]): c for c in j["checks"]}
    assert checks[("cfg", 0)]["in_manifest"] is True
    assert checks[("layout", 7)]["in_manifest"] is True
    m = checks[("file_index", 0)]
    assert m["exists"] is True and m["size_ok"] is True
    assert m["sniff"]["format"] == "ncmanif" and m["sniff"]["ver"] == 1
    # manifest 自己唔入自己：唔應該報 not_in_manifest
    assert m["in_manifest"] is None and m["issues"] == []
    assert j["summary"]["manifest_issues"] == 0 and j["summary"]["errors"] == 0


def test_cache_verify_manifest_missing_entry_warns(client):
    _manifest_fixture(client, manifest_paths=("cfg",))
    r = client.post("/api/cache/verify")
    assert r.status_code == 200
    j = r.json()
    assert j["ok"] is True, j["issues"]          # 只係 warning
    assert [i["code"] for i in j["issues"]] == ["not_in_manifest"]
    assert j["summary"]["warnings"] == 1 and j["summary"]["errors"] == 0
    checks = {(c["kind_name"], c["id"]): c for c in j["checks"]}
    assert checks[("cfg", 0)]["in_manifest"] is True
    assert checks[("layout", 7)]["in_manifest"] is False
    assert [i["code"] for i in checks[("layout", 7)]["issues"]] == ["not_in_manifest"]
    assert checks[("file_index", 0)]["in_manifest"] is None


# ══════════════════════════════════════════════════════════════════════
# 6. AI 能力清單＋前端 wiring
# ══════════════════════════════════════════════════════════════════════
def test_cache_endpoints_in_ai_list(client):
    paths = [item["path"] for item in client.get("/api/ai").json()["endpoints"]]
    for expected in ("/api/cache", "/api/cache/scan", "/api/cache/delete", "/api/cache/verify"):
        assert expected in paths


def test_cache_frontend_wired():
    base = Path(__file__).resolve().parents[1]
    page = (base / "static" / "index.html").read_text(encoding="utf-8")
    js = (base / "static" / "js" / "45-cache.js").read_text(encoding="utf-8")
    conn = (base / "static" / "js" / "10-connection.js").read_text(encoding="utf-8")
    shell = (base / "static" / "js" / "75-shell.js").read_text(encoding="utf-8")
    appjs = (base / "static" / "js" / "99-app.js").read_text(encoding="utf-8")

    assert 'data-view="cache"' in page
    assert 'data-view="cache"' in page.split("<nav", 1)[1].split("</nav>", 1)[0]
    for ident in (
        "btnCacheRefresh", "btnCacheScan", "btnCacheVerify", "btnCacheDelete",
        "cacheState", "cacheRows", "cacheKindFilter", "cacheStateFilter",
        "cacheOwnerFilter", "cacheSearch", "cacheDownloadLink", "cacheDetailBody",
        "cacheVerifyCard", "cacheVerifyIssues", "cacheKindSummary", "cacheStateSummary",
    ):
        assert f'id="{ident}"' in page, ident
    assert page.count('id="btnCacheRefresh"') == 1
    assert '/static/js/45-cache.js' in page
    assert page.index("/static/js/45-cache.js") < page.index("/static/js/50-drive.js")

    for token in (
        'api("/api/cache")', 'api("/api/cache/scan"', 'api("/api/cache/delete"',
        'api("/api/cache/verify"', "0xF06F", "attrs_named", "name_id",
        "mapping_id", "assets_hash", "layout_key", "fmtAge",
    ):
        assert token in js, token
    assert "CachePage.onShow" in shell
    assert "CachePage.onConn" in conn and "function onConn" in js
    assert '"cache"' in appjs
