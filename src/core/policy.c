/* Per-Process Workload Policy Engine for the X3D Toggle Project
 * `policy.c`
 * Implements deterministic per-process affinity, scheduler class, nice,
 * and I/O priority profiles (`gaming`, `unrestricted`, `frequency`,
 * `workstation`) using internal `libc.h` syscalls only.
 */

#include "policy.h"

#include "affinity.h"
#include "ccd.h"
#include "config.h"
#include "error.h"
#include "ipc.h"
#include "profiles.h"
#include "sysfs.h"
#include "xui.h"

static const char *cmd_basename(const char *cmd) {
  if (!cmd)
    return "";
  const char *slash = strrchr(cmd, '/');
  return slash ? slash + 1 : cmd;
}

int policy_load(const char *name, processPOLICY *out) {
  if (!name || !out)
    return ERR_INVALID_ARGS;

  if (strcasecmp(name, "gaming") == 0 || strcasecmp(name, "cache") == 0) {
    out->name = "gaming";
    out->affinity = POLICY_AFFINITY_CACHE;
    out->nice_value = -5;
    out->sched_policy = SCHED_OTHER;
    out->io_class = IOPRIO_CLASS_BE;
    out->io_level = 0;
    return ERR_SUCCESS;
  }
  if (strcasecmp(name, "unrestricted") == 0) {
    out->name = "unrestricted";
    out->affinity = POLICY_AFFINITY_NONE;
    out->nice_value = -1;
    out->sched_policy = SCHED_OTHER;
    out->io_class = IOPRIO_CLASS_BE;
    out->io_level = 0;
    return ERR_SUCCESS;
  }
  if (strcasecmp(name, "frequency") == 0 ||
      strcasecmp(name, "performance") == 0) {
    out->name = "frequency";
    out->affinity = POLICY_AFFINITY_FREQ;
    out->nice_value = 0;
    out->sched_policy = SCHED_OTHER;
    out->io_class = IOPRIO_CLASS_BE;
    out->io_level = 0;
    return ERR_SUCCESS;
  }
  if (strcasecmp(name, "workstation") == 0) {
    out->name = "workstation";
    out->affinity = POLICY_AFFINITY_FREQ;
    out->nice_value = 5;
    out->sched_policy = SCHED_BATCH;
    out->io_class = IOPRIO_CLASS_BE;
    out->io_level = 4;
    return ERR_SUCCESS;
  }
  return ERR_INVALID_ARGS;
}

int policy_resolve(const char *cmd, const char *override_name,
                   processPOLICY *out) {
  if (!out)
    return ERR_INVALID_ARGS;
  if (override_name && override_name[0])
    return policy_load(override_name, out);

  const char *base = cmd_basename(cmd);
  int partition = 0;
  if (base[0] && profiles_rule_route(base, &partition) == ERR_SUCCESS) {
    if (partition == 2)
      return policy_load("frequency", out);
    if (partition == 1)
      return policy_load("gaming", out);
  }
  RuntimeConfig local_cfg;
  config_load(&local_cfg);
  if (local_cfg.process_default_policy[0] &&
      policy_load(local_cfg.process_default_policy, out) == ERR_SUCCESS)
    return ERR_SUCCESS;
  return policy_load("gaming", out);
}

int policy_mask_to_bitset(const char *mask_list, uint64_t *words,
                          size_t word_count) {
  if (!mask_list || !words || word_count == 0)
    return 0;
  memset(words, 0, sizeof(uint64_t) * word_count);
  size_t max_cpus = word_count * 64;
  int count = 0;
  const char *p = mask_list;
  while (*p) {
    while (*p == ' ' || *p == ',' || *p == '\t')
      p++;
    if (!*p)
      break;
    char *end = NULL;
    long lo = strtol(p, &end, 10);
    if (end == p || lo < 0)
      return -1;
    long hi = lo;
    if (*end == '-') {
      p = end + 1;
      hi = strtol(p, &end, 10);
      if (end == p || hi < lo)
        return -1;
    }
    for (long cpu = lo; cpu <= hi && (size_t)cpu < max_cpus; cpu++) {
      words[(size_t)cpu / 64] |= (1ULL << ((unsigned int)cpu % 64));
      count++;
    }
    p = end;
    if (*p == ',')
      p++;
  }
  return count;
}

int policy_apply_pid(pid_t pid, const processPOLICY *policy) {
  if (!policy || pid < 0)
    return ERR_INVALID_ARGS;

  if (policy->affinity != POLICY_AFFINITY_NONE) {
    char cache_mask[128] = {0};
    char freq_mask[128] = {0};
    int ccd1_start = 0, total_cores = 0;
    if (ccd(cache_mask, &ccd1_start, &total_cores) == ERR_SUCCESS) {
      const char *chosen = cache_mask;
      if (policy->affinity == POLICY_AFFINITY_FREQ) {
        if (ccd_freq_mask(freq_mask, sizeof(freq_mask)) == ERR_SUCCESS &&
            freq_mask[0])
          chosen = freq_mask;
      }
      uint64_t bits[16];
      if (policy_mask_to_bitset(chosen, bits, 16) > 0) {
        if (affinity_set(pid, sizeof(bits), bits) != 0)
          return ERR_AFFINITY;
      }
    }
  }

  struct sched_param sp;
  memset(&sp, 0, sizeof(sp));
  if (sched_setscheduler(pid, policy->sched_policy, &sp) != 0) {
    if (errno != EPERM && errno != EACCES)
      return ERR_HW;
  }

  if (setpriority(PRIO_PROCESS, (unsigned int)pid, policy->nice_value) != 0) {
    /* Raising priority (negative nice) requires CAP_SYS_NICE/root; keep
     * user-launched workloads running cleanly when unprivileged. */
    if (errno != EPERM && errno != EACCES)
      return ERR_HW;
  }

  int ioprio = IOPRIO_PRIO_VALUE(policy->io_class, policy->io_level);
  if (ioprio_set(IOPRIO_WHO_PROCESS, (int)pid, ioprio) != 0) {
    if (errno != EPERM && errno != EACCES)
      return ERR_HW;
  }

  return ERR_SUCCESS;
}

int policy_run_command(int argc, char *argv[], int start_arg) {
  RuntimeConfig run_cfg;
  config_load(&run_cfg);
  const char *profile_override = NULL;
  int global_mode = run_cfg.process_global_mode ? 1 : 0;
  int no_irq = run_cfg.process_no_irq ? 1 : 0;
  int idx = start_arg;

  while (idx < argc && argv[idx] && argv[idx][0] == '-') {
    if (strcmp(argv[idx], "--") == 0) {
      idx++;
      break;
    }
    if ((strcmp(argv[idx], "--profile") == 0 || strcmp(argv[idx], "-p") == 0) &&
        idx + 1 < argc) {
      profile_override = argv[idx + 1];
      idx += 2;
      continue;
    }
    if (strncmp(argv[idx], "--profile=", 10) == 0) {
      profile_override = argv[idx] + 10;
      idx++;
      continue;
    }
    if (strcmp(argv[idx], "--global") == 0) {
      global_mode = 1;
      idx++;
      continue;
    }
    if (strcmp(argv[idx], "--no-irq") == 0) {
      no_irq = 1;
      idx++;
      continue;
    }
    break;
  }

  if (idx >= argc || !argv[idx]) {
    journal_error(
        ERR_SYNTAX,
        "Usage: x3d-toggle run [--profile gaming|unrestricted|frequency|workstation] [--global] [--no-irq] <CMD> [ARGS...]");
    return ERR_SYNTAX;
  }

  processPOLICY policy;
  if (policy_resolve(argv[idx], profile_override, &policy) != ERR_SUCCESS) {
    journal_error(
        ERR_INVALID_ARGS,
        "Unknown profile '%s' (expected: gaming, unrestricted, frequency, workstation)",
        profile_override ? profile_override : "");
    return ERR_INVALID_ARGS;
  }

  if (!global_mode) {
    int rc = policy_apply_pid(0, &policy);
    if (rc != ERR_SUCCESS)
      journal_warn(rc, policy.name);
    execvp(argv[idx], &argv[idx]);
    journal_error(ERR_IO, argv[idx]);
    return ERR_IO;
  }

  printf_step("${HAMMER} Launching '%s' (profile: %s, global wrapper)",
              argv[idx], policy.name);
  (void)socket_send("SET_WRAPPER 1", NULL, 0);
  if (no_irq)
    (void)socket_send("SET_MODE cache --no-irq", NULL, 0);
  udelay(1000);

  pid_t pid = fork();
  if (pid < 0) {
    (void)socket_send("SET_WRAPPER 0", NULL, 0);
    journal_error(ERR_IO, "Failed to fork for wrapped execution");
    return ERR_IO;
  }
  if (pid == 0) {
    (void)policy_apply_pid(0, &policy);
    execvp(argv[idx], &argv[idx]);
    journal_error(ERR_IO, argv[idx]);
    _exit(127);
  }

  int status = 0;
  (void)waitpid(pid, &status, 0);
  (void)socket_send("SET_WRAPPER 0", NULL, 0);

  if (WIFEXITED(status))
    return WEXITSTATUS(status);
  if (WIFSIGNALED(status))
    return 128 + WTERMSIG(status);
  return ERR_SUCCESS;
}
