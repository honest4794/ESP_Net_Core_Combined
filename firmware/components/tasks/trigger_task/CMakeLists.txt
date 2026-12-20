# trigger_task：輸入事件 → 本機 NC4 指令。
# 2026-12-20 起 encoder hardware owner：5 ms → nctx 0x1401 → hw_action → UI。
idf_component_register(
    SRCS "nc_trigger_task.c"
    REQUIRES task freertos drv_enc config nc4 esp_timer log
    WHOLE_ARCHIVE
)
