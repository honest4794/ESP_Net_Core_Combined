# PCA9685 async LED output Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `LED_PCA9685` 的 16ch×12-bit 播放由一個 write-only worker 送出，`render_task` 只做非阻塞 copy+handoff（唔再等 I2C ACK／reply）；需要 reply 的 I2C（scan/read）繼續留在 `drv_i2c` 控制通道，唔進入 render_task。

**Architecture:** 沿用 pixel 四層／render_task push loop；新增 `pca` 後端（`nc_pixel_backend_pca.c`）。後端 `submit()` 將已編碼的 16ch（每塊 64B）複製入 snapshot queue 即返回；獨立 `pca_w` task（core0）逐塊 block-write（1 address + reg 0x06 + 64 data = 66 bytes），唔等 reply，錯誤只計數。`render_task` 嘅 ring slot 喺 copy 後即可 reclaim；writer 落後時 latest-wins/drop，不阻塞其他 lane。控制路徑 `drv_i2c` 的 `scan`/`read_reg` 留在 decode/hw_action，另一條 channel。

**Tech Stack:** ESP-IDF 6.1 `esp_driver_i2c`、FreeRTOS、現有 `nc_px_backend_t` / `nc_px_ring` / `nc_cfg_device` / `ncportgen`。

---

## Flow

```
effect -> paint -> encode(prd ring) -> render_task push
                                        │ lane_submit (pca backend)
                                        │ copy 64B×N → snapshot queue (non-blocking)
                                        │ reclaim ring immediately
                                        ▼
                                   pca_w task (core0)
                                     ├ board 0: i2c addr+0x06+64B
                                     ├ board 1: ...
                                     └ errors counted; drop old frames if behind

I2C control/reply (另一 channel，唔喺 render_task):
  hw_action 0x1402 type=3 → drv_i2c scan
  sensor/UI read/write → drv_i2c read_reg/write_reg (sync)
```

## Tasks

### Task 1: `drv_pca9685` device driver

**Files:**
- Create: `firmware/components/driver/drv_pca9685/CMakeLists.txt`
- Create: `firmware/components/driver/drv_pca9685/include/nc_pca9685.h`
- Create: `firmware/components/driver/drv_pca9685/nc_pca9685.c`
- Create: `tools/hosttest/pca_test/pca_test.c`, `tools/hosttest/pca_test/run.sh`

- [ ] **Step 1: Host test for register encoding**
  - Test: `nc_pca9685_put_duty(0)` → `00 00 00 10`; `put_duty(4095)` → `00 10 00 00`;
    `put_duty(2048)` → `00 00 00 08`; 16 channels → 64-byte buffer; reg byte `0x06`.
  - Test: `nc_pca9685_prescale(1000)` == 5; `prescale(50)` == 121; clamp 1..255.

```c
void nc_pca9685_put_duty(uint8_t out[4], uint16_t duty); /* 12-bit clamp */
uint8_t nc_pca9685_prescale(uint16_t pwm_hz);
```

- [ ] **Step 2: Run test (must fail before implementation)** → implement → run pass.

- [ ] **Step 3: Driver API** (`nc_pca9685.h`)

```c
esp_err_t nc_pca9685_init(int bus, uint8_t addr, uint16_t pwm_hz);
esp_err_t nc_pca9685_write(const uint8_t *duty12, uint8_t nch, uint32_t *out_us);
```

`init`: MODE1 `0x31` (SLEEP|AI|ALLCALL) → PRESCALE `0xFE` → MODE1 `0xA1` → 500µs;
`write`: build `buf[1+4*nch]` = `{0x06, ch0..ch(nch-1)}` and call
`nc_i2c_drv_write(bus, addr, buf, 1+4*nch)`; 16ch = 65 data bytes + address = 66 wire bytes.
No readback needed for LED path.

- [ ] **Step 4: Build Matrix** (`make.py build ...`) → commit Task 1.

### Task 2: `LED_PCA9685` config parse + generator

**Files:**
- Modify: `firmware/components/sys/config/include/nc_cfg_types.h`
  - `NC_LED_BACKEND_PCA9685`, `pca_n`, `pca_bus[16]`, `pca_addr[16]`, `pca_px[16]`, `pca_dstay[16]`.
- Modify: `firmware/components/sys/config/nc_cfg_load.c`
  - `apply_led_pca9685()`; in `apply_devices()` if `LED_PCA9685` present → use it.
  - Flatten items: each `address[]` entry = one board; all on same bus item; `px` 1..16 (default 16); `d_stay` 0..4095 (default 0); reject 0x70/0xFF (user: no broadcast).
- Modify: `tools/ncportgen.py`
  - `_gen_led_pca9685()`: same flatten → C designated init with `pca_*[]`; `gen_led()` checks `LED_PCA9685` first.
- Test: `tools/hosttest/cfgstruct_test/main.c` add parse cases; `portgen_test` add generation case.

### Task 3: non-blocking pca backend + writer task

**Files:**
- Create: `firmware/components/tasks/render_task/nc_pixel_backend_pca.c`
- Modify: `firmware/components/tasks/render_task/include/nc_render.h` (`nc_px_pca_cfg_t`, `nc_px_backend_pca`)
- Modify: `firmware/components/tasks/render_task/nc_render_task.c` (`led_backend_name`, `setup_backends`)
- Modify: `firmware/components/tasks/render_task/CMakeLists.txt` (SRC + `drv_pca9685`/`drv_i2c` in PRIV_REQUIRES)

Core structure:

```c
typedef struct { uint8_t bus, addr, ch; uint8_t data[64]; } pca_board_frame_t;
typedef struct { uint8_t n; pca_board_frame_t b[16]; } pca_frame_t;
/* backend encode: W byte -> duty=(w<<4)|(w>>4), group by board offset; */
/* submit: xQueueSend(snapshot_q, &frame, 0) (depth 2; full -> drop, return true) */
/* reclaim: nc_px_ring_release immediate (data already copied) */
/* pca_w task (core0 prio 5 stack 4096): init boards, then loop:
     xQueueReceive -> for each board nc_pca9685_write(bus, addr, duty12, ch)
     ignore reply; count done/err/drop; */
```

`pca_w` 只係 write-only；scan/read 繼續用 `drv_i2c` 控制通道，唔同 render_task 共用。

### Task 4: verify + docs + commit

- [ ] `make.py build ESP32-S3-Matrix --project ESP32-S3-Matrix-LED-Textkit --no-doctor`
- [ ] host tests (`run_all.sh`), `test_led_schema.py`, cfgstruct.
- [ ] Real-board proxy test if possible (QMI 0x6B as 66B ACK target, config LED_PCA9685? otherwise host simulation only); record actual.
- [ ] Status §7.905 + AGENTS; commit (not push).

## Acceptance

- render_task `tx_us` 不再含 I2C wire time（only copy/service ~tens µs）;
- 10 boards each addressed independently: writer serial writes 10×66B, render_task 唔被 blocked；落後 drop 計數；
- control scan/read 不在 render_task；LED path 不讀 reply；
- host tests + Matrix build pass.
