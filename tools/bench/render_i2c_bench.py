#!/usr/bin/env python3
"""render_task × I2C 阻塞時間模型（唔使硬件；用真機 baseline 校準）。

用途：喺未接 PCA9685 之前，估算「render_task 喺 push loop 同步寫 I2C」
會唔會食晒 20 ms 節拍／影響 FPS／有冇 CPU 空閒時間。

模型對應 firmware/components/tasks/render_task/nc_render_task.c：
  · 節拍：esp_timer 每 period_us=20 ms 給 tick（system.json frame_interval_ms）。
  · pixel_encode_task 每個 tick：ready queue 有位＋環有新格 → encode（CPU）
    → xQueueSend(ready)。queue 容量 NC_PX_MAX_LANES*2 = 16；環 3 格。
  · render_task push loop：xQueueReceive(ready) → 後端 submit()。
    PCA9685 backend 嘅 submit() 係同步 i2c_master_transmit() → 會 block 呢個
    task 直到 I2C bytes 送完（IDF 內部用 interrupt＋semaphore，唔係 busy-wait）。
  · 所以 render_task 喺 tx_us 期間「task blocked」（CPU 可以跑其他 task），
    但 render_task 自己唔可以收下一格；如果 tx_us > 每 tick 可用時間，
    ready queue／環會頂爆 → starve／drop → 真正輸出 FPS 跌。

Baseline（2026-12-22 Matrix-LED-Textkit／I80 64px，真機 0xF079）：
  period_us=20000、encode_us=625、I80 submit_us=60、late=0、F082 avg≈19999。

pca_tx_us() 係 **block write**：每塊一次 address + reg 0x06 + 64 data
（auto-increment、一次過 16 個 channel）；**冇**逐 channel 寫 address/header。
所以 66 bytes 已經係「唔逐 channel 設定、節省頭時間」嘅計法；初始化
MODE1／prescale 只寫一次，唔計入每 frame。
"""
from __future__ import annotations

import argparse
from collections import deque
from dataclasses import dataclass

# 真機 baseline（見 module docstring）
PERIOD_US = 20_000
ENCODE_US = 625
RING_SLOTS = 3
READY_Q = 16              # NC_PX_MAX_LANES(8) * 2
BASE_TX_US = 60           # I80：submit 只係起 DMA，唔等線速


def pca_tx_us(baud: int, devices: int = 1, channels: int = 16,
              overhead_us: int = 0, broadcast: bool = False) -> int:
    """PCA9685 一次「register 0x06 起寫 4×channels bytes」嘅 I2C 線速時間。

    每個 byte（address/reg/data）連 ACK = 9 bits；start/stop 約 2 bits（忽略）。
    devices>1 = 同一 frame 順序寫多塊 PCA（每塊自己 address+reg+data）。
    broadcast=True = ALLCALL 0x70 一次寫，所有 PCA 同時收同一份 64-byte
    （舊 mpy address:["0xFF"]）；wire time 同 devices 數無關。
    一般「每塊獨立 address、block write」係 broadcast=False，wire time = 66B×N。
    """
    ch = max(1, min(16, channels))
    bytes_per_dev = 2 + ch * 4            # addr byte + 06 reg + 4 B/ch
    bits = bytes_per_dev * 9 * (1 if broadcast else max(1, devices))
    return int(round(bits * 1_000_000 / baud)) + overhead_us


@dataclass
class Result:
    name: str
    tx_us: int
    frames: int
    fps: float
    f082_us: int
    nonew: int
    qfull: int
    drops: int
    max_backlog: int
    blocked_pct: float
    spin_cpu_pct: float


def simulate(name: str, tx_us: int, duration_s: float = 60.0) -> Result:
    ticks = int(duration_s * 1_000_000 / PERIOD_US)
    duration_us = ticks * PERIOD_US
    ring = 0
    ready: deque[int] = deque()
    server_free = 0
    frames = 0
    nonew = qfull = drops = 0
    blocked = 0
    max_backlog = 0

    def advance(limit: int) -> None:
        """render push loop 盡量收 ready；submit 需要 tx_us（blocking）。"""
        nonlocal server_free, frames, blocked
        while ready:
            start = max(server_free, ready[0])
            if start > limit:
                break
            ready.popleft()
            server_free = start + tx_us
            frames += 1
            blocked += tx_us
            if server_free > limit:
                break

    for i in range(ticks):
        t = i * PERIOD_US
        advance(t)                         # 處理之前已 ready 嘅格
        # 生產者（paint）：每 tick 嘗試交一格；環滿就 drop。
        if ring < RING_SLOTS:
            ring += 1
        else:
            drops += 1
        # pixel_encode_task：queue 要先有位才 acquire（同 lane_encode 一樣）。
        if len(ready) >= READY_Q:
            qfull += 1
        elif ring == 0:
            nonew += 1
        else:
            ring -= 1
            ready.append(t + ENCODE_US)    # encode 625 µs 後 ready
            max_backlog = max(max_backlog, len(ready))
        advance(t + PERIOD_US)             # 下個 tick 前，render 可即刻開工

    advance(duration_us)
    return Result(
        name=name, tx_us=tx_us, frames=frames,
        fps=frames / (duration_us / 1_000_000),
        f082_us=PERIOD_US,                 # encode tick 仍每 20 ms 醒（唔代表輸出 FPS）
        nonew=nonew, qfull=qfull, drops=drops, max_backlog=max_backlog,
        blocked_pct=100.0 * blocked / duration_us,
        spin_cpu_pct=100.0 * blocked / duration_us,  # 若 driver 係 busy-wait 嘅上限
    )


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--seconds", type=float, default=60.0)
    args = ap.parse_args()
    rows = [
        simulate("baseline I80 64px（submit 60 µs）", BASE_TX_US, args.seconds),
        simulate("PCA 1×16ch @ 1 MHz", pca_tx_us(1_000_000), args.seconds),
        simulate("PCA 1×16ch @ 400 kHz", pca_tx_us(400_000), args.seconds),
        simulate("PCA 1×16ch @ 100 kHz", pca_tx_us(100_000), args.seconds),
        simulate("PCA 1ch @ 400 kHz（6 bytes）", pca_tx_us(400_000, channels=1), args.seconds),
        simulate("PCA 2 塊 block/獨立 addr @ 100 kHz", pca_tx_us(100_000, devices=2), args.seconds),
        simulate("PCA 4 塊 block/獨立 addr @ 400 kHz", pca_tx_us(400_000, devices=4), args.seconds),
        simulate("PCA 4 塊 block/獨立 addr @ 100 kHz", pca_tx_us(100_000, devices=4), args.seconds),
        simulate("PCA 10 塊 ALLCALL @ 100 kHz",
                 pca_tx_us(100_000, devices=10, broadcast=True), args.seconds),
        simulate("PCA 10 塊 ALLCALL @ 400 kHz",
                 pca_tx_us(400_000, devices=10, broadcast=True), args.seconds),
        simulate("PCA 10 塊 block/獨立 addr @ 400 kHz", pca_tx_us(400_000, devices=10), args.seconds),
        simulate("PCA 10 塊 block/獨立 addr @ 100 kHz", pca_tx_us(100_000, devices=10), args.seconds),
    ]
    print(f"render_task 20 ms tick／encode {ENCODE_US} µs／ring {RING_SLOTS}／"
          f"ready queue {READY_Q}；模擬 {args.seconds:g} s\n")
    print(f"{'scenario':32} {'tx/frame':>9} {'output fps':>10} {'max backlog':>11}"
          f" {'nonew':>6} {'qfull':>5} {'drops':>5} {'blocked%':>8} {'spinCPU%':>8}")
    print("-" * 108)
    for r in rows:
        print(f"{r.name:32} {r.tx_us/1000:8.2f}ms {r.fps:10.2f} {r.max_backlog:11d}"
              f" {r.nonew:6d} {r.qfull:5d} {r.drops:5d} {r.blocked_pct:7.1f}%"
              f" {r.spin_cpu_pct:7.1f}%")
    print("\n讀法：")
    print("• blocked% = render_task 喺 I2C 等 ACK/送 bytes 嘅 task-blocked 時間比例。")
    print("  IDF i2c_master_transmit 用 interrupt＋semaphore 等，唔會 busy-wait；"
          "呢段時間 CPU 可以跑其他 task／idle。")
    print("• spinCPU% = 如果 driver 改成 busy-wait 嘅 CPU 佔用（對照用，唔係實際）。")
    print("• F082（encode tick）仍會報 ~20 ms／50 fps，即使 qfull／drops 已經出現；"
          "真正 FPS 要睇 render.frames／submitted 增量。")
    print("• 結論（1 塊 16ch @400k）：tx≈1.49 ms，遠低於 20 ms；50 fps 不變，"
          "render task 只 blocked 約 7.4% 時間，其餘時間 CPU／task 可做其他工作。")
    print("• ALLCALL（0x70）＝一次 66-byte 寫，所有 PCA 收同一份 64-byte；wire time "
          "同 devices 數無關（舊 mpy address:[\"0xFF\"]）。unique＝每塊獨立 address，"
          "每 frame 要逐塊寫，wire time × devices。")
    print("• 以上全部係 block write（16ch 一次 64B，唔逐 channel 寫 header）；"
          "per-channel 會係 16×(addr+reg+4B)≈96B，慢約 45%。")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
