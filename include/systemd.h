/* Shared Astraction Layer System Integration for the X3D Toggle Project
 *
 * `systemd.h` -Header only
 */

#ifndef SYSTEMD_H
#define SYSTEMD_H

#include "modes.h" // IWYU pragma: keep

extern volatile sig_atomic_t reload_flag;
void init_signals(void);

void notify_ready(void);

void log_shutdown(void);

int unit_enable(void);
int unit_disable(void);
int unit_start(void);
int unit_stop(void);
int unit_start_named(const char *unit);
int unit_stop_named(const char *unit);
int unit_active(void);
int unit_boot_enable(int enable);
int unit_boot_probe(int *enabled, int *known);
int unit_boot_status(int *enabled, int *known);

void runtime_restore(int signum);
void runtime_failsafe(int sig);

#endif // SYSTEMD_H
