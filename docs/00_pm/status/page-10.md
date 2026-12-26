# status · 第 10 頁 / 共 10 頁（§7.901–§7.924）

> **分頁**：[← 上一頁](page-09.md) · [索引](../status.md) · 最後一頁 →
> **日期**：2026-12-22 – 2026-12-22　｜　**節數**：24　｜　每頁 100 個 §；原封由 `status.md` 切出。

---
<a id="7-901"></a>

### 7.901 2026-12-22（`drv_i2c` async submit worker：省 render_task ~1.8ms/frame）

- 用家：async 有必要——i80 畫波／其他任務需要時間，現時 output path 差不多用
  四分一時間；能省一點就一點。實作 **async submit**（唔用 IDF 單一 async
  device callback）：
  - `drv_i2c` 新增 `nc_i2c_drv_write_async(bus,addr,data,len,cb,ctx)`：data
    複製入 queue（depth 4、max 96 bytes），caller 即刻返回；driver 內部
    `i2c_w` worker task（core0、prio5、stack 3072）逐個做 sync write；完成後
    喺 **worker task context**（唔係 ISR）叫 `cb(ctx, err)`。另有
    `nc_i2c_drv_async_pending()`／`nc_i2c_drv_async_idle()`。
  - 好處：唔受 IDF「每 bus 只一個 async device」限制；buffer 由 driver copy，
    caller 可即刻重用；callback 可以安全 give semaphore／操作 backend；同 I80
    lane／reclaim 可以重疊。代價：一個 3 KB stack task＋一次 context switch。
  - 實作係 app-level worker，唔係 IDF `i2c_master_register_event_callbacks`；
    I2C ISR／wire time 不變（同 §7.900：66B≈3 次 ISR、avg 5.43µs、max 15µs）。
- **真機測試**（臨時 `lane_submit` 每 frame 用 async 寫 66 bytes 去 QMI8658
  0x6B；測完已還原；原 source 已 commit async driver）：
  - 10.01s：`render.frames` +501＝**50.04 fps**；`tx_us` **109 µs**
    （sync 版係 1913 µs；省咗 ~1.8 ms/frame，即 render_task blocked 由
    ~9.5% 降到 ~0.5%；省到嘅係 render_task 時間，唔係 wire time）。
  - callback：502 次／10.01s（≈1/frame）、**cb_err 0**；callback 平均
    **3.1 µs**、最大 **483 µs**（callback 喺 worker task context，被高 prio
    task／ISR preempt 嘅 wall time；body 只係 counter＋timer；唔係 ISR）。
  - 其他渲染任務：`eff avg 36.0→37.7 µs`、`pair avg 82.0→96.5 µs`（比 sync
    嘅 39.8／100.5 略低；仍然係微）；`F082 avg 19999 µs／sd 447／max 22514／
    bad0／late0／starved106`、`enc_us` last 918；FPS 50.04 不變。
  - `rt` 見到新 task `i2c_w`；heap 169411→164063（3 KB worker stack 差額）。
  - 對照 sync 版實測（§7.900）：相同 66B/frame、50 fps；sync 令 render_task
    blocked 1.9 ms，async 令 render_task 只做 copy+queue（~0.1 ms）。
- **CPU 預算澄清**：如果「四分一」係講 output path wall：I80 wire ~1.92 ms
  （DMA，唔係 CPU）＋ sync I2C 1.9 ms（task blocked，唔係 CPU）＋ encode/paint
  ~0.9 ms ≈ 4.7 ms／20 ms ≈ 24%。Async 唔會令 wire time 消失，但會令 I80
  submit/reclaim 唔再排喺 I2C 後面，render_task 每秒省 ~1.8ms；CPU 本身只係
  ~1 ms/frame（約 5% core1）＋ ISR 0.08%。結論：async 值得做（尤其 I80＋PCA
  多 lane／i80 畫波優先）；但唔可以期望 FPS 由 50 升，亦唔可以當佢係
  「CPU 25%→變少」。
- 下一步：PCA9685 device driver（12-bit／d_stay／0x70）＋ `LED_PCA9685` backend
  直接用 `nc_i2c_drv_write_async()`；backend 要有 double buffer／completion flag。
  I2C LCD 仍未支援。

<a id="7-902"></a>

### 7.902 2026-12-22（統一講清楚：線速／sync 等待／async 等待；100k×4 PCA 唔係 50fps）

- 之前把「線速時間」「sync call 阻塞」「async 後 render_task 等待」同唔同
  baud／device 數混住講，造成誤解；以下用單一標準：**傳輸期間 render_task
  可唔可以做其他事？**
- **名詞**：
  - **wire time（真實傳輸時間）**：I2C bus 上送 66 bytes 嘅時間（400k＝1.49ms、
    100k＝5.94ms、1MHz＝0.59ms，理論值；以 66 bytes×9 bits @baud 計）。
  - **sync 等待**：`nc_i2c_drv_write()` 阻塞 caller task 直至完成。400k 實測
    整個 `tx_us`（I80 submit＋I2C）＝**1913 µs**；期間 render_task 自己唔做得
    其他事（其他 task 仍可跑，CPU 唔忙）。
  - **async 等待**：`nc_i2c_drv_write_async()` 只 copy 66B＋入 queue 即返回。
    實測 `tx_us`（I80 submit＋async submit）＝**109 µs**（其中 I80 約 60–70 µs；
    render_task 真正等嘅只係 ~40–50 µs）。真正 1.9ms 傳輸由 `i2c_w` worker
    喺背景做；render_task **可以即刻做其他嘢**（I80 submit／reclaim／其他 lane）。
- **實測（1 塊 16ch @400k，QMI8658 66B ACK write；同 PCA 16ch 同線長）**：
  - wire ≈1.49ms；sync `tx_us` 1913µs；async `tx_us` 109µs；FPS 50.02→50.04；
    ISR 3 次/frame、avg5.43µs、max15µs（0.08% core）；async callback avg3.1µs。
  - 即 async 後 render_task 等待約 **0.1ms**，而傳輸時間約 **1.9ms**（約 1/19
    = 5%；符合「只用傳輸時間十分之一左右」嘅標準）。
- **邊個配置係幾多（唔好再混）**：

  | 配置 | 每 frame 總線速（理論） | Sync render 等待 | Async render 等待 | 實際／模型 FPS |
  |---|---:|---:|---:|---:|
  | 1×PCA @400k | 1.49 ms | 1.9 ms（實測） | **0.1 ms（實測）** | 50（兩者實測） |
  | 1×PCA @100k | 5.94 ms | ~6.4 ms（模型） | ~0.1 ms | 50（模型） |
  | 2×PCA @100k | 11.88 ms | ~12.3 ms | ~0.1 ms | 50（模型） |
  | 4×PCA @400k | 5.94 ms（單塊實測 1.9ms×4≈7.6ms） | ~7.6 ms | ~0.1 ms | 50（模型；未真機） |
  | **4×PCA @100k** | **23.76 ms** | **>20 ms → 掉 FPS** | **>20 ms → 掉 FPS** | **~42（模型；sync 實測 24ms→41.66）** |

- **更正**：之前講「100k 支援 4 個 PCA」係唔準確——**4 塊 @100k = 23.76ms／
  frame > 20ms → 最多 ~42fps，唔係 50fps**；「1.9ms 實測」係 **1 塊 @400k**，
  唔係 100k×4。100k 可以 50fps 嘅係 1 塊（5.94ms）或 2 塊（11.88ms）；4 塊要
  400k（5.94ms）或以上。
- **Async 可以／唔可以做到乜**：
  - ✅ 傳輸期間 render_task 做其他事（I80 submit/reclaim／其他 lane／下個
    ready）；cpu 空出；task-level overlap。
  - ❌ 唔會令 wire time 變短、唔會令 100k×4 由 23.76ms 變 <20ms、唔會增加 FPS
    上限；I2C bus 同一時間仍然係串行；async 唔會令 ISR 次數減少（仍 3 次/
    frame）。
  - 結論：用 async 係啱（尤其 I80＋PCA 多 lane）；但如果你嘅要求係 4 塊 @100k
    都要 50fps，硬件線速做唔到，需要 400k（或減少每 frame bytes／dirty channel）。

<a id="7-903"></a>

### 7.903 2026-12-22（更正：ALLCALL 廣播 vs unique address；「PCA×10」計法）

- 用家指出「以前計法可支援 PCA×10」同我講嘅 4×100k 衝突。查舊 mpy：
  - `mp_Net-Core/slave/driver/pca9685_drv.py`：`address:["0xFF"]` →
    掃到實體板後**只建一個 0x70 ALLCALL 廣播 controller**；每 frame `show()` 對
    0x70 寫**一筆** 64 bytes，bus 上**所有 PCA 同時收同一份資料**（舊 CP-F config
    正是 `address:["0xFF"]`）。`0x40/0x41` 才係單塊 address；多塊獨立要逐塊寫。
  - 所以舊「10 塊」計法基於 **broadcast**：10 塊唔會令 wire time ×10。
- **我嘅計算**：每塊每 frame `address(1) + reg 0x06(1) + 16ch×4 bytes(64) = 66 bytes`；
  每 byte 8 data＋1 ACK＝9 bits；`wire_us = 66×9×N / baud`：
  - 100k：5.94ms／塊；400k：1.49ms／塊；1MHz：0.59ms／塊。
  - **ALLCALL（0x70）**：N 塊收同一份 → **N 當 1**：100k 5.94ms、400k 1.49ms，
    所以 **10 塊 ALLCALL @100k = 50fps 可行**（模型；未真機 10 塊）；@400k 更鬆。
  - **unique address（每塊獨立）**：N 份 → 4×100k＝23.76ms → ~42fps；
    10×100k＝59.4ms → ~16.9fps；10×400k＝14.85ms → 50fps 模型（但實測單塊 sync
    wall 1.9ms → 10×≈19ms，好緊，建議 1MHz／多 bus／只寫 dirty）。
  - 之前講「4×100k=23.76ms／42fps」係 **unique address**，冇錯；
    但「100k 支援 4 塊」對 **ALLCALL** 嚟講係錯（ALLCALL 10 塊 @100k 都 5.94ms）。
    兩者係唔同 address mode，之前冇分開講，係我漏咗。
- **已更新模型** `tools/bench/render_i2c_bench.py`：加 `broadcast=True`；
  新 scenario：`PCA 10 塊 ALLCALL @100k → 5.94ms、50.00fps`；
  `PCA 10 塊 unique @400k → 14.85ms、50fps`；
  `PCA 10 塊 unique @100k → 59.4ms、16.85fps`；`4 塊 unique @100k → 42.10fps`。
- **新 PCA driver 要做**：照舊 mpy 支援 `address:["0xFF"]`（scan＋ALLCALL 0x70
  廣播）／`["0x70"]`／`["0x40"]`；先用實體 address 喚醒每塊（MODE1 0x31→prescale
  →0xA1，ALLCALL 位）再寫 0x70；UI 可切單塊 address，播放用廣播。
  ALLCALL 代價：**所有板收到同一份 16ch 資料**（唔係 10 塊獨立 160ch）；
  10 塊 @100k 實際仍受 bus capacitance／pull-up 影響（舊計法假設理想電線），
  真機要再驗。若你要 10 塊**獨立**內容，@100k 係 16.9fps；@400k 約 19ms
  實測外推好緊，1MHz 或分 bus／只寫改動 channel 先穩。

<a id="7-904"></a>

### 7.904 2026-12-22（用家模式：唔係 ALLCALL；逐塊 block write 已喺 66B 計法內）

- 用家澄清：唔係 ALLCALL 廣播；係**每塊 PCA 一次 block write 16 個 channel**
  （一次 address+reg 0x06+64 data），唔逐 channel 寫，所以 save 咗每 channel
  嘅 header。**我哋條式一直就係 block write**：
  - 每塊每 frame = address(1) + reg 0x06(1) + 64 data = **66 bytes**（header
    每塊只 2 bytes，唔係每 channel 2 bytes）；
  - 如果逐 channel 寫：16 × (address+reg+4 data) = 96 bytes＋每次 start/stop，
    時間多約 45%；舊 mpy `show()` 都係一次寫 64B，所以 old calc 應該同呢個一致。
- **差異來自 baud，唔係 header**：舊 `mp_Net-Core/ports/S3/ESP32-S3-Control_Panel_F/config.json`
  嘅 I2C `freq` 係 **400000**。如果舊「PCA×10」係 @**400k**、獨立 address、block：
  - 每塊 66B → 1.49 ms；10 塊 = **14.85 ms** < 20 ms → **50fps 可行**（模型）；
    同你以前計法接近。@1MHz 更鬆（10 塊 5.94 ms）。
  - 若 @**100k**：1 塊 5.94ms；4 塊 23.76ms→42fps；**10 塊 59.4ms→16.85fps**
    → 50fps 唔可能。之前我用 100k 嗰列去講「4 塊／10 塊」，同你舊 400k 計法
    對唔上，係我冇先問清 baud，抱歉。
- **實測 vs 理論**：400k 1 塊實測 sync wall **1.9ms**（QMI8658；包括 I80 submit
  約 60µs＋IDF sync chunk wakeup；純 wire 理論 1.49ms）。若 10 塊 @400k：
  理論 14.85ms，但用實測 overhead 外推 10×≈18.5–19ms／20ms → **好緊、冇乜
  margin**；PCA9685 唔似 QMI 會 clock stretch，實機可能近 1.5–1.6ms/塊，
  但要真有 10 塊才知。建議 10 塊 @400k 先用 async（render_task 唔使等）＋
  真機量；或 1MHz／分兩條 I2C bus／只寫有改動 channel。
- **Async 同 10 塊 @400k**：async 令 render_task 只等 ~0.1ms；但 `i2c_w` worker
  仍然要 serial 寫 10 塊（15–19ms）→ 接近 20ms 週期，worker 會長期忙；
  async 唔會令 10 塊變快，只係 render_task 可以喺傳輸期間做其他嘢；要確認
  worker 能否喺 20ms 內完成（真機 10 塊才知）。10 塊 @100k 用 async 都係
  16.85fps 上限。
- `tools/bench/render_i2c_bench.py` 已把 scenario 改名為
  `block/獨立 addr`，docstring 明寫 66B 係 block write（唔逐 channel）；
  `PCA 10 塊 block/獨立 addr @400k → 14.85ms、50fps`（模型）；
  `@100k → 59.4ms、16.85fps`。

<a id="7-905"></a>

### 7.905 2026-12-22（LED_PCA9685 第一版：write-only pca backend／pca_w task／render_task 不碰 I2C）

- **用家定案流程**（見 `docs/superpowers/plans/2026-12-22-pca9685-async-output.md`）：
  - LED 輸出係 **write-only channel**：`pca` backend `submit()` 只 copy snapshot 入
    queue（非阻塞），`reclaim` 即還 ring 格；獨立 `pca_w` task（core0 prio5）逐塊
    block write（address+0x06+64B=66B），唔等 reply；queue 滿＝drop（計數），
    **render_task 唔做 I2C、唔等 ACK**；其他 lane／效果不被阻塞。
  - 要 reply 的 I2C（scan／sensor read／control）留喺 `drv_i2c` 控制通道
    （hw_action/decode task），唔入 render_task。
  - 唔用 ALLCALL 廣播；每塊獨立 address；`px` 1..16（default 16）；canonical
    frame = Σ px；W byte → duty `(w<<4)|(w>>4)`；`d_stay` 12-bit。
- **新增**：
  - `firmware/components/exdriver/pca9685`：`nc_pca9685_put_duty()`／`prescale()`／
    `init()`（MODE1 0x31→PRESCALE→0xA1）／`write()`（block 64B）／`set_channel()`；
    `tools/hosttest/pca_test`（9/9）。
  - `nc_cfg_types.h`：`NC_LED_BACKEND_PCA9685`、`pca_n/pca_bus/pca_addr/pca_px/pca_dstay`；
    `nc_cfg_load.c apply_led_pca9685()`（逐塊 address；0x70/0xFF reject；px/d_stay；
    flatten）；`ncportgen._gen_led_pca9685()`＋`gen_led()` 優先分支。
  - `nc_pixel_backend_pca.c`（pca_w task、snapshot queue depth2、json=kind pca/
    frames/done/err/drop）；`nc_render.h` `nc_px_pca_cfg_t`；
    `nc_render_task.c` `led_backend_name`/`setup_backends` pca 分支；CMake 加
    `exdriver/pca9685`/`drv_i2c`；`ncportgen` fmt=ws2812w（codec unused）。
- **測試**：host `pca_test` 9/9、`cfgstruct_test` 275/275（LED_PCA9685 parse：
  3 塊／px total 40／dStay；0x70 reject）、`portgen_test`（generator pca_* 表／
  0x70 error）、`run_all` **全部通過**；Matrix build 927.9 KB（`0xe7f80`）pass；
  `sync_hardware --check` 只餘 CP-F 既有 RMT drift。
- **真機 proxy 驗證（臨時把 Matrix driver.json 加 LED_PCA9685，4 個 address 全用
  0x6B QMI8658 做 66B ACK target；測完已還原 driver.json／重建／OTA）**：
  - proxy build `app=2a2fd8fe`：`rt` 見到 `pca_w`(5)＋`i2c_w`(5)；`0xF071` ring =
    **pca.prd**、`tx_us 16 µs`、`enc_us 17 µs`（render_task 冇等 I2C）；
    `0xF082 avg 19999 µs`、n500；`0xF079` pca lane
    `{"kind":"pca","boards":4,"frames":5437,"done":5437,"err":0,"drop":93}`
    → 4×65 data bytes 實際經 I2C ACK 完成，err0；render 50fps tick 維持。
  - 限制：proxy 用 QMI 0x6B（不是 PCA9685；但 66B ACK 時序／ISR 同線長）；
    proxy boot 後 `/data` 寫入 error busy，pixel 資產未成功上傳 → `effect/pair` n0、
    mode 空，**未驗 PCA 效果畫面**；F079 pca json 缺 closing brace 已修（final
    build `a641c999` 含；proxy 是用未修 build 測，所以當時 F079 被截；F071 及
    pca 統計來自 raw F079）。
  - 還原 baseline：`app=a641c999`、i80 lane、mode rainbow、px64、
    frames 1476、late0、enc648µs、tx67µs；WebMaster 已收回 COM5。
- **未做**：真正 PCA9685 硬件 ×10、PCA UI（`pca.available`／scan target／channel
  output）、LED_PWM／LED_APA102 backend；`PCA9685` legacy device 仍 unimpl；
  proxy 未驗效果視覺；真機 10 塊 @400k 的實測 margin 待硬件。

<a id="7-906"></a>

### 7.906 2026-12-22（更正：render_task 必須掌握所有渲染；pca 係 lane，async 只係 I2C transport）

- **用家更正**：上一版把「LED 輸出脫離 render_task」講錯；**render_task 必須掌握所有
  渲染流程（LED／LCD）**。需要 reply 的 I2C 裝置由用家另開一條線／其他 task 管理；
  LED 這類唔需要 reply 的輸出應該進入 render_task；I2C async 係必要（爭取 CPU／時間）。
  → 修正方向：**唔要獨立 `pca_w` 渲染 task**；`pca` backend 係 render_task 一條 lane；
  async 只用於 I2C transport。
- **最終實作（本 commit）**：
  - `nc_pixel_backend_pca.c`：render_task 的 pca backend 擁有 acquire／encode／submit／
    reclaim；`submit` 逐塊 build 65B block、call `nc_i2c_drv_write_async()` 即返；
    `done_cb` 喺 `i2c_w` task context 更新 done/err；queue 滿 drop；`reclaim` 即 release
    ring；**冇 pca_w task、冇獨立 queue/snapshot task**。
  - `drv_i2c`：async queue 由 4 → **32 entries**；`i2c_w`（core0 prio5）做 async transport
    （sync IDF write 喺 worker 內；data 由 caller copy 入 queue）。控制 scan／read 留
    `drv_i2c` 同步控制 channel，由其他 task 呼叫，唔入 render_task。
  - `exdriver/pca9685`：新增 `nc_pca9685_build_block()`；`init`／d_stay neutral 在 backend
    建立時一次（非 frame path）。
- **新 proxy 真機驗證**（temp LED_PCA9685 4×0x6B QMI；pixel 6 檔成功上傳）：
  - `app=c42642cd`，fw `849c38e8-dirty`；`rt` 只有 **`i2c_w`**（冇 pca_w）；
  - `0xF079` lane：`be:"pca"`, `ring:"pca.prd"`, `px:64`,
    `{"kind":"pca","boards":4,"pending":2,"frames":7392,"done":7390,"err":0,"drop":120}`；
  - `0xF071`：mode **rgb_breath**（pixel 效果有行）、`enc_us 20`、`tx_us 111`、
    FPS **50.05**（501/10.01s）；`F082 avg19999 / sd267 / max21430 / bad0 / late0`；
    `eff avg 35.9`、`pair avg 103.0`。
  - 即：render_task 掌握 pca lane；效果／pair 有行；I2C 傳輸由 `i2c_w` async 做；
    render_task 唔使等 1.9ms。`drop120/7512` 板寫（~1.6%）係 QMI proxy＋queue32 下
    觀察；真 PCA ×10 要再 balance／可能需要更大 queue。
  - 測完還原 baseline：driver.json revert、rebuild、OTA **app `77cd6cea`**、
    i80 rainbow 64px（late1 at sample）、WebMaster 收回 COM5。
- **未做**：真 PCA9685 ×10 @400k、PCA UI、LED_PWM／LED_APA102。細節設計已更新
  `docs/superpowers/plans/2026-12-22-pca9685-async-output.md`（移除 pca_w／脫離 render_task 講法）。

<a id="7-907"></a>

### 7.907 2026-12-22（driver 同 hw 分家：`drv_pca9685` → `components/exdriver/pca9685`）

- 用家問 PCA9685 放 `components/driver/drv_pca9685` 好尷尬：佢係「具體晶片」定
  「硬件 driver」？查 `docs/03_notes/behavior-taxonomy.md`／`driver-layer.md` 權威表：
  - **`driver/drv_*`** = 周邊／匯流排（install／scan／read／write／腳位／baud；
    `drv_i2c`、`drv_i80`、`drv_spi`、`drv_rmt`…）；只知自己那條周邊。
  - **`hw/<chip>/`** = 具體晶片（用 bus 讀寫寄存器／晶片序列；例：
    `components/hw/<chip>/` → `pca9685`）；`hw` 可以依賴 bus／driver，唔可以反向。
  - `hw/` 之前刻意未建（「等第二顆具體晶片才建」）；PCA9685 就係第一顆。
- **已搬**：`firmware/components/driver/drv_pca9685/` →
  **`firmware/components/exdriver/pca9685/`**（component 名 `pca9685`）；`firmware/CMakeLists.txt`
  加 `components/hw` 到 EXTRA_COMPONENT_DIRS；`render_task` PRIV_REQUIRES 改
  `pca9685`；`tools/hosttest/pca_test/run.sh` 路徑更新；docs（component-layout／
  behavior-taxonomy／driver-layer）更新。
- **責任邊界（最終）**：
  - `firmware/components/exdriver/pca9685`：PCA9685 寄存器 map、prescale、init 序列、
    `put_duty`／`build_block`／block write；**只經 `drv_i2c` 做 bus transaction**；
    唔開 task、唔讀 config、唔知 render/NC4。
  - `firmware/components/tasks/render_task/nc_pixel_backend_pca.c`：**render_task
    所有渲染流程嘅 pca lane**（acquire／encode／submit／reclaim；用 async
    `nc_i2c_drv_write_async`，render_task 唔等 I2C）——所以 driver 搬走唔影響
    「render_task 掌握所有渲染」。
  - `firmware/components/driver/drv_i2c`：I2C bus controller＋async transport；
    控制 scan/read 留呢層，由其他 task 管。
- **WS2812 點解唔搬入 hw/**：WS2812／APA102 係 **wire protocol**，冇寄存器 map；
  現行設計係 `sw/pixel` 共用 codec（waveform／bit stream；host test 同一份）＋
  `driver/drv_i80`／`drv_rmt`／`drv_spi` 通用 bus＋`tasks/render_task` backend
  轉接。所以唔係「晶片 driver」；除非將來有 chip-specific 初始化序列，才考慮
  `hw/ws2812`。TFT／ST7789 目前是 `sw/tft` panel＋bus；唔屬今次 move。
- 驗證：Matrix build pass **928.1 KB（0xe8070）**；`pca_test` **11/11**；
  path-only move 唔改行為，board 仍然 baseline app `77cd6cea`（i80 rainbow）。

<a id="7-908"></a>

### 7.908 2026-12-22（再簡化：`hw/` → `exdriver/`；外部硬件 driver 一個家）

- 用家再澄清：PCA9685 經 I2C 操作，本質就係**軟件 driver**；唔想太多概念
  （driver／hw／sw…）。如果要有個家，傾向 `components/exhw` 或者 `exdriver`，
  WS2812／APA102 都係控制外部硬件，也可以放進去。
- **決定**：用 **`components/exdriver/`** = 外部硬件 driver（晶片／協議；軟件）。
  已將 `components/hw/pca9685` → **`components/exdriver/pca9685`**；移除 `hw/`
  概念；firmware CMake extra dir 改 `components/exdriver`；component 名
  `pca9685` 不變；render_task `PRIV_REQUIRES pca9685` 不變；pca_test path 更新；
  docs（component-layout／behavior-taxonomy／driver-layer）用 exdriver 措辭。
- **簡化後所有權**：
  - `driver/drv_*`：bus／周邊（drv_i2c／drv_i80／drv_spi／drv_rmt…）。
  - `exdriver/<chip>`：外部硬件 driver（PCA9685；將來 XL9555／GT1151Q 等）；
    用 bus 讀寫外部晶片／協議，係軟件；唔開 task／唔讀 config／唔管 render。
  - `tasks/render_task`：所有渲染流程（pca 係其中一條 lane；async submit）。
  - `sw/pixel`：純 codec／環／engine 工具。
  - 即係唔再分「hw vs 軟件」；只分「bus driver vs 外部硬件 driver vs render flow」。
- **WS2812／APA102**：概念上都屬外部硬件 driver，可以搬入 `exdriver/`。但現時
  protocol codec 係 `sw/pixel/nc_pixel_encode.c`（~1120 行，I80／RMT／SPI 三條
  bus 共用，host `pixel_test` 同 `nc_pixel_bench.c` 直接編它）；若搬去
  `exdriver/led_protocol` 要同時拆 bench／改 CMake／改 host test paths 同
  pipeline contract，唔係單純 rename。今次先搬 PCA（新 chip 第一顆），
  WS2812／APA102 搬入 exdriver 留作下一 refactor（或你指定要即刻搬我就做）。
- 驗證：build pass **928.1 KB（0xe8070）**；`pca_test` **11/11**；
  path-only rename 唔改行為；board 仍 baseline app `77cd6cea`。

<a id="7-909"></a>

### 7.909 2026-12-22（定案命名／分類：`driver/drv_*` vs `exdriver/drv_*` vs `sw`）

- 用家拍板：
  - 命名要統一 **`drv_*`**（例如 `drv_enc`、`drv_i2c`）；
  - **`drv_enc` 都應該搬去 `exdriver`**（佢係外部旋轉編碼器／按鍵 device driver，
    雖然用 PCNT／GPIO 周邊）；
  - **`led_protocol` 屬 `sw`**；之前搬去 exdriver 係錯，已搬返 `sw/pixel`；
    WS2812／APA102 protocol codec＋bench 留在 `sw/pixel`。
- **最終分類（只記呢三層）**：
  | 位置 | 係乜 | 例子 |
  |---|---|---|
  | `driver/drv_*` | ESP32 **內建周邊／匯流排 controller**（線路點行） | `drv_i2c`、`drv_i80`、`drv_spi`、`drv_rmt`、`drv_uart`、`drv_pwm`、`drv_sd`、`drv_usb` |
  | `exdriver/drv_*` | **外部硬件 device driver**（外部晶片／裝置點用；用 driver；軟件） | `drv_pca9685`、`drv_enc`；將來 XL9555 等 |
  | `sw/` | **純軟件工具／protocol codec**（唔碰 bus／GPIO／task） | `sw/pixel/nc_pixel_encode.c`（WS2812／APA102）、bench、環、engine |
  - `tasks/render_task`：所有渲染流程（pca lane）；`nc_pixel_backend_pca.c` 用
    `exdriver/drv_pca9685`；async 由 `driver/drv_i2c` transport。`hw/` 概念已冇。
- **已做**：
  - `firmware/components/exdriver/pca9685` → **`exdriver/drv_pca9685`**（component 名
    `drv_pca9685`）；render_task PRIV_REQUIRES 改 `drv_pca9685`；pca_test path；
    docs 路徑更新。
  - `firmware/components/driver/drv_enc` → **`exdriver/drv_enc`**（component 名不變
    `drv_enc`；enc_test path 更新）。
  - `led_protocol`（codec＋bench）已搬返 `sw/pixel`；sw/pixel CMake、render_task／
    main CMake、pixel_test 全部還原；`led_protocol` component 刪除。
- 驗證：Matrix build **928.1 KB（`0xe8070`）** pass；`pca_test` **11/11**、
  `enc_test` **20/20**、`pixel_test` **434 passed**；board 仍 baseline
  `app=77cd6cea`；WebMaster COM5。

<a id="7-910"></a>

### 7.910 2026-12-22（WS2812／APA102 分離入 exdriver；effects 搬入 sw/effects）

- 用家要求：
  - **WS2812／APA102 分離**出 `sw/pixel` → `exdriver/drv_ws2812`、
    `exdriver/drv_apa102`；
  - `firmware/components/effects` → **`firmware/components/sw/effects`**；
  - 處理完做測試。
- **已做**：
  - 新增 `exdriver/drv_ws2812`：`nc_pixel_encode.c`（共用 codec base／format table／
    dither／lane order＋WS2812／WS2812W／WS2815 zero-code waveform、I80 bus packing）；
    `include/nc_pixel_codec_priv.h` 放共用 struct（private）。
  - 新增 `exdriver/drv_apa102`：`nc_apa102_codec.c`（由原檔抽出
    `nc_px_codec_spi_frame`：APA102／WS2801 clocked SPI conversion）；PRIV_REQUIRES
    `drv_ws2812`。
  - `sw/pixel`：移除 `nc_pixel_encode.c`；保留環（buffer）／engine／bench；
    `PRIV_REQUIRES drv_ws2812 drv_apa102`（bench 用）。`render_task`／`main` CMake
    加 `drv_ws2812 drv_apa102`；host `pixel_test` 編兩個 driver 檔。
  - `components/effects` → **`components/sw/effects`**（`pixel_effects/` 不變）；
    `firmware/CMakeLists.txt`、`pxEngine_test` path、相關 docs 更新。
    CMake 收 `components/sw/effects/pixel_effects`；`components/effects` 已冇。
  - `nc_pixel_encode.c`／`nc_pixel_core.h`／`board.py`／`ncportgen.py`／docs 路徑更新。
- **測試**（全部通過）：
  - `bash tools/hosttest/run_all.sh` → **全部通過**；
  - `pixel_test` **434 passed, 0 failed**；
  - Matrix build **928.1 KB（`0xe8070`）** pass（+0 B；功能不變）；
  - 真機 OTA：`app=16fc64aa`；重上 pixel 資產後 mode `rainbow`、px64、
    **49.97 fps**（500 frames／10.01s）、`enc 633µs`／`tx 65µs`、i80 lane
    submitted 2063 == done 2063、fail0；`F082 avg19999 / bad0`；WebMaster 收回 COM5。

<a id="7-911"></a>

### 7.911 2026-12-22（文件：逐檔歸類指南 `docs/03_notes/file-placement.md`）

- 用家要求：更新文件，講清楚每個檔點解住喺個位／應該點歸類。
- 新增 **`docs/03_notes/file-placement.md`**：一句話判準、決策順序、逐層逐檔表
  （driver／exdriver／sw/pixel／sw/effects／tasks/render_task）、10 個邊界判斷例子、
  加新檔規則、舊名對照。
  - `driver/drv_*`＝ESP32 內建周邊／匯流排（drv_i2c／i80／spi／rmt／pwm／uart／sd／usb）；
  - `exdriver/drv_*`＝外部硬件 driver（drv_pca9685／drv_ws2812／drv_apa102／drv_enc）；
  - `sw/pixel`＝pixel 任務緩衝（環）／契約 header／engine／bench；
  - `sw/effects/pixel_effects`＝效果實作；
  - `tasks/render_task`＝所有渲染 flow（pca 係 lane；async 喺 drv_i2c `i2c_w`）。
- 更新 `docs/README.md` 索引（加 file-placement、更新 driver-layer／component-layout 描述）、
  `component-layout.md`、`behavior-taxonomy.md`、`driver-layer.md` 連結與過時行。
- 程式無改動；前節測試結果維持：`run_all` 全過、pixel_test 434、Matrix build 928.1KB、
  真機 app=16fc64aa i80 rainbow 49.97fps。

<a id="7-912"></a>

### 7.912 2026-12-22（共用 codec base 放返 `sw/pixel`；drivers 只留 protocol）

- 用家修正：有共用嘅嘢就應該放返 `sw/pixel`，因為呢層確實係共用 pixel 工具；
  `drv_ws2812`／`drv_apa102` 只做 protocol（zero-code vs clocked）。
- **最終分工**：
  - `sw/pixel/nc_pixel_codec.c`：共用 LED codec base（format table／`nc_px_format_*`／
    `nc_px_wave_default`／dither／lane order／codec object `nc_px_codec_init/new/free/frame/...`）；
  - `sw/pixel/include/nc_pixel_codec_priv.h`：內部 struct；
  - `drv_ws2812/nc_ws2812_codec.c`：WS2812／WS2812W／WS2815 zero-code waveform＋
    I80 bus packing；`drv_ws2812/nc_pixel_bench.c`（bench 要 WS＋APA 兩個 protocol，
    所以跟 protocol drivers；避免 sw→drv 循環）；
  - `drv_apa102/nc_apa102_codec.c`：APA102／WS2801 clocked SPI；`PRIV_REQUIRES pixel`
    （唔再依賴 drv_ws2812）。
  - `sw/pixel` 唔再 `PRIV_REQUIRES` drivers；`drv_ws2812` `PRIV_REQUIRES pixel drv_apa102
    esp_timer heap`；`render_task`／`main` 仍 require 兩個 drivers。
  - `file-placement.md`／component-layout／driver-layer／README／comments 全部更新。
- **測試**：`run_all` 全部通過；`pixel_test` **434 passed**；Matrix build **928.1 KB
  （`0xe8090`）** pass；真機 OTA **`app=ab592876`**：mode `rainbow`、px64、
  **49.97 fps**（500/10.01s）、`enc 668µs`／`tx 61µs`、i80 submitted 2065 == done 2065、
  fail0；`F082 avg19999 / bad0`；WebMaster 收回 COM5。

<a id="7-913"></a>

### 7.913 2026-12-22（8×8 單像素乒乓 NCE `pong8_effects`；Matrix `--tests` 映像；64 LED「只亮前 8 位」測試）

> 同日更新：用家覺得 pong8 只沿一條對角來回太無聊 → §7.914 以 `dvd_effects`
> （W×H／speed／jitter 可調、DVD 式微調）取代；`pong8_effects` 已刪。

- 用家：交第一個乾淨版之前做小測試——(1) 64 粒 LED 只亮鏈索引 0..7；(2) NCE 8×8 乒乓：
  一粒像素喺 8×8 彈、其他全黑（冇背景光）、每撞一次邊界轉一次色。
- **新增 `modules/effects/pong8_effects/`**：`pong8_effects.wat`、`build.json`
  （kind=effect abi=2 mem=65536 px=64 layer=4）、`README.md`、`pong8_sim.mjs`。
  `python3 tools/ncm_build.py pong8_effects` → `modules/out/pong8_effects.nce`
  **1048 B**（wasm 968 B；sha256 `332691ea…`）。
  - OUT region 0 = **192 B = 64 px × 3 B**（row-major `y*8+x`、RGB）；IN params 16 B；
    extras schema 24 B（`ball_speed` 1..8 def3 → interval = 120000/speed µs，每 tick 讀）。
  - 每 tick 清 192 B 再畫 **1 粒**；8 色 palette（紅橙黃綠青藍紫粉）。起始 (0,1)、
    vx=vy=1；撞邊 clamp＋反轉 → **32-step 週期**（16 格路徑、8 次撞邊）；
    x−y 奇數斜線 → **永遠唔撞角**（每次碰撞只轉一次色）。預設 speed3 = 40 ms／步。
  - Host sim `node modules/effects/pong8_effects/pong8_sim.mjs`：**16606 assertions PASS**
    （逐 tick 只 1 粒非黑、位置／palette 對 model；64 s 回起點；動態 speed 唔 reset；
    0／99 clamp 做 1／8；t 過 32-bit µs wrap 照行）。
- **Matrix 嘅 NCE 要 `--tests` 映像**：release（當時 app `ab592876`／fw `7ab92449-dirty`）
  冇 NCM（`NC_ENABLE_TESTS` 才編 `sw/plugin`＋`sys/ncm`；release `EXCLUDE_COMPONENTS ncm`）→
  上 `.nce` 後 `status ncm {}`、`nce pub 0`、`NCE skip_prog：bar64_effects mailbox nv=0`。
  要真機測 NCE：Windows native IDF（`.testenv/idf.cmd`；今次 WSL `E_ACCESSDENIED`）
  build `ESP32-S3-Matrix-LED-Textkit --tests`（`NC_TEST_IDS=0,3,4`、`NC_DISPLAY=OFF`）→
  image **1,089,968 B（0x10a1b0）**、app 分區 0x180000 尚餘 31%、sha256 `db612aad…`；
  備份 `artifacts/backup/matrix_tests_4308f150_20261222.bin`；舊 release 備份
  `artifacts/backup/matrix_release_ab592876_20261222.bin`。
  - Windows build 注意：`TEMP/TMP` 要指去 workspace（預設 %TEMP% 被拒 → GCC
    `Cannot create temporary file`）；subprocess pipe 要 sandbox 放寬（WinError 5）。
  - WebMaster OTA → `fw=4308f150`、`app=b545dc6c`、`idf=v6.1.1`、`rst=3`；換 fw hash →
    `fw_new=1` → `/data` wipe；`/data/pixel` 唔喺 project seed → 要重上 baseline `/pixel` 樹
    （effects.json／map／3 modes／README）＋測試檔。pixel 目錄唔齊時 `show_nlist 0`、mode 空白。
  - tests 映像都係**開機時** `ncm_declare` 掃 `/data/pixel/effects` 嘅 `.nce` 決定 ncm arena：
    冇 `.nce` → arena=0 → ncm 任務唔啟動（`started=0`）；之後再 upload `.nce` 都唔會 load → 要 reboot。
- **first8 測試**：`bar64_effects.nce`（618 B；width=8、level=160、reverse=0）＋
  `first8` mode（id70、pixel_n 192、`write:"rgb"`）＋registry `["first8"]`；reboot 後：
  0xF06B slice [0,64)：**index 0..7 = `a0a0a0`（灰白 160），index 8..63 = `000000`**
  （連續 3 張一致）；`0xF079` mode=first8、jobs1 runs1 skipped0；`nce` pub 497→2464 px192；
  `ncm` live bar64_effects bad0。用家肉眼確認「有一條邊邊 8 粒、純次序亮起」。
  映射採 **row-major `index = y*8+x`**：Zephyr `led-strip-matrix` DTS `circulative`＋driver
  `y*8+x`、Waveshare Color/Game demo `row*8+col`、xcr4k／Draeger 實機報告
  （index0 左上 → index63 右下）；Waveshare Font demo 用 `NEO_MATRIX_COLUMNS` 係 stale／不一致，唔跟。
- **pong8 真機**（刪 bar64／first8；只留 `pong8_effects.nce`＋`pong8` mode id71＋registry
  `["pong8"]`；reboot；tests image）：
  - `0xF079`：mode `pong8`、px64、jobs1 runs1 naprog1 **skipped0**；`0xF071`：eff avg **51 µs**／
    pair 93 µs／render `frame_us` 20003。
  - `0xF081` clear→10.08 s：**n=504（50.0 fps）、avg 20002 µs、sd 298、min 18106、
    max 21906、bad0**。
  - `status ncm`：live pong8_effects、backend wamr、**bad0 strikes0**、us 687、
    `p[192,1,0,1,0,0]`＋np1（ball_speed=3）；`nce` `pub 14160 px192`；
    `effect_registry.ncst` assets8 有 `pong8_effects` nce params（`ball_speed` 1..8 def3）。
  - **412 張 0xF06B snapshot／19.95 s（seq 1225..2220）**：每張 exactly 1 粒非黑、
    其餘 63 粒 000000；RGB 全中 8 色 palette、W=0；覆蓋 32-step 週期全部 32 個 state／
    16 個位置／8 色；k 非遞減（dk：0×15、1×316、2×79），0 backward；410 個 transition
    對照 model 撞邊次數（共 **120 次**）→ **0 colour mismatch**。→ 證實每撞一次邊界轉一次色。
    （0xF06B 第一次 call 會回上一個 snapshot（stale）；分析已丟第一筆。）
  - ⚠ **熱 upload／reload 會錯殺 NCE**：wall 超 16 ms 連續 8 次 → `連續 8 次超支 → 停用`
    （bad=1；`slot_tick` 20 s 開機寬限只包開機，包唔到之後 upload 觸發嘅 reload／prebuild）。
    今次一次 upload registry 後 pong8 被停用，reboot 後回復。另一次熱上載 `pong8.json`
    中途 **`rst=4`（panic）** 重開（當時 live 係 bar64，未係 pong8；重開後正常）。
    → 今次流程：**一次過放好檔案再 reboot**；tests 映像熱 reload 穩定性待查。
- 未做：用家講明之後才做「大掃除」test-only 項目（盤點：`main.c` dead test defines、
  無條件編入嘅 pixel bench／診斷、`nc_ui_demo`、ModeTest／EffectPerf／lab 等；今次冇刪）。
  `/cache/effect_registry.ncst` 嘅 `[效果] wave · builtin_c` 係 capability registry 嘅
  builtin C descriptor（wave／solid／ramp），同 live 效果／NCE assets 分開。

<a id="7-914"></a>

### 7.914 2026-12-22（`pong8_effects` → `dvd_effects`：DVD 式單像素彈跳，W×H／speed／jitter 可調）

- 用家：pong8 一直只喺同一條對角線來回「太無聊」；要舊式 DVD 螢幕保護嗰種——「大致有方向
  但會有少少微調」，唔好永遠同一條對角；速度可調；要可以輸入矩陣闊高（而家 8×8，下次 16×16）。
- **刪 `modules/effects/pong8_effects/`（4 檔）；新增 `modules/effects/dvd_effects/`**：
  `dvd_effects.wat`、`build.json`（abi2 mem65536 px256 layer4）、`README.md`、`dvd_sim.mjs`。
  `python3 tools/ncm_build.py dvd_effects` → `modules/out/dvd_effects.nce` **1781 B**
  （wasm 1701 B；sha256 `93628982…`）。
  - OUT 768 B = 256 px × 3 B（row-major `y*W+x`、RGB）；只用 W×H，其餘每 tick 清 0。
  - extras（slot6..9）：`width` 2..64 def8、`height` 2..64 def8（W*H>256 → h=256/w）、
    `ball_speed` 1..8 def3（interval=120000/speed µs）、`jitter` 0..8 def4。
    **`pixel_n` 要 = W*H*3**（8×8 192、16×16 768）。
  - 運動：16 subpx = 1 px；x 固定 ±16（1 px/step）、y ±{4,8,12}（0.25–0.75 px/step）；
    每次撞牆（非撞角）50% 機會 ±jitter 調 |vy|（clamp 4..12）→ 斜率游走；LCG seed 0x12345678。
    撞角兩軸反轉、只轉一色（略過 jitter）。起始格中心、方向右下、色 0。
    W/H 改 → 置中 reset；speed／jitter 改唔 reset。
  - `jitter=0` = 固定 2:1 斜線（8×8 只 27 格、會循環）；預設 4 會巡勻。
- **Host sim `node modules/effects/dvd_effects/dvd_sim.mjs`：69792 assertions PASS**
  - 8×8 64 s：每 tick 1 格非黑、位置/色對 model；1600 步／325 撞邊／21 撞角／**64/64 格**。
  - 16×16 64 s：**253/256 格**、156 撞邊、2 撞角；10×16：158/160；32×32 → clamp 32×8。
  - jitter=0 → 24 格；開返 4 → 64/64；8×8→16×16→8×8（reset）；speed 動態／0／99 clamp；u32 wrap。
- **真機（Matrix 64 px，tests 映像 fw4308f150／app b545dc6c）**：upload `dvd_effects.nce`、
  `dvd8` mode id72（pixel_n192 width8 height8 ball_speed3 jitter4）、registry `["dvd8"]`；
  刪 `pong8_effects.nce`／`pong8.json`；reboot → mode dvd8；冇 crash；boot 20 s 後幾次超支
  warning 之後回復（bad0 strikes0）。
  - `0xF079`：mode dvd8、px64、jobs1 runs1 naprog1 **skipped0**；`status ncm`：live dvd_effects、
    backend wamr、**bad0 strikes0**、us 653、max_us 280940、`p[192,1,0,1,0,0]` np4；
    `nce` pub 10413 px768；registry assets 有 dvd_effects keys
    `[…,width,height,ball_speed,jitter]`。
  - **0xF06B 515 張 snapshots／24.98 s（seq 455..2719）**：每張 exactly 1 粒非黑、其餘 63 黑；
    8 色齊；觀察到 63/64 格（model segment 64/64）。**494 段連續狀態 run 完全對中
    deterministic model（step 876..1473，598 步；gap 0:391／1:102／2:1）** → 包括 LCG jitter
    路徑 100% 命中、0 mismatch；段內 124 次轉色全部係 model 撞邊事件。→ 證實唔再困死對角、
    撞邊轉色。（第一張 snapshot 係 stale，分析已丟。）
  - `0xF081` clear→10.08 s：**n=504 → 50.0 fps**、avg 20000 µs、sd 402、min 17223、max 22798、bad0。
- 16×16 真機未做（Matrix 只有 64 px；要有 16×16 map，例如 `matrix16.full`；mode 範例
  喺 `dvd_effects/README.md`：pixel_n 768、width16、height16）。舊 pong8 嘅 §7.913 保留歷史。
- 未做：大掃除。

<a id="7-915"></a>

### 7.915 2026-12-22（`dvd_effects` 加 `brightness`；NCE 建置／上載規則釐清）

- 用家：效果太光 → 「讓我輸入參數控制亮度」；驗證時設 ~1/3 光（75–100）就夠。
- **`dvd_effects` 新增 extra `brightness` 0..255 def 85**：輸出 RGB = `palette × brightness / 255`
  （0 = 全黑、85 = 1/3、255 = 原本全光）。extras 5 個（width／height／ball_speed／jitter／
  brightness = slot 6..10）；IN params **24 B**、schema **91 B**；state +32820；每 tick 讀，
  改 brightness 唔 reset 位置。`dvd_effects.nce` **1964 B**。
- host sim `node modules/effects/dvd_effects/dvd_sim.mjs`：**70461 assertions PASS**
  （加 brightness 255／85／0／300-clamp）。
- 真機：upload 新 `dvd_effects.nce` + `dvd8` mode（brightness=85）→ **reboot**（同 fw／app，
  `fw_new=0`，/data 保留）→
  - `0xF06B` **533 snaps／24.98 s**：每張 exactly 1 粒非黑；8 色 hex 全部 = `palette×85/255`
    （`551010／552e08／554d10／155520／104c55／152555／381c55／551842`，max channel 85）；
    觀察 63/64 格；對中 model step 511..1106（506 runs，gap 0×416／1×90）→ 64/64 格、
    115 次轉色、0 mismatch。
  - `0xF081` n=503、avg 19999 µs、sd 523、bad0（~50 fps）；`status ncm` bad0 strikes0 us724、np5；
    registry asset `dvd_effects` params 尾 5 個有 `brightness 0..255 def 85`。
- **NCE／NCT 建置同部署（用家釐清）**：
  - `python3 tools/ncm_build.py <name>` **只 build 一個 `.nce`** → `modules/out/`；
    **唔使 build firmware、唔使 OTA**。`--tests` 映像只係「runtime 有 NCM／WAMR」嘅一次性前提；
    之後改 effect 只需 rebuild 個 `.nce`。
  - 上載 `.nce`＋mode JSON＋registry 之後 **reboot** 係正常程序；「熱 upload」唔存在／唔靠佢
    （auto-reload／0xF06F 只係附帶路徑，可以搶佔／出錯；改完檔案 reboot 一次最乾淨）。

<a id="7-916"></a>

### 7.916 2026-12-22（大掃除 ①：`ports/project` 只留 14 個硬件 default project）

- 用家定案：`ports/project/` 只保留 14 個「同板同名」default project（每塊硬件基準）；刪 11 個
  test／demo／bench 變體：`ESP32-S3-Control-Panel-F-ModeTest`、`ESP32-S3-Matrix-EffectPerf`、
  `-Matrix-LED-Textkit`、`-Matrix-Show`、`-SuperMini-16lane`、`-16lane-espnow`、`-LED-Textkit`、
  `-RMT`、`-SP485`、`-Zero-Show2400`、`-Show9600`。`ports/hardware` 不變。
- 修引用：`tools/bench/lvgl_matrix.sh`（→ CP-F default）、`docs/02_guides/build_and_flash.md`、
  `driver-config.md`、`test-environment.md`、`firmware/main/Kconfig.projbuild`、
  `ports/hardware/S3/ESP32-S3-SuperMini/driver.json`。
- `portgen_test/test_led_schema.py`：兩個「project 覆寫 pixel → 讓位」測試原本靠已刪 project →
  改喺 `artifacts/hosttest_led/` 建臨時 project（sdkconfig fixture）；**test_led_schema OK**。
- 順手修 `tools/board.py check` 舊 error：CP-F project `sdkconfig.defaults` 嘅
  `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=0` 搬去 hardware CP-F（512→0，記 2026-12-20 調整原因）
  → **0 errors**（21 warnings 不變）。
- 未逐個改：`modules/lab/*` 有啲 lab script 仍引用已刪 project 名（歷史 lab；要跑再對）。

<a id="7-917"></a>

### 7.917 2026-12-22（文件大掃除：`status.md` 分頁系統）

- 用家：唔好刪文件，要整理；累積太多 → 設計分頁；例：status 太長，舊嘅分批。
- status 原檔 1.9 MB／27,660 行／906 節 → **`docs/00_pm/status.md` 變分頁索引**；
  原 §7.x 原封搬去 `docs/00_pm/status/page-NN.md`，**每頁 100 個 §**：
  page-01 §7.1–7.100 … page-10 §7.901–7.1000（現 10 頁）；頭部「1–9 總覽」→ `status/overview.md`。
  每頁有 prev／index／next nav＋每節 `<a id="7-N"></a>`（重號 7.472／7.630 → 後者 `-2`）。
  Index：最新 § 清單、頁碼表（範圍／日期／大小）、全 § 目錄（連 page anchor）。
- `tools/status_pages.py`：`split`（一次性）、`index`（重建 index）、`check`
  （頁範圍／連續／anchor／index）、`find <N>`（§→頁／anchor）。
  `python3 tools/status_pages.py check` → OK。
- 之後新增 §：加去最後一頁尾（現 page-10）→ `python3 tools/status_pages.py index`；
  §7.1000 後開 page-11。規則同步：`AGENTS.md` 鐵律 5、`docs/00_pm/README.md`、`docs/README.md`。
- 其他大檔（AGENTS 317 KB、cache-files 91 KB…）今次未分頁；status 係最大；之後可照同一方式。

<a id="7-918"></a>

### 7.918 2026-12-22（`example/matrix-dvd8` 完整範例；`modules/lab` 一次性 lab 大掃除）

- 用家：加 `example/` 範例（例如 `dvd_effects.nce`）——把板上 pixel 檔完整保留，上載就重現；
  第一個版本要有短說明。另問 `modules/` 超多測試要唔要全留做證據 → 定案：一次性 lab 唔使留，
  方法／結果留 docs 就夠。
- **`example/matrix-dvd8/`**：
  - `pixel/` = 2026-12-22 由板上 `/pixel/` 原封抄嘅 12 個檔（size／sha 對 manifest）：
    `registry.json`（list dvd8）、`effects/effects.json`、`effects/dvd_effects.nce`（1964 B）、
    `map/matrix.json`、`modes/{dvd8,rgb_breath,rainbow,white_breath}.json`＋READMEs。
  - `upload.py`：對 manifest 只上載未一致檔；若板上有 `.nce` 運行緊，先刪 `/pixel/effects/*.nce`
    → reboot（冇 `.nce` 開機唔起 NCM）→ 上載 pending → reboot → `0xF06B` 驗 `dvd8`／1 粒非黑／
    scaled hex 85 → `✓ 重現成功`。一致就 skip 上載直接 reboot＋驗。
  - `README.md`＋`example/README.md`：硬件（Matrix 8×8、GPIO14）、`--tests` 映像前提、檔案表、
    參數（brightness 85 等）、重現步驟、驗證數字。
  - **實測**：delete `/pixel/modes/README.md` 模擬不一致 → 執行 upload.py：
    1 個 pending → 有 `.nce` → 刪 nce、reboot(up_s 11) → 2 pending 上載 → reboot(up_s 10) →
    `✓ 重現成功：mode=dvd8、seq=34、(2,3) 色 155520`；再跑一次（0 pending）→ reboot →
    `✓ 重現成功：seq=180、(1,7) 色 381c55`。
  - ⚠ 直接熱上載 12 檔（唔先清 `.nce`）實測會 timeout／`rst=4`／`plan 冇有效 job`；
    清 `.nce`→reboot 再上載就 OK（tests 映像嘅 pixel 自動 reload 老問題；正常程序係上載完 reboot）。
- **`modules/lab` 大掃除**：刪 12 個一次性 lab（`bench_lab`、`espnow_lab`、`fps_sync_lab`、
  `log_tick_lab`、`net_rx_lab`、`onewire_ota_lab`、`p4_nano_cp_ota`、`p4_nano_net_lab`、
  `p4_wifi6_db_c5_ota`、`sp485_lab`、`state_format_lab`、`sync_lab`；~1.1 MB）；方法／結果
  已記喺 docs（`modules/lab/README.md` 有對照表；相關 10 份 docs 頂部加大掃除 banner）。
  保留 build/test 依賴：`components/`（tests／EffectPerf）、`native_effects_lab/`（pxEngine test）、
  `data/`；＋細嘅 golden/reference labs（api_cost／bench_compare／plugin_v2×2／memclass／
  state_schema／i80_pack）。`modules/effects` 8 個 effect 源碼（<100 KB）保留作 NCE 範例／docs 引用。
- `modules/out`／`build`（gitignored）`--clean` 後重建：移除舊 `pong8_effects.*`，現有 14 個
  對應模組；`dvd_effects.nce` 仍 1964 B（sha 0ba3f306…）。
- 未改：tests 映像 auto-reload code（要 rebuild 映像＋失效 project，今次唔掂）；其他大檔未分頁。

<a id="7-919"></a>

### 7.919 2026-12-22（AGENTS.md 重整：326 KB → 86 KB；刪歷史堆疊、更新現況、§0.7 方向）

- 用家：AGENTS 好長、似有過期／衝突 → 整理到最新；有明顯衝突先問。
- **AGENTS 326 KB／1,839 行 → 86 KB／~1,289 行**：
  - 刪：頂部全部舊「最新更新」堆疊、§17 900 行歷史表（原本亂序，中間仲插咗 `modules/lab` 一節）、
    尾段 7.838–7.918 blockquote。**唔另開 history 文件**（用家：status 已經有 → 唔好重複）；
    歷史睇 status 分頁／git。
  - 新：header 現況快照、**§0.7 第一個版本方向**（用家定案）、§10.7 最新分層／NCE、
    鐵律 11 改「一次性 lab 唔需要留」、新增鐵律 13「上載完 reboot」、§17 縮短。
  - 修過期：host tests 46→**47 支**（總 51）；移除／標註已刪 projects（ModeTest／EffectPerf／
    Matrix-LED-Textkit 等）嘅命令；目錄圖（`example/`、`components/exdriver`、`components/sw/effects`、
    `ports/TFT`、`modules/lab` 現況、`status/`）；`test_ncm_action` → `modules/lab/components/`；
    `ports/panels` → `ports/TFT`；Windows 本機 build 方法註記。
- **用家講清楚嘅 conflict**：
  - `--tests` 影響：`NC_ENABLE_TESTS` 加 0xF0xx 測試指令＋lab components＋plugin/ncm/WAMR；
    Matrix 現成對照 release **950,416 B** → tests **1,089,968 B**（**+139,552 B≈+136 KB**）；
    NCE 只係其中 WAMR 部分。**方向：NCE 由 `--tests` 分離、release 都要用到**（待辦）。
  - `tasks.json`：`level` 合法 **-1..7**；`-1` = 唔啟動；`level >= 0`＋affinity 非 `[0,0]` 才跑（慣例 4）。
    **`65535` 唔係 magic**（超範圍 → invalid → 當冇寫 → fallback 固件 default）；用 `-1`／`4` 就得。
    方向：pixel 預設編入所有（支援）固件、`tasks.json` 開關（§0.7 待辦；今次未改 code）。
- `status_pages check`：10 頁、910 節、索引 113 KB OK。

<a id="7-920"></a>

### 7.920 2026-12-22（§0.7 澄清：build 唔讀 `tasks.json`；NCE 要連 `test_ncm_action` 一齊搬）

- 用家問：NCM／WAMR 係咪應該攞返出嚟用？build 係咪跟 `tasks.json` 決定寫唔寫入？定係不管三七二十一全部寫？
- **事實（2026-12-22 未改之前）**：**build 唔讀 `tasks.json`**。build 由 sdkconfig 定：
  `CONFIG_NETCORE_PIXEL`（逐板；5 個 S3 板有）、`CONFIG_NETCORE_CONTENT`（default n；現時
  Generic-16IO／NoPSRAM／PSRAM／Zero 有；Matrix 要靠 project 但已刪）、`NC_ENABLE_TESTS`（`--tests`：
  測試指令＋lab components＋`sw/plugin`／`sys/ncm`／WAMR）。`tasks.json` 只係 runtime：
  已 compile 但 `level:-1` 仍會喺 `status tasks` 見到（只係唔跑）；未 compile 嘅 task 本身唔會出現。
- 用家語義：**如果 build 係逐 project 獨立定製，就應該跟 `ports/.../data/config/tasks.json`**——
  ports 設 `level:-1` → 該 task 直接唔 build／板上面見唔到；板上 runtime 設 `-1` → 只係關閉。
  （目前 ports -1 只係 runtime 唔跑；待辦，見 AGENTS §0.7。）
- 用家問 NCM/WAMR：**應抽出 `--tests` 畀 release 用**。但唔止 `sw/plugin`＋`sys/ncm`＋WAMR：
  `modules/lab/components/test_ncm_action/nc_ncm_boot.c`（NCM 開機接線＋`ncm_effect_load` hook，22 KB）
  都係 `test_` component，只喺 tests 收 → 要一齊搬去 production（例如 `components/sys/ncm_boot/`）＋
  開 `NC_ENABLE_NCM`，release 先真係載入到 `.nce`。未做（§0.7 待辦①）。
- AGENTS §0.7 已更新呢兩點。

<a id="7-921"></a>

### 7.921 2026-12-22（NCE／NCM／WAMR 入 release；`tasks.json` 做 build-time task 開關；Matrix 可重建 pixel＋NCE）

- 用家定案：NCM／WAMR 係系統基礎能力（唔使 `--tests`、唔使開關）；`tasks.json` 要列齊全部 task；
  build 跟 `tasks.json`：ports `level:-1` → 唔 build／板上見唔到；board runtime `level:-1` → 關閉。
- **Build 改動**：
  - `firmware/CMakeLists.txt`：`sw/plugin` 一律加入；`sys/ncm` 唔再 `EXCLUDE_COMPONENTS`；
    **`components/sys/ncm_boot/`**（由 `modules/lab/components/test_ncm_action/` 搬入，22 KB、WHOLE_ARCHIVE）。
    S3 全部 build 讀 WAMR defaults＋patch（`sdkconfig.tests.defaults` 檔名 legacy）；非 S3 plugin stub。
  - task components：build 讀 `ports/project/<...>/data/config/tasks.json`（CMake string(JSON)）→ `NC_TASK_OFF`；
    `level==-1` → 該 component 唔加入；缺 entry／`--no-project` → 舊行為加入；`lvgl_task` 同跟。
    `firmware/main/CMakeLists.txt` 嘅 trigger／schedule／render REQUIRES 跟 `NC_TASK_OFF`；`main.c` 嘅
    schedule/render include／call 加 `NC_TASK_NO_*` guard。
  - `Kconfig NETCORE_CONTENT default y`；Matrix hardware 加 `CONFIG_ESP_MAIN_TASK_STACK_SIZE=8192`、
    `CONFIG_NETCORE_PIXEL_PACK_PSRAM=y`（原先喺已刪 LED-Textkit project）；Matrix `system.json` usb0 **msc 1→0**；
    Matrix tasks.json：render/encode/paint/effect 4、trigger 2、lvgl -1、schedule -1。
  - **14 個 default project tasks.json 全部列齊 7 個 task**（render_task／pixel_encode_task／pixel_paint_task／
    pixel_effect_task／lvgl_task／trigger_task／schedule_task；保留既有 level，缺嘅補 -1/預設）。canonical JSON。
- **Build 數字**（default `ESP32-S3-Matrix` project，idf v6.1.1）：
  - tests `fw=398b34b4-dirty`／app `ddcbe5c2`：**1,081,712 B**（sha `6c8f3c16…`）；
    **release app `2307712f`：1,054,032 B**（sha `70fc5d82…`）。
  - 舊 tests 1,089,968 → 新 tests **−8,256 B**；舊 release 950,416 → 新 release **+103,616 B（+10.9%）**；
    **release→tests 而家只差 +27,680 B**（0xF0xx tests）。
  - 備份：`artifacts/backup/matrix_release_new_398b34b4_20261222.bin`、`matrix_tests_new_398b34b4_20261222.bin`
    （舊 `matrix_tests_4308f150_20261222.bin`、`matrix_release_ab592876_20261222.bin` 仍留）。
- **真機**（Matrix 64 px，COM5）：
  - 第一次 OTA default Matrix build：`system.json` msc=1 → storage `usb`、FAT 交 host → `/pixel` 讀唔到；
    改 msc 0 再 OTA。再發現 main stack 3,072 → `render/encode/paint/effect started=0`、`rst=4`；
    補 stack 8192＋`PACK_PSRAM=y` 後 0x1005 四 task started1。
  - **release 映像**：`0x1005` 見 render_task／pixel_encode_task／pixel_paint_task／pixel_effect_task started1，
    **冇 lvgl_task／schedule_task**（tasks.json level=-1 → 唔 build 真生效）；`ncm` 有登記（無 `.nce` 時 started0）。
  - 上載 `example/matrix-dvd8/pixel/` 12 檔 → reboot → **`mode=dvd8`**；`status ncm` live `dvd_effects`、backend wamr、
    **bad0 strikes0**、us 692、p `[192,1,0,1,0,0]` np5；`nce` pub 830 px 768；`0xF079` jobs1 runs1 naprog1 **skipped0**；
    40 張 snapshot 每張 1 粒非黑／dvd8、8 色、29 cells；`rst=3`。**→ NCE 唔使 `--tests` 都用到。**
  - 現時板上：**release** `fw=398b34b4-dirty`／app `2307712f`；`/pixel`＝example 12 檔；`/config`＝Matrix default seed。
- **AGENTS/docs**：§0.7 改「已實作」；header／§5／§7／§10.7／鐵律 11/13／故障表更新；
  `example/README.md`、`example/matrix-dvd8/README.md`、`modules/effects/dvd_effects/README.md`、`modules/lab/README.md`
  由「`--tests` 先有 NCE」改「2026-12-22 起 release 都有」；plugin/sdkconfig 註解更新。
- 未做：`CONFIG_NETCORE_PIXEL` 未開到全部板（CP-F／SuperMini／N16R8 等）；AOT 未定仍唔包；
  `schedule_task` 所有 default 預設 -1（要用就改 level＋rebuild）；未 push。

<a id="7-922"></a>

### 7.922 2026-12-22（v0.1.0 release prep：fresh-clone host tests、status gate、script mode、入口文件）

- 用家：想合 main 再發第一個版本；先做快手 release blockers（未 merge／未 tag／未 push／未上板）。
- **fresh clone host tests**：4 支 cJSON test（cfgstruct／panel／tft／portgen）改由已追蹤的
  `web_tools/wasm/cJSON.c/h`（同 managed cJSON 1.7.19 同 hash）編譯，fresh clone 不用 IDF；
  `firmware/main/idf_component.yml` pin cjson `1.7.19~2`／esp_tinyusb `3.0.1`，
  plugin pin WAMR `2.4.0~1`；舊「WAMR 只喺 tests」註解更正。
- **status gate**：`status_pages.py` 的 KB 用正規化 LF bytes（唔再跟 checkout 換行）；
  `status.md` 索引重建；page-10 頁頭改 22 節；`check` OK。
- **WebMaster**：2 個 stale tests 更新（CP-F `SPIRAM_MALLOC_ALWAYSINTERNAL=0` 已移去
  hardware sdkconfig，test 要 project＋hardware 一齊讀；tasks.json 大掃除後 14 個 default）；
  pytest 424 passed、1 skipped。
- **scripts**：30 個 `.sh`／`.command` 由 100644 → 100755。
- **docs**：README 元件樹／現況（Matrix＋Control-Panel-F、47 tests、24 JS、8011）、
  build_and_flash v6.1.1／三 target／WAMR、tools README 47 tests、WebMaster README 425 tests；
  修 entry docs 3 條壞 link。
- **CI**：workflow 草稿準備好，但 GitHub OAuth 憑證無 `workflow` scope，推送 `.github/workflows/ci.yml` 被拒；為咗出 v0.1.0，今次 release cut 唔包含 CI workflow，之後用有 scope 嘅憑證加返。
- 驗證：`status_pages check` OK；`bash tools/hosttest/run_all.sh` 47/47；
  pytest 424 passed／1 skipped；`make.py build ESP32-S3-Matrix --fresh` 成功，
  1,054,032 B（`0x101550`、分區剩 33%）。
- **未修（下一 task，不可當 finished）**：跨 decoder handler 共用 static 的 S3／P4 race
  （2 個 S3 default：Mini-Nano／N16R8；3 個 P4 default 有 decode1 route）；另有未根治
  TLSF heap／`rst=4`。v0.1.0 只可作 developer preview。

<a id="7-923"></a>

### 7.923 2026-12-22（用家定案：雙 decoder shared-static 列 v0.1.0 known limitation；先發第一版）

- 用家定案：兩核獨立、唯一接口係緩衝／queue、核心之間唔可以直接溝通係硬規則，高於一切；
  雙 decoder 同時用嘅機會好低、NC4 指令密度低、兩邊同時撞同一 command 機會極低；
  v0.1.0 唔加全域 cross-core lock，先留文件提示，再發第一個版本。
- 文件：新增 `docs/03_notes/dual-decoder-reentrancy.md`（觸發條件、受影響 default、
  workaround、新 handler 規則、日後 per-decoder context／queue 方向）；
  `CHANGELOG.md`、README §6、AGENTS header 都有明示；唔當成一般路徑／v0.1.0 blocker。
- Release：先做 release 快修，再由 `v0.1.0` tag clean build Matrix release；
  SHA-256／`fw`／`app` 喺 GitHub Release。

<a id="7-924"></a>

### 7.924 2026-12-22（v0.1.0 真・第一版：default 全部 decode0；雙 decoder 留 future／opt-in）

- 用家：雙 decoder 分兩個核心係之前測試嘅一部分；第一個版本先放返 core0，
  再把 `v0.1.0` tag 移去新位置重新發佈。
- 改五個 default project 嘅 `system.json` routes：`decode1` → `decode0`
  （S3 Mini-Nano／N16R8、P4-ETH／NANO／WIFI6-DB）；其他 default 本身已係 decode0。
  **v0.1.0 出貨全部 default 都係單 decoder（core0）**；decode1 code 保留，日後要再試先自行 opt-in。
- `docs/03_notes/dual-decoder-reentrancy.md` 改為 future／opt-in known limitation；
  README §6、CHANGELOG、AGENTS header 同步。之前 §7.923 嘅 accepted limitation 只再適用於
  自行開 decode1 嘅情況。
- `v0.1.0` tag 移到新 commit 並重建 release artifact（SHA／app／size 見 GitHub Release）。
  原 release assets 已替換；main 仍係唯一 branch。

<a id="7-925"></a>

### 7.925 2026-12-23（夜鶯移植計劃、專案 skills、三角波半周）

- [移植計劃](../nightingale-migration.md)及[製作標準](../../storymode製作標準.md)。StoryMode、Master USB 及工具仍待移植。
- 沿用 tri_now，F=5 配 phi 3072／1024。移除額外 sin 查表，C 及 WebMaster 驗過範例。修復 pxMap_bench 舊資料結構。
- env=macOS idf=- dev_idf=- board=- cid=- fw=- app=- img=unknown git=c022cf9f（基線）。host 47/47。值流 38,400 值 × 100 輪 × 7 組，改前後 tri_now checksum 1C488025。舊 show 配對量測 64／960／9600 px × 1／4 jobs（fixture 另有兩種未識別 motor 段，未測馬達）。夜鶯 host P01–P08 及 RGB 診斷通過。未上板，RS485、50 fps、總延遲 <20 ms 未驗。

<a id="7-926"></a>

### 7.926 2026-12-23（夜鶯跨板效果對映）

- [移植計劃](../nightingale-migration.md#跨板效果) 補逐段覆寫及同步驗收。更正製作標準中 Slave 3 RGB1 嘅虛擬長度與各板時間基準。只改文件，未實作 cross.*，未上板。

<a id="7-927"></a>

### 7.927 2026-12-23（夜鶯全部燈效函式納入驗收）

- AGENTS 及[移植計劃](../nightingale-migration.md#完整燈效驗收)明訂完整支援，包括未被演出引用嘅效果。逐項比對來源 Cross 註冊表，15 個 key 全部列入待辦。今次只更新要求，未移植或上板。

<a id="7-928"></a>

### 7.928 2026-12-23（夜鶯移植計劃隊友版 PDF）

- [三頁 PDF](../nightingale-migration.pdf) 整理移植範圍、跨板接力及實機驗收條件。已檢查排版及 15 個跨板效果名稱，實機驗收仍待進行。

<a id="7-929"></a>

### 7.929 2026-12-23（夜鶯分板 RGB、StoryMode 匯出及 USB 模擬）

- `env=macOS idf=v6.1.1 dev_idf=- board=- cid=- fw=- app=- img=unknown git=f8a1b4f1`
- [執行進度](../nightingale-migration.md#執行進度)及[四頁 PDF](../nightingale-migration.pdf)。Nightingale ea35e84e0 註冊 237 個 ColorPicker 及 15 個 Cross 鍵。現有三個 RGB、六個 Cross 鍵支援部分參數，未完成全庫對照。
- 新增 cross_breath、cross_fade，直接生成 12-bit 值流。修正分色寫入漏抖動及相位逐子幀重複遞增。主機逐格驗證 189＋70 粒、四方向、60 秒三色呼吸。WebMaster 匯出分板 ZIP。USB 測試用兩個模擬 CID，涵蓋備份、讀回及中斷復原。
- 主機 47/47、WebMaster server／frontend／files／addr／contract 44/44、lab gate 通過。另驗選色器 DOM、波形值及既有 pulse_effects.nce、test_hello_tasks.nct 打包。未上板。
- macOS ESP-IDF v6.1.1，ESP32-S3-Matrix release 建置。雙子幀 1,059,520 B，SHA-256 `b3d35787f57498e232a2cec39ec68c472113680a31ca4b7b5bd30af6f023ffe5`。還原預設單子幀後 `artifacts/ESP32-S3-Matrix.bin` 1,058,496 B，SHA-256 `abd2e3204f289fabad573146461e3faac15bf7aa42025f7bb72541f05d37975a`，映像描述 `f8a1b4f1-dirty`。既有 TAG／reply_bin 未使用警告。此板設定只供編譯核對。
- [舊 Master T01](../../02_guides/nightingale-nc4.md#本輪量測) 33,300 次零失敗，最大 RTT 21.926 ms。未測新韌體 RS485、跨板同步、50 fps 或指令至光電終點。未改寫現場裝置。

<a id="7-930"></a>

### 7.930 2026-12-23（SuperMini 獨立 RMT 單燈測試專案）

- [專案](../../../ports/project/S3/ESP32-S3-supermini-Net_Core_Combined/README.md)沿用 SuperMini 硬件。原 default 保留。RMT 單獨編譯時，編碼量測及 render 使用格式預設時序，避免引用未啟用嘅 I80 參數。
- tenv 上次快取 `env=macOS idf=v6.1.1 dev_idf=- board=- cid=- fw=- app=- img=unknown git=f8a1b4f1`。今次 macOS IDF v6.1.1，`--tests` 映像 `artifacts/ESP32-S3-SuperMini__ESP32-S3-supermini-Net_Core_Combined.bin` 1,067,680 B，描述 9a0de362-dirty，app 0639d337，SHA-256 `1067093083fdb764af798401c8f58954825e92cd4b3b114cd416743e926e0ea5`。
- 47 項 host 測試、5 個 pixel JSON、6 份 build 預置與來源比對通過。指定測試埠 `/dev/cu.usbmodem1123301` 反覆斷線，讀取報 Errno 6。未確認板上 CID，無寫入，未量 50 fps 或光電延遲。

<a id="7-931"></a>

### 7.931 2026-12-23（SuperMini 真機燒錄、燈效上傳及四子幀節拍）

- `env=macOS idf=v6.1.1 dev_idf=v6.1.1 board=ESP32-S3-SuperMini cid=7C64 fw=36f2b83c-dirty app=e03f8b49 img=unknown git=36f2b83c`。tenv 只探測指定 USB Serial/JTAG 埠 /dev/cu.usbmodem1123301。MAC 1c:29:04:cc:7c:64。先備份原有 4 MB Flash 並驗證摘要，再用 make.py --full 燒錄。停在 ROM download 後 watchdog reset 成功開機。
- 初版 36f2b83c／1ccad4d3 每 20 ms 只送一個子幀，500 ms 內 MODE_GET 只前進 120 ms。render 節拍改為視覺幀時間除以子幀數。主機 47/47。USB NC4 OTA tests 映像 `artifacts/ESP32-S3-SuperMini__ESP32-S3-supermini-Net_Core_Combined.bin`，SHA-256 `e0aaf1fae4cc5c8520f814981269aa21557fc67b47213be00a02c6247ede99f1`。sys、0x2207、映像版本及 app 一致。5 份 pixel JSON 上載及重啟後讀回一致。0x1005 四項 level 4 已啟動，模式 2 正弦及模式 1 三角波均有進度。
- 三角波 0xF081 取樣 2,011 個輸出間隔，平均 4,999 µs，最短 4,413、最長 5,650。WebMaster 連線另測 20.005 s，每半秒抽查 0x3104，按兩秒循環累計 998 步，約 49.89 fps。同期輸出計數增加 4,005 個子幀，starved／late／overrun 無新增。抽查無法證明逐秒 50 幀或無掉幀。開機曾警告 GPIO48 已被佔用，隨後 RMT 初始化成功，0xF06B 有綠色值變化。實際光度及總延遲未量。

<a id="7-932"></a>

### 7.932 2026-12-26（夜鶯演出匯入與雙板 RGB1 試播）

- `env=macOS idf=v6.1.1 dev_idf=- board=- cid=- fw=- app=- img=unknown git=ec830087`。SuperMini 編譯通過，`artifacts/ESP32-S3-SuperMini__ESP32-S3-supermini-Net_Core_Combined.bin` SHA-256 `4165bbd61f84d842a4fcbe5bd546b24c95c4b88f5b92016a33d394df4a6882c7`。未接板，未燒錄，未量 RS485、50 fps 或 USB 至光度延遲。
- 來源 ea35e84e0 工作樹含本機改過的 storyMode_0_v2.json。31 份演出共 6,783 段，使用 99 個效果鍵。目錄 307 項，含 237 項 ColorPicker、15 項跨板及 55 項額外來源鍵。4 項選色器及 12 項跨板支援部分參數。詳見[移植計劃](../nightingale-migration.md)。
- 主機 47 套及 schema 通過。S2、S3 各 17,750 幀比較 C 與 JS，含四子幀，未與原版硬件對拍。WebMaster 425 通過，pycparser 未能解析 nc_file_action.c，跳過 1 項。選色後 API 匯出 ZIP，8 檔解壓檢查通過。

<a id="7-933"></a>

### 7.933 2026-12-26（演出幀號、五個 NCE 及跨板試播）

- `env=macOS idf=v6.1.1 dev_idf=- board=- cid=- fw=- app=- img=unknown git=2283aeb6`。SuperMini tests 映像 `artifacts/ESP32-S3-SuperMini__ESP32-S3-supermini-Net_Core_Combined.bin`，SHA-256 `10eb91d08b04ed517ab94161cdc4994550685193c29db5c6b3dc57ee708628ca`。未接板，未燒錄，未驗 WAMR 實機效能、RS485、50 fps 或光電總延遲。
- 可選 IN 0xFFFD 由 pixel_effect_task 在有槽可寫時送幀號，載入即按 OUT 大小開信箱，舊模組沿用背景節拍。mode 參數上限由 6 增至 8，超限明確拒絕。五個模組用 clang wasm32 MVP 重建，與範例逐位元相同。參見[範圍與操作](../nightingale-migration.md#nce-試播與驗證)。
- 主機 47 套及 schema 通過。從 ZIP 取 59 個模式經 C parser 及 layout 核對選燈順序，再由 Node 執行包內的 WASM。定量閃光按來源兩幕及六板 RGB1 重建，20,400 幀及跳轉通過。另核對五種色盤／彩虹及七種 8×8 點陣模式。沒有使用 FastLED 函式庫。
- 從 ea35e84e0 工作樹的 patterns_cross_effects.cpp 抽出蓄能及自然節奏電漿函式，以 plasma_combinations.cpp、lightningStyle.h 及原 JSON 編排建立獨立 C++ 主機參考。色彩運算換成線性整數縮放、蓄能綠色控制點直接內插、電漿種子 0。這項對照只驗在此色彩政策下的演算法，未驗實燈觀感。按板號依次匯出蓄能 S2–6 每板 1,000 幀、電漿 S1/3/4/5/6 每板 3,765 幀。原始 RGB SHA-256 `5b497f896694c6ac013f47b45b690def6f359aa6d0ccd512ea825ed15171bb2a`。以 (x×60+127) 整除 255，修正轉場藍色通道 3 個值的捨入差異後，6,477,060 個值一致。驗證摘要留在 highlight.js。
- WebMaster 426 通過，pycparser 對 nc_file_action.c 的限制跳過 1 項。五個 ZIP 下載成功。NC4 模擬五板電漿 20 檔寫入讀回，拒絕舊時基及竄改包。未發佈 Pages，外部倉庫無修改。仍須補 221 個選色器鍵與其他變體、全通道及完整演出。

<a id="7-934"></a>

### 7.934 2026-12-26（VU 強度輸入與重播）

- `env=macOS idf=v6.1.1 dev_idf=- board=- cid=- fw=- app=- img=unknown git=c3885f40`。沿用 §7.933 韌體，沒有連接 SuperMini，未量度真機音訊、RS485、50 fps 或端到端延遲。
- vu_effects.nce 支援 20 種 VU，接受指定強度或三角波。獨立 64 燈，主機測試每種 500 幀，合共 10,000 幀，再重播一次核對摘要。未驗證與原版逐幀相同。六個模組重建與範例一致。
- 全套 host 及 schema 通過，lab gate 通過。WebMaster 426 通過，pycparser 限制跳過 1 項。六個試播包在本機下載並通過 ZIP 檢查。
- [清單](../nightingale-effects.csv) 內 237 個選色器鍵有 36 個部分支援，餘下 201 個待移植。15 個跨板鍵仍只支援部分參數。31 份演出保留來源，未能整套部署。

<a id="7-935"></a>

### 7.935 2026-12-26（全部選色器 ID 的試播及 S1 三段演出）

- `env=macOS idf=v6.1.1 dev_idf=- board=- cid=- fw=- app=- img=unknown git=88682a21`。沒有換韌體，未上板。237 個 ID 各自匯出獨立 64 燈模式，用 C loader、layout 核對排列。210 個進 catalog_effects，7 個點陣及 20 個音量沿用原模組。原生 12-bit 呼吸路徑仍在。
- 模組用 Emscripten 5.0.7 的 clang、wasm-ld、Binaryen，128 KiB 線性記憶體。使用 Nightingale 分派表、效果原始碼及其模擬器 RGB 算術，沒有連結 FastLED。Rain 共用 Fireworks 畫面，修正二次借用。舊 Turbine 原本只寫黑，改用來源的 applyTurbinePattern 旋轉。Random Light Up 以固定種子選點，SpecificColor 以輪流配置示範，Fade Out 由指定色開始，三個額外色盤用四個控制點。上述取捨及預設參數不等同原版所有變體。
- 初版 Node 通過，WAMR 無法載入。重編 libc 的非 MVP 指令，重寫 constructor export 避免 WAMR 自動執行兩次，取消使 8 KiB 堆疊溢位的跨函式最佳化。用 firmware/managed_components 的 WAMR（Darwin arm64 fast interpreter、8 KiB stack、app heap 0）載入正式包，逐一按原 ID、64 粒、speed 128、brightness 60、intensity 160、色 ff8000、矩陣 8×8、每款 400 幀輸出。210 款共 16,128,000 bytes，與 Node 逐 byte 一致，SHA256 `d0ae9c9715acf7598bbc7884573ad601f4bd70ca2b29a3a1a03f26ae88c2c88e`。兩個執行器用同一份 WASM，未對照原機。不能推論 S3 記憶體或延遲合格。
- master/led/standalone_demo 依 S1 接線取 RGB1 的三個 10 秒時窗，略過無接線的 optional RGB2。1,500 幀對比獨立選擇三個效果的結果一致，採用演出時鐘、每段重設狀態。Host 全套及 schema、lab gate 通過。WebMaster 427 通過，1 項 pycparser 限制跳過。未推送外部服務。

<a id="7-936"></a>

### 7.936 2026-12-26（逐板時間表及六板 develop RGB）

- `env=macOS idf=v6.1.1 dev_idf=- board=- cid=- fw=- app=- img=unknown git=e921d9cd`。離線驗證，無連板。31 份演出轉為 381 份逐板時間表，4,366 軌、6,783 片段。247 份未綁接線。另有四份超界，保留數值，詳見匯出索引。時間表不直接上板。
- `tools/story_roles.py` 按實際接線編譯 develop 的 RGB，起播延遲依次 0、1000、500、1000、2500、1000 ms。原模式 0 對應本地 1。六板各 1,600 幀連重播及抖動驗證。未含非 RGB、馬達及整體結束淡出。WebMaster 兩個下載端點 ZIP 完整。Host 全套通過，WebMaster 428 通過、1 項 pycparser 限制跳過。

<a id="7-937"></a>

### 7.937 2026-12-26（專用參數及離線壓力測試）

- `env=macOS idf=v6.1.1 dev_idf=- board=- cid=- fw=- app=- img=unknown git=f31c0a48`。按要求離線，無連板。主機全套及 lab gate 通過。WebMaster 428 通過，1 項 pycparser 跳過。
- `tools/story_nce.py fx_2 ... --specific example/nightingale/chase.json`。新增固定資料區及讀取檢查，分拆 switch 解決 WAMR 8 KiB operand stack overflow。439,396 B，線性記憶體 128 KiB。逐項檢查 1,826 個欄位在首幀進入分派器。未確認全部視覺變化。ID 2 自訂三色 400 幀 WAMR 與 Node 一致，SHA256 `2bf62ae720cae747df296d519cece3faf73ecfe19d0527ad04092225b32811e5`，與預設不同。ID 1 同時傳入色盤會覆蓋指定色，重力及阻尼亦受來源初始化影響。
- 沿用 §7.935 條件，按原 ID 逐一以 64 燈、每幀 20 ms 虛擬時間連跑 1,500 幀，無 sleep。每輪 315,000 幀，共兩輪 WAMR 加一輪 Node，RGB 全同，SHA256 `a20c7fe0419dcfac9635f689aa0dff0d70be43863e450a08abe9cf2fafb76578`。只計主機 nc_tick 呼叫，未含通訊、配對、編碼及送燈。
- CLOCK_MONOTONIC_RAW 的最短／中位／P99／最長（ms）第一輪 0.005625／0.016708／0.333458／85.900708，5 幀超時。第二輪 0.005333／0.015458／0.280667／41.564917，4 幀超時。第二輪同時量 CLOCK_THREAD_CPUTIME_ID，0.005458／0.015500／0.263334／1.568958。四幀 CPU 均低於 0.47 ms，主要延遲在執行緒未佔用 CPU 時。保留超時，未達嚴格時間門檻，不能據此判定 S3 效能。

<a id="7-938"></a>

### 7.938 2026-12-26（節奏積分加速與 20 ms 離線驗收）

- `env=macOS idf=v6.1.1 dev_idf=- board=- cid=- fw=- app=- img=unknown git=671a483f`。沒有連板或改韌體。新版 catalog_effects.nce 439,372 B，SHA256 `743210624ac15e830da23c3c271245a389326523287b2a8c872682d8a60ebefd`。
- ID 197–226 的 Legacy 曲線在同一個 NCE 實例內共用一張 256 項 uint16 速度累加表。速度上下限改變時才重建，總和上限 65,025。保留原本 64 位乘除、分數相位與取整，不依賴上一幀位置。30 款共 45,000 幀加入舊版摘要回歸測試。
- 與 §7.937 相同 WAMR 2.4.0、8 KiB、64 燈、50 fps 演出時鐘。三輪均固定 macOS USER_INTERACTIVE QoS，按 ID 連跑 210 × 1,500 幀，以 CLOCK_MONOTONIC_RAW 計 nc_tick 實際經過時間。對照舊版亦用相同 QoS。全部 RGB 與 §7.937 Node 基準逐 byte 相同，每輪 60,480,000 B。限時嚴格小於 20 ms。每輪先載入一次模組，包含切換 ID 首幀。以下為毫秒。

| 程式 | 最短 | 中位 | P95 | P99 | 最長 | 超時幀 | 30 款節奏 CPU 中位 |
|---|---:|---:|---:|---:|---:|---:|---:|
| 舊版 | 0.005375 | 0.016000 | 0.227000 | 0.282792 | 37.081583 | 3 | 0.199583 |
| 新版第一輪 | 0.005333 | 0.015541 | 0.067625 | 0.116792 | 19.515083 | 0 | 0.038458 |
| 新版第二輪 | 0.005292 | 0.015250 | 0.067709 | 0.117709 | 16.174916 | 0 | 0.038541 |

- 另按 mach_absolute_time 每 20 ms 一格，210 款各取開首 15 幀，連續 63 秒。由預定時間量至 nc_tick 完成，包含喚醒遲到。絕對時刻不順延。短片段允許來源開場全黑，逐 byte 對照舊版首 15 幀。首次試跑錯用全長亮燈條件，在 ID 8 提早停止，未納入數據。完整首輪直接 mach_wait_until，最短／中位／P95／P99／最長為 0.037041／3.346041／4.757333／6.246500／28.468916 ms，4 幀超時。
- 分段喚醒版先預留 5 ms，再按餘下時間分半睡眠，最後 100 µs 內輪詢。最短／中位／P95／P99／最長 0.016291／0.050791／1.977916／2.802750／29.688458 ms，3 幀超時，故不採用輪詢。
- 最後採用 macOS 測試執行緒 THREAD_TIME_CONSTRAINT_POLICY，period 20 ms、computation 1 ms、constraint 4 ms、preemptible，mach_wait_until 等候原定時間。3,150 幀最短／中位／P95／P99／最長為 0.021750／0.075833／1.614666／2.583458／3.302541 ms，零超時，RGB 逐位元組一致。排程政策只在該輪主機測試有效。全部測量止於 NCE 輸出，未驗證 ESP32-S3、USB、RS485、抖動、配對、編碼、送燈或光學延遲。主機全套及 lab gate 通過，WebMaster 428 通過、1 項 pycparser 跳過。

---

[← 上一頁](page-09.md) · [索引](../status.md) · 最後一頁 →
