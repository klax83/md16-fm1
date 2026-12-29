/**
 * @file plock.h
 * @brief Exact intrusive singly-linked sparse P-Lock store (4,096 nodes, zero tombstones).
 */
#ifndef MD16_PLOCK_H
#define MD16_PLOCK_H

#include "seq_types.h"

#ifdef __cplusplus
extern "C" {
#endif

void     plock_init(PLockStore *s);
bool     plock_set(PLockStore *s, uint8_t pat, uint8_t trk, uint8_t step,
                   uint8_t param_id, uint8_t value);
bool     plock_delete(PLockStore *s, uint8_t pat, uint8_t trk, uint8_t step,
                      uint8_t param_id);
uint16_t plock_clear_step(PLockStore *s, uint8_t pat, uint8_t trk, uint8_t step);
uint32_t plock_apply_step(const PLockStore *s, uint8_t pat, uint8_t trk,
                          uint8_t step, TriggerEvent *ev,
                          uint8_t *out_lfo_s, int8_t *out_lfo_d,
                          int8_t *out_micro_time, uint8_t *out_cond);

#ifdef __cplusplus
}
#endif

#endif /* MD16_PLOCK_H */
