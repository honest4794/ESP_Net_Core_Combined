#!/usr/bin/env python3
"""一鍵把 example/matrix-dvd8/pixel/ 上載去板，reboot，再讀 snapshot 驗證 dvd8。

用法（WebMaster 已經行緊 http://127.0.0.1:8011 嘅時候）：
    python example/matrix-dvd8/upload.py
    python example/matrix-dvd8/upload.py --base http://127.0.0.1:8011 --port COM5
    python example/matrix-dvd8/upload.py --no-reboot      # 只上載（唔 reboot 唔會生效）
    python example/matrix-dvd8/upload.py --no-verify

做咩（正常程序：上載完 → reboot）：
  1. 對 `/api/manifest`：只上載同板上 hash 唔同／未存在嘅檔（一致就唔重複上載）。
  2. 如果板上有 `.nce` 又需要上載：先刪 `/pixel/effects/*.nce` → reboot（呢個映像冇 `.nce`
     開機時唔會起 NCM，之後上載期間嘅 auto-reload 冇 NCE tick，唔會搶佔／panic）；
     再上載 pending 檔 → reboot → NCE 正常載入。
     （NCE 開機後就唔會再 load 新 `.nce`，所以一定要 reboot。正常程序亦係上載完 reboot。）
  3. 等板重連（斷線會自動 `POST /api/connect {"port": ...}`），再等 `sys.up_s < 60`。
  4. 送 `0xF06B` snapshot（64 px）：要 `mode == "dvd8"`、8×8 入面剛好 1 粒非黑、
     顏色係 `palette × 85 / 255` 之一 → 印 `✓ 重現成功`。

只用 Python 標準庫（3.9+）。
"""
from __future__ import annotations

import argparse
import hashlib
import json
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent
PIXEL = ROOT / "pixel"
DEFAULT_BASE = "http://127.0.0.1:8011"

# brightness=85 之下 8 隻 palette 色嘅實際 hex（同 dvd_effects 嘅 palette × 85 / 255）
SCALED_85 = {
    "551010", "552e08", "554d10", "155520",
    "104c55", "152555", "381c55", "551842",
}


def _req(base: str, method: str, path: str, body=None, timeout: float = 30.0):
    url = base.rstrip("/") + path
    headers = {"X-Actor": "example"}
    data = None
    if body is not None:
        if isinstance(body, (bytes, bytearray)):
            data = bytes(body)
            headers["Content-Type"] = "application/octet-stream"
        else:
            data = json.dumps(body).encode("utf-8")
            headers["Content-Type"] = "application/json"
    req = urllib.request.Request(url, data=data, headers=headers, method=method)
    try:
        with urllib.request.urlopen(req, timeout=timeout) as r:
            raw = r.read()
    except urllib.error.HTTPError as e:
        raise RuntimeError(
            f"HTTP {e.code} {method} {path}: {e.read().decode('utf-8', 'replace')[:400]}")
    try:
        return json.loads(raw)
    except Exception:
        return raw


def get(base, path, timeout=10):
    return _req(base, "GET", path, timeout=timeout)


def post(base, path, body=None, timeout=90):
    return _req(base, "POST", path, body if body is not None else {}, timeout=timeout)


def put_raw(base, path, data):
    return _req(base, "PUT", path, data, timeout=180)


def manifest(base) -> dict:
    r = get(base, "/api/manifest")
    return r.get("data", {}) if isinstance(r, dict) else {}


def local_files():
    return sorted(p for p in PIXEL.rglob("*") if p.is_file())


def pending_files(base, files):
    """回 (要上載嘅檔案 list, manifest)；比 size+sha256。"""
    man = manifest(base)
    out = []
    for p in files:
        remote = "/pixel/" + p.relative_to(PIXEL).as_posix()
        v = man.get(remote)
        if not isinstance(v, dict) or v.get("s") != p.stat().st_size \
                or v.get("h") != hashlib.sha256(p.read_bytes()).hexdigest():
            out.append(p)
    return out, man


def ensure_connected(base: str, port: str, timeout: float = 30.0) -> bool:
    t0 = time.time()
    while time.time() - t0 < timeout:
        try:
            info = get(base, "/api/info")
            if info.get("connected"):
                return True
        except Exception:
            pass
        try:
            post(base, "/api/connect", {"port": port, "activate": True})
        except Exception:
            pass
        time.sleep(2)
    return False


def wait_reboot(base: str, port: str, timeout: float = 150.0) -> bool:
    """等板重開：見到 connected=false 之後再 connected & sys.up_s < 60。"""
    t0 = time.time()
    saw_down = False
    while time.time() - t0 < timeout:
        time.sleep(1.5)
        try:
            info = get(base, "/api/info")
        except Exception:
            info = {}
        if not info.get("connected"):
            saw_down = True
            try:
                post(base, "/api/connect", {"port": port, "activate": True})
            except Exception:
                pass
            continue
        try:
            st = (get(base, "/api/status?keys=sys").get("data") or {}).get("sys", {})
        except Exception:
            continue
        up = st.get("up_s")
        if isinstance(up, (int, float)) and up < 60 and (saw_down or up < 30):
            print(f"  板已重開（up_s={up}、fw={st.get('fw')}、app={st.get('app')}）")
            return True
    return False


def read_snapshot(base: str):
    """0xF06B slice [0,64)：回 parsed snapshot dict（mode／seq／hex）。"""
    try:
        r = post(base, "/api/cmd", {"cmd": "0xf06b", "payload_hex": "00000040", "timeout": 8})
    except Exception:
        return None
    j = r.get("json")
    if j is not None:
        return j
    h = r.get("hex")
    if h:
        try:
            return json.loads(bytes.fromhex(h)[2:].decode("utf-8", "replace"))
        except Exception:
            return None
    return None


def verify_dvd8(base: str, timeout: float = 60.0) -> bool:
    t0 = time.time()
    last = None
    while time.time() - t0 < timeout:
        s = read_snapshot(base)
        last = s
        if isinstance(s, dict) and s.get("mode") == "dvd8" and s.get("hex"):
            h = s["hex"]
            lit = []
            for i in range(64):
                b = h[i * 8:i * 8 + 6]
                if b != "000000":
                    lit.append((i % 8, i // 8, b))
            if len(lit) == 1 and lit[0][2] in SCALED_85:
                x, y, c = lit[0]
                print(f"✓ 重現成功：mode=dvd8、seq={s.get('seq')}、"
                      f"1 粒非黑 ({x},{y}) 色={c}（亮度 85/255）")
                return True
            last = {"mode": s.get("mode"), "lit": lit[:4], "len": len(lit)}
        time.sleep(1.2)
    print(f"✗ 等唔到預期 dvd8 snapshot：{last}")
    return False


def upload_one(base, p: Path, port: str) -> bool:
    remote = "/pixel/" + p.relative_to(PIXEL).as_posix()
    for attempt in range(1, 5):
        try:
            r = put_raw(base, "/api/file?path=" + urllib.parse.quote(remote, safe="/"),
                        p.read_bytes())
            if isinstance(r, dict) and r.get("ok"):
                print(f"  ✓ {remote:<36} {r.get('size', p.stat().st_size):5d} B  sha {str(r.get('sha256', ''))[:12]}")
                return True
            print(f"  ✗ {remote}: {r}")
        except Exception as e:
            print(f"  … {remote} 第 {attempt} 次失敗：{str(e)[:140]}")
            time.sleep(4)
            info = {}
            try:
                info = get(base, "/api/info")
            except Exception:
                pass
            if not info.get("connected"):
                ensure_connected(base, port, timeout=30)
    return False


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description="上載 example/matrix-dvd8 去板＋reboot＋驗證")
    ap.add_argument("--base", default=DEFAULT_BASE,
                    help=f"WebMaster URL（預設 {DEFAULT_BASE}）")
    ap.add_argument("--port", default=None,
                    help="reboot 後要 reconnect 嘅 port（預設：/api/info 嘅 port，否則 COM5）")
    ap.add_argument("--no-reboot", action="store_true", help="只上載，唔 reboot（正常程序係要 reboot）")
    ap.add_argument("--no-verify", action="store_true", help="reboot 後唔讀 snapshot 驗證")
    args = ap.parse_args(argv)

    base = args.base.rstrip("/")
    try:
        info = get(base, "/api/info")
    except Exception as e:
        print(f"✗ 連唔到 WebMaster {base}：{e}")
        print("  先開 WebMaster（預設 http://127.0.0.1:8011），再試。")
        return 1

    port = args.port or info.get("port") or "COM5"
    if not info.get("connected"):
        print(f"… WebMaster 未 connected；試 connect {port}")
        if not ensure_connected(base, port, timeout=30):
            print(f"✗ 連唔到板（{port}）")
            return 1

    files = local_files()
    if not files:
        print(f"✗ 搵唔到 {PIXEL}")
        return 1
    pending, man = pending_files(base, files)
    print(f"本機 {len(files)} 個檔；同板上比：{len(pending)} 個要上載"
          f"（{len(files) - len(pending)} 個一致）。")

    if pending:
        nce = sorted(k for k in man if k.startswith("/pixel/effects/") and k.endswith(".nce"))
        if nce:
            # 有 NCE 運行緊：先清走 .nce 再 reboot → 呢個映像開機唔會起 NCM。
            # 咁樣之後上載嘅 auto-reload 唔會撞到 NCE tick（之前試過超支／panic）。
            print("… 板上有 .nce 運行緊：先刪 /pixel/effects/*.nce 再 reboot"
                  "（避免上載期間 auto-reload 同 NCE 搶佔）")
            for k in nce:
                try:
                    post(base, "/api/file/delete", {"path": k})
                    print("  - 刪", k)
                except Exception as e:
                    print("  - 刪唔到", k, str(e)[:100])
            try:
                post(base, "/api/reboot")
            except Exception as e:
                print("  reboot 失敗", str(e)[:100])
            if not wait_reboot(base, port):
                print("✗ 清 .nce 後等唔到重開")
                return 1
            # 重新對 manifest（.nce 已冇）；pending 會包返 .nce
            pending, man = pending_files(base, files)
            print(f"清完 .nce、重開後：{len(pending)} 個檔要上載。")

        for p in pending:
            if not upload_one(base, p, port):
                print("✗ 上載失敗；重試一次 upload.py（會跳過已一致嘅檔）。")
                return 1
        print(f"上載完成：{len(pending)}／{len(files)} 個檔。")
    else:
        print("… 板上 12 個檔已經一致：唔使再上載。")

    if args.no_reboot:
        print("（--no-reboot）未 reboot：要 reboot 先生效；之後手動 reboot，或再跑一次唔加 --no-reboot。")
        return 0

    print("reboot …")
    try:
        post(base, "/api/reboot")
    except Exception as e:
        print(f"✗ reboot 失敗：{e}")
        return 1
    if not wait_reboot(base, port):
        print("✗ 等唔到板 reboot 後重連（可睇 WebMaster 連線狀態再試）")
        return 1

    if args.no_verify:
        print("（--no-verify）唔讀 snapshot。")
        return 0
    print("等 mode dvd8 生效…")
    return 0 if verify_dvd8(base) else 1


if __name__ == "__main__":
    sys.exit(main())
