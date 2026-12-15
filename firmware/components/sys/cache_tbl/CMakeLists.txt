# 統一快取「狀態表」：slot 狀態機＋診斷（Phase A：只記錄，唔 IO）。
# 注意：同 sys/nc_cache（representation artifact cache）係兩個模組，唔好混。
idf_component_register(
    SRCS "nc_cache_tbl.c" "nc_cache_dict.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES freertos esp_timer
)
