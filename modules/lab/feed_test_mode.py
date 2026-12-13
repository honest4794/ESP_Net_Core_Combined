#!/usr/bin/env python3
"""餵一個「測試用模式」落 CP 面板（NC4 0x3102／0x3108），令倒數卡有嘢可以倒。

為什麼要一支工具：
  · 面板 factory reset 之後 /data 冇 mode，計時卡永遠 00:00 待機；
  · 真 mode 要 `/pixel/modes/*.json`＋map／effects 成套（檔案上載）；
  · 但「模式目錄」本身可以純 RAM 餵：0x3102 清單（id 列表）＋ 0x3108 細節
    （total_ms＋名）——協議上兩者都冇回覆，所以要 no_ack。

用法（WebMaster 要開住、連住板）：
    python3 modules/lab/feed_test_mode.py --seconds 30
    python3 modules/lab/feed_test_mode.py --seconds 90 --name 測試長模式 --id 3
    python3 modules/lab/feed_test_mode.py --list        # 只查目前目錄

之後：
    · 面板模式卡會即刻更新（device log：`模式目錄已更新（gen=N、N 筆）`）；
    · display-only build（production CP-F）計時卡會用目錄長度做預覽倒數；
    · 有 pixel 管線嘅 build（ModeTest）計時卡跟真播放步數，要真 mode 檔先會倒。
"""
from __future__ import annotations

import argparse
import json
import sys
import urllib.error
import urllib.request


def api(host: str, path: str, body: dict | None = None, timeout: float = 15.0):
    url = f"http://{host}{path}"
    data = None
    headers = {}
    if body is not None:
        data = json.dumps(body).encode()
        headers["Content-Type"] = "application/json"
    req = urllib.request.Request(url, data=data, headers=headers,
                                 method="POST" if body is not None else "GET")
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return json.loads(r.read().decode())


def send(host: str, cmd: int, payload: bytes) -> dict:
    """0x3102／0x3108 協議明定冇回覆 → 用 no_ack（server 直接放行，唔會等 timeout）。"""
    return api(host, "/api/cmd", {"cmd": hex(cmd), "payload_hex": payload.hex(),
                                  "no_ack": True})


def query(host: str, cmd: int, payload: bytes) -> dict:
    return api(host, "/api/cmd", {"cmd": hex(cmd), "payload_hex": payload.hex()})


def mode_id(mode_type: int, mid: int) -> int:
    return ((mode_type if mode_type else 1) << 8) | (mid & 0xFF)


def list_modes(host: str) -> list[int]:
    r = query(host, 0x3101, bytes([0]))          # type 0 = 全部
    hexs = r.get("hex") or ""
    raw = bytes.fromhex(hexs)
    if len(raw) < 2:
        return []
    count = raw[1]
    return [raw[2 + i * 2] | (raw[3 + i * 2] << 8) for i in range(count)
            if 2 + i * 2 + 1 < len(raw)]


def feed(host: str, name: str, seconds: float, mode_type: int, mid: int,
         keep_existing: bool) -> int:
    ids = list_modes(host) if keep_existing else []
    new_id = mode_id(mode_type, mid)
    if new_id not in ids:
        ids.append(new_id)

    # 0x3102：type u8, count u8, id u16 LE × count
    payload = bytes([mode_type & 0xFF, len(ids)]) + b"".join(
        int(i).to_bytes(2, "little") for i in ids)
    send(host, 0x3102, payload)

    # 0x3108：type u8, mode_id u8, total_ms u32 LE, name str_u16
    nb = name.encode("utf-8")
    detail = (bytes([mode_type & 0xFF, mid & 0xFF])
              + int(round(seconds * 1000)).to_bytes(4, "little")
              + len(nb).to_bytes(2, "little") + nb)
    send(host, 0x3108, detail)
    return new_id


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default="127.0.0.1:8011", help="WebMaster 位址")
    ap.add_argument("--name", default="測試模式", help="模式名（utf-8）")
    ap.add_argument("--seconds", type=float, default=30.0, help="模式長度（秒）")
    ap.add_argument("--type", type=int, default=1, help="mode_type：1=LED 2=SERVO 3=AUDIO")
    ap.add_argument("--id", type=int, default=1, help="mode_id（u8）")
    ap.add_argument("--replace", action="store_true",
                    help="只留呢一隻（預設保留目錄現有嘅 mode）")
    ap.add_argument("--list", action="store_true", help="只查目錄")
    args = ap.parse_args(argv)

    try:
        if args.list:
            ids = list_modes(args.host)
            print(f"目錄：{len(ids)} 筆 " + " ".join(f"0x{i:04X}" for i in ids))
            return 0

        mid = feed(args.host, args.name, args.seconds, args.type, args.id,
                   keep_existing=not args.replace)
        ids = list_modes(args.host)
        print(f"已餵：0x{mid:04X}「{args.name}」{args.seconds:g} s")
        print(f"目錄：{len(ids)} 筆 " + " ".join(f"0x{i:04X}" for i in ids))
        if mid not in ids:
            print("⚠ 目錄冇見到啱啱餵嗰隻 —— 睇 device log 嘅 MODE_LIST／MODE_DETAIL feed。",
                  file=sys.stderr)
            return 1
        return 0
    except urllib.error.URLError as e:
        print(f"連唔到 WebMaster（{args.host}）：{e}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
