/* CPPC Subsystem Header for the X3D Toggle Project 
 * `cppc.h` - Header only
 */
#ifndef CPPC_H
#define CPPC_H

#include "libc.h"

#define CPPC_TRANSACTION_MAX 256
#define CPPC_PATH_MAX 160
#define CPPC_VALUE_MAX 64

typedef int (*cppcREAD_FN)(void *context, const char *path, char *out,
                           size_t out_size);
typedef int (*cppcWRITE_FN)(void *context, const char *path,
                            const char *value);

typedef struct {
  char path[CPPC_TRANSACTION_MAX][CPPC_PATH_MAX];
  char previous[CPPC_TRANSACTION_MAX][CPPC_VALUE_MAX];
  size_t count;
} cppcTRANSACTION;

int cppc_boost(int enable);
int cppc_tdp(int watts);
int cppc_perf(int val);
int cppc_epp(const char *val);
int cppc_ccd(int ccd, const char *val);
int cppc_pstate(const char *val);
int cppc_governor(const char *val);
int cppc_prefcore(int enable);
int cppc_restore(void);
int cppc_dynamic_epp(int enable, cppcTRANSACTION *transaction);
int cppc_floor_frequency(const char *cpu, long khz,
                         cppcTRANSACTION *transaction);
int cppc_floor_frequency_status(char *out, size_t out_size);
int cppc_rollback(cppcTRANSACTION *transaction);
void cppc_transaction_clear(cppcTRANSACTION *transaction);
void cppc_io_override(cppcREAD_FN read_fn, cppcWRITE_FN write_fn,
                      void *context);
void cppc_io_reset(void);

int cli_cppc_perf(int argc, char *argv[]);
int cli_cppc_bal(int argc, char *argv[]);
int cli_cppc_eco(int argc, char *argv[]);
int cli_cppc_power(int argc, char *argv[]);
int cli_cppc_epp(int argc, char *argv[]);
int cli_cppc_raw(int argc, char *argv[]);
int cli_cppc_mode(int argc, char *argv[]);
int cli_cppc_target(int argc, char *argv[]);
int cli_cppc_governor(int argc, char *argv[]);
int cli_cppc_prefcore(int argc, char *argv[]);
int cli_cppc_dynamic_epp(int argc, char *argv[]);
int cli_cppc_floor_frequency(int argc, char *argv[]);

#endif // CPPC_H
