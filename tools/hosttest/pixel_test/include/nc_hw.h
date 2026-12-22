// host test 用 nc_hw claim 樁：i80 backend 只用 reserved／claim 兩條。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

typedef enum {
    NC_HW_CLAIM_READ  = 1u << 0,
    NC_HW_CLAIM_WRITE = 1u << 1,
} nc_hw_claim_flags_t;

bool nc_hw_reserved(int pin);
esp_err_t nc_hw_claim(int pin, const char *owner, const char *label, uint32_t flags);
