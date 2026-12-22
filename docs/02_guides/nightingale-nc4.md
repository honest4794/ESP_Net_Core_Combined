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
