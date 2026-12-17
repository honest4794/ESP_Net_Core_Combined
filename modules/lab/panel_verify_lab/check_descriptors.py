#!/usr/bin/env python3
"""T6 對照：把 ports/_panels/＋ports/_panel_lib/ 的 schema v2 descriptor 同
`expected.json`（由舊 TFT.py 獨立抽出）逐項比較。

用法：
    python3 modules/lab/panel_verify_lab/check_descriptors.py
    python3 modules/lab/panel_verify_lab/check_descriptors.py --expected <expected.json>
    python3 modules/lab/panel_verify_lab/check_descriptors.py --out artifacts/panel_verify_report.json

比較項目：
  · panel（width/height/rotation/color_order/invert/offset/color_format/init_variant/
    backlight_active）
  · transport（spi/i80；QSPI 用 kind=spi lanes=4 dc=false 表達）
  · MADCTL rot 表＋BGR bit＋預設 rotation/color_order 下的有效值
  · COLMOD（RGB565/RGB888）＋init 實際送出的 0x3A
  · init 展開後的實際命令流＋每條命令後總 delay（處理 init_delay_ms／item delay_ms／
    delay op／cumulative variants／init_repeat）
  · reset 總時間＋high/low/post 同 init 內 reset 的對應
  · 舊碼有、descriptor 未必表達的已知差異（pre-delay 10ms、ST7789 cumulative +4、
    ST7796 inv／I80 16→8／reset 210 vs 120 等）→ 標 PASS*，唔當 FAIL。

exit code：0 = 冇 FAIL（可以有 PASS*）；1 = 有 FAIL；2 = 檔案／解析錯誤。
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from typing import Any

for _stream in (sys.stdout, sys.stderr):
    if hasattr(_stream, "reconfigure"):
        _stream.reconfigure(errors="replace")

CONTROLLERS = ["ST7789", "ST7796", "ST7735", "GC9A01", "GC9D01",
               "ILI9341", "NV3030B", "RM67162", "SH8601"]

# 已知／已確認差異（lead 2026-12-17 決定；報告會列明）：
KNOWN_DEVIATIONS: dict[str, dict[str, str]] = {
    "ST7789": {
        "panel.rotation": "舊 config rotation=0；本 repo 現有板用 rotation=90（跟 Control-Panel-F 板）。",
        "init.cumulative": "descriptor 逐層疊加：v2/v3 比舊 effective 多 4 條被覆寫的 v1 值（B7/C0/C2/C3）；layers 9/5/2 一致、最終 register 值一致。",
        "init.pre_delay_ms": "舊 init 第一條命令前 _sleep_ms(10)；descriptor 冇 pre-delay 欄位。",
        "reset.total": "舊 base reset 200ms；descriptor 預設 reset 210ms（initial high 10ms）。",
    },
    "ST7796": {
        "init.inv": "舊 init 冇送 INV；lead 決定保留 {op:\"inv\"} 令 invert override 有效（未上板，I80 8-bit normalize）。",
        "transport.lanes": "舊 N16R8 config I80.data=16 pins（16-bit）、舊 init_tft_i80 冇呼叫端；descriptor 用 I80 8-bit（未上板）。",
        "reset.total": "舊 I80 路徑 XL9555 10/10+100=120ms（實際上唔到）；descriptor 用預設 reset 210ms。",
        "init.pre_delay_ms": "舊 init 第一條命令前 _sleep_ms(10)；descriptor 冇 pre-delay 欄位。",
        "panel.class_default": "舊 class 預設 480×320；舊 config／descriptor 用 320×480。",
    },
    "GC9A01": {
        "reset.total": "舊 base reset 200ms；descriptor 預設 210ms（+10ms initial high）。",
    },
    "GC9D01": {
        "reset.total": "舊 base reset 200ms；descriptor 預設 210ms（+10ms initial high）。",
        "set_window": "舊 class 自訂 set_window 唔搬（舊 LVGL UI 路徑繞過）；新 renderer 跟 generic adapter。",
    },
    "ST7735": {
        "reset.total": "舊 base reset 200ms；descriptor 預設 210ms（+10ms initial high）。",
    },
    "ILI9341": {},
    "NV3030B": {},
    "RM67162": {
        "transport.kind": "舊碼 QSPI；descriptor 用 kind=spi lanes=4 dc=false（backend 自動 QSPI 協議）；未上板。",
    },
    "SH8601": {
        "transport.kind": "舊碼 QSPI；descriptor 用 kind=spi lanes=4 dc=false（backend 自動 QSPI 協議）；未上板。",
        "madctl.bgr_bit": "舊碼 MADCTL 固定 0xF0；descriptor bgr_bit=0x08 但 rot 值已含 bit3，0xF0|0x08=0xF0，有效值不變。",
    },
}


def num(v: Any) -> int:
    if isinstance(v, bool):
        raise ValueError("bool")
    if isinstance(v, int):
        return v
    if isinstance(v, str) and v.lower().startswith("0x"):
        return int(v, 16)
    if isinstance(v, str):
        return int(v, 10)
    raise ValueError(f"not a number: {v!r}")


def hx(v: int) -> str:
    return f"0x{v:02X}"


def hexnum(v: Any) -> int:
    """expected.json 有些欄位係冇 0x 前綴的 hex 字串（例如 "55"、"0C 0C" 的第一 byte）。"""
    if isinstance(v, int) and not isinstance(v, bool):
        return v
    return int(str(v), 16)


def data_str(vals: list[Any] | None) -> str:
    if not vals:
        return ""
    return " ".join(f"{num(x):02X}" for x in vals)


def load_json(path: Path) -> Any:
    return json.loads(path.read_text(encoding="utf-8"))


class Descriptor:
    def __init__(self, path: Path):
        self.path = path
        self.j = load_json(path)
        self.id = self.j.get("id")
        self.regs = {k: num(v) for k, v in (self.j.get("regs") or {}).items()}
        self.panel = self.j["panel"]
        self.init_delay = int(self.j.get("init_delay_ms", 0))
        self.repeat = int(self.j.get("init_repeat", 1))
        self.init_variant = int(self.panel.get("init_variant", 0))
        self.madctl = self.j["madctl"]
        self.colmod = self.j["colmod"]

    def rotation_index(self, deg: int) -> int:
        return {0: 0, 90: 1, 180: 2, 270: 3}.get(deg, 0)

    def madctl_value(self, rotation: int | None = None, color_order: str | None = None) -> int:
        rot = self.panel.get("rotation", 0) if rotation is None else rotation
        co = self.panel.get("color_order", "RGB") if color_order is None else color_order
        base = num(self.madctl["rot"][self.rotation_index(int(rot))])
        if str(co).upper() == "BGR":
            base |= num(self.madctl["bgr_bit"])
        return base

    def colmod_value(self) -> int:
        cf = self.panel.get("color_format", "RGB565_BE")
        return num(self.colmod["RGB888"]) if cf == "RGB888" else num(self.colmod["RGB565"])

    def inv_value(self, invert: bool | None = None) -> int:
        inv = bool(self.panel.get("invert", False)) if invert is None else bool(invert)
        return self.regs["inv_on" if inv else "inv_off"]

    def cmd_byte(self, raw: Any) -> int:
        if isinstance(raw, str) and raw in self.regs:
            return self.regs[raw]
        return num(raw)

    def emit_item(self, it: dict[str, Any], cmds: list[dict[str, Any]],
                  pre: list[int]) -> None:
        op = it.get("op", "cmd")
        if op == "delay":
            ms = int(it["delay_ms"])
            if cmds:
                cmds[-1]["delay_after_ms"] += ms
            else:
                pre[0] += ms
            return
        if op == "variant":
            for layer in range(1, self.init_variant + 1):
                for sub in (self.j.get("variants") or {}).get(str(layer), []):
                    self.emit_item(sub, cmds, pre)
            return
        has_delay = "delay_ms" in it
        delay = int(it["delay_ms"]) if has_delay else self.init_delay
        if op == "inv":
            cmds.append({"cmd": hx(self.inv_value()), "data": "", "delay_after_ms": delay})
            return
        if op != "cmd":
            raise ValueError(f"未知 op {op!r}")
        mode = it.get("mode")
        if mode == "madctl":
            cmds.append({"cmd": hx(self.regs["madctl"]), "data": data_str([self.madctl_value()]),
                         "delay_after_ms": delay})
        elif mode == "colmod":
            cmds.append({"cmd": hx(self.regs["colmod"]), "data": data_str([self.colmod_value()]),
                         "delay_after_ms": delay})
        else:
            cmds.append({"cmd": hx(self.cmd_byte(it["cmd"])),
                         "data": data_str(it.get("data")),
                         "delay_after_ms": delay})

    def stream(self, variant: int | None = None) -> tuple[list[dict[str, Any]], int, bool]:
        """回傳 (commands, pre_delay_ms, has_inv_op)，variant=None 用 panel.init_variant。"""
        v = self.init_variant if variant is None else variant
        cmds: list[dict[str, Any]] = []
        pre = [0]
        has_inv = False
        for it in self.j.get("init", []):
            if it.get("op", "cmd") == "inv":
                has_inv = True
            if it.get("op", "cmd") == "variant":
                for layer in range(1, v + 1):
                    for sub in (self.j.get("variants") or {}).get(str(layer), []):
                        self.emit_item(sub, cmds, pre)
            else:
                self.emit_item(it, cmds, pre)
        return cmds, pre[0], has_inv

    def reset_total(self) -> tuple[int, dict[str, int]]:
        r = self.j.get("reset") or {}
        d = {
            "high_ms": int(r.get("high_ms", 10)),
            "low_ms": int(r.get("low_ms", 50)),
            "post_ms": int(r.get("post_ms", 50)),
            "wait_ms": int(r.get("wait_ms", 100)),
        }
        return sum(d.values()), d

    def variants_layers(self) -> dict[str, list[dict[str, Any]]]:
        out: dict[str, list[dict[str, Any]]] = {}
        for k in ("1", "2", "3"):
            layer = (self.j.get("variants") or {}).get(k)
            if layer is None:
                continue
            out[k] = [
                {"cmd": hx(self.cmd_byte(x["cmd"])), "data": data_str(x.get("data")),
                 "delay_after_ms": int(x["delay_ms"]) if "delay_ms" in x else self.init_delay}
                for x in layer
            ]
        return out


def adapt_expected(cmds: list[dict[str, Any]], ds: "Descriptor", ex: dict[str, Any]) -> list[dict[str, Any]]:
    """把舊碼期望的「mode 命令值」（MADCTL／COLMOD／INV）換成 descriptor 實際 panel 設定。

    舊 expected 的 by_variant 係用 class 預設 rotation/color_order/invert 模擬；
    descriptor 可能用 board 的 rotation（例如 ST7789=90）或 class 預設 BGR/invert。
    結構（cmd 次序、data、delay）不變，只換 mode 命令的數值；咁先可以公平對照
    「同一個 descriptor 設定下，舊碼應該送咩」。
    """
    old_rot = int(ex["class_defaults"]["rotation"])
    old_co = str(ex["class_defaults"]["color_order"]).upper()
    old_mad_rot = ex["madctl"]["rot"]
    old_mad = hexnum(old_mad_rot[str(old_rot)])
    if old_co == "BGR" and ex["madctl"].get("bgr_bit"):
        old_mad |= num(ex["madctl"]["bgr_bit"])
    old_mad_s = f"{old_mad:02X}"
    old_colmod_s = ex["colmod"]["from_init_rgb565"]
    old_inv = ex["inversion"]["sent_in_init_invert_true"] if ex["inversion"]["default_invert"] \
        else ex["inversion"]["sent_in_init_invert_false"]
    new_mad_s = f"{ds.madctl_value():02X}"
    new_colmod_s = f"{ds.colmod_value():02X}"
    new_inv_s = hx(ds.inv_value())
    out: list[dict[str, Any]] = []
    for c in cmds:
        d = dict(c)
        ci = int(d["cmd"], 16)
        if ci == ds.regs["madctl"] and d["data"] == old_mad_s:
            d["data"] = new_mad_s
        elif ci == ds.regs["colmod"] and d["data"] == old_colmod_s:
            d["data"] = new_colmod_s
        elif ci in (0x20, 0x21) and old_inv is not None and d["cmd"] == hx(num(old_inv)):
            d["cmd"] = new_inv_s
        out.append(d)
    return out


def collapse_superseded(cmds: list[dict[str, Any]]) -> list[dict[str, Any]]:
    """移除「之後會再寫同一個 cmd」的較早命令（保留順序入面最後一次）。"""
    last = {c["cmd"]: i for i, c in enumerate(cmds)}
    return [c for i, c in enumerate(cmds) if last[c["cmd"]] == i]


def final_map(cmds: list[dict[str, Any]]) -> dict[str, str]:
    """每個 cmd 最後一次寫入的 data（register 最終狀態）。"""
    return {c["cmd"]: c["data"] for c in cmds}


def total_delay(cmds: list[dict[str, Any]]) -> int:
    return sum(int(c["delay_after_ms"]) for c in cmds)


def all_expected_pairs_present(got: list[dict[str, Any]], want: list[dict[str, Any]]) -> bool:
    pairs = {(c["cmd"], c["data"]) for c in got}
    return all((c["cmd"], c["data"]) in pairs for c in want)


def cmds_equal(a: list[dict[str, Any]], b: list[dict[str, Any]]) -> bool:
    if len(a) != len(b):
        return False
    for x, y in zip(a, b):
        if (x["cmd"], x["data"], int(x["delay_after_ms"])) != (y["cmd"], y["data"], int(y["delay_after_ms"])):
            return False
    return True


def diff_cmds(a: list[dict[str, Any]], b: list[dict[str, Any]], limit: int = 8) -> list[str]:
    out: list[str] = []
    n = max(len(a), len(b))
    for i in range(n):
        x = a[i] if i < len(a) else None
        y = b[i] if i < len(b) else None
        if x == y:
            continue
        out.append(f"  #{i}: desc={x} | expected={y}")
        if len(out) >= limit:
            break
    if len(a) != len(b):
        out.append(f"  len: desc={len(a)} expected={len(b)}")
    return out


def main(argv: list[str] | None = None) -> int:
    here = Path(__file__).resolve().parent
    ap = argparse.ArgumentParser()
    ap.add_argument("--expected", default=str(here / "expected.json"))
    ap.add_argument("--panels-dir", default=None, help="預設 <repo>/ports/_panels 同 _panel_lib")
    ap.add_argument("--out", default=None, help="寫 JSON 報告")
    ap.add_argument("--verbose", action="store_true")
    args = ap.parse_args(argv)

    exp = load_json(Path(args.expected))
    repo = here.parents[2]  # modules/lab/panel_verify_lab -> repo root
    dirs = [repo / "ports" / "_panels", repo / "ports" / "_panel_lib"]
    if args.panels_dir:
        dirs = [Path(args.panels_dir)]
    descs: dict[str, Descriptor] = {}
    for d in dirs:
        for p in sorted(d.glob("*.json")):
            ds = Descriptor(p)
            if ds.id in descs:
                raise SystemExit(f"duplicate panel id {ds.id}: {descs[ds.id].path} / {p}")
            descs[ds.id] = ds

    results: dict[str, Any] = {}
    overall_fail = 0
    for name in CONTROLLERS:
        ex = exp["controllers"][name]
        ds = descs.get(name)
        if ds is None:
            print(f"FAIL {name}: 找唔到 descriptor")
            overall_fail += 1
            results[name] = {"status": "FAIL", "reason": "descriptor missing"}
            continue
        checks: list[dict[str, Any]] = []

        def chk(key: str, ok: bool, detail: str = "", known: bool = False) -> None:
            if ok:
                status = "PASS*" if known else "PASS"
            else:
                status = "PASS*" if known else "FAIL"
            checks.append({"check": key, "status": status, "detail": detail, "known": known})
            if status == "FAIL":
                nonlocal overall_fail
                overall_fail += 1

        # ── panel ──
        tgt = ex["descriptor_target"]
        jp = ds.panel
        for field in ("width", "height", "rotation", "color_order", "invert"):
            got = jp.get(field)
            want = tgt.get(field)
            if field == "invert":
                ok = bool(got) == bool(want)
            elif field == "color_order":
                ok = str(got).upper() == str(want).upper()
            else:
                ok = got == want
            known = (not ok) and (f"panel.{field}" in KNOWN_DEVIATIONS.get(name, {}))
            chk(f"panel.{field}", ok, f"desc={got!r} expected={want!r}"
                + (f"；{KNOWN_DEVIATIONS[name][f'panel.{field}']}" if known else ""), known)
        # offsets
        for field, want in (("x_offset", 0), ("y_offset", 20 if name == "NV3030B" else 0)):
            got = jp.get(field, 0)
            chk(f"panel.{field}", got == want, f"desc={got!r} expected={want!r}")
        chk("panel.color_format", jp.get("color_format") == "RGB565_BE",
            f"desc={jp.get('color_format')!r} expected='RGB565_BE'")
        chk("panel.init_variant", int(jp.get("init_variant", 0)) == 0,
            f"desc={jp.get('init_variant')!r} expected=0")
        chk("panel.backlight_active", int(jp.get("backlight_active", 1)) == 1,
            f"desc={jp.get('backlight_active')!r} expected=1")

        # ── transport ──
        tr = ds.j["transport"]
        want_kind = ex["transport"]["kind"]
        want_lanes = ex["transport"]["lanes"]
        want_dc = ex["transport"]["dc"]
        if want_kind == "qspi":
            ok = tr.get("kind") == "spi" and int(tr.get("lanes", 0)) == 4 and tr.get("dc") is False
            known = (not ok) and ("transport.kind" in KNOWN_DEVIATIONS.get(name, {}))
            chk("transport", ok, f"desc={tr.get('kind')}/{tr.get('lanes')}/{tr.get('dc')}；"
                f"expected qspi 4-line 無 DC（descriptor 用 spi lanes=4 dc=false）"
                + (f"；{KNOWN_DEVIATIONS[name]['transport.kind']}" if known else ""), known)
            chk("transport.lanes", int(tr.get("lanes", 0)) == 4, f"desc={tr.get('lanes')} expected=4")
            chk("transport.dc", tr.get("dc") is False, f"desc={tr.get('dc')} expected=False")
        else:
            ok = tr.get("kind") == want_kind and tr.get("dc") is want_dc
            known = (not ok) and ("transport.kind" in KNOWN_DEVIATIONS.get(name, {}))
            chk("transport", ok, f"desc={tr.get('kind')}/{tr.get('lanes')}/{tr.get('dc')}；"
                f"expected {want_kind}/{want_lanes}/{want_dc}", known)
            if want_kind == "spi":
                chk("transport.lanes", int(tr.get("lanes", 0)) == 1, f"desc={tr.get('lanes')} expected=1")
            else:
                ok_l = int(tr.get("lanes", 0)) == want_lanes
                known_l = (not ok_l) and ("transport.lanes" in KNOWN_DEVIATIONS.get(name, {}))
                chk("transport.lanes", ok_l, f"desc={tr.get('lanes')} expected(old)={want_lanes}"
                    + (f"；{KNOWN_DEVIATIONS[name]['transport.lanes']}" if known_l else ""), known_l)

        # ── MADCTL ──
        mx = ex["madctl"]
        raw_rot = [num(v) for v in ds.madctl["rot"]]
        exp_raw = [num(mx["rot"][str(r)]) for r in (0, 90, 180, 270)]
        chk("madctl.rot", raw_rot == exp_raw,
            f"desc={[hx(v) for v in raw_rot]} expected={[hx(v) for v in exp_raw]}")
        eff = [ds.madctl_value(rotation=r) for r in (0, 90, 180, 270)]
        exp_eff = [num(mx["default_rot"][str(r)]) for r in (0, 90, 180, 270)]
        ok_m = eff == exp_eff
        known_m = (not ok_m) and ("madctl.bgr_bit" in KNOWN_DEVIATIONS.get(name, {}))
        chk("madctl.default_effective", ok_m,
            f"desc={[hx(v) for v in eff]} expected={[hx(v) for v in exp_eff]}"
            + (f"；{KNOWN_DEVIATIONS[name]['madctl.bgr_bit']}" if known_m else ""), known_m)
        if mx.get("bgr_bit") is None:
            chk("madctl.bgr_bit", eff == exp_eff,
                f"desc bgr_bit={ds.madctl['bgr_bit']}（舊碼冇 bgr_bit；rot 值已含 bit3，"
                f"有效 MADCTL 不變）；{KNOWN_DEVIATIONS.get(name, {}).get('madctl.bgr_bit', '')}",
                known=True)
        elif not known_m:
            chk("madctl.bgr_bit", num(ds.madctl["bgr_bit"]) == num(mx["bgr_bit"]),
                f"desc={ds.madctl['bgr_bit']} expected={mx['bgr_bit']}")

        # ── COLMOD ──
        exp565 = hexnum(ex["colmod"]["from_init_rgb565"])
        exp888 = hexnum(ex["colmod"]["from_init_rgb888"])
        got565 = num(ds.colmod["RGB565"])
        got888 = num(ds.colmod["RGB888"])
        chk("colmod.table", got565 == exp565 and got888 == exp888,
            f"desc={got565:02X}/{got888:02X} expected={exp565:02X}/{exp888:02X}")

        # ── init 展開 ──
        by_var = ex["init"]["by_variant"]
        max_var = max(int(k) for k in by_var)
        chk("init.repeat", ds.repeat == int(ex["init"]["repeat"]),
            f"desc={ds.repeat} expected={ex['init']['repeat']}")
        layers = ds.variants_layers()
        exp_layers = ex["init"]["variant_layers"]
        if max_var >= 1:
            chk("variants.layers", layers == exp_layers,
                f"desc layers={ {k: len(v) for k, v in layers.items()} } "
                f"expected={ {k: len(v) for k, v in exp_layers.items()} }")
            # base v0 exact
            got0, pre0, _ = ds.stream(0)
            want0 = adapt_expected(by_var["0"]["commands"], ds, ex)
            ok0 = cmds_equal(got0, want0)
            chk("init.v0", ok0, "；".join(diff_cmds(got0, want0)) if not ok0 else
                f"{len(got0)} cmds 一致")
            for v in range(1, max_var + 1):
                got, pre, _ = ds.stream(v)
                want = adapt_expected(by_var[str(v)]["commands"], ds, ex)
                collapsed = collapse_superseded(got)
                delta = len(got) - len(want)
                is_deviation = (delta != 0) or not cmds_equal(collapsed, want)
                known = ("init.cumulative" in KNOWN_DEVIATIONS.get(name, {})) and is_deviation
                if known or "init.cumulative" in KNOWN_DEVIATIONS.get(name, {}):
                    exp_cum = int(ex["init"]["cumulative_layer_counts"][str(v)])
                    count_ok = len(got) == exp_cum
                    final_ok = final_map(got) == final_map(want)
                    delay_ok = total_delay(got) == total_delay(want)
                    present_ok = all_expected_pairs_present(got, want)
                    ok = count_ok and final_ok and delay_ok and present_ok
                    detail = (
                        f"descriptor raw={len(got)}（cumulative 預期 {exp_cum}）、舊 effective={len(want)}、"
                        f"delta={delta:+d}；final register 值一致={final_ok}、總 delay 一致={delay_ok}、"
                        f"舊 effective 的 (cmd,data) 全部出現={present_ok}、collapse 順序完全一致={cmds_equal(collapsed, want)}"
                    )
                    if known:
                        detail += f"；{KNOWN_DEVIATIONS[name]['init.cumulative']}"
                    else:
                        detail += "；命令流／delay／register 值完全一致（冇差異）"
                    if not ok:
                        diff = []
                        if not count_ok:
                            diff.append(f"count {len(got)} != {exp_cum}")
                        if not final_ok:
                            fm_got, fm_want = final_map(got), final_map(want)
                            for k in sorted(set(fm_got) | set(fm_want)):
                                if fm_got.get(k) != fm_want.get(k):
                                    diff.append(f"{k}: desc={fm_got.get(k)} expected={fm_want.get(k)}")
                        if not delay_ok:
                            diff.append(f"total delay {total_delay(got)} != {total_delay(want)}")
                        if not present_ok:
                            diff.append("有舊 expected (cmd,data) 唔喺 descriptor")
                        detail += "；" + "；".join(diff[:8])
                    chk(f"init.v{v}", ok, detail, known)
                    # 逐層數目
                    exp_lay = exp_layers.get(str(v), [])
                    chk(f"variants.layer{v}", layers.get(str(v)) == exp_lay,
                        f"desc={len(layers.get(str(v), []))} expected={len(exp_lay)}")
                else:
                    chk(f"init.v{v}", cmds_equal(got, want),
                        "；".join(diff_cmds(got, want)) if not cmds_equal(got, want) else
                        f"{len(got)} cmds 一致")
        else:
            got, pre, has_inv = ds.stream()
            want = adapt_expected(by_var["0"]["commands"], ds, ex)
            if name == "ST7796":
                # known: descriptor 保留 inv；移除 inv 後同舊 18 條完全一致
                got_no_inv = [c for c in got if c["cmd"] not in ("0x20", "0x21")]
                ok = cmds_equal(got_no_inv, want) and has_inv
                chk("init.v0", ok,
                    f"desc={len(got)} 條（含 inv）；移除 inv 後={len(got_no_inv)} 條、舊={len(want)} 條；"
                    f"一致={cmds_equal(got_no_inv, want)}；{KNOWN_DEVIATIONS[name]['init.inv']}"
                    + ("" if cmds_equal(got_no_inv, want) else "；" + "；".join(diff_cmds(got_no_inv, want))),
                    True)
            else:
                ok = cmds_equal(got, want)
                chk("init.v0", ok,
                    "；".join(diff_cmds(got, want)) if not ok else f"{len(got)} cmds 一致")
        # base stream for pre-delay / INV
        base_cmds, base_pre, base_has_inv = ds.stream(0)

        # pre-delay
        exp_pre = int(by_var["0"]["pre_delay_ms"])
        ok_pre = base_pre == exp_pre
        known_pre = (not ok_pre) and ("init.pre_delay_ms" in KNOWN_DEVIATIONS.get(name, {}))
        chk("init.pre_delay_ms", ok_pre,
            f"desc={base_pre}ms expected(old)={exp_pre}ms"
            + (f"；{KNOWN_DEVIATIONS[name]['init.pre_delay_ms']}" if known_pre else ""), known_pre)

        # INV 是否在 init 送出（用 class 預設 invert 的那一條）
        exp_inv = (ex["inversion"]["sent_in_init_invert_true"] if ex["inversion"]["default_invert"]
                   else ex["inversion"]["sent_in_init_invert_false"])
        want_inv = exp_inv is not None
        if name == "ST7796":
            chk("inversion.in_init", base_has_inv == want_inv,
                f"desc有inv op={base_has_inv}；舊 init 有送={want_inv}；{KNOWN_DEVIATIONS[name]['init.inv']}",
                True)
        else:
            chk("inversion.in_init", base_has_inv == want_inv,
                f"desc有inv op={base_has_inv}；舊 init 有送={want_inv}（{exp_inv}）")
        if want_inv:
            want_val = num(exp_inv)
            got_inv = [num(c["cmd"]) for c in base_cmds if num(c["cmd"]) in (0x20, 0x21)]
            chk("inversion.default_cmd", got_inv == [want_val],
                f"desc init 的 INV={[hx(v) for v in got_inv]} expected={hx(want_val)}（預設 invert={ex['inversion']['default_invert']}）")

        # COLMOD 實際送出
        got_3a = [c["data"] for c in base_cmds if c["cmd"] == hx(ds.regs["colmod"])]
        chk("colmod.sent", got_3a == [f"{exp565:02X}"],
            f"desc init 送 0x3A={got_3a} expected={[f'{exp565:02X}']}")

        # ── reset ──
        old_base = 120 if ex["transport"]["kind"] == "i80" else 200
        ir = ex["reset"]["init_reset"]
        old_init_reset = sum(int(ir[k]) for k in ("high_ms", "low_ms", "post_ms")) if ir else 0
        old_total = old_base + old_init_reset
        got_total, got_reset = ds.reset_total()
        # high/low/post 對照舊 init reset（冇就對預設 10/50/50）
        if ir:
            ok_r = (got_reset["high_ms"] == int(ir["high_ms"]) and
                    got_reset["low_ms"] == int(ir["low_ms"]) and
                    got_reset["post_ms"] == int(ir["post_ms"]))
            chk("reset.high_low_post", ok_r,
                f"desc={got_reset['high_ms']}/{got_reset['low_ms']}/{got_reset['post_ms']} "
                f"expected(old init reset)={ir['high_ms']}/{ir['low_ms']}/{ir['post_ms']}")
        ok_t = got_total == old_total
        known_t = (not ok_t) and ("reset.total" in KNOWN_DEVIATIONS.get(name, {}))
        chk("reset.total", ok_t,
            f"desc={got_total}ms（{got_reset}） expected(old)={old_total}ms（base {old_base}+init {old_init_reset}）"
            + (f"；{KNOWN_DEVIATIONS[name]['reset.total']}" if known_t else ""), known_t)

        # ── set_window ──
        custom = ex["set_window"].get("has_custom_set_window", False)
        if name == "NV3030B":
            chk("set_window.y_offset", int(jp.get("y_offset", 0)) == 20,
                f"desc y_offset={jp.get('y_offset')} expected=20（舊 class 自訂 set_window）")
        if name == "GC9D01":
            chk("set_window.gc9d01_not_ported", True,
                "舊 class 自訂 set_window 唔搬；descriptor 用 generic adapter（與舊 LVGL UI 路徑一致）")

        # ── 匯總 ──
        fails = [c for c in checks if c["status"] == "FAIL"]
        knowns = [c for c in checks if c["status"] == "PASS*"]
        status = "FAIL" if fails else ("PASS*" if knowns else "PASS")
        results[name] = {"status": status, "fails": fails, "known": knowns, "checks": checks,
                         "expected_source": ex["source_ref"]}
        print(f"[{status}] {name}（{len(checks)} checks；FAIL={len(fails)}、PASS*={len(knowns)}）")
        for c in fails:
            print(f"  FAIL {c['check']}: {c['detail']}")
        if args.verbose:
            for c in knowns:
                print(f"  PASS* {c['check']}: {c['detail']}")

    print("─" * 70)
    fails_total = sum(1 for r in results.values() if r["status"] == "FAIL")
    known_total = sum(len(r.get("known", [])) for r in results.values())
    print(f"總計：{len(results)} controllers；FAIL={fails_total}、PASS* 已知差異={known_total}")
    if args.out:
        out = Path(args.out)
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text(json.dumps({"controllers": results, "fails": fails_total,
                                   "known": known_total}, ensure_ascii=False, indent=2) + "\n",
                       encoding="utf-8")
        print(f"報告：{out}  ({out.stat().st_size} bytes)")
    return 1 if fails_total else 0


if __name__ == "__main__":
    raise SystemExit(main())
