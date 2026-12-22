idf_component_register(
    SRCS "nc_i2c_drv.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_driver_i2c
    PRIV_REQUIRES freertos
)
