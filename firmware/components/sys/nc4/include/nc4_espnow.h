// ESP-NOW transport：scan / discover peers / bind (0x1016) / unbind。
// 只喺 CONFIG_NETCORE_WIFI 映像有真 transport；其他 build 返回 stub。
//
// 兩個角色共用同一支 transport：
//   · 主控（control panel）：scan 0x100D → 0x100E 學 peer cid/MAC → bind 0x1016。
//   · 被控（普通 ESP）：收到 0x100D 時用 ctx->send 回 0x100E；回覆位址由
//     decoder 的 master_cid（0x1016）決定。收到任何帶 MAC 的幀都會學返
//     對方嘅 MAC（ESP-NOW 單播一定要有 peer 表項目，唔學就回唔到）。
//
// peer 表（cid/MAC/bound）係 RAM；bound cid、target、channel、enable 寫 NVS。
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

// ── 真機設定（now_setting 頁面）：啟用／頻道／加密／已選 target ──────────
// 值寫 NVS namespace "now"（enabled / channel / encrypt / target），開機讀返。
// enable=0 係軟閘：scan / bind / 回覆全部停（接收 callback 直接丟），
// 硬件／task 照留，隨時可以再開返。
bool nc4_espnow_enabled(void);
bool nc4_espnow_set_enabled(bool on);
int  nc4_espnow_channel(void);                          // 目前 Wi-Fi 主頻道（1..13）
bool nc4_espnow_set_channel(int ch);                    // 改頻道 + 寫 NVS（兩端要同頻道）
bool nc4_espnow_encrypt_on(void);                       // 目前是否加密
bool nc4_espnow_set_encrypt(bool on);                   // 無 PMK/LMK → false（唔扮開咗）

// 選中＝操作對象（remote 頁「選中 = 操作對象」）。target=0xFFFF 未有對象。
uint16_t nc4_espnow_target(void);
bool     nc4_espnow_set_target(uint16_t cid);           // 寫 NVS（0xFFFF 清）
int      nc4_espnow_bound_count(void);                  // peer.bound 數

// 經 ESP-NOW link 單播一條 NC4 command（addr=peer cid）。
// 只送去已識別（scan 過）嘅 peer；peer 未見過 → false（唔會靜靜轉去廣播）。
bool nc4_espnow_send_cmd(uint16_t cid, uint16_t cmd,
                         const uint8_t *payload, size_t len);

// 清走已發現 peer 表（連 hardware peer）＋bound＋target；now_setting「清除」用。
void nc4_espnow_clear_peers(void);

#ifdef __cplusplus
}
#endif
