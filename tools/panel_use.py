#!/usr/bin/env python3
"""一鍵切換 TFT 型號（cache 流程）：`ports/panels/<ID>.json` → `/data/tft/<ID>.json` ＋ driver.json TFT → reboot → cache → status display。

為什麼要呢支工具：
    TFT 驅動嘅來源係 FAT `/data/tft/<ID>.json`：boot 時 tft_cache 會打包成
    `/data/cache/tft.ncst`（同其他 cache 一樣入字典／manifest），loader **只讀 cache**；
    所以 cache 有效之後，來源 `<ID>.json` 刪咗都照 boot。firmware 唔內嵌、冇後備。
    `ports/panels/<ID>.json` 係 repo 型號庫：**檔名＝型號 profile＝`TFT.profile`**，冇 `id` 欄位。
    切換型號＝（1）上傳 descriptor 去 `/data/tft/<ID>.json`；（2）改
    `/data/config/driver.json` 的 `TFT` 段；（3）reboot 後核對 `status display`。
    呢支工具一次過做齊，唔使手動改 JSON／記住 FAT 權限流程；只改 FAT config，唔係 OTA。

用法：
    python tools/panel_use.py --list
    python tools/panel_use.py --dry-run --profile ST7789
    python tools/panel_use.py --port <PORT> --profile GC9A01 --addr 0x<CID>
    python tools/panel_use.py --port <PORT> --profile ST7789 --rotation 180 --color-order BGR --invert 1 --variant 0
    python tools/panel_use.py --port <PORT> --profile ST7789 --no-upload --addr 0x<CID>
    python tools/panel_use.py --port <PORT> --profile ST7789 --no-reboot

規則：
    · 來源只有 `ports/panels/<ID>.json`（大小寫不敏感；canonical＝檔名 stem，冇 id 欄位）。
      驗證用 `tools/panel_check.py` 同一套規則。
    · `TFT.profile` 寫 canonical 檔名；`width/height` 用 descriptor `panel`；
      `rotation/color_order/invert/init_variant` 用 descriptor 預設，CLI 有覆寫就用 CLI。
      `enable` 設 1；driver.json 其他 sections 同 TFT 其他 keys（bus／pipeline／brightness／
      `_comment`…）一律保留。
    · FAT 路徑：裝置 `/data/tft/<ID>.json`、`/data/config/driver.json`；NC4 FILE 以 FAT 根
      `/data` 為基準 → `/tft/<ID>.json`、`/config/driver.json`。boot 後 cache 係
      `/data/cache/tft.ncst`（NC4 `/cache/tft.ncst`）。
    · `/data/config/driver.json` 唔存在（或 0 B／壞 JSON／冇 TFT 段）＝error 並提示，
      **唔會**建立新 config、唔會覆寫；`/data/tft/` 會自動 mkdir。
      （流程上 descriptor 可能已經上傳；driver.json 一定唔改，工具會 confirm 已上傳嘅檔再交還 FAT。）
    · FAT 權限：寫入前 claim（`file_mode=1`）；如果 storage 已經係 `mode=app`（例如
      平時 app 模式、USB 冇交 FAT 出去），`claim` 會回 `switch failed` 但寫入唔需要 claim
      → 工具照繼續（真機 2026-12-17 驗證）。做完 reboot 由開機交還，或者 `--no-reboot`
      明確 release（`file_mode=0`）。中途失敗會盡量 confirm 已寫入嘅檔再 release。
    · `--no-upload`：跳過上傳 descriptor（假設 FAT 已有來源檔，例如 project seed／之前上傳，
      或者已有有效 cache）；仍會改 driver.json。
    · `--no-reboot`：寫完＋confirm＋release，唔 reboot、唔核對。
    · 只改 `TFT` 段（profile／尺寸／方向／顏色／invert／variant）；**唔改** `TFT.bus` 同
      `wiring.json`。由 SPI 換 I80／QSPI 型號要自己改 wiring＋`TFT.bus`（工具會喺開機核對報錯）。
    · 開機後核對：`status display` 要 `en=1`、`panel=<ID>`、`src=cache`、`fail=0`。
      STATUS 廣播預設 DROP，所以要 `--addr 0x<CID>` 單播；冇 `--addr` 就照做上傳／reboot，
      但跳過核對（會明文講）。
    · `--list`／`--dry-run` 唔會開 serial，亦唔 require pyserial；真做才 import pyserial。
    · `--settle` 傳畀 `nc4_file.py`（開埠後 settle 秒數）；`nc4.py` 冇呢個旗標。
    · 臨時檔（下載／改寫 driver.json）用系統 temp；寫唔到（受限環境）就 fallback 去
      repo 的 `.devtmp/`（已 gitignore），用完自動清走。

退出碼：0 = 成功；1 = 驗證／裝置／核對失敗；2 = 用法或本地 descriptor 問題。
"""
from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
import uuid
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TOOLS = ROOT / "tools"
NC4_FILE = TOOLS / "nc4_file.py"
NC4 = TOOLS / "nc4.py"

sys.path.insert(0, str(TOOLS))
import panel_check  # noqa: E402

PANELS_DIR = panel_check.PANELS_DIR

EXIT_OK = 0
EXIT_FAIL = 1
EXIT_USAGE = 2

# 裝置 FAT 路徑 ↔ NC4 FILE 路徑（FILE 指令以 FAT 根 /data 為基準）。
FAT_PANEL_DIR = "/data/tft"
FAT_DRIVER = "/data/config/driver.json"
NC4_PANEL_DIR = "/tft"
NC4_DRIVER = "/config/driver.json"

BOOT_TIMEOUT_S = 30.0


class Fail(Exception):
    """帶 exit code 嘅失敗；main 會印清楚訊息再回傳。"""

    def __init__(self, msg: str, code: int = EXIT_FAIL):
        super().__init__(msg)
        self.code = code


def rel_path(p: Path) -> str:
    try:
        return str(p.relative_to(ROOT))
    except ValueError:
        return str(p)


# ─────────────────────────── 本地 descriptor ───────────────────────────

def find_descriptor(profile: str) -> Path:
    """喺 `ports/panels/` 搵 `<profile>.json`（大小寫不敏感；canonical＝檔名 stem）。"""
    if not PANELS_DIR.is_dir():
        raise Fail("目錄唔存在：ports/panels/", EXIT_USAGE)
    q = profile.strip()
    if q.lower().endswith(".json"):
        q = q[:-5]
    if not panel_check.is_profile_name(q):
        raise Fail(
            f"profile {profile!r} 唔合法（檔名只准英數／底線／減號、1.."
            f"{panel_check.PROFILE_MAX} 字元）", EXIT_USAGE)
    files = sorted(PANELS_DIR.glob("*.json"))
    for p in files:
        if p.stem == q:          # 精確大小寫優先（Windows 上 Path.is_file() 唔分大小寫）
            return p
    matches = [p for p in files if p.stem.lower() == q.lower()]
    if len(matches) == 1:
        return matches[0]
    if len(matches) > 1:
        raise Fail(
            f"profile {profile!r} 喺 ports/panels/ 有多過一份（大小寫唔同）："
            + "、".join(p.name for p in matches), EXIT_USAGE)
    raise Fail(
        f"本地搵唔到 profile {profile!r}（ports/panels/ 冇 {q}.json）；"
        "用 `python tools/panel_use.py --list` 睇可用型號", EXIT_USAGE)


def load_checked(path: Path) -> tuple[dict, dict]:
    """用 panel_check 同一套規則驗 descriptor；有 error 就 Fail(1)。"""
    info, r = panel_check.check_descriptor(path)
    for w in r.warnings:
        print(f"WARN  {w}")
    if r.errors:
        for e in r.errors:
            print(f"ERROR {e}", file=sys.stderr)
        raise Fail(f"descriptor 驗證唔過（{len(r.errors)} error）；修正後再試", EXIT_FAIL)
    try:
        doc = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as e:
        raise Fail(f"讀唔到 {rel_path(path)}：{e}", EXIT_FAIL)
    if not isinstance(doc, dict) or not isinstance(info, dict):
        raise Fail(f"{rel_path(path)}：descriptor 唔完整", EXIT_FAIL)
    return doc, info


def variant_layers(doc: dict) -> int:
    """descriptor 有幾層 variants（key 由 "1" 連續）；panel_check 已確保合法。"""
    variants = doc.get("variants")
    n = 0
    if isinstance(variants, dict):
        while n < 3 and str(n + 1) in variants:
            n += 1
    return n


def build_tft_updates(doc: dict, args: argparse.Namespace, canonical: str) -> dict:
    """由 descriptor 預設＋CLI 覆寫砌 driver.json `TFT` 要 merge 嘅欄位。"""
    panel = doc.get("panel") if isinstance(doc.get("panel"), dict) else {}
    layers = variant_layers(doc)

    iv = args.variant if args.variant is not None else panel.get("init_variant", 0)
    if isinstance(iv, bool) or not isinstance(iv, int) or not (0 <= iv <= 3):
        raise Fail(f"init_variant={iv!r} 只可以 0..3", EXIT_USAGE)
    if iv > layers:
        raise Fail(
            f"init_variant={iv} 超過 descriptor {canonical} 的 variants 層數 {layers}"
            f"（可選 0..{layers}）", EXIT_USAGE)

    rotation = args.rotation if args.rotation is not None else panel.get("rotation", 0)
    if rotation not in (0, 90, 180, 270):
        raise Fail(f"rotation={rotation!r} 只可以 0/90/180/270", EXIT_USAGE)
    color_order = (args.color_order if args.color_order is not None
                   else panel.get("color_order", "RGB"))
    if color_order not in ("RGB", "BGR"):
        raise Fail(f"color_order={color_order!r} 只可以 RGB／BGR", EXIT_USAGE)
    invert = (args.invert if args.invert is not None
              else (1 if panel.get("invert") else 0))
    if invert not in (0, 1):
        raise Fail(f"invert={invert!r} 只可以 0／1", EXIT_USAGE)

    width = panel.get("width")
    height = panel.get("height")
    if not isinstance(width, int) or isinstance(width, bool) or width <= 0 \
            or not isinstance(height, int) or isinstance(height, bool) or height <= 0:
        raise Fail("descriptor panel.width/height 唔合法（panel_check 應該已擋）", EXIT_FAIL)

    return {
        "enable": 1,
        "profile": canonical,
        "width": width,
        "height": height,
        "rotation": rotation,
        "color_order": color_order,
        "invert": invert,
        "init_variant": iv,
    }


# ─────────────────────────── --list ───────────────────────────

def list_profiles() -> int:
    if not PANELS_DIR.is_dir():
        print("ERROR 目錄唔存在：ports/panels/", file=sys.stderr)
        return EXIT_USAGE
    files = sorted(PANELS_DIR.glob("*.json"))
    if not files:
        print("ERROR ports/panels/ 冇 *.json", file=sys.stderr)
        return EXIT_USAGE

    rows: list[dict] = []
    errors: list[str] = []
    for p in files:
        try:
            doc = json.loads(p.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError) as e:
            errors.append(f"{rel_path(p)}：讀唔到／唔係合法 JSON：{e}")
            rows.append({"id": p.stem, "size": "?", "desc": f"（壞檔：{e}）"})
            continue
        if not isinstance(doc, dict):
            errors.append(f"{rel_path(p)}：頂層要係物件")
            rows.append({"id": p.stem, "size": "?", "desc": "（壞檔：頂層唔係物件）"})
            continue
        panel = doc.get("panel") if isinstance(doc.get("panel"), dict) else {}
        w, h = panel.get("width"), panel.get("height")
        size = f"{w}x{h}" if isinstance(w, int) and isinstance(h, int) else "?"
        desc = " ".join(str(doc.get("desc", "")).split())
        rows.append({"id": p.stem, "size": size, "desc": desc})

    print(f"{'ID':<14} {'尺寸':<10} desc")
    print("-" * 72)
    for r in rows:
        print(f"{r['id']:<14} {r['size']:<10} {r['desc']}")

    if errors:
        for e in errors:
            print(f"ERROR {e}", file=sys.stderr)
        print(f"FAIL — 列出 {len(rows)} 個 descriptor，但 {len(errors)} 個問題", file=sys.stderr)
        return EXIT_FAIL
    print(f"\n{len(rows)} 個型號（ports/panels/）；"
          "切換：`--profile <ID>`（先 `--dry-run` 睇會改乜）")
    return EXIT_OK


# ─────────────────────────── 子程序 ───────────────────────────

def ensure_serial() -> None:
    """真做先 require pyserial；--list／--dry-run 唔會行到呢度。"""
    try:
        import serial  # noqa: F401
    except ImportError:
        raise Fail("要用 pyserial（pip install pyserial）；--list／--dry-run 唔需要", EXIT_FAIL)


def _nc4_file_cmd(args: argparse.Namespace, *extra: str) -> list[str]:
    cmd = [sys.executable, str(NC4_FILE), "--port", str(args.port)]
    if args.settle is not None:
        cmd += ["--settle", f"{args.settle:g}"]
    if args.addr is not None:
        cmd += ["--addr", hex(args.addr)]
    cmd += list(extra)
    return cmd


def _nc4_cmd(args: argparse.Namespace, *extra: str) -> list[str]:
    cmd = [sys.executable, str(NC4), "--port", str(args.port)]
    if args.addr is not None:
        cmd += ["--addr", hex(args.addr)]
    cmd += list(extra)
    return cmd


def _spawn(cmd: list[str], label: str = "指令", timeout: float = 120.0):
    try:
        return subprocess.run(cmd, capture_output=True, text=True, errors="replace",
                              timeout=timeout)
    except subprocess.TimeoutExpired:
        raise Fail(f"{label} 逾時（>{timeout:.0f}s）", EXIT_FAIL)
    except OSError as e:
        raise Fail(f"{label} 執行失敗：{e}", EXIT_FAIL)


def _make_workdir() -> Path:
    """整一個臨時工作目錄（放 driver.json 下載／改寫）。

    唔用 tempfile.mkdtemp：有啲受限環境（例如沙箱）mkdir 出嚟嘅目錄會冇寫入權；
    呢度用普通 mkdir，系統 temp 寫唔到就 fallback 去 repo 的 `.devtmp/`（已 gitignore）。
    """
    name = f"panel_use_{os.getpid()}_{uuid.uuid4().hex[:8]}"
    for base in (Path(tempfile.gettempdir()), ROOT / ".devtmp"):
        d = base / name
        try:
            d.mkdir(parents=True, exist_ok=True)
            probe = d / ".write_test"
            probe.write_text("x", encoding="utf-8")
            probe.unlink()
            return d
        except OSError:
            shutil.rmtree(d, ignore_errors=True)
            continue
    raise Fail("建立臨時目錄失敗：系統 temp 同 .devtmp/ 都寫唔到", EXIT_FAIL)


def _show(p) -> None:
    for line in (p.stdout or "").rstrip().splitlines():
        print("  " + line)
    for line in (p.stderr or "").rstrip().splitlines():
        print("  " + line, file=sys.stderr)


def _must(label: str, cmd: list[str], timeout: float = 120.0):
    print(f"→ {label}")
    p = _spawn(cmd, label=label, timeout=timeout)
    _show(p)
    if p.returncode != 0:
        raise Fail(f"{label} 失敗（exit {p.returncode}）", EXIT_FAIL)
    return p


def _claim_fat(args: argparse.Namespace) -> None:
    """claim FAT（file_mode=1）；已經係 mode=app 時 claim 會 switch failed，但寫入照得。

    2026-12-17 真機 CP-F 實測：storage.mode=app 時 `nc4_file.py claim` 回
    `file_mode=1 mode=app (switch failed)`（exit 1），但 file put／delete 正常。
    呢個唔係錯誤，只係 FAT 已經由裝置接管；照繼續，唔好叫用家再 claim。
    """
    print("→ claim FAT（file_mode=1；寫入前接管）")
    p = _spawn(_nc4_file_cmd(args, "claim"), label="claim FAT", timeout=60.0)
    _show(p)
    if p.returncode == 0:
        return
    out = (p.stdout or "") + "\n" + (p.stderr or "")
    if "mode=app" in out:
        print("  FAT 已經係 app 模式（mode=app；switch failed 係正常）→ 寫入唔需要 claim，照繼續")
        return
    raise Fail("claim FAT（file_mode=1；寫入前接管）失敗（exit %d）" % p.returncode,
               EXIT_FAIL)


# ─────────────────────────── 開機後核對 ───────────────────────────

def wait_status_display(args: argparse.Namespace) -> tuple[dict | None, str]:
    """reboot 後 poll `status display` 直到收到 display 段（或逾時）。"""
    t0 = time.time()
    time.sleep(2.0)          # 先畀板起機＋USB 重新列舉
    last = "未有回覆"
    while time.time() - t0 < BOOT_TIMEOUT_S:
        try:
            p = _spawn(_nc4_cmd(args, "status", "display"), label="status display", timeout=15.0)
        except Fail as e:
            last = str(e)
        else:
            if p.returncode == 0:
                try:
                    obj = json.loads(p.stdout)
                except json.JSONDecodeError:
                    last = "status 回覆唔係 JSON"
                else:
                    disp = obj.get("display") if isinstance(obj, dict) else None
                    if isinstance(disp, dict):
                        return disp, ""
                    last = "status 冇 display 段（image 可能唔係 display project？）"
            else:
                lines = ((p.stderr or "") + (p.stdout or "")).strip().splitlines()
                last = lines[-1] if lines else f"exit {p.returncode}"
        print(f"  等起機… {time.time() - t0:.1f}s（{last}）")
        time.sleep(1.0)
    return None, last


def verify_display(disp: dict, canonical: str) -> tuple[list[str], str]:
    problems: list[str] = []
    en = disp.get("en")
    if en not in (1, True):
        problems.append(f"en={en!r}（預期 1）")
    panel = disp.get("panel")
    if not isinstance(panel, str) or panel.lower() != canonical.lower():
        problems.append(f"panel={panel!r}（預期 {canonical}）")
    fail = disp.get("fail")
    if fail != 0:
        problems.append(f"fail={fail!r}（預期 0）")
    src = disp.get("src")
    if src != "cache":
        problems.append(f"src={src!r}（預期 cache；boot 要成功打包 /data/cache/tft.ncst）")
    extra = "、".join(f"{k}={disp[k]}" for k in ("w", "h", "rot", "fmt", "madctl")
                     if k in disp)
    return problems, extra


# ─────────────────────────── --dry-run ───────────────────────────

def _print_updates(updates: dict) -> None:
    for line in json.dumps(updates, ensure_ascii=False, indent=2).splitlines():
        print("    " + line)


def do_dry_run(args: argparse.Namespace, src_path: Path, canonical: str,
               updates: dict, remote_panel: str) -> int:
    print("DRY-RUN：唔開 serial、唔讀寫裝置；下面係真做時會上傳／改動嘅嘢。")
    print(f"本地 descriptor：{rel_path(src_path)}（profile={canonical}；repo 型號庫）")
    if args.no_upload:
        print(f"  → 跳過上傳 descriptor（--no-upload）；裝置 FAT {FAT_PANEL_DIR}/{canonical}.json 不變")
        print("    前提：FAT 已有該來源檔（例如 project seed／之前上傳）或有效 cache "
              "/data/cache/tft.ncst；否則 reboot 後 panel 唔存在。")
    else:
        print(f"  → 會上傳：{rel_path(src_path)} → {FAT_PANEL_DIR}/{canonical}.json"
              f"（NC4 FILE {remote_panel}）")
        print("    上傳後 boot 會打包 /data/cache/tft.ncst；status display 預期 src=cache。")
    print("  cache：/data/cache/tft.ncst（NC4 /cache/tft.ncst；boot 打包，loader 只讀 cache）")
    print(f"driver.json：{FAT_DRIVER}（NC4 FILE {NC4_DRIVER}）")
    print("  保留其他 sections 同 TFT 其他 keys（例如 bus／pipeline／brightness／_comment）；"
          "只 merge／覆寫：")
    _print_updates(updates)

    steps = ["claim FAT（file_mode=1）"]
    if not args.no_upload:
        steps += [f"mkdir {FAT_PANEL_DIR}",
                  f"put descriptor → {FAT_PANEL_DIR}/{canonical}.json"]
    steps += [f"讀 {FAT_DRIVER}（唔存在／壞 JSON／冇 TFT 段＝error，唔會新建）",
              f"put driver.json → {FAT_DRIVER}",
              "confirm 上傳咗嘅檔（清 .bak）"]
    if args.no_reboot:
        steps += ["release FAT（file_mode=0）；唔 reboot（cache 仍未 rebuild，下次 reboot 先更新）"]
    else:
        steps += ["reboot → 等起機（boot 由來源打包 /data/cache/tft.ncst）"]
        if args.addr is not None:
            steps += [f"status display（單播 --addr {hex(args.addr)}）核對 en/panel/src=cache/fail"]
        else:
            steps += ["（冇 --addr：STATUS 廣播預設 DROP，會跳過 status display 核對）"]
    print("預定流程（真做）：")
    for i, s in enumerate(steps, 1):
        print(f"  {i}. {s}")

    flag = [f"--profile {canonical}"]
    if args.rotation is not None:
        flag.append(f"--rotation {args.rotation}")
    if args.color_order is not None:
        flag.append(f"--color-order {args.color_order}")
    if args.invert is not None:
        flag.append(f"--invert {args.invert}")
    if args.variant is not None:
        flag.append(f"--variant {args.variant}")
    if args.addr is not None:
        flag.append(f"--addr {hex(args.addr)}")
    if args.no_upload:
        flag.append("--no-upload")
    if args.no_reboot:
        flag.append("--no-reboot")
    print("真做（拎走 --dry-run）：python tools/panel_use.py --port <PORT> " + " ".join(flag))
    return EXIT_OK


# ─────────────────────────── 真做 ───────────────────────────

def do_real(args: argparse.Namespace, src_path: Path, canonical: str,
            updates: dict, remote_panel: str) -> int:
    ensure_serial()
    t0 = time.time()
    claimed = False
    rebooted = False
    put_done: list[str] = []
    confirmed: set[str] = set()
    workdir: Path | None = None
    try:
        workdir = _make_workdir()
        driver_read = workdir / "driver.json"
        driver_new = workdir / "driver.new.json"

        print(f"開始切換 TFT：{canonical}（來源：{rel_path(src_path)}）")
        print(f"  裝置 FAT：{FAT_PANEL_DIR}/{canonical}.json、{FAT_DRIVER}")
        print(f"  NC4 FILE：{remote_panel}、{NC4_DRIVER}")
        print("  boot 後 cache：/data/cache/tft.ncst（NC4 /cache/tft.ncst；loader 只讀 cache）")
        if args.addr is None:
            print("  WARN 冇 --addr：FILE 指令用廣播；STATUS 廣播預設 DROP，開機後唔會自動核對")

        _claim_fat(args)
        claimed = True

        # 上傳 descriptor（--no-upload 就跳過）；driver.json 之後才讀／改。
        panel_uploaded_note = ""
        if args.no_upload:
            print("→ 跳過上傳 descriptor（--no-upload）")
            print(f"  假設 FAT {FAT_PANEL_DIR}/{canonical}.json 已有來源檔"
                  "（project seed／之前上傳），或者已有有效 cache（/data/cache/tft.ncst）；"
                  "如果兩樣都冇，reboot 後 panel 唔存在")
        else:
            _must(f"建目錄 {FAT_PANEL_DIR}（NC4 {NC4_PANEL_DIR}）",
                  _nc4_file_cmd(args, "mkdir", NC4_PANEL_DIR))
            _must(f"上傳 {rel_path(src_path)} → {FAT_PANEL_DIR}/{canonical}.json",
                  _nc4_file_cmd(args, "put", str(src_path), remote_panel))
            put_done.append(remote_panel)
            panel_uploaded_note = (
                f"（{FAT_PANEL_DIR}/{canonical}.json 已上傳，但 driver.json 未改；"
                "修正 driver.json 後再跑一次即可）")

        # 讀 driver.json 並驗清楚，才改寫（driver.json 唔存在／壞／冇 TFT 段＝停）。
        print(f"→ 讀 {FAT_DRIVER}（NC4 {NC4_DRIVER}）")
        p = _spawn(_nc4_file_cmd(args, "get", NC4_DRIVER, str(driver_read)), label="讀 driver.json")
        _show(p)
        if p.returncode != 0 or not driver_read.is_file():
            raise Fail(
                f"讀唔到 {FAT_DRIVER}；唔會建立或覆寫 config。請先確認裝置 FAT 有 driver.json"
                f"（可用 `tools/nc4_file.py --port <PORT> get {NC4_DRIVER} <local>` 測試）"
                f"{panel_uploaded_note}", EXIT_FAIL)
        raw = driver_read.read_bytes()
        if len(raw) == 0:
            raise Fail(
                f"{FAT_DRIVER} 唔存在（FILE_READ 對唔存在檔案會回空，下載到 0 B）。"
                "唔會亂覆蓋成個 config；請先確認 FAT 有呢個檔，或由 project 的 "
                f"data/config/driver.json 重新部署。{panel_uploaded_note}", EXIT_FAIL)
        try:
            driver = json.loads(raw.decode("utf-8"))
        except (UnicodeDecodeError, json.JSONDecodeError) as e:
            raise Fail(f"{FAT_DRIVER} 唔係合法 JSON（{e}）；拒絕改寫，原檔未動"
                       f"{panel_uploaded_note}", EXIT_FAIL)
        if not isinstance(driver, dict):
            raise Fail(f"{FAT_DRIVER} 頂層唔係物件；拒絕改寫，原檔未動"
                       f"{panel_uploaded_note}", EXIT_FAIL)
        tft = driver.get("TFT")
        if not isinstance(tft, dict):
            raise Fail(
                f"{FAT_DRIVER} 冇 TFT 段（唔知 bus／原有設定）；呢個工具只改 TFT 段，"
                "唔會由零建立。請先加 TFT 段（參考 ports/hardware/<chip>/<board>/driver.json）。"
                f"原檔未改。{panel_uploaded_note}", EXIT_FAIL)
        if "bus" not in tft:
            print('  WARN TFT 段冇 bus；呢個工具唔會補（要喺 driver.json 寫 '
                  '{"type":"spi"|"i80","index":N}），firmware 可能 init 唔到',
                  file=sys.stderr)

        merged = dict(driver)
        merged_tft = dict(tft)
        merged_tft.update(updates)
        merged["TFT"] = merged_tft
        kept = [k for k in tft if k not in updates]

        print("→ TFT 段會改成：")
        _print_updates(updates)
        if kept:
            print("  保留 TFT 其他 keys：" + "、".join(kept))
        for k, v in updates.items():
            if k in tft and tft[k] != v:
                print(f"    {k}: {tft[k]!r} → {v!r}")
        try:
            driver_new.write_text(json.dumps(merged, ensure_ascii=False, indent=2) + "\n",
                                  encoding="utf-8")
        except OSError as e:
            raise Fail(f"寫唔到臨時檔：{e}", EXIT_FAIL)

        _must(f"寫回 {FAT_DRIVER}", _nc4_file_cmd(args, "put", str(driver_new), NC4_DRIVER))
        put_done.append(NC4_DRIVER)

        for rp, fat in ((remote_panel, f"{FAT_PANEL_DIR}/{canonical}.json"),
                        (NC4_DRIVER, FAT_DRIVER)):
            if rp in put_done:
                _must(f"confirm {fat}（清 .bak）", _nc4_file_cmd(args, "confirm", rp))
                confirmed.add(rp)

        if args.no_reboot:
            print("→ release FAT（file_mode=0；--no-reboot）")
            p = _spawn(_nc4_file_cmd(args, "release"), label="release FAT", timeout=30.0)
            _show(p)
            if p.returncode != 0:
                raise Fail("release FAT 失敗（file_mode 可能仍係 1）；請用 "
                           "`tools/nc4_file.py --port <PORT> release` 再試，否則主機見唔到碟",
                           EXIT_FAIL)
            claimed = False
            print(f"PASS — 已寫入 {FAT_DRIVER}（＋"
                  f"{'冇上傳 descriptor' if args.no_upload else f'{FAT_PANEL_DIR}/{canonical}.json'}）；"
                  "未 reboot（--no-reboot）。")
            print(f"  下一步：自行 reboot 後用 `tools/nc4.py --port <PORT> --addr 0x<CID> "
                  f"status display` 核對 en=1、panel={canonical}、src=cache、fail=0。")
            return EXIT_OK

        print("→ reboot（等起機；boot 會由來源打包 /data/cache/tft.ncst）")
        p = _spawn(_nc4_cmd(args, "reboot"), label="reboot", timeout=30.0)
        _show(p)
        if p.returncode != 0:
            raise Fail("REBOOT 指令送唔出（板未連／埠唔啱？）；FAT 已寫入，未 reboot", EXIT_FAIL)
        rebooted = True

        if args.addr is None:
            print("WARN 冇提供 --addr：STATUS 廣播預設 DROP → 跳過開機後 status display 核對。")
            print(f"  切換已寫入並已送 reboot；請自行用 `tools/nc4.py --port <PORT> --addr 0x<CID> "
                  f"status display` 核對 en=1、panel={canonical}、"
                  "src=cache、fail=0。")
            return EXIT_OK

        print("→ 等起機 ＋ status display 核對")
        disp, err = wait_status_display(args)
        if disp is None:
            raise Fail(
                f"reboot 後 {BOOT_TIMEOUT_S:.0f}s 內收唔到 status display（最後：{err}）。"
                "可能 USB 重新列舉後埠名變咗／--addr 唔啱（STATUS 要單播）／板未起。"
                "FAT 已寫入；請手動 `tools/nc4.py --port <PORT> --addr 0x<CID> status display` "
                "核對。", EXIT_FAIL)

        problems, extra = verify_display(disp, canonical)
        print("  status display：" + json.dumps(disp, ensure_ascii=False))
        if extra:
            print("  " + extra)
        if problems:
            for m in problems:
                print(f"  FAIL：{m}", file=sys.stderr)
            if disp.get("src") != "cache":
                print("  提示：cache 流程之下 src 應該係 cache（boot 打包 /data/cache/tft.ncst）；"
                      "如果係 fat／其他值，image 可能係舊 build，或 cache 打包失敗（睇開機 log）。",
                      file=sys.stderr)
            if disp.get("en") != 1:
                print("  提示：en=0 → 檢查 wiring.TFT.enable／driver.json TFT.enable／"
                      "tasks.json 有冇 display 任務。", file=sys.stderr)
            if args.no_upload and (disp.get("panel") != canonical or disp.get("en") != 1):
                print(f"  提示：--no-upload 假設 FAT {FAT_PANEL_DIR}/{canonical}.json 已存在"
                      "（project seed／之前上傳）或已有有效 cache；如果兩樣都冇，panel 唔存在。",
                      file=sys.stderr)
            raise Fail("status display 核對唔過", EXIT_FAIL)

        print(f"核對結果：PASS（en={disp.get('en')}、panel={disp.get('panel')}、"
              f"src={disp.get('src')}、fail={disp.get('fail')}；耗時 {time.time() - t0:.1f}s）")
        return EXIT_OK
    finally:
        if workdir is not None:
            shutil.rmtree(workdir, ignore_errors=True)
        if claimed and not rebooted:
            # 失敗（或 --no-reboot 嘅 release 失敗）：清好已寫入嘅檔（confirm 清 .bak），再交還 FAT。
            try:
                for rp in put_done:
                    if rp not in confirmed:
                        print(f"→ cleanup：confirm {rp}")
                        p = _spawn(_nc4_file_cmd(args, "confirm", rp),
                                   label="cleanup confirm", timeout=30.0)
                        if p.returncode != 0:
                            print(f"  WARN cleanup confirm {rp} 失敗", file=sys.stderr)
                print("→ cleanup：release FAT（file_mode=0）")
                p = _spawn(_nc4_file_cmd(args, "release"), label="cleanup release", timeout=30.0)
                _show(p)
                if p.returncode != 0:
                    print("  WARN cleanup release 失敗；裝置可能仍係 file_mode=1（主機見唔到碟）"
                          "——用 `tools/nc4_file.py --port <PORT> release` 再試", file=sys.stderr)
                else:
                    print("  已交還 FAT（file_mode=0）")
            except Fail as e:
                print(f"  WARN cleanup 出錯：{e}", file=sys.stderr)

# ─────────────────────────── CLI ───────────────────────────

def build_parser() -> argparse.ArgumentParser:
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--list", action="store_true",
                    help="列 ports/panels/ 型號（唔使板、唔使 pyserial）")
    ap.add_argument("--port", help="序列埠（例 COM5／/dev/cu.usbmodem*）；--list／--dry-run 可省")
    ap.add_argument("--profile", metavar="ID",
                    help="型號 profile＝ports/panels/<ID>.json 檔名（大小寫不敏感；可寫 ID 或 ID.json；冇 id 欄位）")
    ap.add_argument("--rotation", type=int, choices=[0, 90, 180, 270],
                    help="覆寫 descriptor panel.rotation（預設用 descriptor）")
    ap.add_argument("--color-order", choices=["RGB", "BGR"],
                    help="覆寫 descriptor panel.color_order（預設用 descriptor）")
    ap.add_argument("--invert", type=int, choices=[0, 1],
                    help="覆寫 descriptor panel.invert（0/1；預設用 descriptor）")
    ap.add_argument("--variant", type=int, metavar="N",
                    help="init_variant 0..3；上限＝descriptor variants 層數（預設用 descriptor）")
    ap.add_argument("--addr", type=lambda v: int(v, 0), default=None, metavar="0xCID",
                    help="目標位址（STATUS 單播；FILE 指令亦用；預設廣播）")
    ap.add_argument("--no-upload", action="store_true",
                    help="跳過上傳 descriptor（FAT 已有來源檔或有效 cache）；仍會改 driver.json")
    ap.add_argument("--no-reboot", action="store_true",
                    help="寫完 confirm＋release FAT（file_mode=0），唔 reboot")
    ap.add_argument("--dry-run", action="store_true",
                    help="只印會上傳乜／TFT 會改成點；唔開 serial")
    ap.add_argument("--settle", type=float, default=2.5, metavar="S",
                    help="開埠後等裝置 settle 秒數（傳畀 nc4_file；預設 2.5）")
    return ap


def main(argv: list[str] | None = None) -> int:
    ap = build_parser()
    args = ap.parse_args(argv)

    if args.list:
        return list_profiles()
    if not args.profile:
        ap.error("要 --profile <ID>（或用 --list 睇型號）")
    if not args.dry_run and not args.port:
        ap.error("真做要 --port <PORT>；只係想睇會改乜就用 --dry-run")
    if args.addr is not None and not (0 <= args.addr <= 0xFFFF):
        ap.error("--addr 要 0..0xFFFF（例 0x9830）")
    if args.settle < 0:
        ap.error("--settle 要 >= 0")

    try:
        src_path = find_descriptor(args.profile)
        doc, _info = load_checked(src_path)
        canonical = src_path.stem
        updates = build_tft_updates(doc, args, canonical)
        remote_panel = f"{NC4_PANEL_DIR}/{canonical}.json"
        if args.dry_run:
            return do_dry_run(args, src_path, canonical, updates, remote_panel)
        return do_real(args, src_path, canonical, updates, remote_panel)
    except Fail as e:
        print(f"FAIL：{e}", file=sys.stderr)
        return e.code


if __name__ == "__main__":
    for _stream in (sys.stdout, sys.stderr):
        if hasattr(_stream, "reconfigure"):
            _stream.reconfigure(errors="replace")
    raise SystemExit(main())
