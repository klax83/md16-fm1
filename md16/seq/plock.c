/**
 * @file plock.c
 * @brief Intrusive singly-linked sparse P-Lock store (O(1) early-out, O(1) free-list).
 */
#include "plock.h"
#include <string.h>

static inline uint16_t plock_make_key(uint8_t pat, uint8_t trk, uint8_t step) {
    return (uint16_t)(((uint16_t)(pat & 0x0FU) << 10) |
                      ((uint16_t)(trk & 0x0FU) << 6)  |
                      (uint16_t)(step & 0x3FU));
}

static inline uint32_t plock_bucket(uint16_t key) {
    uint32_t x = key;
    x = ((x >> 7) ^ x) * 0x45d9f3bU;
    return (x ^ (x >> 11)) & (PLOCK_BUCKET_COUNT - 1U);
}

void plock_init(PLockStore *s) {
    memset(s->step_bitmap, 0, sizeof(s->step_bitmap));
    for (uint32_t i = 0; i < PLOCK_BUCKET_COUNT; ++i) {
        s->bucket_head[i] = PLOCK_NIL;
    }
    for (uint32_t i = 0; i < PLOCK_POOL_SIZE - 1U; ++i) {
        s->pool[i].next = (uint16_t)(i + 1U);
    }
    s->pool[PLOCK_POOL_SIZE - 1U].next = PLOCK_NIL;
    s->free_head  = 0U;
    s->used_count = 0U;
}

bool plock_set(PLockStore *s, uint8_t pat, uint8_t trk, uint8_t step,
               uint8_t param_id, uint8_t value) {
    if (pat >= 16U || trk >= 16U || step >= 64U || param_id >= PL_PARAM_COUNT) {
        return false;
    }
    const uint16_t key = plock_make_key(pat, trk, step);
    const uint32_t b   = plock_bucket(key);
    /* Preserve full 8-bit packed (cnt:4|time:4) for PL_RTRG; 7-bit for all others */
    const uint8_t stored_val = (param_id == PL_RTRG) ? value : (uint8_t)(value & 0x7FU);

    /* Update existing node in-place if present */
    uint16_t idx = s->bucket_head[b];
    while (idx != PLOCK_NIL) {
        if (s->pool[idx].key == key && s->pool[idx].param_id == param_id) {
            s->pool[idx].value = stored_val;
            return true;
        }
        idx = s->pool[idx].next;
    }

    /* Pop free node in O(1) */
    if (s->free_head == PLOCK_NIL) return false;
    uint16_t node_idx = s->free_head;
    s->free_head = s->pool[node_idx].next;

    s->pool[node_idx].key      = key;
    s->pool[node_idx].param_id = param_id;
    s->pool[node_idx].value    = stored_val;
    s->pool[node_idx].next     = s->bucket_head[b];
    s->bucket_head[b]          = node_idx;
    s->used_count++;
    s->step_bitmap[pat][trk] |= (1ULL << step);
    return true;
}

bool plock_delete(PLockStore *s, uint8_t pat, uint8_t trk, uint8_t step,
                  uint8_t param_id) {
    if (pat >= 16U || trk >= 16U || step >= 64U) return false;
    const uint16_t key = plock_make_key(pat, trk, step);
    const uint32_t b   = plock_bucket(key);

    uint16_t prev = PLOCK_NIL;
    uint16_t cur  = s->bucket_head[b];
    bool deleted  = false;
    bool any_left = false;

    while (cur != PLOCK_NIL) {
        uint16_t nxt = s->pool[cur].next;
        if (s->pool[cur].key == key) {
            if (!deleted && s->pool[cur].param_id == param_id) {
                if (prev == PLOCK_NIL) s->bucket_head[b] = nxt;
                else                   s->pool[prev].next = nxt;
                s->pool[cur].next = s->free_head;
                s->free_head = cur;
                s->used_count--;
                deleted = true;
                cur = nxt;
                continue;
            } else {
                any_left = true;
            }
        }
        prev = cur;
        cur  = nxt;
    }

    if (deleted && !any_left) {
        s->step_bitmap[pat][trk] &= ~(1ULL << step);
    }
    return deleted;
}

uint16_t plock_clear_step(PLockStore *s, uint8_t pat, uint8_t trk, uint8_t step) {
    if (pat >= 16U || trk >= 16U || step >= 64U) return 0U;
    if (((s->step_bitmap[pat][trk] >> step) & 1ULL) == 0ULL) return 0U;

    const uint16_t key = plock_make_key(pat, trk, step);
    const uint32_t b   = plock_bucket(key);
    uint16_t prev      = PLOCK_NIL;
    uint16_t cur       = s->bucket_head[b];
    uint16_t removed   = 0U;

    while (cur != PLOCK_NIL) {
        uint16_t nxt = s->pool[cur].next;
        if (s->pool[cur].key == key) {
            if (prev == PLOCK_NIL) s->bucket_head[b] = nxt;
            else                   s->pool[prev].next = nxt;
            s->pool[cur].next = s->free_head;
            s->free_head = cur;
            s->used_count--;
            removed++;
        } else {
            prev = cur;
        }
        cur = nxt;
    }
    s->step_bitmap[pat][trk] &= ~(1ULL << step);
    return removed;
}

uint32_t plock_apply_step(const PLockStore *s, uint8_t pat, uint8_t trk,
                          uint8_t step, TriggerEvent *ev,
                          uint8_t *out_lfo_s, int8_t *out_lfo_d,
                          int8_t *out_micro_time, uint8_t *out_cond) {
    if (!s || pat >= 16U || trk >= 16U || step >= 64U) return 0U;
    if (((s->step_bitmap[pat][trk] >> step) & 1ULL) == 0ULL) {
        return 0U;
    }
    const uint16_t target = plock_make_key(pat, trk, step);
    uint16_t idx = s->bucket_head[plock_bucket(target)];
    uint32_t mask = 0U;

    while (idx != PLOCK_NIL) {
        const PLockNode *n = &s->pool[idx];
        if (n->key == target) {
            const uint8_t id = n->param_id;
            if (id < 8U) {
                ev->params[id] = n->value;
            } else if (id == PL_VOL) {
                ev->vol = n->value;
            } else if (id == PL_PAN) {
                ev->pan = (int8_t)n->value - 64;
            } else if (id == PL_FLTW) {
                ev->fltw = n->value;
            } else if (id == PL_RTRG) {
                ev->retrig_cnt  = (n->value >> 4) & 0x0FU;
                ev->retrig_time = (uint8_t)((n->value & 0x0FU) + 1U);
            } else if (id == PL_LFO_S && out_lfo_s) {
                *out_lfo_s = n->value;
            } else if (id == PL_LFO_D && out_lfo_d) {
                *out_lfo_d = (int8_t)n->value - 64;
            } else if (id == PL_AM_D) {
                ev->am_depth_freq = (uint8_t)((ev->am_depth_freq & 0x0FU) | ((n->value >> 3) << 4));
            } else if (id == PL_AM_F) {
                ev->am_depth_freq = (uint8_t)((ev->am_depth_freq & 0xF0U) | (n->value >> 3));
            } else if (id == PL_EQF) {
                ev->eq_freq_gain = (uint8_t)((ev->eq_freq_gain & 0x0FU) | ((n->value >> 3) << 4));
            } else if (id == PL_EQG) {
                ev->eq_freq_gain = (uint8_t)((ev->eq_freq_gain & 0xF0U) | (n->value >> 3));
            } else if (id == PL_MICRO_TIME && out_micro_time) {
                *out_micro_time = (int8_t)n->value - 64;
            } else if (id == PL_COND && out_cond) {
                *out_cond = n->value;
            }
            if (id < PL_PARAM_COUNT) mask |= (1UL << id);
        }
        idx = n->next;
    }
    return mask;
}
