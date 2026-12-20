// ESP-NOW transport for the CP screen: discovery + bind/unbind via NC4.
#include "sdkconfig.h"
#include <stdio.h>
#include <string.h>

#include "esp_err.h"
#include "esp_log.h"
#include "nc4_espnow.h"

static const char *TAG = "espnow";

#if !CONFIG_NETCORE_WIFI

esp_err_t nc4_espnow_boot(nc4_decoder_t *decoder) { (void)decoder; return ESP_ERR_NOT_SUPPORTED; }
bool nc4_espnow_ready(void) { return false; }
int nc4_espnow_last_error(void) { return -1; }
int nc4_espnow_stage(void) { return -1; }
int  nc4_espnow_peer_count(void) { return 0; }
bool nc4_espnow_peer_get(int idx, nc4_espnow_peer_t *out) { (void)idx; (void)out; return false; }
int  nc4_espnow_peer_find(uint16_t cid) { (void)cid; return -1; }
void nc4_espnow_note_identify_rsp(const nc4_disc_node_t *n, const uint8_t *m) { (void)n; (void)m; }
bool nc4_espnow_scan(void) { return false; }
bool nc4_espnow_bind(int idx) { (void)idx; return false; }
bool nc4_espnow_unbind(int idx) { (void)idx; return false; }

#else

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_wifi.h"
#include "esp_now.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "esp_timer.h"
#include "nvs.h"
#include "esp_heap_caps.h"
#include "freertos/idf_additions.h"
#include "esp_system.h"
#include "nc4_link.h"

#define NOW_MTU       250
#define NOW_RXQ_LEN   4
#define NOW_PARSER_BUF 512

typedef struct {
    uint8_t  src[6];
    uint16_t len;
    uint8_t  data[NOW_MTU];
} now_msg_t;

typedef struct {
    uint16_t cid;
    uint8_t  mac[6];
    uint8_t  role;
    uint32_t fw_hash;
    uint32_t app_hash;
    uint32_t caps;
    uint32_t seen_ms;
    bool     bound;
} peer_t;

static peer_t s_peers[NC4_ESPNOW_PEER_MAX];
static int s_npeers;
static uint16_t s_bound_cids[NC4_ESPNOW_PEER_MAX];
static int s_nbound;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static volatile bool s_ready;
static volatile int s_err, s_stage;
static uint16_t s_cid = 0xFFFF;
static nc4_parser_t *s_parser;
static uint8_t s_parser_buf[NOW_PARSER_BUF];
static QueueHandle_t s_rxq;
static TaskHandle_t s_rxtask;
static uint8_t s_last_rx_mac[6];
static bool s_last_rx_ok;

static const uint8_t k_bcast[6] = {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF};

static bool now_bound_has(uint16_t cid)
{
    bool found = false;
    portENTER_CRITICAL(&s_lock);
    for (int i = 0; i < s_nbound; i++) if (s_bound_cids[i] == cid) { found = true; break; }
    portEXIT_CRITICAL(&s_lock);
    return found;
}

static void now_bound_save(void)
{
    nvs_handle_t h;
    if (nvs_open("node", NVS_READWRITE, &h) != ESP_OK) return;
    (void)nvs_set_blob(h, "espnow_targets", s_bound_cids, (size_t)s_nbound * sizeof(uint16_t));
    (void)nvs_commit(h);
    nvs_close(h);
}

static void now_bound_add(uint16_t cid)
{
    portENTER_CRITICAL(&s_lock);
    bool exists = false;
    for (int i = 0; i < s_nbound; i++) if (s_bound_cids[i] == cid) { exists = true; break; }
    if (!exists && s_nbound < NC4_ESPNOW_PEER_MAX) s_bound_cids[s_nbound++] = cid;
    portEXIT_CRITICAL(&s_lock);
    now_bound_save();
}

static void now_bound_remove(uint16_t cid)
{
    portENTER_CRITICAL(&s_lock);
    for (int i = 0; i < s_nbound; i++) {
        if (s_bound_cids[i] == cid) {
            for (int k = i; k + 1 < s_nbound; k++) s_bound_cids[k] = s_bound_cids[k + 1];
            s_nbound--;
            break;
        }
    }
    portEXIT_CRITICAL(&s_lock);
    now_bound_save();
}

static unsigned now_hin(void)
{
    return (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

#define NOW_STEP(st) do { s_stage = (st); ESP_LOGW(TAG, "step %d heap_int=%u", (st), now_hin()); } while (0)

static int now_esp_send_mac(const uint8_t mac[6], const uint8_t *data, size_t len)
{
    if (!s_ready || mac == NULL || data == NULL || len == 0 || len > NOW_MTU) return -1;
    const esp_err_t e = esp_now_send(mac, data, (int)len);
    if (e != ESP_OK) {
        ESP_LOGW(TAG, "esp_now_send(%02X:%02X:%02X:%02X:%02X:%02X,len=%u): %s",
                 mac[0], mac[1], mac[2], mac[3], mac[4], mac[5], (unsigned)len,
                 esp_err_to_name(e));
        return -1;
    }
    return (int)len;
}

static int now_peer_by_cid(uint16_t cid, uint8_t mac[6], bool *bound)
{
    int found = -1;
    portENTER_CRITICAL(&s_lock);
    for (int i = 0; i < s_npeers; i++) {
        if (s_peers[i].cid == cid) {
            memcpy(mac, s_peers[i].mac, 6);
            if (bound) *bound = s_peers[i].bound;
            found = i;
            break;
        }
    }
    portEXIT_CRITICAL(&s_lock);
    return found;
}

static int now_send_frame(const uint8_t *frame, size_t len)
{
    if (!s_ready || frame == NULL || len < 13 || len > NOW_MTU) return -1;
    const uint16_t addr = (uint16_t)(frame[3] | (frame[4] << 8));
    if (addr == 0xFFFF) return now_esp_send_mac(k_bcast, frame, len);
    uint8_t mac[6]; bool bound = false;
    if (now_peer_by_cid(addr, mac, &bound) >= 0) return now_esp_send_mac(mac, frame, len);
    if (s_last_rx_ok) return now_esp_send_mac(s_last_rx_mac, frame, len);
    return now_esp_send_mac(k_bcast, frame, len);
}

static int now_link_write(void *arg, const uint8_t *frame, size_t len)
{
    (void)arg;
    return now_send_frame(frame, len);
}

static esp_err_t now_reply_send(void *arg, const uint8_t *frame, size_t len)
{
    (void)arg;
    return (now_send_frame(frame, len) >= 0) ? ESP_OK : ESP_FAIL;
}

static void now_recv_cb(const esp_now_recv_info_t *info, const uint8_t *data, int len)
{
    if (data == NULL || len < NC4_HDR_LEN || len > NOW_MTU || s_rxq == NULL) return;
    if (data[0] != NC4_SOF_0 || data[1] != NC4_SOF_1) return;
    now_msg_t m;
    memset(&m, 0, sizeof m);
    if (info != NULL && info->src_addr != NULL) memcpy(m.src, info->src_addr, 6);
    m.len = (uint16_t)len;
    memcpy(m.data, data, (size_t)len);
    if (xQueueSend(s_rxq, &m, 0) != pdTRUE) {
        ESP_LOGW(TAG, "rx queue full → drop (%d bytes)", len);
    }
}

static void now_send_cb(const esp_now_send_info_t *tx_info, esp_now_send_status_t status)
{
    (void)tx_info; (void)status;
}

static void now_rx_task(void *arg)
{
    (void)arg;
    now_msg_t m;
    for (;;) {
        if (xQueueReceive(s_rxq, &m, portMAX_DELAY) != pdTRUE) continue;
        if (m.src[0] | m.src[1] | m.src[2] | m.src[3] | m.src[4] | m.src[5]) {
            memcpy(s_last_rx_mac, m.src, 6);
            s_last_rx_ok = true;
            nc4_note_rx_source_mac(m.src);
        }
        if (s_parser != NULL) {
            const esp_err_t e = nc4_parser_frame(s_parser, m.data, m.len);
            if (e != ESP_OK) ESP_LOGW(TAG, "parser frame: %s", esp_err_to_name(e));
        }
    }
}

esp_err_t nc4_espnow_boot(nc4_decoder_t *decoder)
{
    if (decoder == NULL) return ESP_ERR_INVALID_ARG;
    if (s_ready) return ESP_OK;
    s_cid = nc4_decoder_cid(decoder);
    {
        nvs_handle_t h;
        size_t blen = sizeof(s_bound_cids);
        if (nvs_open("node", NVS_READONLY, &h) == ESP_OK) {
            if (nvs_get_blob(h, "espnow_targets", s_bound_cids, &blen) != ESP_OK) blen = 0;
            nvs_close(h);
            s_nbound = (int)(blen / sizeof(uint16_t));
            if (s_nbound > NC4_ESPNOW_PEER_MAX) s_nbound = NC4_ESPNOW_PEER_MAX;
        }
    }

    NOW_STEP(1);
    esp_err_t e = esp_netif_init();
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) { s_err = e; ESP_LOGE(TAG, "netif: %s", esp_err_to_name(e)); return e; }
    NOW_STEP(2);
    e = esp_event_loop_create_default();
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) { s_err = e; ESP_LOGE(TAG, "event loop: %s", esp_err_to_name(e)); return e; }

    NOW_STEP(3);
    wifi_mode_t mode;
    if (esp_wifi_get_mode(&mode) == ESP_ERR_WIFI_NOT_INIT) {
        wifi_init_config_t ic = WIFI_INIT_CONFIG_DEFAULT();
        e = esp_wifi_init(&ic);
        if (e != ESP_OK) { s_err = e; ESP_LOGE(TAG, "esp_wifi_init: %s", esp_err_to_name(e)); return e; }
    }
    NOW_STEP(4);
    e = esp_wifi_set_mode(WIFI_MODE_STA);
    if (e != ESP_OK) { s_err = e; ESP_LOGE(TAG, "esp_wifi_set_mode: %s", esp_err_to_name(e)); return e; }
    e = esp_wifi_start();
    if (e != ESP_OK && e != ESP_ERR_WIFI_STATE) {
        s_err = e; ESP_LOGE(TAG, "esp_wifi_start: %s", esp_err_to_name(e)); return e;
    }
    NOW_STEP(5);
    // ESP-NOW fixed channel 1（本 build 唔用 Wi-Fi STA 連線）。
    e = esp_wifi_set_channel(1, WIFI_SECOND_CHAN_NONE);
    if (e != ESP_OK) { s_err = e; ESP_LOGE(TAG, "esp_wifi_set_channel: %s", esp_err_to_name(e)); return e; }

    NOW_STEP(6);
    e = esp_now_init();
    if (e != ESP_OK) { s_err = e; ESP_LOGE(TAG, "esp_now_init: %s", esp_err_to_name(e)); return e; }
    NOW_STEP(7);
    esp_now_register_recv_cb(now_recv_cb);
    esp_now_register_send_cb(now_send_cb);
    esp_now_peer_info_t p;
    memset(&p, 0, sizeof p);
    memcpy(p.peer_addr, k_bcast, 6);
    p.channel = 0; p.ifidx = WIFI_IF_STA; p.encrypt = false;
    e = esp_now_add_peer(&p);
    if (e != ESP_OK && e != ESP_ERR_ESPNOW_EXIST) {
        ESP_LOGE(TAG, "esp_now_add_peer(bcast): %s", esp_err_to_name(e)); return e;
    }

    NOW_STEP(8);
    s_parser = nc4_parser_create_in(s_parser_buf, sizeof s_parser_buf, decoder,
                                    now_reply_send, NULL, "ESPNOW");
    if (s_parser == NULL) { s_err = ESP_ERR_NO_MEM; ESP_LOGE(TAG, "nc4_parser_create_in failed"); return ESP_ERR_NO_MEM; }
    NOW_STEP(9);
    s_rxq = xQueueCreateWithCaps(NOW_RXQ_LEN, sizeof(now_msg_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (s_rxq == NULL) { s_err = ESP_ERR_NO_MEM; ESP_LOGE(TAG, "rx queue alloc failed"); return ESP_ERR_NO_MEM; }
    if (xTaskCreatePinnedToCoreWithCaps(now_rx_task, "espnow_rx", 4096, NULL, 4, &s_rxtask, 0,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        s_err = ESP_ERR_NO_MEM; ESP_LOGE(TAG, "espnow_rx task failed"); return ESP_ERR_NO_MEM;
    }
    NOW_STEP(10);
    const esp_err_t lerr = nc4_link_register("ESPNOW", now_link_write, NULL);
    if (lerr != ESP_OK && lerr != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(TAG, "link register ESPNOW: %s", esp_err_to_name(lerr));
    }
    s_ready = true;
    s_stage = 99; s_err = 0;
    ESP_LOGW(TAG, "ESP-NOW ready：cid=0x%04X channel=1 heap_int=%u",
             (unsigned)s_cid, now_hin());
    return ESP_OK;
}

bool nc4_espnow_ready(void) { return s_ready; }
int nc4_espnow_last_error(void) { return s_err; }
int nc4_espnow_stage(void) { return s_stage; }

int nc4_espnow_peer_count(void)
{
    portENTER_CRITICAL(&s_lock);
    const int n = s_npeers;
    portEXIT_CRITICAL(&s_lock);
    return n;
}

bool nc4_espnow_peer_get(int idx, nc4_espnow_peer_t *out)
{
    if (out == NULL) return false;
    bool ok = false;
    portENTER_CRITICAL(&s_lock);
    if (idx >= 0 && idx < s_npeers) {
        const peer_t *p = &s_peers[idx];
        out->cid = p->cid; memcpy(out->mac, p->mac, 6); out->role = p->role;
        out->fw_hash = p->fw_hash; out->app_hash = p->app_hash; out->caps = p->caps;
        out->seen_ms = p->seen_ms; out->bound = p->bound;
        ok = true;
    }
    portEXIT_CRITICAL(&s_lock);
    return ok;
}

int nc4_espnow_peer_find(uint16_t cid)
{
    uint8_t mac[6];
    return now_peer_by_cid(cid, mac, NULL);
}

void nc4_espnow_note_identify_rsp(const nc4_disc_node_t *node, const uint8_t *src_mac)
{
    if (node == NULL || node->cid == 0 || node->cid == 0xFFFF) return;
    const uint8_t *mac = (src_mac != NULL) ? src_mac : node->mac;
    bool zero = true; for (int i = 0; i < 6; i++) if (mac[i] != 0) { zero = false; break; }
    if (zero) return;

    int idx = -1; bool is_new = false; uint8_t newmac[6]; memcpy(newmac, mac, 6);
    const bool bound_saved = now_bound_has(node->cid);
    portENTER_CRITICAL(&s_lock);
    for (int i = 0; i < s_npeers; i++) if (s_peers[i].cid == node->cid) { idx = i; break; }
    if (idx < 0 && s_npeers < NC4_ESPNOW_PEER_MAX) { idx = s_npeers++; is_new = true; }
    if (idx >= 0 && idx < NC4_ESPNOW_PEER_MAX) {
        peer_t *p = &s_peers[idx];
        if (is_new) memset(p, 0, sizeof *p);
        p->cid = node->cid; memcpy(p->mac, newmac, 6); p->role = node->role;
        p->fw_hash = node->fw_hash; p->app_hash = node->app_hash; p->caps = node->caps;
        p->seen_ms = (uint32_t)(esp_timer_get_time() / 1000);
        p->bound = bound_saved;
    }
    portEXIT_CRITICAL(&s_lock);

    if (idx < 0) { ESP_LOGW(TAG, "peer table full, ignore 0x%04X", (unsigned)node->cid); return; }
    esp_now_peer_info_t p;
    memset(&p, 0, sizeof p);
    memcpy(p.peer_addr, newmac, 6);
    p.channel = 0; p.ifidx = WIFI_IF_STA; p.encrypt = false;
    const esp_err_t e = esp_now_add_peer(&p);
    if (e != ESP_OK && e != ESP_ERR_ESPNOW_EXIST) {
        ESP_LOGW(TAG, "esp_now_add_peer(%04X): %s", (unsigned)node->cid, esp_err_to_name(e));
    }
    ESP_LOGW(TAG, "peer 0x%04X mac=%02X:%02X:%02X:%02X:%02X:%02X caps=0x%08X bound=%d%s",
             (unsigned)node->cid, newmac[0],newmac[1],newmac[2],newmac[3],newmac[4],newmac[5],
             (unsigned)node->caps, bound_saved ? 1 : 0, is_new ? "（new）" : "");
}

bool nc4_espnow_scan(void)
{
    if (!s_ready) return false;
    uint8_t payload[NC4_DISC_REQ_LEN];
    nc4_disc_req_t r = { .reply_cid = s_cid, .timeout_ms = 500, .force = 0 };
    const size_t plen = nc4_disc_encode_req(payload, sizeof payload, &r);
    if (plen == 0) return false;
    uint8_t frame[32];
    const int n = nc4_pack_into(frame, sizeof frame, 0x100D, 0xFFFF, payload, plen);
    if (n <= 0) return false;
    const bool ok = (now_esp_send_mac(k_bcast, frame, (size_t)n) > 0);
    ESP_LOGI(TAG, "scan 0x100D broadcast reply_cid=0x%04X timeout=500ms → %s",
             (unsigned)s_cid, ok ? "sent" : "fail");
    return ok;
}

static bool now_send_set_master(int idx, uint16_t master)
{
    if (idx < 0 || idx >= NC4_ESPNOW_PEER_MAX) return false;
    uint8_t mac[6]; uint16_t cid; bool valid = false;
    portENTER_CRITICAL(&s_lock);
    if (idx < s_npeers) {
        cid = s_peers[idx].cid; memcpy(mac, s_peers[idx].mac, 6); valid = true;
    }
    portEXIT_CRITICAL(&s_lock);
    if (!valid) return false;
    uint8_t payload[2] = { (uint8_t)(master & 0xFF), (uint8_t)(master >> 8) };
    uint8_t frame[32];
    const int n = nc4_pack_into(frame, sizeof frame, 0x1016, cid, payload, sizeof payload);
    if (n <= 0) return false;
    const bool ok = (now_esp_send_mac(mac, frame, (size_t)n) > 0);
    if (ok) {
        portENTER_CRITICAL(&s_lock);
        s_peers[idx].bound = (master != 0xFFFF);
        portEXIT_CRITICAL(&s_lock);
        if (master != 0xFFFF) now_bound_add(cid);
        else now_bound_remove(cid);
    }
    ESP_LOGI(TAG, "SET_MASTER 0x%04X → peer 0x%04X %s", (unsigned)master, (unsigned)cid,
             ok ? "sent" : "fail");
    return ok;
}

bool nc4_espnow_bind(int idx) { return now_send_set_master(idx, s_cid); }
bool nc4_espnow_unbind(int idx) { return now_send_set_master(idx, 0xFFFF); }

#endif
