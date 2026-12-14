# 統一快取表：slot 狀態機＋診斷（Phase A：只記錄，唔 IO）。
idf_component_register(
    SRCS "nc_cache.c"
    INCLUDE_DIRS "include"
)
