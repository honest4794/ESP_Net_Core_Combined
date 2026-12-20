// ESP-NOW transport（主控側）：scan / discover peers / bind (0x1016) / unbind。
// 只喺 CONFIG_NETCORE_WIFI 映像有真 transport；其他 build 返回 stub。
// peer 表係 RAM only（跨重開機嘅 target 持久化未有）。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "nc4.h"
#include "nc4_discovery.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NC4_ESPNOW_PEER_MAX 8

typedef struct {
    uint16_t cid;
    uint8_t  mac[6];
    uint8_t  role;
    uint32_t fw_hash;
    uint32_t app_hash;
    uint32_t caps;
    uint32_t seen_ms;
    bool     bound;
} nc4_espnow_peer_t;

// 主機 boot 時呼叫一次：開 WiFi STA + ESP-NOW，掛 decoder、link "ESPNOW"、RX task。
esp_err_t nc4_espnow_boot(nc4_decoder_t *decoder);
bool      nc4_espnow_ready(void);
int       nc4_espnow_last_error(void);   // 0 / esp_err；boot 階段診斷
int       nc4_espnow_stage(void);        // 內部診斷 stage（99=ready）

int  nc4_espnow_peer_count(void);                      // 已發現（0x100E）peer 數
bool nc4_espnow_peer_get(int idx, nc4_espnow_peer_t *out);
int  nc4_espnow_peer_find(uint16_t cid);               // -1 = 未見

// 收到 0x100E（由 main on_identify_rsp 呼叫）；src_mac 可 NULL（payload 有 mac）。
void nc4_espnow_note_identify_rsp(const nc4_disc_node_t *node, const uint8_t *src_mac);

bool nc4_espnow_scan(void);                            // broadcast 0x100D（reply_cid=自己）
bool nc4_espnow_bind(int idx);                         // send 0x1016 master_cid=自己
bool nc4_espnow_unbind(int idx);                       // send 0x1016 master_cid=0xFFFF

#ifdef __cplusplus
}
#endif
