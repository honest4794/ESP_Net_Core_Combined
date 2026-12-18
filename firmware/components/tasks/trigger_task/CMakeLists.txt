# trigger_task：trigger event／rule → 本機 NC4 指令。
# 目前只係 scaffold（未有規則表、GPIO 來源、delay 或發射邏輯）。
idf_component_register(
    SRCS "nc_trigger_task.c"
    REQUIRES task freertos
    WHOLE_ARCHIVE
)
