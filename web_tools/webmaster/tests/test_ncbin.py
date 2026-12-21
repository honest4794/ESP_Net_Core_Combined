import json
import struct
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import ncbin                          # noqa: E402
import nccachedict                    # noqa: E402
import pytest                         # noqa: E402

# ── 真機 bytes（ESP32-S3-Control-Panel-F，/cache/state.ncst，89 B）──────────
# sys 4 筆（frame_ms=20 / num_pixels=0 / log_debug=0 / cID=60084）
# spi 7 筆（enable / baud=80MHz / phase / pol / sck=21 / mosi=14 / miso=-1）
REAL = bytes.fromhex(
    "4e43535441544500"      # magic "NCSTATE\0"
    "0100"                  # ver 1
    "0000"                  # flags 0
    "0b00"                  # count 11
    "b584aa2c"              # src_hash（值集 CRC）
    "3f000000"              # payload_len 63
    "b584aa2c"              # payload_crc
    "01020114"              # uint 0x00000002 len1 = 20
    "01030100"              # uint 0x00000003 len1 = 0
    "01040100"              # uint 0x00000004 len1 = 0
    "010103b4d503"          # uint 0x00000001 len3 = 60084
    "048180200101"          # bool 0x00080001 = true（key 佔 3 byte）
    "018280200480e89226"    # uint 0x00080002 len4 = 80000000
    "018380200100"          # uint 0x00080003 = 0
    "018480200100"          # uint 0x00080004 = 0
    "02858020012a"          # sint 0x00080005 = 21
    "02868020011c"          # sint 0x00080006 = 14
    "028780200101"          # sint 0x00080007 = -1
)


def _crc(b: bytes) -> int:
    return zlib.crc32(b) & 0xFFFFFFFF


def _varint(v: int) -> bytes:
    out = bytearray()
    while v > 0x7F:
        out.append((v & 0x7F) | 0x80)
        v >>= 7
    out.append(v)
    return bytes(out)


def build_ncstate(recs, magic=b"NCSTATE\0", src_hash=None, ver=2, flags=0, file_fp=0):
    """recs: [(type, key, value_bytes)]；src_hash 預設照 firmware 算式計。

    ver 2（30 B header，有 file_fp）係現在 firmware 寫的版本；
    ver 1（26 B）係舊檔，reader 要照讀得到。
    """
    payload = b""
    for rtype, key, val in recs:
        payload += bytes([rtype]) + _varint(key) + _varint(len(val)) + val
    if src_hash is None:
        src_hash = _crc(payload)
    if ver >= 2:
        hdr = struct.pack("<8sHHHIIII", magic, ver, flags, len(recs), file_fp,
                          src_hash, len(payload), _crc(payload))
    else:
        hdr = struct.pack("<8sHHHIII", magic, ver, flags, len(recs), src_hash,
                          len(payload), _crc(payload))
    return hdr + payload


# ── 真機檔 ────────────────────────────────────────────────────
def test_real_state_ncst():
    r = ncbin.parse(REAL, "/cache/state.ncst")
    assert r["magic"] == "NCSTATE"
    assert r["kind"] == "ncstate"
    assert r["rebuildable"] is True
    assert r["valid"] is True, r["errors"]
    assert r["errors"] == [] and r["warnings"] == []
    assert r["payload_crc_ok"] is True
    assert r["src_hash_ok"] is True          # 值集 CRC 重算 = header
    assert r["value_crc"] == "0x2caa84b5"
    assert r["header"]["ver"] == 1           # 真機舊檔（26 B header）
    assert r["header"]["hdr_len"] == 26
    assert "file_fp" not in r["header"]
    assert r["header"]["count"] == 11
    assert r["header"]["payload_len"] == 63
    assert r["file"]["size"] == 89
    assert len(r["file"]["sha256"]) == 64

    assert r["stats"] == {"n": 11,
                          "by_type": {"uint": 7, "bool": 1, "sint": 3},
                          "by_unit": {"sys": 4, "spi": 7}}
    by_name = {x["name"]: x for x in r["records"]}
    assert by_name["NC_KEY_SYS_FRAME_MS"]["value"] == 20
    assert by_name["NC_KEY_SYS_CID"]["value"] == 60084
    assert by_name["NC_KEY_SPI_BAUD"]["value"] == 80000000
    assert by_name["NC_KEY_SPI_MISO"]["value"] == -1
    assert by_name["NC_KEY_SPI_SCK"]["value"] == 21
    assert by_name["NC_KEY_SPI_ENABLE"]["value_text"] == "true"
    # schema 反查：名／unit／class／來源 JSON path
    assert by_name["NC_KEY_SYS_FRAME_MS"]["unit"] == "sys"
    assert by_name["NC_KEY_SYS_FRAME_MS"]["cls"] == "value"
    assert by_name["NC_KEY_SPI_BAUD"]["path"].startswith("hardware.json")
    # 內部用的 raw bytes 唔應該漏出 API
    assert all("_raw" not in x for x in r["records"])


def test_real_payload_matches_rebuilt_stream():
    """重砌的 record 串流一定要同 payload 逐 byte 一樣（否則值集 CRC 無意義）。"""
    body = REAL[26:]
    recs, errs, pos = ncbin._parse_tlv(body, 11)
    assert errs == [] and pos == len(body)
    for rec in recs:
        assert ncbin._record_value_bytes(rec) is not None
    assert ncbin._records_crc(recs) == _crc(body)


# ── 損壞／邊界 ────────────────────────────────────────────────
def test_bad_magic_is_unknown():
    r = ncbin.parse(b"hello world!" * 4, "/config/system.json")
    assert r["kind"] == "unknown"
    assert r["valid"] is False
    assert r["rebuildable"] is None     # 唔可以扮「權威（唔可重建）」
    assert r["records"] == []
    assert any("magic" in e for e in r["errors"])


def test_truncated_header():
    r = ncbin.parse(REAL[:20], "/cache/x.ncst")
    assert r["valid"] is False
    assert any("header" in e for e in r["errors"])


def test_payload_crc_broken():
    bad = bytearray(REAL)
    bad[-1] ^= 0xFF
    r = ncbin.parse(bytes(bad), "/cache/x.ncst")
    assert r["valid"] is False
    assert r["payload_crc_ok"] is False
    assert any("payload CRC" in e for e in r["errors"])


def test_value_crc_mismatch_is_warning_only():
    """值改過但 payload CRC 一齊改：仍然「格式合法」，只警告值集 CRC 唔對。

    這正是 config 改過、state 快取變舊的情形 —— 唔應該當壞檔刪。
    """
    blob = build_ncstate([(1, 0x02, b"\x14")], src_hash=0x11223344)
    r = ncbin.parse(blob, "/cache/x.ncst")
    assert r["valid"] is True
    assert r["src_hash_ok"] is False
    assert r["payload_crc_ok"] is True
    assert any("值集 CRC" in w for w in r["warnings"])


def test_unknown_record_type_is_skipped():
    blob = build_ncstate([(1, 0x02, b"\x14"), (9, 0x03, b"\xaa\xbb")])
    r = ncbin.parse(blob, "/cache/x.ncst")
    assert r["valid"] is True
    assert [x["type_name"] for x in r["records"]] == ["uint", "?9"]
    assert r["records"][1]["value_text"] == "aabb"


def test_ncstore_shares_envelope():
    blob = build_ncstate([(1, 0x02, b"abc")], magic=b"NCSTORE\0")
    r = ncbin.parse(blob, "/config/store.ncst")
    assert r["magic"] == "NCSTORE"
    assert r["kind"] == "ncstore"
    assert r["rebuildable"] is False
    assert r["valid"] is True, r["errors"]


def test_ncstore_flags_is_generation():
    """NCSTORE 借用 flags 做 generation：唔應該再扮成「config 檔數」／src_hash。"""
    blob = build_ncstate([(1, 0x02, b"\x01")], magic=b"NCSTORE\0", flags=7)
    r = ncbin.parse(blob, "/config/store.ncst")
    h = r["header"]
    assert h["generation"] == 7
    assert "n_files" not in h
    assert "src_hash" not in h and "file_fp" not in h
    assert r["src_hash_ok"] is None          # 唔適用（唔應該當「對唔上」）
    assert r["value_crc"]                    # 仍然計，方便手動核對


def test_ncstore_cred_names_and_password_masked():
    """憑證 key（domain 0x0E）要有名；密碼一律遮蔽（唔經 HTTP 出街）。"""
    blob = build_ncstate([
        (3, 0x0E000001, b"Lab-A-2G"),        # cred[0].ssid
        (3, 0x0E000002, b"s3cret-a"),        # cred[0].pw
        (3, 0x0E000101, b"Lab-B-5G"),        # cred[1].ssid
        (1, 0x0E0000FF, b"\x01"),            # cred.last = slot 1
    ], magic=b"NCSTORE\0")
    r = ncbin.parse(blob, "/config/store.ncst")
    assert r["valid"] is True, r["errors"]
    names = [x.get("name") for x in r["records"]]
    assert names == ["cred[0].ssid", "cred[0].pw", "cred[1].ssid",
                     "cred.last（最後成功連線的 slot）"]
    assert [x.get("unit") for x in r["records"]] == ["ssid", "pw", "ssid", "slot"]
    assert "s3cret-a" not in str(r["records"])
    assert r["records"][1]["value_text"] == "••••••（已遮蔽）"


def test_ver2_header_has_file_fp():
    """ver 2（30 B）：file_fp／n_files 要顯示，payload 由 offset 30 開始。"""
    blob = build_ncstate([(1, 0x02, b"\x14")], flags=4, file_fp=0xDEADBEEF)
    r = ncbin.parse(blob, "/cache/x.ncst")
    assert r["valid"] is True, r["errors"]
    h = r["header"]
    assert h["ver"] == 2 and h["hdr_len"] == 30
    assert h["file_fp"] == "0xdeadbeef"
    assert h["n_files"] == 4
    assert r["records"][0]["value"] == 20


# ── NCNAMES（/data/cache/names.ncc）────────────────────────────
def _build_ncnames(items):
    payload = b""
    for i, s in enumerate(items):
        raw = s.encode()
        payload += struct.pack("<IHH", i, len(raw), 0) + raw
    hdr = struct.pack("<8sHHIII", b"NCNAMES\0", 1, 0, len(items), len(payload),
                      _crc(payload))
    return hdr + payload


@pytest.mark.parametrize("items", [
    ["solid", "breath", "rainbow"],
    ["彩虹", "波浪"],                      # UTF-8 多 byte
    [],
])
def test_ncnames(items):
    r = ncbin.parse(_build_ncnames(items), "/cache/names.ncc")
    assert r["magic"] == "NCNAMES"
    assert r["kind"] == "ncnames"
    assert r["valid"] is True, r["errors"]
    assert r["header"]["count"] == len(items)
    assert [x["value_text"] for x in r["records"]] == items


def test_ncnames_bad_crc():
    blob = bytearray(_build_ncnames(["a", "b"]))
    blob[-1] ^= 0xFF
    r = ncbin.parse(bytes(blob), "/cache/names.ncc")
    assert r["valid"] is False
    assert r["payload_crc_ok"] is False


# ── NCLAYOUT（/data/cache/<key>.ncc）──────────────────────────
def _build_nclayout(plen=8, ver=3, key=0xDEADBEEF, n=(2, 3, 4, 5)):
    payload = bytes(range(plen))
    hdr = struct.pack("<8sIIIIIIIII", b"NCLAYOUT", ver, key, 300,
                      n[0], n[1], n[2], n[3], plen, _crc(payload))
    return hdr + payload


def test_nclayout():
    r = ncbin.parse(_build_nclayout(), "/cache/1a2b3c4d.ncc")
    assert r["magic"] == "NCLAYOUT"
    assert r["kind"] == "nclayout"
    assert r["valid"] is True, r["errors"]
    h = r["header"]
    assert h["ver"] == 3 and h["key"] == "0xdeadbeef" and h["px"] == 300
    assert (h["naprog"], h["njobs"], h["nruns"], h["nvals"]) == (2, 3, 4, 5)
    assert r["records"] == []                 # layout 只解 header
    assert r["payload_crc_ok"] is True


def test_nclayout_payload_length_mismatch():
    blob = _build_nclayout(plen=8)[:-2]       # 剪短 payload
    r = ncbin.parse(blob, "/cache/x.ncc")
    assert r["valid"] is False                # CRC 對唔上
    assert any("CRC" in e for e in r["errors"])
    assert any("長度" in w for w in r["warnings"])


# ── NCMODES（模式目錄）：38 B 真機 bytes＋注入檔 36 B ──────────────
MODES_DEVICE = bytes.fromhex(
    "4e434d4f44455300"      # magic "NCMODES\0"
    "0100"                  # ver 1
    "01"                    # source 1 = local
    "00"                    # reserved
    "02000000"              # count 2
    "addf6fe5"              # records CRC（LE；真機 /cache/modes.ncst）
    "0301" "04" "64656d6f"          # id 0x0103 "demo"
    "0401" "08" "64656d6f5f627566"  # id 0x0104 "demo_buf"
)


def test_ncmodes_device_bytes():
    d = ncbin.parse(MODES_DEVICE, "/cache/modes.ncst")
    assert d["kind"] == "nccatalog"
    assert d["valid"] is True
    assert d["header"]["source_name"] == "local"
    assert [r["name"] for r in d["records"]] == ["demo", "demo_buf"]
    assert [r["key"] for r in d["records"]] == ["0103", "0104"]


def test_ncmodes_crc_bad():
    bad = bytearray(MODES_DEVICE)
    bad[16] ^= 0xFF
    d = ncbin.parse(bytes(bad), "/x")
    assert d["valid"] is False
    assert any("CRC" in e for e in d["errors"])


def test_ncmodes_injected_remote():
    recs = b""
    for mid, name in ((0x0105, b"INJ-A"), (0x0106, b"INJ-B")):
        recs += mid.to_bytes(2, "little") + bytes([len(name)]) + name
    blob = (b"NCMODES\x00" + (1).to_bytes(2, "little") + bytes([2, 0]) +
            (2).to_bytes(4, "little") + zlib.crc32(recs).to_bytes(4, "little") + recs)
    d = ncbin.parse(blob, "/cache/modes.ncst")
    assert d["valid"] is True
    assert d["header"]["source_name"] == "remote"
    assert [r["name"] for r in d["records"]] == ["INJ-A", "INJ-B"]


def _modes_blob(ver, items, src=1):
    """items = [(id, name_bytes, steps[, maxF])]；按 ver 1／2／3 砌 record。"""
    recs = b""
    for it in items:
        mid, name, steps = it[0], it[1], it[2]
        maxf = it[3] if len(it) > 3 else 0
        if ver >= 3:
            recs += (mid.to_bytes(2, "little") + maxf.to_bytes(2, "little") +
                     steps.to_bytes(4, "little") + bytes([len(name)]) + name)
        elif ver == 2:
            recs += (mid.to_bytes(2, "little") + steps.to_bytes(4, "little") +
                     bytes([len(name)]) + name)
        else:
            recs += mid.to_bytes(2, "little") + bytes([len(name)]) + name
    return (b"NCMODES\x00" + ver.to_bytes(2, "little") + bytes([src, 0]) +
            len(items).to_bytes(4, "little") +
            zlib.crc32(recs).to_bytes(4, "little") + recs)


def test_ncmodes_v3_maxf():
    """ver 3：record 多 maxF（每次播放上限）＋steps 仍在；v2 讀得、maxF 當 0。"""
    blob = _modes_blob(3, [(0x0101, b"breathe", 256, 0),
                           (0x0102, b"color", 100, 100)])
    d = ncbin.parse(blob, "/cache/modes.ncst")
    assert d["valid"] is True
    assert d["header"]["ver"] == 3
    assert [(r["name"], r["steps"], r["maxF"]) for r in d["records"]] == [
        ("breathe", 256, 0), ("color", 100, 100)]
    assert d["records"][0]["bytes"] == 9 + len(b"breathe")
    # v2 舊檔仍然讀（maxF=0）
    d2 = ncbin.parse(_modes_blob(2, [(0x0103, b"demo", 256)]), "/x")
    assert d2["valid"] is True and d2["records"][0]["maxF"] == 0


def test_ncmodes_v2_steps():
    """ver 2：record 多 steps（模式報數＝一輪幾多步）；header 有 steps_sum。"""
    blob = _modes_blob(2, [(0x0101, b"breathe", 256), (0x0102, b"color", 128)])
    d = ncbin.parse(blob, "/cache/modes.ncst")
    assert d["valid"] is True
    assert d["header"]["ver"] == 2
    assert d["header"]["steps_sum"] == 384
    assert [(r["name"], r["steps"]) for r in d["records"]] == [
        ("breathe", 256), ("color", 128)]
    assert d["records"][0]["bytes"] == 7 + len(b"breathe")


def test_ncmodes_v1_backcompat_steps_zero():
    """舊 ver 1 檔仍然讀得（steps 當 0），唔好當壞檔。"""
    d = ncbin.parse(_modes_blob(1, [(0x0103, b"demo", 0)]), "/x")
    assert d["valid"] is True
    assert d["header"]["ver"] == 1
    assert d["records"][0]["steps"] == 0
    assert d["records"][0]["name"] == "demo"


# ── NCCFGC（cfg 開機快照，/cache/cfg.ncst）────────────────────
def _build_nccfg(sizes=None, *, ver=2, key_all=0x11223344,
                 key_hw=0x55667788, n_files=5):
    sizes = list(sizes or [10, 20, 30, 40, 50, 60, 70, 80, 90, 100])
    payload = b"".join(bytes([(i + 1) & 0xFF]) * sz for i, sz in enumerate(sizes))
    total = 76 + len(payload)
    hdr = struct.pack("<8sHHIIIIII10I", b"NCCFGC\0\0", ver, 76, key_all,
                      key_hw, n_files, len(payload), total, _crc(payload),
                      *sizes)
    return hdr + payload


def test_nccfg():
    r = ncbin.parse(_build_nccfg(), "/cache/cfg.ncst")
    assert r["magic"] == "NCCFGC"
    assert r["kind"] == "nccfg"
    assert r["rebuildable"] is True
    assert r["valid"] is True, r["errors"]
    assert r["payload_crc_ok"] is True
    h = r["header"]
    assert h["ver"] == 2 and h["hdr_len"] == 76
    assert h["key_all"] == "0x11223344" and h["key_hw_drv"] == "0x55667788"
    assert h["n_files"] == 5 and h["count"] == 10
    assert h["payload_bytes"] == h["payload_len"] == 550
    assert h["total_bytes"] == 626
    assert [x["name"] for x in r["records"]][:5] == [
        "system", "tasks", "resources", "hardware", "devices"]
    assert [x["len"] for x in r["records"]] == [10, 20, 30, 40, 50, 60, 70, 80, 90, 100]
    assert r["records"][0]["value_text"] == "10 B @ 0"
    assert r["records"][1]["value_text"] == "20 B @ 10"
    assert r["stats"]["n"] == 10


def test_nccfg_bad_payload_crc():
    blob = bytearray(_build_nccfg())
    blob[-1] ^= 0xFF
    r = ncbin.parse(bytes(blob), "/cache/cfg.ncst")
    assert r["kind"] == "nccfg"
    assert r["valid"] is False
    assert r["payload_crc_ok"] is False
    assert any("CRC" in e for e in r["errors"])


# ── NCRED（UI registry 表示快取，/cache/ui_registry.ncst）──────
def _build_ncred(count=1, *, ver=2):
    rec = struct.pack("<24s48s48s48s16s24sHBBII",
                      b"control_panel", b"Control Panel", b"desc", b"icon",
                      b"primary", b"system", 1, 1, 0, 1234, 5678)
    assert len(rec) == 220
    payload = struct.pack("<HH", 2, count) + rec * count
    pre = struct.pack("<8sHBBIIII", b"NCRED\0\0\0", ver, 0, 0,
                      0x11111111, 0, len(payload), _crc(payload))
    return pre + struct.pack("<I", _crc(pre)) + payload


def test_ncred():
    r = ncbin.parse(_build_ncred(), "/cache/ui_registry.ncst")
    assert r["magic"] == "NCRED"
    assert r["kind"] == "ncred"
    assert r["rebuildable"] is True
    assert r["valid"] is True, r["errors"]
    assert r["payload_crc_ok"] is True and r["hdr_crc_ok"] is True
    h = r["header"]
    assert h["ver"] == 2 and h["hdr_len"] == 32
    assert h["src_size"] == "0x11111111" and h["count"] == 1
    assert h["ui_ver"] == 2
    assert r["records"][0]["type_name"] == "page"
    assert r["records"][0]["key"] == "control_panel"
    assert r["records"][0]["name"] == "Control Panel"
    assert r["records"][0]["unit"] == "page"
    assert r["records"][0]["len"] == 220
    assert "cat=system" in r["records"][0]["value_text"]


def test_ncred_bad_hdr_and_payload_crc():
    bad_hdr = bytearray(_build_ncred())
    bad_hdr[12] ^= 0xFF                  # src_size 改咗但 hdr_crc 冇更新
    r = ncbin.parse(bytes(bad_hdr), "/cache/ui_registry.ncst")
    assert r["valid"] is False and r["hdr_crc_ok"] is False
    assert any("header CRC" in e for e in r["errors"])

    bad_pay = bytearray(_build_ncred())
    bad_pay[-1] ^= 0xFF
    r2 = ncbin.parse(bytes(bad_pay), "/cache/ui_registry.ncst")
    assert r2["valid"] is False and r2["payload_crc_ok"] is False
    assert any("payload CRC" in e for e in r2["errors"])


def _build_effect_registry_ncred():
    doc = {
        "version": 1,
        "type": "effect_capability_registry",
        "counts": {"effects": 1, "value_generators": 1},
        "effects": [{
            "name": "wave", "source": "builtin_c", "output": "buffer",
            "params": [
                {"key": "gain", "type": "u8", "min": 0, "max": 255,
                 "default": 60, "required": False},
            ],
        }],
        "value_generators": [{
            "name": "math_now", "result": "u12",
            "params": [
                {"key": "end_Time", "type": "u16", "min": 1, "max": 65535,
                 "required": True},
            ],
        }],
    }
    payload = json.dumps(doc, ensure_ascii=False).encode("utf-8")
    pre = struct.pack("<8sHBBIIII", b"NCRED\0\0\0", 1, 0, 0,
                      0, 0, len(payload), _crc(payload))
    return pre + struct.pack("<I", _crc(pre)) + payload


def test_effect_registry_ncred():
    r = ncbin.parse(_build_effect_registry_ncred(), "/cache/effect_registry.ncst")
    assert r["magic"] == "NCRED"
    assert r["kind"] == "effect_registry"
    assert r["valid"] is True, r["errors"]
    # NCRED ver 1 係 effect registry 正常格式：唔好出「UI registry 現時 ver 2」誤導 warning
    assert r["warnings"] == [], r["warnings"]
    assert r["rebuildable"] is True
    assert r["hdr_crc_ok"] is True and r["payload_crc_ok"] is True
    assert r["header"]["ver"] == 1
    assert r["header"]["registry_version"] == 1
    assert r["header"]["counts"] == {"effects": 1, "value_generators": 1}
    assert [(x["type_name"], x["key"]) for x in r["records"]] == [
        ("effect", "wave"), ("value_generator", "math_now")]
    assert "gain:u8 0..255 default=60" in r["records"][0]["value_text"]
    assert "REQUIRED" in r["records"][1]["value_text"]
    assert r["stats"]["by_type"] == {"effect": 1, "value_generator": 1}


def test_effect_registry_bad_crc():
    blob = bytearray(_build_effect_registry_ncred())
    blob[-1] ^= 0xFF
    r = ncbin.parse(bytes(blob), "/cache/effect_registry.ncst")
    assert r["kind"] == "effect_registry"
    assert r["valid"] is False and r["payload_crc_ok"] is False
    assert any("payload CRC" in e for e in r["errors"])


# ── NCSCHED（排程快取，/cache/schedule.ncst）──────────────────
def _build_ncsched(*, repeat=-1):
    frame = bytes(range(13))
    frames = frame * 2
    items = struct.pack("<IHH", 100, 0, 13) + struct.pack("<IHH", 250, 13, 13)
    pre = struct.pack("<8sHHhHIII", b"NCSCHED\0", 1, 2, repeat, 0,
                      111, 222, len(frames))
    body = pre + items + frames
    return pre + struct.pack("<I", _crc(body)) + items + frames


def test_ncsched():
    r = ncbin.parse(_build_ncsched(), "/cache/schedule.ncst")
    assert r["magic"] == "NCSCHED"
    assert r["kind"] == "ncsched"
    assert r["rebuildable"] is True
    assert r["valid"] is True, r["errors"]
    assert r["payload_crc_ok"] is True
    h = r["header"]
    assert h["ver"] == 1 and h["n_items"] == 2 and h["count"] == 2
    assert h["repeat"] == -1 and h["frames_len"] == 26
    assert h["src_size"] == 111 and h["src_mtime"] == 222
    assert [(x["ms"], x["off"], x["len"]) for x in r["records"]] == [
        (100, 0, 13), (250, 13, 13)]
    assert [x["name"] for x in r["records"]] == ["+100 ms", "+250 ms"]


def test_ncsched_bad_crc():
    blob = bytearray(_build_ncsched())
    blob[-1] ^= 0xFF
    r = ncbin.parse(bytes(blob), "/cache/schedule.ncst")
    assert r["valid"] is False and r["payload_crc_ok"] is False
    assert any("CRC" in e for e in r["errors"])


# ── NCDICT（統一 cache key 字典，/cache/keys.ncst）────────────
def _build_ncdict():
    entries = [{
        "kind": 1, "id": 0, "flags": 65, "owner": 1, "state": 1,
        "payload_ver": 2, "source_fp": 0x11223344, "payload_size": 3956,
        "payload_crc": 0, "gen": 3, "built_us": 0, "updated_ms": 0,
        "attr": [0, 0, 0, 0], "payload": "cfg.ncst",
    }, {
        "kind": 9, "id": 1, "flags": 76, "owner": 3, "state": 1,
        "payload_ver": 5, "source_fp": 0x55667788, "payload_size": 300,
        "payload_crc": 0, "gen": 1, "built_us": 0, "updated_ms": 0,
        "attr": [0, 0, 0, 0], "payload": "layout_0001.ncst",
    }]
    return nccachedict.encode(entries, generation=77, updated_ms=1234)


def test_ncdict():
    r = ncbin.parse(_build_ncdict(), "/cache/keys.ncst")
    assert r["magic"] == "NCDICT"
    assert r["kind"] == "ncdict"
    assert r["rebuildable"] is True
    assert r["valid"] is True, r["errors"]
    h = r["header"]
    assert h["ver"] == 1 and h["count"] == 2 and h["generation"] == 77
    assert h["records_crc"] and h["updated_ms"] == 1234
    assert [x["key"] for x in r["records"]] == ["cfg/0", "layout/1"]
    assert [x["name"] for x in r["records"]] == ["cfg.ncst", "layout_0001.ncst"]
    assert [x["unit"] for x in r["records"]] == ["boot", "pixel_paint"]
    assert "state=valid" in r["records"][0]["value_text"]


def test_ncdict_bad_crc():
    blob = bytearray(_build_ncdict())
    blob[-1] ^= 0xFF
    r = ncbin.parse(bytes(blob), "/cache/keys.ncst")
    assert r["kind"] == "ncdict"
    assert r["valid"] is False
    assert r["errors"]


def test_ncbin_js_unknown_not_labeled_authoritative():
    """未知 magic 唔可以扮「權威（唔可重建）」；cfg 要講明係可重建 cache。"""
    js = (Path(__file__).resolve().parents[1] / "static" / "js" / "86-ncbin.js").read_text(
        encoding="utf-8")
    assert "重建性未知（未登記格式）" in js
    assert 'c.rebuildable ? "可重建（cache）" : "權威（唔可重建）"' not in js
    assert "cfg 開機快照" in js


def test_effect_registry_ui_assets_first_collapsed_and_labeled():
    """用家：見唔到新掃描嘅 assets；效果／算法要分清；預設唔好全部展開。"""
    js = (Path(__file__).resolve().parents[1] / "static" / "js" / "86-ncbin.js").read_text(
        encoding="utf-8")
    assert "已掃描效果 assets（實際可用）" in js
    assert "內建效果 types（builtin_c 引擎實作）" in js
    assert "演算法／數值產生器（Value generators）" in js
    assert "card.open = true" not in js          # details 預設摺起
    a = js.index("已掃描效果 assets（實際可用）")
    b = js.index("內建效果 types（builtin_c 引擎實作）")
    c = js.index("演算法／數值產生器（Value generators）")
    assert a < b < c                              # 掃描 assets 最先
    assert "效果名稱：" in js
