#pragma once
#include <stdint.h>

typedef uint32_t u32;
typedef uint8_t byte;
typedef struct {
    byte dir, align;
    uint16_t id;
    u32 size, offset, flags;
} Region;
#define TABLE ((volatile Region *)32)
#define DATA(i) ((volatile byte *)(uintptr_t)TABLE[i].offset)

// 表及資料區由 host 指定位址，C 的唯讀常數由 1024 開始。
typedef struct {
    const char *key;
    uint16_t min, max, initial;
} Field;

static const Field fields[FIELD_COUNT];
#ifndef MAX_RGB
#define MAX_RGB 189u
#endif
#define SCHEMA_BYTES 192u
int nc_declare(void)
{
    TABLE[0] = (Region){1, 0, 1, MAX_RGB * 3, 0, 0};
    TABLE[1] = (Region){0, 0, 0xffff, 14 + 2*FIELD_COUNT, 0, 0};
    TABLE[2] = (Region){1, 0, 0xfffe, SCHEMA_BYTES, 0, 0};
    TABLE[3] = (Region){0, 0, 0xfffd, 4, 0, 0};
    return 4;
}

int nc_bind(void)
{
    return TABLE[3].offset + 4 > 1024;
}

int nc_init(void)
{
    volatile byte *schema = DATA(2);
    u32 off = 4 + 9*FIELD_COUNT;
    schema[0] = FIELD_COUNT;
    schema[1] = schema[3] = 0;
    schema[2] = 1;
    for (u32 i = 0; i < FIELD_COUNT; ++i) {
        volatile byte *entry = schema + 4 + 9*i;
        const Field *field = fields + i;
        const uint16_t values[] = {off, field->min, field->max, field->initial};
        for (u32 k = 0; k < 4; ++k) {
            entry[2*k] = values[k];
            entry[2*k+1] = values[k] >> 8;
        }
        entry[8] = 0;
        const char *key = field->key;
        do {
            if (off >= SCHEMA_BYTES) return 1;
            schema[off++] = *key;
        } while (*key++);
    }
    *(volatile u32 *)DATA(3) = 0;
    return 0;
}

int nc_param(int index) { return index; }
