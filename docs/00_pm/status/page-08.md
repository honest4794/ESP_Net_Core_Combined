# status · 第 08 頁 / 共 10 頁（§7.701–§7.800）

> **分頁**：[← 上一頁](page-07.md) · [索引](../status.md) · [下一頁 →](page-09.md)
> **日期**：2026-12-08 – 2026-12-18　｜　**節數**：100　｜　每頁 100 個 §；原封由 `status.md` 切出。

---
<a id="7-701"></a>

### 7.701 2026-12-08（UI＋模式融合：板上「選了就播」；display loop 建立失敗的真因）

**用家要求**：唔係「UI 或模式」二選一，而係兩者融合——UI 的模式卡要真係
控制模式管線，同一塊板驗證。

**先撞到：display 兩個 loop 建立失敗（UI 凍結）**
- `task: loop [display] 建立失敗（stack=6144）`、`[display_out] 建立失敗（4096）`
- 真因：combined 映像（display＋pixel＋content）把**內部 RAM** 用盡（boot 時
  int free 118 KB → display on_start 之後只剩 4.2 KB）；pipeline 3 格 × 20 行
  ＋ pixel 任務就爆。
- 修法：測試 project `driver.json` → `TFT.pipeline = {slots:2, tile_lines:16}`
  （省一格＋每格細 20%）。之後 display loop 正常跑：`draws=30、fps=13`。

**UI → 模式管線（融合）**
- 新 `nc_px_paint_api.h`：`nc_px_paint_request_mode(id, delay_ms)`（同 0x3105
  語義）、`nc_px_paint_current_mode()`、`nc_px_paint_stop()`。
- display 用 **weak symbol**：有 pixel 就真播；產品（冇 pixel）只顯示。
- `cp_confirm` 第二次按 = 套用：寫 NCSTORE `last_mode_id`、3 s 倒數、
  綠點跟「真正播放中」的 mode；目錄／播放中 mode 變了每秒刷新。
- id 命名空間修正：目錄係 `(type<<8)|id`、paint 表係 raw id →
  request 取 low byte、current_mode 回 `0x01xx`。

**板上驗證（最終映像，USB 直刷）**
```
CP confirm：section=0 edit=1
px_paint: UI 請求 mode=260（raw 4）delay=3000 ms
ui_spec: CP 套用 mode 260（3s 倒數，ESP_OK）
（3 秒後）px_paint: 選中 mode：demo_buf（id=4）… 環 mock.prd
```
→ UI 選單真的驅動模式管線，倒數後開播。

**待查**：這個映像經 OTA 會 `esp_ota_end` 驗證失敗（written=size 但 hash 不合），
今次改用 USB `esptool write_flash`（hash verified）繞過；OTA 路徑要另開 bug。

<a id="7-702"></a>

### 7.702 2026-12-08（UI 倒數計時＋指令模式反映；內部 RAM 見底燒到 SD／manifest）

**用家回報（板子 log）**
- `sdmmc_cmd: allocate_dma_buf: not enough mem (0x101)` → SD 讀取失敗
- `FILE_SCAN 完成：0 個檔`、`manifest.ncst` 變 16 B、`sha256 失敗`
- 即係 combined 映像把**內部 RAM** 用盡，連 SD DMA buffer 都分不到，索引被寫成空。

**修法（記憶體）**
- `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=512`（LVGL 物件／細 alloc 落 PSRAM）
- `CONFIG_SPIRAM_MALLOC_RESERVE_INTERNAL=32768`（保證 SD／TFT DMA 有內部 RAM）
- 結果：`h_int` 3,027 B → **45,007 B**；SD 0x101 消失；`FILE_SCAN` 重建 **22 個檔**。

**UI：倒數計時＋指令設定的模式**
- paint API 新增 `nc_px_paint_pending_mode()`、`nc_px_paint_pending_ms()`
  （0x3105 同 UI confirm 走同一條隊）。
- UI 每 250 ms 更新倒數；`mode_count` 顯示「demo_buf 3 s」，中間 label 顯示
  即將播放的模式；倒數中每秒 log 一次（驗證用）。
- 指令設定（0x3105）都會即時反映：UI 顯示同一個倒數、綠點跟播放中的 mode。

**板上實測**
```
A（UI confirm）：
  px_paint: UI 請求 mode=260（raw 4）delay=3000 ms
  ui_spec: UI 倒數 3 s（mode 4）→ 2 s → 1 s
B（指令 0x3105 id=3 delay=4000）：
  ui_spec: UI 倒數 4 s（mode 3）→ 3 → 2 → 1
  px_paint: 選中 mode：demo（id=3）
```

**未解**：OTA `esp_ota_end` 驗證失敗（今次用 USB esptool 直刷）。

<a id="7-703"></a>

### 7.703 2026-12-08（NCMODES 檢視器＋自我取得模式指令＋直接注入目錄）

**用家回報**：WebMaster 的 `ncbin` 對 `/cache/modes.ncst` 報
「magic 唔認得：'NCMODES'」。→ `ncbin.py` 加 `nccatalog`（header＋逐筆
id/name；CRC 檢查），不再報錯；測試 3 條（真機 38 B bytes、CRC 錯、注入檔）。

**用家要求**：用測試指令讓板子**自己**取得模式；以及直接注入 `modes.ncst`
也要顯示。

- 新 `0xF085 MODE_FETCH_SELF`：用同一個 dispatch 表自己發 `0x3101`、
  逐筆 `0x3107`，收 `0x3102`／`0x3108`，整份寫入目錄（source=remote）。
  **踩過的坑**：先 `set_remote_ids`（清名）再問 detail → 答案變空（自己清掉
  自己）；改成**先收齊細節、最後才整份換**。
- 新 `0xF086 MODE_CAT_RELOAD`：由 `/cache/modes.ncst` 重新載入（注入後用）。
- 目錄加 `gen`（每次寫入 +1）；UI tick 比較 gen → 注入後 1 秒內重畫模式卡。

**板上驗證**
```
0xF085 → {"ok":1,"n":2,"named":2,"src":2}
0x3101 → 0x103/0x104；0x3107 → demo / demo_buf；status modes={src:2,n:2}

注入 36 B NCMODES（INJ-A/INJ-B）→ 0xF086 → {"ok":1,"n":2,"src":2}
0x3101 → 0x105/0x106；0x3107 → INJ-A / INJ-B
UI log：模式目錄已更新（gen=2、2 筆）→ 重畫模式卡
（還原：0xF06F → src=1、demo/demo_buf）
```

**測試**：WebMaster 336 passed／1 skipped；host 全過。
**未解**：OTA `esp_ota_end` 仍驗證失敗（用 USB 直刷）。

<a id="7-704"></a>

### 7.704 2026-12-08（`modes.ncst` 消失的真因：FatFS rename 不覆蓋；OTA 也一併回復）

**用家回報**：`/cache/modes.ncst` 在檔案頁看不見（sha256 那個檔）。
**不是搬位**，是 `save_now()` 的原子替換在 FatFS 上失敗：

- FatFS 的 `f_rename()` **不會覆蓋已存在的目標**；失敗路徑先把主檔搬到 `.bak`，
  再 `rename(.tmp → 主檔)` 失敗 → `remove(.tmp)` → 主檔消失（只剩 `.bak`）。
- 另外 fallback 用到已 `free()` 的 `buf`（編譯期抓到）。
- 修法：rename 失敗 → `remove(主檔)` 再試一次 → 仍失敗就 **直接寫**（非原子、
  但保證有檔）；`free(buf)` 移到最後。
- 驗證：`modes.ncst` 38 B 存在；`0xF06F` 再存一次仍是 38 B；重開機
  `modes={src:1,n:2}`；`FILE_SCAN` 後 manifest 22 項 **包含 `/cache/modes.ncst`**。

**OTA「太大」？不是**
- 分區：ota_0／ota_1 各 **4 MB**，映像 1.6 MB → 遠未超出。
- 同一版 **1,599,664 B 經 OTA 成功**（`OTA_END 驗證通過`、`OTA_APPLY → ota_0`），
  重開機跑新映像、`fps 15`、`page control_panel`。
- 之前 `err_end_validate_fail` 應與 catalog 存檔失敗（半寫／rename 失敗）拖累
  flash 狀態有關；存檔修好後不再發生。

<a id="7-705"></a>

### 7.705 2026-12-08（NCSTORE 憑證層文件化＋CP-F 實測；last_good 跟 slot 移位、密碼遮蔽）

**用家要求**：「有一些東西例如 WiFi 密碼、ssid，一次過能儲存多個 ssid 這些好像仍未處理好」
＋「網頁工具要能夠直接讀取現在的情況」。

**這一輪嘅實際工作**（程式主體較早已喺 NCSTORE 線落地；今次補齊行為、修一個真 bug、寫文件）

1. **開機一定讀 DB**：`ph_storage()`（B02）加 `nc_cred_boot()`，**同
   `CONFIG_NETCORE_WIFI` 無關** → 冇編 WiFi 都讀得到、寫得入。
   `status cfg.t` 加 `store_us`。
2. **NC4 寫入介面**：`STATUS_SET`（0x1103）加 `{"wifi":{"cred":{add/del/good/clear/list}}}`，
   回 `STATUS_ACK`（0x1104）帶 `n`／`last`／`ssids`。修 `cJSON_IsTrue()` 唔認數字 1
   （`"clear":1` 靜靜當冇寫）→ 加 `j_truthy()`。
3. **修 `last_good` 指錯（真 bug）**：`last_good` 用 slot 存，但 add／remove 會令
   slot 前移。實測：`[Lab-B(0), Lab-A(1)] last=1` 刪走 slot 0 → `last` 指向空槽，
   `last_good` 變 `""`。修法：重排後用 **ssid** 重新定位（搵唔到才清 `NONE`）。
   host test 新增 §5b 覆蓋「刪前面一組」「刪它本身」「重複 add 移去最後」。
4. **WebMaster 檢視器**：`ncbin.py` 補憑證人讀名（`cred[slot].ssid/pw`、`cred.last`）、
   **密碼一律遮蔽**（`value_text` 唔會有明文）；`NCSTORE` header 顯示 `generation`
   （唔再扮 `n_files`／`src_hash`，value_crc 顯示「呢個格式冇 src_hash 可對」）。
5. **Docs**：`state-storage-format` §13.2／§13.3＋magic 表補 `NCNAMES`＋路徑統一
   `/data/cache`；`wifi-credentials` §8 上板紀錄；`build_and_flash` §5.4 三個坑
   （WebMaster 佔埠／pyserial 開埠＝reset／WSL 要 `IDF_PATH`）。

**CP-F 上板實測**（fw +3280 B，`wifi compiled:0`）

| 動作 | 結果 |
|---|---|
| `add Lab-A-2G` / `add Lab-B-5G` | `n=1` → `n=2`；`/cache/store.ncst` 62 B → 86 B |
| `good Lab-A-2G` | 次序 `["Lab-B-5G","Lab-A-2G"]`、`last="Lab-A-2G"`、93 B |
| reboot | `cred:2`、`creds.ssids:["Lab-B-5G","Lab-A-2G"]`（由檔案載入）✅ |
| `del Lab-B-5G` / `del No-Such` | `n=1` / `ESP_ERR_NOT_FOUND` |
| `clear` | `n=0`、41 B（只剩 `cred.last=NONE`）、`generation 6` |
| 開機成本 | `cfg_us 32024`、`state_us 4188`（fast）、**`store_us 3150`** |
| Web 檢視器 | magic `NCSTORE`、`generation 4`、`cred[0..1].ssid`、pw「已遮蔽」 |

**測試**：host `ncStore_test`（8 節，含新增 §5b）＋全套 **39 個全綠**；
webmaster **326 passed, 2 skipped**；firmware 建置 +3280 B。

**未做**：把 WiFi 編入 CP-F（內部 RAM 唔夠：Wi-Fi 成本 ~147 KB，見
`s3-wifi-budget-2026-12-05.md`）、AP fallback、憑證加密。

<a id="7-706"></a>

### 7.706 2026-12-08（新一塊 CP-F 上板：更新到 HEAD＋模式傳遞／檢測＋兩份 cache 修復）

**新板**：用家換了**第二塊 Control-Panel-F**（冇旋鈕按鈕、有 SD）。實讀：
ESP32-S3 rev v0.2、16 MB flash、8 MB octal PSRAM、USJ、**MAC `58:e6:c5:6a:ea:b4`
（cid `0xEAB4`）**——同舊記錄 CP-F `68:EE:8F:41:98:30` 係兩塊唔同的板。

**環境（本機 Windows）**
- host 工具用 `C:\Python314\python.exe`（pyserial 3.5）；PATH 上的 `python3` 只剩
  Microsoft Store 捷徑（冇裝）→ 全部命令用 `python`。
- 建置照舊在 WSL（**IDF v6.1.1**、`/home/user/esp/esp-idf`）；WebMaster 8011
  （`web.ps1 -Serial COM11 -Port 8011 -NoOpen`）。
- **doctor 閘門修好**：`SPIRAM_MALLOC_ALWAYSINTERNAL`／`RESERVE_INTERNAL` 由
  project 層搬去 `ports/hardware/S3/ESP32-S3-Control-Panel-F/sdkconfig.defaults`
  （硬體事實；project 層只准外接裝置）→ `board.py check` 0 error。
- ModeTest 專案 `--fresh` 建置：image **1,601,024 B（0x186e00）**、0 warning。

**更新 firmware**
- 板上原本 `94dc3a26-dirty`（12-07 16:22）→ USB（USJ）直刷：
  `esptool --before usb-reset --after watchdog-reset write-flash 0x20000 …`，
  hash verified；`fw=effeb097-dirty`、`app=561f9849`。
- `fs_format` 重 seed（ModeTest 內建預置）後：四條 pixel 任務
  `level=4／started=1／loops=1`、display `panel=ST7789 320×240 rot=90 fail=0`。
- **NC4 OTA 經 WebMaster API 成功**（用家要求的路徑）：
  `POST /api/firmware?apply=1&expect_chip=esp32s3`、1,601,024 B、
  **30.6 s ≈ 52 KB/s（USJ）**、`OTA_END 驗證通過（目標 ota_1）` → `OTA_APPLY` →
  重開機正常（`rst=3`、`app=561f9849` 不變）。

**模式傳遞／檢測＋緩存（今次重點）**
1. **先重現乾淨板問題**：淨上傳 `/pixel/modes/demo.json` ＋ `0xF06F` →
   paint 掃到 `mode 3（demo）：1 項`，但 `0x3101` 仍 0 筆、`src=0`、`modes.ncst` 唔出現。
   真因：`nc_px_layer_load_all()` 要 `/pixel/effects` 至少一個 effect 才回 OK →
   `content_reload()` 提早 return，**未行 `modecat_feed_local()`**（note §8）。
   補齊四層（`/pixel/effects` 先用 `0x200C FILE_MKDIR`；上傳 effects／map／modes／registry）
   之後即正常：`0x3101` 3 筆 `0x0101/0x0102/0x0103`、`0x3107` 名
   `breathe／color／demo`、`cfg.modes={src:1,n:3}`、`/cache/modes.ncst` **45 B**（magic NCMODES）。
2. **傳遞**：`0x3105 type=1 id=2 delay=4000` → `UI 倒數 4→3→2 s（mode 2）` →
   `0x3103 id=2 run=1`；UI 經 `0x1401 HW_CTL` 虛擬輸入（enc_delta／VBTN1）操作：
   `CP confirm` → 2×`enc_delta +1` → `CP 套用 mode 259` → 3 s 後 `選中 mode：demo（id=3）`。
3. **修 bug ①（UI 選擇冇落盤）**：`nc_ui_spec.c` 寫 NCSTORE `last_mode` 之後
   **冇 `nc_db_flush()`** → `/cache/store.ncst` 根本唔存在（API 404），重開機即丟。
   補 flush（寫入／落盤失敗都大聲 log）。實測：`NCSTORE：寫入 1 筆、39 B、gen=1`、
   `/cache/store.ncst` 39 B、`cfg.db={n:1,gen:1,dirty:0}`。
4. **修 bug ②（播放中 mode 報 0）**：開機（registry／上次選擇）、`0xF06F` reload、
   registry auto_play 換場全部**冇寫 `s_cur_mode_id`** → 板在播但 `0x3103`／UI 綠點回 0
   （`plan-next-2026-12-03.md` §7.4 早已知）。
   新增 `content_note_mode()`：所有「套用成功」路徑都記錄；fallback 一律回 0。
   同時開機起播次序改為 **NCSTORE 上次選擇 → registry `list[0]` → mode 表第一個**；
   key `NC_MODE_DB_KEY_LAST`（`'MODE'`）搬入 `nc_mode_catalog.h` 兩邊共用。
5. **跨重開機＋跨 OTA 驗證**：
   - UI 套用 demo → reboot → `0x3103 id=3 run=1`（elapsed 5.0 s，證明是用 NCSTORE 上次選擇：
     registry `list[0]` 係 `breathe` id=1）；`cfg.modes n=3`、`cfg.db n=1`。
   - 之後經 **NC4 OTA 換 slot（ota_1）重開** → 仍然 `id=3 run=1`、`cfg.modes n=3`、
     `cfg.db n=1`：**目錄 cache＋上次選擇都跨 OTA／重開機保留**。
6. **WebMaster `flash.py`**：esptool `--after` 由寫死 `hard_reset` 改為
   `usb_reset`→`watchdog_reset`（USJ 硬 reset 會留 download mode，之前燒完 server 連唔返；
   erase-flash 維持 hard reset）。pytest 新增 4 條，全套 **339 passed, 2 skipped**。

**測試**：host `run_all.sh` 全綠（39 支）；firmware build 0 warning（+816 B）；
WebMaster pytest 339 passed／2 skipped。

**工具（tenv）一起修好**：新 firmware 對 FF 廣播 `STATUS_GET` 一律 DROP，
所以 `tools/tenv.py` 之前在這塊板 probe 唔到（board lane 全部 unknown）。改成
先用 `0x100D` 點名拿 cid、之後全部單播；`status tasks` 撞 `block_too_big` 就 fallback
去 `0x1005 SYS_TASK_QUERY`（0x1006 的 `loops` 是整數，要兩種格式都收）；
開 port 改用 `nc4_demux.open_serial()`（避免每 probe 一次就 reset 板）。
本機 `.testenv` 已 `tenv bind ESP32-S3-Control-Panel-F --cid EAB4 --project …ModeTest`，
brief 現在 board／pixel／ota 三條 lane 都 ✔（tests／effect-perf 仍 unknown：`status cmds`
同樣 block_too_big，未做窄查詢 fallback）。

**現時板上狀態（方便下次接手）**
- 跑 `ESP32-S3-Control-Panel-F-ModeTest`（display＋pixel mock＋content），
  `/pixel` 有測試四層（Matrix-Show 樣本＋`demo`），目錄 3 筆、上次選擇 demo（id 3）。
- `/data/ui/start` 寫住 `control_panel`（dev 檔案，開機直接入模式頁；刪掉就返 launcher）。
- 新板冇實體旋鈕：UI 操作靠 `0x1401 HW_CTL`（WebMaster 或 API 虛擬輸入）。

**未做／提醒**
- mode 檔存在但 effects 缺 → 目錄刻意唔更新（避免列出播唔到的 mode）；要試 UI 模式卡就上齊四層。
- 這塊板用 USJ，**唔好**用 `--after hard_reset` 燒（會停 ROM）；server 的路徑已修。
- WebMaster server 同 `tenv probe`／`esptool` 都係 single-owner：輪到工具用之前先停 server
  （或 `POST /api/port/release`）；probe 的錯誤訊息已加提示。

**上板最終狀態（11:36，git `6c39840` clean）**
- 由 clean tree 重建 → **fw `6c398403`、app `b356eaf5`**；image 1,601,024 B、
  sha256 `8e158c6d768c7ab5820f913b4e8f100a6c8c52013ed00fd2f1a20b98f97be495`。
- full flash（0x0 bootloader／0x8000 分割表／0xf000 `ota_data_initial`／0x20000 app，
  `--after watchdog-reset`）→ otadata 回到 **ota_0**（之前 OTA 測試係 ota_1）。
- `/data` 冇清：`0x3103` 仍 `id=3 run=1`（NCSTORE 上次選擇）、`cfg.modes n=3`、
  `/cache/store.ncst` 39 B；UI `page=control_panel`、`draws=30 fail=0 flush_fail=0`、
  `fps=15`、`pipe.drops=0`。
- `tenv stamp`：`env=Windows_.idf idf=v6.1.1 dev_idf=v6.1.1 board=ESP32-S3-Control-Panel-F
  cid=EAB4 fw=6c398403 app=b356eaf5 img=unknown git=6c39840`。
- WebMaster 已 restart 喺 `http://127.0.0.1:8011`（`web.ps1 -Serial COM11 -Port 8011`）。
- 板上 `6c398403` 係由 `6c39840` 建的；之後的 commit（`7c7df3b` 等）只改 `tools/`／docs，
  firmware 內容一樣 → `tenv brief` 若提「fw ≠ 工作區 rev」係預期，唔需要重建。

<a id="7-707"></a>

### 7.707 2026-12-08（旋鈕「步數」記錄：對齊舊專案 enc_pos；`display.input.pos`＋每步 log）

**用家問**：「有步數的記錄嗎」→ 去 `mp_Net-Core` 睇原始行為。

**原專案實際做法（`mp_Net-Core`）**
- `slave/tasks/control_panel.py:67`：`log_schema = ["enc_pos"]`；`TaskManager.finalize()`
  會把 slot 註冊入 `log_service`（fast log buffer，數值唔經 Python 物件）。
- 每次 detent：`pos = self._enc.value()`、`step = ±1`、`self._lw_ex(0, pos)`、
  即時 log `[CP] enc_delta={:+d} pos={}` → **累計位置喺 log 直接睇得到**。
- 另一路徑 `slave/tasks/hw_sample_task.py:26`：`log_schema=["hw_enc0","hw_pin_btn"]`；
  `hw_manager.sample_inputs()` 用 `_enc_last` 累加 `snap["enc"]`，並累加共享
  `_enc_delta`（消費式）。
- **語義注意**：本地 LVGL UI 走 `consume_input("enc")`，**完整累加 delta**
  （快速轉不掉格）；「每次最多 ±1」只出現在 ControlPanelTask 經 ESP-NOW 廣播
  給執行裝置那條路（舊機面板 → 另一塊板）。

**我們之前**：只有 `edges`（ISR ×4 邊緣數，含虛擬）、`presses/longs/virt/raw`；
`nc_enc_drv_take_delta()` 消費完就丟 → **冇累計步數、冇每步 log**。

**改動**
- `drv_enc` 加 `pos`（atomic）：`take_delta()` 每次實際交出的邏輯步數
  （invert／steps 已套；虛擬注入都計）累加；新 API `nc_enc_drv_steps()`。
- `status display.input` 加 `pos`（累計 detent 步數）。
- display loop：每次 `delta != 0` log `ENC delta=%+d pos=%d`
  （對齊舊 `[CP] enc_delta pos=`）。

**上板實測**（CP-F、fw `2418d53b-dirty`、app `b9e4c84d`、image 1,601,152 B）
- `input.pos=0` → 注入 `enc_delta +3` → `pos=3`、`virt=1`、log `ENC delta=+3 pos=3`；
  → 注入 `enc_delta -1` → `pos=2`、log `ENC delta=-1 pos=2`。
- `input.pos` 係**累計**（唔會清零）；reboot 歸 0。host `run_all.sh` 全綠
  （`enc_test` 仍只驗純函式；pos 用真機 status＋log 驗）。
- 語義同原專案本地 UI 一致（完整 delta）；冇採 ControlPanelTask 的 ±1 clamp
  （那條係舊的跨機廣播；我們單機 UI 直接消費，快速轉唔掉格）。

**未做／提醒**：新板冇實體旋鈕，`pos` 只會隨 `0x1401` 虛擬注入變；有實體板的
話 A/B 各 4 個 edge ＝ 1 detent（`steps` 預設 4，hardware.json 可覆寫）。

<a id="7-708"></a>

### 7.708 2026-12-08（效果步數 → 實際時間：計時卡／MODE_GET 都由步數推）

**用家定義**（2026-12-08）：「效果一直是以步數來定義，效果的步數 × 間隔的時間就等於
實際運行的時間，這也是計時那邊要處理的」——唔用 wall clock，計時要由步數換算。

**做法**
- paint 追蹤三個數：
  - `steps_played`：成功 commit 的**視覺幀**數（真正送出一步才 ++）；
  - `steps_total`：一個完整循環幾多步＝layout 內每條 aprog 的
    `speed × program.total / gcd(step,total)` 取最大；mode 有 `maxF` 就封頂
    （mp 語義：maxF＝每次播放最大幀數，效果自然結束更早跟效果）；
  - `frame_ms`＝`system.json:frame_interval_ms`（預設 20）。
- 新 API：`nc_px_paint_steps_played()/steps_total()/interval_ms()`（weak 給 display／UI 用）。
- `0x3103 MODE_GET`：`elapsed_ms = steps_played × frame_ms`、
  `total_ms = steps_total × frame_ms`（0＝未知／不限）；**唔再**用 wall clock。
- `status display.mode{steps,total,ms,elapsed_ms,total_ms}`（冇 pixel 的 build 全 0）。
- control_panel 底部「計時」卡（之前係靜態示範 `00:30`）：label＝剩餘 `MM:SS`（每圈重數）、
  chip＝待機／倒數中／計時中、bar＝圈內進度；每 250 ms 由步數更新、秒變才重畫；
  每秒 log `計時：MM:SS（步 N/總 × ms = 總 X ms、mode Y）`。
  頁面 JSON 加 id `timer_val/timer_chip/timer_bar`（內嵌 pack 重 build，baseline 更新）。

**上板實測**（CP-F、fw `b289f780-dirty`、app `7c3b90b3`、image 1,602,704 B）
- 樣本效果 breathe：`end_Time=256` → `steps_total=256`、`ms=20` → **總 5,120 ms**。
  `status display.mode={steps:1077,total:256,ms:20,elapsed_ms:21540,total_ms:5120}`。
- `0x3105 id=1 delay=0` → `0x3103` 回 `elapsed_ms=2540、total_ms=5120、running=1`；
  1 秒後 `elapsed_ms=3540` → **Δ1000 ms ＝ 50 步 × 20 ms**（步數時間同實際節拍一致）。
- UI：`計時：00:04（步 831/256 × 20 ms = 總 5120 ms、mode 259）` → `00:03` → `00:02`；
  `page=control_panel src=embed errors=0 draws=118`。
- host `run_all.sh` 全綠（`ui_design/baseline.json` 已按新頁面更新）；build +1,552 B、0 warning。

**注意**
- 剩餘秒數用 ceil（5,120 ms → 開頭顯示 `00:06` 再落 `00:05`…；唔會未到 0 就顯示 0）。
- `0x3107 MODE_DETAIL` 的 `total_ms` 仍 0：查詢非目前播放的 mode 冇 asset 表可算
  （mp 原版亦係 0）。
- 有 `.nce` 等非 PROGRAM 效果時 `program.total=0` → 該條唔計入步數；
  全部未知就靠 `maxF`，兩者都冇 → `total=0`（UI 顯示「計時中」往上數）。

<a id="7-709"></a>

### 7.709 2026-12-08（模式「報數」：目錄記 steps → `0x3107/0x3108` 回 total_ms；指令設的是步數定時間？）

**用家問**：「應該是與模式配合，因為模式…應該會記錄報數的。這是我為什麼讓你查看一下舊項目
的原因，還有指令協議設定模式。設定的是步數還是時間?」

**查舊項目＋協議後的答案**
- 舊項目：mode JSON 的 `maxF`＝每次播放最多幀數（0＝播到效果自然結束）；效果 program
  最後一段 `end_Time`＝波長（幀）。`pixel_task._cur_frames` 計已播幀；
  `slave/lib/sys/timer.py` 明文寫「效果長度（`end_Time`／`maxF`／`cycles`）係**幀數**不是時間」
  → **模式長度＝步數**。
- 指令協議（`slave/schema/pixel.json`）：`0x3105 MODE_SET` 只有
  `mode_type／mode_id／start_delay_ms／brightness` —— **冇長度欄位**；
  `start_delay_ms` 只係起播對齊（時間）。回報端 `0x3104` 有 `elapsed_ms／total_ms`、
  `0x3108` 有 `total_ms u32` → **協議只回報時間（ms），唔設定長度**。
- 結論：**內容用步數定義；協議回報時間 = 步數 × `frame_interval_ms`**。

**改動**
- `nc_px_mode_steps(mode)`（`nc_px_layer.c`）：每條 entry 找效果 asset，program 最後一段
  `end_Time`（波長幀）× `speed / gcd(step,total)` 取最大；`maxF` 封頂；0＝未知（.nce）。
- NCMODES **ver 2**：record 多 `steps u32`；v1 舊檔讀得（steps=0，開機掃描補）；paint
  `modecat_feed_local()` 逐 mode 填 steps（log `mode 0x0101 breathe steps=256`）。
- `0x3107/0x3108`：`total_ms = steps × frame_interval_ms`（mode 組件加 REQUIRES config）。
- `0xF085`：由 `0x3108` 的 total_ms 還原 steps（÷interval）；新增 `set_remote()` **一次過
  整份換**（之前 `set_remote_ids` 先存 41 B→2 s 後補名→57 B，中間會見到空目錄／0 步；
  現在單次 57 B）。
- paint `content_refresh_timing` 改用 `nc_px_mode_steps()`（同一真相）。
- WebMaster `ncbin.py`＋`86-ncbin.js`：NCMODES v1／v2、record `steps`、header `steps_sum`、
  檢視器加「步數」欄。

**上板實測**（CP-F、fw `5204eb45-dirty`、app `5323b7d0`、image 1,602,912 B）
- 開機後 `modes.ncst`：**ver=2、src=local、steps_sum=768**
  （breathe／color／demo 各 256 步）。
- `0x3107 0x0103` → `type=1,id=3,total_ms=5120,name="demo"`；`0x0101` → breathe 5120。
- `0xF085` → `{"ok":1,"n":3,"named":3,"src":2}`；**即刻**讀目錄仍然
  `ver=2 src=remote steps_sum=768`（名／步數保住）；log 只有一次
  `目錄已存：source=2、3 筆、57 B`（無 41 B 中間態）。
- `0x3105 id=2 delay=0` → `0x3103` `elapsed_ms=2540、total_ms=5120、running=1`。
- host `run_all.sh` 全綠；WebMaster pytest **341 passed／2 skipped**；build 0 warning。

**未做**：remote 來源但對方冇報步數（steps=0）的模式，`0x3107` 會回 `total_ms=0`（如實）；
`0xF085` 回覆係 raw JSON（`/api/cmd` 的 `json` 欄解析不到，hex 仍可讀）——測試域工具，未改。

<a id="7-710"></a>

### 7.710 2026-12-08（模式卡／計時卡同「真正播放中」的 mode 對齊）

**用家回報**：「時間不斷倒數，但和模式是斷開連接的好像，然後我無法設置模式」。

**查到真正原因（UI 兩處唔同步）**
- 模式卡：綠點會跟**真正播放中**的 mode（`nc_px_paint_current_mode()`），但**轉盤中央
  label 只跟 UI 游標**。外部設定（`0x3105`／`0xF06D`／開機 restore／auto_play 換場）
  之後，中央仲停喺舊選擇 → 望落去「模式卡」同「計時／實際播放」斷開。
  修：非編輯時中央 label 跟隨 active（log `CP 轉盤跟隨播放中 mode：…`）。
- 計時卡：chip 由固定「倒數中」改為顯示**播放中的 mode 名**（冇播 =「待機」），
  每秒 log 都帶 mode 名 → 一眼對得上。
- `0xF06D` 回覆的 `mode` 之前用 `s_content.mode_name`（送達時的**舊** mode 名），
  改成查 mode 表答目標名（0xF06E 唔會再答錯）。
- 順帶：轉盤跟隨時唔會喺 `s_cp_edit`（用戶揀緊）時搶游標。

**驗證**（CP-F、fw `f764e345-dirty`、app `4a0717af`）
- `0xF06D id=2` → `{"ok":1,"queued":2,"n":1,"mode":"color","white":0}`（之前會答舊名）。
- `0x3105 id=1` → log `選中 mode：breathe`、`CP 轉盤跟隨播放中 mode：breathe（idx 1→0）`、
  計時 `… mode 257 breathe`；`0x3103` 回 id=1、elapsed 3560／total 5120。
- UI：`errors=0 draws=166`；虛擬旋鈕 confirm/edit 路徑照常（`CP confirm：edit=0→1`→套用）。

**提醒**：`0x3105` 冇 ACK（mp 語義），`/api/cmd` 等唔到回覆會回 504，但模式已切；
要確認就發 `0x3103`。設定模式三條路：WebMaster 模式頁「套用到裝置」／`0x3105`／
UI 虛擬旋鈕（`0x1401`）；LVGL Studio 設計模擬器唔會控制真機。

<a id="7-711"></a>

### 7.711 2026-12-08（模式播放參數：play_loop／play_count／play_interval＋registry 次序 auto-play）

**用家**：「我記得內部是有參數能夠設定。循環還是會。進次序自動播放的」。

**舊項目語義**（`mp_Net-Core/slave/tasks/pixel_task.py`；單位全部係「幀／循環」，唔係時間）
- `play_loop`：總出現次數。-1＝每循環都播（預設）、0＝唔播、N＝最多 N 次。
- `play_count`：同一次出現連播幾次。-1＝無限、>=1（預設 1）。
- `play_interval`：每隔幾個循環播一次。0＝每循環。
- `maxF`：每次播放最大幀數；0＝唔限（用效果自然結束）。
- registry：`auto_play`＋`list`（次序）。一次出現播完（效果跑完一輪或 maxF 到）→
  `play_count` 未滿就重播，否則 `_find_next()` 按 list 下一個；掃完一圈 pass++；
  手動 set mode 會把 show_list 換成單一 mode（照樣循環）。
- 我們之前只 parse `play_loop`（而且預設 1，錯）＋`maxF`，換場條件係「maxF 或 500 幀」；
  `play_count/play_interval` 完全冇 parse，自然結束亦冇用效果波長 → 次序／循環都係假嘅。

**改動**
- `nc_px_mode_t` 加 `play_count`／`play_interval`，parse 對齊 mp 預設／夾值
  （`play_loop` 預設 **-1**、`play_count` 預設 1、`play_interval` 預設 0）。
- paint 新增播放佇列（`q_registry/q_single_id/q_pass/q_idx/q_repeat/q_appear[]`）：
  - 佇列＝registry `list` 次序（auto_play）或單一 mode（手動 UI／0x3105／0xF06D）；
  - `q_should()`：`play_loop=0` 跳、`(pass-1)%(play_interval+1)` 跳、出現次數滿跳；
  - 每次播放長度＝`steps_total`（效果波長 × speed/gcd，`maxF` 封頂）；到咗：
    `play_count` 未滿→`重播 mode`（bump plan gen，效果相位一同歸零）；否則 `q_scan()`
    揀下一個（掃完一圈 pass++）；
  - `content_prepare_next()` 用同一 `q_scan(false)` 預覽下一個，swap 預建唔會預錯；
  - 開機 auto_play→由 list 次序起播（上次選擇如果喺 list 就由嗰個 slot 開始）；
    冇 auto_play／手動→單一 mode 佇列；`0xF06F` reload 同樣重新初始化。
- UI：每次換場轉盤中央跟住變（§7.710），計時卡秒數由新 mode 的 `steps_total` 重新倒數。

**上板實測**（CP-F、registry `auto_play=true`、`list=["breathe","color","demo"]`）
- 次序：`0x3103` id 1→2→3→1…（每隻 256 步×20 ms＝5.12 s）；log
  `auto_play：breathe → color（pass 1、slot 1、loop=-1 count=1 int=0）`。
- `play_count=2`（color）：播完即 log `重播 mode：color（第 2 次、pass 1）`，
  `0x3103` elapsed 由 4180 重置到 300（同一 mode 再播一次先換）。
- `play_loop=1`（demo）：第一圈播完之後唔再出現——`0x3103` id 序列
  `3 3 3 1 1 2 2 2 1 1 2 2 2 1 1 …`（demo 只出現第一圈），
  log `auto_play：demo → breathe（pass 2、slot 0…）`。
- 轉盤跟隨每次換場都有 `CP 轉盤跟隨播放中 mode：…`；host `run_all.sh` 全綠。
- 測試後已還原 color／demo 參數（play_loop=-1、無 play_count），registry 保留三隻次序；
  板現時按 breathe→color→demo 自動循環。

<a id="7-712"></a>

### 7.712 2026-12-08（實測：設置模式跳返之前隻 mode＋倒數；單一佇列重播優化）

**用家**：「測試設置模式能不能幫我跳到過去嗰個模式，然後倒數時間」。

**實測**（CP-F、當時 auto-play 播到 id=3 demo、elapsed 3540）
- `0xF06D` payload `01`（mode 1 breathe，向後跳）→ 回 `{"ok":1,"queued":1,"mode":"breathe"}`；
  即刻跳：`0x3103` id=3 → **id=1**、elapsed 3540 → **840**（重新計）、total 5120。
- 倒數：`計時：00:06（步 3/256 × 20 ms = 總 5120 ms、mode 257 breathe）` → 00:04 → 00:03
  → 00:02 → 00:01 →（5.12 s 一圈）00:05（步 11）再落；`status display.mode`
  `{steps:235,total:256,ms:20,elapsed_ms:4700,total_ms:5120}`、`errors=0`。
- 手動設定＝**單一 mode 佇列**（mp `_apply_target` 語義），會一直循環該 mode；
  想返去 registry 次序自動播放：`0xF06F` reload／重開機。

**順手修**：同一隻 mode 再播（單一佇列／list 連續重複）之前會行 `content_apply_mode()`
full rebuild（5–40 ms，每圈 log 一次「選中 mode」），有機會掉幀。現在 `q_scan()` 揀到
同一個 mode 時只 `content_play_restart_current()`（bump plan gen 歸零效果相位），
實測 8 秒內只有一次「選中 mode：breathe」，之後每圈照樣 00:05→00:01 倒數。

<a id="7-713"></a>

### 7.713 2026-12-08（計時準確度實測；模式卡／計時卡同步——唔再「先計時、後轉畫面」）

**用家**：「計時時間是不是準確的？我看見它是先開始計時，然後才轉模式的畫面上。」

**時基（準確性）**
- `elapsed_ms = steps_played × frame_interval_ms`（20 ms）、`total_ms = steps_total × interval`；
  `steps` 是 paint 真正 commit 的視覺幀（整數，唔會累積漂移）。
- 實測 10 秒：`0x3103` elapsed 1780 → 1560（期間轉咗 2 個 5,120 ms 圈）→ 等效
  **10,020 ms vs wall 10,016 ms，誤差 +4 ms（0.04%）**。
- 限制：如果 fps 真係跌（環滿 drop），elapsed 會**落後** wall-clock；但「效果時間」由
  步數定義，這仍是正確的計時（唔會因界面刷新率講錯時間）。

**為何睇落「先計時、後轉畫面」（已修）**
- 主因：模式卡以前 **1 s** 才掃一次「播放中 mode」變更，計時卡 **250 ms** 更新 →
  換 mode 後計時已跳、模式卡最多遲 1 s 才轉。
- 修（`nc_ui_spec.c`）：模式卡檢查固定 **250 ms**；cur／目錄一變，**同一個 LVGL tick**
  先 `cp_draw_wheel()` 再即時 `cp_update_timer()`（同時更新 `s_cp_timer_last_ms`）。
- 固有延遲（細）：timer 用「已 commit 步數」，新 mode 第一幀要經 effect→render 環
  （1–2 格＝20–40 ms）才真正出燈；rebuild/swap 另外 5–40 ms（swap 幾乎 0 ms）。

**上板實測**（CP-F、fw `ada72e44-dirty`、app `9813cb28`）
- `0xF06D id=2`：`選中 mode：color` t=34416 → `CP 轉盤跟隨播放中 mode：color` t=34589、
  `計時：00:05（步 9/256…mode 258 color）` t=34593 —— **同一 tick（相差 4 ms）**；
  之前模式卡可遲最多 1,000 ms。
- `status display.pipe.fill=0/2`、`errors=0`、`display.mode={steps:62,total:256,elapsed_ms:1240}`。
- 提醒：倒數每到 5,120 ms 會重數（單一 mode 循環），量度長度時要加回圈數。

<a id="7-714"></a>

### 7.714 2026-12-08（手動選 mode 播完之後：循環／下一個／停止 可選）

**用家**：「倒數完後不斷循環……我需要選擇讓他跳去下一個模式或者直接停下來。」

**新增 `on_end` 政策**（2026-12-08）
- `loop`（預設，mp `_apply_target` 語義）＝無限循環同一隻。
- `next`＝按 registry `list` 次序跳去佢之後嗰隻，繼續 auto-play。
- `stop`＝停（**凍結最後一格、唔熄燈**；mode／步數保留、計時卡 chip「停止」、`0x3103 running=0`；再 set mode 恢復。要真熄燈用 `0x3106 action=1`）。
- 邊度設：
  1. WebMaster 模式頁下拉「倒數完：循環／下一個／停止」→ 送 `0xF087`；
  2. 指令 `0xF087` payload `[on_end:u8]`（0/1/2；空＝查詢）→ **`0xF088`**
     `{"ok":1,"on_end":"loop|next|stop","v":N}`（paint 指令表，測試域）；
  3. 持久：`registry.json` 加 `"on_end":"next"`／`"stop"`（`nc_px_show_parse()` 解析，
     absent＝loop），`0xF06F` reload 後生效。
- `status display.mode` 多咗 `"on_end":0|1|2`。

**上板實測**（CP-F、fw `dc07daa6-dirty`、app `00e6d069`；registry `["breathe","color","demo"]`）
- 查詢：`{"ok":1,"on_end":"loop","v":0}`。
- `on_end=next` → `0xF06D` color（id=2）：5.5 s 後 `0x3103` **id=3 demo**；log
  `on_end=next：由 color 之後接返 registry 次序（slot 1、pass 1）`。
- `on_end=stop` → `0xF06D` breathe（id=1）：6 s 後 `0x3103` **id=0、running=0**；
  log `播放結束（on_end=stop）→ 停`；`display.mode.on_end=2`（steps/total 清 0）。
- `on_end=loop` → `0xF06D` color：6.5 s 後仍然 **id=2**；log
  `重播 mode：color（第 1 次、pass 2）`。
- UI：控制面板模式卡跟隨、計時卡照常；`errors=0`。

**注意**：`0xF087` 係 runtime（RAM）設定；要跨重開機就寫入 `registry.json` 嘅 `on_end`。

<a id="7-715"></a>

### 7.715 2026-12-08（NCMODES ver 3：模式目錄記錄 maxF）

**用家**：「現在記錄當中是不是沒有記錄 maxF？」

**答**：係。ver 2 record 只有 `id/steps/name`——`steps` 係**已封頂之後**的結果，
`maxF` 本身只在 mode JSON 同 boot／apply 的 log（`mode 步數：total=…（maxF=…）`）出現；
目錄 viewer／`0x3107`／status 都冇 → 睇目錄分唔到「steps＝效果自然長度」定「被 maxF 封頂」。

**改動**
- NCMODES **ver 3**：record＝`id u16 | maxF u16 | steps u32 | name_len u8 | name`；
  paint `modecat_feed_local()` 由 `nc_px_mode_t` 填 `maxF`（`steps` 維持 `nc_px_mode_steps()`）。
- ver 1／2 舊檔仍然讀得（缺欄位當 0），開機掃描補返並重寫 ver 3；
  remote／self-fetch（`0x3101/0x3107`）協議冇 maxF → 記 0（如實）。
- WebMaster `ncbin.py`＋檢視器：支援 ver 1／2／3，records 多 `maxF`、表多「maxF」欄。
- 文件：mode-catalog §4 格式更新。

**上板實測**（CP-F、fw `58ef4fdf-dirty`、app `0502315a`）
- 開機（舊 ver 2 檔自動重寫）：`modes.ncst` **ver=3**、src=local、steps_sum=768；
  breathe／color／demo 都係 `maxF=0 steps=256`。
- `demo.json` 設 `maxF:100` ＋reload → 目錄 record：`0103 demo maxF=100 steps=100`；
  `0x3107 0x0103` → `total_ms=2000`（`d0 07 00 00`，=100×20 ms）＋name demo；
  `0x3105 demo` → `0x3103 total_ms=2000、running=1`。
- 還原 `maxF:0` ＋reload → record 回 `maxF=0 steps=256`（目錄跟 JSON 走）。
- ncbin 檢視器：ver 3 的「maxF」欄同「步數」欄同時顯示；remote／self-fetch 來源 maxF=0
  （協議冇呢個欄位，如實）。

<a id="7-716"></a>

### 7.716 2026-12-08（WebMaster「倒數完」下拉搵唔到 → 獨立一行＋index no-store）

**用家**：「『倒數完：循環／下一個／停止』沒有找到」。

**查**：控制項其實喺「模式」頁（`#modeOnEnd`）——但佢塞喺「模式選擇／播放／step 0／套用到裝置／
重新載入」同一行嘅最右，只有 tooltip 講明係咩；而且 `/` 之前冇 `Cache-Control`，舊頁面
cache 住就完全見唔到（用戶之前開過嘅 tab 唔 refresh 就冇新 control）。

**改**
- index.html：把下拉搬去**第二行**，前面加可見 label「**套用 mode 倒數完之後**」，
  選項文字改「循環同一隻（預設）／跳下一個 mode／停止（保持畫面）」（2026-12-08 再修正：stop 係保持畫面、唔熄燈），右邊加 hint
  （0xF087；跨重開機寫 registry.json `on_end`）。
- server.py：`GET /` 回 `Cache-Control: no-store`，refresh 一定拿新 index.html。
- 實測（瀏覽器）：label 喺 x=391/y=186、select 喺 x=517/y=176（1264×805 viewport）；
  用 UI 揀「跳下一個 mode」→ `display.mode.on_end=1`；API 查 `0xF087` 回
  `{"ok":1,"on_end":"next","v":1}`；再 restore `{"on_end":"loop","v":0}`。
- 位置提示圖：`.devtmp/onend-location.png`（模式頁第二行）。

<a id="7-717"></a>

### 7.717 2026-12-08（「停」＝真停、保持最後一格；pause／off 語義；播放狀態 report）

**用家**：「停只是真的停不用熄燈。還有這件事在顯示器的理解方式和實際燈效的放法是不一樣的。
然後就是設置——這個模式的指令應該是設置狀態要處理得到。」

**做咗**
- `on_end=stop` 唔再 fallback 熄燈：改為 **凍結最後一格**（`PLAY_STOPPED`）——保留
  `mode_id`／步數，每 20 ms 重交最後一格 canvas（`content_frame_freeze()`），燈保持靜止。
- `0x3106 MODE_STOP` 照 mp action：
  - **action 0＝暫停**（`PLAY_PAUSED`）：保持畫面、保留 mode 狀態；之後 `0x3105`／`0xF06D`／
    UI set mode 就恢復播放（由頭起）。
  - **action 1＝全關**：fallback 黑、`mode_id=0`、steps/total 清 0（canvas 同時清 0，凍結亦係黑）。
- 新狀態 API `nc_px_paint_play_state()`（0=PLAYING、1=PAUSED、2=STOPPED）＋
  `status display.mode.state`；`0x3103` 語義：pause／stop 之後 **mode_id、elapsed、total
  照報**（frozen 值），`running=0`；主機用 running 分「播緊／停咗」，再 set mode 恢復。
- UI 計時卡：chip 顯示「停止」／「暫停」（凍結圈尾剩 0，唔會又顯示滿圈）；模式卡照顯示該 mode
  （燈仍然係嗰個畫面，只係唔再動）。

**上板實測**（CP-F、fw `48ea8c39-dirty`、app `fd4aa224`）
- `on_end=stop`＋mode 2：播完 5.12 s 後 `0x3103` **id=2、el=5120、total=5120、running=0**；
  `display.mode.state=2`；`0xF06B` frame **非零 byte=192/256**（燈保持最後一格，唔係黑）。
- `0x3106 action=0`（pause）：`id=2、running=0、el=2020`；frame 非零 192/256（保持）；
  再 `0xF06D` set color → `id=2、running=1、el=1520`（恢復）。
- `0x3106 action=1`（off）：`0x3103 id=0、running=0、total=0`；frame **非零 byte=0**（黑）；
  `display.mode={steps:0,total:0,state:2}`。
- 再 set mode 恢復 → `id=2、running=1`。

**顯示器理解 vs 實際燈效**：TFT／status 係「狀態」（playing／paused／stopped、剩幾秒）；
LED 係「最後一格畫面」——pause／stop 之後狀態變 stopped 但燈仍顯示該格，兩層分開處理。

<a id="7-718"></a>

### 7.718 2026-12-08（計時卡真倒數：floor，會見到 00:00；status 加 remaining_ms）

**用家**：「時間要倒數，我的意思是現在的顯示方式是加而不是減。」

**原因**
- TFT 計時卡剩餘秒數用 **ceil**：5,120 ms 圈由 `00:06` 落到 `00:01`，下一圈又跳
  `00:06`——永遠見唔到 `00:00`，睇落似「加」。
- `status display.mode` 只有 `elapsed_ms`（一直加），冇 remaining。

**改**
- `nc_ui_spec.c`：計時卡剩餘秒改 **floor**（`(total-pos)×fms/1000`）→
  `00:05→00:04→…→00:00`（最後約 1 秒顯示 0）；暫停／停喺圈尾照顯示 0。
- `nc_lvgl_task.c`：`display.mode` 加 **`remaining_ms`**＝`(total-steps)×interval`
  （圈內遞減；steps 到頂 = 0，唔會 wrap 返滿圈）。
- 文件：status §7.718、AGENTS。

**上板實測**（CP-F、fw `82a0bc3b-dirty`、app `0273fb30`）
- `status display.mode.remaining_ms` 每 1 s：**4540 → 3500 → 2460 → 1420 → 380**
  （之後 5.12 s 圈重數）；`elapsed_ms` 同步加。
- TFT log：`計時：00:03 → 00:02 → 00:00`（之前冇 0），跟住 auto-play 換 mode 再
  `00:04`（新圈由滿開始）。
- 注意：loop 每圈（5.12 s）重數係預期；要停就 `on_end=stop`（00:00＋凍結最後一格）。

<a id="7-719"></a>

### 7.719 2026-12-08（on_end=stop：真的停住、保持畫面、唔熄燈——文案／文件對齊）

**用家**：「我剛才有一部分是指 on_end stop 停止的時候不用熄燈，直接真的停在那裏就可以了。」

- 行為本身 §7.717 已改好：`on_end=stop`＝**凍結最後一格**（`PLAY_STOPPED`）、唔行 fallback、
  唔熄燈；`0x3103` 保留 mode／elapsed／total、`running=0`；再 set mode 恢復。
- 今次修正**文案**（行為唔變）：
  - WebMaster 模式頁選項「停止（熄燈）」→ **「停止（保持畫面）」**；hint 加
    「真熄燈用 `0x3106 action=1`」。
  - commands.md `0xF087` 描述「停（熄燈）」→「停（凍結最後一格、唔熄燈）」。
  - status §7.714／§7.716 舊句對齊（唔再寫「熄燈」）。
- 持久設定照舊：`registry.json` 加 `"on_end": "stop"`（或 `"next"`／`"loop"`）→
  「重新載入 /pixel」（`0xF06F`）。remote protocol 冇呢個欄位，所以係本機內容設定。

<a id="7-720"></a>

### 7.720 2026-12-08（計時卡進度條改「減」：剩餘時間由滿縮到 0）

**用家**：「我不是這個意思，我是指顯示層面。有一條進度條，現在是增加長度，而不是減長度。」

- 之前 `timer_bar` 寬度＝**已播比例** `pos × 276 / total`（越播越長）。
- 改：寬度＝**剩餘比例** `(total − pos) × 276 / total`——開圈滿 276，倒數完縮到 0；
  未知長度（`total=0`）冇比例可減，保持滿。
- 每秒 log 加 `bar N/276` 方便核對（唔使肉眼睇 TFT）。
- 數字倒數同日已改 floor（`00:05 → … → 00:00`）；進度條同數字一致，一齊減。

**上板實測**（CP-F、fw `d8b5e64d-dirty`、app `ceba6c74`）
- breathe 圈：`計時：00:03（步 62/256、bar 209/276）` → `00:01（步 162、bar 101）`
  → `00:00（步 213、bar 46）`（繼續縮到 0）；auto-play 換 color 新圈 `bar 214`。
- `display.mode.remaining_ms` 同步減（3500 → …）。

<a id="7-721"></a>

### 7.721 2026-12-08（進度條右端固定：由左邊縮入、右端永遠貼住 track 尾）

**用家**：「你上一個步驟處理到它不會貼到最底，我希望它能夠貼到最底。」

- 原因：上一步只改寬度，而 LVGL `lv_obj_set_width()` 係**左對齊**——條由右邊縮入，
  右端離開 track 尾（x=286），睇落「唔貼」。
- 改：同時設 x＝`10 + (276 − w)`，**右端固定 x=286**；寬度照剩餘比例（276 → 0）。
  即係條由左邊縮入、右端一直貼住 track 尾。
- 每秒 log 加 bar 的 x（`bar W/276 x=X`）；`x + W` 永遠 286。
- 註：若「貼到最底」其實指**垂直貼卡片底邊**（y 由 34 → 37），話我知再移。

**上板實測**（CP-F、fw `f3e4b0c6-dirty`、app `f1ec0639`）
- `計時：00:04（步 10/256、bar 265/276 x=21）` → `00:03（步 60、bar 211 x=75）`
  → `00:01（步 160、bar 103 x=183）` → `00:00（步 210、bar 49 x=237）`
  —— **x + W = 286 恆定**（右端貼住 track 尾）。

<a id="7-722"></a>

### 7.722 2026-12-08（進度條回歸「由右減到左」＋圈尾 600 ms 保持在 0）

**用家**：「進度條消失；現在你的減是由左邊減到右邊，我希望原來的版本由右邊減到左邊；
我剛才説的是零的時候我應該是看不見的，現在他直接跳去了一百%。」

- 撤回上一個「右端固定」改動：`x` 固定 10、只改寬度 → LVGL 左對齊，條由**右邊縮入**、
  左端固定（原來的方向）。
- **圈尾 0 顯示唔到嘅 bug**：計時卡 cache 只比 `secs/state/ps`，圈尾 `00:00` 時
  secs 已經係 0，bar 由 7 → 0 嘅變化被 early-return 吞咗，所以一跳到新圈就見 100%。
  修：cache 加埋 `bar_w`（同 log 條件），bar 一變就更新。
- 新增**圈尾保持**：播完一圈先凍結最後一格 **600 ms**（`PLAY_END_HOLD_MS`），期間
  `00:00`＋bar 0；之後才重播／換場／停。600 ms 係因為 UI tick 250 ms，確保最少兩次
  刷新見到 0（唔會一閃而過）。

**上板實測**（CP-F、fw `56f24061-dirty`、app `bed1aea8`）
- loop 圈尾：`bar 39 → 12 → 0/276`（`00:00`，log `播放完一圈：保持 00:00／bar 0 600 ms`）
  → 600 ms 後新圈 `bar 266`（由滿開始）。
- `on_end=stop`：圈尾 0 之後停，`bar 0/276` 一直保持（唔會跳 100%）。

<a id="7-723"></a>

### 7.723 2026-12-08（UI 計時卡收尾：滿寬由設計稿讀；協議／目錄收尾：JSON 格式、0 = 未知）

**用家**：「看一看今天的更新，我們繼續處理餘下的東西應該就差不多了。」→ 揀咗
① UI 計時卡／進度條最後細節 ② 協議／目錄未做（§7.709 兩項）。

**① 進度條滿寬／左邊界由設計稿決定（唔再寫死 276／10）**
- `ui_design/pages/control_panel.json`：進度條軌道加 `id:"timer_track"`；`timer_bar`
  設計寬 165→276（預覽同真機「滿圈」一致）。
- `nc_ui_spec.c`：滿寬＝track 的 `w`、左邊界＝track 的 `x`；舊版面冇 `timer_track`
  就 fallback 276／10。一次性 log 講明來源：
  `計時卡：進度條滿寬 276 @x=10（由設計稿 timer_track）`
  → 之後改版面／打錯 id，log 一眼睇得出用咗預設值（唔會靜靜爆界）。
- **log 收斂**：之前每個 250 ms tick 都 log（bar 一直變，4 條/s）；改成
  **每秒一條 ＋「圈尾 bar 0」「新圈 bar 滿」兩次邊界一定記**——驗證一樣睇得到縮到 0。

**② 協議／目錄（§7.709 未做兩項）**
- `0xF085`／`0xF086` 回覆由 **raw JSON** 改做 **`str_u16` JSON**（同 `0xF088`／
  `0xF06E` 一致）：之前 WebMaster `/api/cmd` 的 `json` 欄解析唔到、只剩 hex。
- 新增 `nc_mode_catalog_fill_known()`：**0 一律當「未知」，唔好覆蓋已知值**。
  `0xF085` 整份換目錄之前，先用同一個 id 已知的 `steps`／`maxF`／名補返新清單的
  0／空字串（remote 協議冇 maxF、steps 要對方肯報 `0x3108`）。之前一次查詢失敗
  （timeout／對方唔知長度）就會把本機掃描的步數清成 0 → `0x3107` 之後只答
  `total_ms=0`，計時卡變「未知長度」。有報新值的欄位（例如新名）照用新值。
- 文件：commands.md `0xF085`／`0xF086`、[mode-catalog.md §9d](../03_notes/mode-catalog.md)。

**測試**
- 新 host `modecat_test`（26 項）：ver 3 落盤佈局＋CRC、round-trip、
  `set_remote` 整份覆寫（0 就係 0）、**`fill_known` 保留已知值**、`set_remote_ids`
  升序留空、ver 1／2 舊檔讀得並重寫 ver 3、壞 CRC（有／冇 `.bak`）、`clear`。
- `run_all.sh` **40→41 支**；`tools/testenv/policy.json` 的 `expected` 25→41（舊值
  一直令 tenv 響警告）；host shim 補 `ESP_ERR_INVALID_CRC`。

**上板實測**（CP-F cid `0x9830`、fw `137872b-dirty`、app `b6a50eb8`、idf v6.1.1、
image 1,607,488 B／sha256 `fba64205…`；NC4 OTA 24.7 s ＝ **63.6 KB/s**、END 驗證通過）
- 開機：`計時卡：進度條滿寬 276 @x=10（由設計稿 timer_track）`；
  `display.en=1`、`fail=0`、`flush_fail=0`、`ui.errors=0`、`pipe.drops=0`。
- 一圈：`bar 258 → 202 → 147 → 52 → 0/276`（`00:00`）→
  `播放完一圈：保持 00:00／bar 0 600 ms 先再處理` → 600 ms 後新圈 `bar 276/276`；
  `display.mode.remaining_ms` 同步減（4160→…）。
- `0xF085` → **`{"ok":1,"n":2,"named":2,"src":2}`**（`str_u16` 解得到，之前只剩 hex）；
  之後 `0x3107` 仍然 `total_ms=5120`（demo／demo_buf＝256 步 × 20 ms），
  `modecat: 目錄已存：source=2、2 筆、50 B`。
- host `run_all.sh` 41/41、build 0 warning（+352 B）。

**未做／提醒**
- 對方都唔知步數（remote steps=0）→ `total_ms=0` **仍然如實**（唔亂猜時間）；
  host test 有守門（`fill_known：真正未知（0）保持 0`）。
- 計時卡 log 在 USJ 有機會同其他 log 爭 TX（見到斷行屬正常），數字本身由 `status`
  同 `remaining_ms` 對得返。

<a id="7-724"></a>

### 7.724 2026-12-08（WebMaster：JSON 格式化改「最內層一行過」）

**用家**：「網頁工具的 JSON 格式化工具通常最裏面的一層我喜歡。一行過」＋例子
（`"name": "display","level": 4,"affinity": [0,1],"prio": 5` 全部擠一行）。

- **server（唯一真相）**：`webmaster/formatting.py` 唔再用 `json.dumps(indent=…)`，
  自己 `dump_json()`：
  - object 的成員可以擠成一行（**巢狀 object 一齊 inline**）而且 ≤ 上限 →
    `{`／`}` 各自一行、**成員擠同一行**；scalar array → 一行 `[0,1]`
  - 唔摺得就一員一行，成員嘅值再自己遞歸摺（由外到內都會摺）
  - **array-of-object 一定一項一行**（`"tasks": [`／`"list": [` 每項各自）
  - 一行超過 `INLINE_MAX = 140` 欄唔壓（唔好出超長行）；STATUS 的 `sys`
    13 個欄位約 **194 欄 → 一行過**（實測見下），超長（例如 8 條長註解的
    `_comment` array 約 450 欄）仍然多行
  - `sort_keys` 照支援（之前 `dump_json` 未傳入，測試即場捉到）
- **前端一致**：`00-core.js` 加 `fmtJson()`（同一套規則，兩邊輸出逐字元相同），
  7 處顯示位改用它：原始 STATUS、指令結果（console×2）、OTA 結果、LVGL JSON
  （載入＋格式化掣）、registry、測試結果；`index.html` 全部 `?v=` bump。
- 測試：`tests/test_format.py` 14 条（新增用家例子、巢狀遞歸、長行唔壓、sort_keys）。

**驗證**
- `pytest`：**346 passed, 1 skipped**（`test_format.py` 13 passed）。
- `POST /api/format`（板上 `/config/tasks.json` 同一份內容）→ 4 個 task 每個一行：
  `"name": "display","level": 4,"affinity": [0,1],"prio": 5` …
- **IDE 實測**（WebMaster `http://127.0.0.1:8011`、開 `/config/tasks.json` 按「格式化」）：
  toast「已格式化 JSON（401 B → 482 B）」，編輯器逐個 task 一行；截圖
  `.devtmp/webmaster-jsonfmt-2026-12-08.png`（**冇儲存**，只改編輯器 buffer）。
- **原始 STATUS／指令 console**：`0x1101` 回 `sys` → 13 個欄位壓成一行（194 字）、
  外層 `{`／`"sys": {`／`}` 仍各自一行；截圖 `.devtmp/webmaster-statusfmt-2026-12-08.png`。
- 兩邊（Python `dump_json` / JS `fmtJson`）同一份 13 欄案例輸出逐字元相同。

**第二輪（用家：「好像還差一點點」）**——原本只摺「最內層」，`hardware.json` 的
SPI list item 因為有 `GPIO` 巢狀 object 就唔摺，仍然一員一行。改做**摺得落就摺**：
- object 成員全部 inline 得（巢狀 object 一齊擠）且 ≤ 240 欄 → 成員同一行；
  唔得就一員一行、每個值再遞歸摺。**array-of-object 仍然一定一項一行**
  （所以 `"tasks": [` 同 `"list": [` 每項各自多行，唔會整條 array 擠埋）。
- 實測（板上 `/config/hardware.json`，IDE 按「格式化」）：**4,426 B → 3,564 B**，
  SPI 兩個 item 各一行、`GPIO` 直接 `{"sck": 21,"miso": -1,"data": [14]}`；
  I2C／UART／I2S 的 `GPIO`／`config` 同樣 inline。截圖
  `.devtmp/webmaster-hardwarefmt2-2026-12-08.png`。
- 測試 16 條（新增 SPI array-of-object 形狀、array-of-object 唔摺斷言、
  `"sys": {…}` 折成一行）；pytest **349 passed / 1 skipped**。
- 註：`"SPI": {` 自己仍然分行——因為 `"list"` 係 array-of-object（唔摺），
  符合用家兩個例子的形狀。

**第三輪（用家：「表現有點不穩定……ETH 就完全過分極端了」）**——上限 240 太鬆，
`ETH`（148 字）整段連 `GPIO` 併成一行，同 SPI 的層次感唔一致。
- 量度：`ETH` 全摺 **148 字**、`TFT` 187、SPI list item **102／87**、UART 105、
  I2S 128、I2C 46。→ 上限收到 **140**：record（array item）照摺，
  section（ETH／TFT）唔摺，一員一行＋個別巢狀 block 自己摺。
- 結果（板上 `/config/hardware.json`，**4,426 B → 3,635 B**）：
  `ETH` 四個 scalar 各一行、`GPIO` 自己一個 block（7 個 GPIO 一行）；
  `SPI`／`I2C`／`UART`／`I2S` list item 照舊一行。截圖
  `.devtmp/webmaster-eth-spi-2026-12-08.png`。
- 副作用（如實講）：STATUS 的 `sys`（194 字）同 `TFT`（187）都唔再摺，變一員一行。
- 測試 18 條；pytest **351 passed / 1 skipped**。

<a id="7-725"></a>

### 7.725 2026-12-08（JSON 排版：命名＋可調參數；格式化同檔案大小的關係）

**用家問**：① 格式化之後會縮細嗎？② 這個行為叫什麼？③ 有冇參數可以調（例如深度）？

**① 大小**：格式化只係加／減空白，唔係壓縮——結果取決於原檔。
- 手寫「一員一行」的檔 → 會縮：板上 `/config/hardware.json` **4,426 → 3,635 B**
  （−791 B／−17.9%）。
- 原本 minify（單行）的檔 → 會變大：板上 `/config/tasks.json` **401 → 482 B**
  （+81 B／+20.2%）。
- 最細的一定係 minify（`json.dumps(separators=(",",":"))`）；格式化係為「睇」唔係為「細」。

**② 名**：呢種排版叫 **fit-to-width pretty printing**——即 Wadler–Leijen pretty printer
的 `group`／`fits` 規則：一組東西塞得落就用「flat」一行、塞唔落就「break」多行；
俗稱 **compact-if-fits**。我們再加一條「**array-of-object 永不放行**」（一項一行），
業界叫 **record per line**／layered JSON。Prettier 對「陣列唔拆行」叫 array collapse，
而佢的 `fill` builder 就係「塞得幾多塞幾多」的近親（我們冇用 fill，係 hard break）。

**③ 參數（今次實作）**
| 參數 | 預設 | 作用 |
|---|---:|---|
| `format.inline_max` | 140 | 一行最多幾多字；**0 = 完全唔摺** |
| `format.min_depth` | 0 | 幾深先開始摺（0 = 由根；`2` = 只摺第 2 層或以下） |
| `format.sort_keys` | false | 輸出時按 key 排序 |

- 位置：`web_tools/settings.json` 的 `format` 段（每次 request 重讀，**改完唔使重啟**）；
  `POST /api/format` 亦可單次覆寫（`inline_max`／`min_depth`／`sort_keys`／`indent`），
  範圍檢查：inline_max 0–2000、min_depth 0–64、indent 1–8（超範圍回 400）。
- 前端 `fmtJson(v, {inlineMax, minDepth, sortKeys, indent})` 同一組參數。

**驗證**
- `min_depth=2`：`{"s":{"a":1,"b":2}}` → `"s"` 唔摺（depth 1）、但 `list` 第 2 層的
  record 照摺——用「深度」控制而唔係長度。
- `inline_max=0`：全部一員一行（回復舊式）。
- API 實測（`/api/format`）：`{"SPI":…,"PIN":…}` 預設 `"PIN": {"enable": 0,"list": []}`；
  `min_depth=2` 變 `"enable": 0,`／`"list": []` 兩行。
- pytest **354 passed / 1 skipped**（test_format 21 條：min_depth、inline_max=0、
  API 參數驗證）。

<a id="7-726"></a>

### 7.726 2026-12-08（IDE tab 兩粒橙點合併成「一粒：形狀＝改咗未」）

**用家**：「工具那裏我看見了一個橙色的點，他和修改點很接近，所以功能上有點重疊了。」

- 原因：`ide-tab` 同時有兩粒點——`.tab-dot`（檔案類型，JSON 用 `#f0a53c`）＋
  `.dot`（未儲存，`--amber` **都係 `#f0a53c`**）。dirty 的 JSON tab 就有兩粒同色點
  並排；另外工具列已有「未儲存」chip，所以第三個指示器亦是重複。
- 改法：**每個 tab 只留一粒點**，`--ext` 記類型色，`dirty` class 只改形狀：
  - 乾淨：實心方點（2px 圓角）、類型色
  - 未儲存：同一粒變**空心圈**（1.5px 邊框、50% 圓角）、仍然係類型色
  - `title` 加「（未儲存）」；工具列的「未儲存」chip 保留（只講 active tab）
- 檔案：`static/index.html`（CSS＋`80-ide.js?v=` bump）、`static/js/80-ide.js`
  （唔再 append `.dot`，改加 `dirty` class）。

**實測**（WebMaster 8011、CP-F `0x9830`，開 `hardware.json`＋`tasks.json` 並改動後者）
- 乾淨 tab：`dots=1`、`bg=rgb(240,165,60)`、`radius=2px`（實心方點）
- 未儲存 tab：`dots=1`、`bg=rgba(0,0,0,0)`、`border=1.5px rgb(240,165,60)`、
  `radius=50%`（空心圈）
- 截圖 `.devtmp/webmaster-tabdot-2026-12-08.png`。

<a id="7-727"></a>

### 7.727 2026-12-08（P1 任務邊界：模式生命週期搬去效果層；paint 只剩畫）

**用家定案**（[task-boundaries.md](../03_notes/task-boundaries.md)）：
- 效果管理屬**效果層**（`pixel_effect_task`），唔應該住喺 `pixel_paint_task`（佢嘅定義
  係配對＋抖動）。
- display 應該「一個任務不斷把緩衝提交出去」；render 管大部分硬件（LCD 走專用通道）。
- 顯示更新方式：**一頁一頁**（提交的緩衝＝一整頁）。

**P1 做咗（今次 commit）**
- 新 `firmware/components/tasks/pixel_effect_task/{include/nc_px_content.h, nc_px_content.c}`：
  模式表、registry／單一 mode 佇列（play_loop／play_count／play_interval）、`on_end`、
  步數與計時、圈尾 600 ms 保持、目錄 feed（`nc_mode_catalog_set_local`）、
  `nc_content_request_mode/stop`、狀態查詢——**全部 state 喺效果層**。
- 效果層 loop 每圈 `nc_content_tick()`；`pixel_paint_task` 每圈只做
  `take_apply → 建 layout → 畫一格／凍結 → step_done`，另加 3 個 callback
  （`nc_px_paint_apply_mode/restart_plan/fallback`，見 `nc_px_paint_hook.h`）。
- paint 舊 API（`nc_px_paint_*`）保留做**相容層**，全部轉問 content；指令 handler
  仍然喺 paint（暫），但只係轉發（`nc_content_request_mode/stop/on_end/reload`）。
- 舊 paint 碼淨減 **670 行**（3,177 → ~2,500），冇再持有模式狀態。

**上板實測**（CP-F `0x9830`、fw `4db44ed-dirty`、app `68986594`）
- 開機起播 → 每圈 log 由 `px_content` 出：`播放完一圈：保持 00:00／bar 0 600 ms` →
  `重播 mode：demo_buf（pass N）`（5.12 s 圈＋0.6 s 保持，同重構前一致）。
- `0x3103`：`id/elapsed/total/running` 由 content 答（pause 後 elapsed 凍結 1120、
  running=0；off 後 id=0／total=0）。
- `0x3105 id=3 delay=3000`：1.2 s 時仍然 id=4；3.7 s 時 id=3、elapsed 880（倒數正確）。
- `0x3106 action=0` 暫停（畫面保持）；`action=1` 熄燈；再 `0x3105` 恢復。
- `0xF087 on_end=next`（registry 改回 `["demo","demo_buf"]`＋`0xF06F` reload）：
  demo(3) 一圈後 → demo_buf(4)；`on_end=stop`：id=4、elapsed 5120、running=0（凍結）。
- `0x1005`：render／pixel_encode_task／display／pixel_paint_task／pixel_effect_task
  全部 `level=4、started=1`；`display.fail=0、ui.errors=0、draws` 上升。
- `status sys`：`h_int 36,343`、`h_ps 8,193,384`（同重構前排同一水平）。

**測試**：host `run_all.sh` 全綠（C 側冇改介面）；build 0 warning。

**未做（下一步）**
- P1b：指令 handler 由 paint 搬去 effect 的 action table（目前只係轉發）。
- P2：display 改全頁緩衝（2×153,600 B PSRAM、LVGL FULL、一頁一 submit）＋
  `display_out` 搬去 render（LCD 專用通道）。

<a id="7-728"></a>

### 7.728 2026-12-08（P2a：display 改「一頁一頁」——LVGL FULL＋2×整頁 PSRAM＋等回執）

**用家定案**（§4.1 task-boundaries）：唔要逐小塊更新，**一頁一頁**；提交的緩衝
＝一整頁（320×240×2 = 153,600 B）；「有緩衝才更新」。

**改動**
- `display_task`：LVGL 改 `LV_DISPLAY_RENDER_MODE_FULL`，兩個 draw buffer 放
  **PSRAM**（2 × 153,600 B）；`flush_cb` 交整頁 → `xTaskNotifyGive` 輸出 loop →
  等 `s_page_done` 回執（200 ms timeout）先 `flush_ready`（天然背壓）。
- 輸出 loop：整頁跑 stage 鏈（fmt／brightness／overlay）→ `nc_renderer_submit()`；
  完成 `xSemaphoreGive(s_page_done)`。**tile 環（nc_disp_q）退役**，`pipe` 欄位改報
  頁 mailbox 計數（slots=2、payload=153,600）。
- `drv_spi`：`tx_raw()` 見到 buffer 喺外部 RAM 就加 `SPI_TRANS_DMA_USE_PSRAM`。
  **呢個係關鍵**：唔加嘅話 IDF 會逐筆配 internal DMA bounce buffer（32 KB），
  整頁 153,600 B 分 5 chunk → 開機即 `ESP_ERR_NO_MEM`、`draws=0`。
  （S3 `SOC_PSRAM_DMA_CAPABLE=1`，PSRAM→GPSPI DMA 有速度限制但正確。）
- 診斷：submit／stage 第一次失敗會 log err code＋w/h/stride/fmt（之後靜默計數）。

**上板實測**（CP-F `0x9830`、fw `aee1929-dirty`、app `808151c2`）
- 開機：`顯示就緒：… LVGL FULL 整頁 2×153600 B（PSRAM）、stage 3：fmt,brightness,overlay`
- `status display`：`draws 33→155（互動時）`、`fail=0`、`flush_fail=0`、
  `pipe{en:1,slots:2,lines:240,payload:153600,puts:33,cons:33,drops:0}`
- 每頁成本：**stage 18.6–19.1 ms ＋ SPI 傳輸 16.7 ms ≈ 35 ms（上限 ~28 fps）**；
  idle 時 LVGL 唔重畫 → `fps 3`（正常）。
- UI 互動（`0x1401` enc_delta ＋ VBTN1 confirm）：`page=control_panel`、`draws` 上升、
  `ui.errors=0`、`pipe.drops=0`。
- 記憶體：`h_int 88,979`（internal draw buffer 2×20 KB 釋放）；`h_ps 7,883,128`
  （−307 KB 頁緩衝）。
- build：1,605,056 B、0 warning。

**未做**：P2b——把 `display_out` loop（同 renderer 提交）搬去 `render` 任務
（LCD 專用通道）；目前 loop 仍然喺 display，只係「一頁一頁」已落地。

<a id="7-729"></a>

### 7.729 2026-12-08（P2b：LCD 輸出 loop 搬去 render——硬件歸 render，display 只生產頁）

**用家定案**：render 專門處理所有硬件，LCD 走專用通道；display「一個任務不斷把
緩衝提交出去」唔應該自己做硬件。

**改動**
- `display_task`：抇走 `display_out` loop（`s_loops` 由 2 → **1**：只淨 LVGL 生產）。
  輸出步改成 API（`include/nc_display_out.h`）：
  `nc_display_out_bind()`（記 notify／回執目標）＋
  `nc_display_out_step(wait_ms)`（等一頁 → stage 鏈 → `nc_renderer_submit` → 回執）。
- `render_task`：新增 loop **`lcd_out`**（同 `push` 同一個任務；`s_loops` 1 → **2**），
  開頭 `nc_display_out_bind()`、每圈 `nc_display_out_step(5)`。
- CMake：render 只在 `NC_DISPLAY=ON` 才 include／link `display_task`
  （`target_include_directories` ＋ `idf::display_task`；`REQUIRES ${var}` 喺
  component discovery 階段攞唔到 display_task／`target_link_libraries(… display_task)`
  會變成 `-ldisplay_task`，兩者都試過失敗）。純 LED 的 build 零依賴。

**上板實測**（CP-F `0x9830`、fw `c8f07bc-dirty`、app `14760706`）
- `0x1005`：`render` **loops=2**（push＋lcd_out）、`display` **loops=1**；兩者 level=4／started=1。
- `status display`：`draws 39`、`puts=cons=39`、`fail=0`、`flush_fail=0`、`drops=0`、
  `stage_us 18,713`、`out_us 16,412`（同 P2a 一致）。
- UI 互動（`0x1401` enc_delta＋VBTN1）：`draws 121`、`ui.errors=0`、`pipe.drops=0`。
- 記憶體：`h_int 89,159`、`h_ps 7,883,644`（同 P2a 同級）。
- **回歸**：冇 display 的 `ESP32-S3-Matrix-LED-Textkit` 建置成功（839.8 KB）；
  host `run_all.sh` 全綠。

**未做（可選）**：renderer 的 boot／brightness 仍然喺 display component（今次只搬
「每頁提交」）。要連 init 都歸 render 係下一步（會掂 panel descriptor 同 TFT 熱載入）。

<a id="7-730"></a>

### 7.730 2026-12-08（P1b：模式指令搬到效果層 action table——paint 唔再識 0x3105 系列）

**為什麼**：P1 之後模式狀態已經喺 effect，但六條指令 handler 仍然住喺 paint
（只係轉發），邊界唔乾淨。用家定案：效果管理屬效果層。

**改動**
- 新 `pixel_effect_task/nc_px_content_action.c`：`0x3103/0x3104`、`0x3105`、`0x3106`、
  `0xF06D/0xF06E`、`0xF06F/0xF070`、`0xF087/0xF088` 六組 handler＋action table
  `"content"`＋廣播規則（MODE_SET／MODE_STOP＝EXEC_SILENT）。
- paint 刪走六個 handler、action table 入面對應六條、同 `s_px_bcast_rules`；
  `nc_px_paint_white()` 只留作相容（0xF06D 回覆改用 content 自己記的 white，
  effect 唔再 include paint header）。
- effect CMake：`REQUIRES … nc4`；`nc_px_content_action.c` 加入 SRCS。

**上板實測**（CP-F `0x9830`、fw `c8f07bc-dirty`、app 新）
- `0x3103` 起點 `{id:3, elapsed:4380, running:1}`。
- `0xF06D id=3` → `{"ok":1,"queued":3,"n":1,"mode":"demo","white":0}`；`0x3103` 即轉 id=3。
- `0x3105 id=4` → 切到 id=4（無 ACK，如 mp 語義）；`0x3106 action=0` → `running=0`、
  elapsed 凍結；`action=1` → `id=0`。
- `0xF087` → `{"ok":1,"on_end":"stop","v":2}`；`0xF06F` → `{"ok":1,"queued":"reload"}`；
  reload 後回 registry `list[0]`（demo）。
- `status display`：`draws 150→161`（互動）、`fail=0`、`flush_fail=0`、`ui.errors=0`、
  `pipe.drops=0`。
- 回歸：host `run_all.sh` 全綠；無 display 的 Matrix LED-Textkit build **+80 B** 照過。

**現時邊界**：paint 完全不識模式指令；模式狀態＋指令＋佇列＋計時全部喺
`pixel_effect_task`（`nc_px_content*`）。剩：renderer boot／brightness 仍喺 display。

<a id="7-731"></a>

### 7.731 2026-12-08（P2c：面板通道 boot 歸 render——P1/P2 邊界收尾）

**為什麼**：P2b 之後 LCD 的「每頁提交」已經喺 render，但面板／匯流排／renderer 的
**開機（init）**仍然由 display 做 → 硬件 init 同提交分兩個任務，邊界未收乾淨。
用家定案：大部份硬件歸 render。

**改動**
- `display_task`：把 `display_start()` 開頭那段（panel cfg → bus install →
  `nc_renderer_install` → 亮度 NVS → `nc_renderer_init`）抽成
  **`nc_display_panel_boot()`**（冪等，`s_panel_booted` 保護）＋
  `nc_display_panel_teardown()`；宣告放 `include/nc_display_out.h`。
- render 的 `lcd_out` loop 開頭叫 `nc_display_panel_boot()`（失敗只 log，display
  自己會再試）；display_start 亦叫同一個冪等入口，所以**邊個先跑都只 init 一次**。
- teardown 由 display_stop 叫（LVGL 失敗路徑亦改用 teardown）。

**撞到並修好**：boot log 寫 `"…（%s）——由 %s 任務發起"` 但只傳一個參數 →
`%s` 讀垃圾指標 → **開機 rst=4 panic、display.en=0**。修成單一 `%s` 後正常
（呢個係典型 varargs 地雷，之後 log 一律數清參數）。

**上板實測**（CP-F `0x9830`、fw `08fa3f5-dirty`、app `faf559bd`）
- `status sys`：`rst=3`（software reset，冇 panic）、`up_s` 正常。
- `status display`：`en=1`、`panel ST7789`、`bright=71`（NVS 持久值喺 boot 內套用）、
  `pwm=1`、`draws 77`、`fail=0`、`flush_fail=0`、`puts=cons`、`drops=0`、
  `ui.errors=0`。
- `0x1005`：`render loops=2`（push＋lcd_out）、`display loops=1`、兩者 level=4。
- build 0 warning；host `run_all.sh` 全綠；LED-only Matrix build 照過（NC_HAS_LCD 隔開）。

**邊界收尾狀態**：P1a／P1b／P2a／P2b／P2c 全部落地——模式生命週期＋指令喺效果層；
paint 只配對＋抖動；render 擁有 pixel push＋LCD 通道（boot＋每頁提交）；display 只
生產整頁緩衝（LVGL FULL＋等回執）。

<a id="7-732"></a>

### 7.732 2026-12-09（LVGL 顯示效能矩陣測試；報告 docs/03_notes/lvgl-perf-20261209.md）

**目的**：為 FULL（整頁）vs PARTIAL（dirty 區）兩方案做全面量測，並測
scratch 大小／雙 draw unit／D-cache 的影響，供取捨。

**方法**：同一塊 CP-F、同一 UI、每 30 ms 注入 `0x1401 enc_delta=+2` 滾動 3 秒；
`tools/bench/lvgl_bench.py` 直連序列埠量 `pipe.cons`／`stage_us`／`out_us`／`lv_us`；
`tools/bench/lvgl_matrix.sh` 自動改 `nc_lvgl_tune.h`／sdkconfig → build → OTA → 量測。

**結果（滾動頁率）**：
- PARTIAL scratch24＋2 units：**23.1 頁/s**（stage 6.88、SPI 6.84）
- PARTIAL scratch60／240：23.0／22.4（**加大冇幫助**）
- FULL 整頁＋2 units／1 unit：**12.4／11.2**（雙核 +11%）
- PARTIAL＋1 unit：23.3（雙核對 PARTIAL 冇影響）
- PARTIAL＋D-cache 64KB：22.2（慢 4%，internal 水位風險）
- 靜止全部 ≈4.1 頁/s

**結論**：量產維持 PARTIAL、scratch 24、2 draw units、cache 32KB＋64B line；
下一步優先減 stage（skip overlay／LUT、fmt）同雙 job ring 重疊。

**未決**：benchmark 映像 `h_int` 只有 8.5 KB（早前 ~40 KB），已還原 32KB cache
並 clean rebuild 仍一樣；疑 cache size 喺 bootloader（OTA 改唔到），待完整 flash 確認。

<a id="7-733"></a>

### 7.733 2026-12-09（LVGL 量產設定定案：1 draw unit；順手記 OTA 低記憶體事故）

**定案**：PARTIAL＋scratch 24＋**1 draw unit**＋cache 32KB＋64B line。
實測 22.7 頁/s（同 2 units 的 23.1 一樣，噪音內）、stage 6.5 ms、SPI 6.9 ms、
`h_int 47.5 KB`、`h_dma 39.7 KB`、drops/fail 0。雙 draw unit 只對 FULL 有 +11%，
但 FULL 唔係方向；關掉佢可以省 internal、避免記憶體壓力。

**事故記錄**：benchmark 期間（2 units build）internal 只剩 8.5 KB，OTA 會
`err_end_validate_fail`（`esp_ota_end` 唔夠 RAM 驗證）。處理方法：暫時喺
`/config/tasks.json` 將 `lvgl_task` level 設 −1 → reboot（UI 唔起、h_int 144 KB）
→ OTA 成功 → 還原 level 4 → reboot。已驗證 app `2a55aacc` 正常、`en=1`、draws 上升。

**另**：移除 `nc_ui_tick` 內兩個 `lv_refr_now()` 後，`lv_last_max` 由 17–48 ms 降到
0.1–0.5 ms（尖峰消失），但頁率冇變（22.5 vs 23.1，噪音內）——尖峰唔係樽頸。

<a id="7-734"></a>

### 7.734 2026-12-09（LVGL 任務改名／歸位＋純局部提交＋硬件擁有權收尾）

**改名／歸位**
- 任務＋component＋目錄＋源檔：`display`／`display_task`／`nc_display_task.c`
  → **`lvgl_task`**（`components/tasks/lvgl_task/`）；`render` 任務名 → **`render_task`**。
- `display_renderer`（panel init／rotation／亮度／rect submit）＝軟件 →
  **`components/sw/display_renderer`**；驅動層維持純硬件（`drv_spi`／`drv_i80`）。
- `display_pipeline` 的 queue／pipeline（零外部使用者）刪除；`nc_disp_stage.c`
  併入 `lvgl_task`；`components/display` 目錄消失。

**硬件擁有權**
- 只有 `render_task` 掂硬件：`px_start()` boot 面板；`lcd_out` 提交；
  `px_stop()` teardown；亮度由 `lvgl_task` 排 pending、render 上下文套用。
- `lvgl_task` 只做唯讀查詢＋排請求。

**提交模型（純局部）**
- LVGL PARTIAL 繪 dirty 區 → 持久 frame → pack dirty 矩形 → 只 stage 矩形 →
  `nc_disp_job_t{px,x,y,w,h,bytes,fmt,seq,ready}` → `render_task` 只送該矩形。
- SPI 每次只送 dirty rect（量測 ~61 KB／頁），亮度／OSD／切頁才 force-full。

**一併修正**
- `nc_ui_tick` 內 `lv_refr_now()` 移除（尖峰 17–48 ms → 0.1–0.5 ms）。
- 16 個 project preset `tasks.json` 改名；device `/config/tasks.json` 同步
  （`lvgl_task` level 4／core0、`render_task` level 4／core1）。
- 效能量產設定：PARTIAL＋scratch24＋1 draw unit＋cache32＋64B line；
  上板 22.7 頁/s、`h_int 47.5 KB`、drops/fail 0。

**工具／報告**：`tools/bench/lvgl_bench.py`、`tools/bench/lvgl_matrix.sh`、
`docs/03_notes/lvgl-perf-20261209.md`、`firmware/.../nc_lvgl_tune.h`（FULL/PARTIAL
與 scratch 行數開關）。

<a id="7-735"></a>

### 7.735 2026-12-09（LVGL Studio：renderdock-glass 9 頁復現重建；左右一齊切＋四操作可用）

**背景**：`#lvgl?t=renderdock-glass` 得 `control` 一頁綁到舊 `control_panel.json`；
其餘 8 頁（home／control-list／pixel／lab／network／remote／status／settings）
一係「未有 LVGL 復現」空狀態，一係被匯入的韌體內建頁（唔係 HTML 設計）。

**復現重建**（`ui_design/targets/renderdock-glass/fw/`，共 9 頁）
- 每頁照 `pages/<id>.html` 320×240 版面，只用 `obj`／`label`（兩個 renderer 都畫到）、
  真機 `.bin` 字型、hex 顏色；玻璃卡 `#121722CC`／漸變背景／chip／dot／bar 全部照稿。
- `home`＝7 行滾動選單（控制面板／Pixel 實驗／PixelLab／網路／遠端遙控／系統狀態／設定），
  每行 icon＋標題＋描述＋`›`，`nav` 7 項；其餘頁每頁有 3–5 個可聚焦列。
- 刪走 8 個「由韌體內建匯入」的重複頁（launcher／now_setting／pixel_controller／
  pixel_lab_apa／pixel_lab_pca／pixel_lab_rgb／ports／system；同 `ui_design/pages/`
  逐字相同，原稿仍在）。`fw.start` 改 `home`；`bind` 只留 `control → control_panel`。

**Studio 修正**（`79-lvgl.js`／`78-lvfont.js`／`server.py`）
- **renderer 自動選**：控制面板頁→真 LVGL wasm（harness 有意義）；其他頁→JS canvas；
  用家手動撳「真 LVGL」後換頁保留（`LV.wasmManual`）。
- **導覽**：`page.enter` 接受 HTML 分頁 id／fw id／韌體內建 id（`resolveSimPage`）；
  入頁推 history、返回 pop；左邊換頁同步右邊 HTML 分頁＋網址 `p=`。
- **四操作／鍵盤同一入口**（`simOp`）：wasm 非調整中按「返回」＝換頁 back（唔再俾
  `sim_back` 食咗）；鍵盤 ←→／Enter／Esc 同畫面四掣一致。
- **deep link 任何右邊模式都跟**：之前 JSON 模式會跳過 `applyDeepLink`，貼 link 會去錯頁。
- **zh_s 字型入 JS canvas**：`/api/lvgl/font?role=zh_s`（zh_hant_12）＋ `font()` 映射；
  `78-lvfont.js`／`tools/ui_fontbin.py` 修正 FP4 advance（÷16）→ canvas 同真 LVGL 都係 12 px。
- **canvas 支援 bg2＋grad＋bg opa＋border_opa**：之前兩層全屏漸變會填成一片實色，蓋死設計。

**驗證**（全部本機、唔需要板）
- `pytest tests/test_lvgl_studio.py`：**12 passed**（新加
  `test_renderdock_target_fw_covers_every_html_page`：9 頁覆蓋／nav id 存在／hex 顏色）。
- webmaster 全套：**348 passed, 2 skipped**；6 個 error 全部係 pytest 暫存目錄
  `WinError 5`（sandbox ACL，同本次改動無關）。
- `python3 tools/ui_spec.py check`：11 pages、**0 error / 0 warning**；
  `check-baseline`：18 檔／3 字型一致。
- headless Chrome（8012 test server）：9 個 `p=` 全部載入正確 meta／focus（1/7、1/4、1/3、
  1/5），左右分頁同步；home→確認→control（wasm，history 1）→返回→home（canvas）；
  旋鈕 4 格→remote→Esc 返 home；鍵盤→pixel；頁尾 chip 顯示「復現 9 頁 · 覆蓋 9/9」。
  wasm 手動模式下 9 頁各自截圖唔同、每頁有內容（bright 300–700 px），`sim_load_page`
  全部回 0 冇 abort。
- 未改 firmware；host C 測試本機 WSL 被 sandbox 拒絕（`Bash/E_ACCESSDENIED`），
  本次冇郁 firmware 所以未跑。

<a id="7-736"></a>

### 7.736 2026-12-09（主頁放大＋滾動選單；選定框品牌綠；移除 50 fps／頁尾）

**用家要求**：主頁排版太細；放大做滾動選單、用顏色主題、選定框跟控制面板用綠色；
右上 `50 fps` chip 同底部（★ 主控畫面／旋鈕捲動提示／heap 98K）兩個區域唔要。

**設計（HTML＋fw 同步）**
- 頁頭：圓形頁數 22→**28 px**、標題 12→**16 px**（zh），副題 12 px；刪 50 fps chip。
- 選單：玻璃卡 172→**190 px**（y42–232）；行高 24→**42 px**、pitch 44、icon tile
  **30 px**、標題 **16 px**／描述 12 px、狀態 chip 16 px；一屏 4 行＋第 5 行露 8 px
  提示可捲。刪頁尾整行（★ 主控畫面／旋鈕捲動…／heap 98K）。
- `fw/home.json` 用新 `scroll: true` viewport（內容高 312 px）；doc 頂層
  `focus_color: 0x3DDC97`。HTML 版保留 `overflow-y:auto`＋`scroll-margin`（focus 環唔被剪）。

**Studio（`79-lvgl.js`）**
- 新 canvas 功能：**通用 scroll 容器**（obj `scroll:true`）——layout 按 offset 排、
  `drawBox` 圓角 clip、`buildNav` 跟 focus 自動捲（底部留 6 px）。
- **`focus_color`**：焦點框可 per-page 指定；renderdock 9 頁全部綠色（wasm harness
  本身已綠），edit 模式維持琥珀。
- 換頁重設 scroll offset。

**驗證**
- headless Chrome（8011）：首屏 4 行＋第 5 行 sliver；focus 1→7 每步 ring y
  45→91→137→179/180→（捲到底 180）；最後一項確認入 settings、返回返主控；
  控制面板（真 LVGL）來回正常；wasm 手動模式下主頁靜態畫 header＋4 行、無爆版。
- `pytest tests/test_lvgl_studio.py` **12 passed**；layout checker 全頁 0 出界；
  `ui_spec check` 11 頁 0 err／baseline 一致。

<a id="7-737"></a>

### 7.737 2026-12-09（真 LVGL wasm 重寫：9 頁全部有 focus／scroll／四操作；renderer 預設 wasm）

**問題**：舊 `sim_main.c` 係控制面板專用 harness，wasm 對其他 8 頁只靜態畫
`obj/label/slider/bar`；Studio 于是自動切去 JS canvas，令「真 LVGL」掣睇落冇用、
畫面又縮到 320×240 一小塊。

**重寫 wasm（emsdk 7.0.4＋LVGL 9.6）**
- `sim_main.c` 新通用 interpreter：`doc.nav` 次序做 focus，**scroll 容器**（內容
  obj＋自動捲）、焦點框喺 `lv_layer_top()`（品牌綠／編輯琥珀）；確認＝把 widget
  `on_press` action 用 `postMessage({type:'dsh-lvgl',kind:'action'})` 交 WebMaster，
  focus 用 `kind:'focus'` 上報 footer。`control_panel` 頁保留輪式模式＋亮度 harness。
- WebMaster：`page.enter`→`enterPage()`（左右一齊切＋URL＋history）；其他 action→
  `runAction`；返回＝編輯中先 `sim_back`，否則 studio `goBack()`。
- 左 pane 永遠 **真 LVGL（wasm）**（初版有「真 LVGL ⇄ JS canvas」toggle，同日
  跟住 §7.738 移除；JS 版對照＝右邊 HTML 設計）。iframe 內 SDL canvas 用注入 CSS
  放大到左 pane 可用大小（`image-rendering:pixelated`）。
- 版本化產物 `static/wasm/lvgl/index_20261209e.*`（.js 185K／.wasm 1.1M／.data 180K），
  舊 `index_20261207e.*` 已刪；同步 `WASM_SRC`＋script version（最終 `?v=20261209h`）。
- 修正：`lv_obj_get_coords()` 前要 `lv_obj_update_layout()`（否則焦點框 0×0）。

**驗證（真 LVGL，8011 headless Chrome）**
- 主頁：focus 1/7→7/7 每步 footer 更新；焦點框跟 row（layout 後 y=47/91/135/179…），
  第 5 行起 scroll 自動捲；確認 row1 →「控制面板」，返回 → 主頁。
- 遠端頁：確認 → 換頁（history 1）、focus 1/3；返回 → 主頁 history 0。
- 控制面板：confirm 入 edit（`sim_debug` bit0=1）、rot 改模式、confirm commit、返回離開。
- 尺寸：iframe canvas 347×260（同右邊預覽比例一致），唔會細細塊。
- `pytest tests/test_lvgl_studio.py` **13 passed**（新增 wasm 產物／export 測試）。

<a id="7-738"></a>

### 7.738 2026-12-09（LVGL Studio：移除「真 LVGL ⇄ JS canvas」切換；左 pane 永遠真 LVGL）

**用家要求**：只需要真 LVGL 模擬器，唔需要 JS 版本——JS 版對照就係右邊的 HTML 設計，
左 pane 再顯示 JS canvas 只會混淆（之前係因為舊 wasm 只支援控制面板先被迫用 canvas）。

- `static/index.html`：刪 `#lvglWasmToggle` 按鈕；左卡片標題改「真 LVGL 模擬器」；
  iframe 一律 `display:block`、`.lvgl-device` 一律 `display:none`（唔再靠 `.wasm`
  class 切換顯示）。
- `static/js/79-lvgl.js`：刪 `LV.renderer`／`applyRenderer`／`setWasm` toggle／
  localStorage 選擇；新增 `showWasm()`（第一次載入 iframe、之後換頁只 `sim_load_page`）。
  `simOp` 四操作全部直接入 wasm（冇 canvas fallback）；footer 焦點永遠用 wasm
  `postMessage`。JS canvas 只留喺 DOM 做內部 layout／元件樹計算，唔對外顯示。
- 測試：`test_wasm_sim_build_present` 改為擋「toggle 番發」：`lvglWasmToggle`／
  `espwm_lvgl_renderer` 唔准再出現，index.html 要有 `#lvglWasmFrame` 同
  「真 LVGL 模擬器」。`79-lvgl.js` → `?v=20261209h`、rev `2026-12-09h`（其後字型修正見 §7.739、動畫補回見 §7.740）。
- 驗證（8011 headless Chrome）：toggle 唔存在、`#lvglStage` 無條件 wasm、
  iframe 347×260；鍵盤 ←→ 1/7→3/7；確認入 PixelLab、返回主頁 history 0↔1。
  `pytest tests/test_lvgl_studio.py` **13 passed**。

<a id="7-739"></a>

### 7.739 2026-12-09（真 LVGL 文字全部變方格：`LV_USE_FS_MEMFS` 未開，binfont 載入失敗）

**症狀**：左 pane 真 LVGL 所有中文變空心方格（數字／英文正常）；控制面板、主頁都中。

**診斷**：新版 lv_conf 由 LVGL 9.6 template 重新生成，`LV_USE_FS_MEMFS` 預設 0。
`sim_main.c` 沿用舊做法——`fopen` 讀 `.bin` 再 `lv_binfont_create_ex(&dsc)` 餵
`dsc.buffer`；LVGL 9.6 只有 `LV_USE_FS_MEMFS=1` 才接受 buffer path，否則
`LV_CHECK_ARG(dsc->path != NULL, return NULL)` → 三個字型全部 return NULL。
`font_of()` 於是 set 咗 NULL，LVGL 用 fallback（montserrat，冇 CJK）＋
`LV_USE_FONT_PLACEHOLDER=1` → 中文全部方格。
（`window.__lvglLog` 見到 `binfont /data/zh_hant_16.bin -> 0 line=-1`。）

**修正**：
- `lv_conf.h`：`LV_USE_FS_MEMFS 1`、`LV_FS_MEMFS_LETTER 65`（'A'）；`lv_init()` 會
  自動 `lv_fs_memfs_init()`。
- 重新 build＋版本化產物（現為 `index_20261209e.*`）；shell 加 `window.__lvglLog` 留 emscripten
  stderr，方便日後查字型／載入問題。
- 加 `sim_font_info()` debug export（font 指標／line height／字形 box_w）。
- 驗證：`__lvglLog` → `zh_hant_16.bin -> ... line=19`、`zh_hant_12.bin -> ... line=14`、
  `icons_16.bin -> ... line=18`；`sim_font_info` = zh 1／line 19／zh_s line 14／
  控 box_w 16／台 14／A 12。截圖標題「控制台」由 3 個空心方框變回真實筆畫。
  `pytest test_lvgl_studio.py` **13 passed**、webmaster 全套 **355 passed, 2 skipped**。

<a id="7-740"></a>

### 7.740 2026-12-09（真 LVGL 動畫補回：焦點框呼吸／滑動、模式輪 roll、綠點脈衝）

**用家回報**：「有一些動畫效果丟失了」。

**原因**：重寫 `sim_main.c` 時用通用 focus helper 取代咗舊 harness 的動畫 focus
frame——`ensure_focus_frame()` 冇再起 140↔255 呼吸動畫、`place_frame_around()`
即時 `set_pos`／`set_size`、`control_rotary()` 冇再叫 `roll_wheel()`，所以：
1. 焦點框呼吸光環冇咗；
2. 控制面板切 mode_card／bright_card 時外框係跳過去（冇 260 ms ease-out-back）；
3. 模式輪轉嗰陣 label／綠點冇 ±7→0 roll；
4. 中間綠點冇 256→300 scale 脈衝。
（其他頁亦只係即時跳焦點，冇過渡。）

**修正**（`sim_main.c`，同舊 harness 一致）：
- 恢復 `frame_x/y/w/h/opa` callbacks；`ensure_focus_frame()` 起
  `border_opa 140↔255、700 ms、reverse 700、repeat infinite` 呼吸。
- `place_frame_around(obj, edit, animate)`：`animate=true` 用 260 ms
  ease-out-back 動 x／y／w／h；頁面載入／返回用 instant。
- `control_focus()` 用 animate；`control_setup()` instant＋notify。
- 恢復 `roll_cb`／`pulse_cb`／`roll_wheel()`（六件 translate_y ±7→0、190 ms；
  中間綠點 scale 256→300、90 ms＋reverse 140 ms），模式 cursor 改變時觸發。
- generic 頁 focus 移動都用 animate（載入 instant），焦點框有呼吸＋滑動。

**版本**：`index_20261209e.*`、`?v=20261209h`、rev `2026-12-09h`。

**驗證**（bringToFront 後 60 fps）：
- 呼吸：`sim_frame_info(9)` border opacity 220→192→170（連續變化）。
- 切 card：frame y 28→77→114→145（overshoot）→136 settle（260 ms）。
- 控制面板 confirm→edit `sim_debug` 5121、rot 無 crash；字型仍 line=19/14/18。
- `pytest test_lvgl_studio.py` 13 passed、webmaster 全套 355 passed, 2 skipped。

<a id="7-741"></a>

### 7.741 2026-12-09（TFT 通用化 S1：總線契約 v2＋面板控制腳抽象；render_task 係最終 buffer 交付者）

**用家指示**：TFT 架構問題；`mp_Net-Core`／`mp_lcd_bus` 係參考；大多數東西保持通用。
另外提醒：`firmware/components/tasks/render_task` **最終會由佢交出所有緩衝**。

**計劃**：`docs/00_pm/tft-generic-architecture.md`（現況 P1–P9、目標 3 層、S1–S5 分期）。
- `render_task` 係唯一輸出層：pixel（LED）＋display（TFT）buffer 都經佢交硬件；
  `display_core`（panel＋bus＋ctrl）只係佢其中一個 backend 用嘅庫，唔另開 output loop。
- S1 做契約＋控制抽象（行為不變）；S2 才把 display backend 搬入 render_task＋async/TE。

**S1 實作**
- `nc_render_bus.h` 契約 v2：
  - `caps`：`WINDOW_CMD`｜`FRAMEBUF`｜`ASYNC`｜`TE`；`nc_render_bus_has()`。
  - `nc_render_window_t`（caset／raset／ramwr／xy_bytes／offset）。
  - 新增 optional `set_window()`（命令型送 CASET/RASET；framebuffer 只記 rect）、
    `present()`（framebuffer flush）、`wait_idle()`（async）。
  - SPI／I80 backend 實作 `set_window`＋`caps`；renderer 唔再自己砌 CASET／RASET
    （舊 backend／host mock 仍 fallback，向後相容）。
  - renderer 喺 install 做 capability 交叉核對（命令型要 WINDOW_CMD、RGB/DSI 要 FRAMEBUF）；
    submit 後如有 `present`／ASYNC `wait_idle` 就呼叫（renderer 契約仍然同步）。
- 面板控制腳抽象：新增 `include/nc_panel_ctrl.h`＋`panel_ctrl_gpio.c`
  （RST GPIO／背光 GPIO/LEDC、pwm_capable、wait_te、destroy）。`nc_renderer_cfg_t`
  加 `ctrl`（NULL＝renderer 建立預設 GPIO/LEDC 實作）；board 可換 I2C expander／PMIC，
  renderer 唔再直接 `gpio_set_level`／`ledc_*`。

**驗證**
- host test：`renderer_test` **78/78**；`run_all.sh` **全部通過**（41 支）。
- firmware build（WSL、ESP32-S3-Control-Panel-F／ModeTest）：**0x18a1f0 B**、
  分區剩 62%、`+352 B vs 上一顆`、0 warning。
- **未上板**（呢步行為不變；等 S2 或一次過 OTA 驗）。

**下一步**
- S2：把 `nc_display_out_step()` 的 stage＋submit 搬入 render_task 的 display backend
  （lvgl_task 只交頁面 job／環格）＋async double buffer＋continuous window＋32 KB chunk。
- S3：RGB／DSI framebuffer backend＋TE（P4）。

<a id="7-742"></a>

### 7.742 2026-12-09（TFT 改名：`sw/display_renderer` → `sw/tft`；型號 class ST7789／ST7796）

**用家定案**：`display_renderer` 係**純軟件**（操作具體 TFT 的面板層），唔屬 `driver/`，
留在 `sw/`；但命名要跟舊項目 `TFT.py` 的 class 名。

**改名**
- component：`firmware/components/sw/display_renderer/` → **`firmware/components/sw/tft/`**。
- 公開 API：`nc_renderer_*` → **`nc_tft_*`**；`nc_render_bus_*` → **`nc_tft_bus_*`**；
  `nc_render_*` header → `nc_tft_*.h`。
- 檔案：`nc_renderer.c`→`tft.c`、`nc_renderer_panel.c/h`→`tft_panel.c`／`nc_tft_panel.h`、
  `bus_spi.c`→`tft_bus_spi.c`、`bus_i80.c`→`tft_bus_i80.c`、
  `panel_ctrl_gpio.c`→`tft_ctrl_gpio.c`、`nc_panel_ctrl.h`→`nc_tft_ctrl.h`。
- host test：`tools/hosttest/renderer_test/` → **`tft_test/`**（run_all 更新）。
- **型號 class 層**（新）：`include/nc_tft_class.h`＋`tft_class.c` 註冊表；
  `st7789.c`／`st7796.c` 各自 `const nc_tft_class_t nc_tft_class_ST7789/7796`，
  id 同舊 class 名；engine 用 `nc_tft_class_find()`，冇 class 就用 generic descriptor。
  class 可覆寫 `pre_init`／`post_init`／`madctl`／`read_id`（將來 R3）。
- **命名衝突**（同 `nc_cfg_types.h`）：我哋嘅 bus kind 用 `NC_TFT_LINK_SPI/I80/…`；
  安裝 cfg 用 `nc_tft_install_cfg_t`（config 本身已有 `NC_TFT_BUS_*`／`nc_tft_cfg_t`）。

**驗證**
- `tft_test` **78/78**、`i80_backend_test` **22/22**、`panel_test` **24/24**；`run_all.sh` **全部通過**。
- firmware build：**0x18a3a0 B**（+432 B vs 上一顆）、分區剩 62%、0 error。
- **未上板**（改名＋class 薄層，行為不變）。

**下一步**：S2（display backend 搬入 render_task＋async／TE）。

<a id="7-743"></a>

### 7.743 2026-12-09（TFT 通用化 S2a：display backend 搬入 render_task＋雙頁 ring；上板 A/B +38%）

**用家定案**：`render_task` 最終由佢交出所有緩衝；S2 把 display backend 搬入 render。
今次做 **S2a**（邊界＋雙頁 ring 重疊）；S2b（async token／continuous window／chunk 統一）留下一步。

**邊界**
- `sw/tft` 收 `nc_disp_stage.c/h`（stage 鏈＝純 C，同 panel／frame 格式同一層）；
  `lvgl_task` 唔再擁有 stage 鏈／submit。
- `lvgl_task`：LVGL＋UI＋頁生產者。2 個整頁 slot（PSRAM）＋FreeRTOS queue；
  PARTIAL pack dirty rect→job；**唔等完成**，冇空 slot 就保留 dirty（背壓，唔掉頁）；
  OSD bars 以 job overlay 傳；換 OSD buffer 前 `page_drain()`。
- `render_task`：新 `nc_display_backend.c`——panel cfg／bus install／`nc_tft_install`＋
  `init`／stage 鏈（`driver.json:TFT.pipeline`）／亮度硬件／overlay／`nc_tft_submit`；
  `lcd_out` loop 叫 `nc_display_backend_step()`；`px_start`／`px_stop` 對稱 boot／teardown。
- `nc_display_out.h` 新契約：`nc_disp_job_t{slot,px,x,y,w,h,bytes,fmt,seq,OS overlay}`；
  `nc_display_page_take()`／`done()`／`note_stages()`／`take_brightness()`。
- `drv_spi`：PSRAM 來源加 **16 KB internal DMA bounce**。原因（真機實測）：雙頁之後
  CPU（LVGL／pack／stage）同 SPI DMA 同時讀寫 PSRAM → `spi_master: DMA TX underflow`，
  `spi_device_polling_transmit` 回 `ESP_ERR_INVALID_STATE`；704 頁有 **294 頁報廢（42%）**。
  Bounce 後 underflow 0、fail 0。

**驗證**（同一塊 CP-F `68:EE:8F:41:98:30`／cid 0x9830；`idf=v6.1.1`；OTA 後量）
- host：`bash tools/hosttest/run_all.sh` **41/41**；firmware build **0x18a5f0 B**
  （+288 B vs 前一顆）、新改動 0 warning。
- 頁率（同一 UI，3 秒注入 `0x1401 enc_delta=+2`／30 ms；`pipe.cons` delta ÷ 3 s；各 3 次）：
  - baseline（HEAD `0e2b241`）：靜止 **14.88／14.05／14.08**、滾動 **13.38／13.25／13.56** 頁/s；
    stage 11.95–13.05 ms、out 12.04–12.12 ms；`h_int 49,823`、`h_dma 42,035`。
  - S2a：靜止 **20.60／20.73／19.02**、滾動 **18.48／18.26／18.74** 頁/s；
    stage 16.68–16.86、out 13.88–15.10 ms；`h_int 31,587`、`h_dma 23,799`。
  - **滾動 +38%**（13.38→18.48 中位）、**靜止 +46%**（14.08→20.60）；
    `fail=0`／`drops=0`／underflow log 0。
- 代價：多 1 個整頁 slot（PSRAM +153,600 B；`h_ps` 7,883,636→7,727,984）＋bounce 16 KB
  （`h_int` 48.5→31.6 KB、`h_dma` 42.0→24.0 KB（最終 lazy bounce build：`h_int 30.9`／`h_dma 23.1 KB`））。S2 之下 OTA 仍成功
  （1,615,344 B／59.0 KB/s、`END ok`），冇再現低 heap 驗證失敗。
- stage 時間 12→16.8 ms 係 CPU／PSRAM 爭用（bounce copy＋雙頁並行）；整體頁率仍升，
  因為 stage／SPI 同 LVGL 下一頁重疊。

**順手修好嘅真缺口：display-only build**
- 之前 `render_task` 整份 `.c` 都 gate 喺 `CONFIG_NETCORE_PIXEL`；但生產 project
  `ESP32-S3-Control-Panel-F` **冇開 pixel**（只有 `lvgl_task`）→ 冇人 boot 面板，
  `display_start` 會回 `INVALID_STATE`。S2a 喺 `nc_render_task.c` 的 `#else` 分支
  加 **LCD-only render task**（`NC_HAS_LCD` 時 `NC_TASK_AUTO_REG(render)`，只跑
  `lcd_out`；`px_start/stop` → backend boot/teardown）。
- 驗證：production project build **0x171f70 B**（1.4 MB，pixel=n）；
  OTA 後 `status display`：`en=1、draws=187、fail=0、flush_fail=0`、
  `pipe.puts=cons=187`、`stage 12.3 / out 10.1 ms`、`ui.errors=0`、`h_int 98.5 KB`。

**未做（S2b）**：`write_pixels` async token；backend 內 double buffer（stage 同 SPI 互相重疊）；
continuous window（`begin/present`）；chunk 32 KB 統一。
**下一步**：S2b → S3（RGB／TE）。
（量測之後板已刷返 ModeTest 影像；production 的 display-only 路徑已另外 OTA 驗過。）

<a id="7-744"></a>

### 7.744 2026-12-09（每任務 CPU 時間量測：`status rt` 加 run counter＋`tools/bench/cpu_tasks.py`）

**目的**：唔靠估，量每個 FreeRTOS 任務佔用 CPU；睇清楚 S2a 之後顯示管線同 pixel 的比重。
詳細場景／原始表：[`docs/03_notes/cpu-profile-20261209.md`](../03_notes/cpu-profile-20261209.md)。

**做法**
- `main.c` 的 `status rt`：`CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS=y` 時多
  `rt_us`（FreeRTOS 原始 counter）＋每個任務 `run`（累計 µs）；冇開就維持舊格式。
- 只喺 **ModeTest project** 開（`ports/project/S3/.../sdkconfig.defaults`）；
  production 唔開，避免長期 overhead。counter＝esp_timer 1 MHz、u32（~71 分鐘溢出，
  區間內差值仍正確）。
- 新工具 [`tools/bench/cpu_tasks.py`](../../tools/bench/cpu_tasks.py)：兩次取樣
  `status rt`，`delta_run / wall`＝%core；分母用**所有任務 delta 的總和**（含兩個 IDLE，
  ＝兩核總容量）。`rt_us` 差值＝wall，唔係兩核總和。

**結果（同一塊 CP-F 0x9830、10 s 窗口、各 1–2 次）**

| 場景 | 兩核合計 | core0／core1 忙 | 顯示三任務（`lvgl_loop`＋`swdraw`＋`lcd_out`） | 頁率 |
|---|---:|---:|---:|---:|
| Control panel 靜止（呼吸框＋計時條＋pixel 播放） | **1.585 核（79.3%）** | 88.6%／69.9% | **1.455 核（72.7% 容量）** | 36.6 頁/s |
| 同頁＋旋鈕注入（+2／30 ms） | **1.71 核（85.4%）** | 94.7%／76.2% | 1.52 核 | 顯示已飽和 |
| 靜態 `settings` 頁（冇 invalidation） | **0.072 核（3.6%）** | 3.8%／3.4% | 0.023 核（1.15%） | **0 頁** |

- Control panel 靜止逐項（%core）：`lvgl_loop` 53.1、`swdraw` 52.3、`lcd_out` 40.1、
  `IDLE1` 30.1、`IDLE0` 11.4、`paint` 5.2、`enc_poll` 1.8、`decode0` 1.3、
  `encode` 1.0、`effect` 0.8、`hw_gpio` 0.8、`ipc1` 0.7、`push` 0.7、`esp_timer` 0.4。
- 旋鈕注入令 `decode0` 1.3→**5.4%**、`nc_log` 0.1→0.9%；顯示任務已飽和。
- **pixel 四任務合計只 ~7.7% 核**（paint 5.2、effect 0.8–2.7、encode 1.0、push 0.7）。

**結論**
- 靜態頁只 3.6% 容量 → 管線本身好平；control panel 的成本來自**持續 invalidation**
  （呼吸焦點框＋計時條，code 註解已記錄呼吸令閒置頁率 4.3→~23 頁/s）。
- 成本跟「頁數 × 面積」：20 頁/s×112 KB 同 36.6 頁/s（細頁）兩核都係 ~1.6–1.7 核；
  細頁多唔平——`lcd_out` 每頁固定成本（stage／window／submit／bounce）照付。
- 想減 CPU：優先減 control panel 閒置 invalidate（呼吸頻率／計時條更新率／細 dirty
  合併）；S2b async 只重疊 stage／SPI，唔會減每頁固定成本。


**每頁拆帳（同日再加 `pipe.stage_avg_us／out_avg_us／avg_bytes／pages_done`）**
- 10.21 s 窗口：**241 頁（23.6 頁/s）**、平均 **107,336 B**、平均 stage **15.73 ms**、
  平均 out **13.78 ms**；`lcd_out` CPU 5,991 ms → **24.86 ms CPU/頁**。
- **SPI 80 MHz 原始下限 = 107 KB×8/80 MHz ≈ 10.73 ms/頁**；`nc_spi_dev_frame()` 用
  `spi_device_polling_transmit()`（busy-wait），所以傳輸時間**直接計入 CPU**，唔係
  免費等 DMA。
- 其餘係 PSRAM→internal **bounce copy**、CASET／RASET／RAMWR 命令、stage 鏈
  （fmt LE→BE＋brightness）同每頁固定開銷。
- 頁咁大係因為**一個 union 矩形**：呼吸焦點框（卡邊）＋計時條的 union 幾乎是整張卡
  （107 KB），實際變更像素少；同 `nc_ui_spec.c` 註解記錄的「union 296×170（100,640 B）」
  一致。這是 `lcd_out` 高的主因。
- 對照：細頁狀態（36.6 頁/s、最後一頁 48.5 KB／750 B）`lcd_out` 40.1% core；
  大頁狀態（23.6 頁/s、平均 107 KB）58.7% core → **成本跟 bytes 走**。

**未上板／限制**：只在 ModeTest（有 runtime stats）量；production 冇開。`swdraw` 係
unpinned，只可報總量。數值包含 run-time counter 的少量 context-switch overhead。

<a id="7-745"></a>

### 7.745 2026-12-09（stage 鏈修正：brightness 100% 唔再跑 LUT；`lcd_out` −19.8 點）

**背景**：§7.744 量到 `lcd_out` 每頁 24.86 ms CPU；拆帳係 stage 15.73 ms＋out 13.78 ms。
用家問「20 MB/s 冇理由不夠用」，逐項追落去發現係**多餘 full-page pass**，唔關頻寬。

**原因**
- `nc_disp_stage_brightness(100)` 以前仍然跑 `process_color`：107 KB 一頁逐像素查
  identity LUT（讀＋寫）——完全多餘。
- `fmt` stage 又一個 full-page byte swap。
- 即係一頁 107 KB 要做 **兩次 read+write**（428 KB PSRAM 流量）才到 `out`；
  out 再嚟 bounce 107 KB。20 MB/s 本身夠，但流量係 5× 頁大小。
- `out` 的 13.78 ms 主要係 **SPI polling**（80 MHz 107 KB 下限 10.73 ms，
  `spi_device_polling_transmit()` busy-wait，直接計 CPU）＋bounce copy。

**修正**
- `nc_disp_stage_brightness()`：`p100 == 100` 時 `process = process_noop`（identity 唔使做）。
- 一行語義等價改動；預設鏈 `fmt,brightness,overlay` 的 stage 由兩個 pass 變一個。

**真機（CP-F 0x9830、10.2 s、253 頁、平均 107,030 B）**

| 指標 | 修正前 | 修正後 |
|---|---:|---:|
| `stage_avg_us` | 15.73 ms | **4.24 ms** |
| `out_avg_us` | 13.78 ms | 13.91 ms |
| `lcd_out` CPU/頁 | 24.86 ms | **15.72 ms** |
| `lcd_out` 佔核 | 58.7% | **38.9%** |
| 頁率 | 23.6 頁/s | 24.8 頁/s |
| 兩核忙 | 79.3% | 78.9%（仍然飽和） |

- 省落的 CPU 大部分被更多頁／`swdraw`／`lvgl_loop` 吸收（頁率 +5%），所以總 CPU
  仍然接近飽和——**per-page 成本**才係正確指標。
- 剩餘 `out` 13.9 ms：SPI busy-wait 10.73＋bounce ~2.5＋commands。下一步係 **S2b
  async**（`spi_device_queue_trans`＋semaphore，task 可以 sleep 等 DMA），預期
  `lcd_out` 再降到 ~5 ms/頁；如要做到 LED render 咁薄（只 submit／reclaim），
  再把 stage＋bounce 搬去獨立 lcd_encode 層（見 §7.744 討論）。
- 驗證：host 41/41；production build 0x1720e0、ModeTest 0x18a7f0；真機 page=control_panel。

<a id="7-746"></a>

### 7.746 2026-12-09（SPI data 改 interrupt queue：線路時間唔再計 CPU；`lcd_out` 38.9→13.8%）

**用家指出**：「提交完就走，線路時間同 CPU 時間有咩關係？」——完全正確；之前個
10.73 ms 係 **busy-wait** 造成，唔係物理上一定要食 CPU。

**原因**
- `nc_spi_dev_frame()` 的 data chunk 用 `spi_device_polling_transmit()`；IDF 內部係
  `while (!spi_hal_usr_is_done())` 空轉，所以 107 KB @80 MHz 的 10.73 ms 全數計入
  `lcd_out` 的 run time。

**修正**
- 新增 `tx_raw_wait()`：`spi_device_queue_trans()` 交 DMA →
  `spi_device_get_trans_result(portMAX_DELAY)` **block 喺 ret_queue 等完成**
  （任務 blocked、CPU 0）。Command phase 仍然 polling（1–5 B，可忽略）。
- Data chunk 全部改走呢條路；CS_KEEP_ACTIVE＋bus acquire 維持原本連續視窗語義。

**真機（CP-F 0x9830、10.2 s、兩次；control panel）**

| 指標 | stage fix 之後 | async SPI 之後 |
|---|---:|---:|
| `lcd_out` CPU/頁 | 15.72 ms（107 KB 頁） | **3.63 ms**（60.4 KB 頁） |
| `lcd_out` 佔核 | 38.9% | **13.7–13.8%** |
| 頁率 | 24.8 頁/s | **38.2 頁/s** |
| 兩核合計 | 78.9% | **71.5%**（同時做多 54% 頁） |
| `out_avg`（wall） | 13.91 ms | 8.49 ms |
| `fail`／underflow | 0／0 | 0／0 |

- 頁平均由 107→60 KB 係 UI union 狀態唔同；但即使按 bytes 比例，CPU/頁
  15.72→3.63 都遠超比例——消失的主要係 10.7 ms busy-wait。
- 省出的 CPU 立即變成產能：`lvgl_loop` 45→58%、`swdraw` 56%（不變）、頁率 +54%。
- 像素次序／顯示格式冇改（只改 transport 等待方式）；**未在我這邊目視**，計數
  `draws` 上升、`fail=0`。
- 限制：`get_trans_result` 用 `portMAX_DELAY`（同舊 polling 一樣冇 timeout）；
  SPI 其他用戶（LED）都行同一 frame path，未另板驗。

**下一步**：`lcd_out` 只剩 stage（~2.4 ms）＋bounce copy＋命令；要再薄可以
（a）LVGL 直接輸出 `RGB565_SWAPPED` 去掉 fmt pass，或（b）真正 async token／
`lcd_encode` 層（寫 internal chunk ring，render 只 submit／reclaim）。

<a id="7-747"></a>

### 7.747 2026-12-09（實驗：lcd_encode／lcd_out 分層＋SPI chunk streaming；render 3.8% 核）

**用家方向**：`render_task` 係節拍器，要盡量薄；可以加 `lcd_encode_task`；唔會另建第二個節拍。
今次係**實驗版**：把 stage＋copy 搬出 `lcd_out`，render 只做窗口／queue／reclaim。

**實作**
- 新 OS task **`lcd_encode`**（依附 render_task 宣告，`NC_TASK_LOOPS_MAX` 2→3）：
  `nc_display_page_take()` → 逐 band（8 KB internal）由 PSRAM copy → stage 鏈
  （fmt／brightness／overlay）→ band queue。
- `lcd_out`：只做 `nc_tft_frames_begin()`（窗口＋RAMWR）→ 每 band
  `nc_tft_frames_chunk()`（queue DMA＋block 等）→ `nc_tft_frames_end()` → `done()`。
- `drv_spi` 新增 streaming：`frame_begin`（acquire bus＋RAMWR）／`frame_chunk`（逐塊
  `queue_trans`＋`get_trans_result`，CS 保持）／`frame_end`（放 CS／bus）。
- `tft` 新增 `nc_tft_frames_begin/chunk/end`（format／幾何驗證）；bus 冇 streaming
  （I80 未實作）就退回逐 band `nc_tft_submit()`。
- buffer：3 × 8 KB internal band ring（`h_int 21.2 KB`）；因為 band 係 internal，
  PSRAM bounce 唔會再配（省 16 KB）。

**真機（CP-F 0x9830、10.22 s、244 頁、平均 107,321 B）**

| 任務 | CPU | %core | 每頁 CPU |
|---|---:|---:|---:|
| `lcd_out`（窗口＋queue＋reclaim） | 391.4 ms | **3.8%** | **1.60 ms** |
| `lcd_encode`（copy＋stage） | 1,065.3 ms | 10.4% | 4.37 ms |
| 合計 LCD 輸出 | 1,456.7 ms | 14.2% | 5.97 ms |

- 對照：S2a（stage 在 render）`lcd_out` **58.7%／24.86 ms/頁**；async 之後（60 KB 頁）
  **13.7%／3.63 ms/頁**；今次 107 KB 頁、render **3.8%／1.60 ms/頁**。
- 頁率 23.9 頁/s；`fail=0`、`flush_fail=0`、underflow 0；`draws` 由逐 band 變逐頁。
- 總 CPU（兩核）仍 ~71.5%；`lcd_encode` 出現喺 `status rt`，`lcd_out` 已經係最薄。

**未做／限制（實驗版）**
- 仍然用 LVGL 專用 producer API（`nc_display_page_*`）；**未抽 generic source
  contract**，所以 JPEG／raw video 未可以直接 plug（下一步）。
- `lcd_encode` 係 render_task 宣告下的一個 loop，未獨立成 `tasks/lcd_encode_task`
  component；OS task 名已經係 `lcd_encode`。
- display-only（production CP-F，pixel=n）仍然行舊 `nc_display_backend_step()`；
  未搬去 encode／out。
- 未接現有節拍（demand-driven；用家定案：唔另建第二個節拍）。
- 每個 band 都跑 stage：`border`／`checksum` 類 stage 的語義會變（預設鏈冇用）。
- 我未目視畫面（遠端只有 counters）；`fail=0`、`draws` 上升，顏色／方向要人眼確認。

**下一步**：generic `nc_disp_frame_t`＋source queue＋LVGL port；獨立 `lcd_encode_task`；
顯示-only build 搬同一條路；然後 JPEG／video source。

<a id="7-748"></a>

### 7.748 2026-12-09（頁大小分佈＋每種大小成本；剩餘 CPU／RAM／SPI 統計）

**新工具**：`status pages`（7 個 cumulative bucket：<1K／1–4K／4–16K／16–48K／
48–96K／96–128K／≥128K；每 bucket 記 pages／bytes／stage_us／out_us）＋
[`tools/bench/page_sizes.py`](../../tools/bench/page_sizes.py)（兩次取樣差額）。

**細頁係咩**：一「頁」＝LVGL 交出的**一個 dirty rectangle**（一個 job），bytes＝w×h×2。
細頁＝例如計時文字 361 B、slider／bar 1.3 KB；中頁＝一張卡 20–61 KB；
大頁＝呼吸框＋計時條的 union 112.5 KB；全屏＝153.6 KB。

**實測（CP-F 0x9830、20 s 窗口）**

| 場景 | 頁數 | 頁率 | 平均 bytes | stage | out（wall） | 合計/頁 | per KB |
|---|---:|---:|---:|---:|---:|---:|---:|
| Idle（<1 KB bucket） | 13 | — | 361 | 0.06 ms | 0.45 ms | 0.51 ms | 1.41 ms/KB |
| Idle（1–4 KB） | 7 | — | 1,296 | 0.04 | 0.47 | 0.51 | 0.39 |
| Idle（16–48 KB） | 2 | — | 19,915 | 0.32 | 3.38 | 3.70 | 0.19 |
| Idle（48–96 KB） | 7 | — | 61,568 | 0.80 | 7.00 | 7.80 | 0.127 |
| Idle（96–128 KB） | 413 | — | 112,480 | 1.59 | 12.88 | 14.47 | 0.129 |
| **Idle 合計** | 442 | 21.9/s | — | — | — | — | 2.32 MB/s |
| **Scroll** | 399 | 19.5/s | 112,480 | 1.60 | 13.06 | 14.66 | 2.19 MB/s |
| **全屏 selftest** | 229 | 11.3/s | 153,600 | 2.26 | 17.81 | 20.07 | 0.131 |

- 頁率的分母係 **union 面積**：idle／scroll 93–100% 都係 112.5 KB 大頁；
  細頁只佔 idle 的 ~4.5% 頁數、0.1% bytes。
- **細頁每 KB 貴 3–10 倍**：固定成本（窗口／RAMWR／chunk handoff／wakeup）約
  0.45 ms/頁；out ≈ 0.4–2.5 ms + bytes/9.3 MB/s；每 8 KB band 約 0.12 ms overhead。
- 全屏：wire floor 15.36 ms，out 17.81 ms（+2.45）；render CPU 2.27 ms/頁、
  encode 6.54 ms/頁（合計 8.81 ms/頁，11.3% core @12.8 頁/s）。

**剩餘資源（同一塊 CP-F、ModeTest、idle）**

| 資源 | 剩餘 | 說明 |
|---|---:|---|
| CPU core0 | ~15% idle | `lvgl_loop` 46.5%＋`swdraw` 57.2%＋其他；producer 係瓶頸 |
| CPU core1 | ~49% idle | `lcd_encode` 10.7%＋`lcd_out` 3.7%＋pixel 任務 |
| 兩核合計 | 74.1% busy／**25.9% idle** | core0 幾近滿、core1 仍有空間 |
| internal heap | **17.2 KB**（h_dma 9.5 KB） | ModeTest（pixel＋runtime stats）；production display-only 約 98 KB |
| PSRAM | **7.73 MB** | 足夠 2–3 個 153.6 KB video frame |
| SPI 80 MHz 1-lane | ~10 MB/s 上限 | 現在 idle 2.3 MB/s；全屏 30 fps＝4.6（46%）、50 fps＝7.68（77%）、60 fps＝9.2（92%，貼上限） |
| 全屏頁率上限 | ~56 fps（wall 17.8 ms） | wire floor ~65 fps；實際受 producer／UI 限制 |

- **新 source（JPEG／video）**：CPU 應放 core1（core0 唔夠）；buffer 用 PSRAM；
  30 fps 全屏可行，60 fps 只餘 8% SPI 餘裕。
- **細頁合併**係第二大槓桿：10 張 1 KB 細頁 ≈ 5.1 ms 固定成本；合併成一張 10 KB
  ≈ 0.6 ms。目前 UI 大頁為主，所以未係主要問題。

<a id="7-749"></a>

### 7.749 2026-12-10（UI 框架第一批：ui.json／auto registry／category／boot）

**用家方向**：UI 要係框架，頁面自動登記；兩種 JSON（LV 全域 vs page）；導航頁自動；之後 cache／command／clock。

**落地**
- `ui_design/ui.json`：全域 `start`／`refresh_ms`／`page_cache`／`categories[]`；runtime `/data/ui/ui.json` 覆蓋。
- `tools/ui_page_pack.py`：改 **glob `pages/*.json`**（`project.pages[]` 廢除）；meta 加 `category`；內嵌 ui.json。
- `ui_spec.py`：自動掃 pages、驗 category／start；baseline 加 ui.json。
- 新 `nc_ui_registry.c/h`：embedded meta ＋ FAT `/data/ui/pages/*.json` scan（1 s、只讀有變檔）、FAT 覆蓋／刪除回復、category 統計、gen。
- `nc_ui_data.c`：`ui.pages`／`ui.categories` provider 改由 registry；`ui.pages.count`／`ui.categories.count`／`ui.category.title`；`category.enter` action。
- `launcher.json` 改 items `ui.categories`、`category.enter`；新 `category.json` 模板（items `ui.pages`、title bind）。
- 開機頁：`/data/ui/start`（dev）→ `ui.json.start` → `project.start`；`nc_ui_load` 驗 registry，缺頁 fallback launcher。
- registry gen 變：launcher／category 自動 rebuild；current FAT page 被刪 fallback start。

**真機（CP-F 0x9830）**
- `ui.json.start=launcher` → 開機 launcher、5 categories（含 FAT 的 Lab）。
- `ui.json.start=control_panel` → 開機 control_panel、nav 4。
- FAT 上傳 `lab_test.json`／`lab2.json`（category lab）→ 1 秒內 Home 多 Lab；`category.enter lab` → category 頁 nav 2；`ui.confirm` → lab_test widgets 2。
- status `pages` 改 registry count（14＝12 embedded＋2 FAT）。
- 限制：page 切換仍然 rebuild；page JSON 要有 `nav`／`update`；command／cache／clock 未做。

**下一步**：page cache＋behavior 分層；representation cache helper；command descriptor；clock／timer。

<a id="7-750"></a>

### 7.750 2026-12-10（UI command descriptor：直接寫 cmd／data，動態參數）

- JSON `on_press`／`on_change` 除具名 action 外，可直接寫：
  ```json
  { "cmd": "0x3105", "data": [0, 3, 0, 0, 255] }
  ```
  或 1–4 個 step 的 array。
- `data` 解析：literal／`self.value`／`item.id`／`state:<key>`／`{"from":...}`；值夾 byte。
- Runtime `cmd_event_cb` → `nc4_bus_local_send()`（新 API）→ pack `nc4_pack_into` →
  `nctx` bus push＋kick；main B10 建 nctx 後 `nc4_bus_set_local()`。
- `ui_spec.py` 接受 command descriptor／array，驗 cmd 型別與 data item。
- 真機：FAT `lab_cmd.json`（button `on_press` cmd 0x3101）載入 errors=0、confirm 後
  仍 errors=0；command 日誌 `cmd 0x3101 → nctx`。
- 限制：未有 target/route 欄位、未有 cmd 白名單／payload schema；複雜邏輯仍用
  behavior C 或具名 action。

<a id="7-751"></a>

### 7.751 2026-12-10（representation cache：nc_cache＋UI registry metadata）

- 新 component `sys/nc_cache`：32 B header（magic/ver/codec/src_size/src_mtime/
  payload_len/payload_crc/hdr_crc）＋atomic save（tmp→rename、.bak）＋CRC 壞自動刪；
  codec=none（payload 係 caller 的 representation，唔係 zlib）。
- UI registry 接入 `/data/cache/ui_registry.ncr`：
  - fingerprint = 每個 page JSON 的 name/mtime/size（stat，不讀 JSON）＋ ui.json
    FAT/embedded hash；
  - hit → 直接 decode meta；miss → 現有 scan/parse，之後寫 cache；
  - 加／刪 page、改 ui.json → fingerprint 變 → 自動重建；
  - corrupt cache → header CRC 擋、刪檔、scan 重建；cache 只係 advisory。
- 真機（CP-F 0x9830）：
  - 12 頁 cache 2,484 B（vs page JSON ~100 KB，>97% 細）；
  - 加 `cachepage` → 2,688 B、pages=13；reboot log `registry cache hit：13`；
  - 上傳 100 B 亂碼覆蓋 cache → log `header／CRC 壞 → 刪`，自動 scan 重建；
  - 刪 cachepage → 2,484 B、pages=12。
- 現有 schedule／pixel layout／names／modes 保留自己 cache；未重寫。
- host tool `tools/cache_admin.py` 檢查 header／CRC（下載後用）。

<a id="7-752"></a>

### 7.752 2026-12-10（nc_clock：單一時間源＋render beat snapshot）

- 新 `sys/nc_clock`：
  - `nc_clock_now_us()`／`now_ms()`：read-only hardware counter，精確 elapsed 不經 task；
  - `nc_clock_publish_beat(interval_us)`：render beat timer（`render_tick`，20 ms）寫；
  - `nc_clock_beat_read()`：seqlock（單 writer、多 reader、無 mutex、retry 8 次）。
- `status clock` 新區塊；main weak 接入（冇 render 的 build 回 `en:0`）。
- 真機 CP-F：`status clock` tick 378→521 / 2.87 s ≈50 Hz；beat_age 0–10 ms；
  interval 20,000 us。
- 未做：timer 表／absolute due event queue（下一批）。

<a id="7-753"></a>

### 7.753 2026-12-10（render timer 表：absolute due＋event ring）

- `nc_clock` 加 timer 表：
  - `nc_timer_add(due_us, period_us, repeat, tag)`／`nc_timer_cancel(id)`；
  - render `render_tick` 每 beat `nc_timer_tick(nc_clock_now_us())`；
  - 只比較 absolute due，到期寫 event ring（`nc_timer_take_due`），不執行；
  - repeat：`due += period`；落後太多重設 `now + period`（避免爆追）；
  - 24 timers／32 events；滿了計 drops；`status clock.timer{active,events,drops}`。
- dev action `timer.test <ms>`：加一個 one-shot（tag=0xA5）做驗證。
- 真機 CP-F：`timer.test 500` → 2 秒後 `events=1, active=0, drops=0`；
  clock tick 377→557 / 3.6 s ≈50 Hz。
- 未做：JSON timers、page-scoped timer、event consumer／action dispatch。

<a id="7-754"></a>

### 7.754 2026-12-10（page JSON timers：page-scoped＋action dispatch）

- page JSON 新增 `timers`（≤8）：
  ```json
  "timers":[{"after":1000,"action":"page.home"},{"every":1000,"action":"ui.refresh"}]
  ```
- load page 時 `page_timers_start()`：`nc_timer_add(absolute due, period, repeat)`；
  page_reset 自動 cancel；render 只負責 due，UI `nc_ui_tick` drain event →
  `nc_ui_action_call()`。
- 最小 50 ms；未知 action／缺 every-after → errors＋大聲 log。
- `ui_spec.py` 驗 timers（array≤8、ms≥50、action 存在、arg 字串）。
- 真機：FAT `lab_timer`（after 1000 → page.home）進入後約 1 s 自動回 launcher；
  刪測試頁後 pages=12、errors=0。
- 限制：固定 interval；動態時間仍用 provider／behavior；timer 事件 consumer
  只在 UI（其他 subsystem 可自己 take）。

<a id="7-755"></a>

### 7.755 2026-12-10（UI 框架本輪收貨：四項指定全部落地）

**用家指定四項**
1. 兩種 JSON：`ui.json` 全域（start／refresh／cache／categories）＋`pages/*.json` 每頁。
2. 導航頁自動登記：packer glob＋FAT registry（1 s）＋Home／Category 自動。
3. 緩存系統：`nc_cache` representation cache＋UI registry metadata cache
   （12 頁 2,484 B；corrupt 自動刪／重建；加減頁自動更新）。
4. 指令控制動態參數綁定：JSON `{cmd,data}`／1–4 steps；literal／self.value／
   item.id／state:<key>；nctx local send。

**另加（討論落地）**
- 開機頁 `/ui/start` → `ui.json.start` → `project.start`。
- `nc_clock`：hardware time＋render beat seqlock（tick 50 Hz、age ≤20 ms）。
- render timer 表：absolute due＋event ring；page JSON timers（after／every→action）。
- dev tools：`page_sizes.py`、`cache_admin.py`、`cpu_tasks.py`。

**驗證**
- host 41/41；production／bare 建置 OK；`ui_spec check-baseline` OK。
- 真機 CP-F：launcher／12 頁／4 categories／errors 0；cache 2,484 B hit；
  clock tick 6,854（50 Hz）；timer events=1；FAT page 自動登記／刪除已測。

**未包含（下一階段，不是本 objective）**
- Page cache／behavior 分層（切頁仍 rebuild、control_panel 行為仍在
  `nc_ui_spec.c`）。
- UI compiled page representation cache。
- Command `to` target／cmd 白名單／payload schema。

<a id="7-756"></a>

### 7.756 2026-12-10（換韌體＝factory reset：恢復 `fw_hash` 變就清 `/data`）

**用家定案**：每次開機檢查「係咪第一次」；換新固件亦當第一次，清 `/data` 一次再 seed。

**查到的落差**
- `769d0c39`（2026-11-11）把「`fw_hash` 變 → `FORMAT_PENDING`」改成「保留 `/data`、只補缺檔」；
  但 `nc_boot.h` 註解、`main.c` 開頭流程仍然寫「換版就格式化」——文件與實作相反。
- 改動前真機（OTA `85772de2` 之後）：`storage.boot={prov:1,fmtq:0,fw_new:0}`、`fmt=-99`、
  21 支 `/data` 檔原封不動 —— 就係用家見到嘅「好似冇清」。

**改動**
- `nc_boot.c`：`fw_hash` 變且已 `PROVISIONED` → `NC_BOOT_FORMAT_PENDING`；log 改回
  「data 分區重建後重新建立底座」。
- 註解同步：`nc_boot.h`（寫明 11-11→12-10 反覆）、`main.c` 兩處（開頭流程＋B02 段）。
- 文件：`contracts.md` §6（表＋注意段）、`glossary.md`、`hw-pwm-uart.md`、
  AGENTS §0.5／§9＋維護表、status 舊 hw-pwm 段加指針。

**驗證**（CP-F `0xEAB4`、USB NC4 OTA、native IDF v6.1.1）
- 映像 1,635,232 B、sha256 `34c1a353…12287a`、`version=85772de2-dirty`；OTA 31.42 s。
- 首次開機：`boot={prov:1,fmtq:0,fw_new:1}`、**`fmt=0`**（本次真係走過 `nc_store_format()`）；
  `status sys`：`fw=85772de2-dirty`、`app=97538086`、`rst=3`、`idf=v6.1.1`。
- `/data` 重 seed：21 → **8 支**（`/config` 6 支＋`/cache/state.ncst`＋`/cache/ui_registry.ncr`）；
  `driver.json` 2,193→2,302 B、`tasks.json` 689→942 B（新 project preset，唔係舊檔）。
- UI：`pages=12`、`page=launcher`、`errors=0`、`fail=0`、`flush_fail=0`；
  `clock` 50 Hz（`interval_us=20000`）。
- pixel：`mode.state=0`、`steps 0/0` —— `/data/pixel` 係主機資產、project 唔 seed，
  factory reset 後要重新上傳。

**代價／後續**
- 每次 OTA 清：`/data/config`（用戶改過的值）、`/data/pixel`（模式／效果／map）、
  `/cache`（state／modes／store／WiFi 憑證）。
- 要「OTA 完即有內容」就每次推完跑一次 `tools/show_upload.py`（或 WebMaster 檔案頁）
  上傳 `/data/pixel`；要免手續就下一步考慮 `/pixel` 搬獨立分區或 seed 機制。

<a id="7-757"></a>

### 7.757 2026-12-10（`/ui` 與 `/pixel` 開機就有框架：目錄＋最小合法檔＋每夾一份說明）

**用家要求**：`/config`、`/cache` 開機有預設；`/ui` 同 `/pixel`（含 `effects`／`map`／
`modes` 三個子夾）都係必需品，但**唔需要具體內容，只要基礎框架**。原本 `seed_dirs()`
完全冇 `/ui`，`/pixel` 只有空目錄 —— 清 `/data` 之後，用戶連「東西應該擺邊、格式係點」
都睇唔到。

**改動（`main.c`）**
- `seed_dirs()`：加 `/ui`、`/ui/pages`、`/ui/fonts`（`pixel` 四層目錄本來已有）。
- `seed_presets()`：改用 `k_frame_files[]` 表逐個 `seed_bytes()`（缺檔才寫、唔覆蓋）：
  | 檔案 | 內容 |
  |---|---|
  | `/ui/ui.json` | 內嵌預設原文（weak `nc_ui_global_json()`；冇 display 的 build 唔寫），行為同 embed 一樣 |
  | `/pixel/registry.json` | `{"auto_play":0,"on_end":"loop","hold_ms":0,"list":[]}`（空清單，唔會自己播） |
  | `/pixel/effects/effects.json` | `{"version":1,"effects":[]}`（掃描器認得的空殼；catalog 會回寫這裡） |
  | `/pixel/{effects,map,modes}/README.md` | 各夾角色＋最小可複製範例（mode／map／effect 真實 schema） |
  | `/ui/{pages,fonts}/README.md` | 頁面覆蓋格式、字型檔名（zh_hant_16／12、icons_16） |
- 掃描器只讀 `*.json`／`*.nce`（UI 更只認 `.json`），所以 `README.md` 不會被當成內容。

**驗證**（CP-F `0xEAB4`、USB NC4 OTA、native IDF v6.1.1）
- 映像 1,637,696 B、sha256 `c4aa1d41…`；第一次推在一次 WRITE 超時（`0x2202 [8708,8732]`），
  之後 `BEGIN` 回 `err_begin_partition_conflict`（written=364,544）→ 送 `0x2205 OTA_ABORT`
  （回 `{idle:1,writing:0,target:ota_0}`）再推成功，31.77 s。
- 首開 `boot={prov:1,fmtq:0,fw_new:1}`、`fmt=0`；`fw=85772de2-dirty`、`app=ee0dfc78`、`rst=3`。
- `/data` = **16 檔**：config 6＋cache 2＋`ui/ui.json`＋2 個 ui README＋`pixel/registry.json`
  ＋`effects.json`＋3 個 pixel README（實際大小 36–484 B）。
- `/ui/pages` 熱載入：上傳 `probe.json` → `pages 12→13`（2 s 內、`errors=0`）；刪 → 12。
- `/pixel/modes` 可寫（上傳／刪 `_probe.txt`）；`README.md` 在場時 UI 仍 `pages=12`、`errors=0`。
- 像素：空 `effects.json` 照樣解析，`mode.state=0`（框架只有結構、冇模式可播，符合預期）。

**未做**：`/ui/pages`／`/pixel/{map,modes}` 唔放示範內容（用家明講唔要）；只放說明＋空殼。

**系統層 vs project 層（2026-12-10 用家補充）**
- 用家指正：呢個係**系統最基礎的預設形狀**，所有 project 要一樣。
- 現況：骨架全部住 `main.c`（系統層）→ 任何 board／project 都係同一個目錄＋檔案集：
  `/config` 6 支、`/ui`（ui.json＋pages／fonts＋2 支 README）、`/pixel`（registry＋
  effects.json＋3 個子夾＋3 支 README）。**project 只決定 `/config/*.json` 的內容**
  （有 preset 用 preset、冇就用 `k_min_*` 骨架），檔名同目錄不變。
- 修掉一個不一致：原本 `/ui/ui.json` 靠 `weak nc_ui_global_json()`（只有 display build
  有 lvgl_task）→ 冇 display 的 project 會少一支，形狀就唔同。改成 **main 自己嵌入**
  repo 全域 `ui_design/ui.json`（`main/CMakeLists.txt` 的 `_preset_ui`，同 project 無關）。
- 驗證（build 層，冇第二塊板可上）：
  - `ESP32-S3-Matrix-LED-Textkit`（非 display）建置成功；image 裡 `"page_cache"`、
    `"sliders-horizontal"` 各出現 **1 次** —— UI code 根本冇 link，所以嗰個就係嵌入的
    ui.json，證明非 display 都會 seed 同一支檔。
  - CP-F 上板：16 檔、`/ui/ui.json` **565 B＝repo 原檔 byte 相同**、`pages=12 errors=0`。

<a id="7-758"></a>

### 7.758 2026-12-10（開機直入重頁＋網頁「重啟」按鈕）

**用家問題**：① `ui.json` 設 `start` 之後，重頁（`control_panel`）開機黑屏；② 「runtime 跳得過去、開機唔得」；③ 網頁冇重啟按鈕，改完檔儲存後無法重啟。

**A. 開機直入重頁：兩個獨立原因（都已修）**
1. **次序**：`nc_ui_load()`（建頁）喺 `on_start` 跑，早過 loop task 建立（`lcd_encode` stack 4 KB、`lvgl_loop` 6 KB）→ 重頁食 24 KB 之後兩個 task 起唔到（log `loop [lcd_encode] 建立失敗（stack=4096）`、`draws=0`）。
   修法：`nc_ui_init()` 留在 `on_start`（臨時 buffer 早釋放），**只把建頁延後到 loop 第二個 tick**（第一個 tick 讓 LVGL 先配置繪製緩衝）。
   （第一次嘗試連 `nc_ui_init()` 一齊搬去 loop → heap 見底 panic `rst=4`，已回滾再改。）
2. **預算**：次序正確之後仍然只剩 191 B（24 KB 頁＋24 行 scratch 15 KB），上傳／旋鈕全失敗，OTA 會 `err_end_validate_fail`。
   修法：`NC_LVGL_SCRATCH_LINES` 24→12（−7.7 KB）、`LCD_BAND_SLOTS` 3→2（−8 KB，band 係 DMA internal）。

**上板驗證（CP-F `0xEAB4`）**
- 開機直入 `control_panel`：`draws` 173→220、`widgets=46`、`errors=0`、18 任務齊、`rst=3`。
- `h_int` **6,959 B**／`h_dma` 547 B（改之前 191 B）；**檔案上傳（4 KB chunk）成功**。
- 旋鈕注入 3 格 → `draws` 365→414、`drops/waits/fail=0`。
- 頁率 **19.5 頁/s**（2 band＋12 行；之前 3 band＋24 行係 21.9–22.7），可接受。
- 上傳 `/pixel`（Matrix-Show 那套 5 檔）後播放：`steps 79→232/256`、`elapsed 1,580→4,640 ms`。

**B. 網頁重啟按鈕**
- 頂部工具列 **`⟳ 重啟`**（永遠可見）＋側欄「重啟」＋IDE 工具列 **「儲存＋重啟」**。
- 共用 `rebootDevice()`（`75-shell.js`）：confirm → `POST /api/reboot` → 每秒 poll `/api/info` 並重試 connect（最多 40 s），成功重開 WS＋刷新 status／manifest。
- `ideSaveReboot()`：儲存失敗（tab 仍然 dirty）就唔重啟，避免用舊檔重開機。
- 實測：按頂部按鈕 → activity `ui POST /api/reboot`、板子重開（`up_s` 由 0 起）。

**提醒**：`ui.json` 的 `start` 係「開機讀一次」——改完一定要重啟，所以「儲存＋重啟」就係日常流程。

<a id="7-759"></a>

### 7.759 2026-12-13（`redo/1210-1755` 補齊 WebMaster＋經網頁服務 OTA）

**背景**：`1210-1755`（由 12-10 17:55 `925c0bed` 重建）只帶 UI／字型／投喂，`web_tools/`
對該 base **零改動**，studio 12-10～12-13 的 6 個 webmaster commit 全部落後，今日新開的
「模式手動設定」頁在 redo 上完全沒有。決定 redo 做正線，先補齊網頁服務再上板。

**搬落嚟的 6 個 commit（只搬 `web_tools/`，firmware／UI 一行都唔碰）**：
`85522f2a` 免權限一鍵開（`OpenWebMaster.command`＋指令小抄）、`1ea535e4` 換板後
`0x100D` 帶住舊 cid → 全部 timeout（點名前清返廣播）、`0c312aff` IDE 樹骨架目錄＋
上載目標跟當前目錄、`60597172` known-dir 顯示空目錄、`9931ae5b` 投喂 timeout 後補
`FILE_SCAN`、`22c33232` 指令頁「模式手動設定」0x3105／0x3106（`send_frame` no_ack 廣播）。

**順手修**：`tests/test_frontend.py` 的 `EXPECTED` 未加 `71-mode-manual.js`，令
`test_js_dir_has_exactly_expected_modules`／`..._in_expected_order` 兩支紅（studio 上同樣紅）。
加返之後 webmaster 測試 **357 passed, 1 skipped**；`node --check` 三個 js 通過。

**建置**（macOS，`idf=v6.1.1`）：`make.py build ESP32-S3-Control-Panel-F
--project ESP32-S3-Control-Panel-F-ModeTest --fresh` → 89 s，image **1,643,280 B**
（`0x191310`，分區剩 61%），比上一顆 −2,288 B。

**OTA 經 WebMaster**（`POST /api/firmware?apply=1&expect_chip=esp32s3`，唔使放手動／
唔使 BOOT）：**31.8 s**、`sha256=0142a31e…`、`applied=1`。

**上板驗證（CP-F `0x9830`，port `/dev/cu.usbmodem1401`，transport=cdc）**：
- `status sys`：`fw=690336b0`（＝`PROJECT_VER`，同 image descriptor 一致）、
  `app=0a7fb240`、`rst=3`、`idf=v6.1.1`。
- `0x1005` 任務表：`render_task`／`pixel_encode_task`／`lvgl_task`／
  `pixel_paint_task`／`pixel_effect_task` 全部 `level=4 started=1`。
- 開機入 `control_panel`：`模式目錄已更新（gen=0、0 筆）`、計時卡 `00:00 待機`
  —— 預期，因為 `fw_hash` 一變就 factory reset，`/data` 重新 seed（冇 mode／冇字型覆蓋檔）。
- FAT 可讀：`/api/file?path=/ui/ui.json` 回 `start=control_panel`（新預設已入 seed）。

**已知（唔係今次改動）**：`h_dma` 只剩 ~500 B，SD 的 `sdmmc_cmd: allocate_dma_buf` 隔幾秒
就 `err=0x101`，連帶 `nc_file_action: sha256 失敗`；舊 image（`4927ee29-dirty`）同一現象。
要修就要再壓 internal DMA（scratch／band 或 sha 的 buffer），另案處理。

<a id="7-760"></a>

### 7.760 2026-12-13（CP 計時卡：冇真播放都倒數得到）

**用家問題**：餵咗模式目錄（0x3102／0x3108），面板模式卡見到「測試模式」，但計時卡一直
`00:00 待機`，冇倒數。

**根因**：`cp_update_timer()` 用 `nc_px_paint_steps_played != NULL` 判斷「有冇 pixel 管線」。
ModeTest 有 pixel 任務 ⇒ `has_paint=true` ⇒ 永遠走真步數；但真播放要有
`/pixel/modes/*.json`，而板上冇資產（`px_content: 請求 mode=1：表入面冇（現有 0 個）`），
所以 `cur/total` 永遠 0 → 待機。目錄預覽那段 code 喺 `!has_paint` 之下，永遠跑唔到。

**改法**：預覽條件由「冇管線」擴到「冇管線 **或者** 冇任何播放中嘅 mode」：
`if (!has_paint || cur == 0 || total == 0)`。真播放中（cur/total 有值）照舊跟步數，
所以唔會影響正常播放；只係「有管線但未播」時，用目錄所選 mode 做 wall-clock 預覽。

**上板驗證**（CP-F `0x9830`、ModeTest、fw `da1f2ce6-dirty`、`app=d3304939`）：
- `modules/lab/feed_test_mode.py --seconds 30 --name 測試模式 --id 1` → 目錄 1 筆；
- device log 連續：`計時（預覽）：00:25 → 00:20 → 00:15 → 00:10 → 00:05 → 00:00`、
  `bar 238→193→146→100→54→18→0`；`ui.json on_end=stop` 生效，凍結喺 `00:00`。

**同場發現（未修）**：production `ESP32-S3-Control-Panel-F`（display-only）同日刷上同一塊板
會 reboot loop（`status` 全部 timeout、esptool 要撞幾次 usb-reset 才入得返）；
ModeTest 正常。另外 `/data` 寫檔仍然 `err_write_fail`、SD 一直
`allocate_dma_buf: not enough mem`（內部 DMA 只剩 ~440 B）——同之前 OTA／PSA 係同一個
記憶體病，另案處理。

**刷機不再需要按 BOOT**：`esptool --before usb-reset` 可以直接將板子送入 ROM bootloader
（實測 read/write-flash 全部正常），所以「按 BOOT 一齊插線」呢一步可以省。

<a id="7-761"></a>

### 7.761 2026-12-13（CP 倒數：轉旋鈕唔再即刻跳，確認先開始）

**用家**：「計時那裏要讓我調節後確定才會跳進去，現在一撥動就馬上跳。」

**根因**：預覽倒數用 `s_cp_cursor`（游標）揀目錄項；入 edit 之後每轉一格 cursor 就變，
`cur` 一變 `cp_update_timer()` 就 `s_cp_preview_id != cur` → 即刻由頭倒。

**改法**：
- 預覽改用 **`s_cp_active_idx`（已確認嘅 mode）**，唔用游標 → 調節期間倒數完全唔動；
- `cp_confirm()` 套用 mode 時順手清 `s_cp_preview_id`／`start_ms`／`stopped` →
  下一個 tick 由新 mode 全長重新倒（揀返同一隻都重嚟）。

**上板驗證**（CP-F 0x9830、ModeTest、fw `7b1e76be-dirty`、`app=79f16c70`）：
- 目錄餵 0x0101（5 s）＋0x0102（30 s），重開機後主動倒嘅係已確認嗰隻
  （log `mode 0x0102、30000 ms` → `00:30 … 00:00`、bar 276→0）；
- 轉旋鈕調節期間 log **冇再出現新的 `計時（預覽）` 重設行**（要現場扭實機確認手感）。

<a id="7-762"></a>

### 7.762 2026-12-13（internal DMA 見底 → `/data` 全死；少一個 LCD band 救返）

**症狀**：`/data` 讀寫全部失敗——`FILE_SCAN 完成：0 個檔`、`sha256 失敗`（連 16 B
`manifest.ncst` 都讀唔到）、WebMaster 檔案頁空白、上傳 `err_write_fail`、模式目錄
cache 只落得一半（第二隻名／長度重開機就冇）。`storage` 顯示 `free 7.1 MB`，
即係**唔係滿**、亦唔係分區壞（`fs_format` 後 `fmt` 由 -99 → 0，照樣寫唔入）。

**根因**：FatFS 要一個 DMA-capable sector buffer（512 B），但板上 `h_dma` 只剩
**~440 B** → `heap_caps_malloc(MALLOC_CAP_DMA)` 失敗 → 所有檔案 I/O 靜默失敗。
（同一時間 SD 一直 `sdmmc_cmd: allocate_dma_buf: not enough mem, err=0x101`。）

**改法**：`nc_render_task.c` 的 `LCD_BAND_SLOTS` 2 → 1（每條 band 8 KB internal DMA）。
代價：LCD 冇 double buffering（UI 靜態為主，可接受）；換到嘅 DMA 即刻救返 FatFS。

**上板驗證**（CP-F 0x9830、ModeTest、fw `d82ebcaf-dirty`、`app=8af644c8`）：
- `sys`：`h_int` 5,900 → **14,395 B**、`h_dma` 440 → **6,607 B**；
- `fs_format` + 重開機 → seed **16 個檔**（`/config/*`、`/pixel/*`、`/ui/ui.json`…）；
- 寫檔：`PUT /api/file?path=/t.txt` → `ok`、`sha256=2cf24dba…`，讀返 `hello`；
- 模式目錄：餵 0x0101（5 s）＋0x0102（30 s），**等 ~6 s 俾 cache 落盤**再重開機，
  兩隻嘅名同長度都保住（唔等就只會保住第一隻）；
- 倒數照跑：`00:05 → 00:04 → 00:02 → 00:01 → 00:00`（bar 276→0）。

**待跟**：`NC_LVGL_SCRATCH_LINES`（320×12×2 = 7.7 KB internal DMA）同 USB rx
frame buffer（8,205 B）仲可以再壓；production build（冇 pixel 任務）理論上更鬆，
但之前會 reboot loop，未查。

<a id="7-763"></a>

### 7.763 2026-12-13（真正抽 headroom：LVGL scratch 搬 PSRAM ＋ band 4 KB×2）

**用家問**：之前試過好多次都冇事，為何這次會爆？係唔係今次某個改動攞多咗緩衝？

**查證（唔靠估）**：
- **靜態 RAM 完全一樣**：用 `esptool image-info` 加總兩個 image 嘅 DRAM／IRAM segment —
  studio 12-12 build 同 redo 今晚 build 都係 **DRAM 40,912 B／IRAM 72,400 B**，
  即係今次新加嘅（軟件 SHA-256、亮度邏輯）冇令靜態 RAM 增長。
- **緩衝常數兩邊一樣**：`LCD_BAND_BYTES 8192 × 2`、`NC_LVGL_SCRATCH_LINES 12`
  （320×12×2 = 7.7 KB internal）、`usb.rx 8,205 B` —— `nc_lvgl_task.c` 兩條分支
  byte-identical。
- **呢塊板一直喺邊緣**：studio 自己 §7.758（2026-12-10）就記錄過**一模一樣**嘅病
  （`h_int 191 B`、檔案操作全失敗），當時靠「scratch 24→12、band 3→2」救返。
  今晚只係再跌穿一次；而且 free heap 會跟 uptime／操作漂移（studio 32 分鐘後
  都跌到 179 B），所以「之前試幾次都冇事」係因為每次都未跌穿。

**真正抽 headroom（唔再只係削）**：
- `nc_lvgl_task.c`：LVGL scratch（7.7 KB）由 internal 搬 **PSRAM**。scratch 係 LVGL
  繪製目標（CPU 畫、flush 再 blit 去 page frame），**全程唔經 DMA**，唔需要 internal。
- `nc_render_task.c`：`LCD_BAND_BYTES 8192 → 4096`、`LCD_BAND_SLOTS 1 → 2`
  （總量一樣 8 KB，但**恢復 double buffering**）。

**上板驗證**（CP-F 0x9830、ModeTest、fw `7aac617c-dirty`、`app=6644fbeb`）：
- `h_int` 5,900 → **21,727 B**；`h_dma` 440 → **13,939 B**（首次開機就自動 seed
  17 個檔，唔使再 fs_format）；
- 寫檔 `PUT /t.txt` → ok；模式目錄 5 s／30 s 兩隻正常；倒數 `00:05 → 00:00`。

<a id="7-764"></a>

### 7.764 2026-12-13（流暢度優先：LVGL scratch 搬返 internal）

用家定調：**主要想保持流暢度**。scratch 係 LVGL 每一筆 draw 都會寫入嘅繪製目標，
PSRAM 隨機寫慢過 internal → 搬返 internal DMA（7.7 KB）。

headroom 改由另外三樣供給，唔再靠 scratch：
- LCD band 16 KB → 8 KB（`4096×2`，仍然 double buffering）；
- OSD overlay 23 KB → PSRAM；
- 其餘唔再削。

**上板驗證**（CP-F 0x9830、ModeTest、fw `ee2c8fa9-dirty`、`app=58e07828`）：
- `h_int` 22,539 → **14,995 B**、`h_dma` 14,751 → **7,207 B**
  —— 仍然係爆之前（5,900 / 440）嘅 2.5–16 倍；
- 寫檔 `PUT /t.txt` → ok；factory reset 後自動 seed **17 個檔**；
- 模式目錄 5 s／30 s 兩隻正常。

<a id="7-765"></a>

### 7.765 2026-12-13（A/B：LVGL scratch 擺 internal vs PSRAM —— 冇分別）

用家要求「用數據驗證擺位有冇影響」，唔靠肉眼。做法：餵一隻 **300 秒**倒數模式
（每 tick 都重繪 bar，係連續 workloads），重開機 re-arm，之後用 `status rt` 量
10 秒內每個 task 嘅 CPU `run` 增量，再用 `0xF081` 量 LCD 幀數／幀間隔。

| 指標（10 s 取樣） | scratch=internal | scratch=PSRAM |
|---|---:|---:|
| `swdraw` CPU | 6.336 s（63.4%） | 6.337 s（63.4%） |
| `lvgl_loop` CPU | 4.782 s（47.8%） | 4.787 s（47.9%） |
| `lcd_encode` CPU | 0.683 s（6.8%） | 0.686 s（6.9%） |
| `lcd_out` CPU | 0.304 s（3.0%） | 0.300 s（3.0%） |
| LCD 幀數 | 504（**50.4 fps**） | 504（**50.4 fps**） |
| `avg_us` | 19,991 | 19,998 |
| `bad`／`overrun` | 1／3 | 0／1 |

**結論**：完全一樣（誤差 <0.1%）。原因：scratch 只有 **7.7 KB**（320×12×2），
遠細過 S3 嘅 **32 KB D-cache** → 長期 cache-resident，寫入唔會落到 PSRAM。
所以之前「搬 PSRAM 會慢」嘅顧慮喺呢個尺寸下唔成立。

**定案**：scratch 擺 **PSRAM**（多 7.7 KB headroom，量到零代價）；
`h_int` 21,423／`h_dma` 13,635 B。

<a id="7-766"></a>

### 7.766 2026-12-13（A/B 補充：**動態** workload —— 旋鈕注入、選框動畫）

用家指出：卡頓通常喺「有行為」時出現（例如選框滾動動畫），靜態倒數量唔到。
所以改用 **0x1401 HW_CTL 注入旋鈕**（`type=0xFE`、`label=enc_delta`、value=signed）
驅動真實 UI 動畫：每次 +1／-1 來回掃、60 tick（約 7.5 s），每邊跑 3 次；
用 `0xF081` 的 **1 ms histogram 差分**（唔係累計值）計「遲到幀」（≥22 ms）。

| 版本 | fps（3 次） | 遲到幀 ≥22 ms | `swdraw` CPU | `lvgl_loop` CPU |
|---|---|---:|---:|---:|
| scratch = internal | 50.5 / 50.5 / 50.6 | **0 / 0 / 0** | 62.7 / 62.4 / 62.5 % | 52.5 / 52.5 / 52.1 % |
| scratch = PSRAM | 50.5 / 50.5 / 50.7 | **0 / 0 / 0** | 62.7 / 62.9 / 62.7 % | 52.7 / 52.3 / 52.9 % |

**結論**：連動態選框動畫都係 **完全一樣**，而且 3 次都 **0 幀遲到**（最長幀 <22 ms）。
即係「肉眼見到嘅卡頓」唔係 scratch 擺位、亦唔係 LCD 掉幀造成 —— 兩個擺位都合格。

**真正值得再追嘅方向**（下一步，未做）：
- `swdraw` 佔單核 ~63%、`lvgl_loop` ~53% → 兩個夾埋幾乎吃滿一個核；
  動畫期間任何額外工作（每秒一次 `計時（預覽）` log 經 USB TX、timer、GC）都會被放大。
- 頁面切換／大面積重繪（focus frame 移動時的 invalidation 範圍）仲未量。

<a id="7-767"></a>

### 7.767 2026-12-14（關閉 focus 框「呼吸」動畫：閒置 CPU 62%→48%）

用家：「看上去有點慢，其實是動畫繪劃慢」。量到**真兇**：focus 框嘅 border_opa
140↔255、700 ms、`LV_ANIM_REPEAT_INFINITE` —— **即使唔碰 UI，每 16 ms 都
invalidate 整個框 bbox（~61 KB）**。studio 線 2026-12-12 已經喺 4927ee29 關過，
但 redo 線冇帶到。

改法：`cp_frame_pulse_start()` 加 `NC_UI_FOCUS_PULSE` 開關（預設 0 = 關），
callback 標 `__attribute__((unused))`，要開返就 `-DNC_UI_FOCUS_PULSE=1`。

**上板實測**（CP-F 0x9830、fw `de9f3ce0-dirty`、app 由 0x20000 直刷）：

| 情境 | swdraw | lvgl_loop | fps | 遲到幀 ≥22 ms |
|---|---:|---:|---:|---:|
| 閒置（呼吸開） | 62.0% | 49.8% | 50.4 | — |
| **閒置（呼吸關）** | **48.2%** | 47.3% | 50.4 | — |
| 旋鈕動畫（呼吸關） | 62.6–62.7% | 51.8% | 50.5–50.7 | **0** |

**結論**：
- 呼吸動畫白食 ~14 個百分點 CPU（閒置時），關咗係純賺；
- 但**旋鈕／選框動畫本身**仍然係 ~62%：每格要重繪「舊框＋新框」嘅 union 矩形
  （佢自己註解：296×170 ≈ 100 KB／格），呢個係動畫設計成本，唔係掉幀
  （3 次量測都 0 幀 ≥22 ms，50.5 fps）。
- 所以「感覺慢」更大機會係 **260 ms 飛行時間 ＋ ease-out-back 尾段過衝**，
  唔係繪製掉幀。下一步可選：縮短到 160 ms、或者細啲嘅焦點指示。

<a id="7-768"></a>

### 7.768 2026-12-14（試 A：focus 飛行 260 → 160 ms，量測差異輕微）

用家覺得選框動畫「慢」，試將 `cp_place_frame()` 嘅飛行時間由 260 ms 縮到 160 ms
（加 `NC_UI_FRAME_FLIGHT_MS`，預設 160，要返 260 就 -DNC_UI_FRAME_FLIGHT_MS=260）。

**旋鈕注入 3 次（每次 60 tick／7.5 s）**：

| 版本 | fps | 遲到幀 ≥22 ms | swdraw | lvgl_loop |
|---|---|---:|---:|---:|
| 260 ms | 50.5 / 50.5 / 50.6 | 0 / 0 / 0 | 62.6 / 62.7 / 62.4 % | 51.8 / 51.9 / 51.8 % |
| **160 ms** | 50.4 / 50.5 / 50.6 | 0 / 0 / 0 | 61.6 / 62.1 / 62.3 % | 51.7 / 51.9 / 51.9 % |

差異約 **0.5–1 個百分點**（因為注入每 100 ms 就 retrigger，動畫基本上一直喺跑）。
所以呢個係**手感**改動，唔係 CPU 改動 —— 用家現場睇過再決定保留 160 定改返 260。

**結果（2026-12-14 00:48）**：用家試完直接回饋「上一個版本好啲」→ **定案返 260 ms**。
`NC_UI_FRAME_FLIGHT_MS` 預設改返 260（參數保留，日後要試就 -D 覆寫）。
結論：呢類動畫時長係**手感**決定，唔係數字決定 —— 160 ms 量測上冇問題
（50.5 fps、0 遲到幀），但觀感反而太急。

<a id="7-769"></a>

### 7.769 2026-12-14（旋轉編碼器改 PCNT 硬件正交解碼；phases／filter／steps 可調）

**背景**：§7.686 第 3 點「Encoder 每幾格跳一批」——1 kHz 軟件輪詢仍會漏正交狀態，
當時已寫「如仍漏，下一步直接上 ESP32 **PCNT** 硬件正交計數」。舊專案用 MicroPython
`machine.Encoder`（`mp_Net-Core/slave/driver/enc_drv.py`），實作喺 `mp_Make-Tools/lib/micropython`
的 `esp32.PCNT` wrapper（`ports/esp32/modules/machine.py`：`phases` 1／2／4、`filter_ns`、
±32000 overflow 累加）。本輪照呢個語義搬入 C／ESP-IDF。

**改動**
- `driver/drv_enc`（對外 API 不變）：
  - 主路 = IDF `esp_driver_pcnt`：unit `low/high = ±32000`、`flags.accum_count = 1`
    ＋watch point ±32000（IDF 文件「Compensate Overflow Loss」3 步；**只開
    `accum_count` 唔夠** —— 冇 watch point limit event 唔會開，位置每 32000 count 跳返 0）
    → 過界由 driver 喺 ISR 累加，`pcnt_unit_get_count()` 直接回連貫位置。
    phases=4 開兩條 channel（A edge + B level／B edge + A level），edge 動作跟 IDF
    `rotary_encoder` 範例；方向同舊 `nc_enc_decode_step()` 表一致。
  - `phases`：4 = 每 edge 一個 count（預設）、2 = 只計 A、1 = 每格一個 count（B 低 HOLD）
    ——即 MicroPython `machine.Encoder(phases=1/2/4)`。
  - `filter_ns`：`pcnt_unit_set_glitch_filter`（clamp 12000 ns；80 MHz APB 硬件上限 ≈12787）。
  - `steps` 保留原義「幾個硬件 count 算一個邏輯步」，改用除數＋餘數
    （`nc_enc_steps_div()` 純函式，host 驗不變量）；預設 phases=4／steps=4 →
    **一格（4 個正交 edge）＝一步**，同舊版軟件解碼輸出一致。
  - 冇 PCNT（C3）或 PCNT 開唔到 → 1 kHz 軟件輪詢 fallback，`ESP_LOGE` 大聲講（唔靜默降級）。
  - 按鈕（confirm／back）同舊一樣 display loop polling＋700 ms 長按；虛擬注入（0x1401）不變。
  - 新診斷 API：`nc_enc_drv_hw()/counts()/phases()`。
- config：`nc_enc_cfg_t` 加 `phases`／`filter_ns`；runtime parser 預設 `steps = phases`
  （即 4／4／1000 ns）；`tools/ncportgen.py`、`tools/board.py` 同步驗 1／2／4 同 0..12000；
  CP-F `wiring.json` 明寫 `steps=4／phases=4／filter_ns=1000`，
  `python3 tools/sync_hardware_presets.py S3` 已更新 project 鏡像 hardware.json。
- `status display.input` 加 `src`（`pcnt`／`sw`）、`cnt`（PCNT 累計 count；sw 回 -1）、
  `phases`（實際倍率；sw 回 0）。

**驗證**（idf=v6.1.1 macOS，`06a48205-dirty`）
- host：`bash tools/hosttest/run_all.sh` **42/42**。enc_test 20/20（新增 steps 除數／餘數／
  抖動不漂移／不變量）；cfgstruct_test 250/250（新增 phases／filter 預設、phases=2 冇 steps → 2、phases=3 → invalid＋回 4）。
- build：ModeTest `0x193c40`（1,653,824 B、**+8,880 B**、分區剩 61%）；production CP-F
  `0x17ade0`（1,551,840 B、**+9,104 B**、分區剩 63%）。
- 上板（**已驗**，經 WebMaster `http://127.0.0.1:8011` 的 `POST /api/firmware?apply=1&expect_chip=esp32s3`）：
  - OTA：ModeTest image 1,653,824 B、sha256 `12d73bf5…2417`、**30.27 s**、`applied=true`；
    換 `fw_hash` → `/data` factory reset＋重 seed（預期行為）。
  - 重啟後 `status sys`：`fw=06a48205-dirty`、`app=7f019a31`、`rst=3`、`cid=38960 (0x9830)`、
    `idf=v6.1.1` —— 即新映像真係跑起。
  - `status display.input`：`{en:1, src:"pcnt", phases:4, cnt:8, edges:388, presses:1,
    virt:0, raw:15, pos:2}` → **PCNT 已安裝**（`src=pcnt` 只會喺 `nc_enc_drv_hw()` 為 true 時出現）。
  - **實體轉旋鈕**（用家右轉再左轉）：device log `ENC delta=+1 pos=3…14` → `ENC delta=-1
    pos=13…2`，每格 ±1、`virt` 保持 0（唔係虛擬注入）→ 硬件正交路徑真係計到；
    net count 8／4＝pos 2 對得上。`edges=388` 係「已 consume 的 |count| 總量」，
    含機械彈跳的來回 edge（net 變化仍然正確）——呢個係帳面定義，不是漏格。
  - 按鈕：`BTN back down（GPIO 8）`、`presses=1`；UI 由 control_panel 返回 launcher
    （nav=10、errors=0、fail=0）。
  - 全程 device log **0 條 error**；PCNT 安裝／watch point／filter 冇失敗。

**未做**（2026-12-14 晚補驗：`phases=1／2`、confirm、長按 700 ms／短按 back 都已實體驗，
見 §7.771）
- 第二粒編碼器（第二個 PCNT unit）未驗。
- P4 的 PCNT（4 unit）未特別調參；C3 冇 PCNT 只行 fallback。

> ⚠ **以下 §7.770–§7.777 係過程記錄（2026-12-14～15）**，保留當時上板／量測／發現嘅原貌。
> 入面好多中間狀態已被 **2026-12-15 快取 final v2** 取代，例如：
> - §7.770「真正快取行為全部未做／7 slot 只接 2 個」→ 現已 7/7＋final；
> - §7.771「`px_assets` 失敗記 EMPTY 待拍板／`px_layout` 未接線」→ 已定案；
> - §7.773 manager 有 `data`／KV／`get`／`peek`／`needs_rebuild`、`px_layout` KV n=1 →
>   **已移除**（manager 只做 registry／diagnostics）；
> - §7.773–§7.776 layout key 用 `assets_gen`、cfg cache ver 1、UI registry cache 永遠 miss →
>   已改（layout ver 4 純內容 key；cfg ver 2；NCRED 用 `key->version`）；
> - §7.775–§7.776 `schedule.ncc` 未接 hook、manifest 無 CRC validate／reconcile／刪 manifest 行為 →
>   已補（見 [`cache-files.md`](../03_notes/cache-files.md) §3）；
> - 各節嘅 fw／app／大小／manifest 項數係**當時映像**嘅數字，唔係最終。
>
> **現況**：本頁頂部「最新狀態」、§1–§6、§7.778 final 段；
> **技術權威**：[`../03_notes/cache-files.md`](../03_notes/cache-files.md)。

<a id="7-770"></a>

### 7.770 2026-12-14（統一快取 Phase A：nc_cache 表 ＋ status cache；零讀取路徑改動）〔過程記錄，非現況〕

**背景**：RAM 解析表（`s_maps`／`s_modes`／`s_show`）一直冇 key、冇失效、冇 owner；
重載只靠 `0xF06F`（測試區指令）。本輪只做第一步「集中表＋診斷」，唔改任何行為。

- 新增 `firmware/components/sys/cache_tbl/`：`nc_cache_tbl.{h,c}`（CMakeLists 獨立 component；
  初版叫 `sys/cache`／`nc_cache.*`，同日撞名修正，見下）。
  - 7 個固定 slot：`cfg`／`ui_pages`／`px_assets`／`px_mode_catalog`／`px_names`／
    `px_layout`／`res_index`，每個有名＋owner（寫死喺 .c，唔可以由呼叫端改）。
  - 狀態機：`EMPTY`／`VALID`／`STALE`／`DEFAULT`；API：`nc_cache_tbl_note/hit/miss`。
  - `nc_cache_tbl_status_json()` 自己寫 `"cache":{...}`（跟 `status_put_*` 契約）。
- `main.c`：`status` 加 `cache` block；`ph_storage()` 在 `cfg_fat_hash_sync()` 後
  `nc_cache_tbl_note(NC_CACHE_TBL_CFG, VALID, s_cfg_fat_hash, s_cfg_parse_us)`。
- `pixel_paint_task`：boot 與 `content_reload()` 的 `nc_px_layer_load_all()` 之後
  登記 `px_assets` 狀態（成功 VALID／失敗 EMPTY）——**只記錄，唔改行為**。
- Host 測試新增 `tools/hosttest/cache_test/`（狀態機記錄、hit／miss 計數、JSON 契約、
  cap 不夠回 0、非法 slot 安全），已加入 `run_all.sh` 的 TESTS。
- **驗證（2026-12-14 晚，WSL2 原生 IDF）**：
  - host：`bash tools/hosttest/run_all.sh` → **全部通過（含 `cache_test OK`）**。
  - build：WSL2 `~/esp/esp-idf` v6.1.1，ModeTest `esp_net_core.bin` = 0x194110（1,655,056 B，app 分區剩 61%）。
  - OTA：`tools/ota.py --port COM11 --addr 0xEAB4` → WRITE ok（28.9 s、55.9 KB/s）、END ok、APPLY；`status sys` `fw=2bf57125`、`app=fa5f7983`、`rst=3`。
  - 上板（`0xEAB4` 第二塊 CP-F、冇旋鈕按鈕）：`status cache` 見 7 個 slot；`cfg` = `valid`
    （key=4159442465、us=25337）；其餘 6 個 = `empty`（當時判為 display-only；2026-12-14 晚在
    `0x9830` ModeTest 覆驗更正：ModeTest 其實有 pixel 任務，缺 `/pixel` 時 `px_assets` 會登記
    `EMPTY`；見 §7.771）。broadcast STATUS_GET 被 FF 政策 DROP，要 `--addr 0xEAB4` 單播。
- **網頁工具（WebMaster，127.0.0.1:8011）流程實測**：
  - 已連接 `COM11 @ 0xEAB4`；`GET /api/status?keys=cache` 讀到同一份 7-slot 表（`cfg` valid）。
  - `POST /api/firmware`（raw body、`expect_chip=esp32s3`）→ **1,655,056 B／32.02 s／applied**；
    重啟後 `status sys` `fw=2bf57125`、`app=fa5f7983`、`rst=3`、`up_s=9`；`cfg.us=25880`。
  - 已知缺口：`POST /api/build` 仍失敗 —— `make.py doctor` 的 `idf.py`／`esptool` 檢查走
    `bash export.sh`（本機 bash 唔通），另 `board.py check` 報錯誤；`canBuild=true` 但實際唔通。
    可行做法：把 `IDF_PATH` 指向 WSL2 的 `~/esp/esp-idf`（Windows 進程見唔到），
    或修好 `make.py` 的 export 路徑（CRLF／bash）。
- **程式碼覆核（同日）—— 發現並修正一個真問題**：新模組最初叫
  `sys/cache`／`nc_cache.h`，同 repo **既有**的 `sys/nc_cache`（representation
  artifact cache：`nc_cache_load/save/drop`、NCRED 檔案格式，2026-12-10 §7.751）
  **header 同名**。兩個 component 都在 include path 上，同名 header 會令編譯器按
  include 次序揀錯檔（今次 main 剛好拎到新檔，屬僥倖）。
  - 已改名：component `sys/cache_tbl`、header `nc_cache_tbl.h`、API `nc_cache_tbl_*`、
    enum `NC_CACHE_TBL_*`；`main.c`／`pixel_paint_task`／host test 全部跟改。
  - 另修正 `cfg` slot 語義：由無條件 `VALID` 改為「任何一層缺檔／壞檔 → `DEFAULT`」
    （`nc_cfg_layer_bad("system"/"tasks"/"resources"/"hardware")`），唔再扮成有效。
  - 改名後重建＋再上板（WSL2 IDF v6.1.1；WebMaster `POST /api/firmware`）：
    **1,655,264 B／34.03 s／applied**；`status sys` `fw=3baa7a46`、`app=061db6a5`、
    `rst=3`；`status cache` `cfg=valid`（key=4159442465、us≈25906）；host 43 支全綠。
- 計劃與圖：`docs/00_pm/px-cache-plan.md`（含 §7 覆核發現、§8 接手須知）、
  `docs/00_pm/px-cache-flow.html`（v4）。
- **現時未完成**：真正快取行為（`assets_gen`、開機 hash 比對、自動失效、持久化縮小表、
  收走 `nc_px_layer_clear()`、狀態管理員）全部未做；7 個 slot 只接咗 2 個。

<a id="7-771"></a>

### 7.771 2026-12-14（快取 Phase A 覆核＋PCNT phases=1／2 與按鍵實體驗：macOS `0x9830`）〔過程記錄，非現況〕

**環境**：macOS 主力、`idf=v6.1.1`、CP-F `0x9830`（有旋鈕）、HEAD `4fc04d17`（clean）。
ModeTest 映像 **1,654,688 B（0x193fa0）**、sha256 `cd5704bd…`；`make.py build … --no-doctor`
（doctor 被無關嘅 SuperMini-16lane build dir 擋住）。`tools/ota.py --port /dev/cu.usbmodem11401
--addr 0x9830`：WRITE **29.5 s／54.7 KB/s**、END ok、APPLY；重開 `fw=4fc04d17`、
`app=08105c7d`、`rst=3`、`cid=38960`、`idf=v6.1.1`。

**快取 Phase A 覆核（CP-F ModeTest）**
- host：`bash tools/hosttest/run_all.sh` **43/43**（含 `cache_test OK`）。
- baseline `status cache`：7 slot 齊；`cfg=valid`、key=`926717265`、us≈25.7 ms；其餘 6 slot
  `empty`。`status cache` 輸出 1,152 B（pretty），遠低於 2,600 B 頁上限（plan §7 #7）。
- `cfg` 語義：上傳壞 `system.json`＋reboot → `cfg=default`、`cfg.sys.bad=1`；還原 → `valid`
  （§7 #2 改嗰段有效）。
- **新問題：`cfg` 漏查 `driver` 層（已修，見 §7.772）**。上傳壞 `driver.json`＋reboot →
  `status cache` 仍 `cfg=valid`（key 變 `1492204884`），但實際 `cfg.hw.def` 7→6、display
  消失、`act.run` 只剩 `sdio,spi,usb`。`nc_cfg_layer_bad("driver")` 本身支援
  （`nc_cfg_stat_of` 有 `s_dev_stat`），main.c 只查 system／tasks／resources／hardware。
  一行可補（當晚已補＋上板驗，見 §7.772）。
- `cfg.key` 範圍（§7 #3）：改 `system.json`（加空白）→ key **不變**（`926717265`）、state
  valid；改 `hardware.json`（`ENC.phases`）→ key 變（`14135861`／`1225352936`）。證實 key
  只 cover hardware＋driver，未 cover system／tasks／resources。
- `px_assets`：`/data/pixel` 缺 → `empty`；上傳
  `tools/hosttest/pxScan_test/fs/effects/effects.json` 到 `/pixel/effects/effects.json`＋reboot
  → **`px_assets=valid`**；刪檔＋reboot → 回 `empty`。⚠ **更正 §7.770**：ModeTest 有 4 條
  pixel 任務跑緊（`status rt`：paint／effect／encode／push；`display.pipe.en=1`），唔係
  display-only；之前 `empty` 係因為 `/data/pixel` 冇有效 effects（`load_all` NOT_FOUND →
  paint 記 EMPTY）。另 `px_assets` 失敗路徑記 `EMPTY`（唔係 `DEFAULT`），同 plan §2 R3
  「失敗要明示」有語意出入，待定。
- `ui_pages`／`res_index`：UI `pages=12`、`errors=0`、`page=control_panel`，cache 仍
  `empty`（§7 #6 未接線；grep 只有 cfg／px_assets 兩個 note call site）。
- `hit`／`miss` 全 0（§7 #4；模組外冇 call site）；`status ?` 目錄冇 `cache`（已修，見 §7.772）。
- §7 #1 撞名修正：`sys/cache_tbl`＋`sys/nc_cache` 並存、舊 `sys/cache` 已冇；macOS build OK。
- `cfg.act.match=0` 係 ModeTest 嘅 hardware／driver mirror 同 CP-F preset 唔同（設計如此，
  舊事，非今日 regression）。

**PCNT 未做項補驗（`status display.input`＋device log；`virt=0`、`raw=15` idle）**
- `phases=2`（`/config/hardware.json` 加 `"phases":2`，steps 預設跟 phases）：右轉 4 格 →
  `ENC delta=+1 pos=1..4` ×4、`cnt` 0→2→4→6→8、`edges` 0→8、`pos` 0→4；左轉 4 格 →
  `delta=-1 pos=3..0` ×4、`cnt` 8→0、`edges` 8→16、`pos` 4→0。→ 每格 2 count＝1 步，
  方向同 phases=4（右 +1／左 −1）。
- `phases=1`：右轉 4 格 → `delta=+1 pos=1..4` ×4、`cnt` 0→1→2→3→4、`edges` 0→4、
  `pos` 0→4；左轉 4 格 → `delta=-1 pos=3..0` ×4、`cnt` 4→0、`edges` 4→8、`pos` 4→0。
  → 每格 1 count＝1 步；方向同 phases=4，唔使 `invert`（idle 11）。
- confirm：`BTN confirm down（GPIO 9）`、`CP confirm：section=0 edit=0`、`presses` 0→1
  （入 edit；之後 back log `edit=1`）。
- 長按 back：21:27:20 down → 21:27:21 `longs` 0→1、`home → control_panel`、`errors=0`；
  `ui.json start=control_panel`，返 control_panel 係預期。
- 短按 back：`CP back（無 history）→ launcher`，`page=launcher`、`nav=10`、`errors=0`。
- 全段：每次實體動作只有一行 down、`presses`／`longs` 各 +1；冇彈跳重複觸發、冇漏格。
- 驗完已還原 `/config/hardware.json`（`phases=4`）＋reboot：`input {src:pcnt, phases:4}`、
  `cfg=valid`（key `926717265`）、UI `errors=0`、`draws=3`、`fail=0`。`/pixel/effects` 留咗個
  空目錄（`FILE_DELETE` 唔支援刪目錄），唔影響行為。
- **未做**：第二粒編碼器（第二個 PCNT unit）、P4／C3；`px_layout`／其餘 5 slot、Task B–F；
  `steps:0` 文件寫「=1」但 parser 只收 1..4。

<a id="7-772"></a>

### 7.772 2026-12-14（修正：`cfg` 漏查 `driver` 層＋`status ?` 目錄改由 block 表生成）〔過程記錄，非現況〕

**起因**：§7.771 覆核揭發壞 `driver.json` 仍報 `cfg=valid`；`status ?` 手抄目錄漏咗 `cache`
（同 `commands.md`「回可用 KEY 清單」語義唔一致，連 display／pages／clock／nce 都冇）。

**改動（`firmware/main/main.c`）**
- `ph_storage()`：`cfg_bad` 加 `nc_cfg_layer_bad("driver")`（`nc_cfg_stat_of` 本身支援
  `driver`／`devices`；壞檔 → `s_dev_stat.bad_json=1`）。driver 層**缺檔**仍回 build-time 預設
  （`missing=0`），唔當壞；壞檔／版本不符才報 `DEFAULT`。
- `status keys="?"`：由 `k_status_blocks` 即時砌（唔再手抄）；現時包 `cache`／`display`／
  `pages`／`clock`／`nce`（pixel build）等，同 `commands.md` §STATUS 語義對齊。

**驗證（macOS `idf=v6.1.1`、CP-F `0x9830`、build `PROJECT_VER=2a94f5b8-dirty`）**
- host：`bash tools/hosttest/run_all.sh` **43/43**。
- build：ModeTest `0x194030`（**1,654,832 B**、+144 B、分區剩 61%）；`git_dirty=true`（code 未
  commit 時 build）。
- OTA：`tools/ota.py --port /dev/cu.usbmodem11401 --addr 0x9830` → **29.5 s／54.8 KB/s**、
  END ok、APPLY；重開 `fw=2a94f5b8-dirty`、`app=e666af0a`、`rst=3`、`cid=38960`。
- 上板 baseline：`cfg=valid`（key `926717265`）、`input {src:"pcnt", phases:4}`、UI `errors=0`、
  `draws=3`、`fail=0`；`status ?` 見 17 個 key（含 `cache`、`display`、`pages`、`clock`、`nce`）。
- 壞 `driver.json`＋reboot → **`cfg=default`**（key `2174050828`）、`act.run=sdio,spi,usb`、
  display 消失（修前係 `cfg=valid`）；`status ?` 照正常。
- 還原 `driver.json`＋reboot → `cfg=valid`（key `926717265`）、UI `errors=0`、`draws=3`、
  `fail=0`、`input phases=4`。
- **未做**：`px_assets` 失敗記 `EMPTY` 語意（待拍板）；第二 encoder／P4／C3；Task B–F。
- 現況圖：**最新** [state-mgr-map.html](state-mgr-map.html)／`state-mgr-map.png`（7／7 接線、owner／gen／hit／miss、自動失效、上板數據；§7.773）；舊 [boot-cache-map.html](boot-cache-map.html) 係 Phase A 歷史快照（2／7）。

<a id="7-773"></a>

### 7.773 2026-12-14（統一快取狀態管理器落地：Task B／C／D／E；7/7 slot 接線＋查詢全經 manager）〔過程記錄，非現況〕

**目標**：由「Phase A 儀表板」升級成真正嘅統一狀態管理器——所有 cache 由一張表統籌，
所有組件搵嘢（config／pixel／mode／UI page／file index／layout）都經 manager。

**改動**
- `sys/cache_tbl` 擴充成狀態管理器核心：
  - `owner` 寫入權（slot→owner 寫死；錯 owner publish → `denied++`、回 0）；
  - `publish`（state/key/gen/us/data/bytes；gen 自動 +1）、`mark_stale`、`needs_rebuild`、`clear`；
  - 讀取：`get`（VALID→hit；STALE 回舊值＋miss；EMPTY/DEFAULT→NULL）、`peek`；
  - keyed-set：`kv_publish`／`kv_get`／`kv_count`／`kv_key_at`／`kv_clear`（px_layout）；
  - lookup ops：`set_lookup`＋`find`／`at`／`count`（owner 登記；所有人經 manager 搜）；
  - `on_path_changed(path)`：FAT 事件按前綴 mark_stale（pixel→assets/names/catalog/layout；
    ui→ui_pages；config→cfg；其他→res_index）；
  - `status cache` 加 `gen`／`bytes`／`denied`／`n`（輸出 1,724 B pretty，遠低於 2,600 cap）。
- **7／7 slot 接線（owner＝實際唯一寫入者）**
  - `cfg`（boot）：`main.c` publish；key=`nc_cfg_raw_hash()`（全部 config，唔再只 hw+drv）；
    壞 system／tasks／resources／hardware／driver→DEFAULT。config public getters
    （system／tasks／hardware／devices／resources／link／route）全部經 manager ops。
  - `ui_pages`（lvgl）：`nc_ui_registry_init/tick` register ops＋publish（key=fingerprint、
    gen）；count／at／find 經 manager；tick 見 STALE 會補 publish。
  - `px_assets`（pixel_paint）：`nc_px_layer_load_all()` register ops＋publish（key=RAM 表指紋、
    bytes=effect 數；失敗→DEFAULT）；map／mode／show／find／find_id 經 manager。
  - `px_mode_catalog`（mode）：boot／set_local／set_remote*／clear 即 publish（key=s_gen、
    bytes=n）；count／at／find 經 manager。
  - `px_names`（pixel_paint）：`load_all()` publish（data=字典指標、bytes=名數）；
    `nc_px_name_dict_global_str()` 經 manager find（miss 早段已見）。
  - `px_layout`（pixel_paint）：`nc_px_layout_cache_key(..., assets_gen)` 加 gen（5 個 paint
    呼叫點＋pxLayout_test）；layout load/build 公佈 KV；keyed-set n=1；miss 計數正常。
  - `res_index`（file_action）：`res_sync()` 發佈 NCMANIF（key=mtime^size、bytes）；`res_ops_find`
    → 新 `nc_manif_find()`；public `nc_file_index_find()` 經 manager。FAT 事件後 STALE 會即
    重新 publish（修過「res_index 留在 stale」）。
- **自動失效＋單一 writer**
  - file_action `manq_apply_one()`：append 後 `on_path_changed(e.path)`＋`res_sync()`。
  - paint `content_loop()`：每 ~1 s 對 pixel 樹指紋（effects／map／modes／registry 名＋size＋mtime）；
    指紋變或 `PX_ASSETS==STALE` → `content_reload()`（唯一 writer；唔使 0xF06F／reboot）。
  - UI registry tick：gen 變／STALE → publish；`nc_px_layer_clear()` firmware 只剩 load_all 內部叫
    （host 測試仍可 call）；publish owner 閘＝單 writer 機器閘。
- Host 測試：`cache_test` 擴充（owner denied／publish+gen／stale→rebuild／KV／lookup ops／status
  JSON）；`ncManif_test` 加 `nc_manif_find`（SET／FLAG／DEL）；受影響 run.sh 加 link cache_tbl。

**驗證（macOS `idf=v6.1.1`、CP-F `0x9830`）**
- host：`bash tools/hosttest/run_all.sh` **43/43**。
- build：ModeTest `0x195b80`（**1,661,824 B**、分區剩 60%、`git_dirty=true`）；
  OTA `tools/ota.py --port /dev/cu.usbmodem11401 --addr 0x9830` → WRITE **56.7 s／28.6 KB/s**、
  END ok、APPLY（該次較慢；前一次 1,661,344 B 為 29.7 s；image sha256 `a8ed6927…`）。
- 重開：`fw=c330cfc9-dirty`、`app=e4203f2a`、`rst=3`、`cid=38960`。
- baseline（未有 `/pixel` assets）：`cfg=valid`（key 1182155721、hit 32+）、`ui_pages=valid`
  （key 442998746、bytes 12、hit 2）、`px_assets=default`（gen1、miss 3）、
  `px_mode_catalog=valid`（key1、n0）、`px_names=default`、`px_layout=empty`、
  `res_index=valid`（bytes 1040）——**res_index 唔再 stale**。
- 上傳 `/pixel`（Matrix-Show 64px：effects／map／2 modes／registry）後（**冇 reboot、冇 0xF06F**）：
  - `px_assets=valid`（key 498490421、gen6、hit76/miss3）、`px_names=valid`（gen6、hit18/miss48）、
    `px_mode_catalog=valid`（key5、gen10、bytes2、hit1604/miss88）、
    `px_layout=valid`（key 2983942830、gen3、KV n1、miss3）、
    `res_index=valid`（key 315540965、gen11、bytes1377）、`cfg` hit35、`ui_pages` hit2。
  - `status cfg.modes {src:1,n:2}`；`display.mode {steps:256,total:256,elapsed_ms:5120}`、
    `draws=368、fail=0`、UI `pages=12、errors=0` → pixel 管線正常行。
  - 上傳 UI page（`/ui/pages/settings.json`，上一顆映像）→ `ui_pages` gen 1→2、key 變、errors=0；
    `res_index` gen 13、valid。
  - 自動 reload 證據：連續上傳 5 個 pixel 檔 → `px_assets` gen 1→6、mode catalog gen 8→10、
    res_index gen 11+，全部無 reboot；FAT 事件 mark STALE → owner reload 後回 VALID。
- **未做／限制**：Task F（cfg 開機 hash 跳過 parse——而家仍 25.2 ms）；layout KV hit 統計實機只
  見 miss（首次 build；cache_test 有 hit 測試）；`res_index` find 由 `nc_manif_find` host 測試
  覆蓋（板上冇 NC4 指令直接 call）；`nc_px_layer_clear()` 保留俾 host 測試。
- 圖：最新 [state-mgr-map.html](state-mgr-map.html)／[state-mgr-map.png](state-mgr-map.png)；舊 [boot-cache-map.html](boot-cache-map.html) 已標為 Phase A 歷史快照。
- 本地 commit：`3e855a46`（未 push；image 由 commit 前 dirty tree 建，fw 顯示 `c330cfc9-dirty`）。

<a id="7-774"></a>

### 7.774 2026-12-14（Task F 落地：cfg 開機 cache；hit 跳過 parse，cfg_us 25.5→14.9 ms）〔過程記錄，非現況〕

**目標**：Task F 原型——cfg 一個 domain 做開機 hash 比對、hit 跳過 JSON parse，量省幾多。

**做法**
- 新 `nc_cfg_raw_prefetch()`（`nc_cfg.c`）：一次過讀 5 個 layer（system／hardware／tasks／resources／driver，driver 唔存在 fallback devices），按原次序 feed raw hash；raw bytes 留 snapshot。`nc_cfg_open_ex()` 有 snapshot 就唔再開檔／唔重複 feed。
- `/data/cache/cfg.ncst`：header（magic `NCCFGC`／ver 1／`key_all`／`key_hw_drv`／`n_files`／struct sizes ×10／payload bytes／total／CRC）；payload＝`s_sys,s_tasks,s_resources,s_hw,s_dev` ＋ 5 個 `nc_cfg_stat_t`。key／ver／size／CRC 全部對得上 → memcpy 還原、`s_loaded=true`、跳過 `nc_cfg_boot_ex()` 的 cJSON parse。
- miss：由 snapshot parse（`nc_cfg_boot_ex` 照行）→ 排隊背景寫 cache；**唔喺開機路徑寫**。實測 FAT 寫 4 KB 要 184–278 ms，所以由主任務每秒 heartbeat 叫 `nc_cfg_cache_tick()` 寫（冇 fsync；斷電只會令下次 miss，header/CRC 擋壞檔）。`nc_cfg_boot()` 仍然 `raw_hash_begin/end`，NCSTATE FILE_FP 不受影響。
- `status cfg.cache` 新增：`hit`／`raw_us`／`parse_us`／`load_us`／`write_us`／`pending`／`wstep[8]`；`cj` buffer 288→512。
- 不變量：cfg cache 只係加速；key 唔夾、檔壞、version/size 錯、CRC 錯 → 照舊 parse 並重建，行為同 Task F 前一樣。

**量度（CP-F `0x9830`，經 WebMaster API；fw `22ff68cf-dirty`／app `088250de`；image 1,665,552 B、sha256 `d3d484f9…`；OTA 58.5 s）**
| 開機 | 情況 | raw_us | parse_us | load_us | cfg_us | 背景 write_us | key |
|---|---|---|---|---|---|---|---|
| boot 1（OTA 後） | miss | 11,809 | 12,718 | 607 | **25,486** | 183,920 | 1182155721 |
| boot 2 | miss（config 自動補值） | 11,684 | 12,766 | 1,898 | **26,702** | 277,873 | 1021879242 |
| boot 3 | **hit** | 11,684 | **0** | 2,803 | **14,890** | 0 | 1021879242 |
- 對比 Task F 前：`cfg_us` 24,996–25,187 us → **hit 14,890 us（省 ~10.1 ms／~40%）**；parse 12.7 ms 直接跳過；raw 讀 11.7 ms 仍要（NCSTATE fast path 用同一 hash）；load 2.8 ms。
- 手動失效：改 `/config/system.json` 加一個 newline → raw hash 變、key 4205606702、miss（parse 12,813 us）；build 後 key 穩定即 hit。
- `cfg cache write` 拆解（boot2）：mkdir 1.2 ms、open 1.4、hdr 0.1、data 76.7、flush 0.03、close 65.8、rm 97.6、rename 33.7 ms → 合共 277.9 ms；off boot path 所以唔影響 cfg_us。

**WebMaster 驗證（`http://127.0.0.1:8011/`，連 `/dev/cu.usbmodem11401` @ `0x9830`）**
- OTA 用 `POST /api/firmware?apply=1&expect_chip=esp32s3`（58.5 s）；reboot 用 `POST /api/reboot`；上傳用 `PUT /api/file`；狀態用 `GET /api/status?keys=cfg|cache|display`。
- 重新上傳 Matrix-Show 64px assets（effects／map／2 modes／registry）後，**7/7 slot valid**：
  - `cfg` valid（key 1021879242、hit 40、miss 2；hit boot cfg_us 14.9 ms）
  - `ui_pages` valid（gen 2、key 3325313590、bytes 12；上傳 `/ui/pages/settings.json` 後 gen1→2、key 變、errors 0）
  - `px_assets` valid（gen 3、key 498490421、hit 28／miss 6）
  - `px_mode_catalog` valid（gen 4、key 2、bytes 2、hit 888／miss 12）
  - `px_names` valid（gen 3、bytes 4、hit 6／miss 18）
  - `px_layout` valid（gen 1、key 3243679099、KV n 1）
  - `res_index` valid（gen 10、bytes 1507）
  - paint `draws 251／fail 0`、UI `pages 12／errors 0`。
- Host：`bash tools/hosttest/run_all.sh` **43/43**（cfgstruct_test 250/250；cache_test 等全綠）。
- **最終工具檢查**（WebMaster `GET /api/status?keys=...`，fw `22ff68cf-dirty`／app `088250de`，up_s≈198）：
  - `status ?` 17 keys 正常；`cfg.cache={hit:1, raw_us:11684, parse_us:0, load_us:2803, write_us:0, pending:0}`；
    `t={cfg_us:14890, state_us:3466, store_us:4995}` → NCSTATE fast path 亦 hit（3.5 ms）。
  - 7/7 slot valid：`cfg` key 1021879242（hit 47）、`ui_pages` gen2 key 3325313590 bytes12、
    `px_assets` gen3 key 498490421、`px_mode_catalog` gen4 key2 bytes2（n=2，hit 1510）、
    `px_names` gen3 bytes4、`px_layout` gen1 key 3243679099 n1、`res_index` gen10 bytes1507。
  - `modes {src:1,n:2}`；display `mode steps 256／total 256／elapsed 5120`、`draws 251／fail 0`、UI `pages 12／errors 0`。
- 本地 commit：`faf8d11f`（未 push）。

**限制**
- cache 只覆蓋 cfg；raw 讀 ~11.7 ms 仍在（要同 NCSTATE 一齊做 stat/hash 快路徑先再省）。
- miss 背景寫 ~184–278 ms（boot 後一秒內）；factory reset 後第一次 boot 因 cid／tasks 自動補值，通常要 miss 兩次先穩定 hit。
- cache codec 只在 ESP_PLATFORM 編譯（板測）；host 測試覆蓋原 parser 同 JSON 輸出，未直接測 blob encode/decode。
- 舊 `boot-cache-map` 仍係歷史；最新圖更新見 §7.774 後 `state-mgr-map`（已加 Task F）。

<a id="7-775"></a>

### 7.775 2026-12-14（統一檔案索引 auto-index：cache 檔寫完自動入 NCMANIF；新路徑唔使手動重建）〔過程記錄，非現況〕

**問題**：Task F 新增 `/data/cache/cfg.ncst` 之後，佢係開機 scan 之後才由 firmware 背景寫；WebMaster Files／`/api/manifest` 見唔到，要手動 FILE_SCAN／重建或重開機先見到新路徑。modes.ncst／names.ncc／layout `.ncc` 亦有同樣問題。

**做法（同一個 cache 框架）**
- `cache_tbl` 加 **file hook**：`nc_cache_tbl_note_file(path)`（`/cache/...` 或 `/data/cache/...` 自動正規化）；hook 未註冊前最多暫存 4 條，註冊時補送；自動過濾 `.tmp`／`.bak`／`.part`／`manifest.ncst`。
- `file_action`：
  - `nc_file_action_init()` 建 note ring＋註冊 hook；
  - `nc_file_scan_tick()` 冇 scan 時每 tick 處理一條 note：`resolve_path()` → `stat()` → `sha256_of()` → `manq_push(NC_MANIF_REC_SET)` → append manifest → `res_sync()` publish；唔使 `FILE_SCAN`。
- 各 cache owner 寫檔成功後 note：
  - config `cfg.ncst`（`cfg_cache_tick()` 背景寫成功）
  - mode `modes.ncst`（`save_now()` 成功）
  - UI `ui_registry.ncr`（`save_registry_cache()` 成功）
  - pixel `names.ncc`（`names_save()` 成功）＋`<key>.ncc`（`layout_cache_save()` 成功）
  - state `state.ncst`／`store.ncst`（`nc_state_file_save()` 成功）
- 文件：新增 **[docs/03_notes/cache-files.md](../03_notes/cache-files.md)**——`/data/cache/*` 全部檔案（格式／magic／owner／可重建性／cache_tbl slot／寫入時機／自動入索引）、三層框架圖、查詢入口、新增 cache 檔 checklist、重建／清除方法；docs/README、pixel-storage-layout、AGENTS、visual 已連。

**驗證（CP-F `0x9830`，WebMaster API；fw `1cc42dc7-dirty`／app `b2e173c3`；image 1,666,608 B、sha256 `6f2c6f00…`；OTA 59.3 s）**
- OTA 後第一次 boot（`/data` reset）：**冇手動 FILE_SCAN／重建**，等 ~12 s，`GET /api/manifest` 已見
  `/cache/cfg.ncst`（3,956 B、sha `eb89eeb1…`）＋`state.ncst`、`ui_registry.ncr`；`status cfg.cache={hit:0, raw_us:11914, parse_us:12698, load_us:616, write_us:189157, pending:0}`；`t.cfg_us=25585`。
- 上傳 Matrix-Show assets（WebMaster PUT）後：manifest 自動新增 `/cache/modes.ncst`、`/cache/names.ncc`、
  `/cache/85d97f19.ncc`、`/cache/c1569d7b.ncc`（25 項）；`res_index={valid, gen22, bytes2153}`；
  7/7 slot valid；UI `errors=0`、paint `draws 216／fail 0`。
- 重開機兩次（config 自動補值 → key 穩定）：第 3 次開機
  `cfg.cache={hit:1, raw_us:11799, parse_us:0, load_us:2812}`、`t={cfg_us:15000, state_us:3495, store_us:5073}`；
  manifest 27 項仍含 `/cache/cfg.ncst`；7/7 valid（cfg key 1021879242、ui_pages gen1 key1182147690、
  px_assets gen1 key498490421、mode catalog gen2 key1 bytes2、px_names gen1、layout gen1 n1 key553525081、
  res_index gen3 bytes2526）。
- Host：`bash tools/hosttest/run_all.sh` **43/43**（cache_test 加 file note hook；stateFile_test 加 cache_tbl link）。
- 限制：cache 檔被 firmware 修剪／刪除時，manifest 舊 entry 要等下次 boot／FILE_SCAN 清（上傳／刪除即時）；`schedule.ncc` 未接 hook；file note 只覆蓋 `cache_tbl` 框架內嘅檔。

<a id="7-776"></a>

### 7.776 2026-12-15（cache 刪除自動 manifest DEL＋命名／預算／重建澄清；Kconfig help 對齊）〔過程記錄，非現況〕

**背景／疑問**（用家 quote「超預算刪舊 .ncc」）：
- 「唔係按名稱做？」→ **查詢**係按名（mode 名／id → 目錄／name dict）；但 **layout cache 身份係內容 hash**
  `nc_px_layout_cache_key(mode->hash, map->hash, px, assets_hash, assets_gen)` → 檔名 `<8hex>.ncc`，唔係模式名。
  原因：layout 由 mode＋map＋px＋effect assets 編譯；任何一份內容改動 hash 即變，舊 cache 自動失效；
  同名不同內容唔會撞；名只係入口。詳見 `docs/03_notes/cache-files.md` §2.3。
- 「為何會超預算？」→ `.ncc` 係每組合一份編譯表；大 mode 可 460 KB（9,600 px × 3 entry），
  歷史 9 個 mode 共 715 KB，食爆 896 KB data 分區 → config／state／upload 寫唔入。
  所以有動態總預算 `FAT 剩餘 + 現有 cache − 96 KB`；加到新檔會超就按 mtime 刪最舊（LRU）。
  **ModeTest 2 個 mode × 124 B，實際從未接近預算**；呢個係大 mode 安全網，唔係日常路徑，
  之前一句「超預算刪舊 .ncc」講得太似常態，已於文件澄清。
- 「唔係用重建解決？」→ 係：`.ncc` 純派生，cleanup／LRU 刪咗，下次切 mode／prebuild 重建；
  但 rebuild 只保證正確性，**唔會釋放磁碟**；冇總預算就會重演食滿 FAT。分工＝cleanup（hash 失效）
  ＋LRU（容量）＋rebuild（缺檔回復）。

**發現／修正**
- 實測上一顆映像：manifest 有 `/cache/85d97f19.ncc`、`/cache/c1569d7b.ncc`，但下載 HTTP 404 →
  firmware 清理（`cache_cleanup_stale`）刪咗檔，manifest 仍留 ghost entry（因為之前 hook 只做 SET）。
- `cache_tbl` file hook 改為 `(path, present)`；新增 `nc_cache_tbl_forget_file()`；note ring 4→8。
- `file_action` hook／decode tick：present=true → SET（SHA-256）；present=false → `manq_push(DEL)` → manifest DEL → `res_sync()`。
- 刪檔位補 `forget_file`：paint `layout_cache_trim()`（LRU）、`cache_cleanup_stale()`；pixel `drop_layout_cache()`。
- **Kconfig help 對齊**：`NETCORE_PIXEL_LAYOUT_CACHE_FILE_KB` 舊 help 寫「0=32 KB」，程式實際 0 = 8 MB 實務上限
  （真正護欄是動態總預算）；已改 prompt／help 並註明 cache 名＝內容 hash、LRU／cleanup 會通知 manifest DEL。

**驗證（CP-F `0x9830`，WebMaster API；fw `11825cfc-dirty`／app `2779b294`；image 1,666,704 B、sha256 `e2b3ec22…`；OTA 60.3 s）**
- OTA 後第一次 boot：manifest 17 項，已自動見 `/cache/cfg.ncst`（3,956 B）＋state／ui_registry（冇 FILE_SCAN）。
- 上傳 assets → 自動見 modes.ncst／names.ncc／`.ncc`；再改 `/pixel/map/matrix.json`（hash 變）：
  - 舊 layout key `1182dc8c`／`16b6ba6e` HTTP **404**，且 **manifest 已自動 DEL**（唔再出現）；
  - 新 key `b65f7c7d`／`ce24db2b` HTTP 200、manifest 自動 SET；全部 manifest `.ncc` 都 200。
- 最後 reboot（config key 穩定）：`cfg.cache={hit:1, raw_us:11740, parse_us:0, load_us:2799}`、
  `t={cfg_us:14934, state_us:3490, store_us:5079}`；7/7 slot valid；
  manifest 24 項／cache 7 項：`cfg.ncst`、`modes.ncst`、`names.ncc`、`state.ncst`、`ui_registry.ncr`、
  `0ed5d76f.ncc`、`75ae8039.ncc`（2 個 `.ncc` 均 HTTP 200）；`px_layout` key 248895343（＝0x0ed5d76f）、KV n1。
- Host：`bash tools/hosttest/run_all.sh` **43/43**（cache_test 加 forget/DEL hook 測試）。

**限制**：`schedule.ncc` 未接 hook；LRU eviction 本身未在板上觸發（今次驗證係 cleanup 刪舊 key，兩者同一 `forget_file` 路徑）；
`NETCORE_PIXEL_LAYOUT_CACHE_FILE_KB>0` 硬限仍在（預設 0=8 MB 實務上限）。

<a id="7-777"></a>

### 7.777 2026-12-15（架構決策：Option A——保留 `.ncc`，統一 manager 框架，唔強求格式）〔過程記錄，非現況〕

**問題**：用家質疑 layout `.ncc` 同 state manager 並存係「不上不下」，問係唔係應該解構成更基礎單元、甚至放入 NCSTATE。

**核實**：
- NCSTATE：286 key、16 units；schema type 只 u8／u16／u32／i8／bool／enum；RAM store 12 B × 96 records，`nc_state_store_put()` 拒收 bytes；動態 key（`0xF0|hash24(name)`）目前只 s32。NCSTATE 係 B02 數值 state，唔係 blob store。
- NCSTORE：收 bytes 但限 96 B/value、32 records、4 KB，權威不可重建，塞唔入 layout。
- layout：compiled runs／jobs／aprog／flat6，124 B–460 KB，rebuildable；喺 RAM-only 要接受 boot／切 mode build（40–267 ms／大 mode）同 RAM 政策；格式同 NCSTATE／NCSTORE 本質唔同。

**決定（用家 2026-12-15 拍板 Option A）**：
- 保留 `.ncc` 持久 layout cache＋FAT 預算／近似 LRU／cleanup／prebuild；NCSTATE／NCSTORE／JSON 各守本份。
- 統一嘅係**框架**：`cache_tbl` 7-slot（owner／state／key／gen／hit／miss）、查詢 ops、FAT 事件 STALE、file hook → NCMANIF SET／DEL、auto-index、`status cache`、文件／cache-files.md。
- `.ncc` 係唯一「derived＋持久化＋自己 FAT LRU」例外；必須 rebuildable、內容 hash 名、刪檔通知 manager（已做）。
- 唔做大重構：唔改 NCSTATE 型別／容量、唔做通用 blob cache、唔重寫 layout RAM-only。B／C／D 只留作未來觸發條件（ghost／FAT 事故、RAM 政策大改、真係需要跨 reboot 通用 blob 時再評估）。
- 文件：`docs/03_notes/cache-files.md` §5（決策＋邊界＋重訪條件）；`px-cache-plan.md` §13。

**現況（未變）**：fw `11825cfc-dirty`／app `2779b294`；7/7 valid；cfg hit 14.9 ms、state 3.5 ms；manifest 24 項（cache 7 項、`.ncc` 全 200）；host 43/43。

<a id="7-778"></a>

### 7.778 2026-12-15（快取系統 final v2：manager 降級、layout v4、manifest 可靠、索引補齊）— final 段

> **狀態**：設計＋實作已落地（見 [`../03_notes/cache-files.md`](../03_notes/cache-files.md)）；
> 下面「最終驗證」已於 2026-12-15 clean build（`2349bd67`；含 layout range 修正＋`.part` 指紋修正）／OTA／上板後填；
> 未上板／未觸發嘅項目有明示，唔會當成已驗。
> 本節係**現況**；上面 §7.770–§7.777 只係過程記錄。
> 最終權威：[`../03_notes/cache-files.md`](../03_notes/cache-files.md)；
> final 設計：[`px-cache-plan.md`](px-cache-plan.md)；舊 plan：[`../04_evolution/cache-plan-history.md`](../04_evolution/cache-plan-history.md)。

**改動摘要**（詳情／操作／failure semantics／debt 見 cache-files.md）

- **Manager**：`sys/cache_tbl` 降級為 registry／diagnostics（唔係 cache owner；唔保管 data／唔做 IO／GC／鎖）；
  移除 `data`／KV／`get`／`peek`／`needs_rebuild`／`note`／`hit`／`miss`；`publish` 新簽名（去 `data`）；
  `status cache` 冇 `n`；7 slot／owner／state 語義不變；`note_drops()`；`on_path_changed` 前綴映射對齊；
  pre-hook note ring 16（真正 16）。
- **Layout cache（NCLAYOUT ver 4）**：key 改純內容（mode／map／px／assets hash／ver 4／NCE runtime 值數）；
  移除 `assets_gen`；`assets_hash` 補齊 kind／pixel_hint／name_id／nseg／step／spacing／offset／speed／reverse／
  全部 segment 欄位；`content_reload()` 清 next；save atomic；GC 只認 strict 8-hex `<key>.ncc`
  （唔碰 `schedule.ncc`／`names.ncc`）；legacy unlink 補 `forget_file`；`names_load` 只喺壞格式才 drop layout。
- **Manifest／file_action**：逐筆 CRC＋`nc_manif_validate()`；boot／`res_sync` 驗 header／records，
  壞／缺／半截自動 scan 重建；append／overflow／SHA／stat 失敗 → reconcile pending（唔靜默）；
  DEL 保證送達；刪 manifest 改為下次 tick reconcile scan（唔用 DEL stub）；note／manq ring 加大；
  filter 對齊 scan；store／schedule 自動入索引；`nc4_bus.c` tick mutex 令兩個 decode task
  唔會並行跑 file_action tick（command handler static buffers 仍屬 dual-decoder 剩餘風險）。
- **Cfg／UI**：cfg payload 改 parse 完、套 state／merge／CID 之前嘅 base snapshot；`CFG_CACHE_VER` 2；
  背景寫有限重試、成功才 note、失敗且主檔消失 → forget。UI registry：`nc_cache_load` 用 `key->version`；
  NCRED ver 2 真正 hit；corrupt 刪檔後 forget；key 唔夾保留檔。
- **Host tests**：`run_all` **44 支**（新增 `cacheFile_test`；`policy.json` expected=44）。

**最終驗證（2026-12-15 clean build `2349bd67`／OTA／上板；含 layout range 修正＋`.part` 指紋修正）**

| 項目 | 最終結果 |
|---|---|
| Host | `bash tools/hosttest/run_all.sh` → **44/44 全數通過**（`cacheFile_test` 新增、`cache_test` 重寫、`pxLayout_test` 加 [3b] range 子集 regression；`policy.json` expected=44；`run.sh` 48 支、4 bench 唔入 run_all） |
| Build | ModeTest **1,677,488 B（0x1998b0）**；fw **`2349bd67`**；idf **v6.1.1**；`git_dirty=false`；image sha256 `b76c50e06a4648c6ea64e9c7f10d169302a2865b64e67fb5e4ab899a1d64cdd6`；fresh 241 s；只有既有 LVGL deprecation／`reply_bin` warnings |
| OTA | **33.04 s**；1,677,488 B；sha256 同上；target **0xEAB4**；WebMaster `POST /api/firmware?apply=1&expect_chip=esp32s3` → `applied=true`；首次 boot `fw_new=1`（factory reset `/data` 後重新 seed） |
| 上板 | cid **60084（0xEAB4）**；fw **`2349bd67`**；app **`87e3b009`**；rst **3**；idf v6.1.1。boot1 cfg miss（背景寫 420612 µs）；boot2 **cfg HIT**（hit=1、parse_us=0、load_us=2789、cfg_us=14954）；state **fast=1**（state_us=3464、hit=1） |
| `status cache` | 上傳 sample pixel assets 後 **7/7 valid**（cfg／ui_pages／px_assets／px_mode_catalog／px_names／px_layout／res_index）；px_layout key **3772066855（0xe0d52c27）**、bytes 256（檔 300 B）、開機由快取讀取；UI key 1788982811 穩定、`ui_registry.ncr` 2676 B、冇 `.bak`；status 冇 `n` |
| Manifest | **24 項**（`/cache/state.ncst` 153、`/cache/ui_registry.ncr` 2676、`/cache/cfg.ncst` 3956、`/cache/names.ncc` 246、`/cache/modes.ncst` 38、`/cache/e0d52c27.ncc` 300 + 來源）；`.ncc` HTTP **200**。刪 manifest → reconcile scan 重建；寫壞 header → scan 重建；**record-level 壞 CRC**（flip 最後一個 byte）→ log `索引要 reconcile：記錄壞／截斷` → `FILE_SCAN 完成：27 個檔` → 重建 |
| 失效／清理 | 改 used effect（`eyes.step` 1→2）→ layout key 變 **0x2c8c7f56**、新檔 300 B、舊 `e0d52c27.ncc` HTTP **404**、manifest 只列新 key；log `cache 清理：刪走 1 個舊 key（目前有效 key=1）`；新 key 由快取讀取 |
| store／schedule auto-index | **已驗**：`STATUS_SET` 加 WiFi cred → `/cache/store.ncst` 56 B 入 manifest（log `NCSTORE：寫入 2 筆、56 B、gen=1`）；臨時 `tasks.json` 開 schedule（L4／core0）＋上傳 `/schedule.json` → `/cache/schedule.ncc` 110 B 入 manifest（`rt` 見 schedule；log `排程完成（1 cycle、共 3 筆、sent=3 drops=0）`）；測試後由 final OTA reset 清走 |
| LRU／budget | **以測試 build 驗**（`2349bd67` + 臨時 `CONFIG_NETCORE_PIXEL_LAYOUT_CACHE_KB=1`；dirty 1,677,280 B／sha `07ea60fd…`／app `1216c09f`／OTA 32.42 s）：5 個 mode 預建 → log `快取超預算（768 + 272 > 1024）→ 刪最舊 /data/cache/e0d52c27.ncc`；最終 4 個 `.ncc`（300+188+156+124 = 768 B），manifest 4 項同 FS 一致、全部 HTTP 200；臨時 config 已還原，final image 用預設 0（動態預算） |
| commit／image sha256 | 本地 commit **`2349bd67`**（未 push；前 code commit `0314bc90`、docs `07fc69d3`）；image sha256 **`b76c50e0…`**；docs 更新為下一個 commit |

> **追加修正（由板上驗證發現）**：① `nc_px_layout_build` 以前用 `total_need`（range 後總數）
> 做 `group_fill` 的 tmp 上限；group 大過 range（例如 group 64、range 0:16）會 fill 唔落 →
> 靜靜 skip（`skip_empty`）。已改為 `total_full`，加 `pxLayout_test` [3b]。② `px_tree_fp`
> 以前連 `.part` 都計 → 上傳開始即 reload，曾令 FILE_CHUNK ACK timeout；已忽略
> `.part/.tmp/.bak`。兩項由 `2349bd67` 修正。
>
> **仍未驗／已知風險**：append fail／overflow／SHA fail 需要 fault injection，只有 host／
> code review；大 layout（~460 KB）SHA 時間未量；LRU 只喺 1 KB 測試 build 驗，未喺預設
> 動態預算下觸發；上傳 `/pixel` 時仍偶爾見 NC4 reply ack 遺失（FILE_BEGIN／CHUNK 等待
> timeout；board session 30 s 自動 abort，重試成功；未根因）；dual-decoder command handler
> static buffers、pixel 並發 snapshot、manager lock 等見 `cache-files.md` §7。
>
> **同一 commit 的 build 身分**：`2349bd67` 有兩個 clean build — 首次（sha `a93eebf6…`／
> app `a81cb0c4`）用嚟驗 key 失效／store／schedule／record 壞 CRC；final 重 build
> （sha `b76c50e0…`／app `87e3b009`）再驗 7/7 valid／layout 300 B／cfg hit／state fast；
> LRU 用 1 KB 測試 build（dirty sha `07ea60fd…`／app `1216c09f`）。code 相同。
> ⚠ 呢節嘅「舊 key cleanup」只覆蓋經 prebuild 嘅路徑；**刪晒 mode／runtime 新 key 嘅
> 累積漏洞**喺之後由用家指出，見 §7.779。

**已知 remaining**：見 cache-files.md §7（pixel 並發 snapshot、decode tick I/O、manager lock、
dual-decoder command handler static buffers、manifest 膨脹、cfg 只覆蓋 cfg domain 等）。

<a id="7-779"></a>

### 7.779 2026-12-15（layout `.ncc` 累積修正：GC 補洞；`.ncst` 取捨）— final 追加

> **狀態**：已重現、已修、已上板驗（code `f39b622e`）。`.ncst` 統一方案**未做**，等用家決定。

**問題（用家指出）**：重建／刪 mode 時舊 `/cache/<key>.ncc` 唔會被移除，會不斷累積。

**重現**：board 上原本有 `/cache/e0d52c27.ncc`；刪 `/pixel/modes/demo_eyes.json` 之後，
檔案仍然 200、manifest 仍然有、log 冇 `cache 清理`。之後再建新 key 就多一份。

**根因（唔係單一漏 call，係 GC 覆蓋唔齊）**：
- `cache_cleanup_stale()` 只在 `cache_prebuild_missing()` 內；而 `cache_prebuild_missing()`
  喺 `modes==0`／`px==0`／allocation 失敗時 early-return。
- `content_reload()`／`content_start()` 喺 load 失敗／冇 mode 時，喺 prebuild 之前 return。
- runtime `content_apply_mode_locked()` 重建新 key（例如 NCE 值流長度變）之後冇 GC。
- 所以：刪晒 mode、冇 mode 開機、load 失敗、runtime key 變 → 舊 `.ncc` 永久留低；
  每次 rebuild 就多一份。之前只驗「改 used effect → 經 prebuild cleanup」路徑，覆蓋不足。

**修正（`f39b622e`）**：
- `cache_cleanup_stale(keys, nkeys, keep_key)`：容許 `nkeys==0`＝全部清；`keep_key` 保護
  剛寫入嘅 key（NCE 並發）；舊 `.layout` 照清；每次刪檔 `forget_file` → manifest DEL。
- 新增 `layout_cache_cleanup_current(keep_key)`：按目前所有 mode 計有效 key；
  `modes==0`／`px==0`／四層 load 失敗 → 全清。
- 呼叫點：`content_start()`、`content_reload()`（load 後、所有 early-return 前）、
  `cache_prebuild_missing()` 開頭、`content_apply_mode_locked()` rebuild 後（keep ckey）。
- `PX_LAYOUT` slot 同步 clear（唔會再顯示 valid 但檔案已冇）。

**上板驗（clean `f39b622e`）**：
- Build 1,677,840 B（0x199a10）、app `5a07f4c6`、sha256 `d4a85e9b…`、OTA 33.14 s；
  fw `f39b622e`、cid `0xEAB4`、rst 3。
- 有 mode：1 個 `.ncc`（300 B）；改 used effect `eyes.step` → 只剩新 `2c8c7f56.ncc`，
  舊 `e0d52c27.ncc` 404；刪 mode → **0 個 `.ncc`**、`px_layout=empty`、manifest 冇、
  log `cache 清理：刪走 1 個無效 key（有效 key=0、keep=00000000）`；boot 前放 orphan
  `deadbeef.ncc`（冇 mode）→ reboot 後 404、manifest 冇；re-add mode → 1 個 `.ncc`、
  **7/7 valid**；reboot 後 cfg HIT（parse 0、load 2780）、manifest 24 項。

**`.ncst` 取捨（用家指出；未做）**：
- per-key `.ncc` 係 content-addressed 多檔，天生要 GC；今次補齊 lifecycle 後唔會累積，
  但仍然係「多檔＋GC 邏輯」，將來加新路徑要記得叫 cleanup。
- 如果要求「重建＝覆寫、唔使靠 GC」，就應該改 **layout 單一 `.ncst` container**
  （或固定檔名）；代價：整份 container 重寫（大 mode ~460 KB、多 mode 可到 MB 級）、
  LRU 要以 record／整檔計、遷移＋測試；未做，等用家拍板。

<a id="7-780"></a>

### 7.780 2026-12-15（統一 cache key 字典 Option A：NCDICT＋全 `.ncst`＋`layout_<mode_id>`＋WebMaster 快取工具）— 首版

> **狀態**：已落地、已 clean build、已 OTA、已上板＋Web live 驗證（code commit **`751973b3`**；
> 未 push）。**⚠ 後續 §7.781 已將 layout 檔名改為 4 位 hex（`layout_<mode_id:04x>.ncst`）；本節
> `layout_1.ncst` 係當時 build 名稱。** 本節保留作首版 Option A 驗證記錄；**現況睇 §7.781**。
> 權威文件：[`../03_notes/cache-files.md`](../03_notes/cache-files.md)（總權威）、
> [`../03_notes/cache-dictionary.md`](../03_notes/cache-dictionary.md)（NCDICT 格式／API／lifecycle）。

**用家拍板**：統一 cache key 字典（Option A）——一個共用 dictionary 管所有 cache 類型；
key = `(kind, id)`、按屬性查找；payload 全部 ID-addressed `.ncst`；`.ncc`／`.ncr` 退役；
固定項 predeclare、動態項第一次 discover 後持久化／incremental；網頁版（WebMaster）要有配套工具。

**改動摘要**

- **共用字典 `sys/cache_tbl/nc_cache_dict.{h,c}`**：`/data/cache/keys.ncst`（NCDICT v1；
  header 32 B＋record 84 B；CRC32；atomic tmp→rename；PSRAM 1024 entries；recursive mutex
  串行 mutation／save；unchanged touch 唔重寫）。fixed 8：cfg／state／store（pinned／
  authoritative）／ui_registry／schedule／modes／names／manifest（固定 `.ncst`；predeclare、
  唔使 scan）。dynamic：`MODE`（id=mode_id；attrs name_id／mapping_id／assets_hash／layout_key；
  source_fp=mode hash）＋`LAYOUT`（id=mode_id；payload `layout_<mode_id>.ncst`；
  source_fp=content key；evictable）。`keys.ncst` 自己係索引、唔入 NCMANIF；boot 時 sweep 舊
  `.ncc`／`.ncr`／`.layout`／`.ncd`（＋forget／manifest DEL）。字典 init 喺 B02 storage 之後、
  cfg／state／pixel／UI 之前（`main.c`）。
- **Layout（NCLAYOUT ver 5）**：payload 由 content-key `<8hex>.ncc` 改
  `layout_<mode_id>.ncst`；header 仍存 content key（mode／map／px／assets hash／ver 5／NCE 值數）；
  重建＝覆寫同一個 mode_id 檔；`layout_cache_cleanup_current()` 按 dictionary reconcile
  MODE／LAYOUT entries（刪 mode／key 變／modes=0／px=0／load 失敗；orphan／legacy sweep）；
  LRU eviction 會 remove `LAYOUT` entry；prebuild／apply／`0xF06F` 都經同一套。
- **Fixed domains 轉 `.ncst`＋dictionary touch**：`names.ncst`（原 `names.ncc`）、
  `schedule.ncst`（原 `schedule.ncc`）、`ui_registry.ncst`（原 `ui_registry.ncr`，NCRED payload
  不變）；cfg／state／store／modes／manifest 本來已 `.ncst`。Owner 成功 load／寫入後
  `nc_cache_dict_touch()`（cfg key_all／state src_hash／store gen／UI src_hash／schedule
  size+mtime FNV／modes gen／names count／manifest mtime^size；`payload_crc` 只有 CFG 填）；
  legacy owner 清理＋forget；`file_action` 加 `keys.ncst` filter＋`FILE_INDEX` touch＋
  boot note-drops reconcile。
- **WebMaster**：`nccachedict.py` parser／validator；`GET /api/cache`（直接讀 `/cache/keys.ncst`）、
  `POST /api/cache/scan`（`0xF06F`＋`0x200B`）、`POST /api/cache/delete`（只准 dynamic／非
  pinned；刪 payload＋`0xF06F`）、`POST /api/cache/verify`（存在／大小／magic／ver／manifest；
  empty fixed 缺 payload 唔當 error）；快取頁 `#cache`（summary／filter／table／detail／
  MODE attrs／MODE↔LAYOUT cross-link／Refresh／Scan／Verify／Delete）；`/api/ai` 有列出。
- **Host CLI／tests／docs**：`tools/cache_admin.py` 升級（NCDICT＋各 `.ncst` payload 檢查／目錄
  cross-check／legacy warning／`--json`／`--selftest`）；`cacheDict_test`（新，45 支）；
  `pxLayout_test` ver 5＋新檔名；`policy.json` expected=45；文件新增 cache-dictionary.md、
  重寫 cache-files.md、AGENTS／README／state／pixel／schedule／LVGL 文件同步；舊 final v2 plan
  標歷史。

**最終驗證（2026-12-15；clean build `751973b3`／clean OTA／上板／Web live）**

| 項目 | 最終結果 |
|---|---|
| Host | `bash tools/hosttest/run_all.sh` → **45/45 全數通過**（新增 `cacheDict_test`；`pxLayout_test` ver 5＋`layout_<mode_id>`；`stateFile_test`／`modecat_test` link dict；`policy.json` expected=45） |
| WebMaster tests | full suite **394 passed、2 skipped**（30.67 s）；`test_cache_tool.py` 38 passed；`cache_admin.py --selftest` **33 checks OK**；live board dump（8 payloads＋2 empty）→ `result: OK`、exit 0 |
| Build | clean commit **`751973b3`**；ModeTest **1,687,680 B（0x19c080）**、分區剩 60%；fw **`751973b3`**；idf **v6.1.1**；image sha256 **`6016cbf4358fecf95ef31b52fa8141e44af6acbfa887432144a38c5c0668bf5b`**；log `artifacts/logs/ESP32-S3-Control-Panel-F__ESP32-S3-Control-Panel-F-ModeTest_2026_12_15_15_47_05.log` |
| OTA | clean image **31.4 s**（`applied=true`、sha 同上；`POST /api/firmware?apply=1&expect_chip=esp32s3`）；共做 3 次 OTA：① dirty `1be5cfd9-dirty`／app `47f9f1d5`／sha `54b300e0…`／35.22 s（首次功能驗）→ ② dirty／app `8334a38c`／sha `57e121b9…`／32.67 s（legacy／壞字典／delete／persistence／Web live）→ ③ clean `751973b3`／app `abc99f4f`／sha `6016cbf4…`／31.4 s（最終狀態）。**OTA 會 factory reset `/data`**；每次由 OTA 前 backup（18 個 config／pixel／ui 檔）還原測試 assets（上傳偶發 400／409／504，重試／重連後成功；已知未根因問題） |
| 上板 | cid **60084（0xEAB4）**；fw **`751973b3`**；app **`abc99f4f`**；rst **3**；idf v6.1.1；`status cache` **7/7 valid**（cfg／ui_pages／px_assets／px_mode_catalog／px_names／px_layout／res_index）；reboot 後 **cfg HIT**（hit=1、parse_us=0、raw_us=11579、load_us=4048、cfg_us=16042）；`px_layout` key **2314067575（0x89edde77）**、bytes 256（檔 300 B）；manifest **24 項**（cache 6 檔全 `.ncst`） |
| Dictionary | **10 entries**（fixed 8＋`MODE/1`＋`LAYOUT/1`）；`keys.ncst` **872 B**、CRC ok；`/api/cache` generation 66；`MODE/1` attrs `{name_id:13, mapping_id:10, assets_hash:0xe0f59fcd, layout_key:0x89edde77}`；`LAYOUT/1` `layout_1.ncst` 300 B、ver 5、source_fp=0x89edde77；`store`／`schedule` empty（pinned／未用） |
| Web live | `/api/cache` 200；`/api/cache/verify` **ok=true、0 errors**（10 entries／9 payloads／missing 0／size 0／header 0／manifest 0／orphans 0／legacy 0）；`POST /api/cache/scan` 兩個 command 都 sent／ack；Cache 頁 live：summary／table／filter／`Verify` 卡「✓ 冇 error」／`MODE/1` detail attrs／MODE↔LAYOUT 連結 |
| 刪 mode／restore | 刪 `/pixel/modes/demo_eyes.json` → dictionary **8 fixed、dynamic 0**、`layout_1.ncst` **404**、manifest DEL、`modes.ncst` 20 B、冇累積；restore mode → **10 entries**（MODE/1＋LAYOUT/1）返嚟、`layout_1.ncst` 300 B、manifest SET |
| 改內容／同 ID 覆寫 | effects `eyes.step` 2→3 → `layout_1.ncst` **同一個檔**被覆寫、source_fp `0x44d4aaeb`、assets_hash 206160072；冇多出 layout 檔／舊 `.ncc`；改返 → source_fp 返 `0x89edde77` |
| 壞字典 fallback | 把 `/cache/keys.ncst` 寫成垃圾 → reboot：自動重建 fixed 8、MODE/1／LAYOUT/1 由 paint re-discover、`layout_1.ncst` 重建、verify clean（10 entries）；manifest 只列有效 6 個 cache 檔 |
| Legacy migration | 上傳 `names.ncc`／`names.ncd`／`schedule.ncc`／`ui_registry.ncr`／`deadbeef.ncc`／`old.layout`／`DEADBEEF.ncc.bak` → reboot 後全部 **404**、manifest 唔再列；新 `names.ncst`／`modes.ncst`／`layout_1.ncst` 正常 |
| 持久化／incremental | 正常 reboot：dictionary generation 只 **+1**（manifest source_fp 更新）、MODE／LAYOUT entries 唔重建、`layout_<id>.ncst` 冇新增；`touch` 數值冇變時唔寫 |
| Web delete | 刪 `LAYOUT/1` → payload 刪、0xF06F；reload 後因來源 mode 仍在而由 owner 重建（invalidation 行為；真正移除要改來源）；Delete 拒絕 fixed／pinned |

**仍未驗／已知限制（唔好當已驗）**

- **Pixel 來源仍然 boot 全掃 JSON**：字典持久化 `MODE`／`LAYOUT`，但 pixel layer 開機仍掃
  `/data/pixel` 四層 JSON 去發現 effects／map／modes／registry（source discovery 未變成
  持久化 pixel catalog）；真正「唔使 boot 重掃 JSON」係 future work。
- **LRU 新制自然觸發**：新 dictionary 下 `layout_cache_trim()` 會 remove `LAYOUT` entry；
  本輪未用細 budget build 重驗（舊 final v2 曾以 1 KB 測試 build 驗 per-key trim）；
  邏輯同舊制相近但 entry remove 係新 code。
- **store／schedule fixed entries**：今次板上兩者都 empty（未寫 store／未啟 schedule）；
  touch／load 行為有 host probe／code 覆蓋，但未在今次 board session 產生真 payload。
- **fault injection／大 layout／上傳**：manifest append fail／overflow／SHA fail、大 layout
  （~460 KB）SHA 時間未重測；呢次 restore 期間上傳偶發 400／409／504（重試／重連成功），
  同舊已知「上傳 ack 偶發遺失」一致，未根因。
- **字典成本／容量**：mutation 重寫整份 `keys.ncst`（冇 batching／journal）；PSRAM 1024
  entries（無 PSRAM fallback 128）；`cache_tbl` 診斷仍冇 lock／seqlock；dual-decoder command
  handler static buffers 等舊 debt 不變。
- **keys.ncst 唔入 manifest**：係刻意設計；只讀 manifest 嘅工具見唔到字典，WebMaster
  快取頁直接讀 `/cache/keys.ncst`。
- **pixel 併發 snapshot／manager lock／cfg 只覆蓋 cfg domain** 等 final v2 debt 見
  cache-files.md §7；本輪未改。
- **後續檢視（2026-12-15 晚）**：用家問為何唔把所有 payload 合併成一個 container；
  結論**維持現時方案**（共用 `keys.ncst` dictionary＋per-ID `.ncst` payload；fixed 8＋
  `layout_<mode_id>.ncst`）。理由／重訪條件寫入
  [`../03_notes/cache-files.md`](../03_notes/cache-files.md) §8.2；`layout_1.ncst` 個 `1`
  係 mode ID（`demo_eyes`），可喺 Web／manifest 加 mode 名顯示，但唔改實際檔名。

**Commit**：本地 commit **`751973b3`**（code＋WebMaster＋tools＋docs；未 push）；本節
status 更新為下一個 docs commit。`.ncc` 年代（§7.778–§7.779）嘅 build／OTA 數字只作舊制記錄，
唔可以當成本輪結果。

<a id="7-781"></a>

### 7.781 2026-12-15（layout 檔名補正：mode ID 4 位 hex → `layout_<mode_id:04x>.ncst`）— final 補正

> **狀態**：已落地、已 clean build、已 OTA、已上板＋Web API 驗證（code commit **`b06b981c`**；
> 未 push）。本節**取代 §7.780 嘅檔名**（其餘 Option A 設計不變）；§7.780 保留作首版記錄。

**用家要求**：mode ID 係 4 位，layout 檔名也要 4 位（唔要 `layout_1.ncst`）。

**改動**

- layout payload 命名：`layout_<mode_id:04x>.ncst`（4 位 hex）；例：mode `1` → `layout_0001.ncst`、
  mode `10` → `layout_000a.ncst`、mode `65535` → `layout_ffff.ncst`；`>0xFFFF` 拒絕。
- `nc_px_layout_cache_payload_name()`／`nc_cache_dict_default_payload()` 同步用 `%04x`；
  `nc_px_layout_cache_payload_mode()` **strict** 只認 4 位小寫 hex；舊未補零
  `layout_1.ncst`／大寫／5 位 hex 唔當新 layout。
- Migration／cleanup：`nc_cache_dict_init()` boot sweep 同 paint cleanup 清走舊未補零／非 canonical
  `layout_*.ncst`＋forget；舊 dictionary `LAYOUT` entry payload 名對唔上 → reconcile remove
  舊檔 → prebuild 重建 canonical 新檔。舊 4 位十進位撞 canonical（例如舊 `layout_1000.ncst`）
  嘅極端情況由 dictionary `LAYOUT` entry／mode reconcile 分辨（見 cache-dictionary.md §9）。
- Host tests（`pxLayout_test`／`cacheDict_test`）、WebMaster fixtures／tests、`cache_admin.py`、
  docs 全部同步 4 位 hex；`cache-files.md` §8.2／§9、`cache-dictionary.md` §9／§12 補充 migration。

**最終驗證（2026-12-15；clean build `b06b981c`／clean OTA／上板）**

| 項目 | 結果 |
|---|---|
| Host | `bash tools/hosttest/run_all.sh` → **45/45**（`pxLayout_test` 驗 `layout_0001`／`layout_000a`／`layout_ffff`、拒舊未補零／大寫／5 位；`cacheDict_test` 驗 default 4 位、舊未補零／非 canonical 清走、canonical `layout_0007` 保留） |
| Web tests | full suite **394 passed、2 skipped**；`test_cache_tool.py` 38 passed（fixtures 改 `layout_0007` 等）；`cache_admin.py --selftest` 33 checks OK；live board dump（10 entries／9 payloads、`layout_0001.ncst` layout_key OK）→ `result: OK`、exit 0 |
| Build／OTA | clean `b06b981c`；ModeTest **1,687,968 B（0x19c1a0）**；image sha256 **`963583205c53a2576ad1b9bd5bcff2b8d0cbbec9e26620f3fb3219276de73128`**；OTA **31.99 s**；`applied=true`；fw **`b06b981c`**；app **`19c92130`**；idf v6.1.1；log `artifacts/logs/ESP32-S3-Control-Panel-F__ESP32-S3-Control-Panel-F-ModeTest_2026_12_15_16_11_31.log`。另用 dirty `5aafea78-dirty`／app `f011f9a8`／sha `0aed865c…`／OTA 33.14 s 先驗舊名 migration（code 相同）。 |
| 上板（clean） | cid **60084（0xEAB4）**；fw `b06b981c`／app `19c92130`／rst 3；`status cache` **7/7 valid**；cfg **HIT**（hit=1、parse_us=0、raw_us=11615、load_us=4103）；dictionary **10 entries**、`keys.ncst` 872 B、gen 77、CRC ok；`MODE/1` attrs 不變；`LAYOUT/1` payload **`layout_0001.ncst`** 300 B、source_fp `0x89edde77`、ver 5；manifest **24 項**（cache 6 檔，冇 `layout_1.ncst`）；`/api/cache/verify` **0 error** |
| 舊名 migration | 注入舊 dictionary（`LAYOUT/1` payload=`layout_1.ncst`）＋舊 `layout_1.ncst` → reboot：`layout_1.ncst` **404**、`layout_0001.ncst` 300 B 重建、dictionary payload 更新為 canonical、manifest 只列新檔、verify clean（dirty 同 clean build 都驗過） |
| 同 ID 覆寫 | effects `eyes.step` 2→3 → **同一個 `layout_0001.ncst`** 覆寫、source_fp `0x44d4aaeb`、冇多出 layout 檔；改返 → source_fp 返 `0x89edde77`、verify clean |
| OTA／資料 | 呢次改動共 2 次 OTA（dirty 驗 migration、clean 最終）；**OTA factory reset `/data`**，由 backup 還原 config／pixel／ui 測試 assets（期間見過 `err_busy`／write timeout，重試／預設檔／重連後齊；舊已知上傳問題，未根因） |

**限制**：同 §7.780（pixel 來源仍 boot 掃 JSON、LRU 新制未自然觸發、store／schedule 今次仍 empty、
manifest fault injection／大 layout SHA 未重測、上傳偶發錯誤未根因）。4 位 hex 檔名改動唔影響
§7.780 嘅其餘設計／語義。

**Commit**：本地 commit **`b06b981c`**（code＋tests＋tools＋Web＋docs；未 push）；本節
status 更新為下一個 docs commit。

<a id="7-782"></a>

### 7.782 2026-12-15（WebMaster 機器檔檢視器：登記 NCCFGC／NCRED／NCSCHED／NCDICT；未知唔再扮「權威」）— final

> **狀態**：已修、已測、WebMaster 已重啟並 live 驗（code commit **`1242ebdb`**；未 push）。
> 無 firmware 改動／無 OTA；板上仍然係 `b06b981c`／app `19c92130`。

**用家指出**：IDE 打開 `/cache/cfg.ncst`，檢視器顯示「✗ 有問題／magic: NCCFGC／未登記的格式／
權威（唔可重建）／錯誤：magic 唔認得」。問 `/cache/cfg.ncst` 係咩。

**`/cache/cfg.ncst` 係咩**

- **NCCFGC ver 2＝cfg 開機快照 cache**（`nc_cfg_load.c`），**派生／可重建，唔係權威**。
  權威來源係 `/config/{system,tasks,resources,hardware,driver}.json`＋state override；只有
  `/cache/store.ncst`（NCSTORE）係 PINNED／AUTHORITATIVE。
- 76 B header：`key_all`（全部 config layer raw hash）、`key_hw_drv`、`n_files`、
  `payload_bytes`、`total_bytes`、payload CRC、`sizes[10]`；payload 係 parse 完、套 state／
  merge／CID **之前**嘅 5 個 cfg struct＋5 個 stat（3,880 B；板上總檔 3,956 B）。
- 開機 key／size／struct size／CRC 全部夾 → 跳過 JSON parse 直接用 snapshot；唔夾 → 由
  `/config/*.json` 重建，背景 tick 再 atomic 寫返；刪檔只會 miss 一次再重建（見 cache-files.md §2.1）。
- 所以 manifest／cache 頁見到 `/cache/cfg.ncst` 係正常；佢唔係「未登記嘅神秘檔」，
  只係舊 Web 檢視器登記表未追上本輪新增嘅 cache 格式。

**修正**

- `web_tools/webmaster/ncbin.py`：登記現行全部 cache magic：
  - `NCCFGC`：解 76 B header＋10 個 section（system／tasks／resources／hardware／devices＋
    5 個 stat；size／offset）、payload CRC、ver／hdr_size／total／sizes 檢查；
  - `NCRED`：32 B header＋header CRC／payload CRC＋UI registry pages（id／title／desc／
    category／order／fat／hidden／mtime／size）；
  - `NCSCHED`：32 B header＋items（ms／off／len）＋frames_len＋CRC 檢查；
  - `NCDICT`：重用 `nccachedict.parse()`（entries／flags／state／owner／generation）；
  - 未知 magic：`rebuildable=None`（唔再係 false），`identity` 保持「未登記的格式」。
- `86-ncbin.js`：`rebuildable===true` → 「可重建（cache）」；`false` → 「權威（唔可重建）」；
  `null／undefined` → 「重建性未知（未登記格式）」；新增 cfg／NCRED／NCSCHED／NCDICT 說明、
  `key_all`／`key_hw_drv`／`n_items`／`frames_len`／`hdr_crc`／`records_crc` 等 header rows、
  header CRC badge。
- 文件：`cache-files.md` §2.1（cfg 係派生 cache＋Web 檢視器會顯示咩）、
  `state-storage-format.md` §6（WebMaster 已登記現行 magic；未知唔扮權威）、
  `web_tools/README.md`（IDE 機器檔檢視器支援清單）。

**驗證**

- `test_ncbin.py`：**32 passed**（新增 NCCFGC／NCRED／NCSCHED／NCDICT 正常＋壞 CRC／壞 header CRC、
  unknown `rebuildable is None`、JS badge 靜態檢查）；full Web suite **403 passed、2 skipped**
  （27.96 s）；`node --check 86-ncbin.js` OK。
- Live：WebMaster 重啟後 `/api/ncbin?path=/cache/cfg.ncst` → `kind=nccfg`、`valid=true`、
  `rebuildable=true`、0 error、10 sections；其餘 `/cache/{ui_registry,keys,modes,names,manifest,state,layout_0001}.ncst`
  全部 `valid=true`、`rebuildable=true`。
- Browser live（`?file=/cache/cfg.ncst#ide`）：顯示「✓ 全部驗證通過／magic: NCCFGC／
  cfg 開機快照（config cache；可重建）／可重建（cache）／payload CRC ✓」，header 見到
  `key_all=0xc60f8b90`、`key_hw_drv=0xf7ec0e21`、5 個 config 檔、payload 3,880 B、total 3,956 B、
  10 個 section；並有「cfg 開機快照…派生 cache（唔係權威資料）」說明；冇再出現「未登記／權威」錯誤。

**限制**：Web 檢視器只解 header／metadata（cfg payload 係 C struct raw bytes，唔逐欄 decode；
NCLAYOUT 只解 header）；`payload_crc` 對 NCCFGC／NCRED／NCSCHED／NCLAYOUT 會重算，NCDICT 顯示
records CRC。原本 §7.781 嘅限制不變。

**Commit**：本地 commit **`1242ebdb`**（WebMaster＋tests＋docs；未 push）；本節 status
更新為下一個 docs commit。

<a id="7-783"></a>

### 7.783 2026-12-15（cache 系統最終審計＋close-out；state manager producer／控制範圍方向）— final

> **狀態**：**cache 階段可收尾（GO；P0 零）**；P1 加固／文件／測試已修。Clean build
> `3321fa24`（firmware 改動 `b156900b`；`3321fa24` 只加現況規範草案 docs）／app
> `52dc0e79`；OTA 後上板驗證完成。**未 push**。
> 下一階段方向 → [`state-ownership-plan.md`](state-ownership-plan.md)（草案，未實作）。

**審計結論（獨立 read-only audit＋lead 重跑）**

- **P0 零**：Option A 統一字典、全 `.ncst`、layout 4 位 hex、fixed domain touch、manifest、
  WebMaster cache API／UI、ncbin inspector、cache_admin 同 host tests 全部對得上；正常
  firmware 路徑未發現資料錯誤／boot blocker。
- **P1（已修）**：
  1. **字典 payload 信任加固**：畸形 dictionary（例 `LAYOUT/7` payload=`cfg.ncst`／`store.ncst`）
     以前可以被 cleanup／Web delete 當成真 payload 刪走 fixed 檔（包括權威 `store.ncst`）。
     現在 load 驗 kind→payload（LAYOUT 要對 id、load 接受舊未補零 `layout_<id>.ncst` migration；
     MODE 一定冇 payload；其他只可以 fixed）；upsert 只收 canonical；`remove(..., true)` 拒絕
     fixed payload 名；load 畸形 → 成個字典重建。Web delete 同樣只支援 canonical LAYOUT
     payload、拒絕 MODE（409 `mode_entry_not_deletable`）／fixed payload。
  2. **字典重建文件更正**：之前寫「payload 仍在／最壞只失 metadata」；實際 layout payload
     會被 cleanup 當 orphan 清走再重建。文件改正（fixed payload 保留；大口 layout 會 rebuild）。
  3. **WebMaster sim／測試保真**：sim `FILE_SCAN` 對齊 firmware filter（`manifest.ncst`／
     `keys.ncst` 唔入 manifest、`.esptmp` 等）；舊測試反而斷言 `keys.ncst` 入 manifest → 已改。
  4. **測試缺口補上**：`cacheDict_test` 加 unchanged touch、protected payload、畸形字典；
     `cache_test` 加 `keys.ncst` note filter；Web 加 deletable／MODE delete 拒絕／LAYOUT
     payload id 對唔上測試。
  5. **其他**：dict 未 ready fallback sweep 只清 legacy／非 canonical（canonical layout 保留）；
     stale `.ncst.tmp`（keys／layout 等）boot sweep 清走；MODE delete UI／API 語義統一；
     文件 stale 引用／`refresh_fixed` 自動 caller 講法更正。
- **保留 known limits（唔阻收尾）**：pixel 來源仍 boot 掃 JSON（未有 pixel catalog）；
  LRU 新制未自然上板觸發（trim 邏輯沿用、host `cacheDict_test` 覆蓋 entry remove）；
  store／schedule 今次仍 empty；manifest fault injection／大 layout SHA 未重跑；
  Web verify 只讀 64 B header（唔重算 payload CRC／唔比對 layout header key）；
  上傳偶發 400／409／504／err_busy（舊已知、未根因）。

**Build／OTA／上板驗證**

- Host：`bash tools/hosttest/run_all.sh` → **45/45 全綠**（`cacheDict_test` 新 assertion 在內）；
  Web full suite → **404 passed＋2 skipped**（`test_cache_tool.py` **39 passed**；
  `test_ncbin.py` **32 passed**）；`cache_admin.py --selftest` **33 checks OK**；
  clean build image **1,688,640 B**（0x19c440）；OTA **32.08 s**；app **`52dc0e79`**。
- OTA 後 factory reset，由 `.devtmp/board-backup/` 還原 18 個 config／pixel／ui 檔（期間要
  重連／重試，上傳偶發錯誤同舊已知一致）。
- 最終板狀態：fw **`3321fa24`**／app **`52dc0e79`**；dictionary **10 entries**（8 fixed＋
  `MODE/1`＋`LAYOUT/1`）、`keys.ncst` **872 B**、verify **clean**（0 error／0 warning）、
  `layout_0001.ncst` **300 B**、`cfg.ncst` **3,956 B**、`cfg` hit=1／parse_us=0；
  manifest **24** 項（**冇 `keys.ncst`**）；7/7 cache slots valid。
- **畸形字典上板測試**：上傳 `keys.ncst`（唯一 entry：`LAYOUT/7` payload=`cfg.ncst`）＋
  `layout_0001.ncst.tmp`／`keys.ncst.tmp` → reboot：字典被 load 拒絕重建（fixed 8 →
  paint re-discover → 10 entries）、`cfg.ncst` 3,956 B **完整保留**、`layout_0001.ncst`
  300 B 重建、兩個 `.tmp` **404**、verify clean。
- **舊 layout migration 重測**（加固後）：注入舊 dictionary＋`layout_1.ncst` → reboot：
  `layout_1.ncst` **404**、`layout_0001.ncst` 300 B、10 entries、verify clean。

**State manager 方向（唯讀審計）**

- **「所有成員可經 state manager 讀 status」今日未成立**：只有 6 個 production component
  有 `state` 依賴；production `nc_state_get_*` 只有 `main.c` 一個 caller；26 個 value key
  入 NCSTATE，260 個 struct 由 cfg／各層直接讀；read API 冇 per-key state／source／
  producer／flags。
- **寫入今日冇 producer 閘**：0x1103 `state` 可寫任何 schema key；`frame_ms`／`cID`／
  `log_debug_mode`／WiFi 憑證／last mode／`on_end` 等有重複真相；legacy `nc_state` writer
  enum 只記錄。
- **建議方向**：per-leaf 一個 producer；所有人可讀 status；非 producer 只送 request；
  schema 加 `producer`／`write`／`persist`／`apply` 生成 C 表；task 用 `controls[]` claim
  （唔放 `tasks.json`）；先 read／manifest／claim／shadow（行為不變），pilot
  `log_debug_mode`（producer=nclog）或 `mode/last_mode`，再逐 domain 擴展。
  **Cache dictionary owner 完全分開**，唔改 NCDICT／7 個 cache slots。
- 完整接口／phases／待拍板問題 → [`state-ownership-plan.md`](state-ownership-plan.md)。

**Commit**：本地 commit **`b156900b`**（firmware＋Web＋tests＋docs close-out）、
**`3321fa24`**（state ownership 草案；clean build 版本）；本節 status 更新為下一個 docs commit；
**未 push**。

<a id="7-784"></a>

### 7.784 2026-12-15（cache 正式收尾：已完成，冇 mandatory 下一步）— final

> **結論**：cache 系統**已完成並收尾**；唔使再改 cache 架構／唔使再做 mandatory
> cache step。之後要處理嘅係下一階段 state ownership（草案）或者下列 backlog。
> **未 push**（push 要另外明確同意）。

- **已完成狀態**：code `b156900b`；clean build `3321fa24`（image 1,688,640 B／app
  `52dc0e79`）；OTA 後上板 `fw=3321fa24`、dictionary 10 entries、`keys.ncst` 872 B、
  `cfg.ncst` 3,956 B、`layout_0001.ncst` 300 B、verify clean、7/7 cache slots valid、
  manifest 24（冇 `keys.ncst`）；畸形字典保護／tmp sweep／舊 layout migration 已上板驗；
  docs close-out `c09a6000`。
- **Non-blocking backlog（可以返去／下一個對話框處理，唔影響收尾）**：
  1. LRU 新制自然上板觸發（host 已覆蓋 trim／entry remove）；
  2. store／schedule 有真資料時驗 board touch；
  3. manifest append fail／overflow／SHA fail fault injection、大 layout SHA 時間；
  4. 上傳 ack 偶發 400／409／504／err_busy（舊已知）；
  5. pixel 來源 boot 掃 JSON（未做 pixel catalog）；
  6. Web `/api/cache/verify` 深度（只讀 header；唔重算 payload CRC／唔比對 layout header key）。
- **下一階段入口**：state ownership 草案 →
  [`state-ownership-plan.md`](state-ownership-plan.md)（§0.0 接手摘要）；先做 Phase 1
  （read／manifest／controls／shadow，行為不變），再 pilot。建議默認：26 value keys first；
  config＝seed、owner＝唯一 runtime producer；task `controls[]` 用 compile-time（唔放
  `tasks.json`）；pilot `log_debug_mode`／`nclog`；cache dictionary owner 完全分開。
- **要你之後拍板**：producer mapping（LED／I80／SPI／frame_ms、last mode／current／
  on_end、pixel brightness、credentials）、0x1103 兼容期限、persistence 權威、pilot 次序、
  task 定 module 做 producer、legacy NVS 去留。詳見草案 §6。
- **Push**：`b156900b`、`3321fa24`、`c09a6000` 及更早 `1242ebdb`／`37202fc2` 全部本地、
  **未 push**；要 push 請另外講。

<a id="7-785"></a>

### 7.785 2026-12-16（mode manager → render_task＋pixel ring mode/step tag＋CPU 量測）— final

> **結論**：模式生命週期（之前住 `pixel_effect_task` 的 `nc_px_content`）已搬入
> **`render_task`**；pixel ring header 每格自帶 `mode`／`step`（兩個 u16，共 32 bit），
> paint 仍然係步數權威，render 由 ready metadata 的 observed step 到頂後發布下一
> mode／cycle。**本地 commit、未 push。**

- **實作**：
  - `firmware/components/tasks/pixel_effect_task/nc_px_content.{c,h}` 與
    `nc_px_content_action.c` → `tasks/render_task/`；effect loop 唔再叫
    `nc_content_tick()`；`nc_render_task.c` 的 `px_push_loop()` 每圈叫 tick；
    `nc_content_observe()` 由 render 的 ready metadata 更新 observed step（idempotent）。
  - `nc_px_hdr_t`：`mode` u16（`0xFFFF`＝中性）＋`step` u16（0＝冇；1-based 視覺幀）；
    header 仍 24 B、payload offset 64、slot 大小不變；`nc_px_ring_begin()` 預設中性；
    新增 `nc_px_ring_hdr(q,seq)`；engine `prd_hdr_t` mirror 同步。
  - Paint：本地 `mode_tag／steps_done／steps_total`；commit 前寫 `hdr->mode`／`step`／
    `gen`（`s_plan_gen` 低 16 位 epoch），4 子幀共用；到 `steps_total` freeze／停；
    `nc_content_take_request()` 接 APPLY／RESTART／OFF，`nc_content_apply_done(ok, epoch,
    steps_total)` 回報；舊 paint hook 頭已刪；`nc_px_paint_*` UI 相容層保留。
  - Render：`px_ready_t` 帶 mode／step／epoch snapshot；submit／encode-failure／direct
    fallback 都會 observe；mode manager tick 放 push loop（唔加 loop，
    `NC_TASK_LOOPS_MAX` 仍 3）。
  - 順手修 `nc_px_ring_abort()`：`SLOT_FREE` 嗰句之前被字面 `\n` 打斷變註解，abort 後格
    卡 FILLING；新 host test 暴露後已修。
- **測試／build**：
  - Host `bash tools/hosttest/run_all.sh` → **45/45**；`pixel_test` **415 passed, 0 failed**
    （新增 mode/step metadata、`ring_hdr()`、abort 重用）。
  - WSL `idf=v6.1.1` build OK：CP-F ModeTest（pixel＋content＋LCD）、Matrix-LED-Textkit
    （pixel＋content）、CP-F display-only。
- **上板（CP-F cid EAB4，ModeTest）**：
  - 舊 baseline `fw=3321fa24`／`app=52dc0e79`；新 `fw=c514c87f-dirty`／
    `app=93886330`（WSL 建置）。新 image boot OK；mode 1 160 步 × 20 ms＝3.2 s
    播放／重播正常；`0x3103` running、steps 前進；`0x3106 action=0/1` pause／off
    （steps 0）、`0x3105` set mode 恢復 running；LVGL fps 48、`fail=0`、
    `flush_fail=0`、`pipe.drops=0`、`pipe.fail=0`、`ui.errors=0`。
  - OTA factory reset 後由 `.devtmp/board-backup-2026-12-16/`（18 檔案）還原，
    manifest hash 全對上。
- **CPU 量測**（WebMaster `GET /api/status?keys=rt`，3×30 s windows、reboot 後；
  CP-F ModeTest、active `control_panel` UI＋mode 1 `demo_eyes` 重播；兩 image 資料相同；
  display draws delta 舊 4,331／90 s、新 4,277／90 s，workload 對得上；`idf=v6.1.1 (WSL)`）：

  | task（30 s median） | 舊 `3321fa24` | 新 `c514c87f-dirty` | Δ |
  |---|---:|---:|---:|
  | `push` | 165.6 ms（0.551% core） | 202.5 ms（0.674% core） | **+36.9 ms／30 s＝+1.23 ms/s＝+0.123% 一個 core** |
  | `lcd_encode` | 590.6 ms | 587.7 ms | −2.9 ms |
  | `lcd_out` | 912.5 ms | 862.7 ms | −49.7 ms |
  | render loops 合計 | 1,672.3 ms（5.57% core） | 1,651.2 ms（5.50% core） | **−21.1 ms／30 s＝−0.070% core** |
  | `effect` | 751.1 ms | 255.3 ms | −495.9 ms |
  | `encode` | 243.7 ms | 251.4 ms | +7.7 ms |
  | `paint` | 1,978.7 ms | 2,293.2 ms | +314.5 ms |
  | `lvgl_loop` | 6,866.8 ms | 7,004.6 ms | +137.8 ms |
  | `swdraw` | 4,370.2 ms | 4,301.9 ms | −68.3 ms |

  - 直接答目標：**render_task 的 push loop 增加約 36.9 ms／30 s（1.23 ms 每秒、
    0.123% 一個 core、約 0.062% 兩核總容量）**；push 三個 window 舊 160.1／171.3／
    160.0 ms、新 200.3／202.5／208.8 ms，範圍唔重疊。
  - 整條 render_task：push 加、`lcd_out` 少約 50 ms，合計反而 −21.1 ms／30 s
    （−0.070% core，未計其他 task 的 ≤0.46% noise）；effect 因 tick 搬走減約 495.9 ms／30 s。
    量測檔（本機、唔入 git）：`artifacts/mode_cpu_baseline_active.json`（舊）／
    `artifacts/mode_cpu_after.json`（新）。
- **限制／未做**：冇 mode manager 狀態機專用 host test；effect 未消費 mode／step
  （effect pool 冇 metadata；read-only state 另設計）；tick 在 push loop，最壞約 10 ms
  queue-wait 精度；`step` u16（內部 u32）、`mode` 用協議低 8 位、`gen` epoch u16；
  冇加 65535 硬限制。文件：[`mode-frame-tag-consensus.md`](../03_notes/mode-frame-tag-consensus.md) §12。

---

<a id="7-786"></a>

### 7.786 2026-12-17（TFT 驅動統一：descriptor schema v2＋型號庫＋`panel_use`、型號 class 層退場）— 歷史（首版 embedded 設計，已被 §7.787／§7.788 取代）

> ⚠ **歷史**：本節記錄 2026-12-17 **首版**（build-time embed）嘅設計同驗證；同日用家定案改
> **FAT-only**（冇 build-time embed／冇 fallback／冇雙目錄）。`ports/_panels`、`ports/_panel_lib`、
> `tools/panel_pack.py`、`modules/lab/panel_port_lab/`、`modules/lab/panel_verify_lab/` 已刪；
> **現況睇 §7.787**。下面數字保留作歷史（descriptor 命令內容／舊碼對照結果仍然有效）。

> **結論**：TFT 型號全部文件化——**descriptor schema v2** 表達到舊專案 9 個 controller 全部差異
> （cumulative variants／`init_delay_ms`／`init_repeat`／`reset`／caps）；**型號 class 層已移除**
> （`st7789.c`／`st7796.c`／`tft_class.c`／`nc_tft_class*`）；型號分 `ports/_panels/`（內嵌 2 個）
> ＋`ports/_panel_lib/`（型號庫 7 個，唔入 firmware）；切換＝`tools/panel_use.py`（上傳 FAT＋改
> `driver.json:TFT`＋reboot）。9 個 controller 對舊 `TFT.py` 逐項對照 **9/9 一致（3 PASS、6 PASS*、
> 0 FAIL）**；T6 獨立核對 **218 checks、0 FAIL（204 PASS、14 PASS*）**；host **45/45**、
> `panel_check` PASS、CP-F display build OK（**TFT 0 新增 warning**；全 build 18 條既有 warning）。
> **只有 ST7789 之前已上板**；ST7796（I80）＋7 個型號庫＋QSPI＋`panel_use` 真機 upload/reboot
> 路徑**全部未上真板**；今輪**冇新一輪上板／OTA**。**Code commit `446a8659`＋下一個 docs commit、
> 未 push。**

- **實作**：
  - schema v2（`sw/tft/nc_tft_panel.h`／`tft_panel.c`）：`version` 1／2；`init_delay_ms`（0..5000）；
    `init_repeat`（1..8）；`reset{high_ms,low_ms,post_ms,wait_ms}`（各 0..5000，預設 10／50／50／100）；
    `variants` 逐層疊加（`init_variant=N` 跑 `1..N`；layer 由 `"1"` 連續；冇 `variants` 只准 0）；
    caps `init` 64／param 40 B／每層 variant 16／FAT JSON 16 KB／`id` 23 字元（buffer 24 含 NUL）；
    `madctl.rot` 4 值可同（SH8601 4×0xF0）。
  - `tft.c`：reset 時序、`init_repeat`、item `delay_ms` 覆寫（含 0）、cumulative variants、
    `init_variant` 超出＝明示錯誤；FAT `/data/panels/<ID>.json` 優先＋`id` 核對（大小寫不敏感）＋
    16 KB 上限；壞檔／太大／id 唔配 → fallback 內嵌＋大聲 log；型號只喺 FAT 而檔案壞 →
    `panel ... 唔存在`（明示）；移除 class 層（`nc_tft_class*`／`nc_tft_class_id()`）。
  - T1 後期 parser 收緊：浮點／錯型別／`reset`／`init`／`op`／`mode` 檢查、`color_format`／
    `rotation` default、`reset` 未知欄位 error message 的 use-after-free 修正。
  - `drv_spi/nc_spi_bus.c`：QSPI 無參數命令（`0x11`／`0x29`）補 **1 byte dummy `0x00`**
    （對齊舊 `SpiBusAdapter`；未上板）。
  - `nc_cfg_types.h`：`NC_CFG_TFT_PROFILE_MAX` 12→24；`sizeof(nc_panel_t)` **2,932→6,160 B**
    （+3,228 B static；只影響 display build）。
  - 型號：`ports/_panels/ST7789.json`（cumulative 9／5／2）、`ST7796.json` 升 `version:2`；
    `ports/_panel_lib/` 7 個（ST7735、GC9A01、GC9D01、ILI9341、NV3030B、RM67162、SH8601）。
  - 工具：`tools/panel_check.py`（schema v2＋`_panels`／`_panel_lib` 雙目錄＋重複 id）、
    `tools/board.py`（型號庫 fallback＋warn 未內嵌、`init_variant` 按 variants 推導）、
    `tools/panel_use.py`（`--list`／`--profile`／`--dry-run`／`--no-upload`／`--no-reboot`／
    `--addr`／`--rotation`／`--color-order`／`--invert`／`--variant`／`--settle`）、
    `tools/panel_pack.py` docstring、`ports/_panels/README.md`、`ports/_panel_lib/README.md`、
    `tools/hosttest/run_all.sh` 註解。
  - Lab：`modules/lab/panel_port_lab/`（舊 `TFT.py` ↔ descriptor 逐項對照）、
    `modules/lab/panel_verify_lab/`（獨立期望表＋T6 報告；兩者已入 code commit）。
- **測試／build**：
  - Host（WSL）：`bash tools/hosttest/run_all.sh` → **45/45**（冇新增 test binary，仍 45 支）；
    `panel_test` **109/109**、`tft_test` **111/111**（新 fixtures：repeat／delay／reset／cumulative／
    parser 嚴格度）；verifier 用 MSVC 獨立重跑 `panel_test` **109/109**、`tft_test` **111/111**。
  - `python tools/panel_check.py` → **PASS**：9 panels（embedded 2、library 7）、0 error、0 warning。
  - `python tools/board.py check ESP32-S3-Control-Panel-F` → 0 error、2 warning（原有 project
    sdkconfig，同 baseline）；`panel_use.py --list`（9 型號）／`--dry-run --profile ST7789`／
    `--profile RM67162` → OK（唔使板）。
  - CP-F display build（WSL、`idf=v6.1.1`；code commit `446a8659`、tree clean）：
    `fw=446a8659`（冇 `-dirty`）、rc=0、增量 260 s；image **`0x181760`＝1,578,848 B**；
    `artifacts/ESP32-S3-Control-Panel-F.bin` sha256 **`a630a0724a1497b4588fb86f14cd6a5c443432076291aa3d85fb2550ad4aa121`**
    （`esp_net_core.bin` 同 size／sha）。
    - 首次 clean build dir（parser 收緊前、dirty）457 s／`0x1813d0`＝1,577,936 B，**唔用**；
      最終 +912 B ＝ parser 收緊（default／整數／型別／reset／init／op／mode 檢查、UAF 修正）＋ clean version。
    - **警告**：全 build **18 條既有 warning**（`nc_px_engine_program.c` unused 1、`nc_render_task.c`
      unused 1、`nc_ui_spec.c` LVGL deprecation 16）；**TFT／`nc_spi_bus`／`nc_cfg` 相關 0 條**。
- **舊碼對照（兩套獨立）**：
  - `modules/lab/panel_port_lab/compare.py`（動態執行舊 `TFT.py`）：9 controllers → **3 PASS**
    （ILI9341／NV3030B／RM67162）、**6 PASS*、0 FAIL**。
  - `modules/lab/panel_verify_lab/check_descriptors.py`（AST 抽取獨立期望表）：**218 checks、
    204 PASS、14 PASS*、0 FAIL**；PASS*＝ST7789 5／ST7796 5／ST7735 1／GC9A01 1／GC9D01 1／
    SH8601 1（ILI9341／NV3030B／RM67162 0）。全部已記錄差異：
    - ST7789：rotation 90 跟本板（舊 class 預設 0）；v2／v3 cumulative 多送 4 條被覆寫中間值
      （B7／C0／C2／C3；最終 register 值一致；v2 15→19、v3 17→21 條）。
    - ST7796：I80 lanes=8（舊 config 16-bit）；`init` 加 1 個 `inv` op（invert=false→INVOFF；
      舊 class 冇 INV）。
    - ST7735／GC9A01／GC9D01：reset 總時間 +10 ms（新預設 `reset.high_ms=10`；舊 base reset
      由 low 開始）。
    - SH8601：舊 class 固定 MADCTL `0xF0`；新 descriptor 預設 RGB 仍 `0xF0`，明示 BGR 會 `0xF8`。
  - 逐型號表（命令數、data bytes、delay、reset、repeat、MADCTL、COLMOD、transport、offset）
    見 lab README；舊碼對照亦核對 reset 摺合（ILI9341 375／NV3030B 270／RM67162 710／SH8601 560 ms）。
- **未上板**：
  - 今輪**冇新一輪上板／OTA**；只有 **ST7789** 之前已上板（Control-Panel-F；2026-12-05 起）。
  - ST7796（I80，本板冇 I80 面板）；7 個型號庫（ST7735／GC9A01／GC9D01／ILI9341／NV3030B／
    RM67162／SH8601）；QSPI（RM67162／SH8601）；`panel_use.py` 真機 upload／reboot／FAT 核對路徑
    （只經假 subprocess 層＋code review）。
- **限制／follow-up**：
  - ST7796：I80 8-bit（舊 N16R8 config 16-bit；舊 `init_tft_i80` 冇呼叫端）；reset 210 vs 舊 I80 120；
    `init` +INV 0x20；未上板。
  - ST7789／ST7796 舊 init 開頭 pre-delay 10 ms 未 encode（已知細微差異；reset＋init 總時間一致）。
  - ST7735／GC9A01／GC9D01 reset 210 vs 舊 200（+10 ms）；SH8601 BGR override 會 OR 0x08
    （舊碼固定 0xF0；預設 RGB 有效值不變）。
  - GC9D01 自訂 `set_window`（rotation 180/270 座標反轉）唔搬（舊 LVGL 路徑本身繞過佢）；
    rotation 180/270 未驗；NV3030B rotation 90/270 的 `y_offset` 方向未驗。
  - QSPI dummy 已補但未上板；QSPI 型號只有 host＋舊碼對照。
  - Parser 保留寬鬆位（只喺 FAT 直餵、繞過 `panel_check` 才到）：`version:1`＋v2 欄位；
    I80 lanes／dc 由 renderer cross-check 擋；`display` 非物件／未知 extra keys 忽略；
    `transport.dc` 缺省 false（SPI 1-line 漏寫 install 會 error）。
  - read-ID 自動選型／RGB／DSI（S3）／async（S2b）仍未做；class 層唔會返嚟，除非有文件表達唔到的 hook。
- **commit／push**：code commit **`446a8659`**（`feat(tft): 型號＝descriptor 文件（schema v2）＋型號庫；
  移除型號 class 層`）＋下一個 docs commit（本文件＋guides／notes／plans／README／AGENTS）；
  **未 push**。
- **文件**：[`tft-driver-unification.md`](tft-driver-unification.md)（設計契約）、
  [`../02_guides/driver-config.md`](../02_guides/driver-config.md) §2.5、
  [`../03_notes/tft-display.md`](../03_notes/tft-display.md)、[`tft-generic-architecture.md`](tft-generic-architecture.md)、
  [`panel-descriptor-plan.md`](panel-descriptor-plan.md)、
  `ports/_panels/README.md`、`ports/_panel_lib/README.md`（**已刪**；現行 [`ports/TFT/README.md`](../../ports/TFT/README.md)）。

---

<a id="7-787"></a>

### 7.787 2026-12-17（TFT 驅動改 FAT-only：firmware 唔打包、只讀 `/data/tft/<ID>.json`；project seed）— 歷史（已被 §7.788 cache 流程取代：loader 只讀 cache）


> ⚠ **呢節係歷史（FAT-only 來源版）**：當時 `tft.c` **直接讀** `/data/tft/<ID>.json`（`src=fat`）。
> 同日用家再補正 **cache 流程**：boot 由 `tft_cache.c` 掃來源打包 `/data/cache/tft.ncst`（NCTFT），
> **loader 只讀 cache**（`src=cache`）；有 cache 後刪來源照 boot。現況見 **§7.788**；§7.786 係首版
> embedded 設計（更早歷史）。下面保留 §7.787 原文（`src=fat`、`tft_test` 114 等）作歷史。


> **結論**：用家定案 **FAT-only**——firmware **唔打包任何 TFT 驅動**、**冇 embedded pack／fallback／
> 雙目錄**；runtime **只讀** FAT `/data/tft/<ID>.json`（冇檔＝明示 `panel <ID> 唔存在`；
> `status display.src` 一律 `fat`）。repo 型號庫只有 **`ports/TFT/`**（9 個 controller；去 `id`）；
> `TFT.profile`＝**檔名**（可寫 `<ID>` 或 `<ID>.json`，會 strip `.json`；建議 `<ID>`）；出廠預置＝
> project `data/tft/<ID>.json`（`tft_seed_gen.py` → FAT seed；**每次開機缺檔補回**（同其他 preset）；
> 已有檔唔覆蓋；刪咗檔 reboot 會 seed 返；要永久唔 seed 就移除 project `data/tft/` 再 build）。
> `ports/_panels`／`ports/_panel_lib`／`tools/panel_pack.py`／
> `modules/lab/panel_*` 已刪；首版 embedded 設計（§7.786）已被取代。Host **45/45**（`panel_test`
> **108/108**、`tft_test` **114/114**）；`panel_check` PASS **11**（library 9＋seed 2）；
> CP-F display build OK（TFT 0 new warning；全 build 18 條既有 warning）。**只有 ST7789 之前已上板**；
> 今輪**冇新一輪上板／OTA**；ST7796（I80）＋其餘 7 個＋QSPI＋project seed 每次開機缺檔補回寫入＋
> `panel_use` 真機 upload/reboot 全部**未上真板**。**Code commit `6235ec10`＋下一個 docs commit、
> 未 push。**

- **改了乜**：
  - `sw/tft/tft.c`：**只讀** `/data/tft/<profile>.json`（`NC_TFT_PANEL_DIR` 可 compile-time override 畀
    host test；`TFT.profile` 寫 `<ID>.json` 都容忍，內部 strip `.json`）；冇檔／壞檔／太大（>16 KB）＝
    明示 error（`panel <ID> 唔存在`／parse error）；`src` 一律 `fat`；**冇** embedded pack／fallback。
  - `sw/tft/tft_panel.c`／`nc_tft_panel.h`：唔再要 `id`（JSON 有都忽略）；其餘 schema v2 不變
    （cumulative variants／`init_delay_ms`／`init_repeat`／`reset`／caps）。
  - `firmware/main/{main.c,CMakeLists.txt}`：build 時 `tools/tft_seed_gen.py` 由 project `data/tft/*.json`
    生成 seed 表（CP-F 出 1 個 seed：`ST7789`、3,368 B）；**每次開機**（`seed_presets()`；同其他
    preset）缺檔補回 `/data/tft/<ID>.json`（已有檔唔覆蓋；刪咗檔 reboot 會 seed 返；要永久唔 seed
    就移除 project `data/tft/` 再 build）；`/data/tft/` 目錄＋`/data/tft/README.md` skeleton；**唔係**
    runtime fallback。
  - 工具：`tools/tft_seed_gen.py`（新）；`tools/panel_check.py`（`ports/TFT/`＋所有 project
    `data/tft/`；唔再檢查 id／檔名綁定；同目錄同名＝error、跨目錄同名合法）；`tools/board.py`
    （`TFT.profile` 只當檔名；project seed 優先 → `ports/TFT/`；只喺型號庫 warn「未預載」；
    兩處都冇只 warn）；`tools/panel_use.py`（來源只有 `ports/TFT/<ID>.json`；`/data/tft`／
    NC4 `/tft`）；`tools/panel_pack.py` 刪。
  - 資料：`ports/TFT/*.json`（9 個，去 `id`）；`ports/project/S3/ESP32-S3-Control-Panel-F{,-ModeTest}/data/tft/ST7789.json`
    （project seed）；刪 `ports/_panels/`、`ports/_panel_lib/`。
  - 文件：`ports/TFT/README.md`（schema／規則／seed／微調）；`docs/00_pm/tft-driver-unification.md`
    改寫成新契約；`docs/02_guides/driver-config.md` §2.5、`docs/03_notes/tft-display.md`、
    `docs/00_pm/tft-generic-architecture.md`、`docs/00_pm/panel-descriptor-plan.md`、`docs/README.md`、
    `AGENTS.md` 已同步。
- **刪了乜**：`ports/_panels/`、`ports/_panel_lib/`、`tools/panel_pack.py`、`modules/lab/panel_port_lab/`、
  `modules/lab/panel_verify_lab/`（舊對照結果保留 §7.786；labs 已刪）；`sw/tft` CMake 唔再生成／連結
  `panel_gen`／`nc_panels_gen.c`。
- **測試／build**：
  - Host（WSL）：`bash tools/hosttest/run_all.sh` → **45/45**；`panel_test` **108/108**、`tft_test`
    **114/114**（新 assertions：缺失 panel→NOT_FOUND、`profile="ST7789.json"` 容忍等）。
  - `python tools/panel_check.py` → **PASS 11**（library 9＋seed 2、0 error／0 warning）。
  - `python tools/board.py check ESP32-S3-Control-Panel-F` → 0 error、2 warning（原有 project
    sdkconfig，同 baseline）；`panel_use.py --list`（9 型號）／`--dry-run --profile ST7789`／
    `GC9A01`／`ST7789.json` → OK。
  - CP-F display build（WSL、`idf=v6.1.1`；code commit `6235ec10`、tree clean）：`fw=6235ec10`
    （clean）、rc=0、**full clean build dir 246 s**；image **`0x1817d0`＝1,578,960 B**；artifact／app sha256
    **`3e753e50e549dbcf525cf571559c2354fc23be1d1e3a447a377fdbacd3100b56`**。
    `artifacts/ESP32-S3-Control-Panel-F.json`：`git_dirty=false`、`git=6235ec10`、size 1,578,960／
    sha256 同上；**clean metadata no-op rebuild 9 s（同 sha）**。
    - 比上一個 `e9b54939` clean build（`0x1817a0`＝1,578,912 B）**+48 B**（seed normalize
      3,587→3,368 B＝−219 B；`tft.c` path 256／過長 reject 等 +267 B）；比 embedded 首版 clean
      （`0x181760`＝1,578,848 B）**+112 B**。
    - **警告**：全 build **18 條既有非 TFT warning**（`nc_px_engine_program.c` 1、
      `nc_render_task.c` 1、`nc_ui_spec.c` 16）；**TFT／`nc_spi_bus`／`tft_seed`／`main` 相關 0 條**。
    - Seed／strings：`s_seed_0_ST7789_len = 3368u`；probe `declared=3368 strlen=3368`；`strings`
      見 `/data/tft`、`/data/tft/%s.json`、`/data/tft/README.md`、`ST7789`；**冇 `/data/panels`、
      `GC9A01`、`nc_panels`**；舊 build dir 已整個刪除重建（冇 stale `panel_gen`）。
    - **T10 修正（blocker）→ PASS**：verifier 發現 `tft_seed_gen.py` 之前 CRLF 令 seed `_len` 大過
      C string → 已修（normalize CRLF→LF＋保留 `\r`；`tft.c` `PANEL_PATH_MAX` 256／過長 `.json` stem
      明示 reject）→ amend code commit `6235ec10` → clean rebuild。**T10 重驗：artifact／seed／strings／
      build dir 全部 PASS**（`declared=3368=strlen`）；artifact metadata `git_dirty=false`、`git=6235ec10`；
      `ports/TFT/README.md` F2 已補；**T10 PASS**。
- **舊碼對照（歷史，labs 已刪）**：首版 §7.786 做過 `compare.py` 9/9（3 PASS＋6 PASS*、0 FAIL）＋
  `check_descriptors.py` 218 checks（204 PASS、14 PASS*、0 FAIL）。FAT-only 只改來源（FAT 唯一）＋
  去 `id`＋project seed，descriptor 命令內容不變；結果保留 §7.786。
- **未上板**：
  - 今輪**冇新一輪上板／OTA**；只有 **ST7789** 之前已上板（Control-Panel-F；2026-12-05 起）。
  - ST7796（I80，本板冇 I80 面板）；ST7735／GC9A01／GC9D01／ILI9341／NV3030B／RM67162／SH8601；
    QSPI（RM67162／SH8601）；**project seed 每次開機缺檔補回寫入**；`panel_use.py` 真機
    upload／reboot／FAT 核對路徑。
- **限制／follow-up**：
  - 同 §7.786：ST7796 I80 8-bit（舊 N16R8 config 16-bit；舊 `init_tft_i80` 冇呼叫端）、reset 210 vs
    舊 I80 120、+INV 0x20；ST7789／ST7796 pre-delay 10 ms 未 encode；ST7735／GC9A01／GC9D01 reset 210 vs
    舊 200（+10 ms）；SH8601 BGR override 會 OR 0x08；GC9D01 自訂 `set_window` 唔搬（rotation 180/270
    未驗）；NV3030B rotation 90/270 offset 未驗；QSPI dummy 已補但未上板。
  - FAT-only 新限制：**冇 fallback**——FAT 冇檔／壞檔＝明示 `panel <ID> 唔存在`（要上傳或 seed 重寫）；
    project seed 每次開機缺檔補回（已有檔唔覆蓋；刪咗檔 reboot 會 seed 返）；要永久唔 seed 就移除
    project `data/tft/` 再 build；project `data/tft/` 同 `ports/TFT/` 同名合法（可以內容唔同；
    seed 版本優先）。
  - Parser 保留寬鬆位（只喺 FAT 直餵、繞過 `panel_check` 才到）：`version:1`＋v2 欄位；I80 lanes／dc
    由 renderer cross-check 擋；`display` 非物件／未知 extra keys 忽略；`transport.dc` 缺省 false
    （SPI 1-line 漏寫 install 會 error）。
  - read-ID 自動選型／RGB／DSI（S3）／async（S2b）仍未做。
- **commit／push**：code commit **`6235ec10`**（`refactor(tft): FAT-only 驅動——firmware 唔打包、只讀 /data/tft；project seed；filename=profile`）＋下一個 docs commit（本文件＋guides／notes／plans／README／AGENTS）；**未 push**。
- **文件**：[`tft-driver-unification.md`](tft-driver-unification.md)（新契約）、
  [`../02_guides/driver-config.md`](../02_guides/driver-config.md) §2.5、
  [`../03_notes/tft-display.md`](../03_notes/tft-display.md)、[`tft-generic-architecture.md`](tft-generic-architecture.md)、
  [`panel-descriptor-plan.md`](panel-descriptor-plan.md)、
  [`ports/TFT/README.md`](../../ports/TFT/README.md)。

---

<a id="7-788"></a>

### 7.788 2026-12-17（TFT 走 cache 流程：boot 掃 `/data/tft/*.json` → `/data/cache/tft.ncst`（NCTFT）；loader 只讀 cache、`src=cache`）— final

> **結論**：用家補正——TFT 同其他組件一樣**走 cache 流程**。**來源**＝FAT `/data/tft/<ID>.json`
> （`ports/TFT/` repo 型號庫；project `data/tft/` 出廠 seed 每次開機缺檔補回）；boot（`nc_tft_install`
> 開頭）`tft_cache.c` 掃 `/data/tft/*.json`、同舊 cache merge → **`/data/cache/tft.ncst`（NCTFT
> ver 1；48 B header＋多個 profile entry；count ≤32、payload ≤64 KB；atomic tmp→bak→rename；內容
> 一樣唔重寫）**；**loader 只讀 cache**（`tft.c` → `nc_tft_cache_load()`），`status display.src`
> 一律 **`cache`**（唔再係 `fat`）；`TFT.profile`＝檔名（`<ID>` 或 `<ID>.json`，strip `.json`）。
> **cache 記住全部見過嘅 profile**：有 cache 之後**刪咗 `<ID>.json` 都照 boot**（可以切換去已 cache
> 嘅另一型號）；來源改（CRC 唔同）→ rebuild 該 entry；新來源→加入；來源壞→丟該 entry（active 壞＝
> 明示失敗）；cache 壞→由來源重打包；來源同 cache 都冇→`panel <ID> 唔存在`。字典 fixed **9**
> （加 kind `tft`=11／owner `tft`=10／payload `tft.ncst`／`PREDECLARED｜DERIVED`／ver 1）；
> 寫 cache 成功 `note_file("/cache/tft.ncst")`（NCMANIF SET）；`/tft` 路徑變→字典 TFT entry STALE；
> `status cache` 7 slots 不變（TFT 同 schedule 一樣只經字典／manifest，冇 slot）；`cache_admin.py`／
> WebMaster 可見；`panel_use.py` 上傳來源→改 driver.json→reboot→核 `src=cache`。Host 45/45
> （`panel_test` 108、`tft_test` **131**）；`cacheDict_test` fixed 9／reload 11；`cache_admin --selftest`（**37 checks OK**）；
> WebMaster cache tests 39 passed。**只有 ST7789 之前已上板**；今輪**冇新一輪上板／OTA**；cache 流程／
> project seed／`panel_use` 真機路徑**未上真板**（**後續 §7.789：ST7789 真機 USB 驗證 PASS**）。**Code commit `6dcfd938`＋下一個 docs commit、未 push**。
>
> **驗證狀態**：host／工具／clean build／docs 已完成；**verifier 重驗 PASS（T13）**。

- **改了乜**：
  - `sw/tft/tft_cache.c`／`tft_cache.h`（新）：TFT cache owner——`nc_tft_cache_boot(active)` 掃
    `/data/tft/*.json`（parse、CRLF→LF、CRC）、同舊 cache merge、build NCTFT、atomic 寫
    `/data/cache/tft.ncst`、成功 `note_file("/cache/tft.ncst")`＋dict touch；`nc_tft_cache_load()`
    只讀 cache 俾 loader；`nc_tft_profile_stem()` 共用 profile 名正規化。
  - `sw/tft/tft.c`：`nc_tft_install` 開頭 call `nc_tft_cache_boot()`；`load_panel()` 改為
    `nc_tft_cache_load()`（**唔再讀 `/data/tft`**）；`src` 一律 `cache`；冇有效 cache＝明示
    `panel <ID> 唔存在`（log「冇有效 cache /data/cache/tft.ncst」）。
  - 字典／manager：`nc_cache_dict.h` 加 `NC_CACHE_KIND_TFT`（11）；`k_fixed[]` 加第 9 個 fixed
    （payload `tft.ncst`／owner `NC_CACHE_TBL_OWNER_TFT`（10）／PREDECLARED｜DERIVED／ver 1）；
    `nc_cache_tbl.c` owner 名 `tft`；`on_path_changed("/tft"…)`→字典 TFT entry STALE；**7 slots 不變**。
  - 工具：`tools/panel_use.py`（`src=cache` 核對；`--no-upload` 可接受已有 cache）；
    `tools/cache_admin.py`（`_parse_tft`：NCTFT 48 B header／entries／CRC）；`web_tools/webmaster/nccachedict.py`
    （kind／owner／sniff）；`tools/panel_check.py`／`board.py` 行為不變；`tools/tft_seed_gen.py`（T10 修正保留）。
  - `firmware/main/main.c`：`/data/tft/README.md` skeleton 文字改成 cache 流程。
  - 測試：`tools/hosttest/tft_test`（cache flow）、`cacheDict_test`（fixed 9／reload 11）、`run_all.sh`。
  - 文件：`ports/TFT/README.md`（工具 teammate）；本文件＋driver-config §2.5／tft-display／
    cache-files §2.12／cache-dictionary／tft-generic／panel-descriptor-plan／docs/README／AGENTS。
- **NCTFT 格式（ver 1，little-endian）**：48 B header（magic `NCTFT\0\0\0`／ver=1／hdr_size=48／
  count／rsv／payload_len／payload_crc／reserved 24..47）＋N 個 entry（`profile[24]`／`source_crc`／
  `json_len`／`json_crc`／JSON；entry header 36 B）；`source_crc`＝來源 normalize 後 CRC32；
  count ≤32、payload ≤64 KB。全部 profile 一個 cache 檔。
- **merge／失敗語義**：來源改（CRC 唔同）→ rebuild；新來源→加入；來源已刪→保留舊 entry；
  來源存在但壞／太大／讀唔到→丟 entry（active 壞＝明示失敗，唔用舊 cache）；cache 壞→當冇、
  由來源重打包；cache 寫失敗→刪主檔＋字典 invalid、明示 `ESP_FAIL`；兩樣都冇→`ESP_ERR_NOT_FOUND`
  ／`panel <ID> 唔存在`。active 唔喺結果→NOT_FOUND；cache 有／寫入成功→字典 VALID；
  有變但 active 唔存在／寫唔到→STALE／invalid。
- **測試／build**：
  - Host（WSL）：`run_all` 45/45；`tft_test` **131/131**（cache flow：多 profile、刪來源仍 boot、
    切換已 cache 型號、rebuild、壞 cache、全冇→NOT_FOUND）；`panel_test` 108/108；
    `cacheDict_test` fixed 9／reload 11；`cache_admin.py --selftest`（**37 checks OK**）；WebMaster cache tests 39 passed。
  - CP-F display build（WSL、`idf=v6.1.1`；code commit `6dcfd938`、tree clean、build dir 已刪再 build；**工具鏈 `idf=v6.1.1`；app `status sys.idf` 因 build env `GIT_DIR` 顯示 `6dcfd938`，見 §7.789**）：
    rc=0、`fw=6dcfd938`、**245 s**；image **`0x183430`＝1,586,224 B**；sha256
    **`17faa0bfd5af85a5289f9e109210a977c8a87cc38eb28d7e1c5621612fe58f97`**；
    `artifacts/ESP32-S3-Control-Panel-F.json`：`git_dirty=false`、`git=6dcfd938`、built_at 13:00:05。
    - 比上一次 FAT-only clean（1,578,960 B）**+7,264 B**。
    - **警告**：全 build **18 條既有非 TFT**（px 1／render 1／LVGL 16）；TFT 0。
  - strings：`NCTFT`、`tft.ncst`、`/data/cache/tft.ncst`、`/cache/tft.ncst`、`tft_cache`、`/data/tft`、
    `/data/tft/%s.json`、`/data/tft/README.md`；**冇 `/data/panels`**。
  - `cache_admin.validate_payload` 對 real generated `tft.ncst` → **payload_ok**（profiles 11 個）。
- **未上板**（本節為 §7.788 cache 流程結構／host 驗證時點；**之後 §7.789 ST7789 真機 USB 驗證 PASS**）：
  ST7796（I80）＋其餘 7 個＋QSPI＋跨硬件型號切換**未上真板**；cache 流程（boot 掃來源→tft.ncst；
  刪來源仍 boot／切換已 cache 型號／rebuild／壞來源／cache 壞／dict STALE→VALID／`src=cache`）／
  project seed／`panel_use` 真機路徑 → **ST7789 已由 §7.789 真機驗證**；`--no-reboot`／`--no-upload`
  未單獨跑；其餘型號未上板。
- **限制／follow-up**：
  - 同 §7.786／§7.787：ST7796 I80 8-bit（舊 config 16-bit）、pre-delay 10 ms 未 encode、reset +10 ms、
    SH8601 BGR override、GC9D01 set_window、NV3030B rotation offset、QSPI dummy 未上板；parser 寬鬆位
    （`version:1`＋v2 欄位等）。
  - TFT cache 限制：count ≤32 profiles、payload ≤64 KB（滿／太大＝該 entry 唔入／失敗，明示）；**冇 LRU**
    （來源刪咗 entry 保留；cache 記住全部見過嘅 profile，刪來源照 boot；要徹底移除要一併清 `tft.ncst`
    再 boot）；**boot parse 全部來源**；**WebMaster 機器檔檢視器未支援 NCTFT**（`cache_admin.py` 有
    `_parse_tft`）；**TFT 冇 cache_tbl slot**（同 schedule 一樣只經字典／manifest）；`/tft` 路徑變只係
    標字典 STALE，實際 rebuild 喺下次 boot；來源壞 active 係明示失敗（唔會用舊 cache 蓋）；`TFT.profile`
    寫 `<ID>`／`<ID>.json`。
  - read-ID 自動選型／RGB／DSI（S3）／async（S2b）仍未做。
- **舊對照（歷史）**：首版 §7.786（embedded、compare 9/9、T6 218 checks）／FAT-only 來源版 §7.787
  （host 45/45、tft_test 114、build `6235ec10`）保留；labs 已刪。descriptor 命令內容不變。
- **commit／push**：code commit **`6dcfd938`**（`feat(tft): TFT descriptor 走 cache 流程——boot 打包 tft.ncst；loader 只讀 cache`）＋下一個 docs commit；**未 push**。
- **文件**：`tft-driver-unification.md`（新契約）、`../02_guides/driver-config.md` §2.5、
  `../03_notes/tft-display.md`、`../03_notes/cache-files.md` §2.12、`../03_notes/cache-dictionary.md`、
  `tft-generic-architecture.md`、`panel-descriptor-plan.md`、`../README.md`、
  `../../ports/TFT/README.md`。

---

<a id="7-789"></a>

### 7.789 2026-12-17（TFT cache 真機 USB 驗證：CP-F `0xEAB4`／COM11；OTA → `src=cache`、cache-only 開機、`panel_use` 真機 PASS；claim bug 修 `00c7f3bf`）— final

> **結論**：用家要求「做一次驗證你有 usb 的」→ **真機 USB 驗證完成**（CP-F、cid **`0xEAB4`／60084**、Windows COM11/USJ；**工具鏈／bootloader `ESP-IDF v6.1.1`**；app `status sys.idf=6dcfd938`（build env `GIT_DIR`／`GIT_WORK_TREE` 污染 → `IDF_VER`＝project hash；非功能問題；follow-up clean env rebuild）；`board_sys_final` `rst=11`）。**ST7789 cache 流程／project seed／`panel_use` 真機路徑全部 PASS**。OTA 由舊 `c514c87f-dirty`（app `93886330`、`src=embed`）升去 code `6dcfd938`（app `d6b78d05`、`src=cache`）；boot 由 `/data/tft/ST7789.json`（3,368 B seed）打包 `/data/cache/tft.ncst`（3,452 B、count=1），字典 fixed 9＋`tft/0` valid；`panel_use.py --profile ST7789_c` 真機 PASS（cache 6,856 B、count=2）；**刪咗 `/data/tft/ST7789_c.json` 再 reboot 照 boot（`panel=ST7789_c`、`src=cache`、`fail=0`）**＝真正 cache-only 證明；再切返 ST7789 PASS。過程中發現 **`panel_use.py` claim 喺 `storage.mode=app` 回 `FAIL file_mode=1 mode=app (switch failed)` 嘅真機 tool bug** → 已修（`00c7f3bf`；host tool only，**firmware artifact 不變**：`fw=6dcfd938`、1,586,224 B、sha256 `17faa0bf…2fe58f97`、`git_dirty=false`）。**只有 ST7789 已上板**；ST7796（I80）＋其餘 7 個＋QSPI＋跨硬件型號切換未上真板；`--no-reboot`／`--no-upload` 真機路徑未單獨跑。**Code `6dcfd938`（firmware）＋`00c7f3bf`（host tool）＋下一個 docs commit；未 push。**

- **真機環境／before**：CP-F cid **0xEAB4（60084）**、COM11 USB-Serial-JTAG、工具鏈／bootloader `ESP-IDF v6.1.1`；before：fw `c514c87f-dirty`、app `93886330`、rst=11、`display src=embed`、panel=ST7789、en=1。
- **OTA**：`python tools/ota.py --port COM11 --addr 0xEAB4 artifacts/ESP32-S3-Control-Panel-F.bin` → `WRITE ok（26.4s，58.6 KB/s）`、`END ok（驗證通過）`、`APPLY`；after：**fw `6dcfd938`／app `d6b78d05`／cid 60084**；`board_sys_final.txt`：`rst=11`、`idf="6dcfd938"`（見下）；`status display`（`board_display_after.txt` 係 **partial capture**；欄位 `en=1`／`panel=ST7789`／**`src=cache`**／`fail=0` 已見；完整 final JSON 見 `board_display_final.txt`）：`en=1`、`panel=ST7789`、**`src=cache`**、`w=320`／`h=240`／`rot=90`／`madctl=96`／`fmt=1`／`fail=0`；ui `spec=1`／`page=control_panel`（舊 `src=embed`→`cache`）。
- **`status sys.idf` 異常（非功能；T15 查證）**：final `board_sys_final.txt` 係 `fw=6dcfd938`／`app=d6b78d05`／`cid=60084`／`rst=11`／`idf="6dcfd938"`；原因：WSL build shell 繼承 `GIT_DIR`／`GIT_WORK_TREE` 指去 worktree → IDF version detection／`IDF_VER` 攞咗 project hash（build log 首行 `IDF 6dcfd938`、compile `-DIDF_VER="6dcfd938"`、app descriptor `ESP-IDF: 6dcfd938`）。**工具鏈／bootloader 仍然係 `ESP-IDF v6.1.1`**（boot log `ESP-IDF v6.1.1 2nd stage bootloader`）；唔影響 cache 功能；下次 clean env（unset `GIT_DIR`／`GIT_WORK_TREE`）rebuild 會返 v6.1.1（follow-up）。首次 post-OTA 查詢見過 `rst=3`（未存檔）；final capture `rst=11`。
- **FAT／cache／字典／manifest（OTA factory reset 後首次開機）**：
  - `/data/tft/ST7789.json`＝**3,368 B**（project seed 補回）。
  - `/data/cache/tft.ncst`＝**3,452 B**；`cache_admin.py` → `nctft／tft`、count=1、profile ST7789；magic／ver／hdr／count／payload_len／payload_crc／entry 全部 OK（`result: OK`）。
  - `/data/cache/keys.ncst`＝788 B → `NCDICT v1 count=9 fixed=9 dynamic=0`；**`tft/0` state=valid、owner=tft、flags=predeclared|derived、ver=1、payload=tft.ncst、size=3452、source_fp=0xaa6ac9c5、gen=2**；by kind 有 `tft=1`；OK。
  - `/data/cache/manifest.ncst`＝1,277 B、**20 SET**、OK；**含 `/cache/tft.ncst`**。
  - `/data/config/driver.json`：TFT `enable=1`／`profile=ST7789`／`width=240`／`height=320`／`rotation=90`／`color_order=RGB`／`invert=0`／`init_variant=0`。
- **真機 tool bug（發現＋修）**：`panel_use.py` claim FAT 時（`file_mode=1`）喺 `storage.mode=app` 回 `FAIL file_mode=1 mode=app (switch failed)`，工具當錯（其實寫入唔需要再 claim）。修 `tools/panel_use.py` `_claim_fat()`：見到 `mode=app` 就當已接管、照寫；**code commit `00c7f3bf`**（host tool only）。`AGENTS.md` §13／`03_notes/fat-ownership.md` 已記。
- **真機 `panel_use`＋cache-only**：
  - `panel_use.py --port COM11 --profile ST7789_c --addr 0xEAB4`（本地 copy、**無 project seed**）→ **PASS**（`en=1`、`panel=ST7789_c`、`src=cache`、`fail=0`；23.6 s）；cache 變 **6,856 B、count=2**（ST7789＋ST7789_c）；keys `tft/0` valid、size 6,856、gen=3。
  - **刪 `/data/tft/ST7789_c.json`**（get → 0 B；冇 seed 唔會補回）→ **reboot → 照 boot**：`display en=1`、`panel=ST7789_c`、**`src=cache`**、`fail=0`；來源仍 absent；cache 仍 6,856 B／count=2 → **cache-only 真機證明**（`board_display_cache_only.txt` 係 **partial capture**；欄位 `en=1`／`panel=ST7789_c`／`src=cache`／`fail=0` 已見；完整 final JSON 見 `board_display_final.txt`）。
  - 再 `panel_use.py --port COM11 --profile ST7789 --addr 0xEAB4` → **PASS**（23.7 s）；final：`en=1`、`panel=ST7789`、`src=cache`、`fail=0`；driver `TFT.profile=ST7789`；cache 6,856 B（ST7789＋ST7789_c）；`ST7789_c` 來源 absent、`ST7789.json` 3,368 B。
  - Boot log：`tft_cache: cache hit：/data/cache/tft.ncst（2 profiles，6856 B；active=ST7789）`；`tft: panel ST7789 來自 cache /data/cache/tft.ncst（3368 B）`。
- **限制**：
  - 只有 **ST7789** 硬件已驗；ST7796（I80）＋ST7735／GC9A01／GC9D01／ILI9341／NV3030B／RM67162／SH8601＋QSPI **未上真板**；跨唔同面板硬件切換做唔到（只有 ST7789 硬件）。
  - `panel_use --no-reboot`／`--no-upload` 真機路徑未單獨跑。
  - OTA factory reset 抹 `/data`；seed 補回 ST7789.json（ST7789_c 冇 seed → 刪來源後只靠 cache）。
  - 其餘 cache 限制同 §7.788（NCTFT 32 profiles／64 KB；冇 LRU；boot parse 全部來源；WebMaster 機器檔檢視器未支援 NCTFT）。
  - 證據註：`board_display_after.txt`／`board_display_cache_only.txt` 係 **partial capture**（完整 JSON 見 `board_display_final.txt`）；`status sys.idf=6dcfd938` 係 build env 污染（工具鏈／bootloader v6.1.1；見上）；`rst` final=11（`board_sys_final.txt`）。
- **commit／push**：`6dcfd938`（cache flow firmware）＋`00c7f3bf`（`fix(panel_use): 真機 mode=app 時 claim switch failed 唔再當錯（照寫入）`；host tool only、firmware artifact 不變）＋下一個 docs commit；**未 push**。證據：`artifacts/board_evidence_summary.md`、`artifacts/board_*`（before／ota／display／boot／panel_use／board_files）。
- **文件**：`../03_notes/tft-display.md` §5／§8、`../03_notes/cache-files.md` §10.1、`../03_notes/cache-dictionary.md` §11、`../02_guides/driver-config.md` §2.5、`../03_notes/fat-ownership.md`、`../../ports/TFT/README.md`、`tft-generic-architecture.md`、`panel-descriptor-plan.md`、`../README.md`、`AGENTS.md`。
- **Verifier T15 證據審核 PASS（66/66）**。

---

<a id="7-790"></a>

### 7.790 2026-12-17（移除 `ports/presets/`：中央示範設定唔再需要；project 自己 config 已處理好）— final

> **結論**：用家定案 **`ports/presets/` 唔需要**——project 自己 config 已處理好，之前討論途中嘅副產品唔重要。已刪成個 `ports/presets/`（README／STATUS／`_schema-template`／`s3-generic-psram`／`s3-generic-nopsram`）＋`tools/preset_check.py`／`tools/sync_preset_pairs.py`；`tools/hosttest/run_all.sh` 移除 3 個 presets 閘門；`tools/schema_coverage.py` 唔再掃 presets，`docs/03_notes/schema-coverage.md` 已由 tool 重生（仍包含 project configs）；**保留** `ports/hardware/S3/ESP32-S3-Generic-{PSRAM,NoPSRAM}`＋`ports/project/S3/...`（唔再叫 preset pair；仍係 standalone S3 demo）＋其他 project config 不變。Host `run_all` 仍 **45/45**。**Code commit `cd60b131`＋下一個 docs commit、未 push；冇改 firmware code、冇 rebuild。**

- **原因**：每個 project 自己嘅 `data/config/` 已完整、可 build／OTA／status；再維持一套中央 preset＋同步／驗證工具只係重複來源，容易兩邊漂移；用家定案唔需要。
- **刪除**：`ports/presets/`（`README.md`、`STATUS.md`、`_schema-template`、`s3-generic-psram/`、`s3-generic-nopsram/`）；`tools/preset_check.py`；`tools/sync_preset_pairs.py`。
- **保留**：`ports/hardware/S3/ESP32-S3-Generic-{PSRAM,NoPSRAM}`＋`ports/project/S3/ESP32-S3-Generic-{PSRAM,NoPSRAM}`（**standalone S3 demo**；唔再叫 preset pair；README 改「原 preset pair；presets 已移除」）；其餘 `ports/project` 不變；`tools/sync_hardware_presets.py`／`tools/sync_driver_presets.py` 仍保留（hardware／driver 板層→project 鏡像，同中央 presets 無關）。
- **測試／工具**：`tools/hosttest/run_all.sh` 移除 3 個 presets 閘門（`gen_state_keys`／`state_budget`／`panel_check`／`ui_spec` 等仍留）；host `run_all` **45/45**。`tools/schema_coverage.py` 唔再掃 presets；`docs/03_notes/schema-coverage.md` 已重生（presets sections 冇咗；仍包含 project configs）。
- **文件**：`AGENTS.md`（頂部／§0／§3 目錄／§9「開新 project」／commands／§17 removal row）、`README.md`、`docs/README.md`、`docs/02_guides/config-schema.md`、`docs/02_guides/configuration.md`、`docs/02_guides/driver-config.md`、`docs/03_notes/hw-coverage.md`（歷史註）、`ports/hardware/S3/ESP32-S3-Generic-{PSRAM,NoPSRAM}/README.md` 已清 current presets 引用／`preset_check.py`／`sync_preset_pairs.py` 指令；`acceptance-2026-11-28.md`／`config-state-flow.html`／`display-lvgl-plan.md` 等歷史文件保留（歷史語境）。
- **commit／push**：`cd60b131`（`chore(config): 移除 ports/presets＋preset_check／sync_preset_pairs；run_all 閘門移除；schema-coverage 重生`）＋下一個 docs commit；**未 push**。

---

<a id="7-791"></a>

### 7.791 2026-12-17（UI 設計分家：WebMaster 工具同 firmware 完全獨立、唔共享；`firmware/ui_design/` 正式＋`web_tools/ui_design/` 工具工作區）— 歷史（路徑之後搬入 `firmware/components/ui/lvgl/`，見 §7.792）

> **結論**：用家定案 **WebMaster 網頁工具同 firmware 完全獨立、唔共享 UI 設計**。舊 root `ui_design/` 已拆成
> **`firmware/ui_design/`**（firmware 正式版本 snapshot＝build 唯一來源：`project.json`／`ui.json`／
> `theme.json`／`theme_dark.json`／`icons.json`／`osd.json`／`actions.json`／`bindings.json`／
> `fonts/*.bin`／`pages/*.json`／`baseline.json`＋新 `README.md`；**冇** `targets/`／`variants/`）＋
> **`web_tools/ui_design/`**（WebMaster 設計工作區＝工具側；舊 root tree 搬入，包括 `targets/`／`variants/`／
> 工具 `pages/`／themes／fonts／舊 README＋banner；獨立於 firmware、**唔會自動入 build**）；root `ui_design/`
> 已冇。**流程**：喺 WebMaster 設計好（`targets/<design>`）→ 用家講要邊份 → agent／人手抄
> `web_tools/ui_design/targets/<name>/fw/*.json` 去 `firmware/ui_design/pages/`（＋`project.json` pages）→
> `python3 tools/ui_spec.py check` → build。兩邊唔會互相讀寫。Host `run_all` **45/45**；WebMaster pytest
> **404 passed, 2 skipped**；`ui_spec` 兩個 design PASS＋baseline OK；CP-F build **OK**（250 s；`0x183440`／1,586,240 B，+16 B；18 warnings／0 errors；`ui_page_pack` 12 頁）；
> commit **`2c123280`**（未 push）。

- **結構**：
  - `firmware/ui_design/`＝正式運行版本 snapshot（build 唯一來源；`ui_page_pack.py`／CMake／`main` embed seed 讀呢度）；`README.md` 已寫 ownership／流程。
  - `web_tools/ui_design/`＝WebMaster 設計工作區（`targets/` HTML 設計項目、`variants/` 快照、工具 `pages/` 工作副本、themes／fonts）；`README.md` banner 講明工具側／獨立；`targets/README.md` 路徑跟新。
  - **冇** root `ui_design/`；`targets/`／`variants/` **只留工具側**、唔入 build。
- **Code／工具（commit `2c123280`）**：
  - `firmware/components/tasks/lvgl_task/CMakeLists.txt`、`firmware/main/CMakeLists.txt` 指向 `firmware/ui_design/`。
  - `tools/ui_page_pack.py`／`ui_spec.py`／`ui_fontbin.py`／`ui_preview.py` 預設讀 `firmware/ui_design/`；工具工作區要 `--ui-dir web_tools/ui_design`。
  - `web_tools/webmaster/server.py` `LVGL_UI_DIR` → `REPO_ROOT/web_tools/ui_design`（API 值 `from:"ui_design"` 不變，仍代表工具工作區 `pages/`）；`web_tools/wasm/README.md` copy 路徑改 `web_tools/ui_design/...`。
  - tests path 跟新；`tools/hosttest/run_all.sh` 對 **兩個 design** 都有 `ui_spec.py check`＋`check-baseline` 閘門。
  - WebMaster static 字眼：`static/index.html`／`static/js/79-lvgl.js` 嘅「韌體內建 ui_design/…」→「工具工作區 `web_tools/ui_design/…`」（API 值／id／`from` 邏輯不變）。
- **驗證**：host `run_all` **45/45**；WebMaster pytest **404 passed, 2 skipped**；`ui_spec.py check` 兩個 design PASS（firmware／工具工作區）＋`check-baseline` OK；CP-F build **OK**（250 s；image `0x183440` = 1,586,240 B；18 warnings／0 errors；`ui_page_pack: 12 page(s) start=control_panel`；build.ninja 讀 `firmware/ui_design/`；artifact sha256 `10d99f52…`；log `artifacts/logs/ui_split_build.log`）。
- **文件**：`AGENTS.md`（頂部／§0／§3 tree／commands／§17）、`README.md`、`docs/README.md`、`docs/02_guides/ui-design.md`、`docs/02_guides/lvgl-studio.md`、`docs/03_notes/lvgl-wasm-simulator.md`、`docs/00_pm/ui-feature-matrix.md`、`docs/00_pm/display-lvgl-plan.md`、`docs/00_pm/lvgl-ui-framework.md`、`docs/03_notes/display-pipeline.md`、`docs/03_notes/tft-display.md`、`docs/03_notes/ui-style-directions-2026-12-06.md`、`docs/03_notes/control-panel-f-device-2026-12-06.md`（歷史註）、`web_tools/ui_design/README.md`／`targets/README.md`／`variants/README.md`、`firmware/ui_design/README.md`、WebMaster static 字眼。
- **commit／push**：code＋docs **`2c123280`**（docs 補 build 數字／hash 喺下一個 commit）；**未 push**。

---

<a id="7-792"></a>

### 7.792 2026-12-17（UI 設計搬入 `firmware/components/ui/lvgl/`：跟參考專案擺法；唔開 `components/sw/lvgl`、`tasks/lvgl_task` 照舊一手處理 runtime）— final

> **結論**：用家睇完參考專案擺法後定案——**firmware 同 UI 設計分開**；**`firmware/components/ui/lvgl/` 放 UI 設計**（原封由 `firmware/ui_design/` 搬入：project.json／ui.json／theme*.json／icons／osd／actions／bindings／fonts／pages／baseline／README；**冇 CMakeLists，唔係 IDF component**）；**`components/sw/lvgl` 唔需要**——「tasks/lvgl_task 如果能完全處理就不需要工具了」→ 唔另開 tool／LVGL library component；`firmware/components/tasks/lvgl_task/` 照舊一手處理 LVGL runtime＋task＋display wrapper（LVGL 9.6 繼續由 managed component fetch）。舊 path `firmware/ui_design/` 冇咗（§7.791 嘅分家結構仍成立；只係正式 snapshot 位置搬入 `components/ui/lvgl`）。`ui_spec.py check`＋`check-baseline`（firmware snapshot＋web_tools 工具）PASS；`ui_page_pack` 12 pages OK；host `run_all` **45/45**、WebMaster pytest **404 passed／2 skipped**；CP-F build **OK**（249 s；`0x183460`／1,586,272 B，+32 B；18 warnings／0 errors；`ui_page_pack` 12 頁）；commit **`dff8cec1`**（未 push）。

- **用家定案（原話精神）**：firmware 同 UI 設計分開；`firmware/components/ui/lvgl/` 放 UI 設計；`components/sw/lvgl` 唔需要（若 `tasks/lvgl_task` 能完全處理就唔需要另開工具／library component）。
- **結構**：
  - `firmware/components/ui/lvgl/`＝UI 設計正式 snapshot（data only；pages／theme／fonts／baseline；**唔係 IDF component**——冇 CMakeLists，唔會編譯）；`README.md` 已加「冇 `components/sw/lvgl`」段。
  - `firmware/components/tasks/lvgl_task/` **不變**：仍然係 UI runtime＋task＋display wrapper；LVGL 9.6 繼續由 `idf_component.yml` managed fetch。
  - **冇** `firmware/components/sw/lvgl`（`components/sw/` 只有 pixel／tft／plugin 等既有工具層）。
  - `web_tools/ui_design/`＝工具工作區（不變；獨立於 firmware、唔自動入 build）。
  - `firmware/ui_design/` 已冇。
- **Code／工具路徑（commit `dff8cec1`）**：
  - `tasks/lvgl_task/CMakeLists.txt` `_nc_ui_dir` → `${CMAKE_CURRENT_LIST_DIR}/../../ui/lvgl`。
  - `firmware/main/CMakeLists.txt` → `../components/ui/lvgl/ui.json`。
  - `tools/ui_page_pack.py`／`ui_spec.py`／`ui_preview.py`／`ui_fontbin.py` 預設 → `firmware/components/ui/lvgl`（工具工作區仍 `--ui-dir web_tools/ui_design`）；`run_all` 訊息；firmware C comments／strings；`web_tools/ui_design` READMEs 路徑已由 lead 換。
- **流程（不變）**：喺 WebMaster 設計好（`web_tools/ui_design/targets/<design>`）→ 用家講要邊份 → agent／人手抄 `targets/<name>/fw/*.json` 去 `firmware/components/ui/lvgl/pages/`（＋`project.json` pages）→ `python3 tools/ui_spec.py check` → build。兩邊唔會互相讀寫。
- **驗證**：`ui_spec.py check`＋`check-baseline`（firmware snapshot＋web_tools 工具）PASS；`ui_page_pack` 12 pages OK；host `run_all` **45/45**；WebMaster pytest **404 passed／2 skipped**；CP-F build **OK**（249 s；image `0x183460` = 1,586,272 B；18 warnings／0 errors；`ui_page_pack: 12 page(s) start=control_panel`；build.ninja 讀 `firmware/components/ui/lvgl/`；artifact sha256 `9e694fb7…`；log `artifacts/logs/ui_path_build.log`）。
- **文件**：`AGENTS.md`（頂部／§0／§3 tree／§15 commands／§17）、`README.md`、`docs/README.md`、`docs/02_guides/ui-design.md`、`docs/02_guides/lvgl-studio.md`、`docs/03_notes/lvgl-wasm-simulator.md`、`docs/00_pm/ui-feature-matrix.md`、`docs/00_pm/display-lvgl-plan.md`、`docs/00_pm/lvgl-ui-framework.md`、`docs/03_notes/display-pipeline.md`、`docs/03_notes/tft-display.md`、`docs/03_notes/ui-style-directions-2026-12-06.md`、`docs/03_notes/control-panel-f-device-2026-12-06.md`、`docs/03_notes/behavior-taxonomy.md`、`firmware/components/ui/lvgl/README.md`、`web_tools/ui_design/README.md`／`targets/README.md`／`variants/README.md`。
- **歷史**：§7.791（工具／firmware 分家）仍成立，只係正式 snapshot 位置由 `firmware/ui_design/` 搬到 `firmware/components/ui/lvgl/`；舊 path 保留喺 §7.791 歷史。
- **commit／push**：code＋docs **`dff8cec1`**（本 docs 補充喺下一個 commit）；**未 push**。

---

<a id="7-793"></a>

### 7.793 2026-12-17（UI 設計路徑搬遷 dff8cec1 真機燒錄驗證：WebMaster API OTA；COM11／0xEAB4；app 3a24a792）— final

> **結論**：UI 設計搬入 `firmware/components/ui/lvgl/` 後 build 出嘅 CP-F image 已真機 OTA **一次**成功並正常 boot；
> display／UI／input／pipe 全部正常，`src=cache`、`fail=0`、`ui spec=1`、`pages=12`、`widgets=46`、`errors=0`。

- **板／連線**：CP-F cid **0xEAB4 (60084)**、COM11；WebMaster server（127.0.0.1:8011，PID 6908／39212）持有 COM11，
  所以用 WebMaster NC4 OTA API（唔搶埠）：`POST /api/firmware?apply=1&expect_chip=esp32s3`，binary body，
  `X-Actor: ai`。
- **Image**：`artifacts/ESP32-S3-Control-Panel-F.bin`（code `dff8cec1`；`0x183460` = 1,586,272 B；
  sha256 `9e694fb7ac70afa1415840129b572fb3d4ea531b49d3a2eab6dcc20f3f9bd37a`）。
- **Before**：`fw=6dcfd938`, `app=d6b78d05`, `idf=6dcfd938`, `rst=11`；`display en=1, panel=ST7789, src=cache, fail=0`；
  `ui spec=1, src=embed, page=control_panel, pages=12, widgets=46, errors=0`。
- **OTA**：HTTP 200，**33.3 s**，`{"ok":true,"size":1586272,"sha256":"9e694fb7…","version":"ota-20261217-173538","seconds":33.26,"applied":true}`。
- **After（auto reboot 後）**：`fw=unknown`, `app=3a24a792`（新）, `idf=v6.1.1`, `cid=60084`, `rst=3`；
  `display en=1, panel=ST7789, src=cache, w=320, h=240, rot=90, madctl=96, fmt=1, fail=0, flush_fail=0, draws=3`；
  `ui spec=1, src=embed, page=control_panel, theme=traework, pages=12, widgets=46, bind=1, errors=0`；
  `input en=1, src=pcnt`；`pipe en=1, slots=2, lines=240, pages_done=3`。
- **`fw=unknown` 原因**：WSL build 用 worktree；`.git` file 指向 Windows `C:/...` gitdir，WSL `git rev-parse` rc=128；
  artifact metadata `git="unknown"`；`idf=v6.1.1` 正常（今次冇 export `GIT_DIR`，所以唔再污染 IDF_VER）。
  App hash `3a24a792`＋image sha256／size 足以識別 image。
- **證據**：`artifacts/ui_flash_summary.md`、`ui_flash_before_{sys,display,cfg}.json`、`ui_flash_ota_response.json`、
  `ui_flash_after_{sys,display}.json`、`ui_flash_after_log*.json`。
- **冇改 firmware／code**；只係燒錄驗證。`web_tools/ui_design` 不變。

---

<a id="7-794"></a>

### 7.794 2026-12-16（macOS 本機重建＋WebMaster OTA 覆驗 `0ab0f723`：mode／pause／off／set mode、資料還原）— 本機 final

> **結論**：最新 commit `0ab0f723` 已在 macOS（`idf=v6.1.1`）重新建置並 OTA 上 CP-F
> （cid `0x9830`）；factory reset 後還原 `/data`，模式生命週期（render_task 模式
> manager、ring mode/step tag）在本機板重現通過：mode 1↔2、pause、off、set mode、
> 0xF087 查詢、0xF06F reload 全部正常；LVGL fps 48、fail／drops／errors 0。
> **只改文件，冇改 code；本地 commit、未 push（`0ab0f723` 本身已在 origin）。**

- **建置**（macOS，`IDF_PATH=~/esp/esp-idf`）：`python3 make.py build
  ESP32-S3-Control-Panel-F --project ESP32-S3-Control-Panel-F-ModeTest --no-doctor`；
  `PROJECT_VER=0ab0f723`（clean tree）；image **1,688,832 B（0x19c500）**、sha256
  `4a95cfb29292cfcc6721bdbb7302cd6a96fc07460f3208ba3b7e393589c53cc8`；log
  `artifacts/logs/ESP32-S3-Control-Panel-F__ESP32-S3-Control-Panel-F-ModeTest_2026_12_16_20_40_09.log`。
  `--no-doctor` 係因為 doctor 仍舊報另一個 SuperMini project 的 ring PSRAM 檢查（與今次
  target 無關）；核對過 sdkconfig.defaults 自 `11825cfc` 起未改。
- **備份**：OTA 前經 WebMaster `/api/manifest`＋`/api/file` 備份 24 個檔案（config 6、
  pixel 8、ui 3、cache 7）到 `.devtmp/board-backup-2026-12-16-mac/`（本機、不進 git）；
  逐檔 SHA-256 與 manifest 一致。
- **OTA／復原**：`POST /api/firmware?apply=1&expect_chip=esp32s3` → 1,688,832 B、
  **61.61 s**、applied；factory reset 後 `/data` 只剩 17 個 seed 檔；還原 17 個非 cache
  檔（config 6＋pixel 8＋ui 3，全部 hash 對上）；重開機後 cache 自動重建：`modes.ncst`
  （2 modes）、`names.ncst`、`layout_0001.ncst`／`layout_0002.ncst`（各 124 B）、
  `cfg.ncst`、`ui_registry.ncst`、`state.ncst`；manifest 24 檔（`keys.ncst` 按設計不入
  manifest）。
- **板狀態**（新 image）：`fw=0ab0f723`、`app=5552d452`、`idf=v6.1.1`、`rst=3`、cid
  `0x9830`、`h_int` 約 22 KB；四條 pixel＋`lvgl_task` 都 `level=4`、`started=1`、
  `running=1`；render loops=3。
- **模式 smoke**（WebMaster `/api/cmd`）：
  - `0x3101` MODE_LIST → type=0、count=2、ids=[257,258]；
  - `0x3103` 初始 → id=1、elapsed=5080／total=5120 ms、running=1；
  - `0x3105` set mode 2 → id=2、elapsed=1460、running=1；display `steps=73/256`、`ms=20`；
  - `0x3106 action=0` pause → running=0、id=2、elapsed=1560，等 1.2 s 後仍 1560，
    display `state=1`；
  - `0x3106 action=1` off → id=0、elapsed=0、total=0、running=0；display `steps=0`、
    `state=2`；
  - `0x3105` set mode 1 → id=1、elapsed=1460、running=1，display `state=0`；
  - `0xF087` query → `{"ok":1,"on_end":"loop","v":0}`；`0xF06F` reload →
    `{"ok":1,"queued":"reload"}`，reload 後 mode 仍 id=1、total=5120、running=1。
  - 最終 health：display `fps=48`、draws +145／3 s、`fail=0`、`flush_fail=0`、pipe
    `drops=0`、`fail=0`、`puts=cons=3048`、ui `page=control_panel`、`errors=0`、`pages=12`、
    input `src=pcnt`、`raw=15`。
- **過程中觀察（非本次 code 改動）**：批量上傳 24 檔期間有一次 file upload 504（ACK
  timeout），之後兩次 upload 回 `err_busy`；等 30 s session timeout 後重試成功。
  `0xF06F` reload 後第一個 `0x3103` 查詢 5 s timeout，下一個查詢即正常。屬舊已知的 upload
  ack timeout／reload 需時，今次冇改 code。
- **後續**：舊 image 的 A/B CPU 量測已於 §7.795 補做（本機 asset 只有 breathe／color 兩
  modes）；mode manager 專用 host test、effect 消費 mode／step 仍待做。

<a id="7-795"></a>

### 7.795 2026-12-16（macOS 本機 A/B CPU 覆驗 `c514c87f` vs `0ab0f723`：render push +0.167% core）— 本機 final

> **結論**：同一塊 CP-F（cid `0x9830`）、同一份還原 `/data`、同一 workload
> （`control_panel` UI＋mode 1 `breathe` 重播）之下，用 macOS `idf=v6.1.1` 建置的前一版
> `c514c87f` 同最新版 `0ab0f723` 各做 3×30 s window（reboot 後開始），量
> `GET /api/status?keys=rt` 的 `run` delta。**render_task `push` loop 中位數
> 159.0→209.0 ms／30 s（+50.0 ms＝+1.67 ms/s＝+0.167% 一個 core）**，三個 window
> 舊 [167.2, 154.2, 159.0]／新 [204.4, 209.0, 221.5] 唔重疊。render loops
> （push＋lcd_encode＋lcd_out）逐 window 合計中位數 1,649.1→1,691.9 ms／30 s
> （+42.8 ms＝+0.143% 一個 core）。**只改文件，冇改 code；本地 commit、未 push。**

- **Image**：舊 `.devtmp/mode_cpu_old_c514c87f.bin`（1,688,064 B、sha256
  `7a537e08fe73c271c160eff68fa580647c2129d83a572618ae26d611520ac1e0`、`fw=c514c87f`／
  `app=1a61869d`）；新 `.devtmp/mode_cpu_new_0ab0f723.bin`（1,688,832 B、sha256
  `4a95cfb29292cfcc6721bdbb7302cd6a96fc07460f3208ba3b7e393589c53cc8`、`fw=0ab0f723`／
  `app=5552d452`）。舊＝feature 前一 commit（`c514c87f`；之後到 `0ab0f723` 之前只有 docs，
  code 同 §7.785 舊 baseline `3321fa24` 一樣）；新＝feature commit。兩個都係 macOS
  `idf=v6.1.1` 本機 build。
- **方法**：每個 image：OTA（factory reset）→ 還原 17 個 config／pixel／ui 檔（hash 驗過）→
  reboot → 等開機 → `0x3105` 設 mode 1 → settle 3 s → 90 s 內每 30 s 取一次
  `rt`／`display`／`sys`（`X-Actor: ai`）。量測檔：`artifacts/mode_cpu_mac_old.json`／
  `artifacts/mode_cpu_mac_new.json`（本機、唔入 git）。board：CP-F cid `0x9830`、
  `control_panel`、fps 46–49。
- **Workload 對照**：mode 1 `breathe`（256 步×20 ms＝5,120 ms）重播，UI page
  `control_panel`；sampling 邊界 steps 舊 155/123/91/59、新 153/110/66/22（兩張都行過
  mode 圈尾）。`draws` 每 30 s 舊 [1446, 1449, 1444]／新 [1436, 1454, 1442]，
  90 s 合計 4,339 vs 4,332（−0.16%）；draws 同 mode 節奏對得上。
- **Task CPU（30 s window median，ms／30 s）**：

  | task | 舊 `c514c87f` | 新 `0ab0f723` | Δ | Δ（一個 core） |
  |---|---:|---:|---:|---:|
  | `push` | 159.0 | **209.0** | **+50.0** | **+0.167%** |
  | `lcd_encode` | 570.8 | 600.8 | +30.0 | +0.100% |
  | `lcd_out` | 919.4 | 875.2 | −44.2 | −0.147% |
  | **render loops 合計** | **1,649.1** | **1,691.9** | **+42.8** | **+0.143%** |
  | `paint` | 2,075.2 | 2,318.8 | +243.6 | +0.812% |
  | `effect` | 231.7 | 273.5 | +41.8 | +0.139% |
  | `encode` | 236.1 | 252.2 | +16.1 | +0.054% |
  | `lvgl_loop` | 6,831.0 | 7,009.1 | +178.1 | +0.594% |
  | `swdraw` | 4,255.3 | 4,340.2 | +84.9 | +0.283% |
  | `decode0` | 1,098.2 | 1,081.3 | −17.0 | −0.057% |

  - `render loops 合計`＝每個 window 先加 `push`＋`lcd_encode`＋`lcd_out` 再取中位數；
    windows 舊 [1,627.4, 1,676.2, 1,649.1]／新 [1,680.4, 1,720.9, 1,691.9]。
  - 直接答：**`render_task` 的 `push` loop 增加約 50.0 ms／30 s（1.67 ms 每秒、0.167% 一個
    core、0.083% 兩核總容量）**；`lcd_encode`／`lcd_out` 一加一減，render loops 淨
    +42.8 ms／30 s（0.143% 一個 core）。三個 push window 範圍唔重疊（舊 max 167.2 <
    新 min 204.4）。
- **同 §7.785（WSL）對照**：方向一致——push 增加（WSL +36.9 ms／30 s＝+0.123% core；
  本機 +50.0 ms＝+0.167%）、`lcd_out` 減少（WSL −49.7；本機 −44.2）、`paint` 增加
  （WSL +314.5；本機 +243.6）。`lcd_encode` 今次 +30.0（WSL −2.9），所以 render loops
  合計由 WSL 的 −21.1 變成 +42.8；lcd 兩個 loop 每次量都有數十 ms 擺動，直接成本應以
  `push` 為準。`effect` 本機 231.7→273.5（+41.8），**重現唔到** WSL 的 −495.9（WSL 舊
  effect 751.1 明顯高過本機）；兩邊 asset／workload 不同，absolute 不可互比，本機新
  effect 273.5 同 WSL 新 255.3 接近。`lvgl_loop` 兩次都升（WSL +137.8／本機 +178.1），
  不屬 render_task，未能歸因。
- **`lcd_out` 下降第二輪確認可重複，但唔係 display 做少咗工作**：feature commit 冇改
  `lcd_encode`／`lcd_out` 兩個 loop（`lcd_out_loop` 兩版逐字相同；`render_task.c` 的 diff
  只在 include、`px_ready_t`、`lane_encode`／`lane_submit`、`px_push_loop`）。第二輪
  （old2／new2；每個 image 重開機後再 3×30 s、同樣還原資料／workload）：
  - `lcd_out`：第一輪 919.4→875.2 ms／30 s，第二輪 921.0→885.7 ms／30 s →
    下降重複出現（−35 至 −44 ms／30 s）。
  - 90 s 工作量：`status pages` 總頁數 4,358→4,325（−0.8%）、pixels
    5,653,574→5,598,784（−1.0%）、平均約 650 px/page 一樣；細頁
    `<1 KB` 2,634→2,624 頁、per-page bytes 503.2→503.1 一樣。
  - 成本差主要集中 `<1 KB` 細頁的 `out_us`：per-page **511.6→477.5 µs
    （−34.1 µs、−6.7%）**；`<4 KB` per-page 579.9→579.7 µs 一樣；`<48 KB`
    2,643→2,604 µs（−1.5%）。細頁 `stage_us` 95.8→94.2 µs 只 −1.8%，所以唔係
    stage／像素工作少咗。
  - 所有 render loops（push／lcd_encode／lcd_out）同 pixel paint／encode 都釘 core1；
    新 feature 令 core1 忙（第二輪兩核 busy 17,297→17,887 ms／30 s、push +52.8、
    paint +220.2、lvgl_loop +165.4），mode manager tick 亦由 core0 effect 搬入 core1
    push。合理工作假說：**shared-core1 scheduling／page→band handoff 時序改變**，令
    lcd_out 細頁輸出 window 變短（加上 wait／interrupt 時間可能歸到其他 task），而唔係
    display 做少咗工作。呢個係間接效應，**未做隔離實驗**（例如暫時關 pixel 任務再 A/B）。
  - 因此**唔可以**將 `lcd_out` 的 −44.2 當成 feature 的節省去減 `push` 的 +50.0；
    render loops 合計仍係 +42.8 ms／30 s（本機）。直接成本以 push 為準。
- **未做**：effect 為甚麼 WSL 舊值高（751.1）／本機低（231.7／234.4）未根因；lcd_out
  細頁 timing 的隔離實驗未做；仍未有 mode manager 專用 host test、effect 消費 mode／step。

<a id="7-796"></a>

### 7.796 2026-12-17（mode schedule × subscriber mirror；host 46/46、board matrix 88/88）— 本機 final

> **⚠ 2026-12-17 修正（用家指出）**：下面「LVGL 用自己 elapsed 計步」嘅描述已被 **§7.797** 取代。LVGL fps 同效果步數／計時無關；LVGL 現在只跟 manager 發佈的 observed step，唔用 elapsed 自己造 step。舊 88/88 係初版，最終 91/91 見 §7.797。

> **結論**：mode manager 現在每 tick 發佈一份唯讀 schedule：**current／next mode＋
> token＋steps_total＋frame_ms＋play_state**。`pixel_effect_task` 同 `lvgl_task`
> 各自 maintain local mirror／自己數步／每一步對比；**冇 completion callback**。
> Manager 仍然係唯一 queue owner，仍然用 paint ring 的 observed step 前進（上階段
> 已定案，不變）；paint／encode 仍然係流水線。Host **46/46**（新 `modeState_test`
> 62 checks）；上板 ModeTest **88/88** matrix；最終 build `fw=bb0e0ab3-dirty`／
> `app=d06cc411`（本機、未 push）。

- **新增共享層** `firmware/components/sys/mode/nc_mode_state.{h,c}`（`mode` component）：
  - `nc_mode_state_t`：`seq`（seqlock 版本）、`token`、`mode`、`frame_ms`、manager 的
    `step`／`steps_total`、`next_mode`／`next_steps_total`／`next_token`、`play_state`、
    `on_end`、`flags`（next valid）。Publisher 單 writer（manager）；reader 用 seqlock
    取 coherent snapshot，可以跨 task/core 讀。
  - `nc_mode_mirror_t`：subscriber 私有 cache（local token／mode／step／total／next）。
    `nc_mode_mirror_sync()` 處理：manager 正常換 instance → RESYNC；local 自己 advance
    前一格、manager 之後追上 → **唔重複 reset**；same token 換 mode → 跟 manager；
    manager 跑前／跳 → resync；next 更新 → NEXT；play_state／on_end → STATE；mode 0 → STOP；
    local 到 total → ADVANCE（有 next）或 END（等 manager）。全部 event 係
    edge-triggered；mode=0 每 tick publish 唔會重發 STOP（初版 bug 修復）。
  - `nc_mode_mirror_step(n)`：subscriber 自己畀「我做了一/幾步」；step 到 total 時
    有 next 就自己轉（local token／mode＝next，step=0）；冇 next 就 clamp 並回 END。
    pause／stopped／mode 0 唔計；unknown total（0）唔自己 switch。
- **Manager 發佈**（`nc_px_content.c`）：
  - `s_c.token` 每次成功 `nc_content_apply_done()`（新 apply 或 RESTART，包括同一個
    mode 重播）先 +1；`next_token = token + 1`。
  - `peek_next_mode()`／`qview_t` 用 queue 副本預覽 next：play_count 重播、single queue
    on_end next/stop、registry q_scan／appear／play_loop／play_interval 語義；唔改
    q_idx／q_pass／appear。
  - **pending apply window**：`q_scan(true)` 可能已推前一格、但 token 未 +1；next 用
    `s_applying` 覆蓋（即將 apply 嘅 mode），避免 subscriber 預測到再下一格而 apply 後
    要 RESYNC。
  - `publish_schedule()` 在 push loop 每 tick（`nc_content_tick()`）尾 publish；
    mode 0／fallback／stopped 唔發 NEXT_VALID。
- **Effect subscriber**（`pixel_effect_task`）：每圈 sync mirror；每個成功 publish 的
  視覺幀 `nc_mode_mirror_step(1)`；自己到 total → 停產等 manager token 追上（亦等
  play_state／mode 換）；唔會送 completion。manager 發新 token 後解除；同步／reload
  都測試過。manager observed step 路線保持不變。
- **LVGL subscriber**（`nc_ui_spec.c`）：初版用 elapsed 累積 local step；**已於 §7.797
  改為每 tick `nc_mode_mirror_reconcile_step()` 跟 manager 的 observed step**，唔再
  用 elapsed／fps。計時卡 current／step／total 同 CP 綠點用 mirror；冇 pixel／冇
  mirror mode 時舊 weak `nc_px_paint_*` 或目錄預覽 fallback；manager 唔知 LVGL 數到邊。
- **測試**：
  - Host `bash tools/hosttest/run_all.sh` → **46/46**；`modeState_test` **62 passed,
    0 failed**（publisher roundtrip／seq、INIT、self-count advance、local-ahead
    idempotence、manager ahead resync、same-token／same-mode new token、END→next-late、
    pause／stop／off、unknown total、STOP event 唔重發）。
  - Board `python3 tools/mode_matrix_test.py --base http://127.0.0.1:8011` →
    **88/88 passed**（最後一輪；`artifacts/mode_matrix_result_final.txt`）。
    涵蓋：`0x3101` type0/1/2（temporary 7 modes）、`0x3107` 名／total_ms／unknown、
    `0x3103` elapsed/running、`0x3105` 5-byte／2-byte／type0／brightness ignore／
    unknown id／type2／empty payload／delay 到／pending 覆蓋／pause 取消 pending、
    `0x3106` pause／off／empty→pause／重複 off／恢復、`0xF06D` 1-byte／2-byte／
    missing／unknown、`0xF06F`、`0xF087` query/set loop next stop／invalid 保持值、
    `on_end` loop／stop／next、reload 後 registry on_end、broadcast `0x3105`／
    `0x3106`（addr 0xFFFF）、`0x3102`／`0x3108` local feed 忽略、self-fetch 2 modes、
    catalog reload、auto_play registry queue（mmqa→mmqb→mmqc→mmqa，play_count=2，
    play_loop=1 pass2 skip）、mirror health（0.8 s window：effect self-step 3、
    LVGL self-step 3、RESYNC 0、STOP flood 0）。
  - 手動補充：用 `0xF085` self-fetch 把 source 轉 remote 後，`0x3102` feed 7 個
    ids、再 `0xF085`（7 modes）→ 1.27 s `ok=1 n=7 named=7 src=2`；`0xF06F` 回復
    local（2 modes）。所以之前「7 modes self-fetch timeout」係 WebMaster link 偶發
    重試，不是 7-mode bug。
  - 上板 build：`python3 make.py build ESP32-S3-Control-Panel-F --project
    ESP32-S3-Control-Panel-F-ModeTest --no-doctor`（macOS `IDF_PATH=~/esp/esp-idf`，
    idf v6.1.1）；image 1,691,440 B（0x19cf30），sha256
    `9003023ae3e20998c41d5c401f66ff1412f18859eb498d4106e530101cedf3c1`；log
    `artifacts/logs/ESP32-S3-Control-Panel-F__ESP32-S3-Control-Panel-F-ModeTest_2026_12_17_00_27_15.log`。
    先 release WebMaster port，用 IDF esptool v5.7 app-only `write_flash 0x20000`、
    watchdog reset；新 app `d06cc411` boot 時因 firmware hash 變 reset `/data`，
    再還原 4 個 pixel seed 檔（config／ui hash 相同）→ manifest 24。板 CP-F cid
    `0x9830`、fps ≈47–48、fail／drops 0。
  - 過程修正：首版 mirror `mode=0` 每 tick 都回 STOP（log 洪水；修成 active→mode 0
    才 STOP）；mirror sync local-ahead／same token idempotence；`s_applying` next 覆蓋。
- **限制／未做**：
  - LVGL elapsed 計時係初版；**§7.797 已改跟 manager observed step**（token 更新量測
    12–16 ms，唔再 0.4–0.6 s 領先）。以下限制保留俾 effect 等其餘部分。
  - effect local step 到 total 會停產等 token；正常 boot／set／reload／auto queue 測過，
    未做長時間 soak／極端 delayed manager 測試。
  - `hold_ms` 整體時間精度、`play_interval` 獨立 sequence 未有逐項 assertion（play_count、
    play_loop、on_end、auto_play queue 有）。
  - 外部 GPIO 0/1 控制 adapter 仍未實作／未定 pin 語義；UI confirm 仍然直接
    `nc_px_paint_request_mode()`（未經 NC4 internal queue）。Mode 指令本身已全部走
    NC4 / action queue；要統一外部入口仲欠這部分。
  - WebMaster file upload 偶爾 timeout waiting `0x2002`／`0xF06F` reload 慢（舊已知）；
    matrix 用 retry／等待，不是本次 firmware regression。

<a id="7-797"></a>

### 7.797 2026-12-17（更正：LVGL timer 跟 manager observed step，唔再用 elapsed；token lag 12–16 ms）— 本機 final

> **用家指出**：§7.796 用 LVGL 自己 elapsed 計步，實際 fps 低時 5.12 s 圈會早
> manager 0.4–0.6 s，太高；**LVGL fps 同效果步數／計時無關**，影響應該只係
> 50–100 ms 左右。已改：LVGL 只 cache manager snapshot；step 每 tick 跟 manager
> 發佈的 observed step reconcile，唔用 elapsed／fps 造 step；token 亦只跟 manager。

- **實作**：
  - `nc_mode_mirror_t` 加 `follow_observed`（LVGL 用）；`nc_mode_mirror_sync()` 喺
    follow 模式下唔再自動 advance；`nc_mode_mirror_step()` 立即 return 0（LVGL
    唔用 elapsed 造步）。
  - 新 `nc_mode_mirror_reconcile_step(m, st)`：只喺同 token／同 mode 時，把
    `st->step`（clamp 到 total）寫入 local mirror step；token／mode 變仍然由 sync
    的 RESYNC，唔改 token 規則。
  - `nc_ui_spec.c` 移除 `s_ui_mode_last_ms`／`s_ui_mode_acc_ms`、`nc_mode_mirror_step`
    elapsed 累積；`ui_mode_mirror_tick()` 每 tick `sync` 後 `reconcile_step`；計時卡
    同 CP 綠點照用 mirror current／step／total。`0x3103` 本身一路上係 observed step。
- **測試**：
  - Host `bash tools/hosttest/run_all.sh` → **46/46**；`modeState_test` **78 passed**
    （新增 follow_observed 模式：step 唔准自己 advance、reconcile 跟 manager step、
    同 token 才校、mode 0／唔同 mode 唔校）。
  - Build：`python3 make.py build ESP32-S3-Control-Panel-F --project
    ESP32-S3-Control-Panel-F-ModeTest --no-doctor`（macOS、`IDF_PATH=~/esp/esp-idf`）；
    image **1,691,392 B（0x19cf00）**、sha256
    `b2a9e1debd6a1560f7ffeea79dfe41478032dda73c477076b0f946480031194b`、
    `fw=c058e313-dirty`／`app=4d413c60`；log
    `artifacts/logs/ESP32-S3-Control-Panel-F__ESP32-S3-Control-Panel-F-ModeTest_2026_12_17_00_50_38.log`。
  - 上板（esptool app-only + watchdog reset；firmware hash 變令 /data reset，再還原
    config／pixel／ui；CP-F cid 0x9830）：`python3 tools/mode_matrix_test.py --base
    http://127.0.0.1:8011` → **91/91 passed**（`artifacts/mode_matrix_result_observed_fix.txt`）。
    `t_mirror_health`：LVGL self-step **0**、UI mirror token 更新 **3** 次、
    effect self-step 仍正常、effect RESYNC 0、STOP flood 0；
    **LVGL token lag (ms) [16, 12, 16]、max 16 ms ≤ 100 ms**（由 manager
    `mode 步數` apply log → UI mirror `ev=RESYNC` log；舊途徑已冇 elapsed 領先）。
  - 最終板狀態：mode list 2、mode 1 running、fps 49、fail／drop 0；manifest 23
    （backup 的 legacy cache 名退役，17 個 config／pixel／ui 用戶檔齊）。
- **保留限制**：effect local-step 到 total 停產等 manager token；長時間 soak／
  manager 嚴重延遲 stress 未做。`hold_ms` timing／`play_interval` 獨立 sequence 未
  逐項 assert。外部 GPIO 0/1 adapter、UI confirm 經 NC4 internal queue 仍待做。
  WebMaster upload ACK timeout 偶發（matrix retry）。

<a id="7-798"></a>

### 7.798 2026-12-17（merge origin 22 commits（TFT／UI）＋本地 6 commits（mode schedule）；衝突已解；board 重驗）— final

> **結論**：`origin/redo/1210-1755` 的 22 個 commit（TFT 驅動統一／cache 流程、presets 移除、UI 設計搬遷）
> 同本地 6 個 commit（mode schedule／mirror／LVGL observed-step 修正）已 merge 完成
> （merge commit `0c1ba48f`）。只有 `AGENTS.md` 同 `docs/00_pm/status.md` 有衝突；
> 兩邊內容都保留，本地四篇 status 由 7.786–7.789 重編號為 **7.794–7.797**（upstream
> 原本 7.786–7.793 不變），交叉引用（AGENTS／mode-frame-tag-consensus）已跟。
> Host 46/46、上游 TFT／UI checks 全 PASS、合併 image 上板 display `src=cache`／
> UI `control_panel`／mode matrix **91/91**。

- **衝突處理**：`AGENTS.md` 保留 upstream 的 top TFT 摘要＋本地 mode schedule top block；
  history table 保留 upstream 8 條 2026-12-17 rows＋本地 2 條；`docs/00_pm/status.md`
  top「最後更新」採用 upstream 最新 TFT 摘要，並插入本地 §7.794–7.797（含 7.794
  macOS mode 覆驗、7.795 A/B CPU、7.796 schedule/mirror、7.797 LVGL timer 修正）；
  本地 top summary / AGENTS rows 內的所有 `§7.786–7.789` 引用已改 `§7.794–7.797`。
  `mode-frame-tag-consensus.md` 的 status 引用同步。
- **合併後 host gate**：`bash tools/hosttest/run_all.sh` → **46/46**；`python3 tools/panel_check.py`
  → PASS 11 panels（library 9＋seed 2、0 warning）；`python3 tools/ui_spec.py check`
  → PASS 12 pages；`ui_spec check-baseline` → baseline OK（20 檔／3 字型）；
  `python3 tools/cache_admin.py --selftest` → 37 checks OK；WebMaster pytest
  **405 passed / 1 skipped**（18 s）。
- **合併後 build**：macOS（`IDF_PATH=~/esp/esp-idf`、idf v6.1.1）
  `python3 make.py build ESP32-S3-Control-Panel-F --project ESP32-S3-Control-Panel-F-ModeTest --no-doctor`
  → image **1,701,952 B（0x19f840）**、sha256
  `2088630090c72a782ba5ad5da64ca71ba37c0a06e6ff70db15c9e16edb57485d`、
  `fw=70730249-dirty`／app **`011ee00d`**；log
  `artifacts/logs/ESP32-S3-Control-Panel-F__ESP32-S3-Control-Panel-F-ModeTest_2026_12_17_22_59_46.log`。
- **合併後上板**（esptool app-only 0x20000、watchdog reset；firmware hash 變後 `/data`
  reset）：新 TFT cache 流程 boot OK — manifest 有 `/tft/ST7789.json` 3368 B、
  `/cache/tft.ncst` 3452 B；display `en=1,panel=ST7789,src=cache,w=320,h=240,rot=90,
  fmt=1,fps=48, fail=0, flush_fail=0`；UI `src=embed,page=control_panel,pages=12,
  widgets=46,errors=0`；pipe `drops=0,fail=0,pages_done=144`；之後只還原舊 backup 的
  5 個 `/pixel` 檔（不覆蓋新 config／TFT／UI seed），reload 後 mode list 2、mode1 running。
- **mode matrix（合併後、穩定後重跑）**：`python3 tools/mode_matrix_test.py --base
  http://127.0.0.1:8011` → **91/91 passed**（`artifacts/mode_matrix_result_merge.txt`）；
  LVGL token lag [17,14,16] ms（≤100ms）、LVGL self-step 0、RESYNC/STOP flood 0；
  auto_play queue/play_count/play_loop all pass。
- **過程觀察（非 merge conflict）**：首次合併後即刻跑 matrix（asset 上傳／pixel tree
  auto-reload 重疊）曾遇到一次 `rst=4` reset（uptime ~134 s；之前 log 有
  `modecat: rename 失敗 → 已用直接寫補回 /data/cache/modes.ncst`、`FILE_SCAN ...
  opendir(/data/cache/... garbage)` 的既有檔案系統問題）。重開後再跑 matrix
  為 91/91，board 之後持續 running、up_s 遞增。此 reset 未根因；可能同既有 reload／
  cache file race 有關，今次 merge 冇改該路徑。後續要留意。

<a id="7-799"></a>

### 7.799 2026-12-18（WebMaster STATUS 分頁修正；merge 後 `rst=4`＝TLSF heap corruption — 根因未明，OPEN）

> **結論**：§7.798 嘅「首次 matrix 後一次 `rst=4`」唔係普通 flaky reset——`4` = `ESP_RST_PANIC`。
> 用 panic-halt + coredump 重現並解符號：crashed task `lvgl_loop` 喺
> `lv_draw_add_task → lv_malloc_zeroed(176) → tlsf_malloc → block_trim_free →
> insert_free_block` assert `current && "free list cannot have a null entry"`。
> 即 **TLSF heap free-list metadata 爛咗**；寫壞 heap 嘅真正來源未定位。

- **WebMaster 分頁修正**：`BaseLink.request_status()`（`web_tools/webmaster/link.py`）用同一個
  waiter 收齊 0x1102 分頁（每頁 `str_u16len(json) + more(u8) + timeout_ms(u16 LE)`）；
  `/api/status` 同 `/api/cmd 0x1101` 轉用。之前 `link.request()` 收一張就 return，
  `keys=sys,storage,log` 只回 `sys` → device 頁「儲存」／「LOG」全部 `—`。
  真機：3 keys → `pages=3`、storage／log 有值；sim 加 `status_paged`（一 key 一頁）＋
  `test_status_merges_device_pushed_pages` regression。WebMaster pytest **406 passed / 1 skipped**。
- **FS**：`fs_format` 後 `fmt=0`、manifest 正常重建（20 檔）、`file_index valid`。
  `/data` 還原 5 個 pixel 檔（`effects/effects.json`、`map/matrix.json`、
  `modes/color.json`、`modes/white80.json`、`registry.json`）→ mode list 2。
- **重現**：`fs_format` 後第一次 matrix 36/88（冇咗 5 個 pixel 檔），還原後再跑 →
  兩次 `rst=4`、88/90。再 `fs_format`＋還原，用 panic-halt image（app `7bad2a49`）→
  約 128 秒 panic 並 halt；用 coredump image（app `0e902f48`）→ 約 **42.4 秒** 又 panic。
  舊 `PANIC_PRINT_REBOOT` build 收唔到 backtrace 文字：WebMaster `Demux` 只認 `0x1e` prefix
  嘅 log line，ESP-IDF panic print 冇 prefix → 被當 junk 丟。新增 `ESP_WEBMASTER_RAW_LOG`
  留 raw serial bytes 後先收到 `assert failed…` + Backtrace + coredump；`espcoredump.py
  info_corefile` 解符號（證據：`artifacts/panic_2026-12-18/`）。
- **Coredump 重點**：crash task `lvgl_loop` 喺 LVGL redraw：`lv_timer_handler →
  lv_display_refr_timer → … → lv_draw_add_task → lv_malloc_zeroed(176) → tlsf_malloc →
  block_trim_free(block=0x3fcf5d60) → block_insert → insert_free_block` assert at
  `tlsf_control_functions.h:400`。同刻 `decode0` 喺 `on_file_end → send_query →
  vfs_fat_stat("/data/pixel/modes/mm3.json.bak")` 等 FAT lock；`paint` unwind 到
  `wl_sector_size`。`modecat: rename 失敗（errno=2）→ 直接寫` 已加 errno log，crash 前多次出現。
- **下一步（未做）**：heap poisoning／audit 找邊個寫爛 TLSF metadata；目前唔可以話 panic 已修。
  Board 已 OTA 返 stable `011ee00d`（`fw=70730249-dirty`）、display `src=cache`、fps 48、
  fail=0、ui errors=0。

<a id="7-800"></a>

### 7.800 2026-12-18（component 收斂：cache／task；唔改行為）

> **結論**：用家指出同一個子系統唔好拆得太散。盤點後，cache 子系統由
> `sys/nc_cache`＋`sys/cache_tbl` 收成 **`sys/cache`**；`sys/task`＋`sys/task_manager`
> 收成 **`sys/task`**。`sys/core` 保持獨立（核數／指定核初始化係 main、wifi、
> 任務管理器共用嘅低階 primitive）。只搬檔、更新 CMake／hosttest include path；
> C API 名、cache 格式、任務行為不變。

- **`sys/cache`**：`nc_cache.c`（NCRED 檔層）、`nc_cache_tbl.c`（7-slot 狀態表）、
  `nc_cache_dict.c`（NCDICT key 字典）同一個 component；公開 header 仍叫
  `nc_cache.h`／`nc_cache_tbl.h`／`nc_cache_dict.h`。原本兩個 CMakeLists 收成一份；
  10 個 caller component 的 `cache_tbl`／`nc_cache` 依賴改名 `cache`；15 個 hosttest
  run script 路徑跟新。三個模組的職責仍然分檔（狀態表唔持有 payload，字典唔保管 bytes）。
- **`sys/task`**：`nc_task_loop.c`（型別＋loop 執行層）＋`nc_task.c`（管理器）同一個
  component；`nc_task.h`／`nc_prio.h` 不變。`task_manager` component 消失；
  main、ota_action、ncm、render_task、pixel_encode_task、lab `test_ncm_action`
  的 CMake 依賴跟新（`task_manager` → `task`），原本用 core 的 caller 保留 core。
  host `task_test` 仍用自己的 `core_stub.c`，只更新 source path。
- **`sys/core` 保持獨立**：第一次 commit `e7382c8b` 曾把 `nc_core.c` 併入 `sys/task`；
  用家提醒 core 係共用低階 primitive。查核後 `nc4` 冇直接 call `nc_core_*`（佢用 task
  型別；直接 caller 係 main／nc_wifi／task_manager），但 core 確實跨子系統共用 →
  follow-up 已把 `sys/core` 原封拆返獨立 component。`task` 的 manager-only
  `config`／`core`／`log`／`esp_system` 依賴改 `PRIV_REQUIRES`，唔會經 task 傳畀 nc4。
- **盤點後保留（唔係同一模組）**：`sys/state`（NCSTATE／schema／cred）、`sys/store`（FAT 擁有權／
  USB MSC 仲裁）、`sys/config`（JSON config layer）係三個獨立角色；`sys/nc_clock`
  同時俾 render 同 UI 用，已是一個 component；pixel 四層任務有各自排程／核心邊界；
  `driver/drv_*` 逐個 driver 獨立。**額外發現**：`bus/bus_core`＋`bus/bus_uart` 係
  2026-11-10 起未接線嘅 prototype（0 caller、0 host test），今次冇刪，文件已標明；
  呢個係死碼清理，唔係 component 合併。
- **文件**：AGENTS 目錄地圖／快取段、README 現況、`component-layout.md`、cache 權威文件
  （`cache-files.md`／`cache-dictionary.md`）、task 相關 notes（task-model／task-lifecycle／
  naming／glossary／writing-a-task／rx-architecture）全部跟新；plan 見
  `docs/superpowers/plans/2026-12-18-firmware-component-consolidation.md`。
- **驗證**：重構前、初次合併後、拆返 core 後 `bash tools/hosttest/run_all.sh` 都係 **46/46 OK**。
  Windows native ESP-IDF **v6.1.1**：用 `.testenv/idf.cmd`（`idf.py`；因 WSL／make.py 的
  bash 在此機不可用）build `ESP32-S3-Control-Panel-F`／`ESP32-S3-Control-Panel-F-ModeTest`
  → rc=0；`NC_ENABLE_TESTS=OFF`、`NC_DISPLAY=ON`、target `esp32s3`；
  image **1,702,960 B（0x19fc30）**、sha256
  `b2c3acbfa8b8389986b1d69a65d386c50e5667bf16d6db7875935278400dac79`；
  incremental build warnings 17 條、0 errors，無一條喺 `sys/cache`／`sys/task`／`sys/core`。
  純結構重構，**未上板**。

---

[← 上一頁](page-07.md) · [索引](../status.md) · [下一頁 →](page-09.md)
