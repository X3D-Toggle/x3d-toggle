/* Telemetry and Status Header for the X3D Toggle Project
 *
 * `status.h` - Header only
 */

#ifndef STATUS_H
#define STATUS_H

#include "error.h" // IWYU pragma: keep
#include "xui.h" // IWYU pragma: keep

typedef struct {
  unsigned long long user, nice, system, idle, iowait, irq, softirq;
} CPUStats;

typedef struct {
  char load[64];
  char clocks[96];
  char temperature[64];
} cpuSTATUS;

typedef struct {
  int irqbalance_active;
  int ananicy_cpp_active;
  int gamemode_renice_active;
} serviceCONFLICTS;

typedef struct {
  int supported;
  int active;
  int partial;
  char ops[64];
} schedEXT_STATE;

typedef struct {
  char d_mode[BUFF_MODE];
  char runtime_state[BUFF_SERVICE];
  char ipc_status[BUFF_STATUS];
  char ebpf_status[BUFF_EBPF];
  char c_mode[BUFF_MODE];
  char ccd_state[BUFF_DISPLAY];
  char st_buff[BUFF_STATE];
  char st_buff_ccd0[BUFF_STATE];
  char st_buff_ccd1[BUFF_STATE];
  char d_buff[BUFF_DMODE];
  char epp[BUFF_EPP];
  char gov[BUFF_GOV];
  char smt[BUFF_SMT];
  char plat[BUFF_PLAT];
  double refresh_interval;
  serviceCONFLICTS conflicts;
  schedEXT_STATE sched_ext;

  const char *d_icon;
  const char *c_icon;
  const char *ccd_icon;
} Status;

void status_init_sysfs(void);
int service_status(Status *st);
void status_detect_conflicts(serviceCONFLICTS *out);
int status_parse_gamemode_renice_file(const char *path, int *found_out,
                                      int *renice_out);
void status_detect_sched_ext(schedEXT_STATE *out);
int status_sched_ext_bypass_bore(void);
int status_parse_proc_sched_ext_enabled(const char *buf);
const char *diag_ebpf(void);
void stats(CPUStats *stats);
double status_cpu(const CPUStats *prev, const CPUStats *curr);
int status_cpu_snapshot(double load_percent, cpuSTATUS *out);

int cli_status_dialog(int argc, char *argv[]);
int cli_status_monitor(int argc, char *argv[]);
int cli_status_owl(int argc, char *argv[]);
int cli_status_watch(int argc, char *argv[]);

#endif // STATUS_H
