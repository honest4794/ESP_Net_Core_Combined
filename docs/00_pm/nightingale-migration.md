# 夜鶯 RGB 與 StoryMode 移植計劃

2026-12-26 · 目標 ESP_Net_Core_Combined dev_honest（基線 c022cf9f），來源 20261126_Nightingale dev_1213_Nightingale_Vios3（ea35e84e0 工作樹）。已批准執行完整移植，今次略過 MP4 預覽。以下未勾項目尚未移植或驗收。

## 交付目標

- [ ] 完整移植全部效果、變體及 StoryMode，逐項通過主機、原版比對及真機驗收。不得以註冊鍵、試播、編譯成功或主機幀數代替實機驗收。
- [x] 新增演出幀號驅動的 NCE，WebMaster 可下載試播包。原生 12-bit 呼吸保留。跨板 15 個鍵各有部分支援，ColorPicker 237 個鍵均有試播。
- [ ] 210 個 RGB／WLED 已執行各自的核心，1,826 個專用欄位已確認分派器讀取，仍須逐一核對畫面。20 個 VU 仍須接入實機音訊。另須補齊已接通項目的參數、其餘來源鍵、疊層、所有輸出及轉場。

- [x] 將 31 份來源演出展開為 381 份逐板時間表，含 4,366 條軌道、6,783 個片段。保留圖層、階段、轉場、時間視窗及馬達提示。WebMaster 可下載 `/api/story/roles`。壓縮檔的 `index.json` 列出 247 份未綁接線的角色及 4 份超界角色。獨立版不借用 Master 接線。只有 `pixel_exports` 內指定演出可交給裝置。
- [ ] 補齊 S7–S20 及獨立版接線，核對 `master/servo/storyMode_0_v3` S3–S6 燈數。完成非 RGB、馬達、全局淡出和轉場後再驗收整套演出。

## 現有程式入口

| 要改嘅功能 | 先睇呢度 |
|---|---|
| JSON 段名、F、phi | [nc_px_asset.c](../../firmware/components/sw/pixel/asset/nc_px_asset.c) |
| 三角波、正弦及段落時間 | [nc_px_engine_program_value](../../firmware/components/sw/pixel/engine/nc_px_engine_program.c) 及 [WebMaster 波形](../../web_tools/webmaster/static/js/95-wave.js) |
| 12-bit 值流、抖動配對 | [effect](../../firmware/components/tasks/pixel_effect_task/nc_px_effect_task.c)、[paint](../../firmware/components/tasks/pixel_paint_task/nc_px_paint_task.c)、[layout](../../firmware/components/sw/pixel/asset/nc_px_layout.c) |
| 模式管理、編碼、送燈 | [nc_px_content.c](../../firmware/components/tasks/render_task/nc_px_content.c)、[encode](../../firmware/components/tasks/pixel_encode_task/nc_px_encode_task.c)、[render](../../firmware/components/tasks/render_task/nc_render_task.c) |
| 指令路由及檔案操作 | [nc4_router.c](../../firmware/components/sys/nc4/nc4_router.c)、[nc4_file.py](../../tools/nc4_file.py) |

## 規劃與三角波

- [x] 比對來源、近期演出與本庫 [program 格式](../03_notes/effect-program-schema.md)。用現有七個 generator 之一 tri_now，保留既有相位和整數 F。每段 0.5 周寫 F=5，phi=3072 線性升、1024 線性降，F=10 行一周。F 唔係 Hz。兩段各 50 格、step=1、speed=1、50 fps 即兩秒一周。
- [x] 提供可直接用嘅 JSON、驗證升降同循環、移走多餘正弦查表。
- [x] 合併 Nightingale AGENTS 主要規則、.agents、製作標準與量測依據。今次用 chinese-simple-replies、fastled-project-guide、project-automation-rules、fastled-cross-repo-delivery。ai-teacher、git-pr、house-storymode-design 只移植，今次無教學、PR 或房屋演出。
- [x] 跑全套 host、值流壓測、夜鶯 P01–P08。實機驗收獨立記錄。

## 執行進度

- [x] 以 Nightingale `ea35e84e0` 重新點算 [ColorPicker 237 項及 Cross 15 項](nightingale-effects.csv)。清單列出註冊鍵及目前落點，未涵蓋未註冊函式及全部變體。
- [x] 將 [三色呼吸](../../example/nightingale/usb_breath_tricolor.json) 編譯成兩份原生 /pixel。主機用 C parser、layout、四子幀逐格測試 60 秒，核對兩板交界、四方向、分組淡出及調色。板間共用時基仍待實測。
- [x] WebMaster 波形頁可選色、匯出分板 ZIP。NC4 模擬兩個 CID，驗證檔案讀回及第二板中斷時復原第一板。未驗真橋、限流及斷電。
- [x] 舊 Master 完成一輪 T01，見[逐組數據](../02_guides/nightingale-nc4.md#本輪量測)。新韌體實機驗收仍未開始。
- [x] 建立 [SuperMini 單燈測試專案](../../ports/project/S3/ESP32-S3-supermini-Net_Core_Combined/README.md)，已編譯。
- [x] SuperMini 已燒錄，逐檔讀回、切換兩個模式，修正四子幀節拍。[實測紀錄](status/page-10.md#7-931)。
- [x] [演出資料庫](../../example/nightingale/library/index.json) 收錄 20 份 Master LED、4 份伺服及 7 份獨立演出，合共 6,783 段。保留 11 幕正常順序、段間休息及來源摘要。這批檔案供轉換，不能直接上板。
- [x] [雙板六幕試播](../../example/nightingale/rgb1_probe/show.json) 核對 S2 及 S3 的 RGB1 基礎軌，主機逐板比較 17,750 幀及每幀四個子幀。
- [ ] 補齊其餘效果、變體、通道、疊層、增益、包絡、馬達及狀態轉換，再逐幕與原版比對。
- [ ] 逐秒核對完整幀、循環邊界、GPIO48 光度及 USB 至光電終點。未通過 50 fps 及延遲驗收。

### 如何試用

WebMaster → 波形 → StoryMode 設定器與選色器。選演出及各板 JSON，修改具名效果顏色後，下載演出或匯出 ZIP。ZIP 內每個 slave 目錄都有 effects、map、mode 及 registry。亦可在 repo 根目錄執行以下指令，輸出目錄須未存在。

```sh
python3 tools/story_cross.py example/nightingale/usb_breath_tricolor.json "$CONFIG_DIR" "$OUTPUT"
python3 web_tools/webmaster/story_usb.py "$PORT" "1=$CID1" "2=$CID2" --show "$OUTPUT"
```

`CONFIG_DIR` 內要有 slave1.json、slave2.json。第二行預設只查 NC4 狀態及差異。CID 用實際四位十六進位值。舊 MC/1 Master 未確認可轉發此協議。上板前先核對[部署限制](../02_guides/nightingale-nc4.md#部署限制)。

| 已接通的來源鍵 | 現階段範圍 |
|---|---|
| RGB On (current color)、RGB Off、RGB Smooth Sine Breath | 靜態 RGB、明確熄燈及正弦。正弦週期需可用整數 F 表示。 |
| RGB SpecificColorPattern | 分組支援 solid_on、off、long_turn_on、blink_twice。 |
| cross.activation_comet、cross.white_swipe_comet、cross.seq_on_v3 | 啟動彗星、白光掃過及冰藍擴散。沿用虛擬路徑及各板入場時間。 |
| cross.organic_core_pulse、cross.organic_energy_veins、cross.organic_layered | 核心脈衝及無色盤的能量脈絡子集，未涵蓋完整合成。 |
| cross.breath_swipe_v3 | 單點白色或指定顏色彗星、無色盤、速度 255、四方向、每板一條虛擬支線，可有多路 RGB。 |
| cross.all_fade_in、cross.all_fade_between、cross.seq_on、cross.seq_fade_out、cross.seq_swipe_out | 分組及毫秒延遲，掃走支援正反向。仍需逐項對照原版及驗收實機。 |

編譯器接受嚴格 JSON、LED schema 2、連續片段、show 時鐘及 onEnd=off。支援多幕串接及幕間休息。演出時長要對齊 20 ms，片段邊界向上取整到第一個到達嘅視覺幀。registry 關閉自動播放，結尾 stop。原版 985,500 ms 循環只保留排程資料。

### 重建六幕試播

WebMaster 選取 `example/nightingale/rgb1_probe/` 內的 show.json、slave2.json 及 slave3.json。試播依次抽取 develop、awakening_3、activation、core_pulse、storyMode_2 及 storyMode_0_v1 的 RGB1 基礎軌。S2 接 70 粒，S3 接 44 粒。不可直接用於單燈 SuperMini。

```sh
python3 tools/story_probe.py example/nightingale/library artifacts/rgb1_new
```

重新匯入時只可使用可信任的來源，因為工具會執行來源的 story_authoring.py。預設讀取來源 touch_lcd_controller/.pio/mon_catalog/native_catalog.json，也可用 --catalog 指定。

```sh
python3 -B tools/story_library.py "../../Gundam Project/20261126_Nightingale" artifacts/nightingale_new
```

## NCE 試播與驗證

由 WebMaster 波形頁下載「夜鶯 NCE 試播包」，或執行下列指令。每包只載入一個模組。這批檔案只測指定段落和接線。單燈 SuperMini 不適用。

| 包名 | 模組與輸出 | 已驗範圍 |
|---|---|---|
| highlight | highlight_effects.nce，S1–S6 RGB1 | v1、v2 的定量閃光、分段亮起、v1 白光掃過。全域抽選計入 946 個 RGB 位置及第二段 174／175 個額外位置，未驅動 PCA。亮度上限沿用各板 60，未合成 phase 的全局亮度。 |
| colour | colour_effects.nce，S1–S6 RGB1 | variant 1–5 依次為動態漸層色盤、V2、全帶動態色盤、全帶彩虹及漸層彩虹。採 dev 的 16 色及來源預覽六段 HSV，未對拍 FastLED 硬件色相。 |
| charge | charge_effects.nce，S2–S6 | 20 秒蓄能的八條 RGB 軌。S3 RGB1、7、9，S4 RGB1、9，其餘 RGB1。未串接後段。 |
| plasma | plasma_effects.nce，S1、3、4、5、6 RGB1 | 75.3 秒閃電段，五組變奏，固定共用種子 0。獨立從 0 ms 開始，未接入 90 秒演出時鐘。 |
| matrix | matrix_effects.nce，獨立 8×8 | 熄燈、動態雨、圓環、蜂巢、對角、波浪、掃線。預設直排，zigzag=1 為蛇形。雨滴用可重播亂數。未接入多板上載。 |
| vu | vu_effects.nce，獨立 64 燈 | pattern 0–19。level 0–4095 為指定強度，4096 為循環三角波測試訊號。每款試播 500 幀，未接入咪高峰或多板上載。 |
| fx_1 至 fx_237 | catalog_effects.nce、matrix_effects.nce 或 vu_effects.nce | 每包一款。64 燈。選取原 ID，非顯示次序。210 款 RGB／WLED 可調整 speed、brightness、intensity、direction、palette、red、gb、width，按模式最多八欄，包含 pixel_n 與 pattern。gb = 綠 × 256 + 藍，palette 0–2 為彩虹、熱度、森林。 |
| develop_rgb | 原生波形，S1–S6 | 每板 1,600 幀，保留起播延遲、亮度與閃燈覆蓋。只含 RGB。 |
| standalone_demo | catalog_effects.nce，S1 RGB1 | 三個 10 秒時窗。按 S1 的 189 粒接線轉換，選用 Chase Rainbow、BPM、Pride 2015。由演出開始計時，與板上 uptime 有別。 |

```sh
python3 tools/ncm_build.py highlight_effects colour_effects charge_effects plasma_effects matrix_effects vu_effects
python3 modules/effects/catalog_effects/build.py "../../Gundam Project/20261126_Nightingale"
python3 tools/story_nce.py fx_30 artifacts/rain.zip
python3 tools/story_nce.py fx_2 artifacts/chase.zip --specific example/nightingale/chase.json
python3 tools/story_roles.py artifacts/nightingale_roles.zip
python3 tools/story_nce.py develop_rgb artifacts/develop_rgb.zip
python3 tools/story_nce.py standalone_demo artifacts/s1_demo.zip
python3 tools/story_nce.py charge artifacts/charge-new.zip
bash tools/hosttest/run_all.sh
```

編譯產物在 modules/out。試播及測試用 example/nightingale 內已核對的同名 .nce。修改 C 後重建及核對範例，再做原版比對。工具以 ZIP 內各檔內容與本庫版本逐一比對，阻止未核對的模組上板。

專用參數用 `--specific` 指定一份 JSON 物件，欄名和範圍見 [catalog.json](../../example/nightingale/library/catalog.json) 的 specific。需要 Node.js。匯出器只改內建 NCE 設定區和 CRC，離線試跑 400 幀才寫檔。每包綁定一個效果 ID。重新配色要再匯出。111 的 stepDelayMs 和 machineGunSpeed 二選一，131 的 bpm 上限 255。原函式有機會忽略時間或顏色，例如彈跳球有色盤時優先用色盤。自訂包仍需手動核對，USB 工具不接受任意修改的 NCE。

離線測試以 64 燈、210 款各 1,500 幀，比對原版與新版。節奏效果按速度上下限建立累加表，每幀直接取值。30 款節奏效果 CPU 中位耗時由 199.6 µs 降至 38.5 µs。WAMR 連續運算兩輪各 315,000 幀，全數低於 20 ms，最長分別為 19.515 和 16.175 ms，兩輪輸出均與改動前完全相同。詳見 [測試紀錄](status/page-10.md#7-938)。

固定 50 fps 另跑 63 秒，210 款各 15 幀。直接喚醒及分段喚醒各有 4、3 幀超時。改用 macOS 週期排程，從預定出幀時間到 NCE 完成，3,150 幀零超時，最長 3.303 ms。只有累加表優化寫入 NCE。週期排程只用於離線測量，實機全程延遲仍待驗收。

首四包、develop_rgb 及 standalone_demo 支援 `web_tools/webmaster/story_usb.py` 的 `--show` 直接讀 ZIP。依上文填實際 SID=CID，須列齊該包參與板。先唯讀核對，停播後才可配合 `--apply-backup` 指定新備份目錄寫入。每板需支援 WAMR 及 `ncm.show_frame=1`，並核對沒有衝突的舊模式或模組。完成後重啟，讀回狀態再起播。舊映像不支援演出時基，更換韌體前須備份裝置資料。

ABI v2 的可選 IN region `0xFFFD` 為 4 bytes，從 1 開始的視覺幀，0 表示未提供。只在有可寫輸出槽時渲染，普通 NCE 繼續原有背景節拍。模式最多 8 個參數。NCE 目前輸出 8-bit，再按原有信箱規則左移 4 位。需要低亮細分時用原生 12-bit JSON 路徑。詳見[驗證紀錄](status/page-10.md#7-935)。

## 完整燈效驗收

**必須支援 Nightingale 全部燈效函式，包括所有 Cross Effects。** 使用頻率只決定移植次序。下列項目未完成前，唔可以宣稱已完整移植。

- [ ] 由來源 firmware/shared/src/patterns、相關 lib、註冊表、schema 及 StoryMode 呼叫交叉核對完整清單。包括單板、跨板、未被當前 playlist 引用及未註冊但可呼叫嘅燈效。記低來源版本及每個函式、變體、別名同新實作嘅對應。來源更新時重查差異。
- [ ] 每項記錄原參數、預設值、色盤、方向、時序、輸出、原生 JSON／.nce 落點及測試結果。用相同輸入對照逐幀行為，保留原演出意圖及本庫 12-bit 低亮精度。核對適用嘅 StoryMode、ColorPicker、Configurator、USB 寫入及讀回。缺項、靜默替代、只得選單或未驗證都要列為未完成。
- [ ] 逐個 Cross 效果按[跨板效果](#跨板效果)驗證多板輸出，覆蓋適用嘅分支、反向、跨段接力、同步、固定數量及隨機狀態。實機按[壓測及硬性門檻](#壓測及硬性門檻)驗收。

### Cross Effects 來源清單

[夜鶯 928fa833f 註冊表](https://github.com/Zion-Gundam-Light-Team/fastLED/blob/928fa833fcc98dfb144277f0e051c7d545946aaf/firmware/shared/src/patterns/patterns_cross_effects.cpp#L4242-L4248) 有 15 個 key。先前只計 StoryMode JSON 引用嘅 13 個，漏咗 organic_energy_veins 同 organic_layered。以下逐項驗過先勾。

- [ ] `cross.activation_comet`
- [ ] `cross.breath_swipe_v3`
- [ ] `cross.seq_on_v3`
- [ ] `cross.white_swipe_comet`
- [ ] `cross.storing_energy`
- [ ] `cross.lightning_plasma`
- [ ] `cross.all_fade_in`
- [ ] `cross.all_fade_between`
- [ ] `cross.seq_on`
- [ ] `cross.seq_fade_out`
- [ ] `cross.seq_swipe_out`
- [ ] `cross.fixed_count_flash`
- [ ] `cross.organic_energy_veins`
- [ ] `cross.organic_core_pulse`
- [ ] `cross.organic_layered`

## 先移植邊啲效果

按每個 config/master.json 的 story.led 逐項找 firmware/shared/src/storymode/storyMode_*.json，忽略行註解，每幕相同 RGB key 只計一次。三份清單各 13 項（包括 test），共用素材多，數字代表檔案有定義，唔代表實機播放次數。

| RGB key | Desert 44779b24e | Nightingale 928fa833f | Artifact U5 96b35801f |
|---|---:|---:|---:|
| Off |12|12|12|
| SpecificColorPattern |11|11|11|
| On (current color) |12|10|10|
| Gundam Eye Wake |10|10|10|
| Footplate V2 |7|10|10|
| Turbine V3 |9|9|9|
| Tunnel Fire |8|8|8|
| GN Drive Normal |7|7|7|

另查 20261207 FauxPainting Desert（d6bcda8c5）的 rgbBreath_swipe_palette、v2，同 HiNu（1473e2240）的 RGBBreathSwipePaletteV3Cross、randomFlashFixedCountCross。建議首批先做純色、明確熄燈、線性與正弦呼吸、色盤掃光、眼睛啟動及 SpecificColorPattern，方便逐幀對色。第二批做推進器、渦輪、火焰、GN Drive、隨機閃光。先核對實際 track 引用及參數，再決定共用模組。Normal／Repair 各自保存，唔套用 PGU 分組。

## 跨板效果

目前 [mode_request](../../firmware/components/tasks/render_task/nc_px_content.c) 收到 MODE_SET 後按本機時間加 start_delay_ms 排隊。[值流](../../firmware/components/tasks/pixel_effect_task/nc_px_effect_task.c) 有本地 step、offset、spacing、reverse。[0x3104](../01_protocol/commands.md) 的 elapsed_ms 由步數計，唔係共用時鐘。[分板工具](../../tools/story_cross.py)已可離線解析上表六個跨板鍵嘅部分參數。

- [ ] **設定器分板**。讀來源 config/project.json 的 crossGroups，再解析 [storyMode_2.json](https://github.com/Zion-Gundam-Light-Team/fastLED/blob/928fa833fcc98dfb144277f0e051c7d545946aaf/firmware/shared/src/storymode/storyMode_2.json#L1098) 的 effect ref、逐段 params 覆寫、track 起點及 clip 時鐘。跟 [patterns_cross_effects.cpp](https://github.com/Zion-Gundam-Light-Team/fastLED/blob/928fa833fcc98dfb144277f0e051c7d545946aaf/firmware/shared/src/patterns/patterns_cross_effects.cpp#L5423) 展開 slaveMasks，Slave N 對應 1 << (N−1)，再由接線表對應 CID 及本地輸出。唔用 CID 當 bit 編號。驗證名單、陣列長度、燈數與方向，缺對映就報錯。
- [ ] **每板只算自己嘅燈**。共用效果版本、全局路徑長度、演出起點及必要嘅隨機種子。各板保存所屬虛擬區間同實體 map，保留平行分支及一板多輸出。等距週期波可將虛擬起點乘 spacing 加入 offset 再按週期取餘。非等距、分叉彗星及全局固定數量閃光要依來源規則另作 .nce 或預算事件表，核實 ABI。唔逐幀經 RS485 傳 RGB。
- [ ] **Master 對時**。上載後逐 CID 核對共同演出版本及各板資產摘要，預載完成才廣播 0x3105。廣播無 ACK，另做單播確認。驗證時鐘漂移、丟幀、遲加入及重新同步。當前相對延遲只對齊起播，持續同步方式待實測。
- [ ] **對照案例**。冰藍中心擴散嘅 Slave 3 RGB1 在 show 16500 ms 啟動，虛擬起點 0、長度 100、實接 44 粒。Slave 2 RGB1 在 18000 ms 啟動，clip 覆寫加入 mask 2，起點 36、長度 70。下一段同一雙翼起點改為 120。對照原版逐幀驗證入場、交界、回彈及末幀。量同步偏差先扣除設計指定嘅時間差。

## 移植次序與驗收

- [ ] **接線及資料**。讀 config/project.json、master.json、slave<N>.json 及接線表，逐板核對 CID、RGB slot、段方向、色序、亮度及電流上限。例 S1 RGB1 有 189 粒、GBR、brightness 60、3000 mA。腳位歸 hardware，LED bus 歸 driver，部位歸 pixel/map。分開 standalone 和 Master 投影，拒絕未知 key、越界或遺漏 PCA／GPIO／motor，列出未支援項先阻止部署。
- [ ] **原生 RGB**。以 config/validation/storyMode_usb_breath_tricolor.json 做首個對照。用 nc_px_engine_program_value 的 12-bit 值流，亮度及 envelope 用寬整數合成，保留低位至 paint 抖動，直接寫環。避開 CRGB、8-bit 中間值及另有 gamma 的舊畫布路徑。用低亮漸變比較原值、子幀平均、燈具光度及停階長度，分辨量化、gamma、掉幀影響。唔全域改 gamma。
- [ ] **資產**。依 example/matrix-dvd8/pixel 組 effects、map、modes、registry.json。已有 generator 的新組合只傳 JSON。新算法用 modules/effects 下的 .nce，經 tools/ncm_build.py 打包，核對 manifest、ABI、值數與記憶體。獨立任務先驗證 .nct 的 host API、tasks.json level／affinity、超時及停用，無需要就沿用 render_task 管模式。唔另開逐幀 scheduler。
- [ ] **演出**。由 develop、awakening_3、core_pulse 做兩板 fixture，後者另作測試。解析來源註解及 duration 表達式，按 stable key 保留次序、群組延遲、淡入淡出、restAfter、30 秒休息政策及停止條件，test 的 0 時長獨立核實。累計毫秒邊界轉 20 ms 格，避免逐段捨入漂移。顯式 Off 先熄燈。預建下一幕，Master 廣播共同起點，Slave 本地算幀，核對 mode/step/gen、首尾、重播、離線重入及 timer。
- [ ] **Master USB**。對照 tools/configurator/device.py 的 MC/1、tools/colorpicker/ui/lcrpc.js，逐命令映射 NC4，先驗證兩端幀長、CRC、位址及轉寄能力。識別 Master 和在線 CID，逐板備份、預檢空間、FAT ownership、分塊確認 offset、校驗讀回。busy 有界重試，斷線保留舊版。模組及內容先寫、registry 最後，重啟後讀回版本、status tasks/ncm，失敗復原整套。NC4 FILE 用 /pixel/effects、/tasks，毋須 /data 前綴。Firmware OTA 另測，換版會清資料。
- [ ] **Configurator、ColorPicker、診斷**。沿用 WebMaster，設定器由 schema 匯入及驗證接線、投影、playlist，顯示差異先寫。控制器按 registry 提供色盤、速度、亮度、參數，USB/Web 同一請求與 applied 讀回，驗 preset 儲存及 playlist 恢復。診斷逐 CID 分開 configured、online、ack、實際播放，列 CRC、逾時、queue、記憶體、重啟原因。逐路試色限流，退出還原。量測指令限 tests 映像。涉及 FastLED 客戶端時再核對 catalog、schema、renderer、生成檔及 Pages。

## 壓測及硬性門檻

- [x] 優化 30 款節奏效果。將 45,000 幀舊版 RGB 摘要加入主機回歸測試，並檢查全部 210 款 NCE 連續運算時間。

- [ ] 先讀 [三板驗收](acceptance-3board-2026-12-01.md)、[FPS](../02_guides/fps-stability.md)、[測試](../02_guides/testing.md) 及[來源紀錄](../02_guides/nightingale-nc4.md)。舊 accept3.py 已移除。記 tenv stamp、映像 SHA、板 MAC、線長、負載及線速。同板同映像每組三輪。
- [ ] 重現 8 月 RS485 三板，Master → S1 → S2，115200 8N1 半雙工、硬件 RTS。另跑 12 月 AO3400 單線反相 TX，唔混合結果。對照 T01，S1、S2、交替各 100／1000／10000 次 MODE_GET，零壞幀及逾時。再做 T03 停播、T04 查詢、T09、C06、T05 同步 100 次及停播。T 指令屬來源 Master，NC4 要按機能對映。另量正常演出、監測、上下載預檢、斷線恢復及一小時連播，唔用暫停排程的測試當演出證明。
- [ ] **50 fps 且每筆總延遲 <20,000 µs**。同一時基擷取 USB 立即命令起點、UART、兩板 LED DATA 及光電訊號，以最遲一板可見變化作終點，包含排隊、傳輸、計算、編碼及 latch。掃遍整個幀期，另量預排 cue 到實際輸出及雙板偏差（100 次 ≤5 ms），分開報檔案 RTT。記 min／median／p95／p99／max，任何超限或漏樣都唔通過。用 fps_trace.py、fps_longrun.py 及實際完成幀序號查每秒 50 個視覺幀，唔計重送及抖動子幀，零漏幀，核對 checksum、bus_ok、starved、overrun。
- [ ] 若超限，先分段定位。只等下次 20 ms tick 已可能耗盡預算，立即命令要驗事件喚醒及最早安全提交。削減輪詢、預編譯、重用值流、預建 layout，線路瓶頸再試並行 lane。每改一項重跑同組，唔降 fps 或放寬門檻。
