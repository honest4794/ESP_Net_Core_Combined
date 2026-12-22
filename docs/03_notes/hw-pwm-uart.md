# PWM／UART／PIN：硬體設定與驅動（照舊專案）

> 2026-11-10。這頁記錄 `hardware.json` 的 PIN／PWM／UART 三段怎樣被讀、
> 對應的 IDF 驅動，以及上板結果。舊專案參考：
> `slave/driver/pin_drv.py`、`pwm_drv.py`、`uart_drv.py`。

---

## 1. 設定從哪裡讀

`hardware.json`（build-time wiring + 用戶覆蓋）→ `nc_cfg` typed struct →
`nc_cfg_hardware()` → 驅動。

```json
{
  "PIN":  { "enable": 1, "list": [ { "GPIO": 14, "label": "test_in", "mode": "IN", "pull": "UP" } ] },
  "PWM":  { "enable": 1, "list": [ { "GPIO": 21, "freq": 1000, "resolution": 12, "duty": 0, "d_stay": 2048, "label": "test_pwm" } ] },
  "UART": { "enable": 1, "list": [ {
      "id": 1, "baudrate": 115200, "rxbuf": 4096, "txbuf": 4096,
      "en_settle_ms": 1,
      "GPIO": { "tx": 47, "rx": 48, "en": -1 }
  } ] }
}
```

- `PIN`：舊專案 `{GPIO,label,mode,pull,initial}`；2026-12-18 起由 `main` B05 的
  `gpio_boot()` 直接套用（舊 `hw_gpio` owner task 已退役）。現時全部 project 都 `enable=0`。
- `PWM`：舊專案只有 `GPIO`；新增可選 `freq`／`resolution`（精度）／`duty`（開機初始值）／
  `d_stay`（停止／歸零時回到的中性值；2026-12-22 前叫 `dStay`，仍然接受）／`label`。
  **預設 12-bit：duty 0–4095**（以前 MicroPython 的 10-bit 只是假解析度）；`resolution` 1–14。
  `d_stay` 預設 0；範圍 0–max_duty；`duty` 同樣 clamp 到 max_duty。
  `PWM.list` 示例而家喺 `wiring.json` 亦預填 `freq:1000`／`resolution:12`／`duty:0`／`d_stay:0`，
  啟用時直接改數值就得。
- `UART`：照舊專案：`id`／`baudrate`／`rxbuf`／`txbuf`／`en_settle_ms`／`GPIO{tx,rx,en}`。
  `en >= 0` = RS485 DE；`-1` = 純 UART。
- `I2C`（2026-12-22 typed）：`{ "enable":1, "list":[{"freq":400000,"GPIO":{"sda":17,"scl":18}}] }`。
  list index = bus（舊 mpy 的 `id` 唔再需要）；腳位只在 hardware 層。
  `B05 i2c_boot()` → `drv_i2c` 安裝 master bus；`0x1402 type=3 id=N` scan →
  `0x1409` json `{"bus":N,"addrs":["0x6A",...]}`。device driver（PCA9685／IMU）下一步。

`null` 欄位 = 未接；`enable=0` = 整段不建立。兩者都不會令 parse 失敗（計 `defaulted`）。

---

## 2. 驅動

### PIN

- `main.c` 的 `gpio_boot()` 在 B05 讀 `nc_cfg_hardware()->pin[]`，逐支 `gpio_config`，
  設 output initial 或 input pull（B05 跑喺 main task，唔使另開 owner task）。
- 舊 `hw_gpio` 嘅 snapshot／`0xF036 HW_SNAP` 已移除；2026-12-20 起 `trigger_task` 讀 ENC GPIO 作為第一個 input source（經 nctx 0x1401），未做通用 rule table／其他 GPIO source。
- 已被 SD／PWM／UART claim 的腳位會拒絕（`nc_hw_pin_claimed_by_other`）。

### PWM（LEDC）

- `components/driver/drv_pwm`：`nc_pwm_drv_install()`，最多 8 通道。
- 同一 `(freq, resolution)` 共用一個 LEDC timer；不同組合用下一個 timer（最多 4）。
- `duty` 以 resolution bits 為單位；`nc_pwm_drv_set()` 會 clamp。
- **起始位置歸零**：每個通道 `hpoint = 0`，每個 LEDC 週期由 timer zero 開始。
- **停止／歸零用 dStay**：`nc_pwm_drv_stay(idx)` = `duty dStay` + `update_duty`。
  `0xF03C PWM_STAY` 可測；`0xF03D PWM_ZERO` 才是真正 0。
  所以「停止」不是一律 0：LED 的 dStay=0，motor 的 dStay=2048（0x80 死區停）。
- 預設 `freq=1000`、`resolution=12`（duty 0–4095）；`resolution` 仍可選 1–14。

### I2C（2026-12-22）

- `components/driver/drv_i2c`：`nc_i2c_drv_install()`（bus）；`scan`／`probe`／
  `write`／`read`／`write_reg`／`read_reg`，device handle 以 (bus, addr) cache。
- 開機 B05 `i2c_boot()`：由 typed `hardware.json I2C.list` 建 bus（400 kHz 預設，
  10 kHz–1 MHz）；`ph_hwcheck()` claim SDA／SCL（read+write）。
- `0x1402 HW_QUERY type=3 id=N`：scan bus N；未 install 回 `{"err":"no_i2c"}`。
- 未有 I2C device driver（PCA9685／QMI8658）；`I2C` driver 只提供 bus 原語。

### UART／RS485

- `drv_uart` 的 `nc_uart_drv_cfg_t` 新增 `en_pin`／`en_settle_ms`／`baud`。
- `en >= 0` 時，`nc_uart_drv_write()`：
  1. `en=1`
  2. 等 `en_settle_ms`（預設 1 ms；0 ms 實測會吃 start bit）
  3. `uart_write_bytes`
  4. `uart_wait_tx_done` 等 FIFO 排空
  5. 再等最後 1 byte 離開 shift register（10 bits / baud）
  6. `en=0` 回接收
- 這是舊 `_Rs485Uart` 的同步版本；未做 listen-before-talk（舊版有）。
- `id` = UART port；`rxbuf`／`txbuf` 直接餵 IDF driver。
- `main` 的 `uart_owner_init()` 先找 `hardware.json` 中 enabled 的 UART；
  測試映像才 fallback 7/8 迴路。

---

## 3. 上板結果（A 板，S3）

設定：`PIN 14 IN pull-up`、`PWM 21 1 kHz/12-bit`、`UART1 47/48 115200`。

```json
{"ready":1,"port":1,"baud":115200}        // 0xF03B UART_INFO
{"count":1,"duty":[0]}                    // 0xF03A PWM_INFO（12-bit）
{"levels":16384,...}                      // pin14 = 1（pull-up）
{"idx":0,"count":1,"duty":512,"err":"ESP_OK"}   // 0xF039 PWM_SET
```

- UART driver 真的安裝成功（port1／115200）。
- PWM 通道建立；12-bit duty 可設 **4095／2048／0**。
- PIN 14 input pull-up 在 snapshot 讀到 1。
- （2026-11-11 當時）設定經 OTA 換韌體後仍然保留。**2026-12-10 已改回**：換韌體會
  格式化 `/data`，PWM／UART 的 runtime 設定要重新寫（見 `contracts.md` §6）。

---

## 4. 測試指令

| Cmd | 用途 |
|---|---|
| `0xF039 PWM_SET` | `[idx][duty_lo][duty_mid][duty_hi]`（duty 0–4095） |
| `0xF03C PWM_STAY` | `[idx]`；回到 config 的 `dStay` |
| `0xF03D PWM_ZERO` | `[idx]`；真正 duty 0 |
| `0xF03A PWM_INFO` | `{"count":N,"duty":[...]}` |
| `0xF03B UART_INFO` | `{"ready":..,"port":..,"baud":..}` |
| `0xF036 HW_SNAP` | GPIO snapshot（PIN 段） |

---

## 5. 尚未 typed／未驅動

`hardware.json` 仍有以下段只會被計 unknown，未有 typed parser／driver：

- `I2S`、`XL9555`（**`I2C` 已於 2026-12-22 typed＋drv_i2c；`SPI` 與 `I80` 已於 2026-11-24 typed**）
- `TFT`／`PCM5102`／`PCA9685` 等 driver.json chip 段（runtime 未讀；`LED` 段例外，
  它在 build 時就被讀）

下一步：I2C device drivers（PCA9685／IMU）、I2S；`driver.json` 的
user override → runtime merge 也要補（目前只有 LED 的 build-time 路徑）。
