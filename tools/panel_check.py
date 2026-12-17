#!/usr/bin/env python3
"""面板 descriptor 驗證器（schema v2；型號庫 `ports/panels/`＋project seed `data/tft/`）。

為什麼要有呢支工具：
    面板型號差異全部用文件表達（初始化指令／顯示指令／模式設定）。文件錯 = 開機黑屏，
    所以喺 build／上傳 FAT 之前就要擋：schema、數值範圍、命令可解析、參數長度、
    以及「腳位唔准出現喺 descriptor」（腳位永遠在 wiring.json）。

    2026-12-17（FAT 來源＋cache 流程）：schema v2 — init 上限 64、data ≤40 B、variants 逐層
    疊加（每層 ≤16 條、key 由 "1" 連續）、init_delay_ms／init_repeat／reset。
    **檔名＝型號 profile**（`TFT.profile`）；descriptor 冇 `id` 欄位（有都會被忽略）。
    預設驗 `ports/panels/`（型號庫）＋所有 `ports/project/*/*/data/tft/*.json`（project seed）。

用法：
    python3 tools/panel_check.py                 # 預設：ports/panels/＋所有 project data/tft/
    python3 tools/panel_check.py --json          # 機器可讀
    python3 tools/panel_check.py --dir <path>    # 只驗一個目錄

退出碼：0 = PASS（warning 唔算失敗）；1 = 有 error；2 = 工具／路徑問題。
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PANELS_DIR = ROOT / "ports" / "panels"
PROJECTS_DIR = ROOT / "ports" / "project"
# 舊名（單一目錄）；保留畀舊 caller／文件引用。
DEFAULT_DIR = PANELS_DIR

KINDS = {"spi", "i80", "rgb", "dsi"}
COLOR_FORMATS = {"RGB565_BE", "RGB565_LE", "RGB888"}
REGS_REQUIRED = ("slpout", "madctl", "colmod", "caset", "raset", "ramwr",
                 "inv_on", "inv_off", "dispon")
# caps 要同 firmware/components/sw/tft/nc_tft_panel.h 一致（超過＝明示錯誤，唔截斷）
PARAM_MAX = 40            # NC_PANEL_PARAM_MAX（GC9D01 0x6E 用 32 B）
INIT_MAX = 64             # NC_PANEL_INIT_MAX（GC9A01 50 條）
VARIANT_MAX = 16          # NC_PANEL_VARIANT_MAX（每層）
REG_MAX = 16              # NC_PANEL_REG_MAX
REG_NAME_MAX = 11         # NC_PANEL_NAME_MAX 12（含 NUL）
JSON_MAX = 16 * 1024      # NC_PANEL_JSON_MAX（FAT descriptor 上限；超過＝拒絕）
PROFILE_MAX = 23          # 檔名＝TFT.profile（NC_CFG_TFT_PROFILE_MAX 24 含 NUL）
# 要同 tools/tft_seed_gen.py 的 NAME_RE、tools/board.py 的 TFT_PROFILE_RE 一致。
PROFILE_RE = re.compile(r"^[A-Za-z0-9_\-]{1,%d}$" % PROFILE_MAX)
VARIANT_KEYS = ("1", "2", "3")
RESET_KEYS = ("high_ms", "low_ms", "post_ms", "wait_ms")
V2_ROOT_KEYS = ("init_delay_ms", "init_repeat", "reset")
HEX_RE = re.compile(r"^0[xX][0-9A-Fa-f]+$")


def is_profile_name(s) -> bool:
    """檔名＝型號 profile：英數／底線／減號、1..23 字元。"""
    return isinstance(s, str) and bool(PROFILE_RE.fullmatch(s))


class Issues:
    def __init__(self):
        self.errors: list[str] = []
        self.warnings: list[str] = []

    def err(self, where: str, msg: str):
        self.errors.append(f"{where}: {msg}")

    def warn(self, where: str, msg: str):
        self.warnings.append(f"{where}: {msg}")


def num(v, where: str, r: Issues, lo: int = 0, hi: int = 0xFFFF):
    """JSON 數值：接受 int 或 "0x.." 字串。"""
    if isinstance(v, bool):
        r.err(where, f"{v!r} 唔係數字")
        return None
    if isinstance(v, int):
        n = v
    elif isinstance(v, str) and HEX_RE.match(v):
        n = int(v, 16)
    else:
        r.err(where, f"{v!r} 要係 int 或 '0x..' 字串")
        return None
    if not (lo <= n <= hi):
        r.err(where, f"{n} 超出範圍 {lo}..{hi}")
        return None
    return n


def is_int(v) -> bool:
    return isinstance(v, int) and not isinstance(v, bool)


def check_cmd_list(seq, where: str, r: Issues, regs: dict) -> None:
    """一條 cmd 物件或 variants 的一層：cmd 可解析、data ≤ PARAM_MAX、delay 範圍。"""
    if not isinstance(seq, list):
        r.err(where, "要係 array")
        return
    if len(seq) > VARIANT_MAX:
        r.err(where, f"命令數 {len(seq)} > {VARIANT_MAX}")
    for i, it in enumerate(seq):
        w = f"{where}[{i}]"
        if not isinstance(it, dict):
            r.err(w, "要係物件")
            continue
        cmd = it.get("cmd")
        if cmd is None:
            r.err(w, "缺 cmd")
        elif isinstance(cmd, str):
            if HEX_RE.match(cmd):
                num(cmd, w + ".cmd", r, 0, 0xFF)
            elif cmd not in regs:
                r.err(w, f"cmd={cmd!r} 唔在 regs（或寫 '0x..'）")
        else:
            num(cmd, w + ".cmd", r, 0, 0xFF)
        data = it.get("data", [])
        if not isinstance(data, list):
            r.err(w, "data 要係 array")
        else:
            if len(data) > PARAM_MAX:
                r.err(w, f"data 長度 {len(data)} > {PARAM_MAX}")
            for j, b in enumerate(data):
                num(b, f"{w}.data[{j}]", r, 0, 0xFF)
        if "delay_ms" in it:
            num(it["delay_ms"], w + ".delay_ms", r, 0, 5000)


def check_file(path: Path, r: Issues) -> dict | None:
    where = str(path.relative_to(ROOT)) if path.is_relative_to(ROOT) else str(path)
    # 檔名＝型號 profile（TFT.profile）；descriptor 冇 id 欄位（有都忽略）。
    profile = path.stem
    if not is_profile_name(profile):
        r.err(where, f"檔名 {profile!r} 要係 profile 名（英數／底線／減號、1..{PROFILE_MAX} 字元）")
    try:
        raw = path.read_bytes()
    except OSError as e:
        r.err(where, f"讀唔到檔案：{e}")
        return None
    if len(raw) > JSON_MAX:
        r.err(where, f"檔案 {len(raw)} B > {JSON_MAX} B（NC_PANEL_JSON_MAX；"
                     "FAT 會拒絕，唔會截斷）")
    try:
        d = json.loads(raw.decode("utf-8"))
    except (json.JSONDecodeError, UnicodeDecodeError) as e:
        r.err(where, f"不是合法 JSON：{e}")
        return None
    if not isinstance(d, dict):
        r.err(where, "頂層要係物件")
        return None

    # ── schema version 同 v2 root 欄位 ──
    ver = d.get("version", 1)
    if not is_int(ver) or ver not in (1, 2):
        r.err(where, f"version={ver!r}（只可以 1 或 2）")
        ver = None
    if ver == 1:
        used = [k for k in V2_ROOT_KEYS if k in d]
        if used:
            r.err(where, f"version 1 唔支援 v2 欄位 {used}；要寫 \"version\": 2")
    if "init_delay_ms" in d:
        num(d["init_delay_ms"], where + ".init_delay_ms", r, 0, 5000)
    if "init_repeat" in d:
        num(d["init_repeat"], where + ".init_repeat", r, 1, 8)
    if "reset" in d:
        rst = d["reset"]
        if not isinstance(rst, dict):
            r.err(where, "reset 要係物件（high_ms/low_ms/post_ms/wait_ms）")
        else:
            for k in rst:
                if k not in RESET_KEYS:
                    r.err(where, f"reset 未知欄位 {k!r}（high_ms/low_ms/post_ms/wait_ms）")
            for k in RESET_KEYS:
                if k in rst:
                    num(rst[k], f"{where}.reset.{k}", r, 0, 5000)

    # 腳位一定唔可以出現喺 descriptor
    def scan_pins(o, p=""):
        if isinstance(o, dict):
            for k, v in o.items():
                if k in ("pins", "GPIO", "gpio"):
                    r.err(where, f"{p}.{k}：腳位唔准喺 descriptor（要放 wiring.json）")
                scan_pins(v, f"{p}.{k}")
        elif isinstance(o, list):
            for i, v in enumerate(o):
                scan_pins(v, f"{p}[{i}]")
    scan_pins(d)

    transport = d.get("transport")
    if not isinstance(transport, dict):
        r.err(where, "缺 transport")
        transport = {}
    kind = transport.get("kind")
    if kind not in KINDS:
        r.err(where, f"transport.kind={kind!r} 唔支援（{sorted(KINDS)}）")
    lanes = transport.get("lanes")
    if not is_int(lanes) or lanes not in (1, 2, 4, 8, 16):
        r.err(where, f"transport.lanes={lanes!r}（1/2/4/8/16）")
    if "dc" in transport and not isinstance(transport["dc"], bool):
        r.err(where, "transport.dc 要係 bool")
    if kind == "i80":
        if lanes not in (8, 16):
            r.err(where, f"I80 lane 要 8 或 16（現在 {lanes!r}）")
        if transport.get("dc") is False:
            r.err(where, "I80 一定有 DC 相位（transport.dc 唔可以 false）")
        if isinstance(transport.get("qspi"), dict):
            r.warn(where, "I80 descriptor 唔需要 transport.qspi（會忽略）")
    qspi = transport.get("qspi")
    if isinstance(qspi, dict):
        for k in ("cmd_opcode", "write_opcode"):
            if k in qspi:
                num(qspi[k], f"{where}.transport.qspi.{k}", r, 0, 0xFF)
    elif lanes and lanes > 1 and kind == "spi" and not transport.get("dc"):
        r.warn(where, "lanes>1 且 dc=false（QSPI）但冇 transport.qspi opcode，用預設 0x02/0x32")

    panel = d.get("panel")
    if not isinstance(panel, dict):
        r.err(where, "缺 panel")
        panel = {}
    w = num(panel.get("width"), where + ".panel.width", r, 1, 4096)
    h = num(panel.get("height"), where + ".panel.height", r, 1, 4096)
    for k in ("x_offset", "y_offset"):
        if k in panel:
            num(panel[k], f"{where}.panel.{k}", r, 0, 1024)
    rot = panel.get("rotation", 0)
    if rot not in (0, 90, 180, 270):
        r.err(where, f"panel.rotation={rot!r}（0/90/180/270）")
    co = panel.get("color_order", "RGB")
    if co not in ("RGB", "BGR"):
        r.err(where, f"panel.color_order={co!r}（RGB/BGR）")
    cf = panel.get("color_format", "RGB565_BE")
    if cf not in COLOR_FORMATS:
        r.err(where, f"panel.color_format={cf!r}（{sorted(COLOR_FORMATS)}）")
    if "invert" in panel and not isinstance(panel["invert"], bool):
        r.err(where, "panel.invert 要係 bool")
    if "backlight_active" in panel and panel["backlight_active"] not in (0, 1):
        r.err(where, "panel.backlight_active 要係 0/1")

    madctl = d.get("madctl")
    if not isinstance(madctl, dict):
        r.err(where, "缺 madctl")
        madctl = {}
    rots = madctl.get("rot")
    if not isinstance(rots, list) or len(rots) != 4:
        r.err(where, "madctl.rot 要係 4 個值")
    else:
        for i, v in enumerate(rots):
            num(v, f"{where}.madctl.rot[{i}]", r, 0, 0xFF)
    num(madctl.get("bgr_bit"), where + ".madctl.bgr_bit", r, 0, 0xFF)

    colmod = d.get("colmod")
    if not isinstance(colmod, dict):
        r.err(where, "缺 colmod")
        colmod = {}
    for k in ("RGB565", "RGB888"):
        num(colmod.get(k), f"{where}.colmod.{k}", r, 0, 0xFF)

    regs: dict[str, int] = {}
    regs_obj = d.get("regs")
    if not isinstance(regs_obj, dict):
        r.err(where, "缺 regs")
        regs_obj = {}
    if len(regs_obj) > REG_MAX:
        r.err(where, f"regs 有 {len(regs_obj)} 項 > {REG_MAX}（NC_PANEL_REG_MAX）")
    for k, v in regs_obj.items():
        if not k or len(k) > REG_NAME_MAX:
            r.err(f"{where}.regs.{k}", f"regs 名長度要 1..{REG_NAME_MAX} 字元"
                                        f"（NC_PANEL_NAME_MAX 12 含 NUL）")
        n = num(v, f"{where}.regs.{k}", r, 0, 0xFF)
        if n is not None:
            regs[k] = n
    for k in REGS_REQUIRED:
        if k not in regs:
            r.err(where, f"regs 缺必要項 {k!r}")

    init = d.get("init")
    if not isinstance(init, list) or not init:
        r.err(where, "init 要係非空 array")
    else:
        if len(init) > INIT_MAX:
            r.err(where, f"init 命令數 {len(init)} > {INIT_MAX}")
        for i, it in enumerate(init):
            w2 = f"{where}.init[{i}]"
            if not isinstance(it, dict):
                r.err(w2, "要係物件")
                continue
            op = it.get("op", "cmd")
            if op not in ("cmd", "variant", "inv", "delay"):
                r.err(w2, f"op={op!r}（cmd/variant/inv/delay）")
                continue
            if op == "cmd":
                check_cmd_list([it], w2, r, regs)
                mode = it.get("mode")
                if mode is not None and mode not in ("madctl", "colmod"):
                    r.err(w2, f"mode={mode!r}（madctl/colmod）")
            elif op == "variant":
                if "delay_ms" in it:
                    r.err(w2, "op=variant 唔可以有 delay_ms（每條命令自己帶）")
            elif op == "inv":
                if "delay_ms" in it:
                    num(it["delay_ms"], w2 + ".delay_ms", r, 0, 5000)
            elif op == "delay":
                if "delay_ms" not in it:
                    r.err(w2, "op=delay 要寫 delay_ms")
                else:
                    num(it["delay_ms"], w2 + ".delay_ms", r, 0, 5000)

    # ── variants：逐層疊加；key 由 "1" 連續，每層 ≤ VARIANT_MAX 條 ──
    variants = d.get("variants", {})
    n_layers = 0
    if not isinstance(variants, dict):
        r.err(where, "variants 要係物件")
        variants = {}
    else:
        for k in variants:
            if k not in VARIANT_KEYS:
                r.err(where, f"variants 未知 key {k!r}（1/2/3）")
        for i in range(1, 4):
            key = str(i)
            if key in variants:
                n_layers = i
            elif any(str(j) in variants for j in range(i + 1, 4)):
                have = sorted(k for k in variants if k in VARIANT_KEYS)
                r.err(where, f'variants key 要由 "1" 連續：缺 "{i}"（現有 {have}）')
                break
        for k in VARIANT_KEYS:
            if k in variants:
                check_cmd_list(variants[k], f"{where}.variants[{k}]", r, regs)

    # panel.init_variant：0..3，而且唔可以超過 descriptor 真正有嘅 variant 層數。
    iv = panel.get("init_variant", 0)
    if not is_int(iv) or not (0 <= iv <= 3):
        r.err(where, f"panel.init_variant={iv!r}（0..3）")
    elif iv > n_layers:
        r.err(where, f"panel.init_variant={iv} 超過 variants 層數 {n_layers}"
                     f"（冇 variants 就只可以 0；可選 0..{n_layers}）")

    disp = d.get("display", {})
    if not isinstance(disp, dict):
        r.err(where, "display 要係物件")
    elif "xy_bytes" in disp and disp["xy_bytes"] not in (1, 2):
        r.err(where, "display.xy_bytes 要係 1 或 2")

    # id 只係畀顯示用（＝檔名）；唔係 descriptor 欄位，亦唔做任何對應檢查。
    return {"id": profile, "profile": profile, "width": w, "height": h}


def check_descriptor(path: Path) -> tuple[dict | None, Issues]:
    """驗單一 descriptor（唔印嘢）；回 (info, Issues)。panel_use／其他工具可 import。"""
    r = Issues()
    return check_file(path, r), r


def _display_path(p: Path) -> str:
    return str(p.relative_to(ROOT)) if p.is_relative_to(ROOT) else str(p)


def _project_seed_dirs() -> list[Path]:
    """所有 project 的 data/tft/（已排序）。"""
    return sorted(p for p in PROJECTS_DIR.glob("*/*/data/tft") if p.is_dir())


def _dir_kind(dirpath: Path) -> str:
    """目錄角色：library（ports/panels）／seed（project data/tft）／custom（--dir 其他）。"""
    resolved = dirpath.resolve()
    if resolved == PANELS_DIR.resolve():
        return "library"
    for seed in _project_seed_dirs():
        if resolved == seed.resolve():
            return "seed"
    return "custom"


def default_dirs() -> list[Path]:
    """預設：ports/panels/ ＋ 所有有 *.json 的 project data/tft/（存在嗰啲）。"""
    dirs = [PANELS_DIR] + _project_seed_dirs()
    return [d for d in dirs if d.is_dir() and any(d.glob("*.json"))]


def run(dirs: Path | list[Path], as_json: bool) -> int:
    if isinstance(dirs, Path):
        dirs = [dirs]
    r = Issues()
    targets: list[tuple[Path, str]] = []
    for dirpath in dirs:
        if not dirpath.is_dir():
            print(f"ERROR 目錄不存在：{_display_path(dirpath)}", file=sys.stderr)
            return 2
        if not sorted(dirpath.glob("*.json")):
            print(f"ERROR {_display_path(dirpath)} 冇 *.json", file=sys.stderr)
            return 2
        targets.append((dirpath, _dir_kind(dirpath)))

    panels = []
    for dirpath, kind in targets:
        # 跨目錄同名合法（型號庫 vs project seed、project seed 之間）；
        # 同一個目錄大小寫唔分嘅同名就唔得（FAT 同名／tft_seed_gen 都會撞）。
        seen: dict[str, str] = {}
        for p in sorted(dirpath.glob("*.json")):
            where = _display_path(p)
            info = check_file(p, r)
            if info is None:
                continue
            key = p.stem.lower()
            if key in seen:
                r.err(where, f"同一個目錄有重複 profile 名：{p.stem}（另一份 {seen[key]}）")
            else:
                seen[key] = where
            panels.append({**info, "dir": _display_path(dirpath), "kind": kind})

    counts: dict[str, int] = {}
    for _dirpath, kind in targets:
        counts[kind] = sum(1 for p in panels if p["kind"] == kind)
    dirs_meta = [{"dir": _display_path(d), "kind": kind,
                  "files": sum(1 for p in panels
                               if p["kind"] == kind and p["dir"] == _display_path(d))}
                 for d, kind in targets]

    if as_json:
        print(json.dumps({
            "outcome": "pass" if not r.errors else "fail",
            "dirs": dirs_meta,
            "panels": panels,
            "errors": r.errors,
            "warnings": r.warnings,
        }, ensure_ascii=False, indent=2))
    else:
        for e in r.errors:
            print(f"ERROR {e}")
        for w in r.warnings:
            print(f"WARN  {w}")
        detail = "、".join(f"{k} {v}" for k, v in counts.items())
        print(f"{'PASS' if not r.errors else 'FAIL'} — {len(panels)} panel(s)"
              f"（{detail}）、{len(r.errors)} error(s)、{len(r.warnings)} warning(s)")
    return 0 if not r.errors else 1


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--dir", default=None,
                    help="只驗一個目錄（預設：ports/panels/＋所有 ports/project/*/*/data/tft/）")
    ap.add_argument("--json", action="store_true")
    ap.add_argument("--check", action="store_true", help="同預設行為（run_all gate 用）")
    args = ap.parse_args(argv)
    if args.dir is not None:
        return run(Path(args.dir), args.json)
    dirs = default_dirs()
    if not dirs:
        print("ERROR 冇任何 descriptor：ports/panels/ 同 ports/project/*/*/data/tft/ 都冇 *.json",
              file=sys.stderr)
        return 2
    return run(dirs, args.json)


if __name__ == "__main__":
    raise SystemExit(main())
