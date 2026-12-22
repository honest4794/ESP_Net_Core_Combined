# pong8_effects — 8×8 單像素乒乓（NCE）

一粒像素喺 8×8（64 px）格入面斜向彈；**每一幀只有嗰一粒有顏色，其餘 63 格全黑**
（冇背景光）。每次撞到邊界就轉下一個顏色；8 色循環（紅→橙→黃→綠→青→藍→紫→粉）。
x−y 係奇數嘅斜線路徑，所以永遠唔會撞角（唔存在「一次撞兩邊要轉幾次色」嘅歧義）。

- 源碼：`pong8_effects.wat`（WAT）。
- 建置：`python3 tools/ncm_build.py pong8_effects` → `modules/out/pong8_effects.nce`。
- OUT region 0 = 64 px × 3 B = **192 B**，row-major `y*8+x`，RGB byte 直出。
- extras：`ball_speed` 1..8（預設 3）→ 每步間隔 `120000 / ball_speed` µs。
  每 tick 讀一次 params（`nc_init` 早過 host 寫 params；改參數即時生效）。
- 起始狀態：`(x,y)=(0,1)`、`vx=vy=1`、`color=0`（紅）。

## 對應 mode（`/data/pixel/modes/pong8.json`）

```json
{
  "version": 1, "id": 71, "name": "pong8", "index": 71,
  "play_loop": -1, "maxF": 0, "mapping": "matrix", "white": 0,
  "map": [{ "group": "matrix.full", "effect": "pong8_effects", "write": "rgb" }],
  "params": { "pong8_effects": { "pixel_n": 192, "ball_speed": 3 } }
}
```

## 點解係 1 px 波

要求係「只需要一個像素有顏色、其他黑色、每接觸邊界一次轉一次顏色」；所以冇拍、
冇中線、冇背景色，逐幀清空 OUT 再畫一點。`pixel_n=192`（= mailbox 192 B）令配對層
每個 px 取 3 個 value（`write:"rgb"`）→ R,G,B。

## 驗證

- 建置後 `.nce` 用 host WASM 模擬器（`pong8_sim.mjs`）行 `nc_declare → nc_bind →
  nc_init → nc_tick`：**16606 assertions PASS**。逐幀只 1 粒非黑、位置／顏色同
  獨立 reference model 一致；64 s 狀態返起點；`ball_speed` 動態改 interval 唔 reset；
  0／99 clamp 做 1／8；t 過 32-bit µs wrap 都照行。
- 真機（Matrix 64 px，**`--tests` 映像**——NCM／WAMR 只喺 `NC_ENABLE_TESTS` 才編，
  release 冇 NCE）：上傳 `pong8_effects.nce` + `pong8.json` + registry → reboot →
  `0xF06B` slice [0,64) 讀 8×8 全幀。**412 張 snapshot／19.95 s**：每張 exactly 1 粒
  非黑、其餘 63 粒 000000；覆蓋完整 32-step 週期（16 個位置、8 隻色）；
  410 個 transition 對照 model 撞邊次數（120 次）**0 colour mismatch**；
  50.0 fps（`0xF081` n=504、avg 20002 µs、sd 298、bad 0）；`status ncm` bad0 strikes0。
- ⚠ 實機：upload／reload 期間會搶佔 effect 任務；wall>16 ms 連續 8 次會令
  `pong8_effects` 被標 bad 停用（開機寬限只包頭 20 s）。**請一次過放好 `.nce`／
  mode／registry 再 reboot**，唔好喺 NCE live 時逐個 upload。詳見 status §7.913。
