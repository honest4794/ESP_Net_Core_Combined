# matrix-dvd8 — ESP32-S3-Matrix 8×8 嘅 DVD 式單像素彈跳

第一個版本嘅完整小例子：**一粒色點喺 8×8 格入面彈、撞邊轉色、唔會困死一條對角線**。
所有燈效檔案都喺 [`pixel/`](pixel/)（＝板上 `/pixel/` 嘅原封 copy），
上載＋reboot 就重現到，唔使 rebuild 固件。

## 硬件／映像

| | |
|---|---|
| 板 | **ESP32-S3-Matrix**：64 顆 WS2812B 串成一條鏈，資料腳 **GPIO14**（8×8、row-major `y*8+x`） |
| 映像 | 2026-12-22 起：default `ESP32-S3-Matrix` project 嘅 **release**（`fw=398b34b4-dirty`／app `2307712f`，1,054,032 B）或 **tests**（app `ddcbe5c2`，1,081,712 B）；idf v6.1.1。NCE／NCM／WAMR 已入 release，`--tests` 只多 0xF0xx 測試指令 |
| mode | `dvd8`（id 72）、`mapping: matrix`、`registry.list = ["dvd8"]` |
| 效果 | NCE `dvd_effects`（abi 2、wasm、1964 B；sha256 `0ba3f306…d60ce7f2`） |

## 一眼睇晒 `pixel/`（＝裝置 `/pixel/`）

```
pixel/
├─ registry.json                 {"auto_play": true, "list": ["dvd8"]}
├─ effects/
│  ├─ effects.json               JSON 波形（舊 3 個 mode：rgb_breath／rainbow／white_breath 用）
│  └─ dvd_effects.nce            ★ NCE 效果（DVD 式單像素彈跳）
├─ map/
│  └─ matrix.json                一組 group：matrix.full = 全部 64 px（ws2812）
├─ modes/
│  ├─ dvd8.json                  ★ 新 mode：matrix.full ← dvd_effects（write rgb）
│  ├─ rgb_breath.json            （舊）RGB 呼吸
│  ├─ rainbow.json               （舊）彩虹循環
│  └─ white_breath.json          （舊）白呼吸
└─ README.md                     板上原本嘅 pixel 說明（寫於 dvd8 之前；以本 README 為準）
```

`pixel/README.md` 係原封 copy，入面仲寫住「3 個 mode」同已刪嘅 `Matrix-LED-Textkit`
project 路徑——**dvd8 係之後加嘅第 4 個 mode**；以本 README 為準。

## 重現（一鍵）

WebMaster 行緊 `http://127.0.0.1:8011`、板已 connected：

```bash
python example/matrix-dvd8/upload.py
```

腳本做：
1. 對 `/api/manifest`：只上載同板上 hash 唔同／未存在嘅檔（12 個一致就 skip）；
2. 如果板上有 `.nce` 運行緊又需要上載：先刪 `/pixel/effects/*.nce` → reboot（冇 `.nce`
   開機時唔會起 NCM）→ 再上載 pending 檔。咁樣上載期間 auto-reload 冇 NCE tick 搶佔；
3. `POST /api/reboot`，等板重連（斷線會自動 `POST /api/connect {"port": ...}`）；
4. 等 `sys.up_s < 60` 後讀 `0xF06B` snapshot：要 `mode == "dvd8"`、8×8 中 **1 粒非黑**、
   顏色係亮度 85 嘅 palette → 印 `✓ 重現成功`。

常用選項：

```bash
python example/matrix-dvd8/upload.py --port COM5      # 指定 reboot 後要 reconnect 嘅 port
python example/matrix-dvd8/upload.py --no-verify     # reboot 後唔讀 snapshot
python example/matrix-dvd8/upload.py --no-reboot     # 只上載（上載完都係要自己 reboot 先生效）
```

### 手動（唔用腳本）

1. WebMaster 檔案頁／`PUT /api/file?path=/pixel/...` 逐個檔上載去 **`/pixel/` 下面同一個相對路徑**
   （例如 `pixel/effects/dvd_effects.nce` → `/pixel/effects/dvd_effects.nce`；共 12 檔）。
2. **Reboot**（WebMaster 重開機掣／`POST /api/reboot`）。
3. 睇燈：一粒色點喺 8×8 彈，其餘 63 粒黑。約 50 fps、8 色循環（紅→橙→黃→綠→青→藍→紫→粉）。
   預設 `brightness=85`（≈ 1/3 光、max channel 85）——唔會刺眼。

> 上載唔會刪走板上多餘嘅檔；如果你之前加過其他 `.nce`／mode 唔緊要（registry 已指 `dvd8`）。
> 想 100% 乾淨：重新 OTA 同一個映像（換 app hash → factory reset）或手動刪 `/pixel` 舊檔再上載。
> ⚠ 正常程序係 **上載完 → reboot**；唔好靠熱 reload。呢個映像有「pixel 檔變 → 自動 reload」
> 嘅舊行為；所以 `upload.py` 喺有 `.nce` 運行緊嗰陣會先清 `.nce`＋reboot 再上載
> （試過直接熱上載 12 個檔會 `rst=4`／`plan 冇有效 job`）。手動上載就最好先熄燈／清 `.nce`。

## 效果行為（`dvd_effects`）

- 每 tick 只亮 **一粒**（其餘 63 粒黑）；每步 x 行 1 px、y 行 0.25–0.75 px（16 subpx = 1 px）。
- 撞到邊界轉下一隻色（8 色循環）；撞角（罕有）都只算一次、轉一色。
- 每次撞牆（非撞角）有 50% 機會將 `|vy|` ±`jitter` 微調（clamp 0.25–0.75 px／步）
  → 斜率游走，所以 8×8 約 32 秒會巡到 **64/64 格**，唔會困死一條對角線。
- `jitter=0` → 固定 2:1 斜線（想規律版用）；預設 `jitter=4` → DVD 式。
- 起始：格中心、方向右下、色 0（紅）；改 `width`/`height` 會置中 reset。

### 可調參數（`modes/dvd8.json` → `params.dvd_effects`）

| key | 範圍 | 現在 | 意思 |
|---|---:|---:|---|
| `width` / `height` | 2..64 | 8 / 8 | 矩陣大小；`W*H ≤ 256`。16×16 → `pixel_n=768`＋一個 16×16 map（例 `matrix16.full`） |
| `ball_speed` | 1..8 | 3 | 每步 interval = `120000/speed` µs（3 → 40 ms／步） |
| `jitter` | 0..8 | 4 | 撞牆微調幅度；0 = 固定斜線；4 = 而家嘅 DVD 感 |
| `brightness` | 0..255 | **85** | 輸出 RGB = `palette × brightness / 255`；0 = 全黑、85 ≈ 1/3 光、255 = 全光 |
| `pixel_n` | — | 192 | 要 = `width*height*3`（8×8 = 192；16×16 = 768） |

改完 `modes/dvd8.json` → 重新上載（只需嗰個檔）→ **reboot**。
（改 `brightness` 只影響光暗，唔會 reset 粒點位置；例如想光啲試 110、暗啲試 60。）

## 自己 build 個 `.nce`（唔使 rebuild 映像）

```bash
# 需要 wat2wasm（WABT）喺 PATH；本 repo dev 機用 .devtmp/wabt/…
python tools/ncm_build.py dvd_effects          # → modules/out/dvd_effects.nce
```

再把 `modules/out/dvd_effects.nce` 覆蓋 `example/matrix-dvd8/pixel/effects/dvd_effects.nce`，
用上面 upload.py 上載＋reboot。源碼／host 模擬／完整參數表：
[`modules/effects/dvd_effects/`](../../modules/effects/dvd_effects/README.md)
（`node modules/effects/dvd_effects/dvd_sim.mjs` → 70461 assertions PASS）。

## 驗證過嘅數字（2026-12-22，實機）

- `0xF06B` 533 snapshots／24.98 s：每張 **exactly 1 粒非黑**；8 色齊；亮度 85 嘅 8 個 hex
  （`551010／552e08／554d10／155520／104c55／152555／381c55／551842`，max channel 85）。
- 506 段狀態完全對中 deterministic model（step 511..1106）：**64/64 格**、115 次轉色、0 mismatch。
- `0xF081`：n=503、avg 19999 µs、sd 523、bad 0（~50 fps）；`status ncm`：**bad 0 strikes 0**。
- 詳情：`docs/00_pm/status/page-10.md` §7.915（同 §7.914／§7.913）。
