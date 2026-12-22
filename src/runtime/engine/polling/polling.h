#ifndef X3D_POLLING_H
#define X3D_POLLING_H

#include "libc.h"
#include "status.h"

#define POLLING_EBPF_COOLDOWN_MS 400L

bool detect_game(void);
int detect_game_policy(void);
int detect_process_rule_policy(void);
int polling_ebpf_eval_due(int force_now, int timer_due, int pending,
                          long elapsed_since_eval_ms, long cooldown_ms);
void polling_run_policy(CPUStats *p_stat, CPUStats *c_stat, char *current,
                        char *target, int process_policy);
void polling_hysteresis_reset(void);
void polling_hysteresis_pending_reset(void);
int polling_load_estimate(double *out);
int polling_hysteresis_step_at(double load, int process_policy,
                               const char *current, long long now_ms,
                               char *target, size_t target_size);

#endif // X3D_POLLING_H
