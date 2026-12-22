# PCA9685 async LED output Implementation Plan（2026-12-22）

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [x]`) syntax for tracking.

**Goal:** `LED_PCA9685` 係 `render_task` 管轄下嘅 LED 輸出 lane；I2C 線速傳輸用 async（`drv_i2c` `i2c_w`），render_task 唔等 I2C；需要 reply 嘅 I2C（scan／sensor）由其他 channel／task 管理，唔入 render_task。

**Architecture（2026-12-22 用家更正後）：**
- `render_task` **掌握所有渲染流程**（LED/LCD）：`pca` backend 係 render_task 一條 lane，`acquire → encode(W→12-bit) → submit → reclaim` 全部喺 render_task；ring／lane／tick／stats 全部歸 render_task。
- `submit()` 逐塊 call `nc_i2c_drv_write_async()`：copy 65B block 入 driver queue，即返；`i2c_w` 只係 **I2C transport**（好似 DMA engine），逐塊做 sync IDF write，完成 callback 喺 worker task context 更新 `done/err`。唔另開 pca_w／渲染 task。
- 要 reply 嘅 I2C（`0x1402` scan、read sensor、UI control）留 `drv_i2c` 控制呼叫（hw_action/decode 或其他 task）；獨立一條線，唔進入 render_task。
- 唔用 ALLCALL 0x70；每塊獨立 address，block write 66B（address + reg 0x06 + 64 data）；`d_stay` 12-bit。

## Flow

> **2026-12-22 命名定案**：`exdriver/drv_pca9685`（component `drv_pca9685`）；`driver/drv_*`=內建周邊／匯流排；`exdriver/drv_*`=外部硬件 device driver（另有 `exdriver/drv_enc`）；`sw/pixel`=WS2812／APA102 protocol codec＋bench（`led_protocol` 屬 sw，已搬返）；`tasks/render_task`=渲染 flow。


```
effect → paint → encode → render_task push
                             │ pca backend encode (W byte → (w<<4)|(w>>4))
                             │ submit: 逐塊 build 65B → nc_i2c_drv_write_async()
                             │         (copy→queue; return immediately)
                             │ reclaim: release ring (data copied)
                             ▼
                       drv_i2c i2c_w task (core0 prio5)
                             ├ board 0: 66B wire (QMI/PCA)
                             ├ ...
                             └ done_cb → done/err; queue full → drop count

其他需要 reply 嘅 I2C（另一 channel／task）：
  hw_action 0x1402 scan / sensor read → drv_i2c sync (唔入 render_task)
```

## Files

- `firmware/components/exdriver/drv_pca9685/`：register encoding、prescale、init、sync write、build_block。
- `firmware/components/driver/drv_i2c/`：`nc_i2c_drv_write_async()` queue（32 entries）、worker `i2c_w`、callback task-context。
- `firmware/components/sys/config/include/nc_cfg_types.h`：`NC_LED_BACKEND_PCA9685`、`pca_n/pca_bus/pca_addr/pca_px/pca_dstay`。
- `firmware/components/sys/config/nc_cfg_load.c`：`apply_led_pca9685()`（逐塊 address、px 1..16、d_stay、0x70 reject、flatten）。
- `tools/ncportgen.py`：`_gen_led_pca9685()`／`gen_led()` 優先。
- `firmware/components/tasks/render_task/nc_pixel_backend_pca.c`：
  - `pca_encode`: canonical RGBW 的 W byte → duty `(w<<4)|(w>>4)`；逐塊。
  - `pca_submit`: `nc_pca9685_build_block()` → `nc_i2c_drv_write_async()`；queue 滿只 `drop++`；`sent[slot]=1`。
  - `pca_reclaim`: 立即 release ring；`pca_done_cb` 更新 done/err。
  - init：`nc_pca9685_init()`＋d_stay neutral 一次（backend 建立時，非 frame path）。
- `firmware/components/tasks/render_task/nc_render_task.c`：`led_backend_name`／`setup_backends` 的 `pca` 分支（lane 由 render_task 管）。

## Tasks

- [x] Task 1：`exdriver/drv_pca9685` + `pca_test`（9/9）。
- [x] Task 2：`LED_PCA9685` config parser + ncportgen + cfgstruct/portgen 測試。
- [x] Task 3：render_task `pca` backend；async 用 `nc_i2c_drv_write_async()`；**沒有 pca_w**。
- [x] Task 4：build、proxy 真機驗證、docs、commit。

## Proxy 驗證（2026-12-22）

臨時 Matrix `driver.json` 加 `LED_PCA9685`（4 個 address 用 0x6B QMI8658 做 66B ACK target），rebuild／OTA、upload 6 個 baseline pixel 資產：

- `rt`：只有 `i2c_w`（冇 pca_w）；`0xF079` lane：`be:"pca"`, `ring:"pca.prd"`, `px:64`,
  `kind:"pca"`, `boards:4`, `pending:2`, `frames:7392`, `done:7390`, `err:0`, `drop:120`。
- `0xF071`：mode `rgb_breath`, `enc_us:20`, `tx_us:111`, FPS 50.05（501 frames/10.01s）；
  `F082 avg19999 / sd267 / max21430 / bad0 / late0`；`eff avg35.9`、`pair avg103.0`。
- 即 render_task 擁有 pca lane、效果有行；I2C 由 `i2c_w` async 做；render_task 冇等 1.9ms。
- 限制：QMI 不是真正 PCA9685；真 PCA ×10 @400k 待硬件；drop120/7512 board writes (~1.6%) 要真硬 balance。
- 測完還原 driver.json／重建／OTA：`app=77cd6cea`、i80 rainbow 64px；WebMaster 收回 COM5。

## Acceptance

- render_task 掌握 pca lane 的 acquire／encode／submit／reclaim（無獨立渲染 task）；
- submit 非阻塞（proxy tx_us 111µs，vs sync 1913µs）；I2C 由 `i2c_w` async transport；
- reply-requiring I2C 仍只在 `drv_i2c` 控制 channel，唔入 render_task；
- host tests（pca_test／cfgstruct／portgen／run_all）＋Matrix build pass；
- 真 PCA 硬件 ×10 與 PCA UI 仲待下一階段。
