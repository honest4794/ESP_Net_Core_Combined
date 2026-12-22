# dvd_effects — DVD 式單像素彈跳（NCE，W×H 可調）

> 取代之前嘅 `pong8_effects`（只沿一條對角線來回，太無聊）。行為同舊式 DVD 螢幕保護
> 一樣：**大致有一個方向，但每次撞邊會少量微調方向**，所以會巡勻成個格，唔會永遠
> 同一條對角線。

一粒像素喺 W×H 格入面彈；**每幀只有嗰一粒有顏色，其餘全部黑**（冇背景光）。
每次撞到邊界轉下一隻色（8 色循環：紅→橙→黃→綠→青→藍→紫→粉）。
撞角（同一步兩邊一齊撞）都只當**一次**碰撞 → 轉一色。

## 點解唔會再困死對角線

速度用 16 subpixel = 1 px：

- `vx` 固定 ±16（1 px／step）；`vy` 係 ±{4, 8, 12}（0.25–0.75 px／step）。
- 每次撞牆（非撞角）有 **50%** 機會將 `|vy|` ±`jitter` subpixel（clamp 4..12）。
  → 斜率喺 0.25–0.75 之間游走（唔會變 45°／唔會跌到 0）。
- `jitter = 0`：固定 2:1 斜線（8×8 只會巡 27/64 格、會週期重複）——想要「規律版」可以用。
- 預設 `jitter = 4`：8×8 約 16 s 巡到 63/64 格、32 s 全 64 格；
  16×16 64 s 巡到 253/256 格。撞角好罕有（8×8：21 次／1600 步；16×16：2 次）。

## 參數（extras，每個 tick 讀）

| key | 範圍 | 預設 | 意思 |
|---|---:|---:|---|
| `width` | 2..64 | 8 | 格數（闊） |
| `height` | 2..64 | 8 | 格數（高）；`width*height > 256` → `height = 256/width` |
| `ball_speed` | 1..8 | 3 | 每步 interval = `120000 / ball_speed` µs（3 → 40 ms／步） |
| `jitter` | 0..8 | 4 | 撞牆時 ±jitter subpixel 微調 `|vy|` 嘅幅度（0 = 唔微調） |
| `brightness` | 0..255 | 85 | 亮度：輸出 RGB = `palette × brightness / 255`（0 = 全黑；85 ≈ 1/3 光；255 = 全光） |

- **`pixel_n` 要設 `width * height * 3`**：8×8 → 192；16×16 → 768（OUT 上限）。
- 改 `width` / `height` → 波置中、重新開始（`vx=+16,vy=+8`、color=0、rng 重設）；
  改 `ball_speed`／`jitter`／`brightness` 唔會 reset 位置。
- 起始：格中心 `(W/2, H/2)`、方向右下；`color=0`（紅）；rng seed `0x12345678`（固定、可重現）。
- 輸出：**OUT region 0 = 256 px × 3 B = 768 B**，row-major `y*W+x`、RGB byte 直出；
  每 tick 清空 768 B，只畫 `(round(x16/16), round(y16/16))` 一格；未用嘅 px 保持 0。

## Mode JSON（8×8，現時 Matrix）

```json
{
  "version": 1, "id": 72, "name": "dvd8", "index": 72,
  "play_loop": -1, "maxF": 0, "mapping": "matrix", "white": 0,
  "map": [{ "group": "matrix.full", "effect": "dvd_effects", "write": "rgb" }],
  "params": { "dvd_effects": { "pixel_n": 192, "width": 8, "height": 8, "ball_speed": 3, "jitter": 4, "brightness": 85 } }
}
```

## 16×16（下次用）

要有 16×16 嘅 map（例：`/pixel/map/matrix16.json` 一個 `matrix16.full` 64?→256 px 嘅
group；本 repo 以前 pong16 用過 `matrix16.full`，要按實際 16×16 接線排）。mode 改：

```json
{
  "version": 1, "id": 73, "name": "dvd16", "index": 73,
  "play_loop": -1, "maxF": 0, "mapping": "matrix16", "white": 0,
  "map": [{ "group": "matrix16.full", "effect": "dvd_effects", "write": "rgb" }],
  "params": { "dvd_effects": { "pixel_n": 768, "width": 16, "height": 16, "ball_speed": 3, "jitter": 4, "brightness": 85 } }
}
```

（`pixel_n` 改 768；`width`／`height` 改 16。其他嘢唔使改。10×16、32×8 等只要
`W*H ≤ 256`、map 對應到咁多 px 就得。）

## 建置／驗證

- 建置：`python3 tools/ncm_build.py dvd_effects` → `modules/out/dvd_effects.nce`（1964 B）。
- Host sim：`node modules/effects/dvd_effects/dvd_sim.mjs` → **70461 assertions PASS**：
  - 8×8 64 s：每 tick 只 1 格非黑、位置／顏色對 model；1600 步、325 次撞邊、
    21 次撞角、**64/64 格**都去過。
  - 16×16 64 s：**253/256 格**、156 次撞邊、2 次撞角。
  - 10×16：158/160 格；32×32 → clamp 32×8（W*H=256）。
  - `jitter=0` → 只巡 24 格（固定斜線）；開返 jitter=4 → 64/64 格。
  - 8×8→16×16→8×8 動態改尺寸（centre reset）；`ball_speed` 動態改 interval 唔 reset；
    0／99 clamp 做 1／8；brightness 255 全光／85 最大 channel 85／0 全黑／300 clamp 255；
    t 過 32-bit µs wrap。
- 真機（Matrix 64 px；2026-12-22 起 default `ESP32-S3-Matrix` project 嘅 **release** 映像已包 NCE／NCM／WAMR）：
  mode `dvd8`（id72）、registry `["dvd8"]`、`dvd_effects.nce`＋`dvd8.json`（brightness=85）；
  **upload 完 reboot** → 0xF06B slice [0,64) 逐張讀：見 status §7.915。
- ⚠ NCE 檔案要一次過放好再 reboot；熱 upload/reload 搶佔會 8×超支錯殺 effect（見 §7.913）。
