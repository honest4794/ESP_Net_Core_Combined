# 夜鶯 USB、設定器與三板診斷

本頁將夜鶯測試轉成本庫驗收項目。來源指令只適用舊 Master。本庫用 [NC4 指令表](../01_protocol/commands.md) 核對能力，未實作嘅對映列入[移植計劃](../00_pm/nightingale-migration.md)。

## 工具分工

- Configurator 管接線、硬件資源與播放清單。分開 Master、每個 Slave 和 standalone。檢查 CID 唯一、PWM 通道與 I2C 位址無衝突，顯示寫入差異。
- ColorPicker 管即時試色、效果及 preset。記錄要求值、實際套用值和可見結果。測試 0、1、128、254、255 各兩次，檢查重送及退出後復原。舊版亮度轉碼唔直接沿用。
- Master USB 先確認 port、identity、目標及檔案擁有權。逐板查詢，對比第一塊和完整檔案，測分段、半行回覆、遺失 ACK、busy、斷線重連及 CRC。故事 preflight 成功仍需寫入、重啟、讀回。韌體 OTA 會重置資料，與資產上傳分開。
- 本庫先跑 python3 tools/tenv.py brief、python3 make.py ports。用 tools/nc4.py 按 port 和 CID 單播 status sys、tasks、mem、ncm。記錄每板配置、在線及完成數，任何一項都唔可代替另外兩項。

## 重現基線

[8 月差動 RS485](https://github.com/Zion-Gundam-Light-Team/fastLED/blob/00637ea14/docs/2026-08-13-uart-rs485-three-board-test-results.md) 用硬件 RTS 控半雙工。舊板 GPIO15/14/16 只作來源記錄。先確認目標板 wiring 及收發器，唔直接改腳位。

[12 月三板紀錄](https://github.com/Zion-Gundam-Light-Team/fastLED/blob/928fa833fcc98dfb144277f0e051c7d545946aaf/docs/驗證紀錄_NC4三板實測_2026-12-23.md) 用 AO3400 單線，雖然身份列 RS485。萬次 S1 查詢曾有一次失敗，最長 50.612 ms，屬舊系統查詢往返。切幕時要獨立測試，唔好靠平均數。

1. 兩板同時在線，跑 T01 目標 1、2、0（交替），每組由百至萬次。另測離線位址、斷線復原、壞 CRC 及延遲舊回覆。
2. 在測試台依次做 T03 停播、T01 單板千次、T04 查詢、T09 亮度、C06 即時控制與退出、T05 百次同步、T03。正式演出另跑，避免測試本身暫停排程。
3. 另做 50 次 identity、150 輪交替首塊、30 輪全檔。core_pulse、awakening_3、develop 每板各讀 5 次、預檢 3 次，逐份對 SHA，失敗亦計時。
4. 同一時基對齊 USB、總線同光電訊號。每筆記錄 CID、序號、模式、起點、兩板可見時間、完成幀、CRC、逾時、重試。按[壓測門檻](../00_pm/nightingale-migration.md#壓測及硬性門檻)判讀。host、查詢 RTT、同步差均唔可以代替總延遲。

## 本輪量測

`env=macOS idf=v6.1.1 dev_idf=- board=- cid=- fw=- app=- img=unknown git=f8a1b4f1`

2026-12-23，舊 Master `/dev/cu.usbmodem1127101`，MC/1 回報 `dd8478c`，project `one_wire_connection`。tenv 未認出本庫 NC4 裝置。未確認收發器、線長、板 MAC、映像摘要及實際線速，不能當差動 RS485 三板驗收。

每次送 `T01_START <目標> <次數>`，等 DONE 恢復輪詢先開始下一組。每格係舊 Master 回報嘅最短／平均／最長 MODE_GET 來回時間，單位 µs。只跑一輪。

| 每組查詢 | 1 | 2 | 0 交替 |
|---:|---:|---:|---:|
| 100 | 15653／16431／20040 | 9202／16342／16780 | 6672／14342／21791 |
| 1,000 | 10902／16394／16785 | 15226／16405／17868 | 6704／16304／21926 |
| 10,000 | 10933／16397／16790 | 15256／16403／18646 | 11302／16462／20785 |

合計 33,300 次，失敗、逾時、壞幀均為 0。四組最大值達到或超過 20 ms。T01 暫停一般輪詢，沒有逐筆樣本或光電終點，不能推算 p95、p99、50 fps 或 USB 至實際亮燈延遲。優先分開量 USB 排隊、橋接等候、回覆及燈帶輸出。未改舊 Master。

## 部署限制

[story_usb.py](../../web_tools/webmaster/story_usb.py) 用 NC4 單播，按真實 SID=CID 對映查 sys、storage、mem、tasks、ncm 及 MODE_GET。省略 `--show` 只做診斷。指定 `--show` 另會比較各板檔案摘要。部署只適用已配置相容韌體及專用 /pixel 目錄嘅測試板。

- 檢查該板已有 cross_breath／cross_fade、20 ms 時基、RGB 清單次序與硬件 WS2812 inventory 一致，腳位、色序、電流保護及其他通道另行核實。轉換器按 brightness／255 縮放一次，未實作 power_limit_ma。不可將 Matrix 64 粒映像直接用喺夜鶯。
- 來源驗證檔指定 S1 RGB8、S2 RGB1 各 10 粒。現場 S1 只有 RGB1，原檔會被拒絕。[本庫範例](../../example/nightingale/usb_breath_tricolor.json) 改為兩板 RGB1，分別 189、70 粒，GBR，設定亮度 60。第二板其他輸出未納入演出。
- 預設唯讀。要用測試板實際寫入，喺[指令](../00_pm/nightingale-migration.md#如何試用)另加 `--apply-backup <新目錄>`。會覆蓋同名 effects、map、mode 及 registry。先停播，確認 FAT 歸 app，逐板備份現有檔案。採 512 B 分塊並讀回，最後才確認。正常完成後按本庫程序 reboot，再以同一個唯讀指令核對版本、差異及實際模式。
- 傳輸失敗會嘗試逆序還原。有斷電、失聯或 confirm 階段錯誤時，保留本機備份及 changes.json，重新查詢全部 CID，未核對前唔起播。未實測跨板原子更新或自動重連。
