idf_component_register(
    SRCS "nc_pca9685.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES drv_i2c freertos
)
