# status · 第 06 頁 / 共 10 頁（§7.501–§7.600）

> **分頁**：[← 上一頁](page-05.md) · [索引](../status.md) · [下一頁 →](page-07.md)
> **日期**：2026-11-30 – 2026-12-06　｜　**節數**：100　｜　每頁 100 個 §；原封由 `status.md` 切出。

---
<a id="7-501"></a>

### 7.501 2026-11-30（按用家限制：最多兩塊板插 USB → 暫時用 ESP-NOW；三塊板全部同映像；**三機燈效同步達成**，板間相位差 2–6 ms）

**拓撲（用家最多插兩塊 USB）**：
- Master `0x0001`（COM15，USB）
- Slave B `0x0012`（COM17，USB）——已用 USB 直接 OTA 上新映像
- Slave A `0x0011`（第三塊板，**無 USB**，只靠 ESP-NOW；有獨立供電）
三塊都係 **fw `61132ba4-dirty`／app `eebe0233`**。

**真機結果**：

1. **`scan` 3/3**：master 本地、A（ESP-NOW）、B（ESP-NOW）全部回覆。
2. **三機燈效同步（廣播 MODE_SET）**：經 master USB 送 **broadcast MODE_SET（addr 0xFFFF，
   mode=2 rainbow，delay=1500 ms）** → master 本地執行＋轉寄比所有 peer；三塊都切同一 mode：
   - 第一拍 `MODE_GET`：master el=522 ms、A el=527 ms、B el=528 ms
     → **相位差 A +5 ms、B +6 ms**；之後兩拍穩定 +2/+3 ms。
   - 即係「一個 master 控制兩個 slave ＋ 三塊燈效同步」喺 ESP-NOW 上**已達成**（<10 ms）。
3. **50 fps 穩定**（10 s，各自 USB）：master `n=501 avg=19999 sd=186 overrun=1 bad=0`；
   slave B `n=500 avg=19999 sd=197 overrun=1 bad=0`。
4. 限制：經橋**唔可以**讀 A 的 `0xF081`（回覆 >250 B ESP-NOW 上限）；同步驗收用 `MODE_GET`
   （細回覆）就無問題。

**單線（IO1）**：仍未通（已量：master 送 4 幀，slave B `uart0 copied +0`；master 側
self-echo PASS）——用家最多兩塊 USB，暫時按指示用 ESP-NOW，單線遲啲再查（要三塊板
同時上線＋接線）。

**下一步**：
1. 橋上 FILE／OTA 可靠性（ACK 間歇遺失）→ 轉寄 ARQ 重送 ×3＋接收端 src+crc 去重。
2. 修好後經橋更新 A（而家已經同映像，主要用嚟做 3 機同步長跑）＋量 OTA KB/s。
3. 長跑同步（0xF081/MODE_GET）＋記錄漂移。

---

<a id="7-502"></a>

### 7.502 2026-11-30（**單線 IO1/IO2 經 AO3400 真機成功**！根因：第三塊板 gate floating 夾低 bus）

**用家接法（三塊一樣）**：`TX=IO1`（AO3400 Gate）、`RX=IO2`（Drain=bus）、Source=GND、
bus 1k 上拉 3V3。firmware = `hardware-uart-i80-48-mosfet-19200.json`（TX=1、RX=2、
`invert_tx=1`、`invert_rx=0`、19200）。

**之前一直量到 bus 永遠 0 嘅根因**：第三塊板（Slave A）當時跑 ESPNOW 配置、UART 停用
→ **IO1（Gate）floating** → AO3400 導通 → 把整條 bus 夾到 GND（其他板點 drive 都冇用）。
用 wiremap 亦掃唔到，因為 gate floating 一樣會夾低 bus → 假陰性。

**真機驗證（Master UART-only ＋ Slave B mosfet）**：
1. 先用 ESP-NOW 叫 A 把 `IO1(Gate)` 設為 output low（FET off）→ bus 即刻 idle high
   （master pin2 讀 `1`）。
2. `owlab echo`：master self-echo **PASS**（`RX +36 B、max_ok +5、echo_drop +2`）。
3. master 切 **UART-only 配置（冇 ESPNOW）** → `owlab scan`：
   **0x0012 經單線回覆**（master uart0 bus `frames=9、copied=311、max_ok=189`），
   0x0011 冇回覆（A 未上單線 config，正常）。
   → **Master ↔ Slave B 嘅 IO1/IO2 AO3400 單線通訊真機成功**。

**待做**：幫 Slave A 上 `hardware-uart-i80-48-mosfet-19200.json` ＋ `slave-a.json`
（A 冇 USB，要換 USB 或經橋推 config），令 A 嘅 gate idle low，三塊都上 bus →
單線 `scan 3/3` → 單線廣播 MODE_SET 三機同步 → 單線轉寄 OTA。

---

<a id="7-503"></a>

### 7.503 2026-11-30（**單線三機全部打通**：單線 scan 3/3、單線廣播 MODE_SET 三機同步 0–4 ms；經 ESP-NOW 橋推 config 俾 Slave A）

**做法**：
1. 用 `bridge_push.py`（新工具：chunk 級重傳＋err_offset_mismatch 用 `written` 欄位
   判斷「其實已寫入」＋err_busy 自動 reboot 清 session）經 **ESP-NOW 橋**推
   `hardware-uart-i80-48-mosfet-19200.json` 同 `slave-a.json` 俾 Slave A（無 USB）。
   - 實測：1,882 B／1,401 B 都成功（重傳到 attempt 4，証明 ARQ 方案可行）。
2. 經橋 reboot A → A 以 mosfet 配置開機（Gate idle low，唔再夾 bus）。
3. Master 切 UART-only（`master.json`）。

**真機結果（純單線，冇 ESP-NOW 參與）**：

| 項目 | 結果 |
|---|---|
| master self-echo | PASS（RX +36 B、max_ok 5、echo_drop 2） |
| **單線 `scan`** | **3/3**：0x0001 ✓、0x0011（Slave A）✓、0x0012（Slave B）✓ |
| 單線廣播 `MODE_SET`（mode=2、delay=1500） | 三塊同時切 id2 |
| **三機相位差** | 第一拍：A **+1 ms**、B **+4 ms**；第二拍 +0／+2 ms |
| 對比 ESP-NOW 同步 | A +5 ms、B +6 ms（單線仲準少少） |

**新工具**：`modules/lab/onewire_ota_lab/bridge_push.py`（可靠橋上傳檔：
chunk 重傳、offset mismatch 智能判斷、busy 自動 reboot、END SHA 驗證）。

**限制／下一步**：
- 單線現時 19200（1k 上拉＋AO3400 開漏）；經橋 OTA 要更高 baud 先實用 →
  下一步試 115200／460800（AO3400 + 1k 上拉應該頂得住），再跑單線經橋 OTA。
- Slave A／B 而家都係單線配置；實驗室映像仍然有 ESP-NOW link，隨時可以切返。

---

<a id="7-504"></a>

### 7.504 2026-11-30（修正 B2 修法：UART TX 改「環滿即丟」、零時間常數；B3/B4/B6 詳細澄清）

**用家質疑**：19200 轉寄 4 KB 觸發 task WDT，點解？佢設計上 UART 唔應該阻塞、
緩衝區放得落 4 K；並且唔喜歡「最多等 200 ms」呢種寫法。

**檢討結論（用家判斷正確）**：
- `uart_write_bytes()` 在 TX 環夠位時係即時 copy（µs）——即係佢記憶中嘅行為；
  但**環唔夠位時佢會等**到整幀入環。當時單線未接通 → 主機收唔到回覆 → 重試／
  繼續灌大幀 → 16 KB 環（4 幀）塞滿 → 19200 每幀 ~2 s → decode block > 5 s →
  task WDT。根因係「**無回覆重試 × transport 滿時等待行為**」的組合，唔係 UART 慢。
- **新修法（已 build，待上機）**：`nc_uart_drv_write()` 先查
  `uart_get_tx_buffer_free_size()`；夠位 → copy 入 ring 即返；**唔夠位 → 立即 -1**，
  由 `nc4_link` 計 drops。**零時間常數、零 `vTaskDelay`**。
  已同步更新 `docs/03_notes/tx-path-design.md §9.2`（UART 轉寄滿 = 立即丟＋計數）。

**B3（log／NC4 污染）澄清**：log 路徑 = vprintf hook → 每核 ring → `nc_log` task
（prio 2）→ 直接寫 USJ／CDC；**唔經 parser、唔經 router、唔經 decode**。
parser 只食 link RX bytes。風暴計數器 `s_now_reply_calls` 只在 `now_send_reply()`
++，log 唔會 call 佢；修前 inject 1→2003、修後 1→1 即證。共用點只有 USJ TX FIFO
（主機側 log 文字同 NC4 幀交錯，靠 SOF 重新同步）。待板上機後再做 log FULL／QUIET
對照 inject 測試。

**B4（幽靈 UART bus）澄清**：`kind` 決定「main 定模組擁有 transport」；`espnow`
係模組自己 register（lab boot 做 WiFi/ESP-NOW init ＋ `nc4_link_register`），
main 見到 `espnow` **唔建 bus／唔註冊出口**。舊 config 用 `kind:"uart"` 佔位
→ main 誤建一條名 "ESPNOW" 的 UART bus（tests fallback TX7/RX8）→ decode0
`bus_has_ready()` 空轉 → WDT。已加真 enum `NC_LINK_ESPNOW`＋schema 重生成；
唔用 kind=uart enable=0（仍會污染 s_uart_name）、唔用名字特判、唔用 net/tcp。

**B6（兩個 ESP-NOW task 的核心／CPU）**：`espnow_rx`（core0、prio5）由 queue
拿 frame → parse；`espnow_tx`（core0、prio5）單一出口 `esp_now_send`、1 ms pacing、
每 1.5 s hello。兩者大部分時間阻塞喺 queue，idle CPU 遠低於 1%，代價 2×4 KB
stack；handlers 留 core0（FAT／USB／decoder lock），pixel 一直 core1。實測 pixel
`0xF081 avg=19,999 µs/sd≈190/overrun=1` 冇受影響。可選精簡（未做，等用家決定）：
合併 TX 入 RX task、或降 prio、或移 TX 去 core1。**風暴的真正修法是 esp_err_t
契約（B3），TX queue 只係「單一出口＋去重」整理，唔係必要條件。**

**狀態**：firmware 已 build（instant-drop 版，app 待上機 flash）；**硬件已全部拔走**，
上機驗證待接返（flood 19200 期望：冇 WDT、drops 有計、scan 3/3 正常）。

---

<a id="7-505"></a>

### 7.505 2026-11-30（轉寄測試結果＋兩個新發現：AO3400 單線其實一直跑 921600；decode0 的 `bus_has_ready` 分支會 tight loop 觸發 WDT）

#### 1) 更正：AO3400 單線實際 baud = 921600（唔係 19200）
- `hardware.json` 的 UART 只認 **`baudrate`** 欄位；之前我加嘅 `"baud": 19200` 被忽略。
  `hardware-uart-i80-48-mosfet.json` 的 `baudrate` 係 **921600** → 三機單線一直係
  921600 跑（所以 scan／同步咁順）。
- `hardware-uart-i80-48-mosfet-19200.json` 已修正成真 `baudrate: 19200`（做低速對照用）。

#### 2) 轉寄壓力測試（真機、更正後事實）
- **300 幀 × 4,109 B（payload 4,096）→ 0x0012**：10.42 s、link frames +226、
  bytes +920,452、**drops +76（環滿，明示丟）**、echo_drop +198；master **冇卡死／
  冇 reboot**（up 47→59 s）。→ 轉寄本體正常，drop 行為符合「唔阻塞 decode」。
- **真 19200 + 20 幀**：link frames +5、bytes +12,363、**drops +16**、**冇 WDT**
  （instant-drop 修法驗證通過）。

#### 3) 新 bug（真兇）：decode0 `bus_has_ready()` 分支冇 yield → bridge OTA 期間 task WDT
- 症狀：經單線橋 OTA 去 Slave B，master 約 2%（~35 KB）就 `rst=6`；
  WDT dump：`IDLE0 (CPU 0) not reset`、`CPU 0: decode0`，
  backtrace 用 addr2line 解到 `nc4_bus_task_entry`（`nc4_bus.c:658`，decode loop）。
- 根因：`else if (bus_has_ready(my_core)) { continue; }` —— 当 `occ>0` 但本輪冇讀到
  資料（預算用盡／kick 邊界）時會**無 delay 死循環**，IDLE0 永遠冇機會餵 WDT。
- 修法（`2c9b2df8` 之後）：呢個分支每 64 次 `vTaskDelay(1)`，其餘 `taskYIELD()`。
  正常路徑唔會入呢個分支，所以冇吞吐影響。
- 效果：同一條橋 OTA（chunk 4096）由 **2% → 56.6%（827 KB）** 先至因為
  「WRITE ACK 遺失」而停；**master 全程冇再 WDT**（up_s 正常增長）。

#### 4) 仍然未完成：橋上 OTA 中途失敗（ACK 遺失）
- chunk 4096：去到 827,392 B（56.6%）停；chunk 1024：去到 36,864 B 停。
- 兩者都係 `WRITE 冇 ACK → 重送 1/3 → 收到 ERROR`；工具冇 offset 容錯。
- 下一步：把 `bridge_push.py` 的 offset-mismatch 容錯搬去 OTA 工具（重送時收到
  `err_write_offset_mismatch` 且 written 已前進 → 當成功），同埋查 ACK 遺失源
  （master→usb0 轉寄 vs B 回覆單播／廣播）。

#### 5) PSRAM 決定
- **UART TX/RX ring、parser region 留 internal SRAM**：S3 UART 冇 DMA，ring 由
  CPU／ISR 搬；PSRAM 經 cache 有延遲同 jitter，放熱路徑只會更慢。16 KB TX ring
  已經 ≥ 3.7 幀 4 KB（921600 一幀 44 ms），足夠。
- **跨核轉寄 staging（`fwd.c0/c1`）本來就係 PSRAM**，只係 copy staging，唔影響
  熱路徑，維持現狀。
- 結論：**唔需要改 PSRAM 配置**；速度瓶頸唔喺 buffer 位置。

---

<a id="7-506"></a>

### 7.506 2026-11-30（**經單線橋 OTA 一次過推完**：Slave B 成功上新映像；OTA 工具加自動清 session／offset 容錯／重開；Slave A 因舊映像自己 WDT 卡住 → 改走 ESP-NOW 空中 OTA）

#### 1) `tools/ota.py` 強化（答「重試污染」問題）
- **自動清潔**：開始前查 STATE；有殘留 writing session → 自動 ABORT，ABORT 無效 → 自動送
  `0x100F REBOOT` 再等；唔再需要人手 `--abort`。失敗時亦會 ABORT，唔留污染。
- **offset 容錯**：WRITE 收到 `err_write_offset_mismatch` 時解析 error payload 的
  `written`（11 bools + failed u32 + written u32 + target）：
  - `written >= offset+chunk` → 之前其實已寫入（ACK 遺失）→ 直接前進；
  - `written == offset` → 重送同一 chunk（最多 `--ack-retries` 次）；
  - `written < offset` → 由 written 重推。
- **自動重開**：session 死（例如裝置 reboot）→ `--restarts` 次內清 session、重新 BEGIN 再推。
- 新參數：`--ack-retries`（預設 6）、`--restarts`（預設 2）。

#### 2) 真機結果：單線橋 OTA → Slave B **一次過成功**
```
WRITE ok（54.3s，26.3 KB/s）
END ok（驗證通過）
APPLY 已送出，板子重啟中…
總時間 126.7s（含 BEGIN 抹 1.4 MB 約 6s）
```
- `scan` 之後 Slave B 已變成新映像：`fw=2c9b2df8-dirty app=1b9dbbaf`（同 master）。
- Master 全程冇 WDT（up_s 1028 s、rst=3）。

#### 3) Slave A：舊映像自己 WDT → 卡住（唔係工具污染）
- 經單線橋推 A 去到 32% 就 `err_end_not_writing`；A 的 `up_s` 由 17→11 s
  （`rst=6`）→ **A 自己 reboot**，session 消失。
- 根因：A 仲係舊映像（`eebe0233`，未含 decode loop yield 修正）→ 收到連續 UART
  串流時觸發同一個 IDLE0 餓死 bug → 自己 reboot。工具重試只係「A 一 reboot 就冇
  session」，唔係重複請求污染資料。
- 解決：改走 **ESP-NOW 空中 OTA**（ESP-NOW 由 lab parser 直接 dispatch，唔經
  nc4_bus decode loop，避開舊 bug）：master 切 espnow-only 配置（關 UART），
  `scan` 確認 3/3（A／B 都經 air 回），再用容錯版工具 `--chunk 224` 推 A。

---

<a id="7-507"></a>

### 7.507 2026-11-30（用家指示：暫時跳過未完成項，只保留現在能用的；現況結論）

**現時台面設定**：master（COM15）＝ ESP-NOW 配置（UART 關）；Slave B＝新映像
（`fw=2c9b2df8-dirty app=1b9dbbaf`）；Slave A＝舊映像（`eebe0233`，曾多次 rst=6，
現在只答 status、pixel `MODE_GET` 唔答 → 已降級，暫時唔追）。

**現在確實可用（今日真機驗證）**：
1. **ESP-NOW**：`scan 3/3`（master／A／B）；master＋B 同映像（含 WDT yield 修）；
   廣播 `MODE_SET` 兩板同步第一拍差 **≈5 ms**；50 fps 穩定（`avg=19,999 µs、overrun=1`）。
2. **AO3400 單線（TX=IO1／RX=IO2，實際 921600）**：master＋B echo／scan 3/3；
   **經單線橋 OTA 一次過推完**：`WRITE ok 54.3 s（26.3 KB/s）`、`END 驗證通過`、
   B 成功上新映像（總 126.7 s 含 erase）。
3. **USB 直推 OTA**：51 KB/s 穩定。
4. 已修好並上機：decode loop `bus_has_ready` tight-loop WDT（yield）；
   UART TX 環滿即丟（零時間常數）；幽靈 UART bus（NC_LINK_ESPNOW）；
   回覆風暴（esp_err_t 契約）；boot guard 誤入安全模式；TX queue／unicast／hello／peer。
5. 工具：`ota.py` 容錯（自動清 session／offset 容錯／`--restarts`）、`bridge_push.py`（ARQ）、
   `owlab.py`／`flood.py`／`wiremap.py`。

**暫時放低（已記錄、唔阻現用）**：
- Slave A 更新到最新映像（需插 USB 或再試 ESP-NOW 空中 OTA；A 舊映像會自己 WDT）。
- `bus_espnow` 由 lab 搬入 `firmware/components/bus`（PUSH 資源、零 task、零 queue）——設計已定，未實作。
- 單線三機同步（全部新映像）重驗。

**現時可用流程**：
- ESP-NOW：`owlab scan --port COM15` → 3/3；`MODE_SET` 廣播控制。
- 單線：master 上 `hardware-uart-i80-48-mosfet.json`＋`master.json` 就回到單線模式
  （B 已是新映像，可直接再測／再推 OTA）。
- OTA：`tools/ota.py --port COM15 --addr 0x00XX [--chunk 224|4096] <image>`。

---

<a id="7-508"></a>

### 7.508 2026-11-30（收工交接文件：回家跟進用）

用家要求「寫進文件，回家跟進」。已新增
**[handover-2026-11-30.md](handover-2026-11-30.md)**，內容：
1. 五分鐘上手＋現時台面（角色／cID／MAC／USB／映像／config）；
2. 模式切換（ESP-NOW ↔ 單線）可直接 copy-paste 嘅指令；
3. 常用操作（scan／echo／flood／wiremap／USB OTA／單線橋 OTA／bridge_push）；
4. 今日修好嘅 8 個 bug 摘要＋驗證數字；
5. 已知坑（A 舊映像 WDT、AO3400 gate floating、config 只認 baudrate、
   ESP-NOW 幀 250 B、FILE session err_busy、0xF081 經橋限制）；
6. 回家跟進清單 P0–P3（先插 USB 更新 Slave A → 單線三機驗收 → bus_espnow 重構
   → host run_all／release rebuild；**push 前問用家**）；
7. 今日 commit 清單（全部未 push）＋關鍵檔案索引＋量測基準數字。

之後接手：照 `handover-2026-11-30.md` §7 做即可。

---

<a id="7-509"></a>

### 7.509 2026-11-30（單線三機：A 更新到 85c8457、echo 抑制、MODE_SET 同步 5 ms、橋 OTA 去 A 32.0 KB/s）

**背景**：接手 handover-2026-11-30 的 P0／P1；A 舊映像（61132ba4）之前 USB OTA 一直 WRITE 冇 ACK。
查出 A 的 otadata 選 **ota_1（0x1a0000）**，之前寫 ota_0（0x20000）所以「燒咗唔生效」；改為
download mode 寫 ota_1 後 A boot 新映像。

**A 更新**

- 直接燒 ota_1：1,324,032 B、Hash 驗證通過 → boot `fw 85c8457 / app 3f1802fe`、cid 0x0011。
- USB OTA 測試（新 app）：`BEGIN 5.3 s`、**`WRITE ok 25.8 s／50.1 KB/s`**、`END` 驗證、`APPLY`。

**單線三機（master 用 `hardware-uart-i80-48-mosfet.json`＋`master.json`；uart0 echo=1）**

| 項 | 結果 |
|---|---|
| scan | **3/3**（0x0001／0x0011／0x0012；A `85c8457`、B `2c9b2df8`） |
| echo（3 個死位址幀） | `echo_drop +4`、`uart0 bus max_ok 5`、`copied +73`、link `drops 0` → 回音抑制在真機有效 |
| MODE_SET 廣播（mode=2、delay=1500） | elapsed：0x0001 **710 ms**、0x0011 **713 ms**、0x0012 **715 ms** → **板間差 5 ms** |
| 橋 OTA 去 A（chunk 4096） | `BEGIN 5.4 s`、**`WRITE ok 40.4 s／32.0 KB/s`**、`END` 驗證、`APPLY`；A 重啟 `rst=3`、cid 0x0011 |

**操作注意（重要）**：Master 這顆映像 **每次開 USB port 都會 reset**（`up_s=0、rst=11`）。
所以用 `owlab.py scan` 這類「每個 addr 重新開 port」的工具會在中途斷（`Device not configured`）；
多查詢測試要**同一個連線**做完（本次三機 scan／echo／MODE_GET 都係單連線）。

**未做**：長時間（30–60 min）三機同步漂移／丟步統計。

---

<a id="7-510"></a>

### 7.510 2026-11-30（UART 設定提醒：未寫 baudrate／invert／open_drain 出黃色警告；boot log 印 effective 值；host test＋文件）

**背景**：用家以前唔寫 `invert_tx`／`invert_rx`／`open_drain`，靠預設 0；但單線半雙工
同 MOSFET 反相係「寫錯就完全唔通」。要求加提醒＋可設定。

**改動**

- `nc_cfg_load.c` `apply_uart`：
  - 冇寫 `baudrate` → `ESP_LOGW`「用預設 115200；單線半雙工通常 921600（只認 baudrate）」；
  - 冇寫 `invert_tx`／`invert_rx` → 警告「預設 0；硬體有 MOSFET 反相要 invert_tx=1」；
  - `tx==rx` 但 `open_drain=0` → 警告「idle 要靠外部 pull-up（量 idle 應 3.3V）」。
- `nc_uart_drv.c` boot log 加 `invert=%d/%d open_drain=%d`。
- `cfgstruct_test`：新增 invert_tx/invert_rx/open_drain/loopback 解析＋預設 0 斷言。
- `docs/02_guides/configuration.md` §3.5：欄位、預設、TTL vs AO3400 配對表、idle 量法、
  範例 JSON、三個警告的意思。
- Lab config（`hardware-uart*.json`）加 `_comment` 講明 invert 配對。

**真機驗證**

- 新映像（`2651b17`）boot log：`UART 已啟動：port=0 TX=1 RX=2 baud=921600
  invert=1/0 open_drain=0（ring 16384/16384）`。
- 用「只有 enable＋GPIO」的 minimal hardware.json：boot log 顯示
  `baud=115200 invert=0/0 open_drain=0`；三個警告字串已編入映像（binary 檢查）。
  （警告在 USB 列舉完成前印出，冇預先開住 monitor 會睇唔到；effective 值見上面行。）
- Master 已 OTA 到 `2651b17`（app `99d06eab`），mosfet config 還原
  （921600、invert_tx=1、invert_rx=0、open_drain=0、uart0 echo=1）。

---

<a id="7-511"></a>

### 7.511 2026-11-30（第二輪身體檢查：今日 70 個 commit 對「緩衝／核心分離／數據流」；2 高 5 中 4 低，未改 code）

**觸發**：用家要求覆核今日更新有冇違反系統設計（緩衝區／核心分離／數據流策略）。

**範圍／方法**：`46349b7` → `697e5fe`（**70 commits**；firmware 28 檔 `+837/−118`）。
逐檔 diff 對判準（core-isolation I1–I3、buffers C1–C11、commands.md 四條規則、
tx-path-design §9.2）；`sizeof`＋ELF 反匯編做實證；host 測試、`gen_state_keys --check`、
兩個 content-on build。**未上板**（`/dev/cu.usbmodem1401` 打唔開：Operation not permitted）。
完整表：`docs/03_notes/architecture-audit-2026-11-29.md` §9。

**結果（2 高／5 中／4 低）**

| 級 | 項目 | 一句話 |
|---|---|---|
| ★高 | D1 stack | `nc_ncm_boot.c` 今日新增 `nc_mod_scan_t sc`：`sizeof=11,664`、ELF frame **11,712 B**，但 `ncm.boot` stack **8 KB**、`pixel_effect_task` **4 KB** → 只要 FAT 有任何 `.nct`／`.nce` 就必然 overflow |
| ★高 | D2 stack | WAMR tick（＋instantiate）搬入 effect task 4 KB；舊 ncm loop 8 KB 且註明「4 KB 對 task_tick＋native 太貼」 |
| 中 | D3 | `0x31xx MODE_*` 產品域 handler 住 tenant task；decode（core0）直接讀寫 paint（core1）私有狀態；mode table reload 會 `free()`；`static p[502]` 兩個 decoder 共用 |
| 中 | D4 | `hw_gpio`（SYSTEM）改 `CORE_ANY`＝**unpinned**，唔係「可配置」；真機 `status rt` 已見 `core=-1`（§7.470 判斷為「修好」，本次判斷係修錯方向） |
| 中 | D5 | pixel 四 loop `CORE_ANY` 對 NORMAL 任務**行為零改變**（核一向由 tasks.json 決定），但 AGENTS §10.1 仍寫死 core；manifest core 檢查降為「提示」 |
| 中 | D6 | link 回音表 `echo_q/echo_n` 跨核共享無鎖；只覆蓋轉寄幀，本機回覆的回音未處理；record 在 send 之後有細窗 |
| 中 | D7 | UART TX「零時間常數」係 check-then-write；查詢失敗時靜默落回阻塞 `uart_write_bytes()` |
| 低 | D8–D11 | MODE_STOP 借用 error fallback；`0x3101–0x3106` 未入 commands.md；5 個新 config key 未入 schema；stale 註解／schema 7 KB 重排／boot guard 20 s 語義 |

**已核實符合設計**：echo 檢查在轉寄／ADDR 過濾之前、fingerprint 只讀尾 CRC、
counters atomic；UART 環滿明示 −1＋link drops；`status nce` 唔 copy payload；
PULL poll（`last_data_us` 移出 loop）＋每 256／64 輪讓 tick；未型別 hardware 段大聲 W；
`NC_LINK_ESPNOW` 唔建 ghost transport；state cache 自建父目錄；移除死 Kconfig。

**驗證（靜態／build，非 runtime）**

- `bash tools/hosttest/run_all.sh`：**30/30**。
- `python3 tools/gen_state_keys.py --check`：OK（v2、286 key、16 unit、crc `0x09970283`）。
- `make.py build ESP32-S3-SuperMini --project ESP32-S3-SuperMini-16lane`：rc=0、
  **0 warnings**、789.9 KB。
- 同上 `--project ...-16lane-espnow --tests`：rc=0、**0 warnings**、1.4 MB；
  反匯編確認（**修復前**）`ncm_load_tasks`／`ncm_effect_load` 都係 `entry a1, 0x2dc0`。
- **未上板／未 push**：P0 修法（掃描 buffer 移出 stack＋effect stack ≥8 KB）
  之後按用家定案落地，見 §7.512。

**建議次序**：P0 D1＋D2 → P1 D3（MODE 狀態）→ P2 D6／D7（鎖／同核 assert）→
P3 D4／D5／D9／D10（pin、文件、schema）。

---

<a id="7-512"></a>

### 7.512 2026-11-30（D1／D2 修復：ncm 掃描表改 PSRAM 動態配置；effect stack 8 KB）

**背景**：§7.511 身體檢查 D1（`nc_mod_scan_t` 11,664 B 放上 stack；`ncm.boot` 8 KB／
effect task 4 KB）＋ D2（WAMR tick 喺 4 KB）。用家定案：**核心功能照跑，動態掃描
緩衝向 PSRAM 申請**（同 FILE_SCAN 的 `s_scan` 同一個 pattern）。

**改動**

- `modules/lab/components/test_ncm_action/nc_ncm_boot.c`
  - `s_scan`：`static nc_mod_scan_t`（11,664 B .bss）→ `static nc_mod_scan_t *`；
  - 新增 `scan_alloc()`：`heap_caps_calloc(MALLOC_CAP_SPIRAM)` → 失敗退 internal（`W`）
    → 再失敗 `E` 並跳過（唔靜默）；B06 掃描表長住，兩個 loader（`.nct`／`.nce`）
    各自配置、用完 `heap_caps_free()`；
  - `ncm_declare`／`ncm_boot`／`ncm_log_summary` 改指標＋NULL 防禦；
    保留「`count==0` 再掃一次」的防禦語義。
- `firmware/components/tasks/pixel_effect_task/nc_px_effect_task.c`
  - effect loop `.stack` 曾 **4,096 → 8,192** 做 A/B；量到 peak 2,792 B 後
    **最終回 4,096**（見下面「更正」；8 KB 唔係長期配置）。

**驗證（靜態／build）**

- tests ELF 反匯編：`ncm_effect_load` **48 B**、`ncm_boot`（`ncm_load_tasks` 已 inline）
  **64 B**、`effect_loop` **112 B**、`ncm_effect_tick` **64 B**（原本 11,712 B frame 已消失）。
- `s_scan` 符號由 11,664 B（host；target 11,660 B）變 **4 B**（`.bss` 不再長佔 11.6 KB）。
- content-on release 789.9 KB／tests **1,452,416 B（sha256 78be208b…）**，**0 warnings**；
  host **30/30**。

**真機驗證（2026-11-30 21:57–22:00，SuperMini `/dev/cu.usbmodem1401`，idf=v6.1.1）**

- OTA 同一個 content-on tests 映像：`BEGIN 5.6 s`、**`WRITE 42.9 s／33.1 KB/s`**、
  `END` 驗證、`APPLY`；`status sys` → `fw=697e5fe-dirty`、`app=d53a6920`。
- FAT：`/pixel/effects/plugin_v2_lab.nce`（292 B、`kind=effect`、v2、payload 212 B）。
- Boot log（真機）：`ncm: ncm_effect_load：掃描表 11660 B @0x3c167868（PSRAM）`
  → 掃描表確實落在 PSRAM（0x3C… 區），**冇**「PSRAM 配唔到 → 退 internal」W。
- `status ncm`：`arena=32768`、`used=212`、`live=plugin_v2_lab`、`backend=wamr`、
  `modules[0].ok=1/ver=2/kind=effect`；同一個 boot 2 s 內 **`frames 51 → 152`**
  （effect tick ~50/s）。
- `status rt`（8 KB A/B）：`effect hwm=5400`——**hwm 係剩餘 free**，所以
  peak = 8192−5400 = **2,792 B**（唔係用咗 5,400 B）；冇 `.nce` 時 hwm=7112 → peak 1,080 B。
  最終 4 KB：`effect hwm=1304`（free）→ peak 2,792、plugin live、冇 overflow。
- `status mem`：`plan ncm.arena 32768 psram ok`、`static.bss 136,992`；
  `status sys h_ps`：OTA 前 2,045,452 → boot 後 1,932,600（Δ112,852 B ≈
  arena 32,768＋scan 11,660＋WAMR 65,536）。
- 多次 reset／reboot（每次開 port 都 `rst=11`）全部正常起返，**冇 stack overflow／panic**。
- **未 push**。

**性能影響（同一塊板、同 config、`0xF081 --reset` 20 s 窗；唔係估算）**

| 情況 | avg | sd | bad | overrun | verdict |
|---|---:|---:|---:|---:|---|
| 冇 `.nce`（ncm tick 停） | 20,000 µs（50.00 fps） | **28 µs（0.14%）** | 0 | 2 | STABLE |
| `.nce` live（WAMR tick 喺 effect task） | 19,999 µs（50.00 fps） | **197 µs（0.98%）** | 0 | 2 | STABLE |

- tick 搬入 effect task 的代價：sd +≈170 µs（仍 <1% target）、**冇掉幀、avg 不變**；
  slack 50,000 µs 全滿、`late 0`。
- RAM：`static.bss 136,992`（`s_scan` 由 11,660 → 4 B，**−11,656 B**）；
  effect stack 最終 **4,096**（冇加）；internal 淨 **−11,656 B**；
  PSRAM：scan **+11,660 B**、`ncm.arena 32,768 B`（同之前一樣）。
  boot 後 `h_int=47,935`（8 KB A/B 時 43,839，差 4,096）、`h_ps=1,932,600`。
- 掃描係一次性（B06 declare＋兩個 loader），唔在 50 fps 熱路徑；11.6 KB PSRAM 對
  boot 冇可觀測影響（模組 instantiate 喺 boot ~836 ms 完成）。
- **限制**：現時板上 config 係 light（`i80.prd` 3 格 ×128 B）；16×600 heavy config
  未量，唔可以外推。

**更正（23:05）**：之前把 `hwm` 當成「已用 bytes」→ 先升 effect stack 8 KB；實際
`hwm` 係**剩餘 free**（見 core-isolation §11、status §7.463），8 KB 時 peak 只有
2,792 B，4 KB 足夠（剩 1,304 B）。已回 4,096 並真機重驗（`app=6fa1a8fb`、
`effect hwm=1304`、plugin live、frames 51→72）。**+4 KB 並非必需**。

**板子現時狀態**：`16lane-espnow` tests 映像（`app=6fa1a8fb`）＋
`/pixel/effects/plugin_v2_lab.nce`；要還原 release 可 OTA
`artifacts/ESP32-S3-SuperMini__ESP32-S3-SuperMini-16lane.bin` 並刪走該 `.nce`。

**未做**：D3–D11（`docs/03_notes/architecture-audit-2026-11-29.md` §9）。

---

<a id="7-513"></a>

### 7.513 2026-11-30（mp_Net-Core 權威對照：0x31xx 冇新指令；D4／D5 修正為 tasks.json）

**用家指示**：mp_Net-Core 係權威；D3／D8–D11 去 mp 找答案；D4／D5 核心由
`tasks.json` 決定（AGENTS §10.1 寫死 core0／core1 係測試階段殘留）。

**0x31xx 對照（mp `slave/schema/pixel.json` 8 條）**

- 我們做 `0x3101–0x3106`；`0x3107/0x3108` 未做；**冇新指令**超出 mp。
- 唯一「超出 mp 參考實現」：`0x3103/0x3104`（schema 有、`pixel_actions.py` 冇
  `on_mode_get`；mp `02_command_index.md` 話「2026-10 已補」、`04_pixel_protocol.md`
  §0 話「尚未實作」——mp 文件自身矛盾）→ 我們按 schema 補做。
- 未達 mp 語義：`MODE_SET.brightness`（0–254／255=不改，我們忽略）；
  `MODE_STOP.action`（0=暫停、1=全關閉）＋單播 ACK（我們忽略＋冇）；
  `MODE_LIST.count` 255（我們 250）；`MODE_SET` type=0 應拒絕（我們接受）；
  DEV 模式（10 s 無通訊 → type0/id1）未做。
- mp handler 住 action 層（`pixel_actions.py`）＋`gmode`（mode_id／mode_seq／
  mode_start_at）→ **D3** 正解；`stop_mode()`＝mode_id=0、seq++ → **D8** 正解。
- mp UART config 冇 `invert_tx/invert_rx/open_drain/loopback`、亦冇 NC4 link echo
  → **D10**：5 個 key 係本專案 extension，要入我們 schema，唔可以引用 mp。
- **D6／D7**：mp 冇對應（我們自己的 link／UART 層），維持原判定；
  詳細場景見 audit D6／D7。

**D4／D5 修正**

- **D5**：NORMAL 任務核心一向由 `tasks.json` 決定（未設定＝(0,0)＝唔跑）；
  C 的 `.core` 唔係權威。AGENTS §10.1 已改成「core 由 tasks.json」。
- **D4**：`hw_gpio` 係 SYSTEM → 唔讀 tasks.json；`CORE_ANY` 只令它 unpinned，
  既非 config 亦非 pin。正解係**把 hw_gpio 納入 tasks.json**（mp 對照：
  `TaskManager.register_task()` 每個 task 都有 default_affinity＋`0x1007 SYS_TASK_SET`）。

**已改文件**：`AGENTS.md` §10.1、`docs/01_protocol/commands.md` §1.1.3、
`docs/03_notes/architecture-audit-2026-11-29.md` §9.8＋D4／D5／D8–D10。

**未改 code／未 push**；板仍 `16lane-espnow` tests 映像（`app=6fa1a8fb`）＋
`/pixel/effects/plugin_v2_lab.nce`。

---

<a id="7-514"></a>

### 7.514 2026-11-30（線路擁有權定案：唔用時間常數；每線單一 owner＋有界 queue；echo 屬 transport）

**用家指正**：D6 的記錄唔係為並行污染，係半雙工物理回音；排隊卡只解決
concurrency，唔解決回音。D7 的 200 ms 係上層過度發送（TOO MANY SEND）的
band-aid，唔應該由 transport 補；希望讀寫邏輯乾淨、冇等待、冇定時回來看。

**定案（新 [link-ownership.md](../03_notes/link-ownership.md)）**

- **一條線一個 owner**（task／core）：TX／RX 都經 owner；其他 task 只可以
  enqueue，唔可以直接 call `nc_uart_drv_write()`／改 echo 表。
- **TX**：有界 queue；owner 單一 writer → `free-size check`＋write 安全；
  queue 滿回錯誤，由**上層**（router／forward）計 drop／backpressure；
  **唔准** `vTaskDelay`／timeout／poll 去等 ring 有位。
- **半雙工 echo**：全雙工／RS485 DE 唔需要；單線（TX=RX）由 link owner 喺 RX
  入口過濾（fingerprint 係 timing-free 認法），`parser_dispatch()` 唔再查。
  `links[].echo` 保持 opt-in。
- **200 ms**：`21d681f` 加、同日 `2c9b2df` 已移除；現時「環滿即丟」只係臨時，
  check-then-write race 仍在（兩個 writer 可同時過檢查）。

**文件**：新增 `docs/03_notes/link-ownership.md`；`tx-path-design.md` §9.2／§11；
`architecture-audit-2026-11-29.md` D6／D7；本節。

**未改 code／未 push**；板仍 tests 映像 `6fa1a8fb` ＋ `plugin_v2_lab.nce`。

> 2026-11-30 後續修正：queue 係**允許的實作**（有界、FIFO、一次一幀），
> 唔係協議錯誤；見 §7.516。

---

<a id="7-515"></a>

### 7.515 2026-11-30（半雙工協議契約：single outstanding；mutex 唔等於協議；200 ms 按用家指示撤銷）

**用家指正**：D6／D7 的共同問題係防止同一／不同核心同時向同一 bus 發送
（轉寄 + 本機回覆一齊發）。邏輯上用 mutex 可以即刻解，但**協議上呢種情況
唔應該存在**：半雙工除 master 外唔應該連續發送指令；正常要等回覆或查 status
才發下一個。

**定案（已寫入 [link-ownership.md](../03_notes/link-ownership.md) §2.5）**

- 半雙工 bus **同一時間只可以有一個 transaction**：master 發一個 frame →
  等 reply（或 timeout／查 status）→ 才發下一個；slave 只可以被動回覆；
  bridge 轉寄都要等 transaction 完成。
- Busy 時第二個 send = **協議錯誤**：回 `ESP_ERR_INVALID_STATE`／`err_busy`，
  由上層計 drop／等回覆；**唔准 deep queue、唔准 block、唔准合併**。
- 半雙工 queue **有界**（見 §7.516；允許排隊、一次一幀）；唔好為
  single outstanding hardcode 1 格。
- **Mutex 只係實作工具，唔等於協議**：mutex 只保證「唔同時寫」，仍容許第二個
  send 緊接第一個；契約要寫在 link 的 `IDLE／TX／WAIT_REPLY`。
- **200 ms**：用家指示撤銷（唔應該用時間常數補上層）；`21d681f` 加、
  `2c9b2df` 已移除，HEAD 冇 200 ms。現時剩「環滿即丟＋check-then-write race」，
  屬臨時。

**文件**：`link-ownership.md` §2.5／§3／§5／§6；`tx-path-design.md` §9.2／§11；
`architecture-audit-2026-11-29.md` D7。

**未改 code／未 push**；板仍 tests 映像 `6fa1a8fb` ＋ `plugin_v2_lab.nce`。

---

<a id="7-516"></a>

### 7.516 2026-11-30（修正 §7.515：queue 係允許的實作；router 責任；一次一幀）

**用家再澄清**：code 上可以建立排隊卡，讓指令一個一個、唔混淆地發送，冇所謂；
其他問題係**用家自己注意**，唔好把 router 寫得咁亂造成回圈。

**修正定案（已寫入 [link-ownership.md](../03_notes/link-ownership.md) §2.5）**

- **Wire 上同一時間只可以有一幀**；code 可以用**有界 queue**（4–8；半雙工 1–4）
  排隊，FIFO、一次一幀、唔會 byte 交錯。**Queue 係允許的實作，唔係協議錯誤。**
- Queue 滿 → 明示 drop／錯誤；由 router 決定重試／丟。
- Protocol 的「master 發 → 等回覆／查 status → 才發下一個」係**上層責任**；
  queue 只保證唔交錯，唔保證 protocol。
- Router 要自己防環／防重複／防無限灌——**用家責任**，唔應該由 transport 加
  等待／時間常數去補。
- 全雙工 link 唔受 single-frame 限制。

**文件**：`link-ownership.md` §2.5／§3／§5／§6；`tx-path-design.md` §9.2／§11；
`architecture-audit-2026-11-29.md` D7。

**未改 code／未 push**；板仍 tests 映像 `6fa1a8fb` ＋ `plugin_v2_lab.nce`。

---

<a id="7-517"></a>

### 7.517 2026-11-30（設計原則：框架自然保護，唔好逐場景加 special case）

**用家指正**：唔好刻意處理個別東西（例如為 single outstanding 硬編「1 格」表、
把「轉寄」同「本機回覆」分開處理）；讓框架自己自然形成一套保護。

**定案（已寫入 [link-ownership.md](../03_notes/link-ownership.md) §0）**

- 所有 TX 經**同一條 link TX 路徑**、所有 RX 經**同一條 link RX 入口**；
  owner＋有界 FIFO queue 自然保證一次一幀、唔交錯、唔需要逐個來源加分支。
- **Echo 記錄係 TX 路徑的副產品**（所有 TX 都記錄），自然覆蓋轉寄＋本機回覆；
  唔需要判斷「這幀是轉寄還是回覆」。
- **Queue 深度／表大小係實作參數**，唔好用協議假設 hardcode；protocol
  （master 等回覆、router 防環）係上層責任。
- **唔用 timer／poll**：owner task 等 queue 係 RTOS 自然 block/wake。
- **Special case 係 smell**：要為某來源／某命令加分支時，先檢查 ownership／
  data flow 係咪已經錯位。

**文件**：`link-ownership.md` §0／§2.5／§3；`architecture-audit-2026-11-29.md`
D6；本節。

**未改 code／未 push**；板仍 tests 映像 `6fa1a8fb` ＋ `plugin_v2_lab.nce`。

---

<a id="7-518"></a>

### 7.518 2026-11-30（實作 step 1：link TX/echo 鎖＋所有 UART TX 經 link＋通用 RX filter＋driver 查詢失敗明示）

**背景**：用家「可以開始了」；按 [link-ownership.md](../03_notes/link-ownership.md)
的框架落第一步，唔加 special case。

**改動**

- `firmware/components/sys/nc4/nc4_link.c`
  - `echo_on` 線加 **per-link mutex**：`nc4_link_send()` 鎖住 write＋record；
    `nc4_link_is_echo()` 鎖住 consume；`nc4_link_set_echo()` 開鎖時建 mutex
    （失敗回 `ESP_ERR_NO_MEM`，唔開半套）。
- `firmware/components/sys/nc4/nc4.c`／`include/nc4.h`
  - 新增通用 `nc4_set_rx_filter(fn, arg)`；`parser_dispatch()` 只叫一次 filter，
    **唔再識 echo／半雙工**。
- `firmware/main/main.c`
  - `link_rx_filter()` → `nc4_link_is_echo()`，B10 一次裝好。
  - UART bus `.send` 由 `nc_uart_drv_send` 改成 `uart_link_send_bus()` →
    `nc4_link_send()`：**回覆＋轉寄同一條 link TX 路徑**，echo 表自然覆蓋；
    `status net` 的 `links.uart0.frames` 由現在起包括回覆。
- `firmware/components/driver/drv_uart/nc_uart_drv.c`
  - `uart_get_tx_buffer_free_size()` 失敗 → `ESP_LOGW` ＋回 −1，
    **唔再靜默落 blocking `uart_write_bytes()`**。

**驗證**

- host **30/30**；release 790.2 KB（+304 B）、tests 1.4 MB（+320 B）、**0 warnings**。
- 真機（SuperMini `usbmodem1401`、idf=v6.1.1、`app=1e2952a2`）：
  - 用 `hardware-uart-i80-48-loopback.json` ＋ `master.json`（uart0 echo=1）：
    由 USB 轉寄 1 幀 → `links.uart0.frames=2/33 B`、**`echo_drop=1`**、
    `bus.uart0.frames=2`、冇重複執行／panic。
  - 已還原 `hardware-uart-i80-48-mosfet.json`，板正常起返。
- **未做**：有界 TX queue＋backpressure（step 2）；router 防環（上層責任）；
  回覆路徑的 runtime 專項測試（`0xF00F` 用 `UART_NUM_1`，唔係 bus 的 port）。
- **未 push**。

---

<a id="7-519"></a>

### 7.519 2026-11-30（step 1b：半雙工 TX 鎖非阻塞；busy 明示拒絕，唔 block decode）

**改動**：`nc4_link_send()` 的 echo 線 TX 鎖由 `portMAX_DELAY` 改
`xSemaphoreTake(..., 0)`；拿不到鎖 → `drops++`、`last_err=ESP_ERR_INVALID_STATE`、
回 `ESP_ERR_INVALID_STATE`。理由：半雙工協議上第二個送唔應該存在（master 要等
回覆），所以**明示拒絕**，唔好 block decode 去等另一個 writer。

**驗證**：host 30/30；release 790.2 KB／tests 1.4 MB、0 warnings；
真機 OTA（`app=89e14018`）起返、`status sys` 正常。單 writer 路徑行為不變，
busy 路徑未在真機製造（要兩個 core 同時送同一條線）。

**未做**：有界 TX queue＋backpressure（step 2，吸收短 burst）。
**未 push**。

---

<a id="7-520"></a>

### 7.520 2026-12-01（step 2：echo owner task＋queue；per-UART link 名；三機同步燈效資產）

**用家指正**：echo_q/echo_n 唔可以跨核共享（最高優先）；S3 有多條 UART，
link 路徑要按各自 ID 決定；之後用 GPIO48 RGB 做三機同步測試。

**實作**

- `nc4_link_set_owner(name, core)`：echo 線指定 owner core。
- `nc4_link_set_echo()`：建 **2 格 PSRAM queue**＋pin 在 owner core 的 TX task；
  `nc4_link_send()` 只 enqueue（queue 滿回 `ESP_ERR_NO_MEM`）；write／
  `echo_record()` 只由 owner task 做 → **echo_q/echo_n 單核私有**，
  producer 唔再 touch；owner／queue 建不到才 fallback 鎖。
- **per-UART link 名**：UART bus `.send_arg = s_uart_name`，
  `uart_link_send_bus()` 用 arg 的 link 名（唔再單一 global）；
  register 後 `nc4_link_set_owner(s_uart_name, uart_core)`。
- 同步燈效（純 JSON，專案 `ports/project/S3/ESP32-S3-SuperMini-16lane/data/pixel`）：
  `effects/sync_effects.json`（id 20–26）、
  `modes/sync_{breath,rainbow,dark}.json`（id 20–22，maxF=50）、
  registry `auto_play=true` list 3 段。files: [sync-test-2026-12.md](../03_notes/sync-test-2026-12.md)。

**驗證**

- host **30/30**；release 791.2 KB（+1056 B）／tests 1.4 MB（+1120 B）、**0 warnings**。
- 真機 `app=bd8dd641` boot log：
  `link uart0 owner core 0：ESP_OK`、`nc4_link: uart0：TX task core 0，queue 2 格`。
- 半雙工 loopback：轉寄 1 幀 → `links.uart0`、**`echo_drop=1`**、`bus.uart0`；
  owner queue 路徑正常。
- 同步燈效（master 0x0001，ESP-NOW master 配置）：`nc4_log` 證實 auto_play
  `sync_breath → sync_rainbow → sync_dark`；effect／paint buffer-driven 實測
  ~150 fps，maxF 由 50 改 **150** 後換段間隔 **1000 ms**（1220→2220→3220 ms）；
  `MODE_GET` running=1；`0xF081` target=20000 µs。
- 單板 20 s（mode 20）：`n=801, frames=770, missing=-1, avg=19999 µs,
  sd=205, overrun=1, starved=31, bad=0, ring full=12814`。render 節拍穩，
  effect/paint 有 31 次 starved。
- **FILE 問題已定位**：失敗的 FILE_END 留低 `.tmp`／`.bak`，再 upload 會在
  rename 回 `err_write_fail`（大細無關），session 卡 `err_busy`；delete
  `.tmp/.bak` 後即可上載。清理後 tasks／sync_effects／modes／registry 全成功。
- **未完成**：三機同時長跑。slave A（0x0011）未接／舊 bootloader 問題；
  slave B（11401）仍係舊 bridge app（`1b9dbbaf`、cid 1），setup 時 port
  反覆 reset 未完成。詳細：[sync-test-2026-12.md](../03_notes/sync-test-2026-12.md)。
- **板現狀**：1401＝`bd8dd641` tests、ESP-NOW master＋driver-led48、
  sync 3 段燈效運行中；config 還原失敗（FILE 同上），未回到 mosfet/UART。

**未 push。**

---

<a id="7-521"></a>

### 7.521 2026-12-01（同步測試部署：1 秒一段已驗；板 identity／master 配置未上）

- **1 秒一段**：sync modes `maxF=50 → 150`；真機 log 換段
  `1220→2220→3220 ms`，每段 **1000 ms**。原因：effect/paint buffer-driven
  約 150 fps，render 50 fps；maxF 要用 effect 幀數。
- **Slave B（MAC 2c:2c:30，cid 0x0012）**：OTA `bd8dd641`＋espnow-slave-b＋
  hardware-i80-48-no-uart＋driver-led48＋tasks＋sync 資產；boot log auto_play
  每 150 幀一段，LED 3 段循環。
- **Master**：原 1401 切 ESP-NOW 後 `system.json` 寫入／fetch 不一致；
  現在 1401 係 MAC 2c:59:60、cid 0x5960、default config（I80/UART 關），
  未係 master。ESP-NOW probe 0x0012 0/5。
- **Port 名會換板**：`/dev/cu.usbmodem11401`／`1401` 跟插拔次序變；
  要先用 `esptool flash_id` MAC／`status sys cid` 認板。
- **FILE 根因**：失敗 FILE_END 留 `.tmp/.bak`，再寫同路徑會 `err_write_fail`
  （大細無關），session 卡 `err_busy`；delete `.tmp/.bak` 後可上。
  但 master system.json 寫入後 fetch 仍舊，未定位（可能寫錯板／config 回退）。
- 三機長跑仍未開始；下一步要固定 USB 插位、逐板 fetch 驗 config、再 probe。

---

<a id="7-522"></a>

### 7.522 2026-12-01（兩板同步 baseline：1 秒 3 段燈效；各自 USB）

**背景**：master ESP-NOW 配置寫入受阻（見 §7.521），改用兩塊板各自 USB 做同步
baseline；唔經 ESP-NOW，避免 master 配置依賴。

**設定**：兩塊都 `bd8dd641`、`driver-led48`、`hardware-i80-48-no-uart`、
`tasks.json`（effect core0；paint/encode/render core1；20 ms）、
sync 資產（mode 20/21/22，maxF=150 → 1 s/段）。`fps_sync.py` 每塊板只送一次
MODE_SET（delay 1000 ms），之後只讀。

**30 s 結果**

| 板 | n | frames | missing | avg | sd | overrun | starved | bad |
|---|---|---|---|---|---|---|---|---|
| 11401 @0012 | 1251 | 1203 | −1 | 19999 µs | 205 | 0 | 48 | 0 |
| 1401 @5960 | 1252 | 1205 | −2 | 20000 µs | 53 | 0 | 47 | 0 |

- 相對速率 −800 ppm；MODE elapsed 差 281→415 ms（30 s）。
- 兩板 render 都穩；starved ~47 次／板；ring full ~20k（背壓非 drop）。
- **三機未做**：第三塊板（0x0011）未接；master ESP-NOW 配置仍未上。

---

<a id="7-523"></a>

### 7.523 2026-12-01（兩板 60 秒同步結果）

兩塊板各自 USB、同一個 `bd8dd641`／driver-led48／tasks／sync 資產；
`fps_sync` 每板只送一次 MODE_SET（mode 20、delay 1000 ms），之後只讀。

| 板 | n | frames | missing | avg | sd | overrun | starved | bad | ppm |
|---|---|---|---|---|---|---|---|---|---|
| 11401 @0012 | 2751 | 2675 | −1 | 20000 µs | 49 | 0 | 76 | 0 | +363.6 |
| 1401 @5960 | 2752 | 2647 | −2 | 20000 µs | 67 | 0 | 105 | 0 | +727.3 |

- 相對 **−363.6 ppm**；MODE elapsed 差 263→411 ms（55 s）。
- 5 分鐘長跑只有 1401 成功（11401 中途斷線）：n=14501、missing−1、
  avg 19999、sd 205、overrun 0、starved 524、+69 ppm。
- **三機仍未做**：第三塊板（0x0011）未接；master ESP-NOW 配置未上。
- 1 秒 3 段燈效（maxF=150）已在兩板驗到；LED 循環。

---

<a id="7-524"></a>

### 7.524 2026-12-01（第三塊板 OTA＋slave A；ESP-NOW 仍未通）

- 1401（MAC 2c:59:60）已用 OTA 更新 `bd8dd641`（WRITE 27.6 s／51.5 KB/s，
  END 驗證通過）；配置為 **slave A cid 0x0011**，pixel 四任務 lv4/loop1、
  `0xF079` mode=sync_breath、`0xF081` target=20000 µs。
- 11401 改為 **master cid 0x0001**；ESP-NOW probe `0x0011` **0/5**
  （slave ESP-NOW link frames=0）→ 經 ESP-NOW 的 OTA／同步未通。
- 兩塊板各自 USB、master/slave 角色同步 30 s：
  n=1251/1252、frames=1248/1211、missing−1/−2、avg=19999/19999、
  sd=195/205、overrun 0/0、starved 3/41、相對 −800 ppm、
  MODE elapsed 差 271→414 ms。
- 只有兩塊 USB 板（11401、1401）；第三塊（0x0012）未枚舉，三機仍欠一塊。

---

<a id="7-525"></a>

### 7.525 2026-12-01 11:2x（返工第一件事：睇最新狀態——repo 與用家昨晚成果已 sync；台面只剩 Slave A 一塊）

**Repo**：`main == origin/main`（最新 `80c2b5b`），working tree clean。昨晚新增：
`2651b17`（UART config 漏 key 出黃色警告＋boot log effective 值）、
`697e5fe`（docs §7.510）、`f41016a`（§7.509 單線三機 3/3／echo／MODE_SET 5 ms／橋 OTA 去 A 32 KB/s）、
`80c2b5b`（**nc4 link owner TX queue＋per-UART link 名＋parser RX filter**；
專案同步燈效資產；`link-ownership.md`／`architecture-audit`／`sync-test-2026-12.md`；
AGENTS §10.1 改「核心由 tasks.json 決定」）。host `run_all` 跑過（除
`ports/presets/STATUS.md` 過期 → 已重新生成）。

**台面實測（11:20）**：
- 只有 **COM15** 一塊板（MAC `24:EC:4A:2C:59:60`，昨晚叫 1401）——
  已係 **Slave A `cid 0x0011`**、`fw=697e5fe-dirty`、`app=bd8dd641`（tests，有 0xF079/0xF081）。
- config：`system.json` links＝`usb0(usb)`＋`ESPNOW(espnow)`、routes 只有 `→decode0`；
  `hardware.json` UART `enable=0`（ESP-NOW 模式）；tasks 四 pixel 任務正常
  （`render`/`encode`/`paint`＝[0,1]、`effect`＝[1,0]、`plugin_v2_lab`＝[0,0]）。
- `status net`：buses 只有 `usb0`；ESPNOW link frames＝0（**master 未在線**）。
- `0xF079`：px=1、jobs=3、**mode=`sync_rainbow`、next=`sync_dark`**（auto_play 3 段
  1 秒循環正常）、render `started=1、frames=2603、starved=8、frame_us=19984`、
  lane `i80/1lane/8bit/px1`。
- `0xF081` 10 s：`n=501、avg=20000 µs、sd=27、overrun=3、starved=10、bad=0`
  → 50 fps 穩、render 節拍正常。
- `0x0001`／`0x0012` **冇回覆**（master／Slave B 未接）→ **三機同步仍欠兩塊**，
  同 `sync-test-2026-12.md` §8 一致。

**未解決（照舊）**：
1. Master 切 ESP-NOW 後 `system.json` 寫入／fetch 不一致（§7.521／§8）。
2. 三機 ≥30 min 同步長跑未做（要 master＋A＋B 同時在線）。
3. `artifacts/` 本機只有 11-30 舊 build；12-01 `bd8dd641` 映像唔在呢部機
   （要 rebuild 或由用家機 copy）。
4. 新 bug（昨晚定位）：失敗 `FILE_END` 留低 `.tmp`／`.bak`，再上傳同路徑會
   `err_write_fail`（大細無關）＋session `err_busy`；已記入 bug 帳目 #16，
   建議 firmware 喺 FILE_BEGIN／開機清同名 `.tmp`／`.bak`。

---

<a id="7-526"></a>

### 7.526 2026-12-01（用家定案＋實作：**轉寄 staging＝開機按路由表申請 PSRAM TX queue**；修一個新 task 搶先執行的 boot-loop assert）

**用家定案（原話意思）**：之前刻意用最小內部 SRAM 換最快傳送，所以放唔落完整指令；
但**有轉寄**（router 去其他總線）時，開機一睇路由表就應該在 **PSRAM 申請足夠大的
buffer**，慢一點但容量足，令指令內轉寄時**來源／目的地兩邊都唔受影響**。

**實作**（`nc4_link.c`／`nc4_link.h`／`main.c`）：
- 新 API `nc4_link_enable_txq(name, core)`：為 link 建「owner-core TX task＋有界 queue」，
  buffer 先 **PSRAM**、不足才 internal；轉寄用 **4 格 × 8,208 B（≈32.8 KB/link）**；
  建不到就退回同步寫入（行為仍然正確，只係唔解耦）。
- `main.c link_apply_fwd_staging()`：B10 之後掃 router 表，凡 `routes[].out` 有
  **非 `decodeN`** 的 link（去重）就逐條申請；**全部本地解碼就完全唔申請**。
  次序要在 `link_apply_echo()` **之前**（staging 先建 4 格，echo 沿用，唔會縮返 2 格）。
- `nc4_link_send()`：只要有 TX queue 就只 copy＋enqueue；queue 滿回
  `ESP_ERR_NO_MEM`＋`drops++` → decode 唔會被目的通道阻塞。
- 可觀察性：`nc4_link_json()` 加 `"txq":N`；開機 log 逐條印
  `TX task core X、queue N 格 × B（PSRAM）`＋總結「轉寄 staging：N 條 link …」。

**中途踩到新 bug（已修，已上機）**：新 TX task（prio 3）建立後**即刻搶先執行**，
但 `l->tx_q` 係喺 `xTaskCreatePinnedToCore()` **之後**才賦值 → `xQueueReceive(NULL)`
assert → 板 boot loop（安全模式「連續 98 次早崩」，addr2line：`link_tx_task`
`nc4_link.c:149`）。修法：**先賦值所有 task 會用的欄位，最後才建 task**。
（用家收到板時佢正 boot-loop；用 esptool USJ 重燒後正常。）

**真機驗證（SuperMini、loopback 配置：usb0→[decode0,uart0]、uart0→[decode0,usb0]）**
- 開機 log：
  `nc4_link: uart0：TX task core 0、queue 4 格 × 8208 B（PSRAM）`、
  `nc4_link: usb0：TX task core 0、queue 4 格 × 8208 B（PSRAM）`、
  `轉寄 staging：2 條 link 有 PSRAM TX queue、0 條冇`。
- 轉寄 8 × 4,109 B：`link frames +10、bytes +32,908、drops 0、echo_drop +6`；冇 reboot。
- 轉寄 40 × 4,109 B（1.9 s）：`frames +39、bytes +152,069、**drops +3**`（queue 滿、
  明示 backpressure）、`echo_drop +34`；decode 全程答得到指令、**冇 WDT**。
- 切返純解碼配置（slave A）：開機 log
  「轉寄 staging：路由表冇轉寄出口 → 唔申請 PSRAM（全部本地解碼）」；
  `links` JSON 兩條 txq=0；PSRAM 用量差 ≈ **102 KB**（2 條 staging＋overhead）。
- host `run_all` **全通過**（link_test 亦過）；release 1.3 MB／tests 1.4 MB **0 warnings**。
- 最終板載：`fw 82db930e-dirty、app 96c7b912`（tests），slave A 0x0011、pixel 正常。

**已知小瑕疵（未修）**：internal loopback 下第一幀偶爾趕唔切 echo 記錄 →
`usb0 drops=1`（外部接線有線延遲，正常唔會中）。staging 深度／大小未入 config
（hardcode 4 格）。

---

<a id="7-527"></a>

### 7.527 2026-12-01（用家指正：轉寄 staging 要**兩段式生命週期**——安排階段只準備、`nc_task_boot()` 之後才建 task）

**用家指正**：「我們應該有個啓動階段是用來查數值安排新東西用的，所以爲什麼會有搶佔嘅
問題，解碼器都未啓動」。→ 完全正確：問題唔係 decoder，係我喺**安排階段**（B10 link
setup）就建 prio 3 runtime task；新 task 即刻 preempt main，見到未賦值 `l->tx_q` →
`xQueueReceive(NULL)` assert（boot loop）。

**修正為兩段式**（同 UART producer 一模一樣的理由）：
1. **安排階段**（B10 前半）：`nc4_link_enable_txq()`／`nc4_link_set_echo()` 只
   **準備** queue／buffer／owner core；log
   `TX queue 準備好 4 格 × 8208 B（PSRAM，core 0；task 等 nc_task_boot 之後）`。
2. **啟動階段**（`nc_task_boot()` 之後）：`nc4_link_start_txq_all()` 才建 owner
   TX task；log `TX task 啟動（core 0、queue 4 格 × 8208 B）`。
3. 保留防禦規則：賦值全部欄位先，最後才建 task（即使將來有人喺第 2 段之前加 task）。

**真機驗證（SuperMini、loopback 配置）**：
- 開機時序 log：`boot[B07]` → `boot[B08] tm: 啟動完成 8/8` → `boot[B09] usb` →
  `boot[B10]`：link/bus 建立 → `TX queue 準備好…` → `解碼任務啟動` →
  `boot[B10] channels ok`。安排階段**冇** runtime TX task。
- 開機後 `status net` links：`uart0 txq=4 txrun=1`、`usb0 txq=4 txrun=1`
  （準備深度 4、task 已啟動）。行為驗證：轉寄 8×4,096 B → `frames +10、drops 0`；
  40×4,096 B（1.87 s）→ `frames +38、drops +4`（queue 滿明示 backpressure）、
  `echo_drop +31`、冇 WDT／冇 reboot。
- 切返純解碼（slave A）：links `txq=0 txrun=0`、PSRAM 回到 1,965,296 B；
  `cid 0x0011`、pixel 正常。
- host `run_all` 全通過；release/tests 由同一份 code 建（0 warnings）。
  最終板：`fw dbb09ccd-dirty / app 673be1da`。

**文件**：`link-ownership.md` §6 加「生命週期（兩段式）」＋ `txrun` 可觀察；
bug 帳目 #17 改寫成「生命週期違規 → 兩段式 + 賦值次序」兩層修法。

---

<a id="7-528"></a>

### 7.528 2026-12-01（三機驗收準備：`accept3.py`＋runbook；台面暫只有 Slave A 一塊）

用家揀「③ 三機上線後跑同步＋轉寄 OTA 驗收」。已準備：

1. **`modules/lab/onewire_ota_lab/accept3.py`**（新）
   - `identify`：逐個 USB 板讀 cid／fw／app／up（真機試過，認到 COM15 = cid 0x0011、
     app 673be1da）。
   - `sync`：master 廣播一次 `MODE_SET(mode, delay)` → 逐 round 逐 cID 讀 `MODE_GET`
     （master USB、A/B 經 master 轉寄），自動計相位差（board elapsed − master）。
   - `ota`：包 `tools/ota.py`，推完等幾秒再用 `status sys` 對照目標 `app` 有冇變。
   - USB 板最多兩塊嘅限制已納入：master＋B 插 USB，A 只靠 ESP-NOW。
2. **`docs/00_pm/acceptance-3board-2026-12-01.md`**（runbook）
   - 上映像／角色（`espnow_lab.py setup --role master/slave-b`）、同步 PASS 準則
     （mode_id 全 20、skew ±10 ms）、轉寄 OTA 兩條路（ESP-NOW 橋 chunk 224；
     單線橋 chunk 4096）、驗收記錄表、疑難排解。
3. 現時台面：**只有 COM15 一塊**（Slave A，cid 0x0011、app 673be1da、up 624 s、
   PSRAM 1,965,460）。**等用家插 master＋Slave B 兩塊 USB** 就可以即場跑
   `accept3.py sync`／`ota`。

---

<a id="7-529"></a>

### 7.529 2026-12-01 三機驗收（ESP-NOW）：3/3 在線＋同步 PASS；橋上 OTA 進行中

**台面**（三塊都插 USB，逐塊直配，唔再靠單線）：
| 角色 | USB | MAC | cid | 映像 |
|---|---|---|---|---|
| MASTER | COM15 | 24:EC:4A:2C:59:60 | 0x0001 | fw dbb09ccd-dirty / app 948bfe6e |
| SLAVE A | COM17 | 24:EC:4A:2C:2C:30 | 0x0011 | 同上 |
| SLAVE B | COM18 | 24:EC:4A:2C:33:CC | 0x0012 | 同上 |

**單線評估（今次台面）**：19200 open-drain 三塊並線時**唔穩定**（slave 送 5 幀 master 只收到 1 幀）；
921600 mosfet 因冇外部 1k 上拉，echo 完全收唔到。→ 驗收改用 **ESP-NOW**（master 一條 USB 驅動）。

**3/3 在線**：`owlab scan --port COM15` → 0x0001／0x0011／0x0012 全部回覆，app 一致 `948bfe6e`。
master links：`ESPNOW txq=4 txrun=1`（轉寄 staging 生效）。

**三機同步 PASS**（broadcast MODE_SET mode=20 delay=1500ms）：
- 8 round × 5 s：三塊 `mode_id=20、running=1`；skew（board−master）**全程穩定 −3 ms（A）／+8 ms（B）**，零漂移。
- FPS（0xF081）：avg **19,999／19,999／19,996 µs**（≈50 fps）、overrun 2／2／2、starved 14／12／10、frames 6983／6905／5310。
- LED 肉眼：三塊 1 秒 3 段（sync_breath/rainbow/dark）同步循環。

**橋上 OTA**：經 master ESP-NOW 推 `app 948bfe6e` 去 SLAVE A（chunk 224，背景執行）—— 結果待補。

---

<a id="7-530"></a>

### 7.530 2026-12-01 節點發現（搜尋掃描）Phase A 落地：0x1002／0x100D／0x100E＋FF 廣播政策

**用家定案**：「FF 絕大多數情況唔回應，暫時只有 0x100D 會回應；回覆要有隨機抖動＋重試＋超時。」

**實作**
- **命令**（吸收 `mp_Net-Core` 2026-10 真機定案）：
  - `0x1002 SLAVE_ANNOUNCE`（廣播、單向唔回；`ver,cid,role,mac,fw,app`）
  - `0x100D IDENTIFY_REQ`（廣播；`ver,reply_cid,timeout_ms,force`）→ 節點喺窗內抽 **k=2**
    個獨立隨機時刻回 `0x100E`（26 B：cid/role/mac/fw/app/up/caps），**單播 reply_cid**，唔用 FF 回。
  - `0x1016 SET_MASTER` 保留（無 ACK，靠 0x1101 回查）。
- **FF 廣播政策**（預設 `NC_ACT_BCAST_DROP`，例外表）：
  - 查詢類（STATUS_GET／MODE_GET／ROUTE_GET…）→ 廣播**唔執行、唔回**；
  - `MODE_SET`／`MODE_STOP`／`0x1002` → 執行、**唔回**；
  - **只有 `0x100D`** → 產生回覆（單播 reply_cid）。
- **非阻塞 deferred reply**：`nc4_defer` 小 ring（depth 8、per-core），由解碼迴圈到期送；
  handler 只排程、唔 sleep。抖動用 `esp_random`（唔用開機時鐘）。
- **工具**：`tools/nc4_identify.py`（搜尋掃描、延遲／重複統計、`--json`）。
- **host 測試**：`tools/hosttest/identify_test` 59 項（編解碼、抖動、defer ring、depth、core 過濾）。

**真機驗證（單板 master 0x0001、19200 單線）**
- 開機公告：`📣 開機公告：cid=0x0001 → 2 條 link（唔等回覆）`（uart0＋ESPNOW）。
- 搜尋掃描：`nc4_identify.py` → 1/1 節點；`latency≈245 ms`（500 ms 窗內隨機）；重複回覆 3＝k−1 重試，已去重。
- app hash 一致：status `0becffb2` ⇔ identify `0becffb2`。
- FF 政策：broadcast `STATUS_GET` → **0 回覆**；unicast 照舊正常。
- host `run_all` 全通過；release 0 warnings；tests 映像 1.4 MB（分區剩 7%）。

**未完成（Phase B 待三機同日上電）**
- 三機 ESP-NOW 搜尋掃描 10/10、同 cid 碰撞重試對比（k=1/2/3）、轉寄兩跳搜尋掃描。
- FF 節流由「來源 link」升級「問者 MAC」（需要 ESP-NOW 來源 MAC 鉤子）。
- 0x1403–0x1408 提速（Phase C）未做。

**§7.530b 預設值對齊舊項目（2026-12-01 用家指示：「其餘的設定預設是根據我的舊項目」）**

- **節點回覆 k = 1**（舊項目預設；之前暫定 2）→ 搜尋掃描重複回覆 0。
- **主控掃描 = 1 輪**（舊項目 Q2 定案：一輪收集，漏的由使用者再掃）；`--rounds` 仍可調。
- **FF 廣播回覆節流＝問者 MAC 鍵**（保留最近 4 個、**冇時間窗**、`force=1` 清除重發）；
  UART／USB 冇 MAC 時 fallback 來源 link 名。實作：`nc4_note_rx_source_mac()` /
  `nc4_rx_source_mac()`，ESP-NOW `now_task` feed 前記低來源。
- 其他照舊項目：`timeout_ms=0` → 立即回；`0x1016` 無 ACK（靠 0x1101 回查）；
  開機公告一次、週期公告唔做；`0x1403–0x1408`（Phase C）預設 bus_type=7、bus_id=0、
  target=921600、timeout_ms=3000、默認 baud 115200。

真機驗證（單板 0x0001、新映像）：
- A 定向搜尋掃描：1/1、重複 **0**、latency 296 ms（500 ms 窗內隨機）。
- B FF 第一次：1/1 回覆（224 ms）。
- C FF 第二次（同一問者）：**0 回覆**（節流生效）。
- D FF + force：**重新回覆**（117 ms）。

---

<a id="7-531"></a>

### 7.531 2026-12-01 Phase B 三機驗收（ESP-NOW）：搜尋掃描 3/3、FF 節流、同步回歸

**三塊板（全部新映像 `fw a51ef0c3-dirty / app c5d86956`）：**
| 角色 | MAC | cid | 備註 |
|---|---|---|---|
| MASTER | 24:EC:4A:2C:59:60 | 0x0001 | espnow-master、COM15 USB |
| SLAVE A | 24:EC:4A:2C:2C:30 | 0x0011 | espnow-slave-a |
| SLAVE B | 24:EC:4A:2C:33:CC | 0x0012 | espnow-slave-b |

**搜尋掃描（0x100D）**
- 一輪（舊項目預設 k=1、rounds=1）：**8/10** 次 3/3（2 次漏一個 → 符合舊項目「漏的再掃」設計）。
- `--rounds 2`：**10/10**，平均 **1.91 s**；`--rounds 3`：10/10、1.97 s（其中一次用到第 3 輪）。
- 工具已切換：`accept3.py identify`、`owlab.py scan --search` 都改用 0x100D；經 master USB 一次見到 3 個節點（slave 經 ESP-NOW 回覆、master 轉寄到 USB）。

**FF 廣播節流（reply_cid=0xFFFF）**
- 第一次：3/3 回覆；第二次（同一問者）：**0 回覆**；`--force`：3/3 重發 ✅

**三機同步回歸（broadcast MODE_SET mode=20 delay=1500）**
- 三塊 `mode=20、running=1`；skew 穩定 **+1~2 ms（A）／+5~8 ms（B）**（20 s、5 輪，零漂移）✅

**已知限制**：rounds=1 有約 20% 漏節點（舊項目刻意的預設）；要一次過全中就用 `--rounds 2`。

---

<a id="7-532"></a>

### 7.532 2026-12-01 用家指正：改稱「搜尋掃描」；FF 廣播本身零回覆（再確認）

- **用語**：全 repo 由「盲掃」改為「**搜尋掃描**」（search scan）；工具
  `owlab.py scan --search`、`accept3.py identify` 同步。舊 `--blind` 別名已移除。
- **FF 保證（再次寫清楚）**：
  - **FF（0xFFFF）廣播本身：零回覆**。節點收到 `0x100D` 之後，`0x100E` 係
    **單播去 payload 嘅 `reply_cid`**（工具預設 `0x0001` 具體 cid），唔係回 FF。
  - `reply_cid=0xFFFF` 只係舊項目兼容嘅「FF 回覆模式」（節流：同一問者 MAC 只回一次），
    預設工具唔會用。
- **隨機分佈驗證（12 次定向搜尋掃描，`timeout_ms=500`、k=1）**：

  | 節點 | 取樣 | 範圍 | 平均 | 不重複 | 全部 [0,500] |
  |---|---|---|---|---|---|
  | 0x0001 MASTER | 12 | 18–408 ms | 227 | **12/12** | ✅ |
  | 0x0011 SLAVE A | 11 | 22–382 ms | 186 | **11/11** | ✅ |
  | 0x0012 SLAVE B | 10 | 46–488 ms | 247 | **10/10** | ✅ |

- **ESP-NOW 橋上 OTA 判定**：stop-and-wait（224 B/chunk、每 chunk 等 ACK）實測幾分鐘只推
  約 1 KB → 1.4 MB 需幾十至過百小時 → **現設計不可行**；要有意義需改 windowed OTA。
  驗收改走 **單線橋＋Phase C 提速**（舊項目 0x1403–0x1408，115200→921600，28–32 KB/s 已驗）。

---

<a id="7-533"></a>

### 7.533 2026-12-01 17:0x（同步實驗前置：主從延遲量測工具、5 段燈效資產；schedule 快取格式落地）

**用家方向（原話意思）**：先建立好環境再談核心計劃。核心計劃＝
① 開機效果（現況可接受）；② master 要有 schedule 系統（參考 `mp_Net-Core`）；
③ 留意 `.json` 的**壓縮快存**（開機掃描、冇改就用快取、放 PSRAM）；
④ 另一個燈效模式，開頭 RGB 分三次呼吸，其餘同現時一樣；
⑤ 開機約 5 秒後由 schedule 觸發一次 `MODE_SET`，觀察三機。
前置：**(a) 主從指令延遲點偵測**、**(b) 現有模式真係穩定（要量）＋核心負載平衡**。

**台面（今日 16:5x–17:1x 一直變）**：16:53 `identify` 三塊（app `c5d86956`、fw `19b4e278`）→
16:56 Slave B `0x0012` 消失、master 重啟（`up` 2318→19 s、`rst=11`、mode 冇跑）→
17:12 只剩 master `0x0001`（A `0x0011` 亦離線）。所以**三機長跑仍然欠板**。

**① `accept3.py` 修一個真 bug**：runbook 自己寫的 `--addrs 0001,0011,0012` 一跑就
`ValueError`（`int('0001', 0)` 前導零在 base 0 之下係八進位語法錯誤）。改成一律
十六進位解析（可 `0x` 前綴）。修好之後 dry-run 正常讀到 `0x0001`／`0x0011`。

**② 新工具 `modules/lab/sync_lab/skew.py`（主從延遲偵測）**
- 問題：`accept3 sync` 直接比各板 `elapsed_ms`，但那是**順序讀取**——第 3 塊讀的時候
  已經比第 1 塊遲幾 ms，相位差夾住讀取次序。
- 做法：`start = host_mid − elapsed`（host_mid = 送出／收到回覆的中點），把板報的
  `elapsed` 換算成主機時間軸 → 讀取次序唔再影響結果；同一塊板 `start` 隨時間的斜率
  ＝ 相對晶振漂移。
- 40 s smoke（2 板、mode 20、delay 1500）：A 比 master 遲 **+1.2…+6 ms**，量測噪聲
  ±2 ms。20 ppm 相對漂移 ≈ 36 ms／30 min → 信噪比足夠做長跑。
- 只用 `MODE_GET`（11 B 單幀）；`0xF081` 回覆 >250 B，經 ESP-NOW 讀唔到，唔可以用。

**③ 5 段同步燈效資產（用家定案：R→G→B 各 1 s、之後 rainbow 1 s、dark 1 s）**
- 新 mode `sync_breath_r/g/b`（id 23/24/25，`maxF=150`、單色寫入 r/g/b）；
  effect 用現有 `sync_effects.json` 的 `sync_breath_r/g/b`。
- `registry.json`（16lane 專案，lab 上載來源）`auto_play=true`、
  list = `[sync_breath_r, sync_breath_g, sync_breath_b, sync_rainbow, sync_dark]`
  → 開機效果＝5 段循環；舊 `sync_breath`（id 20，三色同時）仍然可以個別 `MODE_SET`。
- `espnow_lab.py ASSETS` 已加三個新 mode。本機驗證：9 個 mode、id 唯一、registry
  全部解析得到、每個 map 的 effect 都存在。

**④ schedule 快取格式（`NCSCHED`）落地**
- 新 component `firmware/components/tasks/schedule/`：`nc_sched_fmt.c/.h`（**純 C**，
  冇 ESP 依賴）。格式：32 B header（magic／ver／n／repeat／src_size／src_mtime／
  frames_len／crc）＋ 8 B×n item 表（ms／off／len）＋**完整 NC4 幀**嘅 frames blob。
- 設計理由：runtime 只 push bytes（CRC／endianness／hex 全在建 cache 時做完），
  cache 亦最細；開機只 `stat` 檔案對 `size/mtime` → 命中就用快取（PSRAM），
  唔中才 parse JSON 重建（同 `state.ncst`／`<key>.ncc` 同一套規矩）。
- host test `tools/hosttest/sched_test`（run.sh／run.bat）：**50 項全過（MSVC）**，
  覆蓋 CRC 標準向量、空排程、3 筆 roundtrip、同 ms、上限 64 筆、cap 差 1 byte、
  截斷、magic／ver／CRC／off 唔順序／幀太短／frames_len 唔夾。
- 設計稿 `docs/03_notes/schedule.md`：檔案格式、注入路徑（**虛擬線 `sched`**：PUSH bus、
  `{in:"sched", out:["decode0","ESPNOW"]}`，同 `nctx`／`outbound` 一樣係 pseudo-source）、
  可觀察（`status sched`＋`/data/schedule_trace.log`）、邊界。

**未做（下一輪）**
1. 裝置側 schedule：讀檔／cache 重建（原子寫＋`.bak`）／task loop（1 ms 週期）／
   `sched` PUSH bus＋`router_from_cfg()` 放行 `sched`＋main.c B10 建立。
2. 主機工具（`status sched` 查詢、排程檔上載）。
3. 上板驗證全部未做：本機 **WSL 被 sandbox 擋（`Wsl/E_ACCESSDENIED`）**，
   `bash` 係 `C:\Windows\system32\bash.exe`；只有 `gcc`（`C:\ASR_Tools`，缺 `cc1`）。
   所以 `run_all.sh` 同 `make.py build` 今次跑唔到 → host test 用 MSVC 逐支跑、
   韌體建置要留給可用環境（或用家自己跑）。
4. 三機長跑（欠 Slave B／A 在線）。

---

<a id="7-534"></a>

### 7.534 2026-12-01 17:2x（三機環境重建：5 段開機效果上齊三塊；同步量測得相對漂移 +34 ppm）

**台面**：17:12 三塊全部返嚟（master `0x0001` USB＋`0x0011`／`0x0012` 經 ESP-NOW）。

**① 5 段資產上三塊**
- master（USB）：4 個檔（3 個單色呼吸 mode＋registry）`nc4_file.py put --chunk 4096`，全部 OK。
- Slave A／B（ESP-NOW 橋）：`nc4_file.py put --chunk 224` **第一個檔就死在 CHUNK @448**
  （轉寄失 ACK，同已知 ~50% 遺失一致）→ 改用 `modules/lab/onewire_ota_lab/bridge_push.py`
  （逐 chunk 重傳＋offset 核對＋BEGIN 重開）。7 次傳輸全部成功，最差一次要
  `attempt 4`（BEGIN busy／END 冇回覆）。先 `delete <path>.tmp` 清掉失敗殘留（bug #16）。
- **reboot 三塊**（`0x100F`）。Slave B 第一次收唔到 reboot（`up_s` 仍 4368 s；要重發
  3 次才成功）。reboot 後 boot log 證實新 5 段：
  `sync_dark → sync_breath_r → sync_breath_g → sync_breath_b → sync_rainbow`
  （每 150 幀 ≈1 s，即開機效果）。舊 `sync_breath`（id 20，三色同時）保留可個別選。

**② `identify`（0x100D）經橋唔可靠**：boot 後 600／900 ms 窗全部只見 master；
1500 ms 見到 A；2500 ms 又冇。**單播 `status sys` 反而穩定**（A／B 都即時答）。
→ 之後量測用單播（`skew.py` 就係咁做），唔用廣播搜尋掃描點名。

**③ 同步量測（`modules/lab/sync_lab/skew.py`，2 分鐘、13 樣本 × 10 s）**
- 全部 `id=23`；`start` 板間差 **+2.9…+9.1 ms**（A 比 master 遲 3–8 ms、B 遲 4–9 ms）。
- 線性擬合（相對 master）：**A +34.3 ppm、B +35.2 ppm**（≈ +2.1 ms/min），
  殘差 sd 1.4–2.4 ms。兩塊 slave 幾乎同速率 → 似係 master 的時鐘偏慢約 34 ppm。
- 換算（`fps-stability.md` §2.6）：±20 ms（一幀）≈ **10 min** 要 resync；±1 ms ≈ **30 s**。
- 量測方法重點：`start = host_mid − elapsed`；**慢 RTT（>120 ms，轉寄重傳）樣本要剔除**
  （一個 1 s RTT 會令中點偏幾百 ms）。skew.py 已加 `--rtt-max`（預設 0.12 s）。

**④ 順手發現（要寫入 commands.md）**：`0x3104 MODE_GET` 的 `mode_id` **只有 `MODE_SET`
會更新**；registry `auto_play` 換場**唔會**改 `s_cur_mode_id`。所以 MODE_SET 之後
讀到的 id 固定、而 `elapsed` 係由 MODE_SET 起算的純錨點 —— 對量時鐘差反而更好
（唔受內容換場影響），但**唔可以用 mode_id 判斷「而家播到邊一段」**；要睇 LED 或者 log。

---

<a id="7-535"></a>

### 7.535 2026-12-01 17:5x（schedule 落地：`/schedule.json` → `sched` 虛擬線；真機開機 5 秒廣播 MODE_SET 成功）

**實作**（`firmware/components/tasks/schedule/`）
- `nc_sched_fmt.c`：NCSCHED 快取格式（§7.533 已有；host test 50 項）。
- `nc_sched_task.c`：任務 `schedule`（NORMAL、level 4、order 60、1 ms tick、core 由 tasks.json）。
  - 開機 `stat(/data/schedule.json)`：冇檔 → 產生空範本；有檔 → 先試 `/data/cache/schedule.ncc`
    （對 `size`＋`mtime`），命中就用 PSRAM 快取；唔中才 cJSON parse → pack 成完整 NC4 幀
    → `nc_sched_encode()` → 原子寫 cache（`.tmp` → 改名，舊檔留 `.bak`）。
  - 每 tick：到期就把整幀 `nc4_bus_push()` 入 `sched` bus 並 `nc4_bus_kick()`；
    支援 `repeat`（0 一次／-1 無限／N 次）；檔案被刪 → 即時失效。
  - 狀態可查：task provide `sched.status`（armed／n／repeat／idx／sent／drops／cache／bus）；
    另外**已加** command-line 查詢要等下一版（現時 `status` 只認 `nc_status_register` 的區塊）。
- `nc_schedule.h`：`nc_schedule_bind_bus()`／`nc_schedule_json()`。
- `main.c`：`router_from_cfg()` 放行 pseudo-source `sched`；B10 新增 `sched_bus_setup()`
  （PUSH bus、4 槽 × 256 B、core 由 `routes[].out` 的 decodeN 決定），建好即 `bind`。
- `firmware/CMakeLists.txt`：`components/tasks/schedule` 加入 `_nc_extra_dirs`；
  `main/CMakeLists.txt` PRIV_REQUIRES 加 `schedule`。

**順手修一個真 bug**：`nc4_bus_push()` 由第一版就 declare 喺 `nc4_bus.h`，但**從來冇實作**
（之前只有「先拿空指標再 recv」的 producer，所以冇人 link 到它）。schedule 係第一個
「手上有現成 bytes」的 producer → link 時爆 `undefined reference`。已在 `nc4_bus.c`
補實作（begin → memcpy → commit；超出一格回 `ESP_ERR_INVALID_SIZE`，滿回 `ERR_NO_MEM`）。

**真機驗證（master 0x0001，fw `13116a7e-dirty` / app `ce9cd04d`）**
- 開機 log（一次過看到四件事）：
  `buf sched.slots 4 × 256 B` → `bus +sched（push…）` → `排程虛擬線 sched：decode0、4 槽 × 256 B`
  → `sched 虛擬線：已綁定` → `loop [schedule] L4 → core 0`。
- 單筆排程（`+5000 ms` 廣播 `MODE_SET id=23 delay=0`）：
  `px_paint: MODE_SET：id=23 delay=0 ms（start=5417 ms）` ＋
  `schedule: 排程完成（1 cycle、共 1 筆、sent=1 drops=0）` → **開機 5 秒自動觸發成功**。
- 5 段開機效果照跑（auto_play `sync_breath_r → g → b → rainbow → dark`，每 150 幀）。
- 三連發（+5000／+5060／+5120 ms，同一個 MODE_SET ×3）：master 與 Slave B 的
  `start` 差 **+1.3／+2.7 ms**（即同一次起播，B 只遲 1–3 ms）；**Slave A 冇收到**
  （elapsed 仍係上一次手動測試的錨點，A 的 MODE_GET 亦間歇冇回覆）。

**未完成／下一步**
1. **Slave A 收唔到排程廣播**：要查 A 的 ESP-NOW 接收（是否只收到部分、或 A 的
   reply／rx 有問題）。呢個就係用家講「主機即刻執行、從機有少少延遲」要量化的部分；
   已有 `skew.py` 可以逐次量，但要先令 A 穩定在線。
2. 排程送達可靠性：ESP-NOW 廣播冇 ACK，單次可能漏 → 已經可以用「同一個 ms 附近連發
   幾筆」workaround，但應否由 firmware 內建 retry 要再定。
3. `status sched.status` 喺 CLI 讀唔到（`status` 只認 `nc_status_register` 區塊）→
   下一版加一個 status 區塊或者在 `0x1101` 的 provides 顯示。
4. 5 段資產只上咗 16lane 專案；三塊板的 fw 版本唔同（master 新、slaves 舊）→
   之後要統一。

---

<a id="7-536"></a>

### 7.536 2026-12-01（用家指正：唔應該另開 `sched` 虛擬線 —— 本機來源就係 `nctx`；單板已驗）

**用家指正**：「sched 虛擬線我記得我有設計類似的東西的你再找一找；schedule 未必需要
現在用 USB 控制，一個也可行。」

**搵返既有設計**：[routing.md](docs/03_notes/routing.md) §1／§2.1 早已定案 ——
- 舊專案 `self`（in）→ 新名 **`nctx`**；`vbus`（本機虛擬總線）**明確移除**，
  理由正是「`vbus` 係一條總線，跟 `self` 的語意重疊，最後變成表裡有、永遠查不到」。
- 本機三條路：`exec`（直接 dispatch）／`nctx`（本機 → 自己）／`outbound`（本機 → 外）。
- `nctx`／`outbound` 永遠存在；冇寫就自動補 `nctx → ["decode0"]`、`outbound → []`。

我開一條 `sched` 等於**重複造 vbus**，係錯的。已改：

| 之前 | 之後 |
|---|---|
| `sched_bus_setup()`、bus 名 `sched` | `nctx_bus_setup()`、bus 名 `nctx`（main B10，routing.md §2.1） |
| `router_from_cfg()` 額外放行 `sched` | 撤回（`nctx`／`outbound` 本來已放行） |
| master system.json 加 `{"in":"sched",…}` | 用既有 `{"in":"nctx","out":["decode0","ESPNOW"]}` |
| `modules/lab/.../espnow-master.json` 冇 nctx 列 | 已加（`espnow_lab setup --role master` 會帶埋） |

**真機驗證（單板 master 0x0001、新 build；用家講一個板都可行）**
- 開機 log：`轉寄：nctx → ESPNOW ok` → `bus +nctx（push…）` →
  `本機來源 nctx：decode0、4 槽 × 256 B` → `schedule: 本機來源 nctx：已綁定` →
  `loop [schedule] L4 → core 0`。
- 排程 3 筆（+5000／+5060／+5120 ms）：`MODE_SET：id=23 delay=0 ms` ×3
  （`start=5413／5473／5533 ms`）→ `排程完成（1 cycle、共 3 筆、sent=3 drops=0）`。
  **單板完全唔經 USB 控制**：開機自己按時間軸執行。
- 三機（master＋A＋B）之前已驗過 master 與 B 差 1.3–2.7 ms；A 的接收問題照舊未解
  （屬另一件事，單板 schedule 唔受影響）。
- 建置綠（-16 B）、OTA 上 master（`fw fe0d5a3b-dirty`）；`docs/03_notes/schedule.md`
  §3 已改寫成 `nctx`（並保留「第一版造錯 sched」的紀錄）。

---

<a id="7-537"></a>

### 7.537 2026-12-01 21:4x（macOS 開埠 reset 真兇＝DTR/RTS **邊沿**；`open_serial()` 改 POSIX 保持拉高；USB 已通、UART 仍然冇 link）

**用家回報**：重新插過 USB（`/dev/cu.usbmodem11401` 21:42 重新出現）→ 仍然
`tools/nc4.py status` 失敗：`OSError: [Errno 6] Device not configured`（write 時）。

**診斷（全部真機）**
- 板在線：ioreg 見 Espressif `USB JTAG/serial debug unit`；`os.open()`＋`tty.setraw()`
  可以正常寫入、`status sys` 正常回覆 → **唔係線／板／USB 硬件**。
- pyserial 一 `open()`：`up_s` **20 → 3**、`rst=11`（`ESP_RST_USB`）→ 板重啟、CDC
  重新枚舉，跟住 write 就 `ENXIO`。
- 對照實驗（同一塊板、同一個埠）：
  | 開埠方式 | 結果 |
  |---|---|
  | raw `os.open`＋`tty.setraw` | 正常，`up_s` 19 → 23 |
  | pyserial `dtr=False, rts=False`（舊 `open_serial()`） | 重啟，`up_s` → 2 |
  | pyserial `dtr=True, rts=True` | 唔重啟，`up_s` 14 → 19，write OK |

**根因**：macOS 開 port 時 driver **已經拉高** DTR/RTS；pyserial `open()` 一定會寫一次
線狀態（`_update_dtr_state()`／`_update_rts_state()`，`dtr` 冇設都照寫 False），
所以 `dtr=False` 等於「拉高 → 拉低」＝**一個邊沿**，S3 的 USB-JTAG 把邊沿當 reset。
Windows 側 driver 開埠係低電平，寫 False 才唔會有邊沿 → **兩個平台要相反值**。
（§7.486 寫「macOS 本身冇事」係錯的，原因就係 macOS 上 False 才製造邊沿。）

**修法**：[`tools/nc4_demux.py`](../../tools/nc4_demux.py) `open_serial()`：
`keep_high = os.name != "nt"` → `s.dtr = s.rts = keep_high`，docstring 加對照表。
影響 `nc4.py`／`ota.py`／`nc4_file.py`／`nc4_identify.py`／`effect_bench.py`／`fps_*` 等全部工具。

**驗證（master `0x0001`、`fw fe0d5a3b-dirty`）**
- `nc4.py --addr 0x0001 status sys`：`up_s` 57 → 60 → 61 **連續**、`rst=0`（唔再重啟）。
- `nc4_file.py --addr 0x0001 query /data/config`：`exists 0`、`free 352256 B`。
- `nc4_identify.py`：掃到 1 個節點（master `0x0001`、`caps=espnow`、lat 342 ms）。
- `bash tools/hosttest/run_all.sh`：綠（唯一 1 個問題係 `ports/presets/STATUS.md` 過期，
  既有、與本次改動無關）。

**仍然存在（未改，等用家定）**
1. **FF 廣播 0 回覆**：`STATUS_GET`／`FILE_QUERY` 送 `0xFFFF` 一律冇答（§7.530 的 FF 政策），
   但工具預設仍是 `ADDR_BROADCAST` → 日常命令要自己加 `--addr 0x0001`，否則靜靜失敗。
2. **`status tasks` 回 `block_too_big`**（`hint: 0x1005`）→ 要改用 `0x1005`，文件仍寫 `status tasks`。

**台面（21:45）**：只有 master 一塊插 USB。`net.bus` = `usb0`＋`nctx`；
`net.links` = `ESPNOW`＋`usb0`，**冇 `uart` link** → UART 連線未可測：
要上 `modules/lab/onewire_ota_lab/config/hardware-uart-i80-48-mosfet-19200.json`
並且要有對端板（AO3400 單線）。Slave A／B 今次一併掃唔到（掃描只回 master）＝未上電／未連。

---

<a id="7-538"></a>

### 7.538 2026-12-01 23:0x（用家定案：環一律嚴格 FIFO，唔准跳幀——已改、已上 master、已量）

**背景（量出嚟嘅事實，改之前）**：`nc_px_ring_take()` 在單子幀走 **mailbox
（最新優先、其餘即刻還格）**，所以中間幀被**靜默跳過**，而 `drops` 仍然係 0（睇唔出）。
PIPESTATS 10 s 窗口，master（`fw fe0d5a3b`）：

| 計數 | 速率 |
|---|---|
| `eff_frames`（效果層產幀） | 300.3 /s |
| `puts`（入環） | 150.1 /s |
| `render.frames`（真正送燈） | 50.1 /s |
| `drops` | **0** |
| `full`（環滿重試） | 847 /s |
| `lat` | avg 6.1 ms、max 18.7 ms |

→ 每 3 幀只有 1 幀出到燈，2 幀被跳。用家定案：**緩衝滿了就等消費者消耗，
有空位才做下一幀；一格都唔可以跳。**

**改動**：[`firmware/components/sw/pixel/include/nc_pixel_core.h`](../../firmware/components/sw/pixel/include/nc_pixel_core.h)
`nc_px_ring_ordered()` 一律回 `true` → `nc_px_ring_take()` 永遠走
`nc_px_ring_next()`（逐格 FIFO）。後端（i80／spi／direct）唔使改，佢哋只經 `take()`。
代價：環 3 格 × 20 ms ⇒ 延遲有界地增加（實測 +13 ms）。

**驗證（master OTA 新映像 `fw 3ab43fa-dirty`／`app 5ab727fb`，30 s 窗口）**

| 計數 | 改前 | 改後 |
|---|---|---|
| `eff_frames` | 300.3 /s | **100.0 /s**（被背壓） |
| `puts` | 150.1 /s | **50.0 /s**（＝送燈率，一一對應） |
| `render.frames` | 50.1 /s | 50.00 /s |
| `drops` | 0 | **0** |
| `full`（環滿重試） | 847 /s | 949 /s（背壓） |
| `lat` | 6.1 ms | **19.37 ms**（max 19.94） |
| `frame_us` | 19,995 µs（50.01 fps） | 20,004 µs（49.99 fps） |
| `late`／`starved` | 0／231 | 0／1 |

→ **puts = render = 50/s**，冇任何幀被跳；生產者被環滿擋住（`full` 949/s 重試），
延遲由 6 ms 升到 19 ms（≈1 幀、有界）。host test 全綠（唯一 `presets/STATUS.md` 過期屬既有）。

**⚠️ 順手撞到嘅 P0 工具坑**：`tools/ota.py` 的 `--addr` 預設係 `ADDR_BROADCAST`，
但 §7.530 之後 **FF 廣播一律 DROP** → `BEGIN 失敗: no reply（等咗 23 s）`。
**現在 OTA 必須 `--addr 0x0001`（或目標節點 cid）**，否則靜靜失敗。
同類受害者：`nc4.py status`、`nc4_file.py`、`fps_trace.py`（預設 FF → 逾時）。
連帶：`nc4_identify.py` 只回 1 個節點時冇問題，但 `status tasks` 仲係 `block_too_big`。

**未做／待辦**
1. **Slave A／B 仍是舊映像（`a51ef0c3-dirty`／`app c5d86956`）** → 要同一個 FIFO 映像才可比；
   佢哋冇 USB，只能經 ESP-NOW 橋 OTA，而條橋丟包 36–56%（實測 131 次 ping：A 47 miss、B 73 miss）
   → 建議先修鏈路或逐塊插 USB。
2. 工具 FF 預設要改（`ota.py`／`nc4.py`／`nc4_file.py`／`fps_trace.py`）。
3. 板間幀格點相位未對齊（每塊板自己開機起算 20 ms 格線）→ 仍有最多一幀的視覺相位差。

**§7.538 追加（23:2x）：effect→paint 都改成嚴格 FIFO——`eff` 由 100/s 跌到 50.31/s**

改完環之後量到 `eff_frames` 仍然係 100/s（＝paint 的 2 倍）。查落係 **effect→paint
的雙 pool handoff** 仍然「攞最新」：

- `nc_pipe_effect_copy()` 回 `s_pub_frame`（永遠最新）
- paint 之後 `nc_pipe_effect_ack(seq)`；`s_ack` 係**單調遞增** → 一個大 seq 就令
  `wait_slot()` 對**兩格**都成立 → effect 即刻再寫兩格 → 舊那格永遠冇畫過（`drops` 仍 0）

**改動**
- [`nc_px_effect_task.c`](../../firmware/components/tasks/pixel_effect_task/nc_px_effect_task.c)：
  每個 slot 記 `plan_gen`／`t_pub_us`／`naprog`；新增
  `nc_pipe_effect_copy_next(out, after_seq)`（回 seq 最細且 > after_seq、且 plan 對得上的那一格）
- [`nc_px_paint_task.c`](../../firmware/components/tasks/pixel_paint_task/nc_px_paint_task.c)：
  `nc_pipe_effect_copy()` → `copy_next(&s_eff_frame, s_last_eff_seq)`
- 一樣**冇時間參與**：純 ack ＋緩衝。

**驗證（master OTA `app 52c60349`，20 s 窗口）**

| 計數 | 上一版（只有環 FIFO） | **現在（兩段都 FIFO）** |
|---|---|---|
| `eff_frames` | 100.6 /s | **50.31 /s** |
| `pair.n`（paint 消化） | 50.0 /s | 50.01 /s |
| `puts` | 50.0 /s | 50.01 /s |
| `render_frames`（送燈） | 50.1 /s | 50.06 /s |
| `drops` | 0 | **0** |
| `full`（環滿重試） | 949 /s | 998 /s |
| `lat` | 19.37 ms | **39.16 ms**（max 42.87） |
| `frame_us` | 20,004 µs（49.99 fps） | 20,002 µs（**50.00 fps**） |

→ **produce = consume = 入環 = 送燈 = 50/s**，冇任何一格被覆寫；代價係延遲由 19 ms
升到 39 ms（≈2 幀，有界，因為 effect pool 2 格＋環 3 格）。

---

<a id="7-539"></a>

### 7.539 2026-12-01 23:4x（sync 5 段效果修：彩虹唔再白燈、呼吸由 0 起 0 收、一段 1 秒）

**用家指出**：彩虹效果顯示白燈；RGB 段落過渡太硬。

**根因（`math_now` 的數學）**
`value = (sin_lin(phi4 + step_phase·g) · l_max) >> 12`，而 `sin_lin()` 回 **0..4095（+2048 偏置）**：

- 彩虹三個 channel 原本 **phi 全部 0** → R=G=B → **白/灰**
- 呼吸原本 phi=0 → 段落交界（g 回 0）時值 = **2048·l_max>>12 ≈ 半光** → 換段就係**半光硬跳**
- `maxF=150` 係舊假設「effect 自由跑 150 fps」；FIFO 之後 effect = 50/s → 一段變 **3 秒**

**改法（純資產，冇改 code）**
| 檔案 | 改動 |
|---|---|
| `data/pixel/effects/sync_effects.json` | 呼吸 `phi=3072`（0 起 0 收）；彩虹 R/G/B `phi=3072／341／1706`（相差 1365 = 120°）→ 真正色輪；`F=10`、`end_Time=50`（50 幀一圈） |
| `data/pixel/modes/sync_*.json`（5 個） | `maxF: 150 → 50`（50 fps ⇒ 1 秒一段，5 段循環 5 秒） |

彩虹模擬（50 幀一圈、l_max 384）：`g=0 (0,287,288)` → `g=16 (273,301,0)` → `g=25 (383,96,95)` → `g=41 (110,81,383)`，即色輪轉動，唔再三個一齊。
呼吸：`g=0 → 0`、`g=49 → 1`（由黑起、黑收）。

**上機**：6 個檔已 `nc4_file.py put` 上 master `/pixel/...`，`0xF06F RELOAD` → 回 `{"ok":1,"queued":"reload"}`。
log 證實：`auto_play：sync_breath_b → sync_rainbow（每 50 幀）`、換場間隔 ~1 s、`plan gen：3 條值流（60 值）`（彩虹）、`prebuild present=9 failed=0`。

**未做**：Slave A／B 未有同一個 FIFO 映像，亦未上這 6 個資產檔（要逐個 put 去 `/pixel/...`）。

---

<a id="7-540"></a>

### 7.540 2026-12-02 00:1x（踩過嘅大坑：espnow lab 映像一定要 `--tests`；三塊已統一 `0628f065`）

**症狀**：三塊板刷完新映像之後，`identify` 只回一塊、`net` 只剩 `usb0`＋`nctx`、
boot log 見 `nc4: [usb0] 轉寄 → ESPNOW 失敗：ESP_ERR_NOT_FOUND`。

**根因**：**ESP-NOW link 係 lab `test_action` 開機時建立／register**（`system.json` 只放同名
佔位 link）。我 build 時冇加 `--tests` → `NC_ENABLE_TESTS=OFF` → 冇 test_action →
**冇 ESPNOW link**，板變「聾」，連 ESP-NOW OTA／轉寄都做唔到。

**正確指令**（三個 lab 專案都一樣）：
```bash
IDF_PATH=$HOME/esp/esp-idf python3 make.py build ESP32-S3-SuperMini \
    --project ESP32-S3-SuperMini-16lane-espnow --tests
```
- 有 tests：映像 **1.4 MB**（0x166220）、`caps=espnow`、`identify` 正常
- 冇 tests：映像 1.3 MB（0x146b30）、**冇 ESPNOW**（要插 USB 救返）

**後果同代價**：三塊板都要插一次 USB 重刷（因為聾咗就冇得經無線救）。
**現況**：master／A／B 三塊全部 `app 0628f065`（測試映像）＋同一個 `registry.json`
（`auto_play=false`、開機 `sync_breath_r`），逐塊驗過 `mode=sync_breath_r`、`caps=espnow`。

**教訓**：`modules/lab/*` 嘅 ESP-NOW／wirediag／0xF027 全部靠 tests；改 lab 映像之前
先確認 `--tests`，否則「刷完就見唔到」。

---

<a id="7-541"></a>

### 7.541 2026-12-02 00:50 基線（輕載、5 段循環）——三機相位差 4.5–9 ms

**台面**：三塊板同時在線（master `0x0001`＋A `0x0011`＋B `0x0012`，全部 `app 0628f065`，
測試映像、嚴格 FIFO、同一份 registry 5 段循環）。

**相位量測（`skew.py --dry-run`，8 樣本 × 15 s）**

| 板 | 起播差 | 漂移 | 殘差 sd | n |
|---|---|---|---|---|
| A `0x0011` | +9.0 → +7.0 ms | −1.34 ms/min（−22.3 ppm） | 0.74 ms | 5/8 |
| B `0x0012` | +4.5 → +7.3 ms | −0.53 ms/min（−8.8 ppm） | 2.24 ms | 8/8 |

→ 板間差 **4.5–9 ms**，2 分鐘內冇跳變；A 有 3 次冇回覆（鏈路較弱）。

**單次廣播測試（`/schedule.json` 只 1 筆，`repeat:0`）**
開機 +5 s 一次 `MODE_SET id=23 delay=0`（FF）：
- master、B 都收到（B 錨點同 master 差 +5~8 ms，而且 B 比 master 早開機 530 s 仍然跟到）
- **A 冇收到**（錨點停在 430 s 前）→ A 的射頻鏈路就係「丟失步驟」的來源

log 證實：`MODE_SET：id=23 delay=0 ms（start=6037 ms）` ＋ `排程完成（1 cycle、共 1 筆、sent=1 drops=0）`。

**待做（已排程）**：03:00 輕載再量 → 切換壓力模式（16 lane × 600 px × 4 = 9,600 px）→ 06:00 壓力下再量並對比。


---

<a id="7-542"></a>

### 7.542 2026-12-02 03:10 輕載兩小時後的相位（漂移 9–16 ppm，距起播已 38–106 ms）

**台面**：三塊板由 00:50 起冇再重啟（`up_s` 一致 8,263 s），全部 `app 0628f065`、5 段循環、
開機時只有**一次** FF `MODE_SET`（`/schedule.json` 單筆、`sent=1`）。

**相位（`skew.py --dry-run`，40 樣本 × 15 s，10 分鐘）**

| 板 | 起播差 | 漂移 | 殘差 sd | 回覆 |
|---|---|---|---|---|
| A `0x0011` | **+37.9 → +39.8 ms** | +0.54 ms/min（**+9.0 ppm**） | 1.87 ms | 40/40 |
| B `0x0012` | **+99.3 → +105.8 ms** | +0.94 ms/min（**+15.6 ppm**） | 1.56 ms | 40/40 |

**同 00:50 基線（A +9 ms／B +4.5 ms）比較**：2 小時後變成 +38／+106 ms。
以 9–15.6 ppm 換算，2 小時 = +65／+112 ms —— **同量到嘅數一致**。
即係：**冇再同步嘅情況下，板間相位會以每小時約 30–55 ms 累積**（＝每分鐘 0.5–0.9 ms），
一個小時就等於 1 秒段落的 3–6%。所以「一次廣播之後就唔再理」係唔可行的，必須定期再同步。

**丟包（`ping.py`，50 ms 密集輪詢、98 次／板）**

| 板 | miss | RTT p50 | 最長斷線 |
|---|---|---|---|
| master | 0/98 | 8.2 ms | 0.84 s |
| A | **98/98** | — | — |
| B | 37/98（38%） | 9.7 ms | 2.14 s |

⚠️ A 在 15 秒間隔的量測是 **40/40 全中**，但 50 ms 密集輪詢就 **0/98** →
A 的鏈路「低速率可用、高速率崩潰」。所以量測一律用 `skew.py`（1 次/15 s），唔好密集 poll。

**下一步**：切換壓力模式（16 lane × 600 px × 4）；I80 用 `3,4,5,6,48,7,8,9,10,11,12,13,14,15,16,17`（**避開 IO1／IO2**）。

**03:20 壓力模式（16 lane × 600 px × 4 = 9,600 px）起唔到，已還原**

上傳 `/config/hardware.json`（I80 data = 3,4,5,6,48,7,8,9,10,11,12,13,14,15,16,17，**冇 IO1／IO2**）
同 `/config/driver.json`（16 lane × 600 px）→ 三塊 reboot 後：

- `0xF079`：**`px=0`、`ring_b=0`、`canvas_b=0`、`jobs=0`、`mode=""`、`lanes=[]`**
- log：`px_paint: MODE_SET：mode id=23 唔存在（先 0x3101 MODE_LIST_QUERY）`
- `0x3101 MODE_LIST_QUERY`：空
- `free_int` 只有 **53 KB**（PSRAM 1.8 MB 冇用）

→ 即係 **pixel 內容層完全冇起**（連 mode 表都係空），唔係「跑得慢」而係 init 直接失敗。
最可能係 16 lane × 600 px 嘅 I80 波形／DMA 緩衝要 internal RAM，53 KB 唔夠。

**已還原**三塊板原配置（533 B hardware／847 B driver，備份在 `/tmp/stress_backup_*`）：
reboot 後 master `px=1`、`lanes=1`、`frame_us=20008`、`mode=sync_breath_g` 正常循環。

**下一步（06:00 再試）**：由細到大搵「起得到」嘅上限（例如 16×300、8×600、1×9600），
搵到之後在該負載下量同步，並報告邊個配置開始失敗、失敗徵狀（px=0／mode 表空）。

---

<a id="7-543"></a>

### 7.543 2026-12-02 06:00–08:10 負載上限實測：2,400 px 滿速、4,800 px 起得到但 0 幀、9,600 px 起唔到

**負載階梯（master，每次上傳 `hardware.json`＋`driver.json` 再 reboot，讀 `0xF079`／`0xF071`）**

| 配置 | 總 px | `px` | `frame_us` | `free_int` | lanes | 結果 |
|---|---|---|---|---|---|---|
| 16×150 | 2,400 | 2400 | 20,012 | 7.4 KB | (16,2400) | ✅ **eff 50.7/s、puts 49.6/s、render 49.6/s、starved 0.5/s、lat 38 ms** |
| 16×300 | 4,800 | 4800 | 20,000 | 4.1 KB | (16,4800) | ⚠️ 起得到但 **eff/pair/puts/render 全部 0/s**、starved **50/s** |
| 8×600 | 4,800 | 4800 | 0 | 2.9 KB | [] | ❌ lane 綁唔到 |
| 1×9600 | 9,600 | 0 | 0 | 53 KB | [] | ❌ content layer 完全冇起 |
| 16×600 | 9,600 | 0 | 0 | 53 KB | [] | ❌ 同上（`0x3101` mode 表空） |

**判讀**
1. **9,600 px 呢個 build／板做唔到**：唔係慢，係 init 直接失敗（px=0、mode 表空）。
2. **4,800 px 係「假成功」**：plan 建得出、px 報 4800，但效果層／paint **一幀都冇出**（starved = 50/s，等於每個 20 ms 週期都冇新鮮格），畫面實際全黑。
3. **2,400 px 係真正可用上限**：50 fps 滿速、effect→pair→環→render 全部一一對應。
4. 同樣 4,800 px，**16×300 起得到、8×600 起唔到** → 限制似係每 lane 的波形／緩衝形狀，唔止總 px。

**同步量測在 16×300 下做唔到**：master 回 `id=0 el=0`（內容層冇運行），A／B 大量冇回覆，`skew.py` 得出 −322,982 ms 的垃圾數字 → 該負載本身唔成立，唔可以當同步數據。

**恢復過程踩到的坑（重要）**
16×300 令三塊板 internal RAM 只剩 ~4 KB，之後**任何 `put` 都 `err_write_fail`**；
而 `FILE .tmp／.bak` 殘留（bug #16）會令同一路徑永遠寫唔入。清掉四個殘留檔之後即刻寫得入。
即係**低 RAM 之下，`err_write_fail` 可能係殘留檔造成，唔一定係 RAM 唔夠**——先刪 `.tmp`／`.bak` 再試。

**已還原**：三塊板 `hardware.json` 533 B／`driver.json` 847 B（備份 `/tmp/stress_backup_*`），
reboot 後 master `px=1`、`free_int 52 KB`、`mode=sync_breath_r` 正常循環。

---

<a id="7-544"></a>

### 7.544 2026-12-02 10:5x **16×600 真正通了**：根因係 `i80.prd` 環留在 internal——`RING_PSRAM=y` 之後 9,600 px 得

**根因（§7.543 的「起唔到／0 幀」唔係速度問題，係記憶體政策問題）**

`i80.prd` 環 = `slots(3) × align64(64 + px×4)` = **12 B/px + 192 B**。呢個 build 冇開
`CONFIG_NETCORE_PIXEL_RING_PSRAM`，所以 `px_declare()`（`nc_render_task.c:988`）一律報
`NC_PLAN_INTERNAL`。而 S3 的 internal 預算（`status mem` → `plan.avail.int`）只有 **77,824 B**：
靜態 `.bss` 141,472 + `.data` 48,359 = 189,831 B 已先食咗，之後 7 條任務 stack 仲要 **27.5 KB**
（decode0 5,120、schedule/hw_gpio/push 3,072、encode/paint/effect 4,096）。

| 配置 | 總 px | 環 | 環佔 internal 預算 | 結果（實測） |
|---|---|---|---|---|
| 1×1 | 1 | 384 B | 0.5% | ✅ 7/7 loop、50 fps、`free_int` 39,871 |
| 16×150 | 2,400 | 28,992 B | 37% | ✅ 7/7 loop、50 fps、`free_int` 7,431 |
| 16×250 | 4,000 | 48,064 B | 62% | ⚠️ 6/7 loop（paint 起唔到）、**0 幀**、`free_int` 2,779 |
| 16×300 | 4,800 | 57,792 B | 74% | ❌ 3–5/7 loop、0 幀 |
| 16×600 | 9,600 | 115,392 B | **148%** | ❌ plan `ok:false`，render 從未啟動 |

**關鍵**：`xTaskCreate` 對 paint／effect／encode／push 逐條 NO_MEM → 環有得寫、但**冇人畫、冇人編碼**
→ `0xF079` 的 `render.started:1` 係騙人（push 迴圈死了），畫面全黑，同步量測收到 `id=0 el=0`。
呢個 bug 之前一直被誤判成「lane 波形／每 lane 形狀」問題（§7.543 判讀 4）——真正係環太大。

**之前「測試成功」的錯覺**：那些成功的同步數據全部係 **px=1**（§7.541／7.542 的 A +9→+7.3 ms、
B +4.5→+7.3 ms），同 16×150；9,600 px 只在 Show9600／Show2400 兩個 project 跑過，
而它們**本來就有** `CONFIG_NETCORE_PIXEL_RING_PSRAM=y`——所以「之前得、而家唔得」係 project 差異。

**修正（已固定，唔會再重新推一次）**

1. `ports/project/S3/ESP32-S3-SuperMini-16lane-espnow/sdkconfig.defaults`
   與 `ports/project/S3/ESP32-S3-SuperMini-16lane/sdkconfig.defaults` 都加
   `CONFIG_NETCORE_PIXEL_RING_PSRAM=y`（附推導註解）。
2. `tools/ncbuild/doctor.py` 新增 `pixel 環` 檢查（第 9b 項）：由 sdkconfig 算
   `slots × align64(64 + LEDS×LANES×4)`，S3 build 超過 32 KB 又冇開 RING_PSRAM → **FAIL**、
   24–32 KB → WARN。之後任何人撞到同一個坑，`make.py build`／`doctor` 會即刻講，
   唔需要再由 px 階梯重推。
3. 映像：`ede5006c-dirty`＋`--tests`，1,467,056 B（+528 B）。

**16×600 實測（master，COM15，`0xF079`／`status rt`／`status mem`）**

| 項目 | 值 |
|---|---|
| 環 | `i80.prd` `cls=psram` 115,392 B（`plan.ok:true`、`fail:0`） |
| 留在 internal 的 | 只有 `nc4.usb.rx` 4,128 B（`plan.bytes.int` 4,128） |
| 開機 | `tm: loop 啟動：7 個`、`boot[B11]` 後「內部 36,091 B｜PSRAM 1,243,592 B」 |
| lanes | `(be:i80, lanes:16, width:16, px:9600, ring:i80.prd)` |
| 幀 | `render_frames` 1,200→1,700（10.4 s/177 幀 = **17.1 fps**）、`fresh`＝frames、**`skipped 0`／`fail 0`／`drop 0`** |
| 時間 | `frame_us` 20,026、`enc_us` 12,015、`tx_us` 877 |
| 記憶體 | `free_int` 36,235、`free_ps` 814,196 |
| 幀率限制 | paint 每幀 32–46 ms（flat 57,600 B）＋ encode 12 ms → **17 fps 上限**，`starved` 係環未有新格（正常輪詢），唔係錯誤 |

即係：**pipeline 完全成立（畫→環→編碼→推→16 lane DMA），只係 9,600 px 之下 paint 追唔上 50 fps**。
`ncm` 的 `plugin_v2_lab 超支 20–36 ms（strike 1–3/3）` 係另一件事（WASM 插件在 9,600 px 的預算），要另開。

**同時修正一個長期誤解（重要，會再踩）**

裝置檔案路徑係 **store-relative**：`/config/hardware.json`、`/config/driver.json`、
`/cache/state.ncst`。寫成 `/data/config/...` 會 `err_write_fail`（而 `get` 回 0 B），
而 `delete` **無論有冇刪到都回 `OK`**——之前以為「已刪 state.ncst」其實係刪空氣。
本輪：`/cache/state.ncst`（135 B）先真係存在，刪掉＋上傳兩個 config 之後 16×600 才生效。
`claim`（`STATUS_SET file_mode=1`）在 `mode=app` 下會 `switch failed`，但**寫入唔需要 claim**，照 `put` 即可。

**重現指令（照抄就係已驗證的 16×600 基線；配置檔已入 repo：`modules/lab/sync_lab/config/`）**

```bash
# 建置（Windows 側一定要用 WSL：cmake 的 compiler probe 需要 named pipe，Windows sandbox 會卡死）
wsl.exe -e bash -lc 'cd /mnt/c/<repo> && IDF_PATH=/home/user/esp/esp-idf \
  python3 make.py build ESP32-S3-SuperMini --project ESP32-S3-SuperMini-16lane-espnow --tests --no-doctor'
# 燒錄＋上配置（Windows 側）
python tools/ota.py --port COM15 --addr 0x0001 artifacts/ESP32-S3-SuperMini__ESP32-S3-SuperMini-16lane-espnow.bin
python tools/nc4_file.py --port COM15 --addr 0x0001 put modules/lab/sync_lab/config/hardware-i80-16x600.json /config/hardware.json
python tools/nc4_file.py --port COM15 --addr 0x0001 put modules/lab/sync_lab/config/driver-16x600.json      /config/driver.json
python tools/nc4_file.py --port COM15 --addr 0x0001 delete /cache/state.ncst
python artifacts/_invest/reboot_capture.py --port COM15 --addr 0x0001 --seconds 32
```

驗收門檻（唔好靠「有燈」）：`tm: loop 啟動：7 個`、`plan.bytes.int` 只剩幾 KB、
`0xF079` 的 `lanes=(16,16,9600)`、`render_frames` 持續升、`fail/drop/skipped` 全 0。
細節同「`starved` 一直升係正常」寫在 `modules/lab/sync_lab/README.md`。

**下一步**：同步量測（`modules/lab/sync_lab/skew.py`）要在**兩塊以上**都跑這顆映像＋16×600 才有意義；
A（`0x0011`）目前只答小幀（大幀冇回覆），要先用 1 sample/15 s 的節奏確認它是否同版本，
或者改用有線的 B 板。

<a id="7-545"></a>

### 7.545　`fs_format` 之後 16×600 起唔到：encode／render 任務唔啟動（環寫滿 3 格就停）

**症狀**（`ede5006c-dirty`、`0x0001`、抹碟後）：
`0xF079` 報 `px=9600`、`ring_b=115200`、`canvas_b=38400`，`status mem` 的
`plan.ok=true / fail=0`、`i80.prd` 115,392 B 落 PSRAM；但
`0xF071` 係 `fill=3, puts=3, drops=0`、`render_frames=0`、`enc_us=0`、`lanes=[]`。
即係：**paint 有做嘢（寫滿 3 格環），但 encode／render 從來冇啟動**，所以一條都出唔到。

開機日誌（只得 751 ms 之後那截，之前嘅被 USB 重新列舉食掉）明確講：

```
0 W (750) tm: [render] 未啟動（start_err=0, level=4 aff=0,1）
0 W (750) tm: [pixel_encode_task] 未啟動（start_err=0, level=4 aff=0,1）
0 W (751) tm: [pixel_paint_task] 未啟動（start_err=0, level=4 aff=0,1）
0 W (751) tm: [pixel_effect_task] 未啟動（start_err=0, level=4 aff=1,0）
0 I (751) tm: loop 啟動：2 個
```

`start_err=0` = 冇報錯，即係 `nc_task_start_all()` 根本冇叫過 `start_slot()`
（`slot_will_run()` 睇 `cfg_level>=0` 同 `cfg_aff != (0,0)`，兩個都過），
或者叫過但 `started` 冇置。**呢個要喺 code 度查，唔係調 config 調得到。**

**同時釐清咗三件一直搞錯嘅事**（都係實測）：

1. ~~**16×600 嘅 driver.json 係「一條線 9,600 px」，唔係 16 條線。**~~
   **⚠️ 這條係錯的，2026-12-02 已推翻，見 §7.546 A。** 正確係 **16 個 list item**
   （`bus.index` 0..15、`px=600`）；寫成一個 item `px=9600` 會令 DMA 槽變
   1,382,800 B × 3 槽 > 2 MB PSRAM → i80 裝唔起 → render `on_start` 回 ESP_FAIL。
   當時見到「`px=600`」是因為**改完冇真 reboot**（下一條就是這個陷阱）。
2. **`/config/driver.json` 一定要真 reboot 才生效，而且開機到有畫面要 30–45 秒。**
   用「開埠→等 3 秒→問」會問到上一個 config 的答案（我先前就是這樣誤判 px=0／px=600）。
   `tm` 那行「未啟動」其實是開機中途，`nc_task_start_all()` 之後才會真的起。
3. **「冇回覆」不等於板壞。** Windows 開 COM 埠會把 DTR/RTS 一齊拉高，這塊板 RTS→EN，
   開埠一刻會重設；`tools/nc4_file.py` 原本等 0.6 s 就送指令，正好掉進重設窗口。
   已改成 `SETTLE_S = 2.5`（`tools/nc4_file.py`）。另外抹碟後 cID 會變回 MAC 尾四位
   （`0x5960`），要用新地址問，否則一樣「冇回覆」。

**下一步**：`render`／`pixel_encode_task` 唔啟動要由 code 查（`nc_task.c` 的
`nc_task_start_all` / `start_slot` 對 `stage_px` 依賴 config 的次序），
或者干脆用 `CONFIG_NETCORE_PIXEL_LEDS=9600` 重建一次做對照 —— 若對照組行得通，
就證明係「driver 安裝時用 build-time px、ring 用 runtime px」這個次序問題。

<a id="7-546"></a>

### 7.546　16×600 的真正根因（§7.545 第 1 點係錯的）＋ paint 24.8 ms → 5.3 ms ＋ cache 食光 FAT

#### A. 根因：`driver.json` 要 **16 個 list item**，唔係「一條 9,600 px」

`apply_led_ws2812()`（`nc_cfg_load.c:1607`）的 schema 係「**一個 list item = 一條實體 data line**」：
`l->lanes = item 數`、`l->line_px[i] = 該 item 的 px`、`l->px = max(line_px)`。
render 側：`stage_px()` 在 i80 ＋ `n_line>0` 時用 **Σ line_px** 當環的 px（9,600），
`setup_backends()` 用 **max(line_px)** 當 codec／DMA 一格的 px（600）。

寫成一個 item、`px=9600` 時：`lanes=1`、`line_px[0]=9600` →
DMA 槽 = 9600 × 24 bit × 3 cell × 2 B = **1,382,800 B**，3 槽 4.1 MB > 2 MB PSRAM：

```
I (704) i80_out: 預算：px=9600 lanes=1 bus=16-bit → DMA 槽 1382800 B × 0（internal）
E (800) drv_i80: DMA 槽 1（1382800 B）配置失敗
E (800) i80_out: I80 driver 安裝失敗
E (801) px_out: i80 後端建立失敗（腳位被佔用或沒開）→ 這道 lane 停用
E (801) tm: [render] on_start 失敗 ESP_FAIL
```

症狀因此係「`px=9600` 查得到、環 115,392 B 也配得到，但 `render_frames=0`、`lanes=[]`、
`tm: [render] 未啟動（start_err=-1）`」——`-1` 就是這條路徑，唔係 `start_all` 冇行。

改回 16 × 600（`modules/lab/sync_lab/config/driver-16x600.json`）之後：

```
I (2069) drv_i80: I80 直驅就緒：16 lane、16-bit、pclk 2500000 Hz、一筆 86800 B（17360 µs）、3 槽
I (2088) px_out: 輸出層就緒：1 道 lane（frame_interval_ms=20）；lane0 = i80（環 i80.prd）
```

（同時修了這條 log 的公式：以前除少 `bus_width/8`，16-bit bus 會報兩倍 34,720 µs。）

#### B. paint：`pair` 24,849 → 5,348 µs（`clear` 5,113 → 7 µs）

1. **環格重用唔使再 memset。** 以前 `needs_clear()` 見 write=r/g/b/w 就清，
   但單通道 write 其實只寫一個 byte（其餘 3 個靠 memset 蓋）。現在 R/G/B/W 四個 case
   都明確把其餘通道寫 0（`nc_px_layout.c` 兩條路徑），`needs_clear()` 只保留
   「flat 表覆蓋唔晒」一種情況。9,600 px 一格的 memset 實測 **5,113 µs**（PSRAM 7.5 MB/s）。
2. **apply 唔再冷讀 57,600 B 的 flat 表。** flat 表 6 B/px，9,600 px ＝ 57,600 B 在 PSRAM，
   每幀冷讀比「寫 38,400 B 環格」本身還貴。現在 `nruns ≤ 64` 直接走 run 迴圈
   （呼吸／純色／彩虹的 layout 都只 1–3 個 run）。實測 apply 19,703 → 5,319 µs。
3. **自檢**：`0xF07F` 多了 `path_diff`（flat 路徑 vs run 路徑逐 byte 比較，由 0xAA 底開始）。

#### C. cache 把 data 分區食光 → 所有寫入都 `err_write_fail`

```
I (6804) px_paint: 開機預建組合表：候選 9／上限 9、已有 5、新建 1、太大 0、失敗 3
        （5927 ms、cache 預算 0 KB、現在 9 檔／715484 B、累計刪 0）
```

`f_getfree` 報 `free = 0`（896 KB 分區）→ `nc4_file put` 一律 `err_write_fail`，
連 `/config/tasks.json` 都寫唔入。原因兩個：

- `CONFIG_NETCORE_PIXEL_LAYOUT_CACHE_FILE_KB=0`（不限）＋ `..._CACHE_KB=0`（不限）。
  「真正上限係 FAT free」在**逐像素 layout** 面前係災難：`sync_rainbow` 3 個 entry
  寫 9,600 px 變成 **28,800 runs**（16 B/run）＝ 一張 cache 就 460 KB。
- 一次 cache 寫入實測 **363,024 µs**（363 ms，80 B 的檔都一樣：FAT＋WL 要抹 4 KB sector，
  抹寫期間 cache 停用），而它卡在 paint loop → **每次換場掉 ~18 幀**。

修法（`nc_px_paint_task.c`）：

- 單張上限：Kconfig 0 → **預設 32 KB**（大表唔存，重建 40 ms 級，比寫檔 363 ms 便宜）。
- 總預算：Kconfig 0 → **動態** ＝ `FAT 剩餘 ＋ 現有 cache − 96 KB 保留量`，
  唔夠就按 mtime 刪最舊。
- **runtime 預建唔寫 cache**（只有開機的 `cache_prebuild_missing()` 寫）。
- `prebuild` 的 `failed` 拆成 `f_map / f_build / f_save` 並逐個 mode 記 log。

#### D. 現在量到（16×600、真內容 `/pixel`、`frame_interval_ms=20`）

| 項目 | 值 |
|---|---|
| `pair`（paint） | 5,348 µs（clear 7 ＋ apply 5,319） |
| `encode` | 11,066 µs（讀環 38.4 KB、寫 DMA 槽 86.8 KB） |
| `tx` | 864 µs |
| DMA 線路時間 | 17,360 µs（600 px × 24 bit × 1.2 µs） |
| tick | 20,000 µs（50 Hz） |
| 實際 | **43.5–44.3 fps**（呼吸類）、**~37 fps**（`sync_rainbow`，28,800 runs） |
| 記憶體 | ring 115,392｜canvas 38,400｜flat 57,600（rainbow 172,800）｜free_ps 1.57 MB |

**量測協定**：`starved` 由開機起累積，而開機預建有 5.9 s 冇幀 → 直接讀會誤判。
用 `artifacts/_invest/multi_probe.py --reset-wait 25`（先 `0xF081:01`＋`0xF075` reset，再量 25 s）。

#### E. 未做（下一步）

1. **逐像素 run 壓縮**：rainbow 28,800 runs ↔ 1 個 stride run。要動 layout builder／
   apply／cache 格式三處，係下一個結構性工作。
2. **50 fps 要 encode ≤ 10 ms**：DMA 17.36 ms ＋ tick 20 ms 只剩 2.6 ms 餘裕，
   呼吸類已經 44 fps；要穩定 50 就必須減 encode 的 PSRAM 流量（環改 3 B/px 或
   直接 encode 入環）。
3. 開機預建 5.9 s（`built 1 / failed 3` 的逐個原因已加 log，下次開機可以對）。

<a id="7-547"></a>

### 7.547　2026-12-02 14:4x（16×600 第二輪）成本 = **cache line 數**，唔係 byte 數；starve 拆三個原因 → 生產者才是瓶頸

#### A. `0xF083` WRITEBENCH：同一個槽，寫 1/3 同寫全部一樣貴

Image `918e5134…`（20 ms tick、`sync_rainbow`）。`bench_once` 5 次取最小：

| 目標 | 大小 | 測項 | 時間 | 換算 |
|---|---|---|---|---|
| DMA 槽（PSRAM） | 86,800 B | `memset`（全寫） | 6,957 µs | 12.5 MB/s |
| 同上 | 86,800 B | `b8` / `u16` / `u32` | 5,994 µs | 14.5 MB/s |
| 同上 | 86,800 B | `mask`（每 3 個 word 寫 1 個 ＝ 28,800 B） | **5,994 µs** | 同上面一樣 |
| canvas（PSRAM） | 38,400 B | `memset` | 1,963 µs | 19.6 MB/s |
| canvas（PSRAM） | 38,400 B | `read16` | 1,004 µs | 38 MB/s |

**寫 28,800 B 同寫 86,800 B 一樣時間** → 成本唔係 byte 數，係「摸到幾多條 32 B cache line」：
槽 86,800 B ＝ 2,712 條線 → **2.2 µs／線**（fill ＋ writeback 各一次 PSRAM 交易）；
canvas 讀 1,200 條線 → 0.85 µs／線。所以「只寫 mask word」這個優化（`seg_mask`）
**省唔到時間**，只省 data cache 壓力；真要快，就係要少摸線（＝槽搬去 internal RAM）。

#### B. starve 拆成三個原因（`0xF071` 的 `s_nonew`／`s_noslot`／`s_qfull`）

`0xF075` 之後量 25 s（image `2cceeb53`、`frame_interval_ms=16`、`sync_rainbow`）：

```
render: frames 3726  fresh 3727  starved 909  late 0
        s_nonew 909   s_noslot 0   s_qfull 0        ← 全部係「環裏冇新格」
pair:   n 1260  avg 7717 µs  max 22285        ← 25 s ÷ 1260 ＝ 50.4 幀／s
```

`s_noslot = 0` 代表**三個 DMA 槽從來冇同時在飛**——render 永遠在等 paint 出幀。
所以「DMA 追唔上」係錯覺；真正限制 fps 的是**生產者（paint）＋ encode 兩邊搶同一條 PSRAM**。

#### C. 成本對帳：一幀 ≈ 7,500 條 cache line ≈ 16.5 ms

| 每幀流量 | 線數 | 2.2 µs／線 |
|---|---|---|
| DMA 槽寫（encode） | 2,712 | 6.0 ms |
| 環寫（paint） | 1,200（fill＋writeback） | 2.6 ms |
| 環讀（encode） | 1,200 | 1.0–2.6 ms |
| flat 表讀（rainbow，172,800 B） | 5,400 | **4.5 ms** |
| **合計** | **≈ 10,500** | **≈ 20 ms** |

實測：`pair` 7,717 µs（`apply` 7,673 ＋ `clear` 9 ＋ `white` 0 ＋ `commit` 33）、
`enc_us` 12,237、`tx` 931、`frame_us` 14,143。兩條核並行做，但**搶同一條 PSRAM bus**，
所以加起來就是 20 ms 的 frame → 50 fps。WS2812 線路時間 17.36 ms 反而**唔係**瓶頸
（理論上限 57.6 fps）。

16 ms tick 的穩定度：`n` 1,564／25 s（62.6 Hz）、`avg` 16,011、`sd` 7,675、
`bad` 536（34% 的 tick 偏離目標 >20%）、`catchup` 85、`overrun` 3。
即係「tick 開得比 pipeline 快」，53% 的 tick 冇新幀可交（＝`s_nonew` 的來源）。

#### D. 分段 DMA 槽（`chunk_px`）scaffold：寫好了，但預設關閉

`nc_px_codec_pack_bus_seg_mask_range()`（只編 `[px0, px0+px_cnt)`）＋
backend 的 `chunk_px / nchunk / busy[] / nbytes[]`（`nc_i80_drv_submit_cmd(slot,-1,nbytes)`）
已經入庫；`hardware` 側 `chunk_px = 0` ＝ 整幀一筆（與舊行為等價，已用同一顆映像驗過幀數）。

**但唔可以就咁開**：`nc_render_encode_tick()` 每個 tick 只對每條 lane 做一次
`lane_encode()`，而 3 個槽 × 60 px 一塊只夠覆蓋一幀的 3/10（16×600 要 10 塊）→
DMA 會在半幀中間斷流（WS2812 latch 會令燈條閃）。要開就得先將 render loop 由
「tick 驅動」改成「DMA 完成驅動的 chunk pump」（每個 slot_done 即刻編下一塊），
呢個係下一個結構性工作，風險（半幀斷流＝看得見的閃）比現在 50 fps 的收益大。

#### E. 下一步（按實測成本排序）

1. **`sync_rainbow` 的 28,800 runs → 1 個 stride run**（最划算，≈ 5 ms）：
   一個 `write=RGB, count=9600, src=phase` 的 run 就等於「逐像素 RGB 位移」，
   `apply_runs()` 已經有 c0/c1/c2 計數器做得到。改好之後 flat 表唔再需要
   （172,800 B 冷讀消失），`apply` 7,673 → 2.6–3 ms。
2. **DMA 槽搬 internal**（≈ 6 ms）：需要 D 的 pump。
3. 環 3 B/px（≈ 0.7 ms）＋ 環讀寫同核（cache 重用）。

#### F. 2026-12-02 14:4x–14:5x 追加：tick 才是 44 fps 的原因，唔係 affinitiy

同一顆映像 `d9ae9a7d`（有 starve 三分＋chunk scaffold，`chunk_px=0` 停用），
`sync_rainbow`、`probe_delta.py` 量 25 s 增量：

| 配置 | tick | 幀率 | paint | encode | starve |
|---|---|---|---|---|---|
| `tasks` 舊版（paint 限 core0） | 16 ms | **50.3–50.6 fps** | 7.6 ms | 12.5–13.6 ms | `nonew` 298–305／25 s、`noslot 0` |
| repo 基線（paint `[0,1]`＝core1） | 16 ms | **50.9 fps** | 7.7 ms | 15.5 ms | `nonew` 592／25 s、`noslot 0` |
| 舊記錄（20 ms tick） | 20 ms | 43.5–44.3 fps | 5.3 ms | 11.1–12.0 ms | — |

結論：**之前 44 fps 主要是 20 ms tick 的量化**（50 tick/s 上限，工作超時就掉一格），
唔係 affinity。16 ms tick 下兩種 affinity 一樣（差 1%，在雜訊內）；`noslot` 全程 0，
所以「DMA 槽／三緩衝」從來不是瓶頸。50.9 vs 57.6（wire 上限）的 12% 差，
就是 encode 12–15 ms 與 DMA 爭 PSRAM 的部分 → 仍然回到 §7.547 A 的 cache line 成本。

**副作用（要記住）**：只改 `/config/system.json` 的 `frame_interval_ms` **唔會生效**——
state blob（`.bin`）在 `src_hash` 對得上時係權威，要連其他 config 一齊上傳（hash 變）才會用 JSON。
實測：上傳 13 ms 之後仍然 50.3 fps（舊 tick 照跑），要再上傳 `tasks.json` ＋ `system.json` 才換到。

<a id="7-548"></a>

### 7.548　2026-12-02 17:5x（追查「paint 由 5.3 ms 變 18.6 ms」：撤回的代價 + 兩個量法陷阱）

**真機（`app=bce658e5`、`sync_breath_b`、`fm=16`、16×600）**

| 欄位 | 值 |
|---|---|
| `pair.avg_us` | **18,644** |
| `clear.avg_us` | **4,607** |
| `apply.avg_us` | **14,012**（內含 clear → 真 apply ≈ 9.4 ms） |
| `enc_us` | 10,707–13,195 |
| `starved` | 49,775／116,366（43%，全部 `s_nonew`） |

**根因**：今天撤回「單通道 write 順手寫齊 4 個通道、唔清格」的優化（因為 `sync_rainbow` 三個
entry 疊同一 px，清零會令彩色塌成單色）。撤回後 `needs_clear()` 對 r/g/b/w 一律 true →
每幀多一次 38,400 B memset（4.6 ms），而單通道寫法由「整 32-bit word 順寫」變「隔 4 byte 寫
1 byte」→ 每條 32 B cache line 要 fill + writeback，apply 由 5,319 → 9.4 ms。
`0xF083` 佐證：DMA 槽 memset 86,800 B = 10,235 µs（8.5 MB/s）vs canvas 38,400 B = 1,965 µs，
成本係 cache line 數唔係 byte 數（同 §7.547 A 一致）。

**兩個量法陷阱**：① `pair = clear + apply + white + commit`（`nc_px_pipe_stats.c:77`）；
② `apply` 的 `a0` 取在 `ring_begin_ex()` 之前，包住 memset → `apply` 14.0 其實 = 4.6 + 9.4。

**正解（未改 code）**：清格改成「每個環格在 layout 改變之後清一次」（唔係每幀）；
無重疊 layout（每個 px 只有一個 run 覆蓋，build 時以 owner count 判定）可以寫整 32-bit word，
有重疊（rainbow）保持只寫自己 byte＋compose。預期 breath `pair` 18.6 → **5.3 ms**、
rainbow 12.3 → 7.7 ms。完整拆帳、改動位置同回家重試步驟：
[pixel-paint-cost-2026-12-02.md](../03_notes/pixel-paint-cost-2026-12-02.md)。

**順手要查**：`0xF07F` 的 `path_diff` 回 0xFFFFFFFF（自檢前置條件失敗），而佢本來就係用嚟防
「兩條 apply 路徑寫出唔同結果」的同類 bug。

---

<a id="7-549"></a>

### 7.549 2026-12-02 20:1x paint 回歸修好：18,540 → **6,692 µs**（`clear` 4,531 → 71）

**兩個真 bug（唔止「撤回優化」咁簡單）**

1. **cache 載入路徑冇計 `excl`**：`nc_px_layout_build()` 加咗 owner count，但開機多數由
   `/cache/*.ncc` 直接 load（`nc_px_layout_load()`），**唔會經 build** → `excl` 永遠 false →
   `needs_clear()` 照樣 true、單通道照樣只寫 1 byte。呢個係我第一次改完仍然見 clear 938 µs 的原因。
   修法：抽出 `layout_compute_excl()`，build 同 load 兩條路都叫。
2. **4 個 byte store vs 1 個 32-bit store**：excl 之下單通道寫齊 4 個通道，用 4 次 byte store
   仍然要 4 次 store-buffer 操作；改一次 `*(uint32_t *)o = val << (8*ch)` 之後
   apply 7,019 → **6,586 µs**、pair 7,265 → **6,692**。

**另外修好兩個量法陷阱**（§7.548 提過）：`a0` 移到 memset 之後（`apply` 唔再包住清格）；
清格改成 **per-slot × plan_gen 一次**（`s_cleared_gen[]` + 新 API `nc_px_ring_slot_of()`）。

**實測（16×600、`sync_breath_b`／`sync_rainbow`、tick 16 ms）**

| 項目 | 修前（`bce658e5`） | 修後 |
|---|---|---|
| `pair.avg_us` | **18,540**（clear 4,531 ＋ apply 13,985） | **6,692**（clear **71** ＋ apply 6,586） |
| rainbow `pair` | 12,300 | **6,785** |
| `render` 幀率 | 43.9 /s | **48.9–50.8 /s** |
| `frame_us` | 15,995 | 16,019（tick 16 ms） |

**仍未到 5.3 ms 的原因**：`0xF07F` 的單獨 bench（cache 熱）係 4,028 µs，live apply 6,586——
差額係 paint 同 encode 搶同一條 PSRAM（§7.547 C 的結論未變）。下一步仍然係
「encode 少摸 cache line」或「DMA 槽搬 internal」。

**順手記低（會再踩）**：16×600 全速之下 `ota.py` 的 BEGIN 會撞 TASK_WDT（`rst=6`）→
`BEGIN 失敗: no reply`。**先降載去 1×1（`/tmp/stress_backup_*`）→ reboot → 再 OTA**，之後才上 16×600。

---

<a id="7-550"></a>

### 7.550 2026-12-02 23:0x 彩虹 20.3 → 2.83 ms（單 entry RGB）＋effect 由 8 條收成 3 條＋cache 上限取消

**用家指正**：「RGB 其實係同一個波」＋「RGBW 四通道一次寫完係快路徑」＋「32 KB 上限冇必要」。

**A. 彩虹：3 個 entry（慢）→ 1 個 entry、`write:"rgb"`（快）**

舊版 `sync_rainbow` map 三條 entry（r/g/b 各一條 effect），apply 要掃同一組 9,600 px **三次**、
每次只寫 1 byte，仲要每幀讀 172.8 KB flat 表：

| | 舊（3 entry） | 新（1 entry RGB） |
|---|---|---|
| runs | 28,800 | **1** |
| flat 表 | 172.8 KB（每幀讀） | **0** |
| 每 px 寫入 | 3 × 1 byte | **1 × 4 byte** |
| `apply` | **20.30 ms** | **2.83 ms** |
| 值流 | 3 條獨立 | 1 條 60 值（`spacing=17` → 每值 122° → 一個 px 三通道唔同相位） |

**B. effect 由 8 條 → 3 條**：三條 breath effect 的 program 完全一樣，改成
`sync_breath` 一條，三個 mode 只改 `map[].write`（r/g/b）。剩下
`sync_breath`／`sync_dark`／`sync_rainbow_rgb`。

**C. 刪 4 個孤兒 mode**（`rainbow.json`／`rgb_breath.json`／`sync_breath.json`／`white_breath.json`）：
它們引用已刪除的 effect，亦是 `prebuild` 的 `too_big 2 / failed 1` 來源。清完之後
`prebuild = {present:5, built:0, too_big:0, failed:0}`。

**D. cache 每檔上限 32 KB → 8 MB（實務不限）**：用家定案「寧願食 FAT，也不要每次重建 40–267 ms」，
剩下唯一的護欄是動態總預算（FAT 剩 − 96 KB 保留）。FAT 現時仍剩 688 KB（80%）。

**E. flatify 改按需**（`runs > 64` 才建）：build／cache load／runtime 預建三處都改。
預建由 38 ms → **18.5 ms（miss）／3.5–7.7 ms（cache hit）**，`flat=0 B`。

**F. 預建限流（環要有空位才做）**：實測 **bad% 冇變**（4.0%）→ 證明 4% 不是預建造成。
`content_swap_next()` 本身只 0.12–0.22 ms；換場後 paint 要等 effect 發佈**新 plan 的第一幀**
（最長一個 effect 週期 ≈ 20 ms）→ render 遲一幀（30 ms）→ `nc_render_clock` 用 slack 追返（8 ms）。
**用家接受 10 ms 波動**，所以不再為此重構。

**量測（16×600、tick 20 ms、5 段循環）**：`avg 20.00 ms`、`pair 2.87 ms`、
`apply 2.83 ms`、`bad 2.9–4.0%`、50.00 fps、FAT 剩 688 KB。

<a id="7-551"></a>

### 7.551 2026-12-03 RMT 驅動落地（`drv_rmt`）＋ `drv_spi_led` 改名 `drv_spi`

**用家指正**：`drv_spi_led` 個名把「應用」寫進 driver；i80 係通用周邊，由應用決定
點用 —— SPI 同新 RMT 都要同一個形狀（driver 只知道硬體）。

**A. 改名（唔改行為）**：`driver/drv_spi_led` → `driver/drv_spi`、
`nc_spi_led_drv_*` → `nc_spi_drv_*`；新增可選 `pin_cs`／`mode`（SPI mode 0..3，
由 hardware 的 polarity／phase 推），`uninstall` 會 `spi_bus_remove_device()`
（舊版唔拆，第二次 install 會撞「bus 已初始化」）。

**B. 新 `driver/drv_rmt`（通用 RMT TX）**：IDF v6.1.1 冇 `rmt_config_t`／
`rmt_item32_t`；用 `rmt_new_tx_channel()`＋`rmt_new_bytes_encoder()`／
`rmt_new_copy_encoder()`＋`rmt_transmit()`，完成係 `on_trans_done` 回呼
（`rmt_transmit` 明文要求 payload 在 internal RAM）。對外：`set_bits(bit0,bit1,msb)`、
`submit_bytes()`／`submit_symbols()`、`slot_done()`；driver 唔知 WS2812／IR／DShot。

**C. 新 `nc_pixel_backend_rmt.c`（RMT→WS2812 應用層）**：只吃歸零碼格式
（WS2801／APA102 有時脈線，一定走 SPI）、timing（`clk_hz`／`bit_cells`／
`t0h`／`t1h`）→ 40 MHz tick（0.4／0.8 µs ＝ 16／32 tick、bit 48 tick）、每幀出
GRB／GRBW bytes、reset ≥ 80 µs。**reset 唔寫入波形**：送完保持 eot_level=0，
節拍 20 ms ≫ 50 µs；後端拒絕「上一幀未送完就排隊」（`busy_drop`）同
「距上一幀送完 < reset」（`gap_drop`）—— 排隊會令兩幀之間冇 low gap。

**D. `hardware.json` 的 `RMT.list[]` 型別化**：`{gpio, mode:tx/rx, dma}`；
`ncportgen` 生成 `.n_rmt`／`.rmt`、`nc_cfg_load.c` 的 `apply_rmt()`、state 的
`rmt0.*` override 一齊接上。wiring：SuperMini GPIO48（板載 1 顆）；Matrix／Zero 的
wiring 當時也加過，但 §7.552 已還原（要用再加，硬件事實一樣）。

**E. 成本**：`CONFIG_NETCORE_PIXEL_RMT=y` 對 Matrix image **+21,008 B**
（851,968 vs 830,960；esp_driver_rmt 本身）。600 px 一幀 ≈ 17.3 ms（50 fps 只剩
2.7 ms 餘裕）、9,600 px 288 ms → RMT 係小鏈直路，大畫面仍然 I80。
（§7.552 之後：RMT 由 **project** sdkconfig 開，board 預設唔開。）

**上板（S3-SuperMini、COM29、USJ）**：image `3f9d50d9-dirty`（app `00c23daf`）、
idf v6.1.1、驗收 project `ESP32-S3-SuperMini-RMT`（1 px、板載 GPIO48）。
- boot：`drv_rmt: RMT 就緒：pin 48、res 40000000 Hz、DMA、mem 1024 symbols、一槽 3 B、3 槽`
- `px_rmt: RMT adapter 就緒：ws2812、1 顆、一幀 3 B、0.03 ms、DMA、reset ≥ 80 µs、3 槽`
- `0x1005`：render／pixel_encode_task／pixel_paint_task／pixel_effect_task 全部
  `started=1`、loop running；環 `rmt.prd` 3 × 128 B；paint log 見到
  `layout：px=1 … 環 rmt.prd`。
- **LED 實際呼吸／每 10 秒切色（用家確認）** → bit 時序＋GRB 次序正確。
- ⚠ 未量：`0xF061` 的 `submitted`／`done`／`fail`（release 映像冇測試命令，
  要 `--tests`）；64／300／600 px 未上板（1 px 只驗波形與資料路徑）。
- 測完已推回原 image（`app=cee01446`、`fw=0.1.2`）＋還原 `/data/config`。

**順手修（pre-existing）**：`nc_i80_drv.c`（esp_lcd 版）缺
`nc_i80_drv_underrun()`，任何 `CONFIG_NETCORE_PIXEL_I80=y`＋`DIRECT=n` 的 project
一 link 就 `undefined reference`（新 project 撞到）；補回傳 0 的定義。

**操作備註**：2026-12-01 起廣播（FF）查詢預設 **DROP**，所以新版 firmware 要用
`tools/nc4.py --addr <cid>`（`ota.py` 同理）；今次 cid=0x3868。

**驗證**：host 31/31（cfgstruct 加 RMT 型別／壞 mode；portgen 加 rmt backend、
`apply_rmt`、bus 引用檢查）；Matrix／P4／SuperMini-RMT 建置 0 warnings；
`board.py check` 0 errors。

> **後續（2026-12-03）**：用家指正設定形狀，下面 §7.552 把 RMT 改回 `LED_WS2812`
> 定案並還原 board 層改動。本節的「上板」數字係 legacy `LED` 段版本（nc_led_cfg_t 一樣）。

<a id="7-552"></a>

### 7.552 2026-12-03 RMT 設定改回定案形狀（`LED_WS2812`）＋還原我改錯的設定層

**用家指正**：我在 SuperMini board driver.json 的 LED 段寫
`backend:"rmt"`／`bus:{type:"rmt",index:0}`（但 `enable:0`）、改咗三塊板的 wiring、
把 RMT 開在 board sdkconfig、又手寫 project driver.json —— 同定案唔一致：
**腳位在 hardware、driver 只引用 bus、新 project 用 `LED_WS2812` 系列**。

**A. 還原（`f75c031`）**：SuperMini／Matrix／Zero 的 wiring、SuperMini `driver.json`、
board `sdkconfig.defaults`、project `driver.json` 全部回到 `4838819` 狀態；
`git diff 4838819 -- ports` = 空（設定層同開工前 100% 一樣）。

**B. 改回定案形狀**：`LED_WS2812.list[].bus.type` 支援 **`rmt`**
（一條 channel 一條線、`list` 只可以 1 項；`i80` 行為不變）：
- runtime：`apply_led_ws2812()`（`nc_cfg_load.c`）；
- build-time：`_gen_led_ws2812()`（`ncportgen.py`）＋ `board.py` 的同一組驗證；
- 文件：[`driver-config.md`](../02_guides/driver-config.md) §1.5／C2 已改成定案形狀。

**C. 驗收 project** `ESP32-S3-SuperMini-RMT`（重新建立，唔再改 board）：
- `data/config/driver.json` = `LED_WS2812 { enable:1, list:[{bus:{type:"rmt",index:0},
  px:1, order:"GRB", d_stay:0}] }`（devices 預置，runtime seed）；
- `sdkconfig.defaults` 開 `CONFIG_NETCORE_PIXEL=y`／`_CONTENT=y`／`_RMT=y`／`_RMT_DMA=y`
  （後端由 **project** 開，唔再寫入 board）；
- `wiring.json` 只加 SuperMini 的 `RMT.list[0]`（GPIO48、tx、dma）——硬件事實。

**D. 等價性**：產出的 `nc_led_cfg_t` 同上次上板一樣（`backend=RMT`、`bus=0`、`px=1`、
`fmt=ws2812`、`n_line=0`）；image 834.0 KB（`0xd0810`）。
⚠ **未重新上板**：§7.551 的 LED 呼吸／變色係 legacy `LED` 段版本；今次只改 config 的
表達方式（parse 路徑由 `apply_dev_led` 變 `apply_led_ws2812`），有需要可以再 OTA 一次
確認（大約 2–4 分鐘＋還原）。

<a id="7-553"></a>

### 7.553 2026-12-03 RMT 的 DMA 改由應用自動決定（wiring 唔再寫 `dma`）

**用家**：GDMA 係共用池、使用時會不斷交換，唔應該喺 wiring 寫死；應用要幾多就自己攞。
（前題見 §7.552 之後的討論：I80 同 RMT 共用 S3 的 5 對 AHB GDMA，週邊通道就獨立。）

**A. 改法**：`nc_rmt_drv_cfg_t.with_dma(bool)` → `dma(int8_t)`：
`-1` 自動（預設）／`0` 強制 no-DMA／`1` 強制 DMA。

- 自動規則：`frame symbols = slot_bytes × 8`（bytes encoder 每 byte 最多 8 個 symbol）。
  ≤ 48（通道自己的 48-word RAM）→ **no-DMA**（唔佔 GDMA；1 px WS2812 = 24 symbols）；
  更大 → 向 GDMA 攞；攞唔到（池用爆／晶片唔支援）→ **明示降級** W＋no-DMA 照跑。
- wiring 範例：`{ "gpio": 48, "mode": "tx" }`（`dma` 只留 escape hatch）；
  `nc_cfg_types.dma` 改 `int8_t`、`apply_rmt` 預設 `-1`（只有明寫才 override）；
  `ncportgen` 生成 `.dma = -1`；移除 `CONFIG_NETCORE_PIXEL_RMT_DMA`。

**B. 踩到（已修）**：非 DMA 模式 IDF 用 `mem_block_symbols / 48` 做 `mem_block_num`；
Kconfig `_RMT_MEM_SYMBOLS` 預設 1024 → 22 個 block（硬件只有 4）→
`rmt_new_tx_channel` 回 `ESP_ERR_NOT_FOUND`（`drv_rmt: … dma=0` 但起唔到）。
修法：非 DMA 固定一個 block（48 symbols）。

**C. 上板**（COM29、1 px、GPIO48）：image `8d44d4e4-dirty`（app `09b9f74e`）：
- `drv_rmt: RMT 就緒：pin 48、res 40000000 Hz、no-DMA、mem 48 symbols、一槽 3 B、3 槽`
- `px_rmt: … no-DMA、reset ≥ 80 µs、3 槽`；四任務 running、環 `rmt.prd`；
- **LED 照常呼吸／變色（待用家確認）** → no-DMA 波形一樣，而且冇佔 GDMA。
- 驗證：host 31/31、`board.py check` 0 errors、image 834.2 KB（`0xd08a0`）。

<a id="7-554"></a>

### 7.554 2026-12-03（外置效果實驗：真 `.nce` 600 px 彩虹 **2.2 ms／tick**，50 fps sd 14 µs）

**目標**（next-plan §5.3）：量外置（`.nce`／WAMR）效果的真實成本，同原生對比。

**做法**：新 [`modules/effects/rainbow_effects`](../../modules/effects/rainbow_effects/)
（ABI v2，OUT region 600×RGB = 1,800 B；hue 用 16.16 定點累加、tri 內聯唔叫
function）。tests 映像（RMT project `--tests`，ncm＋WAMR）＋ runtime
`driver.json` px=600（RMT 1 lane、DMA 17.28 ms）；mode `rainbow_ext`
（`write:"rgb"`）。板上只有第一顆 LED，但 1,800 B 真的送出（第一顆的顏色會跟
彩虹走）。

**數據**（COM29、`0xF081 --reset` 20 s 窗、`.nce` live）：

| 項目 | 數值 |
|---|---|
| `.nce` tick | **2.20–2.36 ms**（520k–566k cyc @240 MHz） |
| 每 px 成本 | ≈ **1.2 µs／px**（600 px × RGB 3 B） |
| 幀 | avg 20,000 µs、**sd 14 µs**、bad 0、late 0 |
| ncm tick | 100 Hz（period 10 ms）→ 約 **22% 一個核** |
| mailbox | `pub: bytes=1800 px=1800`（publish 正常） |
| 映像 | tests **950.8 KB**（ncm+WAMR 已包；release RMT 834.2 KB） |

**踩到兩件事**：

1. **開機次序**：paint 喺 ~640 ms build layout，但 mailbox 要等 ncm 第一次 publish
   （~670 ms）才有大小 → NCE `nv=0` → `layout err=ESP_ERR_NOT_FOUND`（開機黑，
   要 0xF06D 再切一次）。修法（未做）：ncm load 完 plugin 就
   `nc_px_nce_init(OUT bytes)`，或者 paint 等 effect load 完才 build layout。
2. **預算量 wall time**：換場 build layout 會令 tick wall 47–70 ms（CPU cycles
   一樣，因為 CCOUNT 係 core free-running counter，唔係 per-task）→ 3 strikes
   會殺死完全正常的模組。今次 `NC_MOD_BUDGET_STRIKES` 3 → **8**（≈160 ms 容忍），
   模組活住；長遠應該「host 操作期間暫停預算」或者用 task-level runtime 統計。
   `status ncm` 每個模組加 `us／max_us／cyc／max_cyc` 診斷。

**未做**：AOT（L1）對比、release 收納 ncm、開機次序修正。

<a id="7-555"></a>

### 7.555 2026-12-03（`.nce` 效果參數 E1：params block ＋ mode `params` ＋ `status ncm.p`）

**範圍**（用家收窄）：只做緩衝效果（`kind=2`），算法只做 import；效果參數用返
**現有欄位**（`pixel_n`／`speed`／`reverse`／`step`／`spacing`／`offset`），
唔發明 `length`／`direction`。

**改動**

- `nc_mod_abi.h`：`NC_MOD_PARAMS_REGION_ID 0xFFFF`、`NC_MOD_PARAMS_SLOTS 16`、
  標準 slot 常數（pixel_n／speed／reverse／step／spacing／offset）。
- `nc_plugin.c/h`：`nc_plugin_params_block()`——搵 IN region（name_id 0xFFFF）、
  回 32 B u16 slots 指標。
- `nc_mod.c/h`：`nc_mod_set_param(name,key,value)`（標準 key → slot）；
  load 時寫預設；`status ncm` 每模組加 `"p":[6 個 u16]`。
- `nc_px_effect_hook.h/.c`：`nc_px_effect_set_params_hook()`。
- `nc_px_layer.h/.c`：mode JSON 頂層 `"params": { "<效果>": { "<key>": n } }`
  （最多 6 條；標準 key）。
- `nc_px_paint_task.c`：換場成功後 `apply_mode_params()` 交俾 hook。
- `nc_ncm_boot.c`：`ncm_params()`（未載入先排隊）＋ `ncm_params_replay()`。
- `modules/effects/rainbow_effects`：宣告 params IN region；讀 slot 1（speed）
  做 hue step、slot 2（reverse）反轉空間。

**真機驗證**（COM29、tests 映像 `0xee0b0`／952.2 KB、`app=80af4512`）

- mode `rainbow_ext` 帶 `"params":{"rainbow_effects":{"speed":3}}`；
  `status ncm` → `"p":[0,3,0,1,0,0]`（pixel_n=0、speed=3、reverse=0、step=1），
  `.nce` live、`bad 0`、tick **2.34 ms**、`max_us 55.6 ms`（換場 stall，strikes 0）。
- 踩到：mode parser 新分支漏咗 `:`（`nc_px_js_str_dup()` 之後要 `eat(':')`），
  第一次 `rainbow_ext.json` 解析失敗、0xF06D 回 `mode_not_found`；補返後正常。

**未做**：`nc_params()` extras schema／slot 6..15、`status fx` catalog、
`nc_param(i)` 通知、模式層 `bright`、算法 import（E2）。

<a id="7-556"></a>

### 7.556 2026-12-03（SP485／RS-485：新 project ＋ 兩塊 SuperMini 上板 20/20）

**範圍**：兩塊 SuperMini ＋ 外掛 SP485 模組（DE/RE 併成一支 EN）做 RS-485 半雙工
測試台；先量線速，再落一個 esp_Net-Core project（`ESP32-S3-SuperMini-SP485`），
兩塊板燒同一支 image 對測。

**接線（兩塊一樣）**：GPIO9 → EN（active-high，1=發送）、GPIO10 → TX（DI）、
GPIO11 → RX（RO）、UART1、8N1、`en_settle_ms=1`；A／B 雙絞線＋共用 GND。

**改動**

- `ports/project/S3/ESP32-S3-SuperMini-SP485/`：`project.json`＋`data/config/`
  （hardware／system／network／tasks／driver）＋README。
  - `UART` 寫在 **project 的 hardware.json**，唔寫落板子 `wiring.json`：GPIO9/10/11
    同 `ESP32-S3-SuperMini-16lane` 的 dummy I80 lane（D7..D15=GPIO7..15）撞，
    而且 SP485 是外掛模組（部署設定，不是板子事實）。
  - 出廠角色 Master 橋接：`usb0 → [decode0, uart0]`、`uart0 → [decode0, usb0]`。
- 建置 711.5 KB（`0xb1e20`）；host tests 全綠；`ports/presets/STATUS.md` 重新生成。

**線速（MicroPython 側、同接線、逐 byte 對 sum）**：單向 32 KB 全部 byte-perfect

| baud | 吞吐 |
|---|---|
| 115200 | 11.5 KB/s |
| 921600 | 92.2 KB/s |
| 2 Mbps | 198.6 KB/s |
| 3 Mbps | 299.7 KB/s |
| 5 Mbps | 498.0 KB/s |

app 層（每幀切 DE、1 KB 幀）反而受固定開銷限制：115200 → 10.6 KB/s、921600 → 58 KB/s、
3 Mbps → 96 KB/s（每幀 ~6 ms＝quiet 3 ms＋settle 1 ms＋尾巴 1–2 ms）。

**上板（C firmware、IDF v6.1.1、`fw=5368840`、`app=ae40bfce`）**

- A（`0x6410`）USB 接 PC、B（`0x9E9C`）Slave；`nc4.py --addr 0x9E9C status sys`
  經 RS-485 回 B 的 sys（`cid=40604`）**20/20**；RTT **10.7／13.2／17.1 ms**
  （min／median／max，188 B payload）。
- `status cfg`（666 B）經 RS-485 **24.5 ms** → 明顯快過 115200（光傳 666 B 已要 58 ms）。
- 開機 `hwcheck` 證實 claims：pin10=uart.tx、pin11=uart.rx、pin9=uart.en；
  `status net` 兩邊 `uart0 drops=0`（A frames 32／B frames 30）。

**踩到**

1. **廣播查詢被 DROP**：2026-12-01 廣播政策下 `STATUS_GET`（`0x1101`）用 `0xFFFF`
   係「唔執行、唔回」→ `nc4.py status` 一定要 `--addr <cID>`，否則以為板子沒回應。
2. **橋接會把「給自己」的 USB 幀也送上 RS-485**（轉寄在 ADDR 過濾之前）；Slave
   收到會 drop，但計數會偏高。要安靜就把 Slave 兩條 route 改 `[decode0]`。
3. **換 project 要 `fs_format`**：`/data/config/*.json` 只會在檔案不存在時 seed；
   由其他 project 轉過來會沿用舊 hardware.json（UART 未開）。
4. **S3 軟件入 download mode 會卡**：MicroPython `machine.bootloader()` 之後 USB
   仍掛住舊 TinyUSB 裝置，esptool 連不到、REPL 不答 → 要拔電、按住 BOOT 再插電
   （今次實測）。

**未做**：Slave 的乾淨 route 配置（今次用對稱橋接驗）；921600 下大幀／FILE 串流的
吞吐（今次只量 188／666 B 往返）；5 Mbps 以上的 BER 曲線。

<a id="7-557"></a>

### 7.557 2026-12-04（效果參數：runtime 只記 ID；開機目錄＋slot 遮罩 JSON 定案）

**用家問**：slot 表要唔要另外把名字記錄下來，定只記 ID 就夠？另外開機掃描完係咪
建立一份 JSON，講明有幾多個數值產生器、各自接受咩參數（效果都一樣可以有 extras）？

**定案**

1. **名唔入 runtime、唔落 config／flash**：模組二進位自述（`nc_params()`）係唯一
   來源；開機掃描時 host 建一次「名 → slot」表（RAM）；tick 內只讀 `params[slot]`。
   標準 slot 0..5 的名 firmware 內建；extras 的名→slot = 宣告次序。
2. **開機目錄（catalog）**：paint asset scan ＋ ncm load 結果合併成一份 RAM 目錄，
   唔寫檔；`status fx` 出 compact（`mask` 遮罩＋`np`），`status fx <name>` 出完整
   params（slot／key／type／min／max／def）。
3. **兩個 kind 同一份自述**：效果同數值產生器都用 `nc_params()`；generator 喺 E3
   用同一個 16-slot block（host 喺 `nc_gen_fill()` 前寫入）。

`mask`：16-bit，bit i = slot i 有意義——呢個就係「遮罩」。

**文件**：[nce-plugin-kinds.md](../03_notes/nce-plugin-kinds.md) §4.1、§14.2、§14.6；
[effect-catalog-params.md](../03_notes/effect-catalog-params.md) §9。

**未做（E1b）**：`nc_params()` extras 讀取器（host 名表、宣告次序配 slot）、
目錄建立＋`status fx`、`nc_param(i)` 通知。

<a id="7-558"></a>

### 7.558 2026-12-04（extras 自述落地：模組用 schema region 講「我食咩參數」；rainbow 加 `hue`）

**用家方向**：唔使 host 另外記名——名由 `.nce` 自己描述（效果一樣）。
今次把設計變成實作（E1b 前半）。

**機制（定案）**

- 模組喺 `nc_declare()` 宣告一個 **OUT region**：`name_id = 0xFFFE`
  （`NC_MOD_PARAMS_SCHEMA_ID`），bytes = 4 + 16 × count + 名字；
- 喺 `nc_init()`（bind 之後）寫入 `{count u16, version u16, entry[count] × 16 B}`；
  entry = `{name_off u32（region 相對）、type u8、flags u8、def u16、min u32、max u32}`；
  名 = NUL-terminated ASCII（1..15 字），entry i → slot 6+i；
- host 喺 open（init 之後）讀一次、驗證（名長／重複／標準名／def 範圍／type），
  copy 入 `nc_mod_t::pdef`（RAM）、寫 defaults；壞 schema → 模組標 bad（唔靜默）；
- runtime 仍然只讀 32 B params block 的 slot；名只喺 catalog／UI 出現。

**改動**

- `nc_mod_abi.h`：`NC_MOD_PARAMS_SCHEMA_ID 0xFFFE`、`_VER`／`_HDR`／`_ENTRY`、
  `NC_MOD_PARAMS_EXTRAS 10`；`nc_mod_param_desc_t` 改成 region 佈局
  （`name_off` = region 相對）；移除未用的 `NC_MOD_PARAMS_EXPORT "nc_params"`。
- `nc_plugin.c`：`region_by_id()` 共用查表；新增 `nc_plugin_params_schema()`。
- `nc_mod.c`：純函式 `nc_mod_params_parse()`（host 可測）＋ load 時讀 schema；
  `nc_mod_set_param()` 支援 extras（名→slot、clamp 入 min/max、W log）；
  `status ncm` 每模組加 `np`（extras 數）／`mask`（slot 遮罩）。
- `rainbow_effects.wat`：加 schema region（24 B）＋ extra `hue`（u16、0..4095、
  預設 0）；tick 內 `hue << 12` 加入 16.16 相位 → 4095 ≈ 一整圈。
- host test（mod_test）：合法自述／標準名／def 越界／u32 未支援／name_off 指入表／
  count 超限／名冇 NUL／version 錯（9 條新檢查）。
- `.nce` 523 → 677 B（payload 443 → 597 B）。

**驗證**

- host：31/31 全綠（mod_test 新增 9 條 schema 檢查）；`.nce` 677 B（payload 597 B）。
- 真機（S3 SuperMini、tests 映像 953.6 KB `0xee640`、fw `7f88a8d1`、OTA 22.8 s）：
  `status ncm` → `rainbow_effects` payload 597 B、`ok:1`、`np:1`、`mask:127`
  （6 標準 ＋ hue）、tick 2.5–2.7 ms、`bad:0`。
- mode `rainbow_ext` 加 `"hue": 1024`（連 speed=3）→ 0xF06D 套用 → `p:[0,3,0,1,0,0]`；
  hue 走 extras 名→slot 6（np/mask 已證 schema 讀到，同一個 set 路徑）。
- 真機 log 有「payload 597 B」；boot 的 extras 摘要行被 USB log 亂碼／超支 flood
  蓋掉未截到原文——next：等 nclog 起來後補印（或 `status fx` 直接出）。
- 台面：板子跑 tests 映像＋新 `.nce`，`rainbow_ext`（speed=3、hue=1024）live。

<a id="7-559"></a>

### 7.559 2026-12-04（開機目錄寫入 effects.json 的 `catalog`；示範效果 `pulse_effects`）

**用家想法**：唔另外開 API——掃描後直接改 `effects.json`，建立示範效果，順便把 key 列出來。

**做法（定案＋實作）**

- 效果器第一次 tick（paint 資產表掃完＋ncm 載入完）：目錄寫入
  `/data/pixel/effects/effects.json` 的 `"catalog"` member。
  - 只換一個 member（文字拼接）；`effects`／`_comment`／排版原封不動。
  - 內容冇變 → 唔寫檔（零 flash 磨損）；`.tmp` → rename；FatFS `f_rename`
    唔覆蓋既有檔（`FR_EXIST`）→ 收到 `EEXIST` 先 remove 再 rename（真機踩到）。
  - 資產表未就緒（0 個）每 250 ms 重試；paint 對未知 top-level member 係 skip。
- 目錄格式：`{version, n, effects:[{name, kind, ok?, keys[], params[{slot,key,type,min,max,def}]}]}`；
  標準 6 slot 由 firmware 內建，extras 接 6..。
- **示範效果**：新增 `modules/effects/pulse_effects`（`.nce`，600 px 白色脈衝帶；
  extras `freq` 1..16、`width` 1..2048），同 `rainbow_effects`（`hue`）一齊列 keys。
- `status fx` 取消（檔案就係目錄）。

**改動**

- `nc_px_catalog.{h,c}`（pixel）：`cat_build`（資產表＋自述 → JSON）＋
  `nc_px_catalog_merge`（文字掃描併入，唔用 cJSON）＋讀／寫檔（`.tmp`+rename）。
- `nc_mod.{h,c}`：`nc_mod_param_schema()`（標準 6 ＋ extras 的自述，slot 次序）。
- lab boot 接線：`cat_lookup()`／`catalog_update()`（第一次 tick 觸發）；
  test_ncm_action 加 `store` 依賴。
- `modules/effects/pulse_effects/`：WAT＋build.json；`.nce` 756 B。
- host test：新增 `catalog_test`（生成／保留原內容／冇變唔寫／換目錄／空 effects／
  壞 JSON 唔覆蓋）。

**真機（S3 SuperMini、tests 映像 958.8 KB、app `eccc97f6`）**

- `.nce` 2 個：`rainbow_effects`（np=1 mask=127）、`pulse_effects`（np=2 mask=255）；
  frames 2.3k、nce pub 2.8k、live=rainbow_effects。
- 目錄寫入成功：log `px_cat: 目錄已更新 …（5579 B）`；下載 effects.json 見到
  `"catalog"`（n=9：7 JSON＋2 .nce），每個 .nce 列 keys／params（type／min／max／def），
  原 `effects`／`_comment` 保留。
- 再開機後檔案大小／內容不變（冇變唔重寫）；paint 照跑（nce pub 遞增）。
- 已知：`.nce` 的 `px`／`pixel_n def` 暫時 0（v2 manifest 冇 px；真值由 OUT region
  大小決定）——之後可以由 OUT bytes 補。

<a id="7-560"></a>

### 7.560 2026-12-04（catalog 附示範：generator 段落／效果 entry；color 改用顏色表 ID）

**用家指正**：示範要兩個——一個「產生器」範例（program 段落帶 extras）、一個「效果」
範例（效果 entry 帶 extras）；`exKey*` 係描述用的假名。顏色應該用 **ID** 表示，
將來專門做一個顏色表格式（同 effects 一樣係 DATA）儲存，效果只存 ID；
問設計的 `{slot,key,type,min,max,def}` 夠唔夠存 → **夠**（u16 slot 存 ID）。

**改動**

- `catalog` 加 `"examples"`（純文件，唔會被載入）：
  - `generator`：`{"type":"my_gen","F":10,"l_max":384,"l_lim":0,"phi":0,
    "end_Time":160,"exKey1":123,"exKey2":123,"exKey3":123}`（段落 type = 產生器名）；
  - `effect`：`e_EXAMPLE`（id／name／pixel_n／program／color／exKey*／step…reverse）。
- `NC_MOD_PARAM_TYPE_COLOR` 由「未支援」改成 **支援**：值 = 顏色表 ID（u16）、單 slot；
  `nc_mod_params_parse` 收、catalog `type` 字串 = `"color"`；`u32` 仍未支援（兩個 slot）。
- 文件：nce-plugin-kinds §4.1／§14、effect-catalog-params §9.1；host test catalog_test
  加示範檢查、mod_test 加 color 收取檢查。

**未做**：顏色表格式（DATA，一個檔多色）＋ UI 顏色選擇器；效果 tick 用 ID 查色。

<a id="7-561"></a>

### 7.561 2026-12-04（params block v2：slot 數可變（u8 count，最多 255）＋字典表）

**用家補充**（原本混合了兩件事）：① 儲存方法 = slot（位置／次序）；② 用戶看的
JSON 係 key（名）、本身**冇次序** → 所以另存一份**字典表記錄次序**（catalog 的
`keys` 陣列，次序 = slot 次序；載入時名 → slot）；③ slot 長度「加一個 8-bit
記錄就夠」——255 非常充足（固定長度若更簡單就固定；實作揀可變＋u8 count）。

**實作（params block v2 佈局）**

- `+0 count u8、+1 version u8、+2 slot[count] u16`；region bytes = 2 + 2×count
  （module 宣告；count 由 host 按 schema 寫）。標準 slot 0..5 照舊；
  extras 由 slot 6 起、次序 = schema 次序。
- host：`nc_plugin_params_block()` 回 region 起點；`nc_mod_params_parse()` 改成
  caller 緩衝（`out/cap/n`；out=NULL 只數數目）；`pdef` 由固定 10 個改成
  **動態 array**（malloc／unload free）；新增 `nc_mod_param_head()`／
  `nc_mod_param_at()` 逐個問（catalog 唔再受 16 上限）。
- catalog：`nc_px_cat_lookup_t` 改成 head＋param/cap；`cat_build` 動態配置
  參數 array，列出全部 slot（`keys` = 字典表）。
- demo `.nce` 重 build：rainbow params region 32 → 16 B（7 slots）、
  pulse 32 → 18 B（8 slots）；tick offsets +2（header）。
- host test：mod_test 改新 API（out=NULL 數目、cap 太細、count 250 超限、
  count=0）；catalog_test 加 26 個 slot 的效果，驗證目錄冇 16 上限。

**真機（S3 SuperMini、tests 映像 959.9 KB、app `c78df979`）**

- 兩個 `.nce` 上傳＋開機：`rainbow_effects` np=1 mask=127、`pulse_effects`
  np=2 mask=255、`p=[0,1,0,1,0,0]`、live=rainbow；nce pub 遞增。
- effects.json catalog 照舊列出 6 標準＋extras（freq／width、hue）；
  檔案內容不變（冇變唔重寫）。

**未做**：>16 個 key 的真機 demo（host 已測 26 個）；顏色表格式（ID → 顏色）。

<a id="7-562"></a>

### 7.562 2026-12-04（schema 精簡 v1：entry 16 → 9 B；`.nce` 細 18–28 B）

**用家問**：可變 length 之後仲可唔可以再壓（「用幾多寫幾多」已經做咗，再壓 schema）。

**改動**

- extras schema region 佈局 v1（`NC_MOD_PARAMS_SCHEMA_VER 1`）：
  `+0 count u16、+2 version u16、+4 entry[count] × 9 B`
  = `{ name_off u16（region 相對，region < 64 KB）、min u16、max u16、def u16、type u8 }`；
  移除 flags（type high bits 保留，必須 0）。舊 16 B 佈局（u32 name_off／min／max）
  淘汰，version 0 → 明示拒絕。
- 兩個 demo `.nce` 重寫 `nc_init`（count+version 合成一個 i32.store）：
  schema region rainbow 24 → **17 B**、pulse 47 → **33 B**；
  `.nce` 檔案 677 → **659 B**、756 → **728 B**（payload 597 → 579、676 → 648）。
- mod_test：新佈局（17 B 自述、type high bits 檢查、version 0 拒絕）。

**真機（app `b26dd85e`）**

- rainbow payload 579 B、pulse 648 B；兩者 `ok:1`、np=1／2、mask=127／255；
  effects.json catalog 內容一樣（冇變唔重寫）；nce pub 遞增。

**之後可以再壓**：名字放跨模組共用字典、min/max 12-bit packing；
今次先做 entry 16 → 9 B。

<a id="7-563"></a>

### 7.563 2026-12-04（effects.json seed 帶空 catalog 殼：預設乜都冇 → 開機按掃描次序填）

**用家**：`effects.json` 見唔到自動註冊嗰部分；正常應該所有人預設乜都冇，
然後按掃描次序排，之後用戶自己放。

**查證**：裝置上的 `/pixel/effects/effects.json` 一直有 `"catalog"`（n=9，按掃描次序）；
係 **repo 的 project seed** 冇（生成物冇入 seed）——所以打開 repo 檔會以為冇。

**改動**

- 10 個 project 的 seed `effects.json` 都加空殼：
  `"catalog": {"version":1,"n":0,"effects":[]}`（= 未掃描）。
- 用戶自己寫的效果照放 `"effects"` 陣列；boot 掃描後按
  `"effects"` 陣列次序 → `*.json` 檔名 → `*.nce` 檔名填充，只換 catalog member。
- 文件：nce-plugin-kinds §4.1、config-layers。

**真機驗證**：上傳空殼 seed（3497 B）→ 重開機 → catalog 變成 n=9、按掃描次序
（breath_r…breathe、pulse_effects、rainbow_effects），檔案 6011 B；paint 照跑
（nce pub 遞增）。

<a id="7-564"></a>

### 7.564 2026-12-04（catalog 成員語義寫清楚：`_comment`／`version`／`n`）

用家問 `"catalog": {"_comment": …, "version": 1, "n": 9}` 係咩意思。已喺
nce-plugin-kinds §4.1 加「成員意思」表：

- `_comment`：**純說明字串**（專案慣例：所有 JSON 的 `_comment` 只俾人睇，
  parser／載入器一律忽略）——講明係生成物、手改會被下次開機覆蓋。
- `version`：**catalog 格式版本**（今日 1）；catalog 結構改動才 +1，
  同模組 ABI（`abi:2`）／params schema 版本（`NC_MOD_PARAMS_SCHEMA_VER`）無關。
- `n`：今次掃到的**效果總數**（= `effects` 陣列長度）；現時 9 = 7 JSON program
  （breath_r/g/b、rainbow_r/g/b、breathe）＋ 2 `.nce`（pulse_effects、rainbow_effects）。
- `effects[]`：`name`／`kind`／`ok`／`px`／`keys`（字典表）／`params[]`。
- `examples`：示範模板（唔會被載入）。

effect-catalog-params §9.1 補一句成員分工。

<a id="7-565"></a>

### 7.565 2026-12-04（網絡 RX 緩衝實測：每條 TCP line 真實 **32,820 B**；20.5 KB 版本 −13%）

**範圍**：用家問「網絡線路 8K 緩存、無線有線都 8K，所以 S3 爆炸；有線最少可以幾多」。
P4-ETH 上板（`--tests --tests-ids=0,2`）用 `0xF040` 掃 `links[].rx`，先修正「8K」的計法，
再給可選的最小值。完整表格／重現命令：
[`net-rx-buffer-2026-12-04.md`](../03_notes/net-rx-buffer-2026-12-04.md)。

**設計事實（已改 net-lines §5）**

- managed line 配**兩份**：slot FIFO（`slot_size × slots`）＋ parser ring
  （`max(region, slot_size × slots)`）。文件以前只寫 slot。
- 預設 TCP 實際 = **32,820 B**（16,410＋16,410），不是 16,410；
  S3-Matrix 三條 TCP＋一條 UDP = **82,050 B**（無 PSRAM 板全部 internal）——這才是「爆炸」來源。
- ring 必須 ≥ `max_frame + slot_size`：`nc4_parser_feed()` 先寫入、後解析。
  ring 只做一幀（8,205）→ 8,000 payload 掉 **363/500**；8,230＋4,115 掉 **458/500**。

**實測（P4-ETH、100 Mbps、payload 8,000、500 幀、3–5 reps 中位）**

| 設定（region／slot×slots） | total | MB/s | 掉幀 |
|---|---:|---:|---:|
| 預設 16,410／8,205×2 | 32,820 | **4.48–5.12** | 0 |
| 16,410／8,205×1 | 24,615 | 3.86–3.94 | 0 |
| 16,410／4,115×2 | 24,640 | 3.90–3.99 | 0 |
| 12,320／4,115×2 | 20,550 | 3.87–4.25 | 0 |
| 10,253／2,048×2 | 14,349 | 2.82–2.96 | 0 |
| 9,229／1,024×1 | 10,253 | 0.91 | 0 |

- 4K 幀（payload 4,000、1,000 幀）：預設 5.03；8,230／4,115×2（16,460）**3.97（−21%）**。
- **1 slot＋ring 16,410 零掉幀**，只慢 ~14% → 舊文件「1 slot 必掉 493/500」係 PULL 時代，
  已撤回；真正限制是 ring 容量＋slot 大小的固定成本。
- 主機走 Wi-Fi（10.10.1.31），RTT 3.8–95 ms 波動，所以每格取中位；絕對值受 Wi-Fi 限制。

**建議**

1. **先關沒用的 link**（`links[].enable=0`）：S3-Matrix 預設 3 TCP＋1 UDP，只用 6000 就省
   `32,820＋16,410 = 49,230 B`，零速度代價。
2. 8K 要省：`region 12,320／slot 4,115／slots 2`（20,550，−37% 記憶體、−13% 速度）。
   再細急速變慢，不建議。
3. 只收 4K（FILE chunk）：`region 8,230／slot 4,115／slots 2`（16,460，−20%）。
4. 真正要「又細又快」＝ frame-aligned 零複製（slot 一整幀、parser 直接解析、不要 ring）。
   `system.json` 註解寫了 `rx.mode: push_frame`，但 code 未 parse；legacy TCP bus 有
   `frame_aligned`，net line 未接。

**同時修好兩件擋路的事**

1. **P4／C3 的 `--tests` 建置根本 build 唔到**：`plugin` 無條件
   `REQUIRES espressif__wasm-micro-runtime`，但依賴只喺 S3 fetch。新增
   `nc_plugin_wamr_stub.c`＋CMake target 判斷（非 S3 明確回「不支援」）；
   P4 tests image 1.1 MB build／flash／0xF040 正常。
2. **`make.py --tests-ids`**：以前所有 `NC_TEST_ALLOW_N=0`，`0xF040` 被編走；
   現在 build／flash 都明確傳 `-DNC_TEST_IDS`（同 `NC_ENABLE_TESTS` 一樣唔靠 cache）。

**驗證**

- P4-ETH：`fw=0f239af-dirty`、`app=4e914bb0`、`idf=v6.1.1`；
  `status net` bus `eth_tcp1` region 16,410／slots 2×8,205；默認 5.05 MB/s、lost=0。
- Host tests 全綠；S3 tests build 931.6 KB OK（WAMR 路徑未變）。
- 量測工具：`modules/lab/net_rx_lab/`（runtime 上傳 config → reboot → 0xF040；原始 JSON 在 `out/`）。

**未做**：frame-aligned net line（真正的 4× 記憶體下降）；S3 實機（無 PSRAM）上用
20.5 KB 配置跑一次；WS／UDP 的同樣掃描。

<a id="7-566"></a>

### 7.566 2026-12-04（追查「為何不是 7 MB/s」：MPY 7.37 vs C 5.5，同核先係主因）

**問題**：用家記得同樣測試以前有 7 MB/s，緩衝也是 8K。今次為什麼只有 4.5–5.1？

**答案**：三個原因分開，唔好混。

1. **7.37 是舊 MPY firmware 的數字**（net-test-matrix §3，NC4 fast pack 16K）；
   C 版文件上限一直是 **5.55**（同文件 §4.2）。C 從來沒有 7。
2. **C 的 net line 同核做 recv＋decode**：`tcp_task` 釘在 `ln->core`（= decode0），
   一個 core 做 `recv → slot → copy ring → parse → dispatch`；bus 契約要求 producer
   同 decode 同核（kick 係同核 notify）。MPY 是 RX core1 → hub（零複製）→ decode core0，
   所以 8 KB 已夠、又可到 7.37。
   - 實測 bus `us_per_frame ≈ 880 µs`（8 KB）、`kick_us ≈ 245 µs`、`slot_full` 持續增加；
     parse 本身 ~9 MB/s，但同核 recv 後 end-to-end ~5.4。
   - 4 slots（ring 32.8 KB＋slots 32.8 KB）只有 5.2–5.4 → 唔係 in-flight 不足。
3. **今次主機走 Wi-Fi**：RTT p50 4.84／p90 38.9／p95 57.8 ms（200 包），
   65,535 B window 在 p90 只剩 1.6 MB/s；4.5–5.1 有一部分係網絡限制。
   有線主機（en7）會更清楚，但未接。

**要追回 7 MB/s 的兩條路（都是架構，不是 config）**：frame-aligned 零複製
（slot 一整幀、直接 parse、唔要 ring），或 RX／decode 分核（跨核 queue，回到 hub 模型）。

**踩到的陷阱（rawbench）**：為隔離網絡把 `network.json` 開 `rawbench=1` →
P4 4 條 net line ＋ 4 個 raw listener ＝ 8 個，撞 `CONFIG_LWIP_MAX_SOCKETS=10`；
accept 一滿，**所有** TCP server（HTTP／NC4／WS）都變「accept 後即刻 reset」，
ping 仍正常。恢復：清 NVS＋FAT 頭 64 KB → 重開機自動 format／seed（~10 s）。
教訓：多 line 的板唔好開 rawbench，或先提高 MAX_SOCKETS（未改）。

**現狀**：P4-ETH 已還原預設 rx（region 16,410、2×8,205），NC4 5 MB/s 級、lost=0；
`/data` 已重新 seed；rawbench 已關。

<a id="7-567"></a>

### 7.567 2026-12-04（查回 7.37 MB/s 的原始測試方法：主機送速，不是裝置解碼）

**結論**：7.37 同 C 版的 5.4 唔係同一個量，C 版的生產解碼其實**快過** MPY。

| 項目 | 7.37（mp_Net-Core） | C 版 0xF040 |
|---|---|---|
| 計時 | **PC** `ticks_ms` 包住 pack＋send | **裝置** 第一幀到最後一幀 |
| MB/s | payload ÷ 主機時間 | payload ÷ 裝置時間 |
| 封裝 | 主機 `pack_into_fast`（預分配、免拼接） | 主機 Python `pack()` |
| 指令 | 虛擬 `0x18F0`，**冇 handler**（parse 完即丟） | 真 handler（記 seq／bytes） |
| Payload | 7.37 在 **16K**（>生產上限 8,192；文件自標 64 幀不可信） | 8,000（生產上限內） |

- 文件原文：「慢版 pack 的 **74.7% 瓶頸在主機 packing**」→ 量的是主機送速。
- 同一份文件的權威裝置數字：`bench_decode` **3.13 MB/s @8K**；`pop_frame` 零拷貝後 **4.00**。
- 今日用同一種主機計時法在 C 版量：未註冊 cmd（parse-only）4.63、真 handler 4.96
  → 即使照舊方法，今日都只有 ~5（RTT/window 限制，見 §7.566）。
- 所以：**MPY 3.13／4.00 < C 5.4–5.55**；7.37 是主機送速＋parse-only＋16K 的混合產物。

**未做**：有線主機（Mac en7）A/B，用來一次過分清網絡與裝置。

<a id="7-568"></a>

### 7.568 2026-12-04（重現 9 MB：raw 雙 stream 10.28／9.72；NC4 5.8）

用家堅持 9 MB 跑得到——係真，但係 **raw TCP 雙 stream**，唔係 NC4。

- 方法（同文件 §5）：raw-only config（只留 6000＋uart0，關 80／8080／6001）＋
  `network.json rawbench=1`；`tools/raw_tcp_dual.py --total 8 MB --chunk 4096`。
- 5 次：upload 10.294／10.312／10.275／10.043／9.974（**中位 10.28**）；
  download 9.293／10.051／9.326／9.721／10.111（**中位 9.72**）。
  比文件 9.221／9.545 更高。
- 同一刻 NC4 8K：**5.73–5.80 MB/s**（文件 5.55）；default rx 5.82。
- 之前同日量到 raw 8.0／NC4 4.5–5.1 係**網絡擁塞**：同一天不同時段差 25%。
  任何 A/B 要同一時段交錯跑。
- 網絡好時重跑緩衝：預設 32,820 **5.82**；24,615 4.78（−18%）；20,550 4.83（−17%）
  → 排序不變，省記憶體要付 ~17%。
- raw 繞過 NC4 緩衝，所以 9–10 MB 唔證明 rx 可以細；NC4 上限仍是 ~5.8（parser＋同核）。
- 踩到：rawbench 一定要 raw-only config，否則 4 line＋4 raw listener 撞 MAX_SOCKETS=10
  → 全部 TCP reset（清 NVS＋FAT 頭恢復）。

**現狀**：P4-ETH 已還原預設（4 line、無 rawbench、region 16,410、2×8,205），
tests image、NC4 5.6–5.8 MB/s、lost=0。

<a id="7-569"></a>

### 7.569 2026-12-04（A/B/A 緩衝矩陣：需求是 ~32 KB 總容量，不是 8K slot）

方法：A/B/A（每個變數前後各量預設，用前後平均做基準），payload 8,000、300–500 幀、
3 reps 中位，抵銷同日網絡漂移（可達 25%）。

| 設定 | total | 相對預設 |
|---|---:|---:|
| 預設 8,205×2（ring 16,410） | 32,820 | 100% |
| 8,205×3（ring 24,615） | 49,230 | 104.6% |
| 4,115×4（ring 16,440） | 32,920 | 98.5% |
| 4,115×2（ring 16,410） | 24,640 | 84.5% |
| 8,205×1（ring 16,410） | 24,615 | 82.2% |
| 4,115×2（ring 12,320） | 20,550 | 79.2% |
| 2,048×2（ring 10,253） | 14,349 | 59.5% |
| 2,048×1（ring 10,253） | 12,301 | 34.2% |

- 4K 幀：16,460 ≈ 79%、12,339 **58.1%**（A/B/A）、10,253 ≈ 55% → 曲線同樣以 total bytes 為主。
- **膝點就是預設 32.8 KB**：+50% 記憶體只 +4.6%；同總量下 slot 大小無影響
  （4×4,115 32.9 KB＝98.5%）→ 需求是「總容量／在途量」，不是「8K slot」。
- 省記憶體代價（8K）：24.6 KB −16～18%、20.5 KB −21%、14.3 KB −40%、12.3 KB −66%。
- S3 多 line：先關沒用的 link（零代價），真要省才考慮 24.6 KB。

**Open issue（wedge）**：兩次在 1-slot config 之後切回預設再 bench，host sendall
timeout 後所有 NC4 STATUS 冇回覆（ping 正常），要 hard reset。懷疑 1 slot 中途斷線
令 bus/parser 卡住，或 decode 卡在阻塞 send；未定位。

**現狀**：P4 已還原預設（4 line、region 16,410、2×8,205）、NC4 4.6–5.8 MB/s、lost=0。

<a id="7-570"></a>

### 7.570 2026-12-04（單雙核：core1 +38%；雙核 aggregate 7.1，只 +14%）

- **單 stream 換核**（只改 `routes[].out`，A/B/A）：core0 4,551 kbps → **core1 6,272
  （+37.8%）**；再單獨量 core1 6.24 MB/s、core0 5.03（+24%）。core0 要跑 lwIP／ETH／tcpip。
- **buffer 需求不變**：core1 之下 20.5 KB 版本仍只有 74.4%（6.4 → 4.76 MB/s）。
- **雙核雙 stream**（6000→core1、6002→core0 同時）：aggregate **7.08–7.14 MB/s**，
  比單 core1 只 +14%；raw 雙 stream 係 10.28／9.72 → NC4 的 parser＋同核 pipeline 仍係主限。
- 建議：單 stream 放 core1（零記憶體代價，+24–38%）；唔好期望雙核加倍；
  buffer 同核心係兩個獨立軸。

<a id="7-571"></a>

### 7.571 2026-12-04（core1 緩衝曲線：要 6 MB/s 就 32.8 KB；只要 5 MB/s 就 20.5 KB）

- core1、8K、A/B/A：32.8 KB=100%、24.6 KB=86.2%、20.5 KB=84.1%、14.3 KB=50.9%、
  49.2 KB=105.2%。4K：16.5 KB=75.5%、10.3 KB=50.7%。
- **甜蜜點**：跑滿 core1（~6.2 MB/s）要 32.8 KB；只要 ~5 MB/s，20.5–24.6 KB 就夠
  （5.2–5.3 MB/s，省 25–37%）。同樣 20.5 KB 留在 core0 只有 3.6 MB/s（79%×4.6）。
- 低過 16 KB 係懸崖（51%）；4K 冇額外好處 → 需求係總容量，不是每格大小。
- 建議：目標 6+ → core1＋32.8 KB；目標 5 → core1＋20.5 KB；S3 多 line 先關 link。

<a id="7-572"></a>

### 7.572 2026-12-04（NC4 上限 6.9 MB/s；49 KB 養起 97%、33 KB 91%）

- core1、8K、10 reps 同一 session：2×8,205（32.8 KB）p50 6.27／max 6.46；
  3×8,205（49.2 KB）**6.66／6.77（97%）**；4×8,205（65.6 KB）**6.79／6.90（100%）**；
  2×4,115（24.6 KB）5.10／5.29。
- 5×／6×8,205（82／98 KB）反而回落（A/B/A 94.3%／90.6%）→ 唔好超過 4 格。
- A/B/A：4×4,115（32.9 KB）99.5%、20.5 KB 84.1%、14.3 KB 50.9%；4K 16.5 KB 75.5%。
- core0 預設 4.4–5.0 MB/s；core1 預設 +24–38%。
- 對照 raw：單 7.5／6.9、雙 10.28／9.72 → NC4 上限約 raw 的 67%（parser＋同核）。
- **答案**：NC4 最高 ~6.9 MB/s；49.2 KB（3 格）養起 97%，效率膝點 32.8 KB（91%），
  5 MB/s 只需 24.6 KB。

<a id="7-573"></a>

### 7.573 2026-12-04（PSRAM vs SRAM：±4% 內；rx 標籤修正）

- A/B/A（core1、8K）：32.8 KB PSRAM 6,265 vs SRAM 6,294（+0.5%）；
  24.6 KB PSRAM 5,004 vs SRAM 4,807（−3.9%，噪音內）→ **放 PSRAM 冇速度代價**。
- heap 差額：4×8,205 `mem=sram` vs `psram` → h_int −66,636、h_ps +66,620（65.6 KB 真搬）。
  `mem=auto` 預設已經 PSRAM。
- **修標籤**：`nc4_parser_create_in` 以前硬寫 `NC_BUF_SRAM`，status 顯示 `eth_tcp1.rx where=S`
  （其實在 PSRAM）；改用 `esp_ptr_external_ram()` 判斷，現在顯示 `where=P`。
- 結論：NC4 緩衝預設在 PSRAM，唔會食 internal 的 51 KB；要省 PSRAM 就用 20.5–24.6 KB
  （仍 ~5 MB/s）。

<a id="7-574"></a>

### 7.574 2026-12-04（PSRAM 充裕：48 KB／line 已到頂 ~7 MB/s；再多反而慢）

- core1、8K、10 reps：2×12,288（ring 24,576、total **49,152**）p50 **6.71**／max 7.03；
  4×8,205（65,640）6.62／6.99；2×16,384（65,536）6.64／6.97；3×16,384（98,304）6.16 回落。
- A/B/A：48 KB ＝ 65.6 KB 的 **99.2%** → 同級。
- 12,288 slot 一個 push 平均 9,759 B（~1.2 幀），max_read 12,288。
- 結論：PSRAM 充裕就用 **48 KB／line（core1）** 跑滿 ~7 MB/s；唔好超過 ~65 KB
  （98 KB 反而 6.16）。5 MB/s 目標仍係 24.6 KB。

<a id="7-575"></a>

### 7.575 2026-12-04（三協議最終：TCP 48KB/core1 ~7；WS 5、UDP 0.3 paced）

| 協議 | 預設 | 實測 | 建議 |
|---|---|---:|---|
| TCP | 32,820 | core0 4.4–5.0；core1 6.2–7.0（48 KB） | core1＋48 KB（2×12,288 r24,576）→ ~7 |
| WS | 32,820* | 預設 4.94–5.07；core1/48 KB 4.71–4.79 | 保持預設（加大冇用） |
| UDP | 16,410 | 1 KB/2 ms 零掉（0.31 MB/s）；1 ms 掉 6–9%；8 KB datagram 0 幀 | 保持預設；只做細命令 |

- WS 加大／搬核都冇幫助（fixed cost）；UDP 8 slots（131 KB）1 ms 仍掉 66/1000
  → UDP 冇反壓，係設計取捨；8 KB datagram 分片失敗（payload ≤ ~1,400 B）。
- \* P4 的 8080 係 eth_tcp kind；`kind=ws` 預設會係 65,536（未單獨量）。
- 最終配置：TCP core1＋48 KB、WS/UDP 保持預設。

<a id="7-576"></a>

### 7.576 2026-12-04（最終實測＋PSRAM 位址驗證）

- `status mem` 加 `addr`：eth_tcp1.rx `0x48007034`、slots `0x4800d080`（PSRAM `0x48…`）；
  uart.rx `0x4ff6…`（internal）→ 三條網絡線緩衝真係 PSRAM。
- 同一時段實測（10×500×8,000）：core0 32.8 KB **p50 4.52**（max 5.04、min 4.05）；
  core1 48 KB（2×12,288）**p50 6.58**（max 6.66、min 5.70）；兩者 lost=0 → **+45.6%**。
- WS 預設 3.86／3.87／5.00（3×200，0 掉）；UDP 1 KB 2 ms 1,000/1,000（0.32 MB/s）、
  1 ms 掉 62–80/1,000。

<a id="7-577"></a>

### 7.577 2026-12-04（ETH／WiFi 分開？＋修 legacy tcp.rx 重複佔用）

- **Config／route**：逐條 link 分開（`eth_tcp*` vs `wifi_tcp*`），各自 `rx`／`mem`／route；
  P4 只有 eth、S3-Matrix 只有 wifi。`enable=0`／缺 route／缺 WiFi 編譯 → 該 line 跳過，
  唔配緩衝。
- **緩衝**：每條 line 各自 region＋slots，唔共享；但同一個 PSRAM heap、同一組 decoder。
  socket bind `INADDR_ANY`，同 port 同時開 ETH＋WiFi 未能可靠分離（已知限制）。
- **修重複**：`task_net_declare()` 以前無條件宣告 legacy `tcp.rx`（16,410 B internal），
  net lines 接管後根本冇用 → 已加 `!nc_net_lines_enabled()`；P4 build 成功，
  **未 flash（板當時離線）**，下次接返要驗 `status mem` 冇 tcp.rx、h_int +16,410。

<a id="7-578"></a>

### 7.578 2026-12-04（SP485 四板：Master `0x0001` ＋ Slave `0x0011` 就位；角色一鍵設定）

**範圍**：四塊 SuperMini 掛同一條 RS-485；1 Master（PC 由它的 USB 進場）＋3 Slave，
角色用 runtime `/data/config/system.json` 分（同一支 image，唔使重 build）。

**改動**

- 新增 `modules/lab/sp485_lab/`：`setrole.py`（找 cID → 生成 system.json → FILE 上傳
  `--chunk 400` → reboot → 驗新 cID → Slave 自動 SET_MASTER `0x0001`）＋ README
  （四板拓撲、前置燒錄、驗證指令）。
- `ports/project/S3/ESP32-S3-SuperMini-SP485/data/config/system.json`：uart0 link 加
  `cfg.rx.region=4128／slots=16`。預設 1,024 B 只夠 `status sys`；`status net`
  （~1.2 KB）、`status cfg`（666 B）、FILE 讀（1.2 KB）全部 timeout。
- project README §4／§5 改成四板角色教學。

**角色表**

| 角色 | cID | usb0 route | uart0 route |
|---|---|---|---|
| Master | `0001` | `[decode0, uart0]` | `[decode0, usb0]` |
| Slave | `0011`… | `[decode0]` | `[decode0]` |

**實測（兩塊板在線：Master USB／Slave 只接 RS-485）**

- `setrole.py` 經 Master 橋接把 Slave 由 `0x6410` 改成 `0x0011`（另外 2 塊未接）。
- `status sys` 到 `0x0011` **10/10**、median RTT **9.3 ms**；`status net` OK；
  Slave 的 `system.json`（1,256 B）經 RS-485 下載 OK（大幀上限修好後）。
- Master `uart0 frames 12／1,538 B／drops 0`；Slave `uart0 frames 2／227 B／drops 0`。

**踩到**

1. 廣播查詢（`0xFFFF`）係 DROP；`nc4.py` 一定要 `--addr <cID>`。
2. UART link 的 parser 緩衝預設 1,024 B → 大回覆（`status net`／FILE）靜靜 timeout；
   要 `cfg.rx.region` 加大（今次 4,128）。FILE 上傳就靠 `--chunk 400` 拆細。
3. SET_MASTER 存 NVS（`node/master_cid`），reboot 仍在；但 `erase-flash`／`fs_format`
   會清走，要重跑 `setrole.py`。

**追加（同日）**：第 3 塊（新板、MicroPython `BENCH-RX-READY`）入 download mode 後
erase＋燒同一支 `5368840` image（cID 自動 `0x72F0`），`setrole.py --role slave --id 0012`
→ `0x0012`／routes 全 `[decode0]`／`uart0 rx 4128`，USB 直連驗證 OK。

**第 4 塊（同日）**：MAC `FC:01:2C:C3:80:E8`，ROM mode 燒同一支 `5368840`（cID 自動 `0x80E8`）
→ `setrole.py --role slave --id 0013`：cID `0x0013`、routes 全 `[decode0]`、config 下載 OK。

**四塊現況**：`0x0001`（Master）＋`0x0011`／`0x0012`／`0x0013`（Slave），全部同一 image
（`fw=5368840`／`app=ae40bfce`）。Master 拍完照已拔走；三個 Slave 的 RS-485 全鏈路
（經 Master 橋接逐個 ping）尚未一起驗。

**未做**：4 塊同時在線的總線壓力／碰撞測試；經 Master 對 3 個 Slave 的一輪掃描。

<a id="7-579"></a>

### 7.579 2026-12-04（四板 RS-485 網絡性能：RTT 9 ms、FILE 29–32 KiB/s、OTA 33 KB/s）

**設定**：Master `0x0001`（USB／`/dev/cu.usbmodem11401`）＋ Slave `0x0011`／`0x0012`／
`0x0013`（同一條 RS-485、921600、`uart0 rx region 4128`）；四塊同 image
（`fw=5368840`／`app=ae40bfce`）。

**RTT**（`STATUS_GET sys`、每節點連續 10 次）

| 節點 | ok | min／median／max (ms) |
|---|---|---|
| Master `0x0001`（USB） | 10/10 | 4.0／**4.0**／10.6 |
| Slave `0x0011` | 10/10 | 8.8／**9.1**／10.4 |
| Slave `0x0012` | 10/10 | 8.9／**9.0**／10.3 |
| Slave `0x0013` | 10/10 | 9.0／**9.1**／10.5 |

**FILE（經 Master 橋接，64 KiB）**

| 操作 | 傳輸段 | 吞吐 | wall（含開埠 `SETTLE_S=2.5`） |
|---|---|---|---|
| PUT chunk 4096 | 2.2 s | **29.0 KiB/s** | 4.8 s |
| GET chunk 4096 | ~2.0 s | **~32 KiB/s** | 4.5 s |
| PUT chunk 400 | 3.2 s | 20.0 KiB/s | 5.8 s |

內容逐 byte 一致（`cmp` 過）。

**OTA（`tools/ota.py --addr`，image 728,608 B）**

| 目標 | BEGIN | WRITE | 總 wall | 吞吐 | 結果 |
|---|---|---|---|---|---|
| `0x0011` | 0.1 s | 21.4 s | 24.8 s | **33.2 KB/s** | END 驗 SHA 通過、APPLY、`rst=3` |
| `0x0012`（window 1） | 0.2 s | 21.4 s | 24.8 s | 33.3 KB/s | 同上 |
| `0x0012`（window 4） | 0.9 s | 21.4 s | 25.6 s | 33.2 KB/s | **pipelining 冇幫助** |
| `0x0013` | 2.7 s | 22.5 s | 28.5 s | 31.6 KB/s | 同上 |

Master `uart0` 三次 OTA＋檔案測試後：**1,387 幀／3,142,683 B／`drops=0`**（`usb0` drops=1）。

**結論／判斷**

- 四板總線穩定：RTT 9 ms、3 次 712 KB OTA 零掉幀。
- OTA 與 FILE 都停在同一水平（~30 KB/s），而線速（115200→5 Mbps 實測 92 KB/s @921600）
  仲有 3 倍空間；`--window 4` 冇改善 → **瓶頸係裝置端（FAT＋WL／raw flash＋SHA）＋
  每幀固定成本**，唔係 ACK 往返。加大 baud 幫唔到，要改分批／更大 chunk。
- 細 chunk（400）比大 chunk（4096）慢 30%：固定成本主導。

**未做**：4 塊同時廣播／碰撞壓力；4 塊並行 OTA（半雙工一定串行，只可以量排隊）；
OTA 期間的 pixel 任務影響（本 project 冇 pixel）。

<a id="7-580"></a>

### 7.580 2026-12-04（SP485 baud 曲線：3 Mbps 最佳 44.9 KB/s；4 Mbps 不穩、5 Mbps 崩）

**目的**：把之前「臨時提出」的三個做法測完——(1) 加大 chunk／RX region、(2) 4 塊廣播碰撞、
(3) 5 Mbps（MicroPython 側 5 Mbps 曾經 byte-perfect，C firmware 未試過）。

**方法**：改 Master＋Slave 的 `/data/config/hardware.json` `baudrate`，兩邊對齊後跑
`ota.py`（728,608 B）＋FILE 64 KiB，量吞吐；毎次都驗 BEGIN／WRITE／END（SHA）／APPLY。

**OTA 吞吐 vs baud**

| baud | WRITE | 吞吐 | 備註 |
|---|---|---|---|
| 921600 | 21.4 s | 33.2 KB/s | 基準、穩定 |
| 2 Mbps | 17.1 s | 41.7 KB/s | |
| **3 Mbps** | **15.9 s** | **44.9 KB/s** | 連做 3 次：44.8／44.8／41.8，穩定 |
| 4 Mbps | 15.2 s | 46.9 KB/s | **同一 baud 另一次 95.6 s／7.4 KB/s**；一次 master 卡死 |
| 4.5 Mbps | 15.0 s | 47.3 KB/s | 一次成功、未重測 |
| 5 Mbps | 75.1 s | 9.5 KB/s | FILE 在 @20480 直接「冇回覆」 |

**4 Mbps 的卡死**：對 `0x0012` 做 OTA 時 master 完全唔應（USB 仍枚舉、0 bytes log、
`status` 冇回），要用 USJ RTS 重置才返（`rst=11`）。重試同一個 OTA 成功但得 7.4 KB/s。
→ 4 Mbps 已經踩到 C firmware 的 RX 邊界，**唔可以當穩定設定**。

**5 Mbps 點解同 MicroPython 差咁遠**：MicroPython 係「1 KB 幀、單向 stream」；C firmware
係「4 KB 幀 → uart0 PUSH（4×256 slot、budget 8）→ parser 4,128 B → USB 轉寄」。
5 Mbps 下一幀 4 KB 只 6.5 ms，PUSH 路徑追唔上 → 掉幀／重送 → 反而慢 3–4 倍。

**加大 chunk／region（臨時做法）結果**：唔可行／冇用。

- OTA 的 chunk 上限係 **4,096**（BEGIN 回的 `caps max_chunk=4096`，ota.py 會 clamp）。
- FILE `--chunk 8160` 直接 `err_write_fail`（裝置端 FILE_CHUNK 上限 4,096）。
- `uart0 rx.region` 由 4,128 加到 8,256：FILE／OTA 冇改善 → 已還原 4,128。
- 所以「更大 chunk」要改 firmware 先有意義；現階段 4 KB 已經係上限。

**廣播／碰撞**（`nc4_identify.py --rounds 5`，4 塊同時回）：4 個節點 2 輪搵齊、
重複回覆 4 個（去重）、**冇漏**；1 個 master ＋ 3 個 slave 的 jitter/backoff 正常。

**定案**：四塊統一 **3 Mbps**（RTT Master 4.9 ms、Slave 7.9–8.1 ms；OTA 44.9 KB/s、
每塊 ~20 s）。新 project preset 已改 3 Mbps。master `uart0` 最後一次 OTA 後
236 幀／732,837 B／`drops=0`。

**未做**：4 Mbps 的卡死根因（RX 路徑／轉寄鎖？）；更大 chunk 要改 firmware caps；
並行 OTA（半雙工一定串行）。

<a id="7-581"></a>

### 7.581 2026-12-05（baud 慣例定案：config 決定，預設 9600／一般 115200；提速係手動技巧）

**用家定案**：波特率一律**由 config 決定**（`hardware.json` 的 `UART.list[].baudrate`），
同 NC4 協議無關。慣例：**冇寫 = 9600（真正預設）** → **一般部署 115200** →
特殊情況（大批傳輸前）**用戶手動調高**，完成後改返。mp 的 `0x1403–0x1408 SPEED_*`
**唔遷移**（嗰個係實驗指令，唔係協議功能）。

**改動**

- `nc_cfg_load.c`：UART `baudrate` 缺席時的預設 **115200 → 9600**（警告文字同步更新）；
  host test `cfgstruct_test` 對應改成 9600。
- `ports/project/S3/ESP32-S3-SuperMini-SP485/data/config/hardware.json`：預設 baud
  **3 Mbps → 115200**（註解寫明慣例＋手動提速）。
- 四塊板（Master 0001＋Slave 0011/0012/0013）嘅 live `hardware.json` 全部改回
  **115200** 並重開機；`status sys` 四塊都答（cid／up 正常）。
- `docs/01_protocol/command-matrix.md`：P1 由「遷移 SPEED_*」改成「非協議，唔遷移」；
  下一步改為 P0（配對）→ P2（file／ota 補齊）。
- project README／lab README 的 baud 段落改成慣例＋提速技巧（3 Mbps 上限、4 Mbps 邊緣、5 Mbps 掉幀）。

**影響**：115200 下 OTA 會慢（線速 11.5 KB/s，712 KB 約 80 s／塊）；要大批傳輸就
先手動改 3 Mbps（44.9 KB/s，~20 s／塊），做完改返 115200。

**未做**：P0 配對語意（master_mac／role／pair_claimed／`status node`）。

<a id="7-582"></a>

### 7.582 2026-12-05（手動提速流程驗證：41.7 s 上 3 Mbps、OTA 44.9 KB/s、39.8 s 回落）

**做法**：新增 `modules/lab/sp485_lab/baud.py`（改四塊的 `hardware.json` baudrate，
Slave 先、Master 最後，逐塊驗證）。流程：115200 → 3 Mbps → OTA → 115200。

| 步驟 | 數值 |
|---|---|
| 115200→3 Mbps（4 塊） | **26.4 s**（初次 41.7 s 係工具 2.5 s settle 造成，已修） |
| 3 Mbps→115200 | **24.8 s** |
| OTA 712 KB @3 Mbps | **15.8 s WRITE／44.9 KB/s**（總 20.0 s） |
| OTA 712 KB @115200 | **78.7 s WRITE／9.0 KB/s**（總 84.8 s） |
| RTT @3 Mbps | Master 4.0 ms、Slave 7.8–8.3 ms |

**成本效益**：切換雙程 ~51 s；1 塊邊際（84.8 vs 71），2 塊以上值，4 塊 339 s vs 131 s。
**結論**：baud 提速維持「手動技巧」，唔入協議；多塊／大批傳輸前用 `baud.py` 一次過切。

**未做**：P0 配對語意（master_mac／role／pair_claimed／`status node`）。

<a id="7-583"></a>

### 7.583 2026-12-05（反省＋更正：切換時間、並行 OTA、USB 上限）

**1）切換時間我之前量錯**：41.7 s／39.8 s 主要係 `nc4_file.py` 每次開埠硬睡 **2.5 s**
（每次 get／put 各一次）。加 `--settle` 選項（預設不變 2.5 s，批量工具用 0.5 s）＋
GET/PUT 各重試 3 次之後，四塊切換實測 **26.4 s（上）／24.8 s（落）** ≈ 每塊 6 s：
get＋put 設定 ~1.5 s、reboot ~1 s、驗證 ~1 s，另加 identify ~4 s。
要 1–2 s／塊，就要 **runtime 改 baud（唔 reboot、唔寫檔）**——呢個唔屬 NC4 協議，
同「手動提速」同一定位（將來可以喺 firmware 用非協議入口做，例如 UI／console）。

**2）並行 OTA 唔通（實測）**：3 塊 Slave 同時 OTA（3 Mbps）→ 1 塊成功（22 s）、
另外 2 塊 0.6 s／2.6 s 失敗；單獨重跑即刻成功。原因唔係帶寬，係**分唔到 ACK**：
- Slave 回覆的 ADDR 一律係 master `0x0001`（`master_cid`），而 Master 又將 uart0 所有幀
  原樣轉 USB → 三個 OTA 工具都收到所有 ACK；
- `OTA_ACK(0x2204)` payload 只有 `offset`＋`written`，**冇 sender cid／session id**，
  主機無從分辨邊個 ACK 屬於邊塊；
- 半雙工總線亦冇真正並行空間。
  要並行就要改協議（ACK 帶 sender／session）或者 Master 做 hub 分揀——今日做唔到，
  所以 **OTA 仍然係逐塊序列**。

**3）真正上限係 Master 的 USB，唔係 UART，亦唔係 flash**：
- OTA **直上 Master**（USB→flash，唔經 UART）：**12.2 s／58.4 KB/s**。
- 經橋接：3 Mbps 44.9、4.5 Mbps 47.3 → 再加 baud 只會貼近 USB 上限。
- 所以「實際速度限制在寫入」呢點要修正：**寫入（flash）≥58 KB/s，唔係瓶頸**；
  瓶頸係 USJ 那條 USB（歷史量測 ~55 KB/s）＋轉寄的固定成本。
- 推論：就算 UART 可以再快，OTA 最多 ~58 KB/s；3 Mbps 已經用到 77%。

**4）成本效益（用實測重算）**：切換雙程 51 s；1 塊 84.8 vs 71 s（邊際）；
4 塊 339 s vs 131 s（抵）。若將來有 1–2 s 的 runtime 切換，任何情況都值得。

**未做**：P0 配對語意。
**未做**：另外 2 塊 Slave（`0x0012`／`0x0013`）未接；4 塊同時在線的總線壓力／碰撞測試。

<a id="7-584"></a>

### 7.584 2026-12-04（新板 Waveshare ESP32-P4-NANO：有線 5.9／Wi-Fi 2.33 MB/s，C6 舊 firmware 要先 patch staging）

**新板**：`ports/hardware/P4/ESP32-P4-NANO/` ＋同名 project。P4 **rev v1.3（pre-rev3）**、
16 MB flash、32 MB HEX PSRAM、IP101 100M、板載 **ESP32-C6-MINI**（ESP-Hosted／SDIO）。
腳位：ETH MDC 31／MDIO 52／REF_CLK 50／RST 51；C6 SDIO 18／19／14–17＋RESET 54
（build-time `CONFIG_ESP_HOSTED_P4_DEV_BOARD_FUNC_BOARD`）；UART0 37/38（CH343）。
`board.py check` 0 errors（1 warn：冇 driver.json，因為冇燈鏈）。

**上板**：`--tests --tests-ids=0,2` 1,199,632 B、`--full` 首次燒錄（CH343 自動 reset）→
B01–B11 全 ok、ETH 100M full／DHCP `.242`、C6 `Card init success`、Wi-Fi 連上 `.170`
（AP RSSI −29）。NC4 over ETH（6000）／Wi-Fi（6001）都通。

**Wi-Fi 卡死與 workaround**：出廠 C6 `coprocessor=0.0.0`（host 3.1.0、冇 SDIO SW_AGGR、
冇 SDIO_MODE TLV）；第一次 8K×500 就 `SDIO RX read (2048/5120) exceeds staging target
(1536)`，資料路徑停擺、連 ETH 控制都死（兩條 line 都在 decode1）。主機側把 legacy CP 的
RX staging target 強制 16 KB（2 slots＝32 KB DMA；per-frame 仍 1536）後回復正常；
代價 internal heap 274 KB→207 KB。可重現 patch：
`modules/lab/p4_nano_net_lab/patch_hosted_staging.py`。**正式修法**：更新 C6 slave firmware。

**實測**（主機 Mac 走 Wi-Fi，ETH 一個無線 hop、Wi-Fi 兩個 hop；絕對值受主機空口限制）：

| | ETH | Wi-Fi |
|---|---:|---:|
| 裸 TCP 4 MB | 5.98 MB/s | 2.22 MB/s（3 reps） |
| NC4 8 KB×500、32.8 KB | 5.72–5.86 MB/s | 2.33 MB/s（5 reps 中位） |
| 跑滿所需 RX | 32–49 KB（49.2K＝5.90） | 14–20 KB（14.3K＝2.29、20.5K＝2.30） |
| 開始崩 | 14.3K→3.57、10.3K→0.97 | 11.3K→1.81；ring 8,205（8K 幀）→0.076、掉 483/500 |

**追加（Mac 切到 5 GHz／80 MHz／1200 Mbps）**：raw ETH **7.2–7.8**、Wi-Fi **2.7–3.2**；
Wi-Fi 關閉時 ETH NC4 **7.3–7.5**（32.8K）、49.2K 7.85、65.6K 7.95。→ **Mac 唔係瓶頸**；
NANO 係 **100M** IP101，而且 esp_hosted／Wi-Fi stack 食 ~1.5 MB/s ETH 吞吐。
C6 更新（舊 CP 唔支援 V2 OTA，要經 P2 UART 燒）教學：
[`docs/02_guides/p4-nano-c6-flash.md`](../02_guides/p4-nano-c6-flash.md)。

**結論**：Wi-Fi 慢 ~2.5×，**不需要** 48 KB；14–20 KB 已到頂。P4 有 PSRAM，最簡單兩條都
保留預設 32.8 KB；要省就 Wi-Fi 20.5 KB（region 12,320／4,115×2）、ETH 32–49 KB 分開設。
S3 的 32.8 KB 是 S3 自己（native Wi-Fi／無 PSRAM）的取捨，不是 P4 Wi-Fi 的必須。
完整數據／限制：[`p4-nano-net-2026-12-04.md`](../03_notes/p4-nano-net-2026-12-04.md)；
板子：[`ports/hardware/P4/ESP32-P4-NANO/README.md`](../../ports/hardware/P4/ESP32-P4-NANO/README.md)。

**未做**：主機改有線重測 ETH 真正上限；更新 C6 slave fw（教學已寫）；
USB OTG（HS 49/50 與 ETH REF_CLK 50 衝突，FS 26/27 未核對）；TF 卡；雙向同時；>8K 幀。

<a id="7-585"></a>

### 7.585 2026-12-05（S3：nc_hw 有幾多用幾多＋Wi-Fi runtime 閘；Wi-Fi 成本與 PSRAM 頻寬實測）

**改動**

1. **`nc_hw` 動態化**（`components/sys/hw/nc_hw.c`）：`s_res[32]`（552 B/格）→ 一個 owner 一個
   node（32 B＋`2×snap_max`）；`s_claim[64]`（56 B/條）→ 開機倍增、B08 `nc_hw_freeze()` 收縮並關閘；
   名字只存指標。API：`nc_hw_init(claim_cap)`／`nc_hw_register(name, snap_max)`／`nc_hw_freeze()`。
2. **net-lines Wi-Fi runtime 閘**（`components/bus/bus_net/nc_net_lines.*`）：`nc_net_lines_wifi_ready()`；
   編譯咗 Wi-Fi 但 `enable=0`／init 失敗 → `start` 跳過 wifi 線（以前會喺冇 lwIP 時 bind → assert → boot loop）。

**量測（N16R8 16 MB／8 MB octal、IDF v6.1.1）**

| 項目 | 數字 |
|---|---|
| `.bss`（N16R8／SuperMini Textkit） | 95,344→**74,112**／110,176→**88,944**（**−21,232**） |
| 上板 `h_int`（改前→改後，up 4 s） | 227,907 → **248,903**（**+20,996**）；runtime 實付 ~236 B |
| Wi-Fi 靜態（編入、`enable=0`） | 190,091（−58,812） |
| Wi-Fi 連線、閒置 | **101,415–101,687**（runtime −88,676） |
| Wi-Fi 連線 | `MT3600BE` ch6 40 MHz、`192.168.8.194`、RSSI −7～−29 |
| NC4 over Wi-Fi TCP RTT ×100 | p50 **7.54**／p95 19.28／max 26.91 ms；pipelined 500 條 195.8 req/s |
| 命令路徑 bulk | 1 KB 158–207 fps（0.16–0.21 MB/s）／4 KB 86 fps／8 KB 0.30–0.35 MB/s |
| `status mem` 放置 | Wi-Fi 三線＋回覆幀 **全 PSRAM**（82,050＋5,230）；internal 只 usb 4,128／uart 1,024／nctx 1,280 |
| 細 buffer 實驗（4 KB region＋2×2 KB） | buf total 94,736→**32,206**（全 PSRAM）；RTT 7.16 ms、bulk 207 fps（唔變差） |
| SRAM vs PSRAM（`mem:"sram"` tcp1） | RTT 7.23 ms（≈）；bulk **245 fps（+18%）**；代價 8,484 B internal |
| PSRAM 頻寬（0xF01C／0xF01D） | memset **34**／read **40**／copy **22** MB/s；整幀 13、8 KB 分塊 17；raw 上限 160 |

**限制**：今日全部係命令路徑（decode 綁死），純流量要 `0xF040`；tests＋Wi-Fi 會撞死（lab ESP-NOW boot
hook＋tests 76 KB 靜態 → `h_int 8,027`、STA 連不上；同映像唔編 Wi-Fi 有 170,263）。`make.py flash`
唔帶 `--tests` 會靜靜重編 release（builder 已註明）。一次 8 KB flood 卡住連線後 `h_int` 跌到 44.2 KB
並維持、重啟回復，重跑冇重現（疑 lwIP pbuf／`TCP_WND=65,535`）。

完整數據／推導／預算：[`s3-wifi-budget-2026-12-05.md`](../03_notes/s3-wifi-budget-2026-12-05.md)。

<a id="7-586"></a>

### 7.586 2026-12-05（合併後清理：S3 Wi-Fi double-init 修正留低，debug scaffold 移除；NC4 恢復）

**背景**：`7cda49f`（merge s3-wifi-fix）把另一條線併入 main，帶來真修正與 debug scaffold 兩樣東西：
- 真修正：lab ESP-NOW boot 停用（B07 搶先 init Wi-Fi → B10 double-init）、`nc_wifi.c` 的
  `s_inited` guard、`esp_wifi_init()` 移到 `esp_netif_create_default_wifi_*()` 之前、
  net lines／Wi-Fi 搬 B10（USB/log 之後，crash 不再靜默）、N16R8 project 預設 `CONFIG_NETCORE_WIFI=y`。
- 但同時留低：`wifi_mode_probe()`×14＋每階段 raw `jtag_write("B01"…"B11")`、`wifi_event_cb`
  直接寫 USJ FIFO（`EVT base=.. id=..`）、`app_main` 的 `S0` raw print；又把「net lines 先 carve、
  Wi-Fi 後」次序反轉；project `sdkconfig.defaults` 寫了 8 個硬體事實（`board.py check` 8 錯誤 → build 擋死）。

**後果**：N16R8（USJ console）NC4 `usb0` 完全冇回覆——raw USJ TX 同 NC4 回覆（同一條 USJ）互相穿插；
`jtag_write` 每階段 200 ms deadline 亦拖慢 boot。

**清理**
1. 移除全部 debug scaffold（`wifi_mode_probe`／每階段 `jtag_write("Bxx")`／`S0`／`EVT` raw／
   `init 前後` log）。**保留** `ph_usb` 的 USJ PHY mux 修正（RTCCNTL 在 RTC domain、軟重啟不清，
   2026-11-13 實測過，係真修正）。
2. B10 次序還原：`nc_net_lines_declare()` → `nc_wifi_boot()` → `nc_net_lines_wifi_ready()`；
   搬 B10 的目的（crash 時 USB/log 已起）保留。
3. `ports/project/S3/ESP32-S3-N16R8/sdkconfig.defaults` 只留 `CONFIG_NETCORE_WIFI=y`＋
   `CONFIG_ESP_WIFI_REMOTE_ENABLED=n`；硬體事實交返 `ports/hardware/`。`board.py check` **0 error**。

**驗證（N16R8、IDF v6.1.1、`--fresh`）**

| 檢查 | 結果 |
|---|---|
| NC4 over USB | `status sys` 正常；`h_int 101,551`、`h_ps 8,288,400` |
| NC4 over Wi-Fi TCP | **30/30**，RTT p50 **7.31 ms** |
| Wi-Fi | 連上 `MT3600BE`（RSSI −14）、IP `192.168.8.194` |
| boot log | 乾淨（冇 raw `B0x`／`EVT`／`W[...]`） |
| build／host test | 1.2 MB ✔／全綠 |

**環境注意**：另一條線改過 IDF 本體 `components/esp_wifi/remote/Kconfig.remote`
（`ESP_WIFI_REMOTE_IN_IDF` default y→n）。repo 層已用 `CONFIG_ESP_WIFI_REMOTE_ENABLED=n` 擋住，
建議還原 IDF 那個改動，避免影響同一部機的其他 IDF 專案。

<a id="7-587"></a>

### 7.587 2026-12-05（Display M1：通用 SPI／QSPI 驅動＋ST7789＋LVGL 首次上板；Control-Panel-F）

**背景**：用家正式建立 Control-Panel-F 項目，兩件未跑通的事：LVGL UI 同 SPI 顯示。今輪完成 **M1**：
驅動＋面板＋LVGL＋上板；UI 設計系統 v1 已在前一步落地（`ui_design/`，commit `45d2b3c`）。

**架構（四層，driver 唔綁 LCD）**
- `driver/drv_spi`：通用 bus（1/2/4/8 data 由 `wiring.SPI.list[].GPIO.data[]` 自動）＋device（CS／DC）；
  `nc_spi_dev_cmd()`（cmd＋params）／`nc_spi_dev_frame()`（RAMWR＋像素，自動分 chunk≤32 KB）；
  線寬協議自動：1-lane＋DC＝4-wire；2/4/8-lane 冇 DC＝QSPI（`0x02`／`0x32`＋24-bit addr）。
  舊 `nc_spi_drv_*` 留作 LED 後端相容層。
- `driver/drv_tft`：panel-agnostic；`nc_tft_drv_*`（install／init／window／draw_bitmap）＋
  `nc_tft_panel.c` 的 ST7789 variant 0–3 表（照舊專案真機值）。
- `components/display/display_task`：LVGL 9.6.0（managed component，只有 `display:true` 的 project
  才 fetch／編）；partial 40 行 ×2 internal DMA buffer；RGB565 BE swap；5 ms 節拍；`NC_TASK_AUTO_REG`。
- 配置：`wiring.TFT`（腳位）／`driver.json:TFT`（profile／尺寸／rotation）／`project.json display:true`
  （CMake gate `NC_DISPLAY`）／`ports/_panels/ST7789.json`（硬體事實，board.py 驗證）。
  TFT 四支腳由 `PIN.list` 搬去 `TFT.GPIO`，B04 claim owner=`display`。

**驗證（Control-Panel-F、IDF v6.1.1、macOS）**

環境：`fw=5740c76`（image app `cc73618d`）、`idf=v6.1.1-dirty`（本機 IDF 本體有前次留下的 Kconfig 改動，見 §7.586）、board MAC `68:ee:8f:41:98:30`。

| 閘門 | 結果 |
|---|---|
| build | ✔ **1.1 MB**（0x110010，+380 KB vs 716 KB 純 NC4）、0 warning |
| host test | ✔ 全綠（33 支；新增 `panel_test` 15 項＋`cfgstruct_test` TFT 7 組） |
| 面板 init | `drv_tft: init 完成：variant 0、invert 0、UI 320x240` |
| 顯示就緒 | `display: 顯示就緒：ST7789 320x240、LVGL partial 40 行、double buffer 25600 B` |
| `status display` | `en=1 profile=ST7789 320x240 rot=90 madctl=0x60 qspi=0 draws=363 px=1,096,488 fail=0 flush_fail=0` |
| `status cfg.act` | `run_en=5 run="pin,sdio,spi,tft,usb"`、`match=1` |
| 45 s soak（console） | 0 panic／0 WDT；`ui: fps 197 draws 300 px 913,104 flush_fail 0` 連續 |
| 資源 | static bss 173,760 B（含 LVGL pool 96 KB＋draw buffer 2×25.6 KB）、data 39,691 B；
  display task stack 6,144 B（HWM 1,740 B）、core1、prio 5；開機 internal heap 89,403 B |
| 未驗 | 畫面顏色／方向（要人眼）、QSPI 面板（冇硬件）、async flush（M1b）、旋鈕輸入（M2） |

**今輪踩過／修正的坑**
1. `display_task` 要 `WHOLE_ARCHIVE`：任務 constructor 自我登記，冇 WHOLE_ARCHIVE 會被 linker 丟掉
   （image size 唔變，第一次就中）。
2. `drv_tft` 公開標頭用 `nc_spi_bus_cfg_t` → CMake 要 `REQUIRES drv_spi`（PRIV 唔 propagate）。
3. S3 `uint8_t rotation` 同 270 比較／switch case 270 → `-Werror` type-limits；先轉 int。
4. `lv_obj_remove_flag`／`lv_obj_set_flag` 在 LVGL 9.6 deprecated → 用 `lv_obj_set_scrollable()`。
5. 上板流程：esptool flash 完 USJ 會停 download mode（`boot:0x3 DOWNLOAD`）→ 一定要
   `--after watchdog-reset`；`NC4` 廣播 STATUS 預設 DROP → 要 `--addr 0x9830` 單播。
6. `fs_format` 重 seed（換 project／舊 `/data`）後 display 任務才由 tasks.json 以 level=4 起。

**文件**：[`tft-display.md`](../03_notes/tft-display.md)（設計全文）、
[`driver-config.md`](driver-config.md) §2.5（設定章）、
[`display-lvgl-plan.md`](display-lvgl-plan.md)（M1b／M2／M3 分期）。

<a id="7-588"></a>

### 7.588 2026-12-06（Display M2：JSON UI runtime＋FAT 熱載入＋真機中文字型；設計↔C 正式分離）

**背景**：M1（§7.587）只係英文 demo 頁；用家定案「設計↔代碼分離」路線（JSON spec＋具名 action／binding）。
今輪把 `ui_design/` 變成**真 source of truth**：firmware 只做解釋器，改版面／文字／顏色**唔使 rebuild**。

**實作**
- `components/display/display_task/nc_ui_spec.c`：spec v1 → LVGL 9.6。
  widget：screen／obj／label／icon／switch／bar／arc／button；style token（theme colors／radii／字級／focus）；
  bind text（單 key 或 `{fmt,args}` + `state:` 前綴）／checked／value；on_change／on_press → 具名 action；
  nav 焦點外框；`update.every` 套 bindings 節流；未知 type／token／key／action 大聲報錯（唔靜默）。
- `nc_ui_data.c`：10 個 binding key（fw／idf／heap／uptime／frame_ms／dev.id／dev.mac／wifi enable／ssid／hostname；
  network.json 未型別化，UI runtime 自己讀 `/data/config/network.json`）＋3 個 action（`wifi.toggle` 示範、
  `ui.reload` 熱載入、`page.enter` M3 預留）。
- 設計資料：`ui_design/{theme,icons,pages}.json`＋兩顆真機 `.bin` 字型以 **binary EMBED** 入 firmware；
  FAT `/data/ui/page.json` 有就用（**每秒 stat mtime 自動熱載入**），否則內嵌版（新板一定有畫面）。
- status：`status display` 加 `ui{spec,src,page,widgets,bind,reloads,errors,events}`。

**驗證（Control-Panel-F、IDF v6.1.1、macOS；fw `f5418c3`、app `98a405e3`）**

| 閘門 | 結果 |
|---|---|
| build | ✔ **1.31 MB**（0x14fa70 ＝ 1,376,880 B；M1 1,115,120 → +261,760 B，主要係兩顆字型）、0 warning |
| boot | B08 594 ms（面板 init＋LVGL＋2 顆 binfont 解析＋JSON UI）；boot 摘要全 ok |
| 字型 | `binfont zh：138,720 B → line 19`、`icon：8,436 B → line 18`（真機 zh_hant_16／icons_16） |
| theme／icons | `theme：13 色／3 radius／4 字級／focus 3+3`、`icons：29 個` |
| spec 載入 | `page settings（embed）：7 widgets、6 bindings、1 nav、update 20 tick、errors 0` |
| **熱載入** | 上傳 5,390 B `/ui/page.json` → `ui.src=embed reloads=0` **→ `src=fat reloads=1 errors=0`**（1 s 內）；刪檔＋reboot 回復 `src=embed` |
| 資源 | static bss **87,456 B**（改 CLIB malloc，冇 96 KB LVGL pool）、data 39,691；
  `h_int 123,631`、PSRAM free 8,242,940（font glyph buffer ~100 KB 落 PSRAM）；
  display task HWM **1,544/6,144**、main **2,116/8,192** |
| 穩定度 | reboot 後 up_s 42→53、`rst=3`（software reset）、draws/fail 穩定；冇 panic／WDT |

**今輪踩過／修正的坑**
1. **main task 3,072 B 爆棧**：display on_start（LVGL＋binfont 解析＋cJSON）喺 main task 跑，
   3 次 panic → boot guard 入安全模式（`安全模式：跳過 display`）。修：project
   `CONFIG_ESP_MAIN_TASK_STACK_SIZE=8192`（3,072→8,192；AGENTS 故障表同類）。
2. **LVGL builtin malloc pool（96 KB）唔夠放 zh glyph bitmap（~100 KB）** → heap 花式崩（TLSF walk）。
   修：LVGL 改 `LV_USE_CLIB_MALLOC`（大 alloc 由 PSRAM 承接）、binfont 靜態載入；
   代價：PSRAM 用 ~129 KB（font），static bss 反而 −86 KB。
3. **binfont from buffer 要 `LV_USE_FS_MEMFS`**（`LV_FS_MEMFS_LETTER=77`）。
4. **FILE 指令係 store-relative**：`/data/ui/page.json` 會變 `/data/data/ui/page.json`；
   正確係 `/ui/page.json`（文件已改正）。
5. 設計 key 用 `state:` 前綴、runtime 用裸 key（`sys.fw`）→ runtime 已 strip。

**未做**：多頁導覽＋旋鈕輸入（M3，`page.enter`／nav 輸入）、`items` 型 binding、
theme／icons／字型熱載入（現時開機讀；`ui.reload` 只重載 page）、7 頁舊 UI 移植。
文件：[`ui-design.md`](../02_guides/ui-design.md)（5 步＋runtime 章）、`ui_design/README.md`。

<a id="7-589"></a>

### 7.589 2026-12-06（Display R1：面板 descriptor 文件化＋`display_renderer` 統一總線；drv_tft 退役）

**背景**：用家定案——面板型號差異只有**初始化指令／顯示指令／模式設定**三類，全部可以用文件表達；
再加一層**渲染器**，所有總線（SPI／QSPI／I80／RGB…）都由它顯示。計劃：
[`panel-descriptor-plan.md`](panel-descriptor-plan.md)。

**實作（新增 `components/display/display_renderer`；移除 `driver/drv_tft`）**
- **panel descriptor v1**：`ports/_panels/ST7789.json`（1,692 B minified）——
  `transport`（spi/i80/rgb/dsi、lanes、dc、QSPI opcode）、`panel`（raw w/h、offset、rotation、
  color order、invert、color_format、init_variant、背光極性）、`madctl`／`colmod` 對照、
  `regs`（CASET/RASET/RAMWR/MADCTL/COLMOD/INV/DISPON…）、`init` 有序列
  （cmd／variant／inv／delay 四種 op；madctl／colmod 值由模式計）、`variants 1–3`、`display.xy_bytes`。
- **工具**：`tools/panel_check.py`（schema／數值／命令可解析／參數長度／腳位唔准出現，
  run_all gate）、`tools/panel_pack.py`（build 時打包成 `nc_panels_gen.c` 內嵌，
  `target_add_binary_data` 以外的新做法；加型號＝加 JSON）。
- **renderer**：`nc_renderer.c`（install／init／set_window／write_pixels／draw_bitmap／背光／統計；
  descriptor↔backend 交叉核對 transport／lanes／dc，唔配就拒絕）、`nc_renderer_panel.c`
  （純 cJSON parser，host test 可編）、`bus_spi.c`（SPI／QSPI backend 包 `nc_spi_bus`）、
  `nc_render_bus.h`（backend 契約：cmd／write_pixels／lanes／has_dc）。
- **FAT 覆蓋**：`/data/panels/<ID>.json` 優先（壞檔 fallback 內嵌＋大聲 log）；`src` 記 `fat`／`embed`。
- **display_task**：改為「SPI backend → renderer → LVGL」；色彩格式轉換（LE→BE）搬入 renderer；
  `status display` 改 key：`panel`／`src`／`fmt`（新增），保留 w/h/rot/madctl/qspi/draws/fail/ui。
- **測試**：`panel_test` 重寫成「pack 表＋JSON→struct＋ST7789 真值＋負面案例」24 項全 PASS；
  run_all 加 `panel_check` gate（33 支不變）。

**驗證（Control-Panel-F、fw `75d1452`／app `36ba0d94`；board config 未改）**

| 閘門 | 結果 |
|---|---|
| build | ✔ **1,384,336 B（1.32 MB）**、0 warning（vs M2 1,376,880，+7,456 B：renderer 邏輯＋1.7 KB descriptor − drv_tft 表） |
| host | `panel_test 24/24`；`panel_check PASS`；run_all 全通過（當時 33 支） |
| boot | `bus_spi: SPI backend 就緒（1 線）` → `renderer: panel ST7789 來自內嵌 pack（1692 B）` → `raw 240x320、rotation 90、UI 320x240、MADCTL 0x60、fmt 1` → `init 完成 variant 0`；B08 **601.82 ms**；main HWM post-boot **2,084／8,192** |
| status | `en=1 panel=ST7789 src=embed w=320 h=240 rot=90 madctl=96 fmt=1 qspi=0 draws=6 px=76800 fail=0`；`ui spec=1 page=settings 7 widgets 6 bind errors=0` |
| **FAT 覆蓋** | 上傳 3,471 B `/panels/ST7789.json`（改 `color_format`=RGB565_LE）→ reboot：`src=fat`、**`fmt` 1→0**（同一 firmware，行為由檔案決定）；刪檔＋reboot → `src=embed`、`fmt=1`、`draws=6 fail=0` |
| 資源 | static bss **90,304 B**（+2,848：renderer/core＋pack 表）、data 39,691、heap ~120.6 KB |
| 穩定 | 多次 reboot：`draws=6`、`fail=0`、UI spec errors=0、冇 panic／WDT |

**設計取捨（已寫入文件）**
1. **descriptor vs board config**：`driver.json:TFT.rotation/color_order/invert/init_variant` 係 board override
   （同一面板唔同外殼方向）；descriptor 係型號預設。FAT 測試改 rotation 冇效係預期（被 board override），
   改 `color_format` 才見到（冇 board 欄位）——已寫入 `tft-display.md`／`_panels/README.md`。
2. **面板唔可以喺 descriptor 寫腳位**：`panel_check` 直接擋；腳位永遠 `wiring.json`。
3. **backlight_active 放 descriptor**（面板／背光驅動極性係面板事實）；RST／BL GPIO 由 renderer 管。

**踩過的坑**
- CMake component build 有 **script mode**（`component_get_requirements`），`file(GLOB CONFIGURE_DEPENDS)`
  喺 script mode 會 fatal → 要 `if(CMAKE_SCRIPT_MODE_FILE)` 分開。
- `nc_renderer_panel.c` 用 `strtol` 要 `#include <stdlib.h>`（host `-Werror` 直接擋）。
- parser struct 漏咗 `madctl_rot`／`bgr_bit`／`colmod_*` 欄位（header 補回）。
- C 字串內 JSON 引號寫法：`\\"` 會爆 syntax，正確係 `\"`。
- 新 panel pack 用 **generated source**（`nc_panels_gen.c`）唔用 `target_add_binary_data`：
  未知檔名嘅符號名唔 predictable；packer 生成 C 表可以「加 JSON＝加型號」。

**未做**：I80 backend（R2，契約已預留 `NC_RENDER_BUS_I80`）、RGB／DSI（R3）、read-ID 自動選型號
（本板 MISO 冇接）、descriptor 熱載入（現時開機讀）、offset／QSPI 硬件實測、舊專案 9 個控制器表移植。
文件：[`panel-descriptor-plan.md`](panel-descriptor-plan.md)、[`tft-display.md`](../03_notes/tft-display.md)、
[`driver-config.md`](../02_guides/driver-config.md) §2.5、`ports/_panels/README.md`。

<a id="7-590"></a>

### 7.590 2026-12-06（Display R1b：renderer 總線無關性 host 驗證——mock backend／mock HAL 50 項）

**背景**：R1（§7.589）只喺真機驗 SPI；但目標②係「所有總線經同一個 renderer」。喺 I80 硬件未到之前，
     先要證明 renderer **唔依賴 SPI 特性**，否則之後加 backend 只係「似係」通用。做法：host test 用
     mock backend（實作 `nc_render_bus_ops_t`）＋mock HAL（GPIO／delay stub）直接跑**真**
     `nc_renderer.c`＋parser＋descriptor pack，逐條核對面板命令。

**實作**
- `tools/hosttest/renderer_test/`：
  - `main.c`：mock bus 記錄 cmd／params／pixels；50 項檢查。
  - `stubs/`：`esp_err.h`／`esp_log.h`／`driver/gpio.h`／`freertos/FreeRTOS.h`／`freertos/task.h`＋
    `hals.c`（gpio_set_level／vTaskDelay 記帳）。
  - `run.sh`：先 `panel_check`＋`panel_pack`，再編真 renderer／parser／pack 表＋cJSON；`-Wall -Wextra -Werror`。
- run_all 加 `renderer_test`（**34 支**）。

**驗證（50/50 PASS）**
| 類別 | 驗咩 |
|---|---|
| install／getters | panel id／src=embed、view 320×240（rotation 90）、MADCTL 0x60、fmt=RGB565_BE、qspi=false |
| init 序列 | SLPOUT 0x11、MADCTL 0x36=0x60、COLMOD 0x3A=0x55、inversion（invert=0 → 0x20、冇 0x21）、DISPON 0x29、全屏 CASET 0..319／RASET 0..239 |
| GPIO／delay | RST pin13 最後 high、BL pin10=active(1)、有 GPIO 動作、delay 累計 ≥270 ms |
| 模式 override | rotation 0 → view 240×320、MADCTL 0x00；BGR → 0x68（0x60|0x08）；init_variant=1 → 展開 0xB2 5 B／B7／BB／C0／C2／C3／C4／C6／D0；invert=1 → 0x21 |
| draw | 2×2 @(2,3)：CASET 2..3、RASET 3..4、RAMWR 0x2C＋8 B、**LE→BE swap**（0x12,0x34→0x34,0x12）、draws=1／pixels=4、fail=0、越界拒絕 |
| 交叉核對 | QSPI mock（4 lanes／冇 DC）vs 1-line descriptor → **拒絕**；lanes 唔配 → 拒絕；一致才 install |

**意義**：renderer 對總線嘅唯一假設＝`nc_render_bus_ops_t` 契約（cmd／write_pixels／lanes／has_dc）；
     SPI 只係其中一個 backend。下一次加 I80 backend 只要實作同一契約＋descriptor `transport.kind=i80`，
     唔使改 renderer／display_task／LVGL。

**踩過的坑**：`nc_renderer.c` 用 `malloc` 但漏 `<stdlib.h>`（host `-Werror` 直接擋；firmware 靠 transitive
     include 冇事，證明 host test 有價值）。

<a id="7-591"></a>

### 7.591 2026-12-06（Display R2：I80 backend 接入同一 renderer＋TFT bus_kind config 鏈；真機待 I80 面板）

**背景**：目標②要求「SPI／QSPI／I80 都經同一個 renderer」。R1 只做 SPI；今輪加 I80 backend，
     renderer／display_task／LVGL 一行都唔使改（照 `nc_render_bus_ops_t` 契約）。

**實作**
- **`drv_i80` 面板支援（之前只係 LED lane）**：
  - 新增 `nc_i80_drv_tx_param(lcd_cmd, params, n)`：esp_lcd `tx_param`，同步（等哂 inflight）、
    可 0 param（SLPOUT／DISPON 呢類冇 data phase）；DIRECT 版明確回 false。
  - install 由「hardcode cs=-1、dc_levels 全 0」改成用 cfg 的 `cs_pin`／`cmd_bits`／
    `dc_levels`／`cs_active_high`（LED 既有 caller 冇填＝同以前一樣，無行為變化）。
- **`display_renderer/bus_i80.c`**（公開 `nc_render_i80.h`）：
  - cmd → `tx_param`；pixels → 分 `slot_bytes` chunk 入 DMA 槽，首 chunk `submit_cmd(ramwr)`、
    其後 `submit_cmd(-1)` 純資料，逐 chunk poll `slot_done`（1 s timeout）。
  - ops 帶 `kind=I80`、`lanes=bus_width`、`has_dc=true`；install 驗 8/16-bit、wr/dc/pclk；
    `CONFIG_NETCORE_PIXEL_I80_DIRECT` 明確 NOT_SUPPORTED（LED 直驅版冇面板命令相位）。
- **config 鏈**：`nc_tft_cfg_t` 加 `bus_kind`（`NC_TFT_BUS_SPI`／`NC_TFT_BUS_I80`）；
  `wiring.json:TFT.bus.type` 收 `spi`（index→SPI.list）或 `i80`（index→I80.list，data/wr/dc/freq
  由 I80 段、cs/rst/bl 由 TFT.GPIO）；`cfg_load` 驗 list 存在＋I80 齊 8 data／wr／dc；
  `ncportgen` 生成 `.bus_kind`；`board.py` 驗 i80 wiring；`display_task` 按 bus_kind 揀 backend。
- **descriptor**：新增 `ports/_panels/ST7796.json`（I80 8-bit、320×480；init 由舊 class 搬，
  標明**未實機驗**）。`panel_check` 加 i80 規則（lanes 8/16、dc 必須 true、qspi 忽略 warn）。
- **host tests**：
  - `renderer_test` 加 ST7796 mock-I80：同一 renderer 完成 init（SWRESET／SLPOUT／MADCTL／
    COLMOD／F0／gamma／DISPON）、全屏 CASET/RASET、draw＋BE swap → **71/71**；
    SPI↔I80 descriptor/backend 交叉錯配 → 拒絕。
  - 新 `i80_backend_test`（stub `nc_i80_drv`＋時鐘）：10 B → 4+4+2 chunk、首筆 RAMWR、
    data 內容、tx_param／submit 失敗、DMA timeout、參數驗證 → **22/22**。
  - run_all **35 支全綠**。

**驗證（Control-Panel-F＝SPI，I80 只到 compile／host；fw `3c3cccf`／app `e4635b5c`）**

| 閘門 | 結果 |
|---|---|
| build | ✔ 1,400,592 B（+16,256：drv_i80＋esp_lcd I80 拉入 display project；分區 65% 剩）、0 warning |
| host | cfgstruct 236/236、renderer 71/71、i80_backend 22/22、run_all **35 支** |
| SPI 回歸 | 真機：`en=1 panel=ST7789 src=embed 320×240 rot90 madctl=96 fmt=1`、`draws=6 fail=0`、`ui spec errors=0`、heap 119,067 |
| I80 路徑 | host：descriptor→renderer→backend 全鏈（命令序列／chunk／timeout）；**未上真 I80 面板** |

**未做／下一步**：R3 RGB／DSI backend（P4 等）、read-ID 自動選型號、I80 真機面板驗證
（要有面板＋8/16 data＋WR／DC 接線；屆時只改 `wiring.json:TFT.bus`＋`I80.list`，唔使改 C）、
descriptor 熱載入、舊專案 9 個控制器表移植。

<a id="7-592"></a>

### 7.592 2026-12-06（Display P1：LED 式緩衝管線——LVGL flush 只入環、stage 效果器鏈、renderer 只認 buffer；已上板）

**背景**：用家定案「參考 LED 做法，完全透過緩衝區傳遞，分幾層渲染，renderer 只需要知道傳遞過來的
緩衝，其他處理像效果器一樣處理完傳遞過去」。之前（R1/R2）LVGL flush 係直接 `nc_renderer_draw_bitmap`
同步出 panel，renderer 仲負責 byte swap；今輪改成 buffer 管線。

**實作**
- **`components/display/display_pipeline/`**（新 component）：
  - `nc_disp_q`（純 C）：tile 環——header 32 B（seq／ts／x/y/w/h/stride/fmt/bytes）＋payload
    offset 64；SPSC、嚴格 FIFO、seq 由 1 遞增；環滿唔覆蓋、`begin` 回 NULL；`commit` 發布。
  - `nc_disp_stage`（純 C）：效果器契約——只收 `(frame,payload)`、in-place、唔准 malloc／IO／改幾何；
    builtin `fmt`（RGB565 LE↔BE＋更新 f->fmt）、`brightness`（per-channel LUT，100%=no-op）。
  - `nc_disp_pipeline`（IDF glue）：配置環（3 格 × 12,864 B internal DMA；OOM 先 fallback PSRAM＋log）、
    生產者背壓（200 ms deadline）、stage 逐個計時、帳面（puts／cons／drops／waits／fill／stage_us／out_us）。
- **display_task**：LVGL flush 只 `copy + commit`（另加 fallback：管線建唔到先同步直送，明示 status）；
  新增第二個 loop `display_out`（prio 6、stack 4096）＝消費者 `next → run_stages →
  nc_renderer_submit → release`，commit 用 task notify 叫醒；UI loop（5 ms）同輸出 loop 重疊。
- **renderer**：`nc_renderer_draw_bitmap()` 移除，改 `nc_renderer_submit(const nc_renderer_frame_t*)`
  （buffer＋rect＋format）；**唔再 swap／轉格式**；format 同 panel descriptor 唔配 → `INVALID_ARG`。
- **status display** 加 `pipe{en,slots,payload,puts,cons,drops,waits,fill,stage_us,out_us,fail}`。

**驗證（Control-Panel-F、ST7789；fw `d0d98c1`／app `40022a4c`）**

| 閘門 | 結果 |
|---|---|
| build | ✔ **1,404,832 B**、0 warning |
| host | 新 `disp_pipeline_test 32/32`（環 FIFO／背壓／重入、fmt／brightness／鏈）；`renderer_test 72/72`（submit 語義、格式唔配拒絕）；`i80_backend_test 22/22`；run_all **36 支** |
| 靜態頁 | `pipe.en=1 slots=3 payload=12800；puts=12 cons=12 drops=0 waits=0 fail=0`；`draws=12 px=76800 fail=0`；stage avg **150 µs**／tile、out avg **1,935 µs**／tile |
| 動態頁（FAT 熱載入 uptime binding） | `fps=1`、puts／cons 逐幀同步增加、`drops=0`、ui errors=0（證明 UI 生產／輸出重疊真實運行） |
| 資源 | heap **100,863 B**（LVGL buffer 25.6 KB＋tile ring 38.6 KB）、bss 90,960 B；LVGL partial 20 行 |
| 回歸 | 中文 settings 頁正常；刪 `/ui/page.json`＋reboot 回復 embed；`status` 全 key 正常 |

**踩過的坑**
- 加第二個 loop 只改 `s_loops[]`、漏改 task `.nloops=1` → 只有生產者 loop，環即刻滿、
  真機 log `顯示環滿`；改 `sizeof(s_loops)` 後正常（呢個坑一定要由 status／log 抓，靜態睇 code 好易漏）。
- LVGL partial mode 會 `layer_reshape_draw_buf`（stride = area 寬），所以 flush callback 可以線性 copy；
  之前擔心「area 窄過 display 寬」嘅 stride 問題唔存在。
- renderer 唔再轉格式 → stage 一定要喺 submit 前轉好；renderer 會驗 format，唔配就大聲拒絕。

**未做（P2/P3）**：stage 由 config 揀、γ／dither／invert／overlay 合成、async SPI DMA（DMA 完成才還格）、
full-frame／frame pacing／延遲量測、顯示 render 同 pixel render 共用節奏。
文件：[`display-pipeline.md`](../03_notes/display-pipeline.md)、[`display-pipeline-plan.md`](display-pipeline-plan.md)。

<a id="7-593"></a>

### 7.593 2026-12-06（Display P2-a：效果器庫一次過建齊——11 個 stage＋53 項 host test）

**背景**：用家要去睡，指示「所有你想得到的東西一次建立一次，之後我再思考怎樣組合、怎樣配置」。
今輪把顯示 stage 由 2 個（fmt／brightness）擴充成完整效果庫；**全部 in-place、只食 buffer**，
之後由 config 揀鏈（未做配置）。

**新增 stage（`display_pipeline/nc_disp_stage`）**
| stage | 參數 | 實作 |
|---|---|---|
| `brightness` | percent 0–100 | 每通道 5/6/5 LUT |
| `gamma` | gamma×100（0.2–3.0）、brightness | `pow()` 曲線→LUT |
| `contrast` | percent | 以中點 (16,32,16) 擴張／壓縮 |
| `gain` | r/g/b percent | 每通道增益（tint 亦用此） |
| `posterize` | step（5-bit 單位） | 色階量化 |
| `invert` | — | RGB565 xor，尊重 LE/BE |
| `fill` | RGB565 | 全 tile 填色 |
| `border` | 色／寬／畫面 w,h | 只畫掂到畫面邊緣嘅 tile（tile 局部亦正確） |
| `overlay` | src/w/h/x/y/fmt/alpha | RGB565 alpha 混合＋view-space clip |
| `checksum` | — | 逐 byte 加總＋frames（debug／驗 buffer） |

**驗證**
- `disp_pipeline_test` 由 32 → **53 項全 PASS**：gamma identity／變暗、contrast 0→中灰、gain 50%、
  posterize step8→0xC718、invert（LE/BE）、fill、border 角落／內側、overlay 覆蓋／clip／alpha128、
  checksum sum／frames、fmt→invert 鏈。
- firmware build ✔（+48 B；stage 庫未用嘅由 linker gc 掉）；真機行為不變（仍然 fmt＋brightness100）。
- run_all 仍 36 支（同一支 test 擴充）。

**未做**：config（driver.json `TFT.pipeline` 揀 stage／slots／tile 行數）——下一輪；
overlay 嘅 layer 來源（目前 API 傳 pointer；之後可以接 UI 圖層／OSD）。

<a id="7-594"></a>

### 7.594 2026-12-06（Display P2-b：stage 鏈由 driver.json 配置——FAT 覆蓋＋reboot 即換，真機驗證）

**背景**：用家要去睡：「所有你想得到的東西一次建立，之後我再思考怎樣組合、怎樣配置」。
P2-a 建好 11 個 stage；今輪把「怎樣組合」做成 config：`driver.json:TFT.pipeline`。

**實作**
- `nc_cfg_types`：`nc_cfg_disp_pipeline_t{slots,tile_lines,n_stages,errors,stages[]}`＋
  `nc_disp_stage_kind_t`（fmt／brightness／gamma／contrast／gain／posterize／invert／fill／
  border／checksum），掛在 `nc_tft_dev_cfg_t.pipeline`。
- `nc_cfg_load.apply_dev_tft_pipeline`：parse `pipeline.stages[]`（stage 名＋per-kind 參數），
  未知 stage／超範圍 → `cfg invalid`＋`pipeline.errors`；`slots` 0–6、`tile_lines` 0–24。
- `display_task.build_stage_chain()`：由 config 建 stage pool（LUT 等）；`fmt` target 由 panel
  descriptor 決定（唔准 config 寫）；`border` 用 view 尺寸；缺 config＝預設 `fmt,brightness100`。
  LVGL partial 行數／環格數改用 config（8–24 行、2–6 格），記憶體跟住變。
  `status display.pipe` 加 `lines`／`stages`（名字串）。
- `board.py` 驗 pipeline（stage 名／數值範圍／上限）；cfgstruct_test 加 8 項 pipeline parse 測試。

**真機驗證（Control-Panel-F、ST7789）**
- 預設：`pipe.lines=20 slots=3 stages="fmt,brightness"`、puts=cons=12、drops=0。
- 上傳 FAT `/config/driver.json`（slots 2、tile 16、stages `fmt/brightness80/gamma220/contrast110/checksum`）
  → reboot：`pipe.lines=16 slots=2 stages="fmt,brightness,gamma,contrast,checksum"`、
  puts=cons=15、`waits=4`、`drops=0`、`stage_us≈4.3 ms`、UI `errors=0`。
- 刪 `/config/driver.json`＋reboot → 回復預設 chain／lines20／slots3。
- 含意：效果組合完全係資料；改鏈唔使 rebuild／重燒。

**未做**：overlay 的 layer 來源（現時 API 傳 pointer；之後接 UI 圖層／OSD）；
stage 熱載入（現時 reboot 生效，因為 tile_lines 影響 LVGL buffer 配置）。

<a id="7-595"></a>

### 7.595 2026-12-06（UI 多頁：9 頁設計＋page packer＋多頁 runtime；真機逐頁切換驗證）

**背景**：用家「或許你可以試試八七頁都做齊」。今輪把舊專案 registry 嘅頁面一次過做成
JSON 設計頁（launcher＋8 頁），並把 runtime 由單頁升級做多頁導覽。

**實作**
- **頁面**（`ui_design/pages/`，全部 validator PASS）：
  - `launcher`（8 個功能卡，`{"action":"page.enter","arg":...}`）
  - `settings`（真數據，原有）
  - `control_panel`／`pixel_controller`／`pixel_lab_rgb`／`pixel_lab_apa`／`pixel_lab_pca`／
    `now_setting`／`remote`（設計版；子系統未編 → 頁面老實寫「未啟用（設計版）」，
    用 `pixel.available` 等 key，唔造假數據）
  - 每頁有頭／返回 button（`page.back`）、banner、卡片；320×240 幾何＋字型覆蓋全部 validator PASS。
- **`tools/ui_page_pack.py`**：`project.json pages[]` → `nc_ui_pages_gen.c`（id→JSON 表＋start page）；
  display_task CMake 自動生成（script mode guard）；**加頁＝加 JSON＋project.json 一行**，唔使改 CMake／C。
- **runtime（nc_ui_spec）**：單頁 → 多頁
  - `nc_ui_load_page(id)`：FAT `/data/ui/pages/<id>.json` → 舊 `/data/ui/page.json`（settings 相容）→ 內嵌 pack；
  - 開機頁：FAT `/data/ui/start`（純文字，dev）→ `project.start`；
  - action 支援 arg：`on_press` 可以係 `{"action":"page.enter","arg":"x"}`；`page.enter`／`page.back`
    有 history（8 層）；`nc_ui_exit()` = back；
  - 熱載入：watch 當前頁 FAT 路徑 mtime；`/data/ui/start` 有變 → 1 秒內切頁（dev／自動化用）；
  - `nc_ui_data` 新 key：`ui.page`／`net.links`／`pixel.available`／`now.available`／
    `pca.available`／`remote.available`；action 簽名加 arg。
- **validator**：`on_press/on_change/on_confirm` 接受字串或 `{action,arg}`；`page.enter` arg 要係
  已存在 page（延後到全部 page 載入後驗）；button radius token／preview 修正；缺字修正（設計稿→設計版等）。

**驗證**
- `ui_spec.py check`：**9 page(s)、0 error、0 warning**；baseline 更新；9 頁 PNG preview（真機字型）。
- host：run_all 36 支；cfgstruct 243/243；board/preset gates PASS。
- 真機（fw `902e0ea`／app `8f47a639`）：開機 `page=launcher pages=9 widgets=8 errors=0`；用 FAT `/ui/start` 逐頁切換
  settings／control_panel／pixel_controller／pixel_lab_rgb／pixel_lab_apa／pixel_lab_pca／
  now_setting／remote → **全部 errors=0、widgets/bind 正確**；返回 launcher；`pipe cons=137 drops=0`。
  清 `/ui/start`＋reboot 回復 launcher。

**未做**：旋鈕輸入（ENC 41/42＋btn GPIO1 有接，但 driver／event mapping 未做；所以暫時用
`/ui/start` dev 檔切頁做自動化）；`items` binding；頁面內容要等子系統（pixel／ESP-NOW）移植後接真數據。

<a id="7-596"></a>

### 7.596 2026-12-06（ENC 旋鈕輸入：hardware typed＋ISR driver＋UI 事件映射；真機 init 驗證）

**背景**：UI 9 頁已做齊，但冇實體輸入（之前靠 FAT `/ui/start` dev 檔切頁）。板上有旋鈕：
A=41／B=42、confirm=2（encC）、back=1（btn）。今輪把 ENC 由「wiring 鏡子」變 typed＋driver。

**實作**
- **config 型別化**：`nc_enc_cfg_t{enable,a,b,confirm,back,invert,steps}`＋`nc_hardware_cfg_t.n_enc/enc[]`；
  `apply_enc` parse `ENC.list[].GPIO{a,b,confirm,back}`；未知／同腳 → invalid；由 untyped 名單移除。
- **wiring／生成／驗證**：Control-Panel-F 的 `encC`(2)／`btn`(1) 由 `PIN.list` 搬入
  `ENC.GPIO.confirm/back`（PIN 清空），避免兩層 claim 同腳；`ncportgen` 生成 `.n_enc/.enc`；
  `board.py` 加 `_check_enc`（a/b 必填、唔同腳、重複 claim、steps 1–4）；hwcheck claim `enc` 四支腳。
- **`drv_enc`（新 component）**：A/B any-edge ISR＋4-state 表（`nc_enc_decode_step`）；
  按鈕 negative-edge＋30 ms debounce latch；API `take_delta/confirm/back`、edges/presses 帳面。
- **display_task**：由 `hardware.enc[0]` install；UI loop 每 tick 消費 → 轉＝focus、
  confirm＝`nc_ui_confirm`、back＝`nc_ui_exit`；`status display.input{en,edges,presses}`。
- **UI**：settings 加返回 button＋nav；launcher 卡可 confirm 進入；所有 detail 頁 back button 可 confirm/返回鍵。
- **host test**：新 `enc_test`（解碼表正/反 4 步、跳 step=0、對稱、invert/steps）**11/11**；
  cfgstruct 加 ENC parse 4 項 → **247/247**；run_all 加 enc_test → **37 支**。

**真機驗證（Control-Panel-F、fw `8b2b8ab`／app `f722f03e`）**：boot `drv_enc` install 成功、
`status display.input.en=1`（edges=0／presses=0，未有人轉）；launcher 8 nav、settings 7 widgets／6 bind、
9 頁 errors=0；hwcheck 四支 ENC 腳 claim 無衝突；pipeline drops=0。實際轉動／按鍵要用家手動試（我冇手）。

**未做**：長按、雙擊、encoder 加速（UI 已逐格 focus）；`steps` 已支援但 UI 未再乘。

<a id="7-597"></a>

### 7.597 2026-12-06（可調背光：LEDC PWM＋slider widget＋旋鈕 edit＋dev action hook；真機驗）

**背景**：控制面板頁之前「亮度 —（未接）」。今輪把背光變真可調，並補 slider widget＋旋鈕編輯模式，
再用 dev action 檔做自動化驗證（冇手轉旋鈕都可以測 action 鏈）。

**實作**
- **config**：`nc_tft_dev_cfg_t.brightness`（0–100、預設 100）；`apply_dev_tft` parse／log；
  `driver.json:TFT.brightness`（FAT 覆蓋＋reboot）。
- **renderer LEDC PWM**：install 時對 `TFT.GPIO.bl` 試 LEDC（5 kHz、10-bit、timer/channel 自動避衝突）；
  失敗 fallback GPIO 兩級（log／status 明示）。API `set_brightness/brightness/pwm_backlight`；
  `backlight(on)` 用 bl_pct；`status display.bright/pwm`。
- **UI slider**：新 widget type `slider`（style color/track/knob、bind.value、on_change 傳當前值做 arg）；
  nav kind slider；edit 模式：confirm 進入（warning 外框）、`nc_ui_adjust` 轉改值並觸發 on_change、
  confirm 退出、返回鍵先退出 edit；`nc_ui_editing()`。
- **action**：`brightness.set`（arg 0..100 → renderer）；`disp.brightness` binding key。
- **dev hook**：FAT `/data/ui/action`（`"action [arg]"`）1 秒內觸發具名 action，方便自動化／demo。
- **頁面**：control_panel 亮度卡換真 slider（bind disp.brightness、on_change brightness.set）＋% 標籤。
- **validator/preview**：支援 slider（幾何／token／預覽描繪）。
- **host**：renderer_test 加 LEDC stub 驗 PWM（brightness 40 → duty 409、off→0、backlight 回 40%）78/78。

**真機驗證（Control-Panel-F、fw `bd24737`／app `8357f058`）**
- boot：`bright=100 pwm=1`（LEDC 成功）、launcher errors=0。
- `driver.json:TFT.brightness=40` FAT＋reboot → `bright=40`；刪檔 reboot → 100。
- dev action `brightness.set 40` → `bright=40`（真 PWM 變暗）；`brightness.set 100` → 100。
- dev action `page.enter remote` → page=remote、history=1、widgets=5、errors=0；`page.back` → launcher/history=0。
- 清 `/ui/action`、`/ui/start`；pipeline drops=0。

**未做**：亮度持久化（runtime action 只改 RAM；要重開機保留就寫 config／NVS）；長按手勢；
`items` binding；async DMA。

<a id="7-598"></a>

### 7.598 2026-12-06（Theme／icons 熱載入＋dark 示範＋長按返回 Home；真機驗）

**背景**：UI 設計層之前只熱載入 page；theme／icons 要 reboot 才換。今輪令 theme／icons 都熱載入，
並補長按返回鍵回 Home，方便用家起身直接試風格切換。

**實作**
- **theme／icons 熱載入**：`nc_ui_spec` init 記 FAT mtime；tick 每秒睇 `/data/ui/theme.json`／
  `/data/ui/icons.json`（有變或出現／消失）→ `load_theme_icons()`＋rebuild 當前 page；
  parse 失敗保留舊主題（log 明示）。`ui.reload` action 亦改為 full reload（theme＋page）。
- **status**：`display.ui.theme`（例 `traework`／`traework-dark`）。
- **dark 示範**：`ui_design/theme_dark.json`（同 schema，只改 13 色）；baseline 收錄（15 檔）。
- **長按 Home**：`drv_enc` 加 `nc_enc_drv_poll(now)`（按住 ≥700 ms latch confirm／back，
  bit flags）；UI loop 長按 back → `nc_ui_home()`（清 history、載入 start page）；
  `page.home` action（dev action / 將來 UI 都可以用）；status `input.longs`。
- **validator／baseline**：theme_dark 入 baseline；`page.home` action 入 actions.json。

**真機驗證（Control-Panel-F、fw `5dfc279`／app `47f55ec3`）**
- boot：`theme=traework`、9 頁 errors=0、`input.longs=0`。
- 上傳 `/ui/theme.json`（dark）→ 1 秒內：`theme=traework-dark`、errors=0、draws 12→24、
  puts/cons 24、drops=0（真 dark 畫面）。
- 刪 `/ui/theme.json` → 回復 `theme=traework`、draws 36。
- dev action `page.enter settings` → page=settings history=1；`page.home` → launcher history=0、errors=0。
- 清 dev action 檔。

**未做**：字型熱載入（fonts 仍內嵌；`.bin` 大，另議）；亮度持久化；`items` binding；
async DMA。長按實際手感要用家試。

<a id="7-599"></a>

### 7.599 2026-12-06（字型熱載入：FAT `.bin` → binfont＋rebuild；順手修 action 綁定累積 bug）

**背景**：theme／icons 已熱載入，但字型仍內嵌（換字型要 rebuild）。今輪令
`/data/ui/fonts/*.bin` 可以熱載入；測試期間發現並修好一個潛伏 bug（action 綁定表累積）。

**實作**
- `create_font()`：先試 FAT `/ui/fonts/{zh_hant_16,icons_16}.bin`（讀入 buffer → `lv_binfont_create_ex`
  static load → free buffer），冇就用內嵌；記 `from_fat`。
- `reload_fonts_and_page()`：建新 zh／icon → 成功先 swap 指標 → `load_page_any(當前頁)` rebuild →
  才 `lv_binfont_destroy()` 舊字型（順序錯會 use-after-free）；失敗保留舊字型＋snapshot 防每秒重試。
- tick 每秒 watch 兩個字型檔（有變／出現／刪除）；`status display.ui.font = "zh/icon"`（fat／embed）。
- **bug fix**：`page_reset()` 冇重設 `s_n_action_binds`；每次 page rebuild 都再綁 action，
  累積超過 `UI_MAX_ACTION_BINDS=24` 後 launcher 8 個卡全部報錯（就係之前 font reload 見到
  每次都 +8 errors 的 root cause）。已喺 `page_reset()` 清零（舊 widget 已刪，綁定表可重用）。

**真機驗證（Control-Panel-F、fw `9d8896f`／app `212ddcc0`）**
- boot：embed/embed、errors=0。
- 上傳 zh 138,720 B → `font=fat/embed`、errors=0、draws↑；再上傳 icon → `fat/fat`、errors=0。
- 刪兩顆 → `embed/embed`、errors=0；reboot 仍 embed/embed、errors=0。
- 期間字型檔上傳中（partial file）watcher 會嘗試 reload，失敗保留舊字型，冇 crash。
- 另：pixel_lab_rgb 頁面測 zh FAT reload errors=0（隔離證實 8 errors 只係 launcher 8 卡 × 綁定爆表）。

**未做**：亮度持久化、items binding、async DMA；字型熱載入嘅記憶體峰值（zh buffer 138KB PSRAM）
未做長時間 soak。

<a id="7-600"></a>

### 7.600 2026-12-06（亮度持久化：走 nc_state／NVS，reboot 保留；真機驗）

**背景**：§7.597 嘅亮度 slider／action 只改 RAM，reboot 會回 config 預設。今輪用
`nc_state`（NVS 狀態管理器）持久化，唔用 raw NVS 繞過架構。

**實作**
- `nc_state` 加 `nc_state_load_one(nc_state_t*)`：只讀回單一 NVS 記錄（俾 boot 之後才登記
  自己偏好嘅模組用）；`nc_state_load()` 改為逐個呼叫（行為不變）。
- display_task 新 `include/nc_display_settings.h`＋`nc_display_settings_init/brightness_apply/get`：
  - 開機：`s_bright_saved = driver.json:TFT.brightness` → `nc_state_add("disp.bright", NVS,
    ns display/key bright)` → `load_one`（有值就覆蓋）→ `renderer_set_brightness`（init 前）。
  - action `brightness.set`：renderer 套用 → state set → `nc_state_commit()`（成功才回）。
  - 登記失敗（state pool 滿等）明示 log＋只用 RAM。
- `nc_ui_data`：`brightness.set` 改 call `nc_display_brightness_apply(v, true)`；
  `disp.brightness` key 讀 `nc_display_brightness_get()`。
- `driver.json:TFT.brightness` 定位改為「出廠預設」：NVS 有值時以 NVS 為準。

**真機驗證（Control-Panel-F、fw `6402eca`／app `eba79618`）**
- boot：bright=100（NVS 未有值）、pwm=1、errors=0。
- dev action `brightness.set 40` → bright=40 → **reboot 後仍 40**（NVS 讀回）。
- dev action `brightness.set 100` → bright=100（再 reboot 會係 100）。
- 清 `/ui/action`；pipeline drops=0、頁面 errors=0。

**未做**：明亮度曲線（gamma）持久化、出廠重置 NVS 指令、items binding、async DMA。

---

[← 上一頁](page-05.md) · [索引](../status.md) · [下一頁 →](page-07.md)
