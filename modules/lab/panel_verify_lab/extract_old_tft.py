#!/usr/bin/env python3
"""由舊專案 mp_Net-Core 原始碼獨立抽取 9 個 TFT controller 的期望表。

用途：T5／T6 的獨立對照基準。**唔可以照抄 docs/00_pm/tft-driver-unification.md 的數字**；
所有 init 命令、delay、reset、MADCTL、COLMOD、transport、offset、預設值都係由
`--old-repo` 指住的舊專案原始碼（AST 解讀）重新抽出來。

設計：
* `slave/lib/hw/TFT.py`：用一個細小的 AST interpreter 執行每個 class 的 `init()`：
  - 支援 list `init_cmds` 迴圈、`if v >= N`（ST7789 variants）、`for _ in range(3)`（RM67162）、
    reset pin 切換、`_sleep_ms`、`_get_madctl_cmd()`／`_get_colmod_cmd()`／
    `_get_inversion_cmd()`／`_get_vcom_cmd()`。
  - 輸出「命令序列 + 每條命令後實際 sleep 總數」＝與 descriptor 編碼方式無關的時序契約
    （`delay` op 定 item `delay_ms` 都只影響同一段總時間）。
  - 另外由 `_get_madctl_cmd` 的 dict／BGR bit、`_colmod_value_for_bpp`、
    `_get_inversion_cmd` 抽出靜態表；並用 bpp=2/3、invert=False/True 重跑 init，
    觀察實際送出的 COLMOD／INV。
* `slave/driver/tft_drv.py`、`slave/lib/sys/bus_adapter.py`、`slave/lib/sys/sys_bus.py`：
  抽 base reset（SpiBusAdapter 50/50 + TFT.__init__ 100ms；I80 舊路徑 XL9555 10/10 + 100ms）。
* 舊 `ports/**/config.json`：抽實際用過的 width/height/rotation/color_order/invert、
  variant、transport 證據（I80／QSPI／SPI）與 I80 data pin 數。
* 舊 `TFT.py` 的 class docstring／`set_window` override：offset 同 GC9D01 自訂視窗行為。

用法（舊 repo 路徑一律由 CLI 傳入，唔會寫死本機路徑）：
    python3 modules/lab/panel_verify_lab/extract_old_tft.py \
        --old-repo <mp_Net-Core 路徑> --out modules/lab/panel_verify_lab/expected.json
    python3 modules/lab/panel_verify_lab/extract_old_tft.py --old-repo <...> --summary

輸出 JSON 只會記錄相對路徑（`slave/lib/hw/TFT.py:518-552` 之類），唔會寫入本機絕對路徑。
"""
from __future__ import annotations

import argparse
import ast
import hashlib
import json
import re
import sys
from pathlib import Path
from typing import Any

# Windows console 預設 cp950；輸出中文／符號時唔好因編碼 crash（同 make.py 做法）。
for _stream in (sys.stdout, sys.stderr):
    if hasattr(_stream, "reconfigure"):
        _stream.reconfigure(errors="replace")

CONTROLLERS = [
    "ST7789", "ST7796", "ST7735", "GC9A01", "GC9D01",
    "ILI9341", "NV3030B", "RM67162", "SH8601",
]

# TFT base class 的預設值（由 TFT.__init__ signature 抽；呢幾個係 fallback）。
BASE_FALLBACK = {
    "width": 240,
    "height": 320,
    "rotation": 0,
    "color_order": "RGB",
    "invert": False,
    "pixel_format": "RGB565_BE",
    "bytes_per_pixel": 2,
    "variant": 0,
    "vcom": 0x1A,
}

# 舊 TFT.py 內，init 本身冇 reset toggle、但舊 LVGL UI 路徑用嘅 __init__ base reset 之後，
# 新 descriptor 的 reset 欄位要對應嘅目標值。呢度只係「解讀規則」，唔係命令數字。
RESET_MAPPING_NOTES = (
    "descriptor reset＝{high_ms, low_ms, post_ms, wait_ms}（high→low→high→等）。"
    "用**總時間**對：舊 base reset（SPI/QSPI）＝low 50＋high 50＋TFT.__init__ wait 100＝200ms；"
    "舊 I80 路徑＝XL9555 low 10＋high 10＋TFT.__init__ wait 100＝120ms。"
    "有自己 init reset 的面板（ILI9341／NV3030B／RM67162／SH8601）舊總時間＝base 200＋"
    "class reset（high/low/post）；T6 最終 descriptor 用 wait_ms=200 令總時間一致："
    "ILI9341 {5,20,150,200}=375、NV3030B {10,10,50,200}=270、RM67162 {10,300,200,200}=710、"
    "SH8601 {10,150,200,200}=560。冇 class reset 的面板用預設 {10,50,50,100}=210，"
    "比舊 200 多 initial high 10ms（T6 列 PASS*）；ST7796 舊 I80 120ms vs 預設 210ms"
    "（舊 I80 路徑未上板；T6 列 PASS*）。"
)

# 只記錄「舊碼有、但 descriptor 唔一定表達」的人手備註；命令本身全部由 AST 解讀。
CLASS_NOTES: dict[str, list[str]] = {
    "ST7789": [
        "init 開頭有 _sleep_ms(10)（第一個命令 SLPOUT 之前）；descriptor 未必有 pre-delay 欄位，對照時要留意。",
        "variants 係 if v >= 1/2/3 條件：v=2 時舊碼只送一次 B7=0x75／C0=0x80／C2=01FF／C3=0x13；"
        "descriptor 採逐層疊加（v1 9 條 + v2 5 條），會多送 4 條被覆寫的舊值（最終 register 狀態相同）。"
        "舊有效命令數：v0=5、v1=14、v2=15、v3=17；逐層疊加後：v0=5、v1=14、v2=19、v3=21。",
        "vcom 預設 0x1A，由 0xBB 送出；屬 v1+ 電源參數（v0 唔送）。",
        "init 結尾 sleep 50 後 set_window(0, 0)；descriptor 唔會 encode set_window（runtime 行為）。",
    ],
    "ST7796": [
        "舊 init **冇送 0x20/0x21 inversion 命令**（_get_inversion_cmd 只定義、init 冇呼叫）；"
        "descriptor 若加 inv op 會多一條命令。",
        "init 開頭有 _sleep_ms(10)（SWRESET 之前）；SWRESET 後 120ms、SLPOUT 後 120ms；"
        "C5 後 120、E1 後 120、F0(0x69) 後 120、DISPON 後 120。",
        "class 預設 width=480, height=320；舊 port config（N16R8-V1.0）用 width=320, height=480。",
        "舊 port config 的 I80.data 有 16 個 pin（16-bit 並口）；舊 init_tft_i80 冇呼叫端（config_audit）。"
        "新 descriptor 用 I80 8-bit，需確認係刻意 normalize 定新 backend 限制。",
    ],
    "ST7735": [
        "override _colmod_value_for_bpp：RGB565=0x05、RGB888=0x06（其餘 controller 多數係 0x55/0x66）。",
        "init_cmds 每條之後 sleep 10（包括最後 0x29），跟住 set_window(0,0)。",
    ],
    "GC9A01": [
        "MADCTL base 表已經有 0x08（rot0=0x08/0x68/0xC8/0xA8）；RGB 預設下 BGR bit 0x08 已經置位，"
        "所以 color_order RGB/BGR 喺 MADCTL 上冇分別（舊碼 RGB 都係 0x08）。",
        "init 命令順序尾段：0x35 (TEON) → INV (0x20/0x21) → 0x29 (DISPON) → 0x11 (SLPOUT) 最後；"
        "註解話 SLPOUT 必須在最後。",
        "init_cmds 每條之後 sleep 10（包括最後 0x11）；跟住 set_window(0,0)。",
    ],
    "GC9D01": [
        "override _colmod_value_for_bpp：RGB565=0x05、RGB888=0x06；0x6E 參數 32 bytes。",
        "init 迴圈每條 sleep 5；迴圈完 tail sleep 200；之後 write_cmd(0x29)（冇立即 sleep）；再 sleep 50；"
        "set_window(0,0)。即最後一條 list 命令（0x11）之後總共等 5+200=205ms，才送 0x29；"
        "0x29 之後等 50ms。",
        "init **冇送 inversion**（_get_inversion_cmd 只定義、冇呼叫）。",
        "有自訂 set_window override（clamp＋rotation 180/270 反轉座標）；新 renderer 唔搬，"
        "原因見 README「GC9D01 自訂 set_window」段：舊 LVGL UI 路徑用 bus_adapter.set_window 繞過佢，"
        "只有舊 TFT.show()/fill()/begin_write() 會行到，從未喺 UI 路徑生效。",
    ],
    "ILI9341": [
        "init 內另有 reset toggle（若 rst 存在）：value(1) 等 5 → value(0) 等 20 → value(1) 等 150；"
        "即 descriptor reset={high_ms:5, low_ms:20, post_ms:150, wait_ms:100}。",
        "init_cmds 21 條，每條 sleep 10（包括最後 0x29）；tail sleep 120；跟住 set_window(0,0,width-1,height-1)。"
        "即 0x29 後總共等 10+120=130ms。",
        "MADCTL rot 表：0x48/0x28/0x88/0xE8（base 0x48 已含 0x08；BGR bit 0x08）。",
    ],
    "NV3030B": [
        "class 預設 color_order=BGR、invert=True；即 rot0 MADCTL=0x08（表 base 0x00 | 0x08）、INV=0x21。",
        "init 先寫死一次 0x36 0x08，之後再送 0x36 MADCTL（預設同樣 0x08）；COLMOD 寫死 0x05（唔理 bpp）；"
        "0x35 寫死 data 0x00（TEON 帶參數）。",
        "init 內另有 reset toggle（若 rst 存在）：value(1) 等 10 → value(0) 等 10 → value(1) 等 50；"
        "descriptor reset 應為 {high_ms:10, low_ms:10, post_ms:50, wait_ms:100}（T2 有冇填要核對）。",
        "init 唔係每條 sleep：只喺 0x11 後等 200ms、0x29 後等 10ms；之後 set_window(0,0)。",
        "自訂 set_window：y0/y1 加 20（y_offset=20）；rotation 90/270 時先 swap x/y 再加 offset；"
        "舊 config 全部 rotation 0，90/270 offset 方向未經真機驗證。",
    ],
    "RM67162": [
        "init 內另有 reset toggle（若 rst 存在）：value(1) 等 10 → value(0) 等 300 → value(1) 等 200；"
        "descriptor reset 應為 {high_ms:10, low_ms:300, post_ms:200, wait_ms:100}。",
        "for _ in range(3) 包住整個 6 條 init；即 init_repeat=3。每輪：0x11 後 120ms；"
        "0x29 後 20ms；其他 0；最後 0x51 0xD0 之後冇 sleep（直接落下一輪或結束）。",
        "QSPI 4-line（無 DC）：class 註解『RM67162 QSPI init — 參照 Waveshare C rm67162_qspi_init[]』；"
        "舊 SpiBusAdapter 在 lane_count()>1 時用 opcode 0x02／0x32。",
        "init 冇 set_window、冇 inversion、冇 SWRESET；亮度：0x51 0x00 → 0x29 → 0x51 0xD0。",
    ],
    "SH8601": [
        "init 內另有 reset toggle（若 rst 存在）：value(1) 等 10 → value(0) 等 150 → value(1) 等 200；"
        "descriptor reset 應為 {high_ms:10, low_ms:150, post_ms:200, wait_ms:100}。",
        "MADCTL 寫死 0xF0（唔跟 rotation／color_order）；_update_rotation 都係送 0x36 0xF0。",
        "init 內有 CASET 0x2A（00 00 02 17 = 0..535）、RASET 0x2B（00 00 00 EF = 0..239）、0x51 0xFF、0x29；"
        "0x11 後等 120ms；冇 set_window、冇 inversion。",
        "舊 config（ESP32-S3-Touch-AMOLED-1.91）pins.dc=\"\"、pins.cs/rst 有 label → QSPI 4-line（無 DC），"
        "width=536、height=240、rotation 0。",
    ],
    "ST7789": [
        "舊 port config 全部 rotation=0、color_order=RGB、invert=0；class 預設 width=240/height=320。",
        "本 repo 現有 ST7789.json 用 rotation=90（跟現有 Control-Panel-F 板）；屬刻意偏離舊 config，"
        "T6 對照時列為已知差異。",
    ],
}


# ───────────────────────── 小工具 ─────────────────────────

def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def hx(value: int) -> str:
    return f"0x{value:02X}"


def data_hex(data: bytes | None) -> str:
    if not data:
        return ""
    return " ".join(f"{b:02X}" for b in data)


def literal(node: ast.AST) -> Any:
    return ast.literal_eval(node)


def get_class(tree: ast.Module, name: str) -> ast.ClassDef | None:
    for node in tree.body:
        if isinstance(node, ast.ClassDef) and node.name == name:
            return node
    return None


def get_method(cls: ast.ClassDef, name: str) -> ast.FunctionDef | None:
    for node in cls.body:
        if isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef)) and node.name == name:
            return node  # type: ignore[return-value]
    return None


def func_defaults(fn: ast.FunctionDef | None) -> dict[str, Any]:
    if fn is None:
        return {}
    args = fn.args.args
    defaults = fn.args.defaults
    out: dict[str, Any] = {}
    for a, d in zip(args[-len(defaults):], defaults) if defaults else []:
        try:
            out[a.arg] = literal(d)
        except Exception:
            pass
    return out


def find_nodes(node: ast.AST, typ: type) -> list[Any]:
    return [n for n in ast.walk(node) if isinstance(n, typ)]


def attr_chain(node: ast.AST) -> list[str]:
    """回傳 attribute 鏈（e.g. self._bus.reset → ['self','_bus','reset']）；唔係 attribute 回 []。"""
    parts: list[str] = []
    cur = node
    while isinstance(cur, ast.Attribute):
        parts.append(cur.attr)
        cur = cur.value
    if isinstance(cur, ast.Name):
        parts.append(cur.id)
        return list(reversed(parts))
    return []


# ───────────────────────── AST interpreter（init） ─────────────────────────

class _Pin:
    """代表 self.rst；只支援 .value(level)。"""

    def __init__(self, events: list[dict[str, Any]]):
        self._events = events

    def value(self, level: int) -> None:
        self._events.append({"kind": "reset", "level": int(level)})


class _NoRst:
    pass


class InitSim:
    """執行舊 TFT.py 某個 controller 的 init()，記錄事件時序。"""

    def __init__(self, tree: ast.Module, cls: ast.ClassDef, base_cls: ast.ClassDef | None):
        self.tree = tree
        self.cls = cls
        self.base_cls = base_cls
        self.init_fn = get_method(cls, "init")
        if self.init_fn is None:
            raise RuntimeError(f"{cls.name}: 冇 init()")
        self.events: list[dict[str, Any]] = []
        self.state: dict[str, Any] = {}
        self.defaults = func_defaults(get_method(cls, "__init__"))
        self.base_defaults = func_defaults(get_method(base_cls, "__init__") if base_cls else None)
        self.madctl = self._extract_madctl()
        self.colmod_map = self._extract_colmod_map()
        self.inv_cmd = self._extract_inversion()
        self.vcom = self.defaults.get("vcom", self.base_defaults.get("vcom", 0x1A))
        self.repeat = self._detect_repeat()

    # -- 靜態抽取 --
    def _extract_madctl(self) -> dict[str, Any] | None:
        fn = get_method(self.cls, "_get_madctl_cmd")
        if fn is None:
            return None
        table: dict[int, int] | None = None
        fallback = 0
        bgr_bit = 0x08
        for node in ast.walk(fn):
            if isinstance(node, ast.Assign):
                for tgt in node.targets:
                    if isinstance(tgt, ast.Name) and tgt.id == "rotation_settings":
                        try:
                            raw = literal(node.value)
                            table = {int(k): int(v) for k, v in raw.items()}
                        except Exception:
                            pass
                    if isinstance(tgt, ast.Name) and tgt.id == "base":
                        call = node.value
                        if isinstance(call, ast.Call) and isinstance(call.func, ast.Attribute):
                            if call.func.attr == "get" and len(call.args) == 2:
                                # 兩種寫法：rotation_settings.get(...) 或 {..}.get(...)
                                if isinstance(call.func.value, ast.Dict):
                                    try:
                                        raw = literal(call.func.value)
                                        table = {int(k): int(v) for k, v in raw.items()}
                                    except Exception:
                                        pass
                                try:
                                    fallback = int(literal(call.args[1]))
                                except Exception:
                                    pass
            if isinstance(node, ast.If):
                t = node.test
                if (isinstance(t, ast.Compare)
                        and isinstance(t.left, ast.Attribute)
                        and t.left.attr == "_color_order"
                        and len(t.ops) == 1 and isinstance(t.ops[0], ast.Eq)
                        and len(t.comparators) == 1
                        and isinstance(t.comparators[0], ast.Constant)
                        and t.comparators[0].value == "BGR"):
                    for st in node.body:
                        if (isinstance(st, ast.AugAssign)
                                and isinstance(st.target, ast.Name)
                                and st.target.id == "base"
                                and isinstance(st.op, ast.BitOr)):
                            try:
                                bgr_bit = int(literal(st.value))
                            except Exception:
                                pass
        if table is None:
            return None
        return {
            "rot": table,
            "fallback": fallback,
            "bgr_bit": bgr_bit,
            "source_lines": [fn.lineno, fn.end_lineno],
        }

    def _extract_colmod_map(self) -> dict[int, int]:
        # base TFT 的 default：0x66 (bpp>=3) / 0x55；subclass 有 override 就用 override。
        for cls in (self.cls, self.base_cls):
            if cls is None:
                continue
            fn = get_method(cls, "_colmod_value_for_bpp")
            if fn is None:
                continue
            high = low = None
            for node in ast.walk(fn):
                if isinstance(node, ast.If):
                    t = node.test
                    # int(bpp) >= 3
                    if (isinstance(t, ast.Compare) and len(t.ops) == 1
                            and isinstance(t.ops[0], ast.GtE)
                            and isinstance(t.comparators[0], ast.Constant)
                            and t.comparators[0].value == 3):
                        for st in node.body:
                            if isinstance(st, ast.Return) and st.value is not None:
                                try:
                                    high = int(literal(st.value))
                                except Exception:
                                    pass
                        # 兩種寫法：if/else 或 early-return 之後再 return。
                        orelse = list(node.orelse)
                        if not orelse:
                            body_ids = {id(x) for x in node.body}
                            orelse = [x for x in fn.body if id(x) not in body_ids]
                        for st in orelse:
                            if isinstance(st, ast.Return) and st.value is not None:
                                try:
                                    low = int(literal(st.value))
                                except Exception:
                                    pass
            if high is not None and low is not None:
                return {2: low, 3: high}
        return {2: 0x55, 3: 0x66}

    def _extract_inversion(self) -> dict[str, int]:
        fn = get_method(self.cls, "_get_inversion_cmd")
        on, off = 0x21, 0x20
        if fn is not None:
            for node in ast.walk(fn):
                if isinstance(node, ast.Return) and isinstance(node.value, ast.IfExp):
                    ie = node.value
                    if isinstance(ie.test, ast.Attribute) and ie.test.attr == "_inverted":
                        try:
                            on = int(literal(ie.body))
                            off = int(literal(ie.orelse))
                        except Exception:
                            pass
        return {"on": on, "off": off}

    def _detect_repeat(self) -> int:
        assert self.init_fn is not None
        repeat = 1
        for node in self.init_fn.body:
            if isinstance(node, ast.For) and isinstance(node.target, ast.Name) and node.target.id == "_":
                it = node.iter
                if isinstance(it, ast.Call) and isinstance(it.func, ast.Name) and it.func.id == "range":
                    try:
                        n = int(literal(it.args[0]))
                    except Exception:
                        continue
                    # 只當 body 有寫命令先算 init_repeat
                    if any(isinstance(c, ast.Call) and isinstance(c.func, ast.Attribute)
                           and c.func.attr in ("write_cmd", "write_cmd_data")
                           for c in ast.walk(node)):
                        repeat = max(repeat, n)
        return repeat

    # -- 預設值 --
    def reset_state(self, *, variant: int, rotation: int, color_order: str,
                    invert: bool, bytes_per_pixel: int) -> None:
        d = dict(BASE_FALLBACK)
        d.update(self.base_defaults)
        d.update(self.defaults)
        self.state = {
            "_variant": int(variant),
            "_rotation": int(rotation),
            "_color_order": str(color_order).upper(),
            "_inverted": bool(invert),
            "_vcom": int(self.vcom),
            "bytes_per_pixel": int(bytes_per_pixel),
            "width": int(d.get("width", 240)),
            "height": int(d.get("height", 320)),
        }
        self.events = []
        self._pin = _Pin(self.events)

    # -- expression evaluation --
    def eval(self, node: ast.AST, env: dict[str, Any]) -> Any:
        if isinstance(node, ast.Constant):
            return node.value
        if isinstance(node, ast.Name):
            if node.id in env:
                return env[node.id]
            if node.id in ("None", "True", "False"):
                return literal(node)
            raise RuntimeError(f"unsupported name {node.id!r} at line {node.lineno}")
        if isinstance(node, ast.Attribute):
            chain = attr_chain(node)
            if len(chain) == 2 and chain[0] == "self":
                key = chain[1]
                if key == "rst":
                    return self._pin
                if key in self.state:
                    return self.state[key]
                raise RuntimeError(f"unsupported self.{key} at line {node.lineno}")
            raise RuntimeError(f"unsupported attribute {chain} at line {node.lineno}")
        if isinstance(node, ast.List):
            return [self.eval(e, env) for e in node.elts]
        if isinstance(node, ast.Tuple):
            return tuple(self.eval(e, env) for e in node.elts)
        if isinstance(node, ast.IfExp):
            return self.eval(node.body, env) if self.eval(node.test, env) else self.eval(node.orelse, env)
        if isinstance(node, ast.Compare):
            left = self.eval(node.left, env)
            for op, comp in zip(node.ops, node.comparators):
                right = self.eval(comp, env)
                if isinstance(op, ast.Eq):
                    ok = left == right
                elif isinstance(op, ast.NotEq):
                    ok = left != right
                elif isinstance(op, ast.GtE):
                    ok = left >= right
                elif isinstance(op, ast.Gt):
                    ok = left > right
                elif isinstance(op, ast.LtE):
                    ok = left <= right
                elif isinstance(op, ast.Lt):
                    ok = left < right
                elif isinstance(op, ast.Is):
                    ok = left is right
                elif isinstance(op, ast.IsNot):
                    ok = left is not right
                else:
                    raise RuntimeError(f"unsupported compare {type(op).__name__} at line {node.lineno}")
                if not ok:
                    return False
                left = right
            return True
        if isinstance(node, ast.UnaryOp) and isinstance(node.op, ast.USub):
            return -self.eval(node.operand, env)
        if isinstance(node, ast.UnaryOp) and isinstance(node.op, ast.Not):
            return not self.eval(node.operand, env)
        if isinstance(node, ast.BinOp):
            left = self.eval(node.left, env)
            right = self.eval(node.right, env)
            if isinstance(node.op, ast.BitOr):
                return left | right
            if isinstance(node.op, ast.Add):
                return left + right
            if isinstance(node.op, ast.Sub):
                return left - right
            raise RuntimeError(f"unsupported binop {type(node.op).__name__} at line {node.lineno}")
        if isinstance(node, ast.Subscript):
            value = self.eval(node.value, env)
            return value[self.eval(node.slice, env)]
        if isinstance(node, ast.Call):
            return self.eval_call(node, env)
        raise RuntimeError(f"unsupported expr {type(node).__name__} at line {getattr(node, 'lineno', '?')}")

    def eval_call(self, node: ast.Call, env: dict[str, Any]) -> Any:
        chain = attr_chain(node.func)
        args = [self.eval(a, env) for a in node.args]
        if isinstance(node.func, ast.Name):
            name = node.func.id
            if name == "_sleep_ms":
                self.events.append({"kind": "sleep", "ms": int(args[0])})
                return None
            if name == "bytes":
                return bytes(args[0])
            if name == "int":
                return int(args[0])
            if name == "range":
                return range(*[int(a) for a in args])
            if name == "_get_madctl_cmd":
                return self.madctl_bytes()
            raise RuntimeError(f"unsupported call {name} at line {node.lineno}")
        if chain == ["time", "sleep_ms"]:
            self.events.append({"kind": "sleep", "ms": int(args[0])})
            return None
        if chain and chain[0] == "self":
            meth = chain[-1]
            if meth == "write_cmd_data":
                cmd = self._cmd_int(args[0])
                data = args[1] if len(args) > 1 else None
                if isinstance(data, bytearray):
                    data = bytes(data)
                self.events.append({"kind": "cmd", "cmd": cmd, "data": data})
                return None
            if meth == "write_cmd":
                cmd = self._cmd_int(args[0])
                self.events.append({"kind": "cmd", "cmd": cmd, "data": None})
                return None
            if meth == "set_window":
                self.events.append({"kind": "set_window", "args": [int(a) for a in args]})
                return None
            if meth == "_get_madctl_cmd":
                return self.madctl_bytes()
            if meth == "_get_colmod_cmd":
                return bytes([self.colmod_value()])
            if meth == "_get_inversion_cmd":
                return bytes([self.inv_cmd["on"] if self.state["_inverted"] else self.inv_cmd["off"]])
            if meth == "_get_vcom_cmd":
                return bytes([self.state["_vcom"]])
            if chain == ["self", "rst", "value"]:
                self.events.append({"kind": "reset", "level": int(args[0])})
                return None
        raise RuntimeError(f"unsupported call {chain} at line {node.lineno}")

    @staticmethod
    def _cmd_int(value: Any) -> int:
        """write_cmd/write_cmd_data 收 int 或 bytes／bytearray（舊碼會傳 _get_inversion_cmd() 的 bytes）。"""
        if isinstance(value, (bytes, bytearray)):
            if len(value) != 1:
                raise RuntimeError(f"cmd bytes 長度唔係 1: {value!r}")
            return int(value[0])
        return int(value)

    def madctl_bytes(self) -> bytes:
        if self.madctl is None:
            raise RuntimeError(f"{self.cls.name}: init 呼叫 _get_madctl_cmd 但抽唔到表")
        rot = int(self.state["_rotation"])
        base = self.madctl["rot"].get(rot, self.madctl["fallback"])
        if self.state["_color_order"] == "BGR":
            base |= self.madctl["bgr_bit"]
        return bytes([base])

    def colmod_value(self) -> int:
        bpp = int(self.state["bytes_per_pixel"])
        return self.colmod_map.get(3, 0x66) if bpp >= 3 else self.colmod_map.get(2, 0x55)

    # -- statement execution --
    def exec_block(self, stmts: list[ast.stmt], env: dict[str, Any]) -> None:
        for st in stmts:
            if isinstance(st, ast.Assign):
                value = self.eval(st.value, env)
                for tgt in st.targets:
                    self.assign(tgt, value, env)
            elif isinstance(st, ast.Expr):
                self.eval(st.value, env)
            elif isinstance(st, ast.If):
                if self.eval(st.test, env):
                    self.exec_block(st.body, env)
                else:
                    self.exec_block(st.orelse, env)
            elif isinstance(st, ast.For):
                self.exec_for(st, env)
            elif isinstance(st, ast.Return):
                return
            elif isinstance(st, ast.Pass):
                continue
            else:
                raise RuntimeError(f"unsupported stmt {type(st).__name__} at line {st.lineno}")

    def assign(self, target: ast.AST, value: Any, env: dict[str, Any]) -> None:
        if isinstance(target, ast.Name):
            env[target.id] = value
        elif isinstance(target, (ast.Tuple, ast.List)):
            for t, v in zip(target.elts, value):
                self.assign(t, v, env)
        else:
            raise RuntimeError(f"unsupported assign target {type(target).__name__}")

    def exec_for(self, st: ast.For, env: dict[str, Any]) -> None:
        it = st.iter
        is_repeat_loop = (
            isinstance(st.target, ast.Name) and st.target.id == "_"
            and isinstance(it, ast.Call) and isinstance(it.func, ast.Name) and it.func.id == "range"
            and self.repeat > 1
        )
        if is_repeat_loop:
            # 只執行一次 body；repeat 數已記在 init_repeat。
            self.exec_block(st.body, env)
            return
        iterable = self.eval(it, env)
        for item in iterable:
            self.assign(st.target, item, env)
            self.exec_block(st.body, env)

    # -- 入口 --
    def run(self, *, variant: int = 0, rotation: int | None = None,
            color_order: str | None = None, invert: bool | None = None,
            bytes_per_pixel: int = 2) -> list[dict[str, Any]]:
        d = dict(BASE_FALLBACK)
        d.update(self.base_defaults)
        d.update(self.defaults)
        self.reset_state(
            variant=variant,
            rotation=int(d.get("rotation", 0) if rotation is None else rotation),
            color_order=str(d.get("color_order", "RGB") if color_order is None else color_order),
            invert=bool(d.get("invert", False) if invert is None else invert),
            bytes_per_pixel=bytes_per_pixel,
        )
        assert self.init_fn is not None
        env: dict[str, Any] = {}
        self.exec_block(self.init_fn.body, env)
        return self.events


def classify_events(events: list[dict[str, Any]]) -> dict[str, Any]:
    """把事件時序整理成 canonical 期望（與 descriptor 編碼方式無關）。"""
    commands: list[dict[str, Any]] = []
    post_init: list[dict[str, Any]] = []
    reset_events: list[dict[str, Any]] = []
    pre_delay = 0
    seen_cmd = False
    cur: dict[str, Any] | None = None
    pending_sleep = 0
    pending_reset: list[dict[str, Any]] = []
    in_init_reset = False

    for ev in events:
        kind = ev["kind"]
        if kind == "reset":
            if seen_cmd:
                # 舊 controller 冇中途 reset；有就照記。
                pending_reset.append(ev)
            else:
                reset_events.append(ev)
                in_init_reset = True
        elif kind == "sleep":
            if cur is not None:
                cur["delay_after_ms"] += int(ev["ms"])
            elif seen_cmd:
                # 已經有 set_window 後面的 sleep
                pending_sleep += int(ev["ms"])
            elif in_init_reset:
                # init 內 reset 的 sleep 由 init_reset 表達，唔計入 pre_delay。
                pass
            else:
                pre_delay += int(ev["ms"])
        elif kind == "cmd":
            cur = {
                "cmd": hx(int(ev["cmd"])),
                "data": data_hex(ev.get("data")),
                "delay_after_ms": 0,
            }
            commands.append(cur)
            seen_cmd = True
        elif kind == "set_window":
            post_init.append({
                "call": "set_window",
                "args": [int(a) for a in ev.get("args", [])],
                "after_last_cmd_delay_ms": commands[-1]["delay_after_ms"] if commands else 0,
            })
            cur = None
    return {
        "pre_delay_ms": pre_delay,
        "commands": commands,
        "post_init": post_init,
        "tail_delay_ms": pending_sleep,
        "init_reset_events": reset_events,
        "mid_reset_events": pending_reset,
    }


def parse_init_reset(events: list[dict[str, Any]]) -> dict[str, Any] | None:
    """由完整事件序列抽 init 內 reset 時序，例如 ILI9341 {high_ms:5, low_ms:20, post_ms:150}."""
    prefix: list[dict[str, Any]] = []
    for ev in events:
        if ev["kind"] == "cmd":
            break
        prefix.append(ev)
    resets = [e for e in prefix if e["kind"] == "reset"]
    if not resets:
        return None
    levels = [int(e["level"]) for e in resets]
    if levels != [1, 0, 1]:
        return {"levels": levels, "note": "非預期 reset 時序"}
    # 逐個 reset 後面的 sleep，到下一個 reset 或第一個 cmd
    sleeps: list[int] = []
    i = 0
    while i < len(prefix):
        ev = prefix[i]
        if ev["kind"] == "reset":
            total = 0
            j = i + 1
            while j < len(prefix) and prefix[j]["kind"] == "sleep":
                total += int(prefix[j]["ms"])
                j += 1
            sleeps.append(total)
            i = j
        else:
            i += 1
    if len(sleeps) < 3:
        return {"levels": levels, "sleeps": sleeps}
    return {"high_ms": sleeps[0], "low_ms": sleeps[1], "post_ms": sleeps[2]}


# ───────────────────────── 外部證據抽取 ─────────────────────────

def extract_base_reset(tft_tree: ast.Module, ba_tree: ast.Module, drv_tree: ast.Module) -> dict[str, Any]:
    """抽 TFT.__init__ / adapter reset / I80 XL9555 reset 的數字。"""
    tft_cls = get_class(tft_tree, "TFT")
    tft_init = get_method(tft_cls, "__init__") if tft_cls else None
    tft_wait = None
    if tft_init is not None:
        for node in ast.walk(tft_init):
            if (isinstance(node, ast.Call) and isinstance(node.func, ast.Name)
                    and node.func.id == "_sleep_ms" and node.args):
                try:
                    tft_wait = int(literal(node.args[0]))
                except Exception:
                    pass
    spi_reset = None
    for name in ("SpiBusAdapter", "I80BusAdapter"):
        cls = get_class(ba_tree, name)
        fn = get_method(cls, "reset") if cls else None
        if fn is None:
            continue
        sleeps: list[int] = []
        for node in ast.walk(fn):
            if (isinstance(node, ast.Call) and isinstance(node.func, ast.Attribute)
                    and node.func.attr == "sleep_ms" and node.args):
                try:
                    sleeps.append(int(literal(node.args[0])))
                except Exception:
                    pass
        if name == "SpiBusAdapter":
            spi_reset = sleeps
        else:
            i80_adapter_reset = sleeps
    # init_tft_i80 的 XL9555 reset（兩個 sleep 10）
    i80_reset: list[int] = []
    for node in ast.walk(drv_tree):
        if isinstance(node, ast.FunctionDef) and node.name == "init_tft_i80":
            for sub in ast.walk(node):
                if (isinstance(sub, ast.Call) and isinstance(sub.func, ast.Attribute)
                        and sub.func.attr == "sleep_ms" and sub.args):
                    try:
                        i80_reset.append(int(literal(sub.args[0])))
                    except Exception:
                        pass
    return {
        "tft_init_wait_ms": tft_wait,
        "spi_adapter_reset_sleeps_ms": spi_reset,
        "i80_adapter_reset_sleeps_ms": i80_adapter_reset if "i80_adapter_reset" in locals() else None,
        "init_tft_i80_xl9555_sleeps_ms": i80_reset,
        "note": (
            "SPI/QSPI base：SpiBusAdapter.reset() low 50 → high 50，之後 TFT.__init__ sleep "
            f"{tft_wait}ms。I80 舊路徑：tft_drv.init_tft_i80 用 XL9555 rst low {i80_reset[:1]} → "
            f"high {i80_reset[1:2]}；I80BusAdapter(rst=None) 的 reset() 係 no-op，TFT.__init__ 仍 sleep "
            f"{tft_wait}ms。init_tft_i80 在舊 repo 冇呼叫端（config_audit）。"
        ),
    }


def scan_old_configs(old_repo: Path) -> list[dict[str, Any]]:
    """掃舊 ports/**/config.json + slave/config.json，抽 TFT 實際用過的值。"""
    out: list[dict[str, Any]] = []
    candidates = sorted((old_repo / "ports").glob("**/config.json"))
    slave_cfg = old_repo / "slave" / "config.json"
    if slave_cfg.exists():
        candidates.append(slave_cfg)
    for path in candidates:
        try:
            data = json.loads(path.read_text(encoding="utf-8"))
        except Exception:
            continue
        tft = data.get("TFT")
        if not isinstance(tft, dict):
            continue
        driver = tft.get("driver")
        if not driver:
            continue
        pins = tft.get("pins") or {}
        i80 = data.get("I80") or {}
        hint = "spi"
        if pins.get("dcx") is not None or (i80.get("enable") and tft.get("xl9555")):
            hint = "i80"
        elif pins.get("dc") == "" and driver in ("SH8601", "RM67162"):
            hint = "qspi"
        out.append({
            "config": path.relative_to(old_repo).as_posix(),
            "driver": driver,
            "enable": tft.get("enable"),
            "width": tft.get("width"),
            "height": tft.get("height"),
            "rotation": tft.get("rotation"),
            "color_order": tft.get("color_order"),
            "invert": tft.get("invert"),
            "pixel_format": tft.get("pixel_format"),
            "variant": tft.get("variant"),
            "spi_id": tft.get("spi_id"),
            "pins": pins,
            "xl9555": tft.get("xl9555"),
            "i80_enable": i80.get("enable"),
            "i80_data_pins": len(i80.get("data") or []),
            "transport_hint": hint,
        })
    return out


def extract_tft_drv_map(drv_tree: ast.Module) -> dict[str, Any]:
    """由 tft_drv.py 抽 driver_map 同 lazy drivers。"""
    mapping: list[str] = []
    lazy: list[str] = []
    for node in ast.walk(drv_tree):
        if isinstance(node, ast.Dict):
            for k, v in zip(node.keys, node.values):
                if isinstance(k, ast.Constant) and isinstance(k.value, str):
                    val = v.id if isinstance(v, ast.Name) else None
                    if val and val in CONTROLLERS:
                        if k.value not in mapping:
                            mapping.append(k.value)
                if isinstance(k, ast.Constant) and isinstance(k.value, str):
                    pass
        if isinstance(node, ast.Tuple):
            vals = [e.value for e in node.elts if isinstance(e, ast.Constant) and isinstance(e.value, str)]
            if len(vals) == 2 and vals[0] == "RM67162" and vals[1] == "SH8601":
                lazy = vals
    return {"driver_map_keys": mapping, "lazy_drivers": lazy}


def detect_transport(controller: str, usages: list[dict[str, Any]]) -> dict[str, Any]:
    hints = {u["transport_hint"] for u in usages}
    if hints:
        kind = "i80" if "i80" in hints else ("qspi" if "qspi" in hints else "spi")
        source = "old_config"
    elif controller == "RM67162":
        kind = "qspi"
        source = "old_code_comment"
    else:
        kind = "spi"
        source = "old_driver_path"
    lanes = 1
    dc = True
    notes: list[str] = []
    if kind == "i80":
        pins = [u["i80_data_pins"] for u in usages if u.get("i80_data_pins")]
        lanes = max(pins) if pins else 8
        notes.append(
            f"舊 config I80.data 有 {lanes} 個 pin；舊 init_tft_i80 未接上（config_audit），"
            "TFT.py 本身 transport-agnostic。新 descriptor 若用 8-bit lanes=8，屬刻意 normalize／新 backend 限制，需確認。"
        )
    elif kind == "qspi":
        lanes = 4
        dc = False
        notes.append("QSPI 4-line 無 DC；舊 SpiBusAdapter 在 spi.lane_count()>1 用 cmd opcode 0x02／write opcode 0x32。")
    else:
        notes.append("SPI 1-line + DC（SpiBusAdapter；舊 init_tft 路徑）。")
    return {"kind": kind, "lanes": lanes, "dc": dc, "source": source,
            "usage_configs": [u["config"] for u in usages], "notes": notes}


def extract_custom_set_window(old_repo: Path, tree: ast.Module) -> dict[str, Any]:
    """抽 NV3030B y_offset / GC9D01 自訂 set_window 行為。"""
    out: dict[str, Any] = {}
    for name in ("NV3030B", "GC9D01"):
        cls = get_class(tree, name)
        if cls is None:
            continue
        fn = get_method(cls, "set_window")
        if fn is None:
            out[name] = {"has_custom_set_window": False}
            continue
        src = (old_repo / "slave" / "lib" / "hw" / "TFT.py").read_text(encoding="utf-8").splitlines()
        body = "\n".join(src[fn.lineno - 1: fn.end_lineno])
        info: dict[str, Any] = {
            "has_custom_set_window": True,
            "source_lines": [fn.lineno, fn.end_lineno],
        }
        m = re.search(r"y0\s*\+\s*(\d+)", body)
        if m:
            info["y_offset"] = int(m.group(1))
        if name == "NV3030B":
            info["behavior"] = (
                "同 base TFT.set_window 一樣 rotation 90/270 先 swap x/y；之後 y0/y1 加 y_offset；"
                "記低 _win_*；直接寫 CASET/RASET/RAMWR。"
            )
            info["port_decision"] = "y_offset 用 descriptor panel.y_offset=20 表達（唔需要 code hook）。rotation 90/270 的 offset 方向未經真機驗（舊 config 全部 rot 0）。"
        else:
            info["behavior"] = (
                "x1/y1 None 時設 width-1/height-1（唔係 x0+width-1）；x0/y0/x1/y1 clamp 到 0..width-1／0..height-1；"
                "rot180：col=width-1-x1..width-1-x0、row=height-1-y1..height-1-y0；"
                "rot270：col=height-1-y1..height-1-y0、row=width-1-x1..width-1-x0；直接寫 CASET/RASET/RAMWR。"
            )
            info["port_decision"] = (
                "唔搬。舊 LVGL UI 路徑（slave/ui/lvgl/lvgl_init.py LvglDisp.show）用 self._bus.set_window(x1,y1,x2,y2) "
                "繞過 class override；只有舊 TFT.show()/fill()/begin_write() 會行到。新 renderer 同舊 LVGL 路徑一致"
                "（generic adapter＋MADCTL）；rotation 180/270 要真機才可確認。"
            )
        out[name] = info
    return out


# ───────────────────────── 主流程 ─────────────────────────

def build_expectation(old_repo: Path) -> dict[str, Any]:
    tft_path = old_repo / "slave" / "lib" / "hw" / "TFT.py"
    drv_path = old_repo / "slave" / "driver" / "tft_drv.py"
    ba_path = old_repo / "slave" / "lib" / "sys" / "bus_adapter.py"
    lvgl_path = old_repo / "slave" / "ui" / "lvgl" / "lvgl_init.py"
    for p in (tft_path, drv_path, ba_path):
        if not p.exists():
            raise SystemExit(f"找唔到舊碼：{p}（--old-repo 要指去 mp_Net-Core 根）")
    tft_src = tft_path.read_text(encoding="utf-8")
    tft_tree = ast.parse(tft_src)
    drv_tree = ast.parse(drv_path.read_text(encoding="utf-8"))
    ba_tree = ast.parse(ba_path.read_text(encoding="utf-8"))
    base_cls = get_class(tft_tree, "TFT")
    base_reset = extract_base_reset(tft_tree, ba_tree, drv_tree)
    usages = scan_old_configs(old_repo)
    drv_map = extract_tft_drv_map(drv_tree)
    custom_sw = extract_custom_set_window(old_repo, tft_tree)
    lvgl_note = None
    if lvgl_path.exists():
        lv_src = lvgl_path.read_text(encoding="utf-8")
        m = re.search(r"def show\(self, x1, y1, x2, y2, data\):\s*\n(.*?)\n\n", lv_src, re.S)
        if m and "_bus.set_window" in m.group(1):
            lvgl_note = {
                "file": lvgl_path.relative_to(old_repo).as_posix(),
                "evidence": "_bus.set_window(x1, y1, x2, y2)（繞過 class set_window）",
            }

    controllers: dict[str, Any] = {}
    for name in CONTROLLERS:
        cls = get_class(tft_tree, name)
        if cls is None:
            raise SystemExit(f"舊 TFT.py 找唔到 class {name}")
        defaults = dict(BASE_FALLBACK)
        defaults.update(func_defaults(get_method(base_cls, "__init__") if base_cls else None))
        defaults.update(func_defaults(get_method(cls, "__init__")))
        # base TFT 冇 rotation/color_order/invert 參數，但 subclass 全部有；用 fallback。
        usage = [u for u in usages if u["driver"] == name]
        transport = detect_transport(name, usage)
        sim = InitSim(tft_tree, cls, base_cls)

        # variant 範圍：由 init 內 v >= N 抽（ST7789）
        max_variant = 0
        for node in ast.walk(sim.init_fn):  # type: ignore[arg-type]
            if isinstance(node, ast.Compare) and len(node.ops) == 1 and isinstance(node.ops[0], ast.GtE):
                try:
                    rhs = int(literal(node.comparators[0]))
                except Exception:
                    continue
                if 1 <= rhs <= 8:
                    max_variant = max(max_variant, rhs)

        by_variant: dict[str, Any] = {}
        effective_cmds: dict[str, list[dict[str, Any]]] = {}
        for v in range(0, max_variant + 1):
            events = sim.run(variant=v)
            canon = classify_events(events)
            by_variant[str(v)] = canon
            effective_cmds[str(v)] = canon["commands"]

        # variant layers：以 (cmd, data) set diff，順序跟舊有效序列。
        variant_layers: dict[str, list[dict[str, Any]]] = {}
        if max_variant >= 1:
            prev: set[tuple[str, str]] = {(c["cmd"], c["data"]) for c in effective_cmds["0"]}
            for v in range(1, max_variant + 1):
                cur = effective_cmds[str(v)]
                layer = [dict(c, delay_after_ms=0) for c in cur if (c["cmd"], c["data"]) not in prev]
                variant_layers[str(v)] = layer
                prev = {(c["cmd"], c["data"]) for c in cur}
        # 逐層疊加後的 effective（base + layers）— 只對有 variants 的 controller 有意義。
        cumulative_cmds: dict[str, list[dict[str, Any]]] = {}
        if max_variant >= 1:
            base_cmds = effective_cmds["0"]
            cumulative_cmds["0"] = [dict(c) for c in base_cmds]
            acc = [dict(c) for c in base_cmds]
            for v in range(1, max_variant + 1):
                acc = acc + [dict(c) for c in variant_layers.get(str(v), [])]
                cumulative_cmds[str(v)] = [dict(c) for c in acc]

        # COLMOD：bpp=2 / bpp=3 實際送出
        colmod_obs: dict[str, str | None] = {}
        for bpp, key in ((2, "rgb565"), (3, "rgb888")):
            events = sim.run(variant=0, bytes_per_pixel=bpp)
            found = next((data_hex(ev.get("data")) for ev in events
                          if ev["kind"] == "cmd" and int(ev["cmd"]) == 0x3A), None)
            colmod_obs[key] = found
        # INV：invert=False/True 實際有冇送 0x20/0x21
        inv_obs: dict[str, str | None] = {}
        for flag, key in ((False, "invert_false"), (True, "invert_true")):
            events = sim.run(variant=0, invert=flag)
            found = next((hx(int(ev["cmd"])) for ev in events
                          if ev["kind"] == "cmd" and int(ev["cmd"]) in (0x20, 0x21)), None)
            inv_obs[key] = found

        # MADCTL：抽表；若冇 _get_madctl_cmd（SH8601）就用 init 內 0x36 literal。
        madctl: dict[str, Any] | None = None
        if sim.madctl is not None:
            rot_tbl = {str(k): hx(v) for k, v in sorted(sim.madctl["rot"].items())}
            default_co = str(defaults.get("color_order", "RGB")).upper()
            bgr_bit = int(sim.madctl["bgr_bit"])
            effective_rot = {}
            for rot, val in sorted(sim.madctl["rot"].items()):
                effective_rot[str(rot)] = hx(int(val) | (bgr_bit if default_co == "BGR" else 0))
            madctl = {
                "source": "_get_madctl_cmd()",
                "rot": rot_tbl,
                "bgr_bit": hx(bgr_bit),
                "default_color_order": default_co,
                "default_rot": effective_rot,
                "source_lines": sim.madctl["source_lines"],
                "notes": [
                    f"RGB 表已含 base 值；預設 color_order={default_co} 時 MADCTL rot 值={effective_rot}。"
                    "color_order=BGR 時再 OR bgr_bit。",
                ] + ([CLASS_NOTES[name][0]] if name == "GC9A01" else []),
            }
        else:
            # SH8601：由 init 事件找 0x36 的 literal data
            events = sim.run(variant=0)
            d36 = [ev.get("data") for ev in events if ev["kind"] == "cmd" and int(ev["cmd"]) == 0x36]
            if d36:
                raw = d36[-1]
                fixed = hx(int(raw[0])) if isinstance(raw, (bytes, bytearray)) and len(raw) == 1 else data_hex(raw)
                madctl = {
                    "source": "init literal 0x36",
                    "fixed": fixed,
                    "rot": {str(r): fixed for r in (0, 90, 180, 270)},
                    "bgr_bit": None,
                    "default_color_order": str(defaults.get("color_order", "RGB")).upper(),
                    "default_rot": {str(r): fixed for r in (0, 90, 180, 270)},
                    "notes": ["MADCTL 固定 0xF0，唔跟 rotation／color_order；_update_rotation 亦只送 0xF0。"],
                }

        # 預設 init reset（由完整事件抽）
        default_events = sim.run(variant=0)
        init_reset = parse_init_reset(default_events)
        # 呢個 controller 實際行嘅 base reset 路徑（SPI/QSPI 或 I80）。
        if transport["kind"] == "i80":
            eff_base = {
                "path": "i80: tft_drv.init_tft_i80 XL9555 rst → TFT.__init__ wait",
                "pre_high_ms": 0,
                "low_ms": base_reset["init_tft_i80_xl9555_sleeps_ms"][0] if base_reset["init_tft_i80_xl9555_sleeps_ms"] else None,
                "post_high_ms": base_reset["init_tft_i80_xl9555_sleeps_ms"][1] if len(base_reset["init_tft_i80_xl9555_sleeps_ms"] or []) > 1 else None,
                "post_wait_ms": base_reset["tft_init_wait_ms"],
                "note": "舊 init_tft_i80 冇呼叫端（config_audit）；若真係行 I80，XL9555 reset 係 low 10 / high 10，之後 TFT.__init__ 100ms。",
            }
        else:
            spi_sleeps = base_reset["spi_adapter_reset_sleeps_ms"] or []
            eff_base = {
                "path": f"{transport['kind']}: TFT.__init__ → SpiBusAdapter.reset() → wait",
                "pre_high_ms": 0,
                "low_ms": spi_sleeps[0] if len(spi_sleeps) > 0 else None,
                "post_high_ms": spi_sleeps[1] if len(spi_sleeps) > 1 else None,
                "post_wait_ms": base_reset["tft_init_wait_ms"],
                "note": "RST pin 初始化為 high；adapter.reset() low 50 → high 50；TFT.__init__ 再 sleep 100ms。",
            }

        # 預設實際內容（用 class 預設 rotation/color_order/invert）
        default_panel = {
            "width": defaults.get("width"),
            "height": defaults.get("height"),
            "rotation": defaults.get("rotation"),
            "color_order": str(defaults.get("color_order", "RGB")).upper(),
            "invert": bool(defaults.get("invert", False)),
            "pixel_format": defaults.get("pixel_format"),
            "bytes_per_pixel": defaults.get("bytes_per_pixel", 2),
            "variant": defaults.get("variant", 0),
            "vcom": defaults.get("vcom", 0x1A),
        }
        # descriptor 目標值：有舊 config 用 config（ST7796 320x480、ST7789 rot0 等）；
        # 例外：本 repo 現有 ST7789.json 用 rotation 90（跟板）；ST7789 其餘 config 值列出。
        descriptor_target = {
            "width": default_panel["width"],
            "height": default_panel["height"],
            "rotation": default_panel["rotation"],
            "color_order": default_panel["color_order"],
            "invert": default_panel["invert"],
        }
        if usage:
            # 優先 enable=1 的 config；否則第一個。
            def pick(u: dict[str, Any]) -> dict[str, Any]:
                return u if u.get("enable") else (usage[0] if u == usage[0] else u)

            primary = next((u for u in usage if u.get("enable")), usage[0])
            for k in ("width", "height", "rotation", "color_order"):
                if primary.get(k) is not None:
                    descriptor_target[k] = primary[k]
            if primary.get("invert") is not None:
                descriptor_target["invert"] = bool(primary["invert"])
            descriptor_target["source"] = f"old_config:{primary['config']}"
        else:
            descriptor_target["source"] = "class_default"

        notes = list(CLASS_NOTES.get(name, []))
        if name == "ST7789":
            notes.append("本 repo 現有 ST7789.json 的 rotation=90（跟 Control-Panel-F 板）與舊 config rotation=0 唔同；T6 列為已知差異。")
            descriptor_target["current_repo_note"] = "現有 ports/_panels/ST7789.json：rotation=90（跟板），舊 config rotation=0。"
        if name == "ST7796":
            descriptor_target["source"] = "old_config:ports/S3/ESP32-S3-N16R8-V1.0/config.json"
            descriptor_target["current_repo_note"] = (
                "現有 ports/_panels/ST7796.json：width=320,height=480,rotation=0，transport i80 lanes=8；"
                "舊 config data pins=16、init_tft_i80 未接上。"
            )
        if name == "GC9A01":
            descriptor_target["source"] = "old_config:ports/S3/ESP32-S3-N16R8-LCD-V1.0/config.json（enable=0）"

        controllers[name] = {
            "old_class": name,
            "source_ref": f"slave/lib/hw/TFT.py:{cls.lineno}-{cls.end_lineno}",
            "init_source_ref": f"slave/lib/hw/TFT.py:{sim.init_fn.lineno}-{sim.init_fn.end_lineno}",  # type: ignore[union-attr]
            "class_defaults": default_panel,
            "old_config_usages": usage,
            "descriptor_target": descriptor_target,
            "transport": transport,
            "madctl": madctl,
            "colmod": {
                "from_init_rgb565": colmod_obs["rgb565"],
                "from_init_rgb888": colmod_obs["rgb888"],
                "helper_map": {str(k): hx(v) for k, v in sorted(sim.colmod_map.items())},
                "override_note": (
                    "_colmod_value_for_bpp override" if get_method(cls, "_colmod_value_for_bpp")
                    else "base default (0x55/0x66)；若 init literal 唔同，以 from_init_* 為準"
                ),
            },
            "inversion": {
                "method_defined": get_method(cls, "_get_inversion_cmd") is not None,
                "helper": {"on": hx(sim.inv_cmd["on"]), "off": hx(sim.inv_cmd["off"])},
                "sent_in_init_invert_false": inv_obs["invert_false"],
                "sent_in_init_invert_true": inv_obs["invert_true"],
                "default_invert": default_panel["invert"],
                "note": (
                    "_get_inversion_cmd 有定義但 init 冇呼叫 → init 唔送 INV；"
                    "只有之後 set_rotation/set_color_order/invert_display 之類才會送。"
                    if get_method(cls, "_get_inversion_cmd") is not None and inv_obs["invert_false"] is None
                    else ("class 冇定義 _get_inversion_cmd；init 亦唔送 INV。"
                          if get_method(cls, "_get_inversion_cmd") is None
                          else "init 會送 INV（跟 default invert／item）。")
                ),
            },
            "init": {
                "repeat": sim.repeat,
                "old_effective_counts": {str(v): len(effective_cmds[str(v)]) for v in range(0, max_variant + 1)},
                "by_variant": by_variant,
                "variant_layers": variant_layers,
                "cumulative_layer_commands": cumulative_cmds if cumulative_cmds else None,
                "cumulative_layer_counts": (
                    {str(v): len(cumulative_cmds[str(v)]) for v in range(0, max_variant + 1)}
                    if cumulative_cmds else None
                ),
                "note": (
                    "by_variant＝舊 init() 實際送出的有效序列；variant_layers＝由 v>=N 條件抽出的每層新增命令；"
                    "cumulative_layer_commands＝若 descriptor 用逐層疊加（base + 1..N layers）會送出的序列。"
                ),
            },
            "reset": {
                "effective_base": eff_base,
                "base_extraction": base_reset,
                "init_reset": init_reset,
                "descriptor_mapping_note": RESET_MAPPING_NOTES,
            },
            "set_window": custom_sw.get(name, {"has_custom_set_window": False}),
            "notes": notes,
        }

    return {
        "schema": 1,
        "generator": "modules/lab/panel_verify_lab/extract_old_tft.py",
        "old_source": {
            "repo_layout": "mp_Net-Core (slave/lib/hw/TFT.py etc.)",
            "files": {
                "slave/lib/hw/TFT.py": {"sha256": sha256_file(tft_path), "lines": len(tft_src.splitlines())},
                "slave/driver/tft_drv.py": {"sha256": sha256_file(drv_path)},
                "slave/lib/sys/bus_adapter.py": {"sha256": sha256_file(ba_path)},
                **({
                    lvgl_path.relative_to(old_repo).as_posix(): {"sha256": sha256_file(lvgl_path)}
                } if lvgl_path.exists() else {}),
            },
        },
        "extraction_method": {
            "init_commands": "AST interpreter 執行每個 class 的 init()；唔係人手抄表",
            "delay_contract": "commands[].delay_after_ms＝該命令之後到下一個命令（或 init 結束）之間所有 sleep 總和；與 descriptor 用 init_delay_ms／item delay_ms／delay op 無關。",
            "variants": "v>=N 條件分支各自執行；variant_layers 用 (cmd,data) set diff 抽出。",
            "madctl": "由 _get_madctl_cmd 的 rotation_settings dict + BGR bit 抽；SH8601 由 init literal 0x36 抽。",
            "colmod": "用 bpp=2/3 重跑 init，觀察實際送出的 0x3A data。",
            "inversion": "用 invert=False/True 重跑 init，觀察有冇送 0x20/0x21。",
            "transport": "由舊 ports/**/config.json 的 pins/I80 段推；冇 config 就按 tft_drv／SpiBusAdapter 路徑同舊碼註解推。",
            "reset": "由 TFT.__init__／adapter.reset()／init_tft_i80 的 sleep 數字 + init 內 reset 事件時序抽。",
        },
        "tft_drv_map": drv_map,
        "base_reset": base_reset,
        "lvgl_show_path": lvgl_note,
        "reset_mapping_note": RESET_MAPPING_NOTES,
        "controllers": controllers,
    }


def print_summary(exp: dict[str, Any]) -> None:
    print("舊 TFT.py 獨立期望表（摘要）")
    print("=" * 100)
    for name in CONTROLLERS:
        c = exp["controllers"][name]
        t = c["transport"]
        d = c["descriptor_target"]
        m = c["madctl"]
        inv = c["inversion"]
        init = c["init"]
        lines = [
            f"\n[{name}]  {c['source_ref']}",
            f"  panel  : {d['width']}x{d['height']}  rot={d['rotation']}  color={d['color_order']}  invert={d['invert']}  "
            f"(class default {c['class_defaults']['width']}x{c['class_defaults']['height']}, "
            f"rot={c['class_defaults']['rotation']}, {c['class_defaults']['color_order']}, inv={c['class_defaults']['invert']})",
            f"  bus    : {t['kind']} lanes={t['lanes']} dc={t['dc']}  [{t['source']}]",
            f"  madctl : {m.get('rot')}  bgr={m.get('bgr_bit')}  default_rot={m.get('default_rot')}",
            f"  colmod : rgb565={c['colmod']['from_init_rgb565']}  rgb888={c['colmod']['from_init_rgb888']}",
            f"  inv    : helper on/off={inv['helper']['on']}/{inv['helper']['off']}  init_sent(f/t)="
            f"{inv['sent_in_init_invert_false']}/{inv['sent_in_init_invert_true']}",
            f"  init   : repeat={init['repeat']}  old_effective_counts={init['old_effective_counts']}"
            + (f"  cumulative_layer_counts={init['cumulative_layer_counts']}" if init["cumulative_layer_counts"] else ""),
            f"  reset  : init={c['reset']['init_reset']}  base={c['reset']['effective_base']['path']} "
            f"(low={c['reset']['effective_base']['low_ms']}, post={c['reset']['effective_base']['post_high_ms']}, "
            f"wait={c['reset']['effective_base']['post_wait_ms']})",
        ]
        print("\n".join(lines))
        # 印出 variant 0 命令（或每 variant 命令數）
        bv = init["by_variant"]
        for v, canon in bv.items():
            cmds = canon["commands"]
            print(f"    v{v}: {len(cmds)} cmds; pre_delay={canon['pre_delay_ms']}ms; post_init={canon['post_init']}")
            for c2 in cmds:
                print(f"      {c2['cmd']:<5} {c2['data']:<24} delay_after={c2['delay_after_ms']}ms")
        if init["variant_layers"]:
            for k, layer in init["variant_layers"].items():
                print(f"    layer {k}: {len(layer)} cmds -> " + ", ".join(f"{x['cmd']}:{x['data']}" for x in layer))


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="由舊 mp_Net-Core TFT.py 抽 9 個 controller 期望表")
    ap.add_argument("--old-repo", required=True, help="mp_Net-Core repo 根路徑（唯一舊碼來源）")
    ap.add_argument("--out", help="輸出 expected JSON 路徑（唔指定就只印摘要）")
    ap.add_argument("--summary", action="store_true", help="印文字摘要")
    args = ap.parse_args(argv)

    old_repo = Path(args.old_repo).expanduser().resolve()
    exp = build_expectation(old_repo)
    if args.out:
        out = Path(args.out)
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text(json.dumps(exp, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        print(f"wrote {out}  ({out.stat().st_size} bytes)", file=sys.stderr)
    if args.summary or not args.out:
        print_summary(exp)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
