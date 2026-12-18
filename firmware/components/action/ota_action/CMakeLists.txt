idf_component_register(
    SRCS "nc_ota_action.c" "nc_sha256.c"
    INCLUDE_DIRS "include"
    REQUIRES nc4 app_update mbedtls esp_app_format esp_timer task log esp_system
    WHOLE_ARCHIVE
)
