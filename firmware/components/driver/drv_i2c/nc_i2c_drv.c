// nc_i2c_drv.c — ESP-IDF I2C master 的多 bus 薄驅動。
//
// 只做：install（每條 hardware I2C.list）→ scan／probe／read／write。
// 唔知 PCA9685／IMU 等型號；它們各自建喺呢個 API 上面。
#include "nc_i2c_drv.h"

#include <string.h>

#include "driver/i2c_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "i2c_drv";

#define NC_I2C_XFER_TIMEOUT_MS 50
#define NC_I2C_PROBE_TIMEOUT_MS 20
#define NC_I2C_DEV_MAX 8
#define NC_I2C_ASYNC_Q 32          // 10 塊 PCA／frame + 排隊；32 個 pending 夠 2–3 幀
#define NC_I2C_ASYNC_STACK 3072
#define NC_I2C_ASYNC_PRIO 5       // core0；低過 decode0(8)／timer(22)，同 effect 同級

typedef struct {
    bool                  used;
    i2c_master_bus_handle_t bus;
    uint32_t              freq_hz;
} bus_slot_t;

typedef struct {
    bool                   used;
    int                    bus;
    uint8_t                addr;
    i2c_master_dev_handle_t dev;
} dev_slot_t;

static bus_slot_t s_bus[NC_I2C_DRV_MAX];
static dev_slot_t s_dev[NC_I2C_DRV_MAX][NC_I2C_DEV_MAX];
static int s_count;

typedef struct {
    uint8_t bus;
    uint8_t addr;
    uint16_t len;
    uint8_t data[NC_I2C_DRV_ASYNC_MAX];
    nc_i2c_drv_async_cb_t cb;
    void *ctx;
} async_item_t;

static QueueHandle_t s_async_q;
static TaskHandle_t s_async_task;
static volatile int s_async_pending;

// Worker：所有 async write 喺呢個 task 逐個做 sync transaction。
// 完成 callback 喺 task context（唔係 ISR），所以 callback 可以放心 give
// semaphore／操作 backend 狀態；I2C ISR 仍然係 IDF 內部嗰個（每 66B 約 3 次）。
static void i2c_async_worker(void *arg)
{
    (void)arg;
    async_item_t it;
    for (;;) {
        if (xQueueReceive(s_async_q, &it, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        const esp_err_t e = nc_i2c_drv_write(it.bus, it.addr, it.data, it.len);
        s_async_pending--;
        if (it.cb != NULL) {
            it.cb(it.ctx, e);
        }
    }
}

int nc_i2c_drv_count(void)
{
    return s_count;
}

bool nc_i2c_drv_ready(int bus)
{
    return bus >= 0 && bus < s_count && s_bus[bus].used;
}

esp_err_t nc_i2c_drv_install(const nc_i2c_drv_cfg_t *cfg, int n)
{
    if (cfg == NULL || n < 0) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_count > 0) {
        return ESP_OK;              // idempotent：boot 只會叫一次
    }
    for (int i = 0; i < n && s_count < NC_I2C_DRV_MAX; i++) {
        const nc_i2c_drv_cfg_t *c = &cfg[i];
        if (c->sda < 0 || c->scl < 0 || c->sda == c->scl) {
            ESP_LOGW(TAG, "bus %d：SDA／SCL 未填或同一支腳 → 跳過", i);
            continue;
        }
        i2c_master_bus_config_t bc = {
            .i2c_port = (i2c_port_num_t)-1,
            .sda_io_num = (gpio_num_t)c->sda,
            .scl_io_num = (gpio_num_t)c->scl,
            .clk_source = I2C_CLK_SRC_DEFAULT,
            .glitch_ignore_cnt = 7,
            .flags.enable_internal_pullup = true,
        };
        i2c_master_bus_handle_t h = NULL;
        const esp_err_t e = i2c_new_master_bus(&bc, &h);
        if (e != ESP_OK) {
            ESP_LOGE(TAG, "bus %d（SDA=%d SCL=%d）new_master_bus 失敗：%s",
                     i, c->sda, c->scl, esp_err_to_name(e));
            continue;
        }
        s_bus[s_count].used = true;
        s_bus[s_count].bus = h;
        s_bus[s_count].freq_hz = (c->freq_hz >= 10000 && c->freq_hz <= 1000000)
                                     ? c->freq_hz : 400000u;
        ESP_LOGI(TAG, "I2C bus %d：SDA=%d SCL=%d %lu Hz",
                 s_count, c->sda, c->scl,
                 (unsigned long)s_bus[s_count].freq_hz);
        s_count++;
    }
    if (s_count > 0 && s_async_q == NULL) {
        s_async_q = xQueueCreate(NC_I2C_ASYNC_Q, sizeof(async_item_t));
        if (s_async_q == NULL ||
            xTaskCreatePinnedToCore(i2c_async_worker, "i2c_w", NC_I2C_ASYNC_STACK,
                                    NULL, NC_I2C_ASYNC_PRIO, &s_async_task, 0) != pdPASS) {
            ESP_LOGE(TAG, "I2C async worker 建立失敗（async submit 不可用）");
        } else {
            ESP_LOGI(TAG, "I2C async worker：core0 prio %d，queue %d",
                     NC_I2C_ASYNC_PRIO, NC_I2C_ASYNC_Q);
        }
    }
    return (s_count > 0) ? ESP_OK : ESP_ERR_NOT_FOUND;
}

// 取得（或建立）一個 dev handle；同一個 bus+addr 重用，避免每 frame 重新 add。
static i2c_master_dev_handle_t get_dev(int bus, uint8_t addr)
{
    if (!nc_i2c_drv_ready(bus) || addr < 0x08 || addr > 0x77) {
        return NULL;
    }
    for (int i = 0; i < NC_I2C_DEV_MAX; i++) {
        if (s_dev[bus][i].used && s_dev[bus][i].addr == addr) {
            return s_dev[bus][i].dev;
        }
    }
    for (int i = 0; i < NC_I2C_DEV_MAX; i++) {
        if (!s_dev[bus][i].used) {
            i2c_device_config_t dc = {
                .dev_addr_length = I2C_ADDR_BIT_LEN_7,
                .device_address = addr,
                .scl_speed_hz = s_bus[bus].freq_hz,
            };
            i2c_master_dev_handle_t dev = NULL;
            const esp_err_t e = i2c_master_bus_add_device(s_bus[bus].bus, &dc, &dev);
            if (e != ESP_OK) {
                ESP_LOGE(TAG, "bus %d addr 0x%02X add_device 失敗：%s",
                         bus, addr, esp_err_to_name(e));
                return NULL;
            }
            s_dev[bus][i].used = true;
            s_dev[bus][i].bus = bus;
            s_dev[bus][i].addr = addr;
            s_dev[bus][i].dev = dev;
            return dev;
        }
    }
    ESP_LOGE(TAG, "bus %d device cache 滿（%d）", bus, NC_I2C_DEV_MAX);
    return NULL;
}

esp_err_t nc_i2c_drv_probe(int bus, uint8_t addr)
{
    if (!nc_i2c_drv_ready(bus) || addr < 0x08 || addr > 0x77) {
        return ESP_ERR_INVALID_ARG;
    }
    return i2c_master_probe(s_bus[bus].bus, addr, NC_I2C_PROBE_TIMEOUT_MS);
}

esp_err_t nc_i2c_drv_scan(int bus, uint8_t *addrs, int max, int *n_found)
{
    if (!nc_i2c_drv_ready(bus)) {
        return ESP_ERR_INVALID_STATE;
    }
    if (n_found != NULL) {
        *n_found = 0;
    }
    if (addrs == NULL || max < 0) {
        return ESP_ERR_INVALID_ARG;
    }
    int found = 0;
    for (int a = 0x08; a <= 0x77; a++) {
        if (i2c_master_probe(s_bus[bus].bus, (uint16_t)a,
                             NC_I2C_PROBE_TIMEOUT_MS) == ESP_OK) {
            if (found < max) {
                addrs[found] = (uint8_t)a;
            }
            found++;
        }
    }
    if (n_found != NULL) {
        *n_found = (found < max) ? found : max;
    }
    return ESP_OK;
}

esp_err_t nc_i2c_drv_write(int bus, uint8_t addr, const uint8_t *data, size_t len)
{
    i2c_master_dev_handle_t dev = get_dev(bus, addr);
    if (dev == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (data == NULL || len == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    return i2c_master_transmit(dev, data, len, NC_I2C_XFER_TIMEOUT_MS);
}

esp_err_t nc_i2c_drv_read(int bus, uint8_t addr, uint8_t *data, size_t len)
{
    i2c_master_dev_handle_t dev = get_dev(bus, addr);
    if (dev == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (data == NULL || len == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    return i2c_master_receive(dev, data, len, NC_I2C_XFER_TIMEOUT_MS);
}

esp_err_t nc_i2c_drv_transmit_receive(int bus, uint8_t addr,
                                      const uint8_t *wdata, size_t wlen,
                                      uint8_t *rdata, size_t rlen)
{
    i2c_master_dev_handle_t dev = get_dev(bus, addr);
    if (dev == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (wdata == NULL || wlen == 0 || rdata == NULL || rlen == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    return i2c_master_transmit_receive(dev, wdata, wlen, rdata, rlen,
                                       NC_I2C_XFER_TIMEOUT_MS);
}

esp_err_t nc_i2c_drv_write_reg(int bus, uint8_t addr, uint8_t reg,
                               const uint8_t *data, size_t len)
{
    if (data == NULL || len > 96) {
        return ESP_ERR_INVALID_ARG;
    }
    uint8_t buf[97];
    buf[0] = reg;
    if (len > 0) {
        memcpy(&buf[1], data, len);
    }
    return nc_i2c_drv_write(bus, addr, buf, len + 1);
}

esp_err_t nc_i2c_drv_read_reg(int bus, uint8_t addr, uint8_t reg,
                              uint8_t *data, size_t len)
{
    i2c_master_dev_handle_t dev = get_dev(bus, addr);
    if (dev == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (data == NULL || len == 0 || len > 96) {
        return ESP_ERR_INVALID_ARG;
    }
    return i2c_master_transmit_receive(dev, &reg, 1, data, len,
                                       NC_I2C_XFER_TIMEOUT_MS);
}

esp_err_t nc_i2c_drv_bus_reset(int bus)
{
    if (!nc_i2c_drv_ready(bus)) {
        return ESP_ERR_INVALID_STATE;
    }
    return i2c_master_bus_reset(s_bus[bus].bus);
}

esp_err_t nc_i2c_drv_write_async(int bus, uint8_t addr,
                                 const uint8_t *data, size_t len,
                                 nc_i2c_drv_async_cb_t cb, void *ctx)
{
    if (!nc_i2c_drv_ready(bus) || addr < 0x08 || addr > 0x77 ||
        data == NULL || len == 0 || len > NC_I2C_DRV_ASYNC_MAX) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_async_q == NULL) {
        return ESP_ERR_INVALID_STATE;      // worker 未建立；可退回 sync
    }
    async_item_t it;
    memset(&it, 0, sizeof(it));
    it.bus = (uint8_t)bus;
    it.addr = addr;
    it.len = (uint16_t)len;
    memcpy(it.data, data, len);
    it.cb = cb;
    it.ctx = ctx;
    s_async_pending++;
    if (xQueueSend(s_async_q, &it, 0) != pdTRUE) {
        s_async_pending--;
        return ESP_ERR_TIMEOUT;
    }
    return ESP_OK;
}

int nc_i2c_drv_async_pending(void)
{
    return s_async_pending;
}

bool nc_i2c_drv_async_idle(void)
{
    return s_async_pending == 0;
}
