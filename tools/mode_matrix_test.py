#!/usr/bin/env python3
"""mode manager 指令／狀態 matrix test（經 WebMaster API，需 pixel content 板）。

用法：
    python3 tools/mode_matrix_test.py --base http://127.0.0.1:8011

測試會：
  · 快照 /pixel/registry.json；建立 5 個短 mode（id 3..7）之後 reload；
  · 逐條測 0x3101／0x3103／0x3105／0x3106／0x3107／0xF06D／0xF06F／0xF087；
  · 測 type／id／payload 邊界、delay、暫停、熄燈、on_end、pause 取消 pending 等；
  · 完結（正常或例外）都還原 registry、刪走臨時 mode json、reload 同設返 mode 1。

呢個 script 會改動板上資料（只係上述臨時檔）；唔會 OTA／reboot／format。
"""
from __future__ import annotations

import argparse
import json
import re
import sys
import time
import urllib.error
import urllib.parse
import urllib.request

LIST_CMD = 0x3101
LIST_RSP = 0x3102
GET_CMD = 0x3103
GET_RSP = 0x3104
SET_CMD = 0x3105
STOP_CMD = 0x3106
DETAIL_CMD = 0x3107
DETAIL_RSP = 0x3108
SHOWMODE_CMD = 0xF06D
SHOWMODE_RSP = 0xF06E
RELOAD_CMD = 0xF06F
RELOAD_RSP = 0xF070
PLAYEND_CMD = 0xF087
PLAYEND_RSP = 0xF088

MODE_TYPE_LED = 1

# id → (name, maxF, play_count, play_loop, play_interval)
MODE_DEFS = {
    3: ("mm3", 12, 1, -1, 0),
    4: ("mm4", 8, 1, -1, 0),
    5: ("mmqa", 15, 2, -1, 0),
    6: ("mmqb", 15, 1, 1, 0),
    7: ("mmqc", 15, 1, -1, 0),
}


class Wm:
    def __init__(self, base: str):
        self.base = base.rstrip("/")
        self.results: list[tuple[str, bool, str]] = []

    # ── low level ──
    def _http(self, method: str, path: str, data: bytes | None = None,
              headers: dict | None = None, timeout: float = 20.0) -> bytes:
        req = urllib.request.Request(self.base + path, data=data, method=method,
                                     headers={"X-Actor": "ai", **(headers or {})})
        with urllib.request.urlopen(req, timeout=timeout) as r:
            return r.read()

    def get_json(self, path: str, timeout: float = 10.0) -> dict:
        try:
            return json.loads(self._http("GET", path, timeout=timeout))
        except Exception as e:
            return {"ok": False, "detail": str(e)}

    def status(self, keys: str) -> dict:
        d = self.get_json("/api/status?keys=" + urllib.parse.quote(keys))
        return d.get("data") or {}

    def display(self) -> dict:
        return (self.status("display").get("display") or {})

    def cmd(self, cmd: int, payload: bytes = b"", expect: int | None = None,
            timeout: float = 4.0, retries: int = 0) -> tuple[int | None, bytes]:
        body = {
            "cmd": f"0x{cmd:04X}",
            "payload_hex": payload.hex(),
            "expect": [f"0x{x:04X}" for x in ([expect] if expect is not None else [])] or None,
            "timeout": timeout,
        }
        last = (None, b"")
        for attempt in range(retries + 1):
            req = urllib.request.Request(
                self.base + "/api/cmd", data=json.dumps(body).encode(),
                headers={"Content-Type": "application/json", "X-Actor": "ai"},
                method="POST")
            try:
                with urllib.request.urlopen(req, timeout=timeout + 8) as r:
                    d = json.loads(r.read())
            except Exception as e:
                last = (None, str(e).encode())
                d = None
            if d is not None:
                if not d.get("ok"):
                    last = (None, str(d.get("detail", "")).encode())
                else:
                    return int(str(d["cmd"]), 16), bytes.fromhex(d.get("hex", ""))
            if attempt < retries:
                time.sleep(0.08)
        return last

    def send_no_ack(self, cmd: int, payload: bytes = b"", addr: int | None = None):
        body = {"cmd": f"0x{cmd:04X}", "payload_hex": payload.hex(), "no_ack": True}
        if addr is not None:
            body["addr"] = hex(addr)
        req = urllib.request.Request(
            self.base + "/api/cmd", data=json.dumps(body).encode(),
            headers={"Content-Type": "application/json", "X-Actor": "ai"},
            method="POST")
        with urllib.request.urlopen(req, timeout=15) as r:
            return json.loads(r.read())

    def put_file(self, path: str, data: bytes) -> dict:
        req_url = self.base + "/api/file?path=" + urllib.parse.quote(path)
        req = urllib.request.Request(req_url, data=data, method="PUT",
                                     headers={"X-Actor": "ai",
                                              "Content-Type": "application/octet-stream"})
        with urllib.request.urlopen(req, timeout=30) as r:
            return json.loads(r.read())

    def put_file_retry(self, path: str, data: bytes, attempts: int = 3) -> dict | None:
        """WebMaster file upload 偶爾會漏一個 ACK（504）。等 session 30s timeout
        再整份由 BEGIN 重上；唔好中途 CHUNK 重試（offset 會對唔上）。"""
        for i in range(attempts):
            try:
                return self.put_file(path, data)
            except urllib.error.HTTPError as e:
                body = e.read().decode("utf-8", "replace")
                print(f"  upload {path}: HTTP {e.code} {body[:160]}")
                if e.code not in (400, 504):
                    raise
            except Exception as e:
                print(f"  upload {path}: {e!r}")
            if i + 1 < attempts:
                print("  wait 32s for FILE session timeout ...")
                time.sleep(32)
        return None

    def get_file(self, path: str) -> bytes | None:
        try:
            return self._http("GET", "/api/file?path=" + urllib.parse.quote(path),
                              timeout=15)
        except urllib.error.HTTPError as e:
            if e.code == 404:
                return None
            raise

    def delete_file(self, path: str) -> bool:
        data = json.dumps({"path": path}).encode()
        try:
            self._http("POST", "/api/file/delete", data=data,
                       headers={"Content-Type": "application/json"}, timeout=20)
            return True
        except Exception:
            return False

    def manifest(self) -> dict:
        d = self.get_json("/api/manifest")
        return d.get("data") or {}

    def log_tail(self, n: int = 2000, since: int = 0) -> list[dict]:
        d = self.get_json(f"/api/log/tail?n={n}&since={since}", timeout=15)
        return d.get("events") or []

    def last_seq(self) -> int:
        evs = self.log_tail(n=1)
        return int(evs[-1].get("seq", 0)) if evs else 0

    # ── result ──
    def check(self, name: str, ok: bool, detail: str = "") -> bool:
        self.results.append((name, bool(ok), detail))
        print(f"[{'PASS' if ok else 'FAIL'}] {name}" + (f" — {detail}" if detail else ""))
        return bool(ok)

    def mark(self, name: str, detail: str = ""):
        self.results.append((name, True, detail))
        print(f"[INFO] {name}" + (f" — {detail}" if detail else ""))


# ── protocol helpers ─────────────────────────────────────────────
def enc_str(s: str) -> bytes:
    b = s.encode()
    return len(b).to_bytes(2, "little") + b


def decode_json_reply(rsp: bytes):
    if rsp is None or len(rsp) < 2:
        return None
    n = int.from_bytes(rsp[:2], "little")
    try:
        return json.loads(rsp[2:2 + n].decode())
    except Exception:
        return None


def mode_list(wm: Wm, mtype: int | None = None) -> list[int]:
    payload = b"" if mtype is None else bytes([mtype])
    c, rsp = wm.cmd(LIST_CMD, payload, expect=LIST_RSP, retries=1)
    if c != LIST_RSP or len(rsp) < 2:
        return []
    n = rsp[1]
    out = []
    for i in range(n):
        off = 2 + i * 2
        if off + 2 <= len(rsp):
            out.append(rsp[off] | (rsp[off + 1] << 8))
    return out


def mode_detail(wm: Wm, mid: int) -> dict | None:
    mtype = (mid >> 8) & 0xFF or MODE_TYPE_LED
    c, rsp = wm.cmd(DETAIL_CMD, bytes([mtype, mid & 0xFF]),
                    expect=DETAIL_RSP, retries=2)
    if c != DETAIL_RSP or len(rsp) < 8:
        return None
    total_ms = int.from_bytes(rsp[2:6], "little")
    nl = int.from_bytes(rsp[6:8], "little")
    return {"type": rsp[0], "id": rsp[1], "total_ms": total_ms,
            "name": rsp[8:8 + nl].decode("utf-8", "replace")}


def mode_get(wm: Wm) -> dict | None:
    c, rsp = wm.cmd(GET_CMD, b"", expect=GET_RSP, retries=2)
    if c != GET_RSP or len(rsp) < 11:
        return None
    return {"type": rsp[0], "id": rsp[1],
            "elapsed_ms": int.from_bytes(rsp[2:6], "little"),
            "total_ms": int.from_bytes(rsp[6:10], "little"),
            "running": bool(rsp[10])}


def set_mode(wm: Wm, mid: int, delay_ms: int = 0, mtype: int = 1,
             bri: int = 255, addr: int | None = None,
             payload: bytes | None = None):
    if payload is None:
        payload = bytes([mtype, mid, delay_ms & 0xFF, (delay_ms >> 8) & 0xFF, bri])
    return wm.send_no_ack(SET_CMD, payload, addr=addr)


def stop_mode(wm: Wm, action: int | None, addr: int | None = None,
              payload: bytes | None = None):
    if payload is None:
        payload = b"" if action is None else bytes([action & 0xFF])
    return wm.send_no_ack(STOP_CMD, payload, addr=addr)


def reload_modes(wm: Wm) -> dict | None:
    c, rsp = wm.cmd(RELOAD_CMD, b"", expect=RELOAD_RSP, retries=2)
    return decode_json_reply(rsp) if c == RELOAD_RSP else None


def playend(wm: Wm, value: int | None = None) -> dict | None:
    payload = b"" if value is None else bytes([value & 0xFF])
    c, rsp = wm.cmd(PLAYEND_CMD, payload, expect=PLAYEND_RSP, retries=1)
    return decode_json_reply(rsp) if c == PLAYEND_RSP else None


def showmode(wm: Wm, payload: bytes) -> dict | None:
    c, rsp = wm.cmd(SHOWMODE_CMD, payload, expect=SHOWMODE_RSP, retries=1)
    return decode_json_reply(rsp) if c == SHOWMODE_RSP else None


# ── waits ────────────────────────────────────────────────────────
def wait_until(fn, timeout: float = 3.0, interval: float = 0.05):
    t0 = time.time()
    last = None
    while time.time() - t0 < timeout:
        last = fn()
        if last:
            return last
        time.sleep(interval)
    return last


def wait_mode(wm: Wm, mid: int, timeout: float = 3.0, running: bool | None = True):
    return wait_until(lambda: (lambda g: g if g and g["id"] == mid and
                                     (running is None or g["running"] == running) else None)(mode_get(wm)),
                      timeout)


def wait_fresh_mode(wm: Wm, mid: int, timeout: float = 4.0,
                    elapsed_max: int = 600):
    """等 0x3105／0xF06D 真正 apply 完（id 相同時唔可以只睇 id）。"""
    return wait_until(
        lambda: (lambda g: g if g and g["id"] == mid and g["elapsed_ms"] <= elapsed_max
                           and g["running"] else None)(mode_get(wm)),
        timeout)


def wait_display_state(wm: Wm, state: int, timeout: float = 3.0):
    return wait_until(lambda: (wm.display().get("mode") or {})
                      if (wm.display().get("mode") or {}).get("state") == state else None,
                      timeout)


def wait_list_has(wm: Wm, mids: list[int], timeout: float = 5.0) -> bool:
    def ok():
        ids = {i & 0xFF for i in mode_list(wm)}
        return set(mids) <= ids
    return bool(wait_until(ok, timeout, 0.15))


# ── mode files ───────────────────────────────────────────────────
def mode_json(mid: int, name: str, maxf: int, play_count: int,
              play_loop: int, play_interval: int) -> bytes:
    doc = {
        "version": 1, "id": mid, "name": name, "index": mid,
        "play_loop": play_loop, "play_count": play_count,
        "play_interval": play_interval, "maxF": maxf,
        "mapping": "matrix", "white": 0,
        "map": [{"group": "matrix.full", "effect": "breathe", "write": "rgb"}],
    }
    return (json.dumps(doc, ensure_ascii=False, indent=2) + "\n").encode()


def temp_path(mid: int) -> str:
    return f"/pixel/modes/{MODE_DEFS[mid][0]}.json"


def upload_temp_modes(wm: Wm):
    for mid, (name, maxf, pc, pl, pi) in MODE_DEFS.items():
        r = wm.put_file_retry(temp_path(mid), mode_json(mid, name, maxf, pc, pl, pi))
        if not wm.check(f"上傳 {name}.json", bool(r and r.get("ok", True)),
                        f"size={r.get('size')}"):
            return False
    return True


class Matrix:
    def __init__(self, wm: Wm):
        self.wm = wm
        self.original_registry: bytes | None = None
        self.original_modes: dict[str, bytes | None] = {}
        self.created_paths: list[str] = []
        self.list_baseline: list[int] = []

    # ── setup / cleanup ──
    def snapshot(self):
        wm = self.wm
        self.original_registry = wm.get_file("/pixel/registry.json")
        mf = wm.manifest()
        for mid in MODE_DEFS:
            p = temp_path(mid)
            if p in mf:
                self.original_modes[p] = wm.get_file(p)
                wm.delete_file(p)
            else:
                self.original_modes[p] = None
        self.list_baseline = mode_list(wm)
        # baseline 一定要有 1 / 2；temp 若之前殘留則清走再 reload
        if any((i & 0xFF) in MODE_DEFS for i in self.list_baseline):
            reload_modes(wm)
            time.sleep(0.5)
        rel = reload_modes(wm)
        wm.check("baseline reload", rel is not None, str(rel))

    def cleanup(self):
        wm = self.wm
        try:
            # 先熄燈，避免短 mode 高速 loop 嘅 log 同檔案操作爭 I/O。
            try:
                stop_mode(wm, 1)
            except Exception:
                pass
            time.sleep(0.2)
            # 1) 還原 registry（保留原檔；唔好靠上一步成敗）
            if self.original_registry is not None:
                r = wm.put_file_retry("/pixel/registry.json", self.original_registry,
                                      attempts=3)
                print("[CLEANUP] registry restore:", bool(r))
            # 2) 還原／刪除臨時 mode
            for mid in MODE_DEFS:
                wm.delete_file(temp_path(mid))
            r = reload_modes(wm)
            print("[CLEANUP] reload:", r)
            time.sleep(1.0)
            # 3) on_end 回 loop、mode 1、清走停機狀態
            playend(wm, 0)
            set_mode(wm, 1, 0)
            wait_fresh_mode(wm, 1, 4.0)
            ids = mode_list(wm)
            print("[CLEANUP] modes:", [hex(i) for i in ids])
        except Exception as e:
            print("[CLEANUP] ERR:", repr(e))

    # ── tests ──
    def t_list_detail(self):
        wm = self.wm
        ids0 = mode_list(wm)
        ids1 = mode_list(wm, 1)
        ids2 = mode_list(wm, 2)
        wm.check("0x3101 type=0 有 1/2", {0x0101, 0x0102} <= set(ids0),
                 f"n={len(ids0)} ids={[hex(i) for i in ids0]}")
        wm.check("0x3101 type=1 同 type=0", ids1 == ids0)
        wm.check("0x3101 type=2（冇 type2）＝空", ids2 == [], str(ids2))
        d1 = mode_detail(wm, 0x0101)
        d2 = mode_detail(wm, 0x0102)
        wm.check("0x3107 id1 name=breathe", bool(d1 and d1["name"] == "breathe"), str(d1))
        wm.check("0x3107 id1 total_ms=5120", bool(d1 and d1["total_ms"] == 5120), str(d1))
        wm.check("0x3107 id2 name=color", bool(d2 and d2["name"] == "color"), str(d2))
        dx = mode_detail(wm, 0x0199)
        wm.check("0x3107 唔存在 id → 空 name/0ms",
                 bool(dx and dx["name"] == "" and dx["total_ms"] == 0), str(dx))

    def t_upload_and_detail(self):
        wm = self.wm
        if not upload_temp_modes(wm):
            return False
        rel = reload_modes(wm)
        wm.check("0xF06F reload reply", bool(rel and rel.get("ok") == 1), str(rel))
        ok = wait_list_has(wm, list(MODE_DEFS), 12.0)
        if not ok:
            reload_modes(wm)
            ok = wait_list_has(wm, list(MODE_DEFS), 12.0)
        wm.check("新 mode 全部出現（3..7）", ok, str([hex(i) for i in mode_list(wm)]))
        for mid, (name, maxf, *_rest) in MODE_DEFS.items():
            d = mode_detail(wm, 0x0100 | mid)
            ok = bool(d and d["name"] == name and d["total_ms"] == maxf * 20)
            wm.check(f"detail id{mid} {name} total_ms={maxf*20}", ok, str(d))
        return True

    def t_mode_get(self):
        wm = self.wm
        set_mode(wm, 1, 0)
        g = wait_fresh_mode(wm, 1, 4)
        wm.check("0x3105 id1 → 0x3103 id1 running", bool(g), str(g))
        if not g:
            return
        wm.check("0x3103 elapsed/total 係 20ms 步數時間",
                 g["total_ms"] == 5120, str(g))
        time.sleep(0.3)
        g2 = mode_get(wm)
        wm.check("running 時 elapsed 增加", bool(g2 and g2["elapsed_ms"] > g["elapsed_ms"]),
                 str(g2))

    def t_mode_set_paths(self):
        wm = self.wm
        # 正常 5-byte type=1
        set_mode(wm, 3, 0)
        g = wait_mode(wm, 3, 3)
        wm.check("0x3105 id3 → playing id3 total=240ms",
                 bool(g and g["running"] and g["total_ms"] == 240), str(g))
        # 2-byte payload（type/id，defaults delay=0/bri=255）
        set_mode(wm, 4, payload=bytes([1, 4]))
        g = wait_mode(wm, 4, 3)
        wm.check("0x3105 2-byte payload（default delay/bri）→ id4",
                 bool(g and g["id"] == 4), str(g))
        # type=0（全部）都接受
        set_mode(wm, 3, mtype=0)
        wm.check("0x3105 type=0 接受", bool(wait_mode(wm, 3, 3)))
        # brightness 非 255：本版忽略但照轉
        set_mode(wm, 4, bri=200)
        wm.check("0x3105 brightness=200 照轉（只 warning）",
                 bool(wait_mode(wm, 4, 3)))
        # 唔存在 id
        before = mode_get(wm)
        set_mode(wm, 99, 0)
        time.sleep(0.25)
        after = mode_get(wm)
        wm.check("0x3105 id99 保持原 mode",
                 bool(before and after and after["id"] == before["id"]), str(after))
        # 未支援 type
        set_mode(wm, 3, mtype=2)
        time.sleep(0.25)
        g = mode_get(wm)
        wm.check("0x3105 type=2 保持原 mode", bool(g and g["id"] == 4), str(g))
        # 空 payload：type/id=0 → 保持
        wm.send_no_ack(SET_CMD, b"")
        time.sleep(0.25)
        g = mode_get(wm)
        wm.check("0x3105 empty payload 保持原 mode", bool(g and g["id"] == 4), str(g))

    def t_delay_and_cancel(self):
        wm = self.wm
        set_mode(wm, 1, 0)
        wait_mode(wm, 1, 3)
        t0 = time.time()
        set_mode(wm, 3, 900)
        time.sleep(0.05)
        g = mode_get(wm)
        wm.check("0x3105 delay=900 未到 → 仲係 id1",
                 bool(g and g["id"] == 1), str(g))
        time.sleep(0.4)
        g = mode_get(wm)
        wm.check("delay 中途仍然 id1（0.45s）", bool(g and g["id"] == 1), str(g))
        g = wait_until(lambda: (lambda x: x if x and x["id"] == 3 else None)(mode_get(wm)),
                       2.0, 0.05)
        wm.check("delay 到 → id3", bool(g and (time.time() - t0) >= 0.85),
                 f"elapsed_wall={time.time()-t0:.2f}s g={g}")

        # 新 command 覆蓋 pending delay
        set_mode(wm, 1, 0)
        wait_mode(wm, 1, 3)
        set_mode(wm, 3, 900)
        time.sleep(0.1)
        set_mode(wm, 2, 0)
        wm.check("delay 途中新 0x3105 即刻換到 id2", bool(wait_mode(wm, 2, 2)))
        time.sleep(1.0)
        g = mode_get(wm)
        wm.check("被覆蓋嘅舊 pending 唔會之後生效（仍然 id2）",
                 bool(g and g["id"] == 2), str(g))

        # pause 取消 pending delay
        set_mode(wm, 1, 0)
        wait_mode(wm, 1, 3)
        set_mode(wm, 3, 900)
        time.sleep(0.1)
        stop_mode(wm, 0)
        st = wait_display_state(wm, 1, 2)
        wm.check("delay 途中 pause → state=1", bool(st), str(wm.display().get("mode")))
        time.sleep(1.0)
        g = mode_get(wm)
        wm.check("pause 取消 pending：仍然 paused/id1",
                 bool(g and g["id"] == 1 and not g["running"]), str(g))
        set_mode(wm, 4, 0)
        wm.check("pause 之後 set → 恢復 playing", bool(wait_mode(wm, 4, 3)))

    def t_stop(self):
        wm = self.wm
        set_mode(wm, 1, 0)
        wait_mode(wm, 1, 3)
        s0 = wm.display().get("mode") or {}
        stop_mode(wm, 0)
        st = wait_display_state(wm, 1, 3)
        wm.check("0x3106 action=0 → pause state=1", bool(st),
                 str(wm.display().get("mode")))
        g1 = mode_get(wm)
        time.sleep(0.35)
        g2 = mode_get(wm)
        wm.check("pause 保留 mode id、running=0",
                 bool(g1 and g2 and g1["id"] == 1 and not g1["running"] and
                      g2["id"] == 1 and not g2["running"]), f"{g1} {g2}")
        wm.check("pause steps 凍結",
                 bool(g1 and g2 and g1["elapsed_ms"] == g2["elapsed_ms"]),
                 f"{g1} {g2}")
        # 空 payload stop = action 0（pause）
        set_mode(wm, 2, 0)
        wait_mode(wm, 2, 3)
        wm.send_no_ack(STOP_CMD, b"")
        st = wait_display_state(wm, 1, 2)
        wm.check("0x3106 empty payload → pause", bool(st), str(wm.display().get("mode")))
        # resume
        set_mode(wm, 2, 0)
        wm.check("pause 後 set 返 → running", bool(wait_mode(wm, 2, 3)))
        # off
        stop_mode(wm, 1)
        g = wait_until(lambda: (lambda x: x if x and x["id"] == 0 else None)(mode_get(wm)),
                       3, 0.05)
        wm.check("0x3106 action=1 → id0", bool(g), str(g))
        wm.check("off state=2", bool(wait_display_state(wm, 2, 2)))
        g = mode_get(wm)
        wm.check("off 清 elapsed/total/running",
                 bool(g and g["elapsed_ms"] == 0 and g["total_ms"] == 0 and
                      not g["running"]), str(g))
        set_mode(wm, 4, 0)
        wm.check("off 後 set 恢復", bool(wait_mode(wm, 4, 3)))
        # 重複 off 唔會壞
        stop_mode(wm, 1)
        time.sleep(0.2)
        stop_mode(wm, 1)
        time.sleep(0.2)
        g = mode_get(wm)
        wm.check("重複 off 都穩定 id0", bool(g and g["id"] == 0), str(g))
        set_mode(wm, 1, 0)
        wm.check("重複 off 後 set 恢復", bool(wait_mode(wm, 1, 3)))

    def t_broadcast(self):
        wm = self.wm
        set_mode(wm, 1, 0)
        wait_fresh_mode(wm, 1, 4)
        stop_mode(wm, 0, addr=0xFFFF)
        st = wait_display_state(wm, 1, 3)
        wm.check("broadcast 0x3106 pause（addr=0xFFFF）→ state=1",
                 bool(st), str(wm.display().get("mode")))
        set_mode(wm, 2, 0)
        wait_fresh_mode(wm, 2, 4)
        set_mode(wm, 3, 0, addr=0xFFFF)
        g = wait_until(lambda: (lambda x: x if x and x["id"] == 3 else None)(mode_get(wm)),
                       3, 0.05)
        wm.check("broadcast 0x3105 set id3（addr=0xFFFF）生效", bool(g), str(g))
        # 0x3102／0x3108 係 reply opcode；local 目錄唔會被遠端 feed 覆蓋
        before = mode_list(wm)
        wm.send_no_ack(0x3102, bytes([1, 1, 1, 0]))
        wm.send_no_ack(0x3108, bytes([1, 99, 0, 0, 0, 0, 0, 0]))
        time.sleep(0.2)
        wm.check("0x3102／0x3108 feed 被 local source 忽略", mode_list(wm) == before,
                 str([hex(i) for i in before]))

    def t_showmode(self):
        wm = self.wm
        set_mode(wm, 1, 0)
        wait_mode(wm, 1, 3)
        r = showmode(wm, bytes([3]))
        wm.check("0xF06D id3 → JSON ok/queued=3",
                 bool(r and r.get("ok") == 1 and r.get("queued") == 3), str(r))
        wm.check("0xF06D 1-byte → 轉 id3", bool(wait_mode(wm, 3, 3)))
        # 2-byte id（u16 raw mode id）
        r = showmode(wm, (4).to_bytes(2, "little"))
        wm.check("0xF06D 2-byte id=4 → JSON ok=4",
                 bool(r and r.get("ok") == 1 and r.get("queued") == 4), str(r))
        wm.check("0xF06D 2-byte → 轉 id4", bool(wait_mode(wm, 4, 3)))
        r = showmode(wm, bytes([99]))
        wm.check("0xF06D 唔存在 → err mode_not_found",
                 bool(r and r.get("err") == "mode_not_found"), str(r))
        r = showmode(wm, b"")
        wm.check("0xF06D 空 payload → err mode_id",
                 bool(r and r.get("err") == "mode_id"), str(r))

    def t_playend(self):
        wm = self.wm
        r = playend(wm, None)
        wm.check("0xF087 查詢 → loop/v0", bool(r and r.get("v") == 0), str(r))
        r = playend(wm, 1)
        wm.check("0xF087 設 next → v1", bool(r and r.get("v") == 1), str(r))
        r = playend(wm, None)
        wm.check("0xF087 再查 → next/v1", bool(r and r.get("v") == 1), str(r))
        r = playend(wm, 3)
        wm.check("0xF087 非法 3 → err on_end", bool(r and r.get("err") == "on_end"), str(r))
        r = playend(wm, None)
        wm.check("0xF087 非法之後值保持 1", bool(r and r.get("v") == 1), str(r))
        r = playend(wm, 2)
        wm.check("0xF087 設 stop → v2", bool(r and r.get("v") == 2), str(r))
        r = playend(wm, 0)
        wm.check("0xF087 設 loop → v0", bool(r and r.get("v") == 0), str(r))

    def t_on_end_stop_loop_next(self):
        wm = self.wm
        # loop: short id3 自動重播（log 見到 "重播 mode：mm3"）
        playend(wm, 0)
        base = wm.last_seq()
        set_mode(wm, 3, 0)
        wait_mode(wm, 3, 3)
        replayed = wait_until(lambda: any("重播 mode：mm3" in (e.get("text") or "")
                                           for e in wm.log_tail(since=base)),
                              2.5, 0.15)
        wm.check("on_end=loop：mm3 完結自己重播", bool(replayed))
        # stop
        playend(wm, 2)
        set_mode(wm, 3, 0)
        st = wait_display_state(wm, 2, 3)
        wm.check("on_end=stop → state=2", bool(st), str(wm.display().get("mode")))
        g = mode_get(wm)
        wm.check("on_end=stop：mode id 保留、running=0，elapsed=total",
                 bool(g and g["id"] == 3 and not g["running"] and
                      g["elapsed_ms"] == g["total_ms"]), str(g))
        time.sleep(0.3)
        g2 = mode_get(wm)
        wm.check("on_end=stop：凍結唔前進", bool(g2 and g2["elapsed_ms"] == g["elapsed_ms"]),
                 str(g2))
        playend(wm, 0)
        set_mode(wm, 4, 0)
        wm.check("stop 狀態之後 set → 恢復", bool(wait_mode(wm, 4, 3)))
        # 準備 registry list，on_end=next
        if self.original_registry is not None:
            reg = json.loads(self.original_registry)
            reg["auto_play"] = False
            reg["on_end"] = "next"
            reg["hold_ms"] = 0
            reg["list"] = ["mm3", "mm4"]
            wm.put_file_retry("/pixel/registry.json", json.dumps(reg).encode())
        r = reload_modes(wm)
        time.sleep(0.6)
        wait_list_has(wm, [3, 4], 5)
        # reload 後 on_end 由 registry next 覆蓋，0xF087 查一查
        r = playend(wm, None)
        wm.check("reload 後 on_end 跟 registry = next", bool(r and r.get("v") == 1), str(r))
        base = wm.last_seq()
        set_mode(wm, 3, 0)
        wait_mode(wm, 3, 3)
        switched = wait_until(lambda: any("mm3 → mm4" in (e.get("text") or "")
                                            for e in wm.log_tail(since=base)),
                              3.0, 0.15)
        wm.check("on_end=next（single queue）→ mm3 → mm4", bool(switched),
                 "log line auto_play mm3 → mm4")
        # 完結還原 on_end=loop（cleanup 亦會做）
        playend(wm, 0)

    def t_reload_self_fetch(self):
        wm = self.wm
        r = reload_modes(wm)
        wm.check("0xF06F reload JSON ok", bool(r and r.get("ok") == 1), str(r))
        time.sleep(0.5)
        # 0xF086 目錄 reload（由 disk 讀 modes.ncst）
        c, rsp = wm.cmd(0xF086, b"", expect=0xF086, retries=1)
        j = decode_json_reply(rsp) if c == 0xF086 else None
        wm.check("0xF086 catalog reload reply", bool(j and j.get("ok") == 1), str(j))
        # 0xF085 自己 fetch（會把 source 變 remote）；之後 reload 還原 local
        c, rsp = wm.cmd(0xF085, b"", expect=0xF085, timeout=20.0, retries=1)
        j = decode_json_reply(rsp) if c == 0xF085 else None
        wm.check("0xF085 self-fetch reply n>0", bool(j and j.get("ok") == 1 and
                                                      j.get("n", 0) > 0), str(j))
        c2, _ = wm.cmd(0xF086, b"", expect=0xF086, retries=1)
        wm.check("self-fetch 之後 0xF086 可讀", c2 == 0xF086)
        reload_modes(wm)
        wait_until(lambda: wm.status("cfg").get("modes", {}) is not None, 2)
        # 經 manifest 確認 source local（cfg 的 modes 未必有 src；只要求 list 正常）
        wm.check("self-fetch 之後 reload 名單仍在",
                 wait_list_has(wm, [1, 2], 4),
                 str([hex(i) for i in mode_list(wm)]))

    def t_mirror_health(self):
        wm = self.wm
        set_mode(wm, 3, 0)
        wait_fresh_mode(wm, 3, 4)
        time.sleep(0.5)
        base = wm.last_seq()
        time.sleep(0.8)
        evs = wm.log_tail(n=1500, since=base)
        lines = [e.get("text") or "" for e in evs if e.get("type") != "frame"]
        stop_flood = sum("mode mirror ev=0x20" in t for t in lines)
        eff_resync = sum("px_effect" in t and "mode mirror ev=0x02" in t
                         for t in lines)
        eff_steps = sum("px_effect: mode self-step" in t for t in lines)
        ui_steps = sum("ui_spec: mode self-step" in t for t in lines)
        ui_mirror_events = sum("ui_spec: mode mirror ev=" in t for t in lines)
        wm.check("mirror：loop 中 effect 自己數步（有 self-step）", eff_steps >= 1,
                 f"count={eff_steps}")
        wm.check("mirror：LVGL 唔再用 elapsed 造 self-step", ui_steps == 0,
                 f"count={ui_steps}")
        wm.check("mirror：LVGL mirror 跟 manager token 有更新",
                 ui_mirror_events >= 1, f"count={ui_mirror_events}")
        wm.check("mirror：冇 STOP-event 洪水", stop_flood == 0, f"count={stop_flood}")
        wm.check("mirror：effect 正常同 mode 重播冇 RESYNC", eff_resync == 0,
                 f"count={eff_resync}")
        # LVGL follower 的 token 更新應該喺 manager apply_done（log "mode 步數"）之後
        # 一個 UI tick 內；用 uptime 對比，量化實際延遲。
        def _uptime(text):
            m = re.search(r"\((\d+)\)", text)
            return int(m.group(1)) if m else None

        mgr_times = [_uptime(t) for t in lines
                     if "px_content: mode 步數：" in t and _uptime(t) is not None]
        ui_times = [_uptime(t) for t in lines
                    if "ui_spec: mode mirror ev=" in t and "token=" in t
                    and _uptime(t) is not None]
        lags = []
        for ut in ui_times:
            prev = [mt for mt in mgr_times if mt <= ut]
            if prev:
                lags.append(ut - max(prev))
        wm.mark("LVGL mirror token lag (ms) from latest mode-apply log", str(lags))
        if lags:
            wm.check("mirror：LVGL token 更新 delay ≤ 100ms", max(lags) <= 100,
                     f"max={max(lags)} lags={lags}")
        wm.mark("mirror log window", f"lines={len(lines)} self_effect={eff_steps} "
                                   f"self_ui={ui_steps} ui_events={ui_mirror_events} "
                                   f"eff_resync={eff_resync} stop={stop_flood} "
                                   f"lag_ms={lags}")

    def t_auto_play_queue(self):
        wm = self.wm
        if self.original_registry is None:
            return
        reg = json.loads(self.original_registry)
        reg.update({"auto_play": True, "on_end": "loop", "hold_ms": 0,
                    "list": ["mmqa", "mmqb", "mmqc"]})
        wm.put_file_retry("/pixel/registry.json", json.dumps(reg).encode())
        stop_mode(wm, 1)
        time.sleep(0.4)
        base = wm.last_seq()
        r = reload_modes(wm)
        wm.check("auto_play：reload reply", bool(r and r.get("ok") == 1), str(r))
        # reload 可能重覆 scan 兩次（現有行為），要等佢真正選 queue 兼跑幾個 cycle。
        seen: set[str] = set()
        mode_seq: list[int] = []
        last_id = 0
        deadline = time.time() + 12.0
        while time.time() < deadline:
            evs = wm.log_tail(n=4000, since=base)
            for e in evs:
                if e.get("type") != "frame":
                    seen.add(e.get("text") or "")
            text = "\n".join(seen)
            g = mode_get(wm)
            if g and g.get("id") and g["id"] != last_id:
                last_id = g["id"]
                mode_seq.append(last_id)
            if ("auto_play：mmqa → mmqb" in text and
                    "auto_play：mmqb → mmqc" in text and
                    "auto_play：mmqc → mmqa" in text and
                    "重播 mode：mmqa（第 2 次" in text):
                break
            time.sleep(0.15)
        text = "\n".join(seen)
        # log 可能因 serial 丢；以 mode_get polling 的 id 序列做第二證據。
        poll_ok = False
        for i in range(len(mode_seq) - 3):
            if mode_seq[i:i + 4] == [5, 6, 7, 5]:
                poll_ok = True
                break
        first_ok = ("auto_play：mmqa → mmqb" in text) or poll_ok
        second_ok = ("auto_play：mmqb → mmqc" in text) or poll_ok
        third_ok = ("auto_play：mmqc → mmqa" in text) or poll_ok
        wm.check("auto_play=1：由 list[0] mmqa 開始（registry queue）", first_ok,
                 f"logs={'auto_play：mmqa → mmqb' in text} poll={mode_seq}")
        wm.check("queue 次序 auto_play mmqb → mmqc", second_ok,
                 f"logs={'auto_play：mmqb → mmqc' in text} poll={mode_seq}")
        wm.check("queue 循環回 mmqc → mmqa", third_ok,
                 f"logs={'auto_play：mmqc → mmqa' in text} poll={mode_seq}")
        wm.check("play_count=2：mmqa 有第 2 次重播",
                 "重播 mode：mmqa（第 2 次" in text,
                 "log line found" if "重播 mode：mmqa（第 2 次" in text else "missing")
        # play_loop=1 嘅 mmqb 第二圈要跳過（pass 2 嘅 mmqa 之後直接 mmqc）
        more_deadline = time.time() + 5.0
        while time.time() < more_deadline:
            evs = wm.log_tail(n=4000, since=base)
            for e in evs:
                if e.get("type") != "frame":
                    seen.add(e.get("text") or "")
            text = "\n".join(seen)
            if "auto_play：mmqa → mmqc" in text:
                break
            time.sleep(0.4)
        wm.check("play_loop=1：pass 2 mmqa 之後跳過 mmqb → mmqc",
                 "auto_play：mmqa → mmqc" in text,
                 "log line found" if "auto_play：mmqa → mmqc" in text else "missing")

    def run(self):
        wm = self.wm
        self.snapshot()
        self.t_list_detail()
        self.t_reload_self_fetch()
        if self.t_upload_and_detail():
            self.t_mode_get()
            self.t_mode_set_paths()
            self.t_delay_and_cancel()
            self.t_stop()
            self.t_showmode()
            self.t_playend()
            self.t_on_end_stop_loop_next()
            self.t_broadcast()
            self.t_mirror_health()
            self.t_auto_play_queue()


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", default="http://127.0.0.1:8011")
    args = ap.parse_args()
    wm = Wm(args.base)
    m = Matrix(wm)
    try:
        m.run()
    except Exception as e:
        import traceback
        traceback.print_exc()
        wm.check("matrix 例外", False, repr(e))
    finally:
        m.cleanup()
    failed = [(n, d) for n, ok, d in wm.results if not ok]
    print(f"\nRESULT: {len(wm.results)-len(failed)}/{len(wm.results)} passed"
          + (f"; FAIL: {failed}" if failed else ""))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
