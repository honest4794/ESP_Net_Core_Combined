# 用字：效果（Effect）／數值產生器（Value generator）

> **狀態：2026-12-21 用家定案（取代 2026-12-03 的 value-stream effect 分類）。**
> **效果只有一個分類**；所有效果最終都輸出一個 **buffer**（一串值／bytes），由配對層
> 依 `write` 解釋。以前所講「值流效果（value-stream effect）」**唔再係一個 effect 類型**；
> JSON 定義或者 `.nce` 只係 effect 的**內部實作標籤（source／kind metadata）**。
>
> 相關：[effect-program-schema.md](effect-program-schema.md)、
> [effect-catalog-params.md](effect-catalog-params.md)、
> [behavior-taxonomy.md](behavior-taxonomy.md) §3。

---

## 1. 一句話

- **效果（Effect）**：最終輸出者。每幀被 tick；擁有輸出、生命週期、參數；
  可以被 mode 選中。**所有 effect 的輸出都是 buffer**（一串值；例如 12-bit 值或
  `.nce` 的 0–255 bytes）。配對層用 map 的 `write` 決定 buffer 點解讀。
- **數值產生器（Value generator）**：純函數。輸入（相位、參數、種子…）→
  **一個 12-bit 值**；冇緩衝、冇生命週期、唔會被 mode 直接選中。佢**唔係**效果。
  例如 `math_now`、`tri_now`、`square_wave_now`、`pulse_wave`、`pulse`。

`math_now`／`tri_now` 係數值產生器，**唔係**效果；`rainbow_effects.nce` 係效果，
`breathe`／`tri_demo`（effects.json entries）亦係效果。唔好再叫佢哋做
「值流效果」——佢哋都只係 **effect**。

## 2. 結構（一個分類＋內部實作標籤）

```
效果 Effect（唯一對外分類，輸出一律係 buffer）
├─ 內部實作／交付標籤（metadata，唔係分類）
│    ├─ json        effects.json / *.json 內的 program 定義
│    │                 └─ Program = 一串 Segment
│    │                      └─ Segment = 一個 Value generator ＋ end_Time
│    │                           └─ f(相位, 參數, 種子) → 一個 12-bit 值
│    ├─ nce         .nce module（WASM；OUT region buffer）
│    └─ builtin_c   舊 nc_px_engine C descriptor（legacy unwired）
└─ 全部效果交由配對層（map group／range／write）消費
```

`kind: "json"`／`kind: "nce"`（catalog）同 `source: "builtin_c"`（registry）只係
**內部實作標籤**，畀診斷／loader／UI debug 用；唔係用戶要記住或選擇的 effect 類型。

## 3. 用字表（以後照這個講）

| 中文 | English | 定義 | 例子 | 唔好叫 |
|---|---|---|---|---|
| **效果** | effect | 最終輸出者；有 tick／params／生命週期；輸出一律係 buffer | `rainbow_effects.nce`、`breathe`、`tri_demo` | 產生器、program |
| **實作標籤** | implementation tag | 內部 metadata（`kind`／`source`）；唔係分類 | `json`、`nce`、`builtin_c` | 效果類型 |
| **產生器程序** | program | **JSON effect 實作**的內部：一串段落 | `"program":[...]` | 效果 |
| **段落** | segment | program 的一項（產生器＋`end_Time`） | `{"type":"tri_now",…}` | 效果、step |
| **數值產生器** | value generator | 純函數：輸入 → 一個值 | `math_now`、`tri_now`、`noise`、`lut` | 效果、波形函數 |
| **波形** | wave | 數值產生器的一個子類（週期性） | sin／tri／square／pulse | 數值產生器（統稱） |
| **產生器參數** | generator params | 產生器自己的欄位 | `F`、`l_max`、`l_lim`、`phi`、`pulse`、`seed` | 效果參數 |
| **效果參數** | effect params | 效果自己的輸入 | `speed`、`hue`、`pixel_n`、`spacing`、… | program 欄位 |
| **緩衝** | buffer | 效果的一串輸出值／bytes；由配對層解讀 | JSON effect 的 value 序列、`.nce` OUT region | 另一種效果類型 |

- **播放參數**（`speed`／`spacing`／`offset`／`reverse`）係**效果參數**（JSON effect
  可以寫喺 effect 定義；`.nce` 由 module 讀 param slot）；唔係產生器參數。
- **`l_max`／`l_lim` 係產生器參數**，唔係效果參數：同一個 JSON effect 每一段可以唔同。
- **`.nce` 兩種身份**（效果／產生器）怎樣標記、怎樣被引用，見
  [nce-plugin-kinds.md](nce-plugin-kinds.md)。

## 4. 對應到現有 code

| code | 屬於 |
|---|---|
| `nc_px_asset_t`（所有 kind） | 效果 asset（runtime `effects` 表的一項） |
| `nc_px_asset_t` ＋ `program`（kind=json） | 效果的 JSON 內部實作（**唔係另一類 effect**） |
| `nc_px_seg_t` ＋ `nc_px_engine_program_*` | 段落／數值產生器（JSON 內部） |
| `nc_effect_*`（`pixel_effects`） | `builtin_c` 舊 engine descriptor（legacy unwired） |
| `nc_mod_*` ＋ `.nce` OUT region | 效果的 `.nce` 內部實作 |
| `mode map[].effect` | 引用「效果」名（唔分 JSON／`.nce`） |
| `speed`／`spacing`／`offset`／`reverse`／`pixel_n` | 效果參數（JSON 定義或 `.nce` module params） |
| `F`／`l_max`／`l_lim`／`phi`／`end_Time`／`pulse` | 數值產生器參數（只存在於 JSON program 內部） |
| `output` field | **已移除**：唔再用 `value_stream`／`buffer` 做 effect 分類 |

## 5. 對設計／文件的影響

1. **只有一種 effect**；所有 effect output 都係 buffer。不要新增「value-stream effect」
   作為獨立類型或 UI 分類。
2. `effects.json` 的 `program`、`tri_now` 等只係 JSON effect 的內部實作細節；
   catalog 列出 effect 的 params；program／generator 當唯讀內部資料。
3. Registry／WebMaster UI 不再顯示 `output: value_stream`／`output: buffer`；
   `kind`／`source` 只係細字實作 tag。
4. 講 `math_now` 要講「數值產生器」；講 `.nce`／JSON entry 才叫「效果」。
5. 舊文件／status（2026-12-21 之前）提到「值流效果」只係舊稱，閱讀時當作
   「`kind=json` 的 effect」。
