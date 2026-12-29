/**
 * @file kit.h
 * @brief Kit management, factory 16-track Machinedrum kit, Control All & atomic RELOAD KIT.
 */
#ifndef MD16_KIT_H
#define MD16_KIT_H

#include "seq_types.h"
#include "../dsp/dsp_engine.h"

#ifdef __cplusplus
extern "C" {
#endif

void kit_init_factory(Kit *k);
void kit_init_preset(Kit *k, uint8_t preset_id);
void kit_manager_init(KitManager *km);
uint32_t kit_eval_step_params(const KitManager *km, const PLockStore *pl,
                              const Pattern *pat_obj, uint8_t pat, uint8_t trk,
                              uint8_t step, TriggerEvent *ev,
                              uint8_t *lfo_s, int8_t *lfo_d,
                              int8_t *micro_time, uint8_t *cond);
bool kit_reload_atomic(KitManager *km, TriggerSPSC *tq);

#ifdef __cplusplus
}
#endif

#endif /* MD16_KIT_H */
