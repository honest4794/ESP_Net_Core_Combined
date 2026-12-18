# 快取子系統：NCRED 檔層（nc_cache）＋狀態表（nc_cache_tbl）＋key 字典（nc_cache_dict）。
#
# 三者係同一個 cache 功能入面嘅職責分工，收成同一個 component；
# 外部 API 名稱不變（nc_cache_*／nc_cache_tbl_*／nc_cache_dict_*）。
idf_component_register(
    SRCS "nc_cache.c" "nc_cache_tbl.c" "nc_cache_dict.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_timer
    PRIV_REQUIRES freertos esp_timer
)
