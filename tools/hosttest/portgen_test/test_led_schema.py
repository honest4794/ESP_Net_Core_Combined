#!/usr/bin/env python3
"""LED／driver 層 schema 的 host 測試（唔需要 IDF、唔需要板子）。

三件事：
  1. tools/ncportgen.py 真的會由 driver.json ＋ wiring.json 生成 nc_led_cfg_t；
  2. project sdkconfig 覆寫 pixel 時，board 的 LED 段會讓位（Kconfig 贏）；
  3. tools/board.py 的分層守門會抓到「driver 層寫 GPIO／硬件段／bus 指唔到」。

用法： python3 tools/hosttest/portgen_test/test_led_schema.py
"""
from __future__ import annotations

import importlib.util
import json
import shutil
import subprocess
import sys
from contextlib import contextmanager
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
PORTS = ROOT / "ports"
PY = sys.executable
sys.path.insert(0, str(ROOT / "tools"))
import json_fmt  # noqa: E402

fails: list[str] = []


def ok(name: str, cond: bool, detail: str = "") -> None:
    if cond:
        print(f"  OK   {name}")
    else:
        print(f"  FAIL {name}" + (f"   {detail}" if detail else ""))
        fails.append(name)


def gen(hardware: str, out: Path, project: str | None = None) -> subprocess.CompletedProcess:
    cmd = [PY, str(ROOT / "tools" / "ncportgen.py"),
           "--hardware", str(PORTS / "hardware" / hardware), "--out", str(out)]
    if project:
        p = Path(project)
        if not p.is_absolute():
            p = PORTS / "project" / project
        cmd += ["--project", str(p)]
    return subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8",
                          errors="replace")


# ── board.py 當模組用（測 helper，不需要動真檔）──
spec = importlib.util.spec_from_file_location("ncboard", ROOT / "tools" / "board.py")
ncboard = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ncboard)

MATRIX_DIR = PORTS / "hardware" / "S3" / "ESP32-S3-Matrix"
WIRING = {
    "I80": {"enable": 1, "list": [
        {"data": [14, 38, 39, 40, 41, 42, 47, 48], "wr": 1, "dc": 2, "cs": -1,
         "freq": 80000000}]},
    "SPI": {"enable": 0, "list": []},
    "I2C": {"enable": 0, "list": []},
    "UART": {"enable": 0, "list": []},
}


def check(drv: dict, wiring: dict = WIRING, cfg: dict | None = None):
    r = ncboard.Report()
    on = ncboard._check_driver_layers(MATRIX_DIR, drv, wiring, cfg or {}, r)
    return r, on


@contextmanager
def _workdir():
    """工作目錄放 artifacts/（同其他 host test 一樣；唔用系統 temp，Windows sandbox 會擋）。"""
    d = ROOT / "artifacts" / "hosttest_led"
    shutil.rmtree(d, ignore_errors=True)
    d.mkdir(parents=True, exist_ok=True)
    yield d


def main() -> int:
    with _workdir() as tmp:

        # ── 0a. canonical JSON gate：所有 ports JSON 都係 WebMaster formatter 輸出 ──
        print("canonical JSON：ports/**/*.json 全部要係 WebMaster 標準格式")
        noncanon = []
        for p in sorted(PORTS.rglob("*.json")):
            text = p.read_text(encoding="utf-8")
            if json_fmt.format_text(str(p), text)["changed"]:
                noncanon.append(str(p.relative_to(ROOT)))
        ok("ports/**/*.json 0 個要格式化", not noncanon,
           f"{len(noncanon)} 個：{noncanon[:5]}")

        # ── 0. repo-wide policy：legacy LED 只准 mock／spi；I80／RMT WS2812 一律
        #     用 LED_WS2812 series ──
        print("policy：所有 I80／RMT WS2812 設定要用 LED_WS2812（legacy LED 只限 mock／spi）")
        for p in sorted(PORTS.rglob("driver.json")):
            d = json.loads(p.read_text(encoding="utf-8"))
            if "LED" not in d:
                continue
            led = d.get("LED")
            backend = str(led.get("backend") if isinstance(led, dict) else "").lower()
            ok(f"legacy LED 只限 mock／spi：{p.relative_to(ROOT)}",
               backend in ("mock", "spi"),
               f"backend={backend or '?'}（I80／RMT 要改用 LED_WS2812）")

        # ── 1. 真板：硬件（I80）與裝置（LED）分兩層生成 ──
        print("ncportgen：Matrix 的 I80 ＋ LED 段")
        p = gen("S3/ESP32-S3-Matrix", tmp / "matrix")
        ok("Matrix 生成成功", p.returncode == 0, p.stderr.strip())
        for name in ("preset_hardware.json", "preset_driver.json",
                     "preset_activation.json", "nc_port_summary.json"):
            txt = (tmp / "matrix" / name).read_text(encoding="utf-8")
            ok(f"ncportgen {name} 係 canonical（0 個要格式化）",
               json_fmt.format_text("/x.json", txt)["changed"] is False)
        c = (tmp / "matrix" / "nc_port.c").read_text(encoding="utf-8")
        ok("硬件層有 n_i80 = 1", ".n_i80 = 1" in c)
        ok("I2C typed：n_i2c=1、sda=11、scl=12、400 kHz",
           ".n_i2c = 1," in c and
           ".sda = 11, .scl = 12, .freq_hz = 400000u" in c)
        # 2026-11-26 稀疏 schema：Matrix 只登記 GPIO14；未用槽 = -1，n_used 記錄真腳數
        ok("稀疏 data：只 1 支有效（GPIO14），其餘 -1",
           ".data = { 14, -1, -1, -1, -1, -1, -1, -1 }" in c)
        ok("n_used = 1、bus 寬度自動 = 8", ".bus_width = 8, .n_data = 8, .n_used = 1" in c)
        ok("冇登記 wr／dc（直驅唔需要；有登記才 route）", ".wr = -1, .dc = -1" in c)
        ok("driver 層只引用 bus", ".backend = NC_LED_BACKEND_I80" in c and ".bus = 0" in c)
        ok("driver 層冇再寫 pins", ".pins" not in c)
        ok("px = 64（per lane）", ".px = 64" in c)
        # LED_WS2812 唔寫 timing（由 codec 預設：2.5 MHz／3 cells／t0h1／t1h2）
        ok("LED_WS2812 用 driver 預設 timing（nc_port.c 冇 timing 欄位）",
           ".clk_hz" not in c.split("static const nc_led_cfg_t s_led")[1].split("};")[0])
        ok("Matrix 行逐線路徑：n_line=1、line_px={64}",
           ".n_line = 1," in c and ".line_px = {64}," in c)
        h = (tmp / "matrix" / "nc_port.h").read_text(encoding="utf-8")
        ok("nc_port.h 有 nc_port_led", "nc_port_led" in h)
        # 同一份值也寫在 sdkconfig：兩邊要一致，否則「改咗唔生效」
        kv = ncboard.parse_kconfig(MATRIX_DIR / "sdkconfig.defaults")
        want = [int(x) for x in kv["NETCORE_PIXEL_I80_PINS"].strip('"').split(",")]
        # 稀疏 schema：Kconfig 字串只放真正接燈的腳（Matrix 只有 14）
        ok("wiring.json 與 sdkconfig 的腳位一致（只真腳）", want == [14], str(want))

        # ── 1b. LED_WS2812 + bus.type=rmt（2026-12-03 定案形狀）──
        print("ncportgen：LED_WS2812 的 rmt 通道")
        rmt_hw = tmp / "rmt_hw"
        rmt_hw.mkdir(parents=True, exist_ok=True)
        (rmt_hw / "board.json").write_text(json.dumps(
            {"name": "RmtBoard", "chip": "esp32s3", "flash": {"size_mb": 4},
             "psram": {}, "cpu_mhz": 240, "console": "uart0"}, ensure_ascii=False),
            encoding="utf-8")
        (rmt_hw / "wiring.json").write_text(json.dumps(
            {"version": 1,
             "RMT": {"enable": 1, "list": [{"gpio": 48, "mode": "tx"}]}},
            ensure_ascii=False), encoding="utf-8")

        def gen_rmt(items: list[dict], out: str):
            (rmt_hw / "driver.json").write_text(json.dumps(
                {"version": 1, "LED_WS2812": {"enable": 1, "list": items}},
                ensure_ascii=False), encoding="utf-8")
            return subprocess.run(
                [PY, str(ROOT / "tools" / "ncportgen.py"),
                 "--hardware", str(rmt_hw), "--out", str(tmp / out)],
                capture_output=True, text=True, encoding="utf-8", errors="replace")

        one = [{"bus": {"type": "rmt", "index": 0}, "px": 1, "order": "GRB", "d_stay": 0}]
        p = gen_rmt(one, "rmt_out")
        ok("rmt 生成成功", p.returncode == 0, p.stderr.strip())
        c = (tmp / "rmt_out" / "nc_port.c").read_text(encoding="utf-8")
        ok("hardware 有 n_rmt = 1", ".n_rmt = 1" in c)
        ok("backend = RMT", ".backend = NC_LED_BACKEND_RMT" in c)
        ok("bus = RMT 通道 index 0", ".bus = 0," in c)
        ok("單線：冇 n_line／line_px", ".n_line" not in c and ".line_px" not in c)
        ok("px = 1、fmt = ws2812", ".px = 1," in c and '.fmt = "ws2812"' in c)
        ok("DMA 未寫 → .dma = -1（自動）", ".dma = -1" in c)
        p = gen_rmt(one + [dict(one[0], bus={"type": "rmt", "index": 1})], "rmt_bad")
        ok("rmt 兩條線 → 非 0 退出", p.returncode != 0)
        ok("錯誤訊息講「一條 channel 一條線」",
           "一條 channel" in (p.stderr + p.stdout), (p.stderr + p.stdout)[-200:])

        # ── 1c. PWM：精度（resolution）／初始 duty／d_stay（新 canon；dStay 舊名）──
        print("ncportgen：PWM resolution／duty／d_stay")
        pwm_hw = tmp / "pwm_hw"
        pwm_hw.mkdir(parents=True, exist_ok=True)
        (pwm_hw / "board.json").write_text(json.dumps(
            {"name": "PwmBoard", "chip": "esp32s3", "flash": {"size_mb": 4},
             "psram": {}, "cpu_mhz": 240, "console": "uart0"}, ensure_ascii=False),
            encoding="utf-8")
        (pwm_hw / "wiring.json").write_text(json.dumps(
            {"version": 1, "PWM": {"enable": 1, "list": [
                {"GPIO": 21, "freq": 5000, "resolution": 10,
                 "duty": 512, "d_stay": 300},
                {"GPIO": 22, "resolution": 8, "duty": 100, "dStay": 77},
            ]}}, ensure_ascii=False), encoding="utf-8")
        (pwm_hw / "driver.json").write_text('{"version":1}', encoding="utf-8")
        p = subprocess.run(
            [PY, str(ROOT / "tools" / "ncportgen.py"),
             "--hardware", str(pwm_hw), "--out", str(tmp / "pwm_out")],
            capture_output=True, text=True, encoding="utf-8", errors="replace")
        ok("pwm 生成成功", p.returncode == 0, p.stderr.strip())
        c = (tmp / "pwm_out" / "nc_port.c").read_text(encoding="utf-8")
        ok("n_pwm = 2", ".n_pwm = 2," in c)
        ok("pwm0：resolution 10、duty 512、d_stay 300",
           ".resolution_bits = 10, .duty = 512, .d_stay = 300," in c)
        ok("pwm1：dStay 舊名都讀到（77）、resolution 8",
           ".resolution_bits = 8, .duty = 100, .d_stay = 77," in c)

        # ── 2. project 覆寫 pixel → board 的 LED 段讓位 ──
        # 2026-12-22：原本用 repo 嘅 Zero-Show2400 project；大掃除刪咗 →
        # 喺 artifacts 建個臨時 project（只需要 sdkconfig.defaults）。
        print("ncportgen：project 覆寫 pixel（臨時 project）")
        proj_override = tmp / "proj_pixel_override"
        proj_override.mkdir(parents=True, exist_ok=True)
        (proj_override / "sdkconfig.defaults").write_text(
            "CONFIG_NETCORE_PIXEL_MOCK_ONLY=y\n", encoding="utf-8")
        p = gen("S3/ESP32-S3-Zero", tmp / "z2400", proj_override)
        ok("生成成功", p.returncode == 0, p.stderr.strip())
        c = (tmp / "z2400" / "nc_port.c").read_text(encoding="utf-8")
        ok("LED present=false（讓位）", ".present = false" in c)
        ok("有講明讓位原因", "讓位" in c and "NETCORE_PIXEL_MOCK_ONLY" in c)
        pd = json.loads((tmp / "z2400" / "preset_driver.json").read_text(encoding="utf-8"))
        ok("runtime preset 都唔宣告 LED_WS2812（讓位）",
           "LED_WS2812" not in pd and "LED" not in pd and "_led_note" in pd)

        # ── 3. project 冇覆寫 → 照用 JSON ──
        print("ncportgen：project 冇覆寫 pixel（Zero-Show）")
        p = gen("S3/ESP32-S3-Zero", tmp / "zshow", "S3/ESP32-S3-Zero-Show")
        c = (tmp / "zshow" / "nc_port.c").read_text(encoding="utf-8")
        ok("Zero 的 8 支有效腳 = 1,38,39,40,41,42,47,48",
           ".data = { 1, 38, 39, 40, 41, 42, 47, 48 }" in c)
        ok("Zero 有登記 wr／dc = 2／4（esp_lcd 板）", ".wr = 2, .dc = 4" in c)

        # ── 3b. board 冇燈（enable=0）但 project 有燈 → 讓位要贏過「明確關閉」 ──
        # 迴歸：SuperMini 的 board LED 係 enable=0，project sdkconfig 開外接燈。
        # 如果生成 present=true/enable=false，render 會只留 mock lane → 燈唔會亮。
        # 2026-12-22：原本用 repo 嘅 SuperMini-LED-Textkit project（大掃除刪咗）→
        # 用臨時 project（sdkconfig.defaults 只需覆寫 pixel）。
        print("ncportgen：board 冇燈但 project 有燈（SuperMini＋臨時 project）")
        proj_ext_led = tmp / "proj_external_led"
        proj_ext_led.mkdir(parents=True, exist_ok=True)
        (proj_ext_led / "sdkconfig.defaults").write_text(
            "CONFIG_NETCORE_PIXEL_LEDS=20\n", encoding="utf-8")
        p = gen("S3/ESP32-S3-SuperMini", tmp / "sm_textkit",
                proj_ext_led)
        ok("生成成功", p.returncode == 0, p.stderr.strip())
        c = (tmp / "sm_textkit" / "nc_port.c").read_text(encoding="utf-8")
        ok("讓位：s_led present=false（單行 stub）",
           "static const nc_led_cfg_t s_led = { .present = false, .enable = false };" in c)
        ok("唔可以當成「明確關閉」（冇 disable 註解）", "明確唔用燈" not in c)
        ok("有講明讓位原因", "讓位" in c and "NETCORE_PIXEL_" in c)

        # ── 4. 壞 schema：bus 指唔到 → build 要失敗（唔可以靜靜當冇事）──
        print("ncportgen：壞 schema 要 build 失敗")
        bad = tmp / "bad"
        (bad / "hw").mkdir(parents=True)
        (bad / "hw" / "board.json").write_text(json.dumps(
            {"name": "BadLed", "chip": "esp32s3",
             "flash": {"size_mb": 4}, "psram": {}, "cpu_mhz": 240, "console": "uart0"},
            ensure_ascii=False), encoding="utf-8")
        (bad / "hw" / "wiring.json").write_text(json.dumps(
            {"version": 1, "I80": {"enable": 0, "list": []}}), encoding="utf-8")
        (bad / "hw" / "driver.json").write_text(json.dumps(
            {"LED": {"enable": 1, "backend": "i80",
                     "bus": {"type": "i80", "index": 0},
                     "lanes": 1, "px": 64, "format": "ws2812"}}, ensure_ascii=False),
            encoding="utf-8")
        p = subprocess.run([PY, str(ROOT / "tools" / "ncportgen.py"),
                            "--hardware", str(bad / "hw"), "--out", str(bad / "out")],
                           capture_output=True, text=True, encoding="utf-8", errors="replace")
        ok("bus 指唔到 → 非 0 退出", p.returncode != 0)
        ok("錯誤訊息提到 I80.list", "I80.list" in (p.stderr + p.stdout))

        # ── 5. board.py 分層守門 ──
        print("board.py：分層守門")
        good_led = {"enable": 1, "backend": "i80", "bus": {"type": "i80", "index": 0},
                    "lanes": 1, "px": 64, "format": "ws2812",
                    "timing": {"pclk_hz": 2500000, "bit_cells": 3, "t0h": 1, "t1h": 2}}
        r, on = check({"LED": good_led})
        ok("合法 LED 段：0 error", not r.errors, str(r.errors))
        ok("合法 LED 段：回 True", on is True)

        r, _ = check({"I80": {"enable": 0, "list": []}})
        ok("driver 層寫 I80 → error", any("hardware 層" in e for e in r.errors), str(r.errors))

        r, _ = check({"PCA9685": {"enable": 1,
                                  "list": [{"GPIO": {"i2c": 0}}]}})
        ok("舊單線寫法 → warn 而唔係 error",
           not r.errors and any("舊單線" in w for w in r.warns), f"{r.errors} {r.warns}")

        r, _ = check({"TFT": {"enable": 1, "bus": {"type": "spi", "index": 0},
                              "profile": "ST7789"}})
        ok("bus index 指唔到 → error", any("SPI.list[0]" in e for e in r.errors), str(r.errors))

        r, _ = check({"TFT": {"enable": 0, "bus": {"type": "spi", "index": -1},
                              "profile": "ST7789"}})
        ok("enable=0 而 bus=-1 → 0 error（未接是合法）", not r.errors, str(r.errors))

        bad_order = dict(good_led, order="RGB")
        r, _ = check({"LED": bad_order})
        ok("order 與 format 唔一致 → error", any("order" in e for e in r.errors), str(r.errors))

        r, on = check({"LED": {"enable": 0, "backend": "rmt",
                               "bus": {"type": "i80", "index": -1},
                               "px": 0, "format": "ws2812"}})
        ok("enable=0 的 template（index:-1）→ 0 error", not r.errors, str(r.errors))
        ok("enable=0 → 回 False", on is False)

        r, _ = check({"LED": dict(good_led, backend="parlio")})
        ok("parlio 未有 driver → warn", any("未有 firmware 後端" in w for w in r.warns),
           str(r.warns))

        # 2026-12-03：RMT 有後端了（drv_rmt）→ 唔可以再 warn；bus 要指到 RMT.list[]。
        rmt_wiring = dict(WIRING, RMT={"enable": 1,
                                       "list": [{"gpio": 14, "mode": "tx", "dma": 1}]})
        rmt_led = {"enable": 1, "backend": "rmt", "bus": {"type": "rmt", "index": 0},
                   "lanes": 1, "px": 64, "format": "ws2812"}
        r, on = check({"LED": rmt_led}, wiring=rmt_wiring,
                      cfg={"NETCORE_PIXEL": "y", "NETCORE_PIXEL_RMT": "y"})
        ok("rmt：0 error、回 True", not r.errors and on is True, str(r.errors))
        ok("rmt：冇「未有 firmware 後端」warn",
           not any("未有 firmware 後端" in w for w in r.warns), str(r.warns))
        r, _ = check({"LED": dict(rmt_led, bus={"type": "rmt", "index": 0},
                                   format="apa102")}, wiring=rmt_wiring)
        ok("rmt + apa102（時脈格式）→ error",
           any("時脈格式" in e or "配唔到" in e for e in r.errors), str(r.errors))
        r, _ = check({"LED": dict(rmt_led, lanes=2)}, wiring=rmt_wiring)
        ok("rmt lanes=2 → error", any("lanes" in e for e in r.errors), str(r.errors))
        r, _ = check({"LED": dict(rmt_led, backend="rmt",
                                   bus={"type": "i80", "index": 0})}, wiring=rmt_wiring)
        ok("rmt 引用 I80 bus → error", any("bus 引用 hardware 層" in e for e in r.errors),
           str(r.errors))

        # LED_WS2812（定案形狀）的 rmt 通道：一份 config 一個 backend、一條線。
        rws = {"LED_WS2812": {"enable": 1, "list": [
            {"bus": {"type": "rmt", "index": 0}, "px": 1, "order": "GRB", "d_stay": 0}]}}
        r, on = check(rws, wiring=rmt_wiring)
        ok("LED_WS2812 rmt：0 error、回 True", not r.errors and on is True, str(r.errors))
        r, _ = check({"LED_WS2812": {"enable": 1, "list": [
            {"bus": {"type": "rmt", "index": 0}, "px": 1, "order": "GRB", "d_stay": 0},
            {"bus": {"type": "rmt", "index": 1}, "px": 1, "order": "GRB", "d_stay": 0}]}},
            wiring=rmt_wiring)
        ok("LED_WS2812 兩條 rmt 線 → error", any("只可以 1 項" in e for e in r.errors),
           str(r.errors))
        r, _ = check(rws, wiring=WIRING)
        ok("LED_WS2812 rmt 但 wiring 冇 RMT → error",
           any("RMT.list" in e for e in r.errors), str(r.errors))

        r, _ = check({"LED": dict(good_led, px=0)})
        ok("px=0 → error", any("px=" in e for e in r.errors), str(r.errors))

        r, _ = check({"LED": dict(good_led, format="apa102")})
        ok("i80 + apa102（時脈格式）→ error",
           any("時脈格式" in e for e in r.errors), str(r.errors))

        # runtime 覆蓋路徑：nc_cfg_load.c 一定要有 apply_i80／apply_spi，否則
        # /data/config/hardware.json 的 I80 又變回死段（正是今次修的東西）。
        load_c = (ROOT / "firmware/components/sys/config/nc_cfg_load.c").read_text(encoding="utf-8")
        ok("nc_cfg_load.c 有 apply_i80 且被呼叫",
           "static void apply_i80(" in load_c and "apply_i80(root, out, st);" in load_c)
        ok("nc_cfg_load.c 有 apply_spi 且被呼叫",
           "static void apply_spi(" in load_c and "apply_spi(root, out, st);" in load_c)
        ok("nc_cfg_load.c 有 apply_rmt 且被呼叫",
           "static void apply_rmt(" in load_c and "apply_rmt(root, out, st);" in load_c)

        # LED_PCA9685：逐塊獨立 address、block write；generator 生成 pca_* 表。
        spec_pg = importlib.util.spec_from_file_location("ncportgen_t", ROOT / "tools" / "ncportgen.py")
        pg = importlib.util.module_from_spec(spec_pg)
        spec_pg.loader.exec_module(pg)
        pca_w = {"I2C": {"enable": 1, "list": [{"freq": 400000,
                                               "GPIO": {"scl": 18, "sda": 17}}]}}
        pca_d = {"LED_PCA9685": {"enable": 1, "list": [
            {"bus": {"type": "i2c", "index": 0},
             "address": ["0x40", "0x41"], "px": 16, "d_stay": 2048},
            {"bus": {"type": "i2c", "index": 0},
             "address": ["0x42"], "px": 8, "d_stay": 0}]}}
        pcode, psum = pg.gen_led(pca_d, pca_w)
        ok("LED_PCA9685 generator：backend/px/boards",
           "NC_LED_BACKEND_PCA9685" in pcode and ".px = 40," in pcode and
           ".pca_n = 3," in pcode and psum.get("boards") == 3)
        ok("LED_PCA9685 generator：逐塊 address/px/d_stay",
           ".pca_addr = {0x40, 0x41, 0x42}" in pcode and
           ".pca_px = {16, 16, 8}" in pcode and
           ".pca_dstay = {2048, 2048, 0}" in pcode)
        try:
            pg.gen_led({"LED_PCA9685": {"enable": 1, "list": [
                {"bus": {"type": "i2c", "index": 0}, "address": ["0x70"]}]}}, pca_w)
            ok("LED_PCA9685 ALLCALL 0x70 → error", False)
        except pg.GenError as e:
            ok("LED_PCA9685 ALLCALL 0x70 → error", "0x70" in str(e) or "0x08" in str(e), str(e))

        r, _ = check({"LED": dict(good_led, **{"timing": {"t0h": 3, "t1h": 2}})})  # type: ignore[arg-type]
        ok("t0h >= t1h → error", any("t0h < t1h" in e for e in r.errors), str(r.errors))

        # Kconfig 對帳：兩邊寫唔同就要報
        r, _ = check({"LED": good_led},
                     cfg={"NETCORE_PIXEL_I80_PINS": '"14,38,39,40,41,42,47,48,9,9"'})
        ok("driver.json 與 sdkconfig 腳位唔一致 → error",
           any("NETCORE_PIXEL_I80_PINS" in e for e in r.errors), str(r.errors))

    print()
    if fails:
        print(f"{len(fails)} 個 FAIL：")
        for f in fails:
            print(f"  - {f}")
        return 1
    print("test_led_schema OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
