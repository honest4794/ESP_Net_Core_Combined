// nc_mode_state.c — mode schedule publisher（seqlock）＋ subscriber mirror。
#include "nc_mode_state.h"

#include <stdatomic.h>
#include <string.h>

static _Atomic uint32_t s_seq;
static nc_mode_state_t  s_state;

void nc_mode_state_reset(void)
{
    atomic_store_explicit(&s_seq, 0, memory_order_release);
    memset(&s_state, 0, sizeof s_state);
}

void nc_mode_state_publish(const nc_mode_state_t *st)
{
    if (st == NULL) {
        return;
    }
    const uint32_t seq = atomic_load_explicit(&s_seq, memory_order_relaxed);
    // writer 獨佔；奇數 = 寫緊。
    atomic_store_explicit(&s_seq, seq + 1u, memory_order_relaxed);
    atomic_thread_fence(memory_order_release);
    nc_mode_state_t copy = *st;
    copy.seq = seq + 2u;
    s_state = copy;
    atomic_store_explicit(&s_seq, seq + 2u, memory_order_release);
}

bool nc_mode_state_get(nc_mode_state_t *out)
{
    if (out == NULL) {
        return false;
    }
    for (int tries = 0; tries < 2000; tries++) {
        const uint32_t s1 = atomic_load_explicit(&s_seq, memory_order_acquire);
        if ((s1 & 1u) != 0u) {
            continue;
        }
        nc_mode_state_t tmp = s_state;
        atomic_thread_fence(memory_order_acquire);
        const uint32_t s2 = atomic_load_explicit(&s_seq, memory_order_acquire);
        if (s1 == s2) {
            tmp.seq = s1;
            *out = tmp;
            return true;
        }
    }
    return false;
}

void nc_mode_mirror_init(nc_mode_mirror_t *m)
{
    if (m != NULL) {
        memset(m, 0, sizeof *m);
    }
}

static void mirror_copy_next(nc_mode_mirror_t *m, const nc_mode_state_t *st)
{
    const bool valid = ((st->flags & NC_MODE_STATE_NEXT_VALID) != 0u) &&
                       st->next_mode != 0u;
    m->next_mode = valid ? st->next_mode : 0u;
    m->next_steps_total = valid ? st->next_steps_total : 0u;
    m->next_token = valid ? st->next_token : 0u;
    m->next_valid = valid ? 1u : 0u;
}

static uint32_t mirror_advance(nc_mode_mirror_t *m)
{
    if (!m->next_valid || m->next_mode == 0u) {
        return 0;
    }
    m->token = m->next_token;
    m->mode = m->next_mode;
    m->steps_total = m->next_steps_total;
    m->step = 0;
    m->next_mode = 0;
    m->next_steps_total = 0;
    m->next_token = 0;
    m->next_valid = 0;
    m->end_reported = 0;
    return NC_MODE_MIRROR_EV_ADVANCE;
}

uint32_t nc_mode_mirror_sync(nc_mode_mirror_t *m, const nc_mode_state_t *st)
{
    if (m == NULL || st == NULL) {
        return 0;
    }
    uint32_t ev = 0;
    if (!m->initialized) {
        m->seen_seq = st->seq;
        m->token = st->token;
        m->mode = st->mode;
        m->step = st->step;
        m->steps_total = st->steps_total;
        m->frame_ms = st->frame_ms;
        m->play_state = st->play_state;
        m->on_end = st->on_end;
        mirror_copy_next(m, st);
        m->initialized = true;
        return NC_MODE_MIRROR_EV_INIT;
    }
    if (st->seq == m->seen_seq) {
        return 0;
    }
    m->seen_seq = st->seq;

    const uint8_t old_state = m->play_state;

    // manager 冇 current mode：熄燈／fallback。
    if (st->mode == 0u) {
        const bool had = (m->mode != 0u);
        m->token = st->token;
        m->mode = 0;
        m->step = 0;
        m->steps_total = 0;
        m->next_mode = 0;
        m->next_steps_total = 0;
        m->next_token = 0;
        m->next_valid = 0;
        m->end_reported = 0;
        m->frame_ms = st->frame_ms;
        m->play_state = st->play_state;
        m->on_end = st->on_end;
        if (had) {
            // 只有真正由 active → 冇 mode 先算 STOP／RESYNC。manager 每 tick 都
            // publish，唔可以每 tick 重發 event（會令 subscriber 每 tick 寫 log）。
            ev |= NC_MODE_MIRROR_EV_STOP | NC_MODE_MIRROR_EV_RESYNC;
        }
        if (old_state != m->play_state) {
            ev |= NC_MODE_MIRROR_EV_STATE;
        }
        return ev;
    }

    if (m->token == st->token) {
        if (m->mode != st->mode) {
            // 同 token 但 manager 換了 mode：當 manager 為準（唔會重複 reset 同 token）。
            m->mode = st->mode;
            m->step = st->step;
            m->steps_total = st->steps_total;
            m->end_reported = 0;
            ev |= NC_MODE_MIRROR_EV_RESYNC;
        } else {
            m->steps_total = st->steps_total;
        }
        const uint16_t old_next = m->next_mode;
        const uint32_t old_next_token = m->next_token;
        const uint32_t old_next_total = m->next_steps_total;
        const uint8_t old_next_valid = m->next_valid;
        mirror_copy_next(m, st);
        if (old_next != m->next_mode ||
            old_next_token != m->next_token ||
            old_next_total != m->next_steps_total ||
            old_next_valid != m->next_valid) {
            ev |= NC_MODE_MIRROR_EV_NEXT;
        }
    } else if (m->token == st->token + 1u) {
        // local 自己已經 advance 一格，manager 未追上；保持 local current，
        // 唔好將 manager 的 next（= local current）當成再下一個。
        // 只更新 frame_ms／state。
    } else {
        // manager 跑前／跳咗／reset：跟 manager current。
        m->token = st->token;
        m->mode = st->mode;
        m->step = st->step;
        m->steps_total = st->steps_total;
        m->end_reported = 0;
        mirror_copy_next(m, st);
        ev |= NC_MODE_MIRROR_EV_RESYNC;
    }

    if (m->frame_ms != st->frame_ms) {
        m->frame_ms = st->frame_ms;
        ev |= NC_MODE_MIRROR_EV_STATE;
    }
    if (m->play_state != st->play_state) {
        m->play_state = st->play_state;
        ev |= NC_MODE_MIRROR_EV_STATE;
    }
    if (m->on_end != st->on_end) {
        m->on_end = st->on_end;
        ev |= NC_MODE_MIRROR_EV_STATE;
    }

    // local 已到頂，下一個資料啱啱有；即刻自己 advance（如果係 playing）。
    if (!m->follow_observed &&
        m->token == st->token && m->mode == st->mode &&
        m->play_state == NC_MODE_PLAY_PLAYING &&
        m->steps_total > 0u && m->step >= m->steps_total &&
        m->next_valid && m->next_mode != 0u) {
        ev |= mirror_advance(m);
    }
    return ev;
}

uint32_t nc_mode_mirror_step(nc_mode_mirror_t *m, uint32_t n)
{
    if (m == NULL || n == 0u || !m->initialized) {
        return 0;
    }
    if (m->follow_observed) {
        return 0;              // LVGL mirror：step 只跟 manager；唔用 elapsed advance
    }
    if (m->mode == 0u || m->play_state != NC_MODE_PLAY_PLAYING) {
        return 0;
    }
    if (m->steps_total == 0u) {
        m->step += n;
        return 0;
    }
    uint32_t ev = 0;
    uint32_t left = n;
    while (left > 0u) {
        if (m->step >= m->steps_total) {
            if (m->next_valid && m->next_mode != 0u) {
                ev |= mirror_advance(m);
                continue;           // 剩餘 steps 可以去新 instance
            }
            m->step = m->steps_total;
            if (!m->end_reported) {
                m->end_reported = 1u;
                ev |= NC_MODE_MIRROR_EV_END;
            }
            break;
        }
        const uint32_t room = m->steps_total - m->step;
        if (left < room) {
            m->step += left;
            left = 0;
        } else {
            m->step = m->steps_total;
            left -= room;
        }
        // 做完「最後一步」就要喺同一次 call 決定係 advance 定等
        // manager（唔好等下一次 step 先轉）。
        if (m->step >= m->steps_total) {
            if (m->next_valid && m->next_mode != 0u) {
                ev |= mirror_advance(m);
            } else if (!m->end_reported) {
                m->end_reported = 1u;
                ev |= NC_MODE_MIRROR_EV_END;
                left = 0;
            } else {
                left = 0;
            }
        }
    }
    return ev;
}

bool nc_mode_mirror_reconcile_step(nc_mode_mirror_t *m, const nc_mode_state_t *st)
{
    if (m == NULL || st == NULL || !m->initialized) {
        return false;
    }
    if (st->mode == 0u || st->token != m->token || st->mode != m->mode) {
        return false;
    }
    uint32_t step = st->step;
    if (st->steps_total > 0u && step > st->steps_total) {
        step = st->steps_total;
    }
    if (m->step != step) {
        m->step = step;
        m->end_reported = 0u;
    }
    return true;
}
