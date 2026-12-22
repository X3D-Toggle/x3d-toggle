/* Polling Logic for the X3D Toggle Project
 * `x3d-polling.c`
 * Polling Detection Heuristics Logic for detecting games on system.
 * Acts as a fallback if the eBPF module fails to load or is unsupported.
 */

#include "polling.h"
#include "games.h"
#include "modes.h"
#include "affinity.h"
#include "profiles.h"
#include "status.h"
#include "steam.h"
#include "xui.h"

#define _POSIX_C_SOURCE 202405L

extern volatile int active_override;
extern volatile int wrapper_lock;
extern RuntimeConfig cfg;
extern gamelist gl;

typedef struct {
  int cache_samples;
  int frequency_samples;
  long long last_transition_ms;
  long long last_sample_ms;
  long long last_stat_ms;
  double estimate;
  int initialized;
} HysteresisState;

static HysteresisState hysteresis;

static int monotonic_ms(long long *out) {
  struct timespec now;
  if (!out || clock_gettime(CLOCK_MONOTONIC, &now) != 0)
    return -1;
  *out = (long long)now.tv_sec * 1000LL +
         (long long)now.tv_nsec / 1000000LL;
  return 0;
}

static void reset_counters(void) {
  hysteresis.cache_samples = 0;
  hysteresis.frequency_samples = 0;
}

int polling_load_estimate(double *out) {
  if (!out)
    return ERR_INVALID_ARGS;
  if (!hysteresis.initialized)
    return ERR_UNSUPPORTED;
  *out = hysteresis.estimate;
  return ERR_SUCCESS;
}

void polling_hysteresis_reset(void) {
  memset(&hysteresis, 0, sizeof(hysteresis));
}

void polling_hysteresis_pending_reset(void) { reset_counters(); }

int polling_ebpf_eval_due(int force_now, int timer_due, int pending,
                          long elapsed_since_eval_ms, long cooldown_ms) {
  if (force_now || timer_due)
    return 1;
  if (pending && elapsed_since_eval_ms >= cooldown_ms)
    return 1;
  return 0;
}

static int parse_pid(const char *text) {
  char *end = NULL;
  long value = strtol(text, &end, 10);
  if (!text[0] || !end || *end != '\0' || value <= 0 || value > INT_MAX)
    return -1;
  return (int)value;
}

static int apply_process_rule(const char *pid_str, const char *process,
                              int *rule_partition) {
  if (!rule_partition || !process || !process[0])
    return 0;
  int partition = 0;
  int pid = parse_pid(pid_str);
  if (pid <= 0 ||
      profiles_rule_route(process, &partition) != ERR_SUCCESS ||
      affinity_partition(pid, partition) != ERR_SUCCESS)
    return 0;
  *rule_partition = partition;
  return 1;
}

static int scan_pid(const char *pid_str, int *rule_partition, int rules_only) {
  char path[256], buf[16384];
  int check_rules = rule_partition && profiles_rule_count() > 0;

  if (rule_partition)
    *rule_partition = 0;
  if (check_rules) {
    printf_sn(path, sizeof(path), "/proc/%s/comm", pid_str);
    int comm_fd = open(path, O_RDONLY);
    if (comm_fd >= 0) {
      ssize_t count = read(comm_fd, buf, sizeof(buf) - 1);
      close(comm_fd);
      if (count > 0) {
        buf[count] = '\0';
        char *end = strchr(buf, '\n');
        if (end)
          *end = '\0';
        if (apply_process_rule(pid_str, buf, rule_partition))
          return 1;
      }
    }
  }

  if (rules_only)
    return 0;

  if (gl.count > 0) {
    printf_sn(path, sizeof(path), "/proc/%s/cmdline", pid_str);
    int fd = open(path, O_RDONLY);
    if (fd >= 0) {
      ssize_t n = read(fd, buf, sizeof(buf) - 1);
      close(fd);
      if (n > 0) {
        buf[n] = '\0';
        char *executable = buf;
        char *argument_end = NULL;
        for (ssize_t index = 0; index < n; index++) {
          if (buf[index] == '\0') {
            argument_end = buf + index;
            break;
          }
        }
        if (check_rules && argument_end && argument_end > executable) {
          size_t length = (size_t)(argument_end - executable);
          if (length >= sizeof(path))
            length = sizeof(path) - 1;
          memcpy(path, executable, length);
          path[length] = '\0';
          char *basename = strrchr(path, '/');
          basename = basename ? basename + 1 : path;
          if (basename[0] &&
              apply_process_rule(pid_str, basename, rule_partition))
            return 1;
        }
        for (ssize_t i = 0; i < n; i++)
          if (buf[i] == '\0')
            buf[i] = ' ';
        if (games_match(&gl, buf))
          return true;
      }
    }
  }

  /* GameMode detection: process has libgamemodeauto.so in its maps */
  printf_sn(path, sizeof(path), "/proc/%s/maps", pid_str);
  int maps_fd = open(path, O_RDONLY);
  if (maps_fd >= 0) {
    ssize_t n;
    while ((n = read(maps_fd, buf, sizeof(buf) - 1)) > 0) {
      buf[n] = '\0';
      if (strstr(buf, "libgamemodeauto.so")) {
        close(maps_fd);
        return true;
      }
    }
    close(maps_fd);
  }

  /* Steam detection: process has SteamAppId set in its environment.
   * This covers Steam games launched without gamemoderun.
   * The Steam client itself never has SteamAppId, and we also guard
   * against known Steam infrastructure process names (steamwebhelper,
   * reaper, pressure-vessel, etc.) in scan_pid_steam(). */
  if (scan_pid_steam(pid_str))
    return true;

  return false;
}

static int detect_policy_internal(int rules_only) {
  int fd = open("/proc", O_RDONLY);
  if (fd < 0)
    return 0;

  char buf[1024];
  int nread;
  struct linux_dirent64 *d;
  int found_partition = 0;

  while ((nread = getdents64(fd, (struct linux_dirent64 *)buf, sizeof(buf))) >
         0) {
    for (int bpos = 0; bpos < nread;) {
      d = (struct linux_dirent64 *)(buf + bpos);
      char c = d->d_name[0];
      if (c >= '0' && c <= '9') {
        int rule_partition = 0;
        if (scan_pid(d->d_name, &rule_partition, rules_only)) {
          if (rule_partition == 2) {
            found_partition = 2;
            break;
          }
          found_partition = 1;
        }
      }
      bpos += d->d_reclen;
    }
    if (found_partition == 2)
      break;
  }

  close(fd);
  return found_partition;
}

bool detect_game(void) { return detect_policy_internal(0) != 0; }

int detect_game_policy(void) { return detect_policy_internal(0); }

int detect_process_rule_policy(void) {
  return profiles_rule_count() > 0 ? detect_policy_internal(1) : 0;
}

static int desired_mode(double load, int process_policy, const char *current,
                        char *desired) {
  if (process_policy == 1) {
    printf_sn(desired, 32, "cache");
    return ERR_SUCCESS;
  }
  if (process_policy == 2) {
    printf_sn(desired, 32, "frequency");
    return ERR_SUCCESS;
  }
  if (strcmp(cfg.fallback_profile, "cache") != 0) {
    const char *fallback = strcmp(cfg.fallback_profile, "dual") == 0
                               ? "dual"
                               : "frequency";
    printf_sn(desired, 32, "%s", fallback);
    return ERR_SUCCESS;
  }
  double center_shift = cfg.load_threshold - 50.0;
  double up_threshold =
      (double)cfg.hyst_up_thresh + center_shift;
  double down_threshold =
      (double)cfg.hyst_down_thresh + center_shift;
  if (up_threshold > 100.0)
    up_threshold = 100.0;
  if (up_threshold < 0.0)
    up_threshold = 0.0;
  if (down_threshold > 100.0)
    down_threshold = 100.0;
  if (down_threshold < 0.0)
    down_threshold = 0.0;
  if (load >= up_threshold) {
    printf_sn(desired, 32, "frequency");
    return ERR_SUCCESS;
  }
  if (load <= down_threshold) {
    printf_sn(desired, 32, "cache");
    return ERR_SUCCESS;
  }
  printf_sn(desired, 32, "%s", current);
  return ERR_SUCCESS;
}

static int hysteresis_approve_at(const char *current, const char *candidate,
                                 long long now) {
  if (!hysteresis.initialized) {
    hysteresis.initialized = 1;
    hysteresis.last_sample_ms =
        now - (long long)cfg.hyst_sample_ms;
  }
  if (cfg.hyst_sample_ms > 0 &&
      now - hysteresis.last_sample_ms <
          (long long)cfg.hyst_sample_ms)
    return 0;
  hysteresis.last_sample_ms = now;

  if (strcmp(current, candidate) == 0) {
    reset_counters();
    return 0;
  }
  if (hysteresis.last_transition_ms > 0 &&
      now - hysteresis.last_transition_ms <
          (long long)cfg.hyst_cooldown_s * 1000LL) {
    reset_counters();
    return 0;
  }
  int required = cfg.hyst_start_stop > 0 ? cfg.hyst_start_stop : 1;
  if (strcmp(candidate, "cache") == 0) {
    hysteresis.frequency_samples = 0;
    hysteresis.cache_samples++;
    if (hysteresis.cache_samples < required)
      return 0;
  } else {
    hysteresis.cache_samples = 0;
    hysteresis.frequency_samples++;
    if (hysteresis.frequency_samples < required)
      return 0;
  }
  reset_counters();
  hysteresis.last_transition_ms = now;
  return 1;
}

int polling_hysteresis_step_at(double load, int process_policy,
                               const char *current, long long now_ms,
                               char *target, size_t target_size) {
  if (!current || !target || target_size < 16)
    return ERR_INVALID_ARGS;
  if (!hysteresis.initialized) {
    hysteresis.estimate = load;
    hysteresis.initialized = 1;
    hysteresis.last_sample_ms =
        now_ms - (long long)cfg.hyst_sample_ms;
  } else {
    double alpha = 1.0 - (cfg.hyst_bearing / 100.0);
    if (alpha < 0.01)
      alpha = 0.01;
    hysteresis.estimate =
        alpha * load + (1.0 - alpha) * hysteresis.estimate;
  }
  char candidate[32] = {0};
  (void)desired_mode(hysteresis.estimate, process_policy, current, candidate);
  if (!candidate[0] || strcmp(current, candidate) == 0) {
    reset_counters();
    printf_sn(target, (int)target_size, "%s", current);
    return ERR_SUCCESS;
  }
  if (process_policy != 0) {
    reset_counters();
    hysteresis.last_sample_ms = now_ms;
    hysteresis.last_transition_ms = now_ms;
    printf_sn(target, (int)target_size, "%s", candidate);
    return ERR_SUCCESS;
  }
  if (hysteresis_approve_at(current, candidate, now_ms))
    printf_sn(target, (int)target_size, "%s", candidate);
  else
    printf_sn(target, (int)target_size, "%s", current);
  return ERR_SUCCESS;
}

void polling_run_policy(CPUStats *p_stat, CPUStats *c_stat, char *current,
                        char *target, int process_policy) {
  long long now = 0;
  int has_now = (monotonic_ms(&now) == 0);
  double load = hysteresis.initialized ? hysteresis.estimate : 0.0;
  if (!has_now || hysteresis.last_stat_ms == 0 ||
      (now - hysteresis.last_stat_ms) >= (long long)POLLING_EBPF_COOLDOWN_MS) {
    stats(c_stat);
    load = status_cpu(p_stat, c_stat);
    *p_stat = *c_stat;
    if (has_now)
      hysteresis.last_stat_ms = now;
  }

  int sysfs_ok = (mode(current, 32) == ERR_SUCCESS);

  if (wrapper_lock != 0 || active_override == 1) {
    printf_sn(target, 32, "cache");
    if (sysfs_ok && strcmp(current, target) != 0 &&
        cli_set_mode(target) == ERR_SUCCESS) {
      printf_sn(current, 32, "%s", target);
    }
  } else if (active_override == 2) {
    printf_sn(target, 32, "frequency");
    if (sysfs_ok && strcmp(current, target) != 0 &&
        cli_set_mode(target) == ERR_SUCCESS) {
      printf_sn(current, 32, "%s", target);
    }
  } else if (active_override == 0 && strcmp(cfg.runtime_state, "default") == 0) {
    if (!sysfs_ok || !has_now) {
      reset_counters();
      printf_sn(target, 32, "%s", current);
    } else {
      (void)polling_hysteresis_step_at(load, process_policy, current, now,
                                       target, 32);
    }
    target[31] = '\0';
    if (sysfs_ok && strcmp(current, target) != 0 && strlen(target) > 0 &&
        cli_set_mode(target) == ERR_SUCCESS) {
      printf_sn(current, 32, "%s", target);
    }
  } else {
    /* Manual, auto, dual (3), or swap (4): observe hardware without overwriting
     */
    if (sysfs_ok) {
      printf_sn(target, 32, "%s", current);
    }
    target[31] = '\0';
  }

  char display_target[32] = "";
  printf_sn(display_target, sizeof(display_target), "%s", target);

  if (active_override == 3)
    printf_sn(display_target, sizeof(display_target), "dual");
  if (active_override == 4)
    printf_sn(display_target, sizeof(display_target), "swap");

  static char last_target[32] = "";
  if (display_target[0] != '\0' && strcmp(display_target, last_target) != 0) {
    printf_sn(last_target, sizeof(last_target), "%s", display_target);
    if (cfg.debug_enable) {
      journal_debug("State Transition: Target: %s | Mode: %s | Load: %.1f%%",
                    display_target, cfg.runtime_state, load);
    }
  }
}

/* end of POLLING.C */
