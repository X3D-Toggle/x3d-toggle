/* Per-Process Workload Policy Engine for the X3D Toggle Project
 * `policy.h`
 * Applies deterministic per-process CCD affinity, scheduler class, niceness,
 * and I/O priority without requiring global mode switches.
 */

#ifndef X3D_POLICY_H
#define X3D_POLICY_H

#include "libc.h"

typedef enum {
  POLICY_AFFINITY_NONE = 0,
  POLICY_AFFINITY_CACHE,
  POLICY_AFFINITY_FREQ
} policyAFFINITY;

typedef struct {
  const char *name;
  policyAFFINITY affinity;
  int nice_value;
  int sched_policy;
  int io_class;
  int io_level;
} processPOLICY;

int policy_load(const char *name, processPOLICY *out);
int policy_resolve(const char *cmd, const char *override_name,
                   processPOLICY *out);
int policy_mask_to_bitset(const char *mask_list, uint64_t *words,
                          size_t word_count);
int policy_apply_pid(pid_t pid, const processPOLICY *policy);
int policy_run_command(int argc, char *argv[], int start_arg);

#endif /* X3D_POLICY_H */
