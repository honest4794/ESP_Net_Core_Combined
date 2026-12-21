# ESP-NOW 配對 → 線路配對 → 模式獲取／設定（2026-12-21）

> 對應 `docs/00_pm/status.md` §7.849。實作：`firmware/main/nc4_espnow.c`、
> `firmware/components/sys/nc4/nc4_bus.c`、`firmware/main/main.c`（router／outbound）、
> `firmware/components/tasks/lvgl_task/nc_ui_spec.c`（now_setting／remote／pixel_controller）。

## 1. 一圖睇完

```
（CP 0x9830）now_setting / remote UI
        │  nc4_espnow_scan()        → broadcast 0x100D（reply_cid=自己）
        │  ─────────────────────────────── ESP-NOW air ───────────────────────────────
        │                                             │ 被控（0x0011）
        │                              on_identify_req → 0x100E（單播回）
        ▼
   peer registry（RAM：cid/mac/role/caps/fw/app/bound；NVS：bound cids、target）

   now.add／remote.bind → 0x1016（master_cid=0x9830）→ 被控 decoder.master_cid
   now.remove／remote.unbind → 0x1016（master_cid=0xFFFF）
        │
        ▼
   UI fetch_list → nc4_bus_outbound_send(peer cid, 0x3101, type=1)
                    │ outbound bus push（addr = peer cid）
                    ▼
                 decode0 parser → router（in=outbound）→ out=["ESPNOW"]
                    ▼
                 nc4_link_send("ESPNOW") → link TX queue（4 格）→ now_link_write
                    ▼
                 被控 0x3101 handler → 0x3102（addr=master_cid=0x9830）
                    ▼
                 CP 的 ESPNOW parser（ctx.source=ESPNOW）→ 0x3102 handler
                    → nc_mode_catalog_set_remote()（目錄）
        ▼                                 │
   fetch_details → 0x3107（逐個）→ 0x3108 → nc_mode_catalog_set_remote_name()
        ▼
   pixel_controller confirm（本機冇 pixel 管線）
        → flow_remote_set_mode() → outbound 0x3105（type,id,delay=3000,bri=255）
        → 被控 nc_content_request_mode() → 3 s 後生效 → 0x3103 MODE_GET 睇 running
```

## 2. ESP-NOW 配對（`now_setting`）

| 動作 | 真 API | 說明 |
|---|---|---|
| enabled | `nc4_espnow_enabled()/set_enabled()` | 軟閘：scan / send / RX 停；NVS `now/enabled`。 |
| channel | `nc4_espnow_channel()/set_channel()` | 真 `esp_wifi_set_channel(1..13)`；NVS `now/channel`；兩端要同頻道。 |
| 加密 | `nc4_espnow_encrypt_on()/set_encrypt()` | 要 NVS `now/pmk`＋`now/lmk` 各 16 B 才可開，否則明示拒絕（UI 保持 OFF）。 |
| 可選 | `nc4_espnow_peer_count()/peer_get()` | 0x100E 學到嘅 peer（cid／MAC／bound）；head 3 個入 UI 3 個 slot，count 係總數。 |
| 已選 | `peer.bound` | 同 remote.bind **同一份**（0x1016 → NVS `node/espnow_targets`）。 |
| 加入 | `nc4_espnow_bind(idx)` | 0x1016 master_cid=自己 → peer.bound=1、target=peer.cid。 |
| 移除 | `nc4_espnow_unbind(idx)` | 0x1016 master_cid=0xFFFF、清 bound／target。 |
| 套用 | 對每個 bound peer 重送 `nc4_espnow_bind` | 重新對方向（channel 改完／對方重開之後用）。 |
| 清除 | unbind 全部 → `nc4_espnow_clear_peers()` | 清 peer cache＋hardware peers＋bound＋target。 |
| target | `nc4_espnow_target()/set_target()` | 選中＝操作對象（`remote.pick`／bind 設定；NVS `now/target` 開機載返）。 |

### 兩個唔可以漏嘅位

1. **收幀要學 MAC**：ESP-NOW 單播要求 hardware peer 表有對方 MAC。
   新 firmware 的 `now_rx_task` 收到任何帶 MAC 嘅幀就 `now_learn_mac()`；
   咁被控（普通 ESP）先可以經 `ctx->send` 回 0x100E／0x3102／0x3108。
   （舊 lab firmware 都有「收幀即學」；搬新 code 時要保留。）
2. **espnow_rx stack 一定要 INTERNAL**：handler 會寫 NVS（0x1016）／FAT
   （mode catalog save）。PSRAM stack 做 flash write 會 assert
   `esp_task_stack_is_sane_cache_disabled`（`cache_utils.c:125`，rst=4）。
   `xTaskCreatePinnedToCoreWithCaps(..., MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)`。

## 3. 線路配對（outbound → ESPNOW；ESPNOW → decode0）

CP 的 `system.json`（project seed，兩個 CP project 都有）：

```jsonc
"links": [
  { "name": "usb0", "kind": "usb", "index": 0, "msc": 0 },
  { "name": "ESPNOW", "kind": "espnow", "index": 0, "enable": 1 }  // 佔位：transport 由 nc4_espnow.c 開機 register
],
"routes": [
  { "in": "nctx", "out": ["decode0"] },       // 本機→自己（不變！唔好加 ESPNOW）
  { "in": "usb0", "out": ["decode0"] },
  { "in": "ESPNOW", "out": ["decode0"] },     // 收到 → 本地解碼
  { "in": "outbound", "out": ["ESPNOW"] }     // 本機→外：addr 由 call 指定
]
```

- 新 bus：`outbound_bus_setup()`（PUSH 4×256 B，core = router 的 outbound core＝0）。
- `nc4_bus_outbound_send(addr, cmd, payload, len)` pack 成 NC4 幀（addr=peer cid）→ push → kick。
- `router_from_cfg` 以前遇到冇 decodeN 的 outbound 會 skip（forward-only 未支援）；現在
  `outbound` 有 link 出口就保留，core 欄位只為 producer（=0）。
- **唔可以**將 ESPNOW 加入 `nctx` 的 out：nctx 係「本機→自己」（trigger 的 0x1401、UI
  command 都係 nctx），加咗會把 HW_CTL 廣播泄漏去無線。呢個係「線路配對」要對的位。
- `nc4_espnow_boot()` 已搬前到 `link_audit()` 之前：要先 register ESPNOW link，
  `link_apply_fwd_staging()` 才會為 outbound→ESPNOW 開 link TX queue（實測 txq=4、txrun=1）。
- 送出流程：`nc4_bus_outbound_send` → decode0 parser（context `outbound`）→
  `parser_forward` → `nc4_link_send("ESPNOW")` → link TX queue → `now_link_write()` →
  `now_send_frame()`（找 cid→MAC，未識別就 fail）→ `esp_now_send(mac)`。
  接收：ESPNOW parser（context `ESPNOW`）→ `decode0` → handler（0x3102／0x3108 feed →
  `nc_mode_catalog_*`）。

## 4. 模式獲取／設定

| 步 | 動作 | 落點 |
|---|---|---|
| 取清單 | `nc4_bus_outbound_send(cid, 0x3101, {type=1}, 1)` | 被控 0x3101 → 0x3102 → `nc_mode_catalog_set_remote()`（清單 id 先留名空）|
| 取細節 | 每個目錄 id：`nc4_bus_outbound_send(cid, 0x3107, {type,id}, 2)` | 0x3108 → `nc_mode_catalog_set_remote_name()`（name＋total_ms→steps）|
| UI 顯示 | `flow_remote_sync()` remote_mode_0/1 讀目錄 | 有 name 用 name，冇就 `mode·%04X`；pixel_controller 轉盤讀同一本目錄 |
| 設定（本機有 pixel） | `nc_px_paint_request_mode(id, 3000)`（weak 存在）| 同以前一樣 |
| 設定（CP 冇 pixel）| `flow_remote_set_mode()` → outbound 0x3105 `{type, id, delay_lo, delay_hi, 255}` | target（或第一個 bound peer）→ 被控 `nc_content_request_mode()` → 3 s 後生效 |
| 讀狀態 | 主機 `0x3103 MODE_GET`（經 USB 或 remote） | 0x3104 type/id/elapsed/total/running |

### 節流（真機會撞）

`outbound` bus 4 格；ESPNOW link TX queue 亦 4 格。`fetch_details` 一口氣 loop 5 個
0x3107：第 5 個喺 decode0 `parser_forward` → `nc4_link_send` 回 `ESP_ERR_NO_MEM`
就被丟（caller 收到 `nc4_bus_outbound_send` 仍係 ESP_OK，睇唔到）。
`fetch_details` 每個 send 後 `vTaskDelay(10ms)`：讓 prio 3 的 link TX task 有機會清一格。
（`nc4_bus_outbound_send` 本身仍會將「bus 格滿」的 NO_MEM 傳返 caller，並有少少 retry。）

## 5. 驗證（2026-12-21，CP 0x9830＋普通 ESP 0x0011）

- route：`nctx→decode0, usb0→decode0, ESPNOW→decode0, outbound→ESPNOW`；
  `display.ui.espnow = {ready1, enabled1, ch1, enc0, peers2, bound1, target17}`。
- scan → `0x0011`（另有之前 session 的 `0x0001`）→ pick → target 17。
- fetch_list → `modes src=2 n=5`（其後 8）；fetch_details → 5/5 name+steps50；
  8 modes 時 8/8（rgb_breath 0101 steps160、rainbow 0102 256、white_breath 0103 160）。
- CP pixel_controller confirm → log `0x3105，3s：ESP_OK`；3 s 後 ordinary
  `0x3103` = `01 01 800c0000 800c0000 01` → type1、mode1、elapsed=total=3200、running=1。
- now_setting：enabled 1→0→1；channel 1→2→（12 步）→1；now.apply 重送 0x1016 成功。
- ordinary 舊 fw 冇 0x3107 handler → 已 OTA 同一 HEAD（app 0f9c8c17）。OTA 前要將
  pixel task level 暫設 −1（否則 OTA_BEGIN rst=6 WDT）；之後 tasks.json 舊 alias
  `render` 要改名 `render_task`（新 task manager 會自動加一個 level−1 的 render_task，
  會令 render 唔起）。
- host 46/46、WebMaster 415 passed／1 skipped、test_lvgl_studio 22、ui_spec 8 pages。


## 6. 後續修正（2026-12-21；用戶：見到設定但 GPIO48 冇效果）

1. **reload 之後要 set `paint_ready=true`**：`s_c.paint_ready` 只有開機 content_start 成功才 set。
   如果開機 load 失敗（例如 sync mode 的 effect 唔存在），之後 upload 觸發 auto-reload
   成功 apply 都冇 set → `nc_content_tick()` 永久 early-return → 0x3105 pending 唔套、
   圈尾唔處理 → 0x3103 卡 elapsed=total。修：content_loop apply ok 後
   `nc_content_note_paint_ready(true)`。
2. **`nc_px_layout_load` 要清 array**：lalloc 的 aprog/job/run 未清零，cache 驗證失敗
   → layout_free → program_free 垃圾 `seg` → heap_caps_free assert → 開機 loop → 安全模式。
   修：lalloc 之後即刻 memset 三個 array（任何 failure path 之前）。
3. **唔好 upload sync_* modes**：`sync_rainbow`／`sync_breath_r/g/b`／`sync_dark` 的
   effect 名喺 effects.json 從來唔存在 → layout skipped=1/3 → 永遠唔轉。只留
   seed 3 個：rgb_breath(0101)、rainbow(0102)、white_breath(0103)。
   修完之後 ordinary 0x3103 mode3 elapsed 640→1480→2340→3040（running=1）真實前進。
