# StoryMode playlist 與專案預覽

## 先問預覽及config

新增／修改StoryMode、模式playlist／順序／transition，或影響演出的專案config時，先確認目標project、branch、`slave_standalone`或master-slave及實際設定檔，再主動問：**「要在MP4 Preview做預覽嗎？要用哪個專案／設定檔？」** 可把目前已核對的env及config列為建議選項。

對話已明確指定相同預覽及設定時直接沿用，不重問。未決定預覽時可繼續已授權的韌體工作，預覽決定保持待答；不把沉默當同意，也不擅自發布預覽。使用者不需要預覽時不強制建立。本規則針對StoryMode專案預覽，不取消其他已授權的effect／schema同步。

## 每個專案有自己的預覽設定

- Standalone：讀取該安裝的standalone／runtime JSON或playlist、LED數量、channel及部位設定；按該單板自己的模式次序播放。
- Master-slave：讀取該Master的playlist、active Slave／routing、共同起點、分組delay、每模式duration及restAfter，再配合各Slave的RGB／PCA／GPIO設定。
- 預覽來源記錄project、topology、env、config來源及版本。Standalone與master-slave分開保存；不把Hi-Nu／PGU或其他project的mapping、brightness、slave grouping當成共用預設，也不覆寫MP4 App本身的硬體config。
- 沿用來源模式stable key解析實際ID；換序後不能按舊選單ID擷取。Final／已部署版與transition開發版分開標示；開發版不因build通過而成為Final。

## Playlist是必要交付

使用者選擇做預覽後，預設提供可連續播放的StoryMode playlist：按一次播放，模式到時就自然接下一個，不要求人手逐個選mode。沿用來源的順序、總長、原淡出／淡入、休息全黑及循環／結束政策。若只展示部分mode或三個模式的過場示例，明確標示範圍，不稱為完整Master循環。

播放、seek、相機及MP4匯出共用同一時間軸與renderer；錄影在換段資料備妥後才畫圖，不插入假黑幀、不另疊一套與韌體不同的fade。優先沿用同一畫面的預覽區、選項或收合區，不為每次試驗開子頁／新分頁；切走或隱藏播放器要暫停，匯出完成也不得覆蓋使用者其後的暫停。

完成前實測：按一次播放跨至少兩個mode交界（僅兩個mode的playlist則跨一個）、seek往返、同頁切換、設定保留及整段MP4匯出；核對該project自己的config／來源版本。依實際修改範圍建置及測試，發布後核對同一commit的Pages結果。
