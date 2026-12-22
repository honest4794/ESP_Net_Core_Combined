# ncm 的開機接線（2026-12-22 由 modules/lab/components/test_ncm_action/ 搬入 production）。
#
# NCM／WAMR／.nce 係系統基礎能力（用家定案）：唔再只喺 --tests 映像先有。
# 呢個 component 靠 constructor（NC_TASK_AUTO_REG）自己現身 → 一定要 WHOLE_ARCHIVE，
# 否則冇符號被引用 → linker 會整包丟棄 → ncm 永遠唔會登記。
idf_component_register(
    SRCS "nc_ncm_boot.c"
    INCLUDE_DIRS "."
    REQUIRES nc4 task mem ncm plugin pixel store ota_action esp_timer freertos log
    WHOLE_ARCHIVE
)
