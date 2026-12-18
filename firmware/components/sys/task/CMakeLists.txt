# 任務子系統：nc_task_t 型別＋loop 執行層＋任務管理器。
# 原本 task_manager 與 task 係同一功能，收成同一個 component。
# 管理器需要嘅 config／core／log 只係 private：nc4 等只需 task 型別嘅 caller 唔會因此拉埋 core。
# nc_core（核數／指定核初始化）係跨子系統共用低階 primitive，住 sys/core，保持獨立。
idf_component_register(
    SRCS "nc_task_loop.c" "nc_task.c"
    INCLUDE_DIRS "include" "."
    REQUIRES freertos mem esp_timer
    PRIV_REQUIRES config core log esp_system
)
