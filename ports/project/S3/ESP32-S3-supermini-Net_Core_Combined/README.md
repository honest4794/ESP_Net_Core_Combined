# SuperMini 單燈測試

硬件沿用 `S3/ESP32-S3-SuperMini`。USB Serial/JTAG 跑 NC4，RMT0 驅動 GPIO48 板載 WS2812，預設 GRB。只測單板，未配置外接燈帶或 RS485。

在 repo 根目錄執行

```sh
IDF_PATH="$HOME/esp/esp-idf" python3 make.py build ESP32-S3-SuperMini --project ESP32-S3-supermini-Net_Core_Combined --tests
python3 tools/show_upload.py --src ports/project/S3/ESP32-S3-supermini-Net_Core_Combined/data/pixel --check
```

韌體只預置設定。將 `data/pixel/` 內容另行上載至裝置 `/pixel/`，最後寫 registry.json，再 reboot。手動選模式 1 三角波或模式 2 正弦波。兩者都用綠色，亮度上限 384／4095，每圈 100 格。設定每格 20 ms、4 個抖動子幀，實際幀率要另量。

只在已核對裝置身份後更新韌體。更換映像會清除 /data。
