# 任務子系統：nc_task_t 型別＋loop 執行層＋任務管理器＋core affinity。
# 四個檔案以前散在 sys/task、sys/task_manager、sys/core；收成同一個 component。
idf_component_register(
    SRCS "nc_task_loop.c" "nc_task.c" "nc_core.c"
    INCLUDE_DIRS "include" "."
    REQUIRES freertos mem esp_timer config esp_system log
)
