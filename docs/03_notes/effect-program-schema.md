# 效果 program 的欄位表（JSON 效果，schema v1）

> **狀態：現況整理＋擴展建議（2026-12-03）。** 用家問：`type / F / l_max / l_lim / phi /
> end_Time / pulse` 係固定嘅，仲有冇需要加？定係先整合一張「有機會出現」的表？
>
> 權威程式碼：`nc_px_asset.c`（parser）、`nc_px_engine_program.c`（compile／value）、
> `nc_px_asset.h`（struct）。數值域 12-bit（0..4095）＝ MP 沿用；熱路徑已 compile，
> 唔再逐幀 parse。

---

## 1. 效果物件（`effects.json` 一個 entry）

| key | 型別 | 範圍 | 預設 | 必要 | 意思 |
|---|---|---|---|---|---|
| `name` | string | ≤ 23 字 | — | ✅ | 資產名；mode 的 `effect` 用呢個引用 |
| `pixel_n` | u16 | 1..65535 | 0 → 當 1 | ⚠ | 一條值流幾多個值（每顆燈一個） |
| `program` | array | 1..N 段 | — | ✅ | 段落（每段一個數值產生器，見 §2） |
| `step` | u16 | 0..65535 | 0 | | **時間軸**：每幀相位前進幾格 |
| `spacing` | u16 | 0..65535 | 0 | | **空間軸**：相鄰兩顆燈的相位差 |
| `offset` | u16 | 0..65535 | 0 | | 起始相位 |
| `speed` | u16 | 1..65535 | 1 | | 幾多幀行一步（相位 = `(t/speed)*step + offset`） |
| `reverse` | bool | — | false | | 反轉空間次序 |

- `id`、`version`、`_comment` 等**未知 key 一律靜靜跳過**（parser 的 `skip`）——
  方便加註解，但打錯字（例如 `lmax`）亦會靜靜當冇，**冇 W log**（見 §5）。
- `effects.json` 根可以係 `{"version":1,"effects":[...]}`；單一效果檔可以係
  一個 object（檔名 = 效果名，`name` 可覆寫）。
- `pixel_n` 只係「值流長度」提示；layout 用 `pixel_hint ? pixel_hint : 1`。

## 2. program 段（`program[]` 一個 entry）

| key | 型別 | 範圍 | 預設 | 邊個 type 用 | 意思 |
|---|---|---|---|---|---|
| `type` | string | 內建段名 | — | 全部 | **數值產生器名稱**：`math_now`… 或 `.nce` generator 名；未知 → 整個資產拒絕 |
| `F`（別名 `f`） | u16 | 0..65535 | 0 | math／tri／square／pulse_wave／pulse | 週期波每段 F/10 周，pulse 另見 gap |
| `l_max` | u16 | 0..4095 | 0 | 全部（starter 除外） | 上限（12-bit） |
| `l_lim` | u16 | 0..4095 | 0 | 全部（starter 除外） | 下限／offset；`l_range = l_max − l_lim` |
| `phi` | u16 | 0..4095 | 0 | math／tri／square／pulse_wave／pulse | 相位偏移（compile 時 `phi << 4` → 16-bit） |
| `end_Time` | u16 | 1..65535，**嚴格遞增** | — | 全部 | **絕對結束幀**；波長 = 最後一段的 `end_Time` |
| `pulse` | u16 | 0..4095 | 2047 | pulse_wave／pulse | ⚠ 語義 overload，見下 |

[三角波呼吸 JSON](../../example/triangle/tri_breath.json) 可喺 WebMaster 波形頁打開。每段半周寫整數 `F=5`（0.5 周），由谷底線性上升用 `phi=3072`，由峰值下降用 `phi=1024`。兩段各 50 格、每幀一步，50 fps 時完整頻率為 0.5 Hz。結束格唔包含在該段，下一段由峰值起步。Q12 相乘右移後滿幅峰值係 4094。上板需將效果加入目標 effects、由 mode 引用及 reboot。

**compile 後**（`nc_px_engine_program.c`）：

```
fs         = end_Time − 上一段 end_Time      // 這段幾幀
step_phase = (65536 × F) / 10 / fs           // 兩次整除，次序有意義
gap        = F ? fs / F : 1
width      = pulse % gap
phi4       = phi << 4
l_range    = l_max − l_lim
```

**每個 type 的值**（g = 這段內第幾幀）：

| type | 值 |
|---|---|
| `keep` | 常數 `l_range + l_lim`（= `l_max`；`l_max < l_lim` 時 = `l_lim`） |
| `starter` | 0（起始黑） |
| `math_now` | `sin(phi4 + step_phase×g)`（0..4095）× `l_range >> 12` ＋ `l_lim` |
| `tri_now` | 同 `math_now` 同 phase 的三角波：`ph=phi4+step_phase×g`；`u=(ph+16384)&0xFFFF`、`t=min(u,65535-u)`、`tri=min((t×4096)>>15,4095)`；`(tri×l_range)>>12 + l_lim`（0→mid，¼→max，½→mid，¾→min） |
| `square_wave_now` | `sin ≥ 2048` → `l_range`，否則 0（＋`l_lim`） |
| `pulse_wave` | `sin ≥ pulse` → `l_range`，否則 0（＋`l_lim`）；`pulse` 係**門檻**，唔係 duty |
| `pulse` | 以 `gap` 為週期、`width = pulse % gap` 的方波（`pulse` 係**寬度**） |

## 3. 內建段一覽

| type | 用途 | 需要 `F` | 需要 `pulse` | 備註 |
|---|---|---|---|---|
| `math_now` | 正弦（最常用） | ✅ | — | `F` 越大越快 |
| `tri_now` | 三角波（線性上升／下降） | ✅ | — | 同 `math_now` 同 phase；無 sin 表讀取 |
| `square_wave_now` | 方波（50% duty） | ✅ | — | 固定 2048 門檻 |
| `pulse_wave` | 可調門檻的脈衝 | ✅ | ✅（0..4095） | 改門檻 ≈ 改 duty，但唔係線性 |
| `pulse` | 稀疏脈衝（每 `gap` 幀一個） | ✅ | ✅（寬度） | `width = pulse % gap` |
| `starter` | 開頭黑幾幀 | — | — | 值 = 0 |
| `keep` | 保持上一段終值 | — | — | 值 = `l_max`（因為 range+lim） |

### 跨板分色段

`cross_breath`、`cross_fade` 都用 `spacing=0`、`pixel_n` 等於本路實體燈數，三個 program 分別寫 r、g、b。段起點係上一個 end_Time。空間段由 nc_px_aprog_vals 生成整條值流，不經純量波表。參考[轉換器](../../tools/story_cross.py)。

| 段 | 欄位 | 計算 |
|---|---|---|
| cross_breath | path_start、path_length、path_total、cycle_frames | 起點由 0 開始，長度及週期均須大於 0。支線終點不可超出總長。先掃光一周，再循環呼吸及彗星。 |
| cross_breath | direction、swipe、comet、l_lim、l_max | direction 預設 0。0 正向、1 反向、2 中心向外、3 兩側向內。其餘數值均為 12-bit。按來源向內次序，6 粒時依次為 0、4、1、3、2、2，保留重疊。 |
| cross_fade | delay_ms、fade_ms、edge、l_lim、l_max | 延遲後由起色 l_lim 線性變到終色 l_max，可遞減。fade_ms=0 即時切換。edge=0 同步、1 正向掃走、2 反向掃走，軟邊最多 4 粒。 |

### 3.1 `wave`：builtin_c wave 作 program segment（2026-12-21 prototype）

`program[].type = "wave"` 唔係數值產生器；佢係直接跑舊 builtin_c `render_wave()`
嘅 **RGB buffer segment**。欄位：

| 欄位 | 意思 | 預設 |
|---|---|---:|
| `gain` | 0..255 | 60 |
| `breath_ms` | 呼吸週期 ms | 4000 |
| `wave_ms` | 波浪週期 ms | 3000 |
| `time`（由 step／speed／offset 計） | 每段 local time 由 0 計 | — |
| `end_Time` | 絕對 frame；到界就換下一段（參數可以唔同 → 變奏） | 必要 |

- 效果 `pixel_n` 要等於 `px × 3`（64 px → 192）；pair 用 `write:"rgb"`，每個 px 取 3 個 value。
- `cached_vals` 依 active segment 呼叫 `nc_px_engine_find(NC_PX_EFF_WAVE)->render()`，
  將 8.8 RGB 轉 `>>4` 做 12-bit pool values。`reverse` 會反轉 px 次序。
- 需要 `nc_pixel_effects_register()` 先登記 builtin_c descriptors（2026-12-21 起由
  pixel_effect_task 開機 call）。

## 4. 驗證／失敗模式（現況）

| 情況 | 行為 |
|---|---|
| `end_Time` 唔嚴格遞增（含 0） | **整個資產拒絕**（W log；寧願唔畫都唔畫半截） |
| `type` 未知 | 整個資產拒絕（W log） |
| `pixel_n` 超出／缺 | 缺 = 當 1；超出 65535 = 資產拒絕 |
| `F`／`l_max` 等超出範圍 | `ok=false` → 資產拒絕 |
| 未知 key（`lmax`、`end_time`…） | **靜靜跳過**（同 `_comment` 一樣） |
| `program` 空 | 合法（但冇值 → 黑） |

## 5. 需要加嗎？先整合，再擴展

**結論：現有 7 個 segment key 夠用；唔好逐種波形加一個 type。**
真正值得加嘅係一個**通用數值產生器**（LUT），唔係一堆新欄位。
「波形」只係數值產生器的子類；以後 noise／random／constant／envelope 都係同一個 `type` 位。

### 5.1 提議（按優先）

| 候選 | 形態 | 解決什麼 | 今日可否表達 | 優先 |
|---|---|---|---|---|
| **`lut`** | 新 type `"lut"` ＋ `"lut":[12-bit × 2..64]`（循環、線性插值） | 三角／鋸齒／雜訊／任意曲線，一個 type 搞掂 | ❌ 要用多段 sin/square 拼，或者 `.nce` | ★高 |
| **`duty`** | `"duty":0..1000`（千分比） | square/pulse_wave 的 duty（唔再靠門檻） | 部分（門檻唔係線性 duty） | ★中 |
| **`env`** | `"fade_in"/"fade_out"` 幀數 | 段落淡入淡出（唔使另加 keep 段） | ❌ | 低 |
| **`blend`** | `"blend":0..1` | 兩段之間 crossfade | ❌ | 低 |
| **`loop`** | `"loop":n` | 段內重複 | 部分（`F`／`gap` 已可做脈衝） | 低 |
| **`schema`** | `"schema":1`（效果物件／檔頭） | 版本檢查、向前兼容 | ❌ | ★高（成本極低） |

- `lut` 係「一個 type 代替無限個 type」：以後想加三角波、鋸齒、自訂曲線，
  都係填 LUT，唔使改 firmware。
- `duty` 同 `pulse` 有重叠：如果做 `duty`，`pulse_wave` 的 `pulse` 可以退役
  （保留舊行為一個版本）。
- `schema` 只係一個數字，成本極低；將來改語義（例如 `duty`）可以明示拒絕舊版。

### 5.2 建議次序

1. **現在（文檔）**：凍結 §1／§2 做 **schema v1**，寫入本文件（已完成）。
2. **P1（低風險）**：`schema` 欄位（缺 = 1）＋未知 key 由靜靜跳過改成
   **W log（只警告，唔拒絕）**；`_comment`／`id`／`version` 唔警告。
3. **P2**：`lut` type（2..64 點、線性插值、循環）；`duty` 取代 `pulse_wave` 門檻。
4. **P3**：`env`／`blend`／`loop` —— 有真實 mode 需要才加。

### 5.3 唔建議

- 為每種波形加一個 type（tri_now／saw_now／noise_now…）：type 表會爆炸，
  firmware 每次加波形都要改 parser＋engine＋測試。
- 用「波形函數」做統稱：佢哋唔一定係波（noise／lut／constant 都係同一層），
  統稱用「數值產生器」，見 [effect-terms.md](effect-terms.md)。
- 加 `color`／`channel` 入 program：寫邊個通道係 mode 的 `write` 決定，唔關產生器事。
- 加 `fps`／`time` 入 program：效果係一格一格（§6，status §7.554）。
