#!/usr/bin/env python3
"""panel_port_lab — 舊 mp_Net-Core `slave/lib/hw/TFT.py` ↔ schema v2 panel descriptor 對照。

用途
----
T2（型號庫移植）的一次性對照 lab：舊 repo 嘅 9 個 controller class 係「真值」，
`ports/_panels/*.json` ＋ `ports/_panel_lib/*.json` 係移植結果。呢支腳本：

1. 用 `--old-repo` 指向本機 mp_Net-Core（**唔會寫死路徑**），動態載入舊
   `slave/lib/hw/TFT.py`（fake `machine`／`time`／SpiBusAdapter），真正執行舊 class
   嘅 `init()`，記錄佢送出嘅每一條 cmd、data bytes、delay、RST 時序、set_window。
2. 讀新 descriptor，按 firmware `firmware/components/sw/tft/tft.c` 嘅 schema v2 語意
   （reset → init_repeat 次 init、init_delay_ms、item delay_ms、delay op、variants
   逐層疊加、madctl/colmod 計算）模擬一次 init。
3. 逐 controller 比對：init 命令數／每條 data bytes、delay（總 ms＋逐條）、reset
   （high/low/post/wait＋總時間）、init_repeat、madctl 表（4 rotation × RGB/BGR）、
   COLMOD（565/888）、transport、offset／window、panel 幾何，以及 ST7789 的
   cumulative variants（v1=9／v2=5／v3=2 對舊 `v>=1/v>=2/v>=3`）。
4. 舊 repo 有 port config 的型號（ST7789／ST7796／GC9A01／SH8601），順手讀舊
   `ports/.../config.json` 做 transport／panel 旁證。

結果分三種：
    PASS   所有比較一致（可能有已解釋嘅時序摺合／等價寫法）
    PASS*  只有「有意圖／已記錄」嘅差異（例如 ST7789 用本板 rotation 90）
    FAIL   有未解釋差異

用法
----
    python modules/lab/panel_port_lab/compare.py --old-repo <path-to-mp_Net-Core>
    python modules/lab/panel_port_lab/compare.py --old-repo <...> --show-old NV3030B
    python modules/lab/panel_port_lab/compare.py --old-repo <...> --markdown
    python modules/lab/panel_port_lab/compare.py --old-repo <...> --json

退出碼：0 = 冇 FAIL；1 = 有 FAIL；2 = 用法／路徑問題。
"""
from __future__ import annotations

import argparse
import contextlib
import inspect
import io
import json
import re
import sys
import types
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO_ROOT = HERE.parents[2]  # modules/lab/panel_port_lab -> repo root

DESC_DIRS = (REPO_ROOT / "ports" / "_panels", REPO_ROOT / "ports" / "_panel_lib")
CONTROLLERS = ("ST7789", "ST7796", "ST7735", "GC9A01", "GC9D01", "ILI9341",
               "NV3030B", "RM67162", "SH8601")

# 舊 repo 有實際 port config 嘅型號（做 transport／panel 旁證；冇 config 嘅照舊 class）。
OLD_CONFIGS = {
    "ST7789": ("ports/S3/ESP32-S3-Control_Panel_F/config.json",
               "ports/S3/ESP32-S3-Touch-LCD-2.8/config.json"),
    "ST7796": ("ports/S3/ESP32-S3-N16R8-V1.0/config.json",),
    "GC9A01": ("ports/S3/ESP32-S3-N16R8-LCD-V1.0/config.json",),
    "SH8601": ("ports/S3/ESP32-S3-Touch-AMOLED-1.91/config.json",),
}

# 新 descriptor 嘅 transport 設計（plan §1.4）；old evidence 分開記。
EXPECT_TRANSPORT = {
    "ST7789": {"kind": "spi", "lanes": 1, "dc": True},
    "ST7796": {"kind": "i80", "lanes": 8, "dc": True},
    "ST7735": {"kind": "spi", "lanes": 1, "dc": True},
    "GC9A01": {"kind": "spi", "lanes": 1, "dc": True},
    "GC9D01": {"kind": "spi", "lanes": 1, "dc": True},
    "ILI9341": {"kind": "spi", "lanes": 1, "dc": True},
    "NV3030B": {"kind": "spi", "lanes": 1, "dc": True},
    "RM67162": {"kind": "spi", "lanes": 4, "dc": False},
    "SH8601": {"kind": "spi", "lanes": 4, "dc": False},
}

# 上板狀態（要同 README／docs 一致；plan §1.4 講「除 ST7789／ST7796 外其餘 7 個未上板」，
# 但 ST7796 本 repo 只有 I80 host 路徑、冇實機面板，舊 N16R8 顯示路徑亦未接通——所以
# 實際只有 ST7789 係已上板；ST7796 明確標「未上板」。
ON_BOARD = {
    "ST7789": (True, "on-board (Control-Panel-F SPI; verified in this repo 2026-12-05)"),
    "ST7796": (False, "not on board (I80 host path only; no I80 panel here; old N16R8 display path broken per old config_audit sec.4.1)"),
    "ST7735": (False, "not on board (host + legacy code comparison only)"),
    "GC9A01": (False, "not on board (host + legacy code comparison only)"),
    "GC9D01": (False, "not on board (host + legacy code comparison only)"),
    "ILI9341": (False, "not on board (host + legacy code comparison only)"),
    "NV3030B": (False, "not on board (host + legacy code comparison only)"),
    "RM67162": (False, "not on board (host + legacy code comparison only)"),
    "SH8601": (False, "not on board (host + legacy code comparison only)"),
}

DESC_MAX_BYTES = 63       # NC_PANEL_DESC_MAX 64 含 NUL
JSON_MAX_BYTES = 16 * 1024
RESET_DEFAULT = {"high_ms": 10, "low_ms": 50, "post_ms": 50, "wait_ms": 100}


# ─────────────────────────── 小工具 ───────────────────────────

def num(v) -> int:
    """JSON 數值：int 或 "0x.." 字串。"""
    if isinstance(v, bool):
        raise ValueError(f"not a number: {v!r}")
    if isinstance(v, int):
        return v
    if isinstance(v, str) and re.fullmatch(r"0[xX][0-9A-Fa-f]+", v):
        return int(v, 16)
    raise ValueError(f"not a number: {v!r}")


def hexs(data: bytes) -> str:
    return " ".join(f"{b:02X}" for b in data) if data else "-"


def cmds_sig(cmds) -> list[tuple[int, bytes]]:
    return [(c["cmd"], c["data"]) for c in cmds]


def delays_of(cmds) -> list[int]:
    return [c["delay"] for c in cmds]


def detect_repeat(cmds) -> int:
    """舊 init 序列如果係 k 次完整重複（同 cmd/data/delay），回傳 k；否則 1。"""
    n = len(cmds)
    for k in range(8, 1, -1):
        if n % k != 0:
            continue
        m = n // k
        if m == 0:
            continue
        block = cmds[:m]
        if all(cmds[i]["cmd"] == block[i % m]["cmd"] and
               cmds[i]["data"] == block[i % m]["data"] and
               cmds[i]["delay"] == block[i % m]["delay"] for i in range(n)):
            return k
    return 1


# ─────────────────────── 舊 TFT.py 載入／執行 ───────────────────────

class _FakePin:
    def __init__(self, rec):
        self.rec = rec

    def init(self, *args, **kwargs):
        return None

    def value(self, v=None):
        if v is not None:
            self.rec.pin(int(v))


class _FakeTime:
    def __init__(self, rec):
        self.rec = rec

    def sleep_ms(self, ms):
        self.rec.delay(ms)

    def sleep(self, s):
        self.rec.delay(int(round(float(s) * 1000)))


class Recorder:
    """記錄舊 driver 嘅時序事件：rst／delay／cmd／data／win_call／win_eff。"""

    def __init__(self):
        self.events: list[tuple] = []

    def delay(self, ms):
        self.events.append(("delay", int(ms)))

    def pin(self, level):
        self.events.append(("rst", int(level)))

    def cmd(self, cmd, data):
        self.events.append(("cmd", int(cmd), bytes(data or b"")))

    def data(self, data):
        self.events.append(("data", bytes(data or b"")))

    def win_call(self, *args):
        self.events.append(("win_call", args))

    def win_eff(self, *args):
        self.events.append(("win_eff", args))


class FakeBus:
    """扮舊 `SpiBusAdapter`／`I80BusAdapter`：cmd／data／window 記錄＋base reset 時序。"""

    def __init__(self, rec: Recorder, base_reset: tuple[int, int]):
        self._rec = rec
        self._base_reset = base_reset
        self._spi = None
        self._dc = _FakePin(rec)
        self._cs = _FakePin(rec)
        self._rst = _FakePin(rec)

    def write_cmd(self, cmd):
        self._rec.cmd(cmd, b"")

    def write_data(self, data):
        self._rec.data(data)

    def write_cmd_data(self, cmd, data=None):
        self._rec.cmd(cmd, data or b"")

    def set_window(self, x0, y0, x1, y1):
        self._rec.win_eff(x0, y0, x1, y1)

    def reset(self):
        # 同舊 SpiBusAdapter／I80BusAdapter.reset()：low → delay → high → delay
        self._rst.value(0)
        self._rec.delay(self._base_reset[0])
        self._rst.value(1)
        self._rec.delay(self._base_reset[1])

    def flush(self):
        return None

    def wait(self, handle=None):
        return None


def load_legacy(old_repo: Path):
    """動態載入舊 `slave/lib/hw/TFT.py`；回傳 namespace（classes 可直接 new）。"""
    tft_py = old_repo / "slave" / "lib" / "hw" / "TFT.py"
    if not tft_py.is_file():
        raise FileNotFoundError(f"legacy TFT.py not found: {tft_py}")
    src = tft_py.read_text(encoding="utf-8")
    fake_machine = types.ModuleType("machine")

    class _Pin:
        OUT = 1
        IN = 0

        def __init__(self, *args, **kwargs):
            pass

        def init(self, *args, **kwargs):
            pass

        def value(self, *args, **kwargs):
            pass

    fake_machine.Pin = _Pin
    saved = sys.modules.get("machine")
    sys.modules["machine"] = fake_machine
    ns = {"__name__": "legacy_tft", "__file__": str(tft_py)}
    try:
        exec(compile(src, str(tft_py), "exec"), ns)
    finally:
        if saved is None:
            sys.modules.pop("machine", None)
        else:
            sys.modules["machine"] = saved
    if "TFT" not in ns:
        raise RuntimeError(f"legacy TFT.py did not define class TFT: {tft_py}")
    _install_window_wrappers(ns)
    return ns


def _install_window_wrappers(ns) -> None:
    """包住 set_window：記錄呼叫（GC9D01／NV3030B 自訂 set_window 直接寫 raw cmd）。"""

    def wrap(cls):
        orig = cls.set_window

        def wrapped(self, x0, y0, x1=None, y1=None):
            bus = getattr(self, "_bus", None)
            rec = getattr(bus, "_rec", None) if bus is not None else None
            if rec is not None:
                rec.win_call(x0, y0, x1, y1)
            return orig(self, x0, y0, x1, y1)

        cls.set_window = wrapped

    wrap(ns["TFT"])
    for cname in ("GC9D01", "NV3030B"):
        cls = ns.get(cname)
        if cls is not None and "set_window" in cls.__dict__:
            wrap(cls)


def parse_base_reset(old_repo: Path) -> tuple[tuple[int, int], str]:
    """由舊 `slave/lib/sys/bus_adapter.py` 抽 base reset 兩個 sleep；失敗 fallback 50/50。"""
    p = old_repo / "slave" / "lib" / "sys" / "bus_adapter.py"
    if p.is_file():
        src = p.read_text(encoding="utf-8", errors="replace")
        m = re.search(
            r"class SpiBusAdapter\b.*?\n    def reset\(self\):\n(.*?)(?=\n    def |\nclass |\Z)",
            src, re.S)
        if m:
            vals = [int(x) for x in re.findall(r"sleep_ms\((\d+)\)", m.group(1))]
            if len(vals) == 2:
                return (vals[0], vals[1]), "slave/lib/sys/bus_adapter.py SpiBusAdapter.reset"
    return (50, 50), "fallback 50/50 (old bus_adapter.py not readable)"


def run_old(ns, pid: str, panel: dict, *, rotation=None, color_order=None,
            invert=None, bpp: int = 2, variant: int = 0,
            base_reset: tuple[int, int] = (50, 50)) -> list[tuple]:
    """new 舊 class 一次，回傳記錄事件。"""
    rec = Recorder()
    bus = FakeBus(rec, base_reset)
    ns["time"] = _FakeTime(rec)  # TFT.py 嘅 `_sleep_ms`／`time.sleep_ms` 都经 ns['time']
    cls = ns[pid]
    kwargs = dict(
        spi=None, dc=None, cs=None, rst=None,
        width=panel["width"], height=panel["height"],
        rotation=panel.get("rotation", 0) if rotation is None else rotation,
        color_order=panel.get("color_order", "RGB") if color_order is None else color_order,
        invert=panel.get("invert", False) if invert is None else invert,
        pixel_format="RGB565_BE" if bpp == 2 else "RGB888",
        bytes_per_pixel=bpp,
        adapter=bus,
    )
    if pid == "ST7789":
        kwargs["variant"] = variant
    cls(**kwargs)
    return rec.events


def default_class_args(ns, pid: str) -> dict:
    """由舊 class `__init__` signature 抽 width/height/rotation/color_order/invert 等預設。"""
    sig = inspect.signature(ns[pid].__init__)
    out = {}
    for k in ("width", "height", "rotation", "color_order", "invert",
              "pixel_format", "bytes_per_pixel"):
        p = sig.parameters.get(k)
        if p is not None and p.default is not inspect.Parameter.empty:
            out[k] = p.default
    return out


# ─────────────────────── 舊事件 → 結構化 trace ───────────────────────

def parse_reset(pre: list[tuple], base_reset: tuple[int, int]) -> dict:
    """拆 pre-command 事件：base reset（low/high/wait）＋ class 自訂 reset＋leading delay。"""
    out = {"raw": pre, "base_low": None, "base_high": None, "base_wait": None,
           "explicit": None, "explicit_holds": None, "leading": 0}
    ev = list(pre)
    i = 0

    def take_rst(level):
        nonlocal i
        if i < len(ev) and ev[i] == ("rst", level):
            i += 1
            return True
        return False

    def take_delay():
        nonlocal i
        if i < len(ev) and ev[i][0] == "delay":
            v = ev[i][1]
            i += 1
            return v
        return None

    if take_rst(0):
        out["base_low"] = take_delay()
        if take_rst(1):
            out["base_high"] = take_delay()
            out["base_wait"] = take_delay()  # TFT.__init__ `_sleep_ms(100)`

    rest = ev[i:]
    j = 0
    while j < len(rest) and rest[j][0] == "delay":
        out["leading"] += rest[j][1]
        j += 1
    extra = rest[j:]
    if extra:
        holds = []
        level = None
        ms = 0
        for e in extra:
            if e[0] == "rst":
                if level is not None:
                    holds.append((level, ms))
                level, ms = e[1], 0
            elif e[0] == "delay":
                ms += e[1]
        if level is not None:
            holds.append((level, ms))
        out["explicit_holds"] = holds
        if len(holds) == 3 and holds[0][0] == 1 and holds[1][0] == 0 and holds[2][0] == 1:
            out["explicit"] = {"high": holds[0][1], "low": holds[1][1], "post": holds[2][1]}
    base = (out["base_low"] or 0) + (out["base_high"] or 0) + (out["base_wait"] or 0)
    explicit = sum(out["explicit"].values()) if out["explicit"] else 0
    out["base_total"] = base
    out["explicit_total"] = explicit
    out["total"] = base + explicit + out["leading"]
    out["pre_cmd_total"] = sum(e[1] for e in pre if e[0] == "delay")
    return out


def parse_init_cmds(events: list[tuple]) -> list[dict]:
    """cmd／delay 事件 → [{cmd, data, delay}]；delay 累加到前一條 cmd。"""
    cmds: list[dict] = []
    pending = 0
    for ev in events:
        if ev[0] == "cmd":
            if pending and cmds:
                cmds[-1]["delay"] += pending
            pending = 0
            cmds.append({"cmd": ev[1], "data": ev[2], "delay": 0})
        elif ev[0] == "delay":
            pending += ev[1]
        elif ev[0] == "data":
            continue  # 只會喺自訂 set_window 出現，已經切走
    if pending and cmds:
        cmds[-1]["delay"] += pending
    return cmds


def parse_window(events: list[tuple]) -> dict | None:
    if not events:
        return None
    info = {"call": None, "eff": None, "raw": None}
    for ev in events:
        if ev[0] == "win_call":
            info["call"] = ev[1]
        elif ev[0] == "win_eff":
            info["eff"] = ev[1]
    if info["eff"] is None:
        regs = {}
        pending_cmd = None
        for ev in events:
            if ev[0] == "cmd":
                pending_cmd = ev[1]
            elif ev[0] == "data" and pending_cmd in (0x2A, 0x2B):
                b = ev[1]
                if len(b) >= 4:
                    regs[pending_cmd] = (b[0] << 8 | b[1], b[2] << 8 | b[3])
                pending_cmd = None
        if 0x2A in regs and 0x2B in regs:
            info["raw"] = {"x": regs[0x2A], "y": regs[0x2B]}
            info["eff"] = (regs[0x2A][0], regs[0x2B][0], regs[0x2A][1], regs[0x2B][1])
    return info


def trace_old(events: list[tuple], base_reset: tuple[int, int]) -> dict:
    cut = next((i for i, e in enumerate(events) if e[0] in ("win_call", "win_eff")), len(events))
    pre, win_events = events[:cut], events[cut:]
    first_cmd = next((i for i, e in enumerate(pre) if e[0] == "cmd"), len(pre))
    pre_cmd, init_events = pre[:first_cmd], pre[first_cmd:]
    return {
        "reset": parse_reset(pre_cmd, base_reset),
        "cmds": parse_init_cmds(init_events),
        "window": parse_window(win_events),
    }


# ─────────────────────── schema v2 descriptor 模擬器 ───────────────────────

def resolve_cmd(it: dict, regs: dict) -> int:
    c = it.get("cmd")
    if isinstance(c, int) and not isinstance(c, bool):
        return c
    if isinstance(c, str):
        if re.fullmatch(r"0[xX][0-9A-Fa-f]+", c):
            return int(c, 16)
        if c in regs:
            return regs[c]
    raise ValueError(f"cannot resolve cmd: {c!r}")


def desc_madctl(d: dict, rotation: int, color_order: str) -> int:
    m = num(d["madctl"]["rot"][rotation // 90])
    if color_order == "BGR":
        m |= num(d["madctl"]["bgr_bit"])
    return m


def desc_colmod(d: dict, color_format: str) -> int:
    key = "RGB888" if color_format == "RGB888" else "RGB565"
    return num(d["colmod"][key])


def simulate(d: dict, *, init_variant=None, rotation=None, color_order=None,
             invert=None, color_format=None) -> dict:
    """按 C `nc_tft_init()` 語意（tft.c）模擬 descriptor 一次 init。"""
    panel = d["panel"]
    rot = panel.get("rotation", 0) if rotation is None else rotation
    co = panel.get("color_order", "RGB") if color_order is None else color_order
    inv = panel.get("invert", False) if invert is None else invert
    cf = panel.get("color_format", "RGB565_BE") if color_format is None else color_format
    iv = panel.get("init_variant", 0) if init_variant is None else init_variant
    regs = {k: num(v) for k, v in d["regs"].items()}
    madctl = desc_madctl(d, rot, co)
    colmod = desc_colmod(d, cf)
    init_delay = num(d.get("init_delay_ms", 0))
    repeat = num(d.get("init_repeat", 1))
    rst_in = d.get("reset", {})
    reset = {k: num(rst_in.get(k, v)) for k, v in RESET_DEFAULT.items()}
    events: list[tuple] = []

    def emit(cmd: int, data: bytes, delay: int):
        events.append(("cmd", cmd, bytes(data)))
        if delay:
            events.append(("delay", int(delay)))

    for _ in range(repeat):
        for it in d["init"]:
            op = it.get("op", "cmd")
            if op == "cmd":
                cmd = resolve_cmd(it, regs)
                mode = it.get("mode")
                if mode == "madctl":
                    data = bytes([madctl])
                elif mode == "colmod":
                    data = bytes([colmod])
                else:
                    data = bytes(num(b) for b in it.get("data", []))
                delay = num(it["delay_ms"]) if "delay_ms" in it else init_delay
                emit(cmd, data, delay)
            elif op == "inv":
                delay = num(it["delay_ms"]) if "delay_ms" in it else init_delay
                emit(regs["inv_on"] if inv else regs["inv_off"], b"", delay)
            elif op == "delay":
                dly = num(it.get("delay_ms", 0))
                if dly:
                    events.append(("delay", dly))
            elif op == "variant":
                for layer in range(iv):
                    for c in d.get("variants", {}).get(str(layer + 1), []):
                        cmd = resolve_cmd(c, regs)
                        data = bytes(num(b) for b in c.get("data", []))
                        delay = num(c["delay_ms"]) if "delay_ms" in c else init_delay
                        emit(cmd, data, delay)
            else:
                raise ValueError(f"unknown init op: {op!r}")
    return {
        "reset": reset,
        "cmds": parse_init_cmds(events),
        "repeat": repeat,
        "madctl": madctl,
        "colmod": colmod,
        "init_variant": iv,
        "rotation": rot,
        "color_order": co,
        "invert": inv,
        "color_format": cf,
    }


def expected_window(d: dict, rotation=None) -> tuple[int, int, int, int]:
    """renderer init 完會 set_window(0,0,view_w-1,view_h-1)＋x/y offset。"""
    panel = d["panel"]
    rot = panel.get("rotation", 0) if rotation is None else rotation
    w, h = num(panel["width"]), num(panel["height"])
    vw, vh = (h, w) if rot in (90, 270) else (w, h)
    x0, y0 = num(panel.get("x_offset", 0)), num(panel.get("y_offset", 0))
    return (x0, y0, x0 + vw - 1, y0 + vh - 1)


def describe_delay_model(d: dict, nrst: dict) -> dict:
    """列 descriptor 點樣表達舊碼嘅 delay：init_delay_ms／item delay_ms／delay op／repeat／reset。"""
    init = d.get("init", [])
    item_delays = []
    delay_ops = []
    for i, it in enumerate(init):
        op = it.get("op", "cmd")
        if "delay_ms" not in it:
            continue
        if op == "delay":
            delay_ops.append(num(it["delay_ms"]))
        else:
            item_delays.append({"index": i, "op": op,
                                "cmd": it.get("cmd", op) if op == "cmd" else op,
                                "delay_ms": num(it["delay_ms"])})
    variant_delays = []
    for k, seq in (d.get("variants") or {}).items():
        for i, it in enumerate(seq):
            if "delay_ms" in it:
                variant_delays.append({"layer": k, "index": i,
                                       "cmd": it.get("cmd"), "delay_ms": num(it["delay_ms"])})
    return {
        "init_delay_ms": num(d.get("init_delay_ms", 0)),
        "init_repeat": num(d.get("init_repeat", 1)),
        "item_delays": item_delays,
        "delay_ops": delay_ops,
        "variant_delays": variant_delays,
        "reset": dict(nrst),
    }


# ─────────────────────── 舊 config 旁證 ───────────────────────

def load_old_configs(old_repo: Path) -> dict[str, dict]:
    out = {}
    for pid, rels in OLD_CONFIGS.items():
        for rel in rels:
            p = old_repo / rel
            if not p.is_file():
                continue
            try:
                out[rel] = json.loads(p.read_text(encoding="utf-8"))
            except (json.JSONDecodeError, UnicodeDecodeError):
                continue
    return out


def tft_config_summary(cfg: dict) -> dict:
    tft = cfg.get("TFT") or {}
    spi_list = (cfg.get("SPI") or {}).get("list") or []
    # 只取 TFT 用嗰條 SPI（TFT.spi_id）；唔好將其他 SPI bus（例 APA102）嘅 data_pins 混埋。
    spi_id = tft.get("spi_id")
    chosen = None
    for item in spi_list:
        if spi_id is not None and item.get("id") == spi_id:
            chosen = item
            break
    if chosen is None and len(spi_list) == 1:
        chosen = spi_list[0]
    data_pins = list((chosen or {}).get("data_pins") or [])
    i80 = cfg.get("I80") or {}
    return {
        "driver": tft.get("driver"),
        "enable": tft.get("enable"),
        "spi_id": spi_id,
        "width": tft.get("width"), "height": tft.get("height"),
        "rotation": tft.get("rotation"),
        "color_order": tft.get("color_order"),
        "invert": tft.get("invert"),
        "variant": tft.get("variant"),
        "pins": tft.get("pins") or {},
        "spi_enable": (cfg.get("SPI") or {}).get("enable"),
        "spi_data_pins": data_pins,
        "i80_enable": i80.get("enable"),
        "i80_data_count": len(i80.get("data") or []),
    }


# ─────────────────────── 對照本體 ───────────────────────

class Result:
    def __init__(self, pid: str, source: str, desc: dict, old_defaults: dict,
                 on_board: tuple[bool, str]):
        self.pid = pid
        self.source = source
        self.desc = desc
        self.old_defaults = old_defaults
        self.on_board = on_board
        self.checks: list[dict] = []
        self.notes: list[str] = []
        self.tables: dict = {}

    def check(self, name: str, ok: bool, detail: str, *, known: bool = False):
        self.checks.append({"name": name, "ok": bool(ok), "known": bool(known),
                            "detail": detail})

    def note(self, text: str):
        self.notes.append(text)

    @property
    def failed(self) -> bool:
        return any(not c["ok"] and not c["known"] for c in self.checks)

    @property
    def known_diffs(self) -> list[dict]:
        return [c for c in self.checks if not c["ok"] and c["known"]]

    @property
    def verdict(self) -> str:
        if self.failed:
            return "FAIL"
        if self.known_diffs:
            return "PASS*"
        return "PASS"


def find_descriptor(pid: str):
    for d in DESC_DIRS:
        if not d.is_dir():
            continue
        for p in sorted(d.glob("*.json")):
            if p.stem.lower() == pid.lower():
                return p, json.loads(p.read_text(encoding="utf-8"))
    return None, None


def old_signature_defaults(ns, pid: str) -> dict:
    out = default_class_args(ns, pid)
    return out


def compare_one(pid: str, desc_path: Path, d: dict, ns, base_reset, old_configs: dict) -> Result:
    res = Result(pid, desc_path.relative_to(REPO_ROOT).as_posix(), d,
                 old_signature_defaults(ns, pid), ON_BOARD[pid])
    panel = d["panel"]
    rot = panel.get("rotation", 0)
    co = panel.get("color_order", "RGB")
    inv = panel.get("invert", False)
    iv = panel.get("init_variant", 0)

    # ── 0) desc／檔案基本大小（C NC_PANEL_DESC_MAX 64 含 NUL；JSON 16 KiB）──
    desc_bytes = len(d.get("desc", "").encode("utf-8"))
    res.check("desc bytes", desc_bytes <= DESC_MAX_BYTES,
              f"{desc_bytes} B (C NC_PANEL_DESC_MAX=64 incl NUL, so <= {DESC_MAX_BYTES})")
    json_bytes = desc_path.stat().st_size
    res.check("descriptor size", json_bytes <= JSON_MAX_BYTES,
              f"{json_bytes} B <= {JSON_MAX_BYTES} B")

    # ── 1) 預設配置：舊 trace vs descriptor 模擬 ──
    old_ev = run_old(ns, pid, panel, base_reset=base_reset)
    old_tr = trace_old(old_ev, base_reset)
    new_sim = simulate(d)
    old_cmds, new_cmds = old_tr["cmds"], new_sim["cmds"]
    res.tables["old_cmds"] = old_cmds
    res.tables["new_cmds"] = new_cmds
    res.tables["old_reset"] = old_tr["reset"]
    res.tables["new_reset"] = new_sim["reset"]

    # init 命令／bytes（ST7796 允許新 descriptor 多一條 intentional inv_off）
    allow_extra = []
    if pid == "ST7796":
        allow_extra = [{"cmd": 0x20, "data": b"", "delay": 0,
                        "why": "intentional {op:'inv'} (invert=false -> INVOFF 0x20); old ST7796.init has no INV"}]
    old_sig, new_sig = cmds_sig(old_cmds), cmds_sig(new_cmds)
    old_del, new_del = delays_of(old_cmds), delays_of(new_cmds)
    extra_notes = []
    if allow_extra:
        trimmed = list(zip(new_sig, new_del))
        for ex in allow_extra:
            for k in range(len(trimmed) - 1, -1, -1):
                if trimmed[k][0] == (ex["cmd"], ex["data"]) and trimmed[k][1] == ex["delay"]:
                    trimmed.pop(k)
                    extra_notes.append(ex["why"])
                    break
        cmp_new_sig = [t[0] for t in trimmed]
        cmp_new_del = [t[1] for t in trimmed]
    else:
        cmp_new_sig, cmp_new_del = new_sig, new_del

    init_ok = old_sig == cmp_new_sig
    delay_ok = old_del == cmp_new_del
    res.check("init cmds/data", init_ok,
              f"old {len(old_sig)} cmds vs new {len(new_sig)} cmds"
              + ("; common sequence (after allowed extra) matches" if allow_extra and init_ok else ""))
    res.check("init delays", delay_ok,
              f"old total {sum(old_del)} ms vs new total {sum(new_del)} ms; per-cmd delays "
              + ("match" if delay_ok else "differ"))
    if not init_ok:
        for k in range(max(len(old_sig), len(cmp_new_sig))):
            o = old_sig[k] if k < len(old_sig) else None
            n = cmp_new_sig[k] if k < len(cmp_new_sig) else None
            if o != n:
                res.note(f"first init diff @{k}: old={fmt_pair(o)} new={fmt_pair(n)}")
                break
    if not delay_ok:
        for k in range(max(len(old_del), len(cmp_new_del))):
            o = old_del[k] if k < len(old_del) else None
            n = cmp_new_del[k] if k < len(cmp_new_del) else None
            if o != n:
                res.note(f"first delay diff @{k}: old={o} new={n}")
                break
    for note in extra_notes:
        res.note(note)

    old_bytes = sum(len(c["data"]) for c in old_cmds)
    new_bytes = sum(len(c["data"]) for c in new_cmds)
    max_data = max((len(c["data"]) for c in new_cmds), default=0)
    res.tables.update(old_bytes=old_bytes, new_bytes=new_bytes, max_data=max_data,
                      old_init_ms=sum(old_del), new_init_ms=sum(new_del))

    # ── 2) init_repeat ──
    old_repeat = detect_repeat(old_cmds)
    res.check("init_repeat", old_repeat == new_sim["repeat"],
              f"old detected {old_repeat} vs descriptor {new_sim['repeat']}")
    if pid == "ST7789":
        res.note(f"descriptor init[] has {len(d['init'])} items = 5 cmd + 1 variant op; old v0 sends "
                 f"5 cmds (plan table 'init 6' counts descriptor items); variants comparison below: "
                 f"old v1/v2/v3 = 14/15/17 cmds -> new cumulative 14/19/21 cmds")
    if pid == "ST7796":
        res.note(f"descriptor init[] has {len(d['init'])} items = 18 cmds + 1 intentional inv op; "
                 f"old class sends 18 cmds (plan table 'init 18' counts commands); old has no INV in init")

    # ── 3) reset ──
    orst = old_tr["reset"]
    nrst = new_sim["reset"]
    base_total = orst["base_total"]
    if orst["explicit"]:
        exp_reset = {
            "high_ms": orst["explicit"]["high"],
            "low_ms": orst["explicit"]["low"],
            "post_ms": orst["explicit"]["post"],
            "wait_ms": base_total,
        }
        reset_ok = nrst == exp_reset
        old_desc = (f"old base reset low{orst['base_low']}/high{orst['base_high']}/wait"
                    f"{orst['base_wait']} (={base_total}ms) then class reset "
                    f"high{orst['explicit']['high']}/low{orst['explicit']['low']}/"
                    f"post{orst['explicit']['post']} (={orst['explicit_total']}ms)")
        new_desc = (f"new {{{nrst['high_ms']},{nrst['low_ms']},{nrst['post_ms']},"
                    f"{nrst['wait_ms']}}} (={sum(nrst.values())}ms)")
        res.check("reset profile", reset_ok,
                  f"{old_desc} -> normalized {new_desc}; expected {exp_reset}")
        old_total = orst["pre_cmd_total"]
        new_total = sum(nrst.values())
        res.check("reset total time", old_total == new_total,
                  f"old {old_total} ms vs new {new_total} ms")
        res.note("reset normalization: old base reset+wait then class reset (two stages) is "
                 "folded into one reset high->low->high->wait; total time is identical")
    else:
        exp_reset = {"high_ms": RESET_DEFAULT["high_ms"],
                     "low_ms": orst["base_low"], "post_ms": orst["base_high"],
                     "wait_ms": orst["base_wait"]}
        reset_ok = nrst == exp_reset
        res.check("reset profile", reset_ok,
                  f"old base reset low{orst['base_low']}/high{orst['base_high']}/wait"
                  f"{orst['base_wait']} -> descriptor {nrst}; expected default {exp_reset}")
        old_total = orst["pre_cmd_total"]
        new_total = sum(nrst.values())
        if old_total == new_total:
            res.check("reset total time", True,
                      f"old {old_total} ms (base {base_total} + leading {orst['leading']}) "
                      f"vs new {new_total} ms")
            if orst["leading"]:
                res.note(f"old init leading {orst['leading']} ms (before first cmd) is folded "
                         f"into new reset.high_ms={nrst['high_ms']}; total time identical")
        else:
            delta = new_total - old_total
            res.check("reset total time", False,
                      f"old {old_total} ms (base {base_total} + leading {orst['leading']}) "
                      f"vs new {new_total} ms (delta {delta:+d} ms)", known=True)
            res.note(f"reset total delta {delta:+d} ms: new default reset.high_ms="
                     f"{nrst['high_ms']} adds an initial high hold; old base reset starts at low "
                     f"and this class has no leading delay (lead accepted this 10 ms)")
    res.tables["old_reset_total"] = orst["pre_cmd_total"]
    res.tables["new_reset_total"] = sum(nrst.values())
    res.tables["delay_model"] = describe_delay_model(d, nrst)

    # ── 4) madctl 表：4 rotation × RGB/BGR ──
    rot_ok = 0
    rot_total = 0
    bgr_ok = 0
    bgr_total = 0
    madctl_rows = []
    for r in (0, 90, 180, 270):
        old_ev_r = run_old(ns, pid, panel, rotation=r, color_order="RGB",
                           base_reset=base_reset)
        old_tr_r = trace_old(old_ev_r, base_reset)
        old_m = last_reg(old_tr_r["cmds"], 0x36)
        new_m = desc_madctl(d, r, "RGB")
        rot_total += 1
        rot_ok += int(old_m == new_m)
        madctl_rows.append((f"rot{r}/RGB", old_m, new_m))
    for r in (0, 90, 180, 270):
        old_ev_r = run_old(ns, pid, panel, rotation=r, color_order="BGR",
                           base_reset=base_reset)
        old_tr_r = trace_old(old_ev_r, base_reset)
        old_m = last_reg(old_tr_r["cmds"], 0x36)
        new_m = desc_madctl(d, r, "BGR")
        bgr_total += 1
        bgr_ok += int(old_m == new_m)
        madctl_rows.append((f"rot{r}/BGR", old_m, new_m))
    res.tables["madctl_rows"] = madctl_rows
    mad_ok = rot_ok == rot_total and bgr_ok == bgr_total
    if pid == "SH8601" and not mad_ok:
        # 舊 SH8601 完全忽略 color_order（永遠 0xF0）；新 descriptor 支援 BGR override。
        res.check("madctl table", False,
                  f"RGB {rot_ok}/{rot_total}; BGR {bgr_ok}/{bgr_total} "
                  f"(old SH8601 ignores color_order: always 0xF0; new BGR override -> 0xF8)",
                  known=True)
        res.note("SH8601: old class always writes 0x36 0xF0 (no _get_madctl_cmd / no update hooks); "
                 "new descriptor madctl.rot=4x0xF0 + bgr_bit 0x08; default RGB -> 0xF0 (same), "
                 "explicit color_order=BGR would give 0xF8 (new capability, not in old code; not on board)")
    else:
        res.check("madctl table", mad_ok,
                  f"RGB {rot_ok}/{rot_total}; BGR {bgr_ok}/{bgr_total}; "
                  f"rot={d['madctl']['rot']} bgr_bit={d['madctl']['bgr_bit']}")
    if not mad_ok and pid != "SH8601":
        for name, o, n in madctl_rows:
            if o != n:
                res.note(f"madctl {name}: old={hexs(bytes([o])) if o is not None else None} new={hexs(bytes([n]))}")

    # ── 5) COLMOD 565/888 ──
    col_rows = []
    col_ok = True
    for bpp, key in ((2, "RGB565"), (3, "RGB888")):
        old_ev_b = run_old(ns, pid, panel, bpp=bpp, base_reset=base_reset)
        old_tr_b = trace_old(old_ev_b, base_reset)
        old_c = last_reg(old_tr_b["cmds"], 0x3A)
        new_c = num(d["colmod"][key])
        col_rows.append((key, old_c, new_c))
        if old_c != new_c:
            col_ok = False
    res.tables["colmod_rows"] = col_rows
    res.check("colmod table", col_ok,
              "; ".join(f"{k}: old=0x{o:02X} new=0x{n:02X}" for k, o, n in col_rows)
              + (" (note: old code hardcodes same value for bpp=2/3)" if col_rows[0][1] == col_rows[1][1] else ""))

    # ── 6) transport（design table vs old evidence）──
    tr_ok, tr_detail, tr_known = check_transport(pid, d, old_configs)
    res.check("transport", tr_ok, tr_detail, known=tr_known)
    res.tables["transport"] = d["transport"]

    # ── 7) window／offset ──
    ow = old_tr["window"]
    exp_win = expected_window(d, rot)
    if ow is None or ow.get("eff") is None:
        res.check("window/offset", True,
                  f"old init has no set_window (new renderer sets full window after init: {exp_win}); "
                  f"descriptor offsets x={panel.get('x_offset', 0)} y={panel.get('y_offset', 0)}")
        res.note("old init has no set_window; new renderer sets window after init "
                 f"(expected {exp_win}); offset comes from panel.x_offset/y_offset")
    else:
        win_ok = ow["eff"] == exp_win
        res.check("window/offset", win_ok,
                  f"old effective window {ow['eff']} vs new expected {exp_win}; "
                  f"descriptor offset x={panel.get('x_offset', 0)} y={panel.get('y_offset', 0)}")
        if pid == "NV3030B":
            raw_y = ow["raw"]["y"] if ow.get("raw") else None
            res.note(f"NV3030B old custom set_window adds +20 to y (raw y {raw_y}); "
                     f"descriptor models it as panel.y_offset=20")
        if pid == "GC9D01":
            res.note("GC9D01 old custom set_window (rotation 180/270 coordinate reversal) is NOT "
                     "ported (old LVGL path bypassed it); rotation 0 window matches; "
                     "rotation 180/270 needs real-panel check")
    res.tables["old_window"] = ow["eff"] if ow else None
    res.tables["expected_window"] = exp_win

    # ── 8) panel 幾何 vs 舊 class 預設／舊 config ──
    od = old_signature_defaults(ns, pid)
    panel_notes = []
    w_ok = num(panel["width"]) == od.get("width")
    h_ok = num(panel["height"]) == od.get("height")
    if not (w_ok and h_ok):
        # ST7796 old signature default 480x320, but old N16R8 config is 320x480 (descriptor matches config).
        cfg_rel = next((rel for rel in OLD_CONFIGS.get(pid, ()) if rel in old_configs), None)
        cfg_tft = tft_config_summary(old_configs[cfg_rel]) if cfg_rel else {}
        if cfg_tft.get("width") == num(panel["width"]) and cfg_tft.get("height") == num(panel["height"]):
            res.note(f"old class signature default {od.get('width')}x{od.get('height')} is swapped/"
                     f"stale; old config {cfg_rel} uses {cfg_tft.get('width')}x{cfg_tft.get('height')} "
                     f"which matches descriptor")
            w_ok = h_ok = True
    rot_match = rot == od.get("rotation")
    co_match = co == od.get("color_order")
    inv_match = bool(inv) == bool(od.get("invert"))
    geom_ok = w_ok and h_ok and co_match and inv_match
    res.check("panel geometry", geom_ok,
              f"descriptor {num(panel['width'])}x{num(panel['height'])} rot={rot} {co} invert={bool(inv)}; "
              f"old class defaults {od.get('width')}x{od.get('height')} rot={od.get('rotation')} "
              f"{od.get('color_order')} invert={od.get('invert')}"
              + ("; old class signature has no offset (NV3030B offset is in set_window)" if pid == "NV3030B" else ""))
    if not rot_match:
        if pid == "ST7789":
            res.check("rotation vs old default", False,
                      f"descriptor rotation={rot} follows the current Control-Panel-F board; "
                      f"old class default={od.get('rotation')} and old Control_Panel_F config also "
                      f"says 0 (plan sec.1.4 keeps 90 in place)", known=True)
        else:
            res.check("rotation vs old default", False,
                      f"descriptor rotation={rot} vs old class default {od.get('rotation')}")
    if pid == "SH8601":
        res.note("SH8601 old class has no rotation/color_order update hooks (MADCTL literal 0xF0); "
                 "descriptor follows old defaults rotation=0/RGB/invert=false")
    if pid == "NV3030B":
        res.note("NV3030B defaults come from old class signature: color_order='BGR', invert=True")

    # 舊 config 面板值旁證
    for rel in OLD_CONFIGS.get(pid, ()):
        if rel not in old_configs:
            continue
        s = tft_config_summary(old_configs[rel])
        if s["driver"] != pid:
            panel_notes.append(f"{rel}: driver={s['driver']} (not {pid})")
            continue
        mism = []
        for k, field in (("width", "width"), ("height", "height"),
                         ("rotation", "rotation"), ("color_order", "color_order"),
                         ("invert", "invert")):
            if s.get(field) is not None and s[field] != panel.get(k):
                mism.append(f"{k} cfg={s[field]} desc={panel.get(k)}")
        panel_notes.append(
            f"{rel}: enable={s['enable']} {s['width']}x{s['height']} rot={s['rotation']} "
            f"{s['color_order']} invert={s['invert']} variant={s['variant']}"
            + (f"; diff: {', '.join(mism)}" if mism else "")
            + f"; pins={s['pins']}"
        )
    if panel_notes:
        res.tables["config_notes"] = panel_notes
        for line in panel_notes:
            res.note("old config " + line)

    # ── 9) ST7789 variants：v1=9／v2=5／v3=2 逐層疊加 vs 舊 v>=1/v>=2/v>=3 ──
    variants_info = None
    if pid == "ST7789":
        variants_info = compare_st7789_variants(res, d, ns, panel, base_reset)
        res.tables["variants"] = variants_info
    else:
        res.check("variants", not d.get("variants"),
                  f"descriptor has no variants (panel.init_variant={iv})")

    return res


def last_reg(cmds: list[dict], reg: int):
    val = None
    for c in cmds:
        if c["cmd"] == reg and c["data"]:
            val = c["data"][0]
    return val


def fmt_pair(pair) -> str:
    if pair is None:
        return "None"
    cmd, data = pair
    return f"{cmd:02X} [{hexs(data)}]"


def effective_map(cmds: list[dict]) -> dict[int, bytes]:
    out: dict[int, bytes] = {}
    for c in cmds:
        out[c["cmd"]] = c["data"]
    return out


def compare_st7789_variants(res: Result, d: dict, ns, panel: dict,
                            base_reset) -> dict:
    """ST7789：舊 class 逐 variant 跑，對 descriptor 逐層 cumulative。"""
    desc_layers = d.get("variants", {})
    old_cmds_by_v = {}
    for v in (0, 1, 2, 3):
        ev = run_old(ns, "ST7789", panel, variant=v, base_reset=base_reset)
        tr = trace_old(ev, base_reset)
        old_cmds_by_v[v] = tr["cmds"]
    counts = {f"v{v}": {"old": len(old_cmds_by_v[v]), "new": len(simulate(d, init_variant=v)["cmds"])}
              for v in (0, 1, 2, 3)}

    # 層 1 = old v0 → old v1 新增嘅命令（舊 v0 5 條 base 命令唔算 layer）
    old_v0_sig = cmds_sig(old_cmds_by_v[0])
    old_v1_sig = cmds_sig(old_cmds_by_v[1])
    l1_expected = override_layer(old_v0_sig, old_v1_sig)
    layer1 = desc_layers.get("1", [])
    layer1_sig = [(resolve_cmd(c, {k: num(v) for k, v in d["regs"].items()}),
                   bytes(num(b) for b in c.get("data", []))) for c in layer1]
    res.check("ST7789 variants layer1", l1_expected == layer1_sig,
              f"old v>=1 block {len(l1_expected)} cmds vs descriptor layer1 {len(layer1_sig)} cmds")

    # 層 2 = 由舊 v2 相對舊 v1 抽出（被覆寫或新增嘅命令）；層 3 同理
    l2_expected = override_layer(old_v1_sig, cmds_sig(old_cmds_by_v[2]))
    l3_expected = override_layer(cmds_sig(old_cmds_by_v[2]), cmds_sig(old_cmds_by_v[3]))
    layer2_sig = [(resolve_cmd(c, {k: num(v) for k, v in d["regs"].items()}),
                   bytes(num(b) for b in c.get("data", []))) for c in desc_layers.get("2", [])]
    layer3_sig = [(resolve_cmd(c, {k: num(v) for k, v in d["regs"].items()}),
                   bytes(num(b) for b in c.get("data", []))) for c in desc_layers.get("3", [])]
    res.check("ST7789 variants layer2", l2_expected == layer2_sig,
              f"old v>=2 overrides+new {len(l2_expected)} cmds vs descriptor layer2 {len(layer2_sig)} cmds")
    res.check("ST7789 variants layer3", l3_expected == layer3_sig,
              f"old v>=3 {len(l3_expected)} cmds vs descriptor layer3 {len(layer3_sig)} cmds")

    # 有效最終值：舊 vN vs 新 cumulative vN
    eff_ok = True
    for v in (1, 2, 3):
        old_map = effective_map(old_cmds_by_v[v])
        new_map = effective_map(simulate(d, init_variant=v)["cmds"])
        if old_map != new_map:
            eff_ok = False
            diff = sorted(set(old_map) ^ set(new_map)) + [
                k for k in set(old_map) & set(new_map) if old_map[k] != new_map[k]]
            res.note(f"ST7789 variant {v} effective map mismatch regs: "
                     + ", ".join(f"0x{k:02X}" for k in diff))
        # 非零 delay 位置：舊／新都應該只有第一條 slpout(120) 同最後 dispon(50)
        old_nz = [(i, dl) for i, dl in enumerate(delays_of(old_cmds_by_v[v])) if dl]
        new_nz = [(i, dl) for i, dl in enumerate(delays_of(simulate(d, init_variant=v)["cmds"])) if dl]
        if [dl for _, dl in old_nz] != [dl for _, dl in new_nz] or old_nz[0][1] != 120 or old_nz[-1][1] != 50:
            eff_ok = False
            res.note(f"ST7789 variant {v} non-zero delays differ: old={old_nz} new={new_nz}")
    res.check("ST7789 variants effective", eff_ok,
              "old vN final register values == new cumulative vN (layer1..N); "
              "non-zero delays 120 (slpout) / 50 (dispon) same")

    # 新 cumulative 會多送被覆寫嘅中間值（B7/C0/C2/C3）：記錄命令數
    for v in (1, 2, 3):
        o = counts[f"v{v}"]["old"]
        n = counts[f"v{v}"]["new"]
        if o != n:
            res.note(f"ST7789 v{v}: old {o} cmds -> new cumulative {n} cmds "
                     f"(+{n - o} overwritten writes; final values identical)")
    # v0 direct compare 已喺主路徑做；呢度再核對 v0 命令一致
    res.check("ST7789 v0 base", cmds_sig(old_cmds_by_v[0]) == cmds_sig(simulate(d, init_variant=0)["cmds"]),
              f"old v0 {len(old_cmds_by_v[0])} cmds vs new v0 "
              f"{len(simulate(d, init_variant=0)['cmds'])} cmds")
    return {"counts": counts,
            "layer_sizes": {"1": len(layer1_sig), "2": len(layer2_sig), "3": len(layer3_sig)},
            "old_v1": old_cmds_by_v[1], "old_v2": old_cmds_by_v[2], "old_v3": old_cmds_by_v[3]}


def override_layer(prev_sig, next_sig):
    """old v(N-1) → old v(N)：抽出被覆寫（同 cmd、唔同 data）或新增嘅命令，保持 v(N) 次序。"""
    prev_map: dict[int, bytes] = {}
    for cmd, data in prev_sig:
        prev_map[cmd] = data
    out = []
    for cmd, data in next_sig:
        if cmd in prev_map and prev_map[cmd] == data:
            continue
        out.append((cmd, data))
    return out


def check_transport(pid: str, d: dict, old_configs: dict) -> tuple[bool, str, bool]:
    """descriptor transport vs plan 表＋舊 config／tft_drv 旁證。"""
    tr = d["transport"]
    actual = {"kind": tr["kind"], "lanes": tr["lanes"],
              "dc": bool(tr.get("dc", True))}
    exp = EXPECT_TRANSPORT[pid]
    ok = actual == exp
    known = False
    bits = [f"descriptor {actual['kind']} lanes={actual['lanes']} dc={actual['dc']}"]
    qspi = tr.get("qspi")
    if exp["lanes"] > 1 and not exp["dc"]:
        q_ok = isinstance(qspi, dict) and num(qspi.get("cmd_opcode", -1)) == 0x02 and \
            num(qspi.get("write_opcode", -1)) == 0x32
        bits.append("qspi " + ("0x02/0x32 OK" if q_ok else f"bad {qspi!r}"))
        ok = ok and q_ok
    # 舊 config 旁證
    for rel in OLD_CONFIGS.get(pid, ()):
        if rel not in old_configs:
            continue
        s = tft_config_summary(old_configs[rel])
        if s["driver"] != pid:
            continue
        pins = s["pins"]
        if pid == "ST7796":
            if s["i80_data_count"]:
                bits.append(f"old cfg I80.data={s['i80_data_count']} pins (16-bit if 16); "
                            f"descriptor lanes={actual['lanes']} (in-place R2 choice; not on board)")
                if s["i80_data_count"] != actual["lanes"]:
                    known = True
                    ok = False
        else:
            dc_pin = pins.get("dc")
            bits.append(f"old cfg {rel}: pins.dc={dc_pin!r}, SPI data_pins={s['spi_data_pins']}")
            if exp["lanes"] == 1:
                if not dc_pin:
                    ok = False
            else:
                if dc_pin:
                    ok = False
                if len(s["spi_data_pins"]) != 4:
                    ok = False
    if pid in ("ST7735", "GC9D01", "ILI9341", "NV3030B"):
        bits.append("no old port config; old tft_drv uses SpiBusAdapter with DC -> 1-line+DC")
    if pid == "RM67162":
        bits.append("no old port config; old class comment/Waveshare ref = QSPI 4-line; "
                    "old SpiBusAdapter QSPI path is lane_count>1 + dc=None")
    if pid == "SH8601":
        bits.append("old AMOLED config: pins.dc='' + SPI data_pins=[18,7,48,5] -> QSPI 4-line no DC")
    if pid == "ST7796":
        bits.append("old init_tft_i80 has no caller (old config_audit sec.4.1); host path only here")
    return ok, "; ".join(bits), known


# ─────────────────────── 輸出 ───────────────────────

def print_human(results: list[Result], old_repo: Path, base_reset, base_src: str):
    print(f"old repo : {old_repo}")
    print(f"new repo : {REPO_ROOT}")
    print(f"base reset: low={base_reset[0]}ms high={base_reset[1]}ms (+ TFT.__init__ sleep 100ms) "
          f"[{base_src}]")
    print("")
    for r in results:
        board = "ON-BOARD" if r.on_board[0] else "NOT ON BOARD"
        print(f"== {r.pid}  [{r.verdict}]  ({r.source} | legacy class {r.pid})  {board}")
        print(f"   on-board: {r.on_board[1]}")
        for c in r.checks:
            flag = "OK  " if c["ok"] else ("DIFF" if c["known"] else "FAIL")
            print(f"   [{flag}] {c['name']}: {c['detail']}")
        t = r.tables
        print(f"   init   : old {len(t['old_cmds'])} cmds / {t['old_bytes']} B data / "
              f"{t['old_init_ms']} ms  ->  new {len(t['new_cmds'])} cmds / {t['new_bytes']} B / "
              f"{t['new_init_ms']} ms")
        print(f"   reset  : old {t['old_reset_total']} ms -> new {t['new_reset_total']} ms")
        dm = t["delay_model"]
        item_txt = ", ".join(f"init[{x['index']}] {x['cmd']}:{x['delay_ms']}ms"
                             for x in dm["item_delays"]) or "-"
        op_txt = ", ".join(f"{x}ms" for x in dm["delay_ops"]) or "-"
        var_txt = ", ".join(f"v{x['layer']}[{x['index']}] {x['cmd']}:{x['delay_ms']}ms"
                            for x in dm["variant_delays"]) or "-"
        print(f"   delay  : init_delay_ms={dm['init_delay_ms']}; item delays={item_txt}; "
              f"delay ops={op_txt}; variant delays={var_txt}; repeat={dm['init_repeat']}")
        if "variants" in t:
            vi = t["variants"]
            print(f"   variants: layers {vi['layer_sizes']}; counts "
                  + ", ".join(f"{k} old {v['old']}->new {v['new']}" for k, v in vi["counts"].items()))
        if "old_window" in t:
            print(f"   window : old {t['old_window']} -> new expected {t['expected_window']}")
        for n in r.notes:
            print(f"   note   : {n}")
        print("")
    n_fail = sum(1 for r in results if r.verdict == "FAIL")
    n_star = sum(1 for r in results if r.verdict == "PASS*")
    n_pass = sum(1 for r in results if r.verdict == "PASS")
    print(f"SUMMARY: {len(results)} controller(s): {n_pass} PASS, {n_star} PASS*, {n_fail} FAIL")


def print_markdown(results: list[Result], old_repo: Path):
    print("| ID | 位置 | init 命令（舊→新） | data bytes（舊／新） | reset 新（high/low/post/wait＝ms） | repeat（舊→新） | reset+init 總 ms（舊→新） | MADCTL 4×rot／COLMOD 565/888 | transport | 對照 | 上板 |")
    print("|---|---|---|---:|---|---:|---|---|---|---|---|")
    for r in results:
        t = r.tables
        reset = t["new_reset"]
        reset_s = (f"{reset['high_ms']}/{reset['low_ms']}/{reset['post_ms']}/"
                   f"{reset['wait_ms']}＝{t['new_reset_total']}")
        old_n, new_n = len(t["old_cmds"]), len(t["new_cmds"])
        if r.pid == "ST7789":
            ini_txt = ("5→5（v0）<br>v1 14→14、v2 15→19、v3 17→21<br>"
                       "層 9/5/2（cumulative）")
        elif r.pid == "ST7796":
            ini_txt = "18→19（+INVOFF）"
        else:
            ini_txt = f"{old_n}→{new_n}"
        data_txt = f"{t['old_bytes']} / {t['new_bytes']}"
        old_rep = detect_repeat(t["old_cmds"])
        new_rep = num(r.desc.get("init_repeat", 1))
        rep_txt = f"{old_rep}→{new_rep}"
        old_tot = t["old_reset_total"] + t["old_init_ms"]
        new_tot = t["new_reset_total"] + t["new_init_ms"]
        tot = f"{old_tot}→{new_tot}"
        if r.pid in ("ST7735", "GC9A01", "GC9D01"):
            tot += "（+10）"
        mad = "/".join(f"{num(x):02X}" for x in r.desc["madctl"]["rot"])
        col = "/".join(f"{num(r.desc['colmod'][k]):02X}" for k in ("RGB565", "RGB888"))
        tr = r.desc["transport"]
        tr_txt = f"{tr['kind']} {tr['lanes']}L" + ("+DC" if tr.get("dc") else " no-DC")
        if r.pid in ("RM67162", "SH8601"):
            tr_txt += "（QSPI 0x02/0x32）"
        if r.on_board[0]:
            board = "**已上板**（CP-F）"
        elif r.pid == "ST7796":
            board = "未上板（I80 冇面板）"
        else:
            board = "未上板"
        print(f"| {r.pid} | `{r.source}` | {ini_txt} | {data_txt} | {reset_s} | {rep_txt} | {tot} | "
              f"{mad}；bgr {num(r.desc['madctl']['bgr_bit']):02X}／{col} | {tr_txt} | "
              f"{r.verdict} | {board} |")
    n_fail = sum(1 for r in results if r.verdict == "FAIL")
    n_star = sum(1 for r in results if r.verdict == "PASS*")
    n_pass = sum(1 for r in results if r.verdict == "PASS")
    print("")
    print(f"**{len(results)} controllers: {n_pass} PASS、{n_star} PASS*、{n_fail} FAIL**")


def print_show_old(pid: str, result: Result, base_reset):
    t = result.tables
    print(f"== old sequence: {pid} (legacy TFT.py)")
    orst = t["old_reset"]
    print(f"reset: base low={orst['base_low']} high={orst['base_high']} wait={orst['base_wait']} "
          f"total={orst['base_total']} ms; explicit={orst['explicit']}; "
          f"leading={orst['leading']} ms; pre-cmd total={orst['pre_cmd_total']} ms")
    for i, c in enumerate(t["old_cmds"]):
        print(f"  {i:2d}: cmd 0x{c['cmd']:02X} data [{hexs(c['data'])}] delay_after={c['delay']} ms")
    print(f"  total: {len(t['old_cmds'])} cmds, {t['old_bytes']} data bytes, "
          f"{t['old_init_ms']} ms init delay")
    print(f"window: old={t.get('old_window')} expected_new={t.get('expected_window')}")
    print("")


def print_show_new(pid: str, result: Result):
    t = result.tables
    print(f"== new simulated sequence: {pid} ({result.source})")
    print(f"reset: {t['new_reset']} total={t['new_reset_total']} ms")
    for i, c in enumerate(t["new_cmds"]):
        print(f"  {i:2d}: cmd 0x{c['cmd']:02X} data [{hexs(c['data'])}] delay_after={c['delay']} ms")
    print(f"  total: {len(t['new_cmds'])} cmds, {t['new_bytes']} data bytes, "
          f"{t['new_init_ms']} ms init delay")
    print("")


def result_to_json(results: list[Result], old_repo: Path, base_reset, base_src: str) -> dict:
    out = {
        "old_repo": str(old_repo),
        "repo": str(REPO_ROOT),
        "base_reset": {"low_ms": base_reset[0], "high_ms": base_reset[1],
                       "source": base_src, "tft_init_sleep_ms": 100},
        "controllers": [],
    }
    for r in results:
        t = r.tables
        item = {
            "id": r.pid,
            "source": r.source,
            "verdict": r.verdict,
            "on_board": r.on_board[0],
            "on_board_note": r.on_board[1],
            "init": {
                "old_cmds": [{"cmd": f"0x{c['cmd']:02X}", "data": hexs(c["data"]),
                              "delay_ms": c["delay"]} for c in t["old_cmds"]],
                "new_cmds": [{"cmd": f"0x{c['cmd']:02X}", "data": hexs(c["data"]),
                              "delay_ms": c["delay"]} for c in t["new_cmds"]],
                "old_count": len(t["old_cmds"]), "new_count": len(t["new_cmds"]),
                "old_bytes": t["old_bytes"], "new_bytes": t["new_bytes"],
                "max_data_bytes": t["max_data"],
                "old_init_ms": t["old_init_ms"], "new_init_ms": t["new_init_ms"],
                "repeat": {"old": detect_repeat(t["old_cmds"]),
                           "new": num(r.desc.get("init_repeat", 1))},
            },
            "reset": {
                "old_base": {"low_ms": t["old_reset"]["base_low"],
                             "high_ms": t["old_reset"]["base_high"],
                             "wait_ms": t["old_reset"]["base_wait"]},
                "old_explicit": t["old_reset"]["explicit"],
                "old_leading_ms": t["old_reset"]["leading"],
                "old_total_ms": t["old_reset_total"],
                "new": t["new_reset"],
                "new_total_ms": t["new_reset_total"],
            },
            "delay_model": t.get("delay_model"),
            "madctl": {
                "rot": r.desc["madctl"]["rot"],
                "bgr_bit": r.desc["madctl"]["bgr_bit"],
                "pairs": [{"case": n, "old": f"0x{o:02X}" if o is not None else None,
                           "new": f"0x{nw:02X}"} for n, o, nw in t["madctl_rows"]],
            },
            "colmod": {
                "descriptor": r.desc["colmod"],
                "pairs": [{"format": k, "old": f"0x{o:02X}", "new": f"0x{nw:02X}"}
                          for k, o, nw in t["colmod_rows"]],
            },
            "transport": r.desc["transport"],
            "window": {"old": t.get("old_window"), "new_expected": t.get("expected_window")},
            "checks": r.checks,
            "notes": r.notes,
        }
        if "variants" in t:
            item["variants"] = t["variants"]["counts"]
        out["controllers"].append(item)
    return out


# ─────────────────────── main ───────────────────────

def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--old-repo", required=True,
                    help="mp_Net-Core checkout path（要有 slave/lib/hw/TFT.py）；唔會寫死")
    ap.add_argument("--id", action="append", default=None,
                    help="只驗指定 controller（可重複，例 --id ST7735 --id GC9D01）")
    ap.add_argument("--show-old", action="append", default=None,
                    help="印舊 TFT.py 抽出嘅 init 序列／bytes（可重複）")
    ap.add_argument("--show-new", action="append", default=None,
                    help="印 descriptor 模擬出嘅 init 序列（可重複）")
    ap.add_argument("--markdown", action="store_true", help="印 README 用 markdown 結果表")
    ap.add_argument("--json", action="store_true", help="機器可讀 JSON")
    ap.add_argument("--out", default=None,
                    help="寫輸出（UTF-8）去指定檔案（唔印 stdout）；Windows 擷取中文時用")
    args = ap.parse_args(argv)

    old_repo = Path(args.old_repo).expanduser().resolve()
    if not old_repo.is_dir():
        print(f"ERROR --old-repo 目錄不存在：{old_repo}", file=sys.stderr)
        return 2
    try:
        ns = load_legacy(old_repo)
    except (FileNotFoundError, RuntimeError) as e:
        print(f"ERROR {e}", file=sys.stderr)
        return 2
    base_reset, base_src = parse_base_reset(old_repo)
    old_configs = load_old_configs(old_repo)

    ids = list(CONTROLLERS)
    if args.id:
        wanted = [x.upper() for x in args.id]
        bad = [x for x in wanted if x not in CONTROLLERS]
        if bad:
            print(f"ERROR 未知 controller：{bad}；可用：{list(CONTROLLERS)}", file=sys.stderr)
            return 2
        ids = [x for x in CONTROLLERS if x in wanted]

    results: list[Result] = []
    for pid in ids:
        desc_path, d = find_descriptor(pid)
        if desc_path is None:
            print(f"ERROR 找唔到 descriptor：{pid}.json（ports/_panels 或 ports/_panel_lib）",
                  file=sys.stderr)
            return 2
        results.append(compare_one(pid, desc_path, d, ns, base_reset, old_configs))

    def run_output() -> int:
        if args.show_old or args.show_new:
            by_id = {r.pid: r for r in results}
            for pid in args.show_old or []:
                key = pid.upper()
                if key not in by_id:
                    print(f"ERROR --show-old {pid} 唔喺今次對照範圍", file=sys.stderr)
                    return 2
                print_show_old(key, by_id[key], base_reset)
            for pid in args.show_new or []:
                key = pid.upper()
                if key not in by_id:
                    print(f"ERROR --show-new {pid} 唔喺今次對照範圍", file=sys.stderr)
                    return 2
                print_show_new(key, by_id[key])
            return 0
        if args.json:
            print(json.dumps(result_to_json(results, old_repo, base_reset, base_src),
                             ensure_ascii=False, indent=2))
        elif args.markdown:
            print_markdown(results, old_repo)
        else:
            print_human(results, old_repo, base_reset, base_src)
        return 0

    if args.out:
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            rc = run_output()
        Path(args.out).write_text(buf.getvalue(), encoding="utf-8")
        if rc != 0:
            return rc
    else:
        rc = run_output()
        if rc != 0:
            return rc
    return 1 if any(r.verdict == "FAIL" for r in results) else 0


if __name__ == "__main__":
    raise SystemExit(main())
