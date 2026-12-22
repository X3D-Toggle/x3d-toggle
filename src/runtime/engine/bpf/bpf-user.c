/* eBPF workload detector for the X3D Toggle runtime. */

#ifndef SYSTEM_LIBC_BUILD
#define SYSTEM_LIBC_BUILD
#endif

#include "bpf-user.h"
#include "error.h"
#include "games.h"
#include "libc.h"
#include "xui.h"

#include "bpf.skel.h"

extern int profiles_rule_route(const char *process, int *partition);
#define BPF_TRACKED_PID_MAX 1024
#define BPF_SEED_PID_MAX 8192
#define BPF_SEED_BUDGET_MS 750

struct process_event {
  int pid;
  char comm[16];
  uint8_t is_exit;
};

struct bpfRUNTIME {
  struct bpf *skeleton;
  struct ring_buffer *events;
  int event_fd;
  int tracked_pids[BPF_TRACKED_PID_MAX];
  int tracked_policies[BPF_TRACKED_PID_MAX];
  char tracked_comms[BPF_TRACKED_PID_MAX][17];
  size_t tracked_count;
#ifdef BPF_USER_TESTING
  size_t event_count;
#endif
};

typedef struct {
  struct bpf *(*open)(void);
  int (*load)(struct bpf *skel);
  int (*attach)(struct bpf *skel);
  int (*events_map_fd)(struct bpf *skel);
  struct ring_buffer *(*ring_new)(int map_fd);
  int (*ring_epoll_fd)(const struct ring_buffer *rb);
  int (*ring_consume_n)(struct ring_buffer *rb, size_t count);
  void (*ring_free)(struct ring_buffer *rb);
  void (*destroy)(struct bpf *skel);
} bpfOPS;

static struct bpfRUNTIME runtime_state = {.event_fd = -1};
extern gamelist gl;

static int tracked_pid_index(int pid) {
  for (size_t index = 0; index < runtime_state.tracked_count; index++) {
    if (runtime_state.tracked_pids[index] == pid)
      return (int)index;
  }
  return -1;
}

static int event_process_policy(int pid, const char *comm);

static int track_pid(int pid, int policy, const char *comm) {
  int existing = tracked_pid_index(pid);
  if (pid <= 0)
    return 0;
  if (existing >= 0) {
    runtime_state.tracked_policies[existing] = policy;
    if (comm) {
      memcpy(runtime_state.tracked_comms[existing], comm,
             sizeof(runtime_state.tracked_comms[existing]));
    }
    return 0;
  }
  if (runtime_state.tracked_count >= BPF_TRACKED_PID_MAX)
    return 0;
  runtime_state.tracked_pids[runtime_state.tracked_count] = pid;
  runtime_state.tracked_policies[runtime_state.tracked_count] = policy;
  memset(runtime_state.tracked_comms[runtime_state.tracked_count], 0,
         sizeof(runtime_state.tracked_comms[runtime_state.tracked_count]));
  if (comm) {
    size_t length = strlen(comm);
    if (length >= sizeof(runtime_state.tracked_comms[runtime_state.tracked_count]))
      length =
          sizeof(runtime_state.tracked_comms[runtime_state.tracked_count]) - 1;
    memcpy(runtime_state.tracked_comms[runtime_state.tracked_count], comm,
           length);
  }
  runtime_state.tracked_count++;
  return 1;
}

static int untrack_pid(int pid) {
  int index = tracked_pid_index(pid);
  if (index < 0)
    return 0;
  if ((size_t)index + 1 < runtime_state.tracked_count) {
    runtime_state.tracked_pids[index] =
        runtime_state.tracked_pids[runtime_state.tracked_count - 1];
    runtime_state.tracked_policies[index] =
        runtime_state.tracked_policies[runtime_state.tracked_count - 1];
    memcpy(runtime_state.tracked_comms[index],
           runtime_state.tracked_comms[runtime_state.tracked_count - 1],
           sizeof(runtime_state.tracked_comms[index]));
  }
  runtime_state.tracked_count--;
  return 1;
}

static void event_comm(const struct process_event *event, char *comm,
                       size_t comm_size) {
  if (!event || !comm || comm_size == 0)
    return;
  size_t copied = comm_size - 1;
  if (copied > sizeof(event->comm))
    copied = sizeof(event->comm);
  memcpy(comm, event->comm, copied);
  comm[copied] = '\0';
}

static int event_policy(const struct process_event *event, char *comm,
                        size_t comm_size) {
  if (!event || !comm || comm_size == 0 || event->pid <= 0)
    return 0;
  event_comm(event, comm, comm_size);
  return event_process_policy(event->pid, comm);
}

static int steam_environment_has_game(const char *environment, size_t size) {
  if (!environment || size == 0)
    return 0;
  const char *entry = environment;
  const char *end = environment + size;
  while (entry < end) {
    size_t available = (size_t)(end - entry);
    size_t length = 0;
    while (length < available && entry[length] != '\0')
      length++;
    if ((length > 11 &&
         memcmp(entry, "SteamAppId=", 11) == 0 &&
         !(entry[11] == '0' &&
           (length == 12 || entry[12] == '\0'))) ||
        (length > 12 &&
         memcmp(entry, "SteamGameId=", 12) == 0 &&
         !(entry[12] == '0' &&
           (length == 13 || entry[13] == '\0'))))
      return 1;
    entry += length < available ? length + 1 : available;
  }
  return 0;
}

static int environment_has_steam_game(int pid) {
  if (pid <= 0)
    return 0;
  char path[64];
  if (printf_sn(path, sizeof(path), "/proc/%d/environ", pid) <= 0)
    return 0;

  int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0)
    return 0;
  char environment[16384];
  ssize_t amount = read(fd, environment, sizeof(environment) - 1);
  close(fd);
  if (amount <= 0)
    return 0;
  environment[amount] = '\0';
  return steam_environment_has_game(environment, (size_t)amount + 1);
}

static int event_process_policy(int pid, const char *comm) {
  int policy = 0;
  if (!comm || !comm[0] || pid <= 0)
    return 0;
  if (profiles_rule_route(comm, &policy) == ERR_SUCCESS && policy > 0)
    return policy;
  if (games_match(&gl, comm) || strncmp(comm, "GameThread", 10) == 0 ||
      environment_has_steam_game(pid))
    return 1;
  return 0;
}

static int read_process_comm(int pid, char *out, size_t out_size) {
  if (!out || out_size < 2 || pid <= 0)
    return 0;
  char path[64];
  if (printf_sn(path, sizeof(path), "/proc/%d/comm", pid) <= 0)
    return 0;
  int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0)
    return 0;
  ssize_t amount = read(fd, out, out_size - 1);
  close(fd);
  if (amount <= 0)
    return 0;
  out[amount] = '\0';
  for (ssize_t index = 0; index < amount; index++) {
    if (out[index] == '\n' || out[index] == '\r') {
      out[index] = '\0';
      break;
    }
  }
  return out[0] != '\0';
}

static long long monotonic_ms(void) {
  struct timespec now = {0};
  if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
    return -1;
  return ((long long)now.tv_sec * 1000LL) +
         ((long long)now.tv_nsec / 1000000LL);
}

static int seed_existing_processes(void) {
  DIR *proc = opendir("/proc");
  if (!proc)
    return 0;
  const long long started = monotonic_ms();
  int tracked = 0;
  int examined = 0;
  struct dirent *entry = NULL;
  while ((entry = readdir(proc)) != NULL && examined < BPF_SEED_PID_MAX) {
    const char *name = entry->d_name;
    if (!name || name[0] < '0' || name[0] > '9')
      continue;
    char *end = NULL;
    errno = 0;
    long parsed = strtol(name, &end, 10);
    if (errno != 0 || !end || *end != '\0' || parsed <= 0 ||
        parsed > INT32_MAX)
      continue;
    examined++;

    char comm[17] = "";
    int pid = (int)parsed;
    if (read_process_comm(pid, comm, sizeof(comm))) {
      int policy = event_process_policy(pid, comm);
      if (policy > 0 && track_pid(pid, policy, comm) > 0)
        tracked++;
    }

    const long long now = monotonic_ms();
    if (started >= 0 && now >= 0 &&
        now - started >= BPF_SEED_BUDGET_MS)
      break;
  }
  closedir(proc);
  return tracked;
}

/* cppcheck-suppress constParameterCallback ; signature fixed by libbpf
 * ring_buffer_sample_fn */
static int handle_event(void *ctx, void *data, size_t data_size) {
  (void)ctx;
  if (!data || data_size != sizeof(struct process_event))
    return -EBADMSG;

  const struct process_event *event = data;
#ifdef BPF_USER_TESTING
  runtime_state.event_count++;
#endif
  char comm[sizeof(event->comm) + 1] = {0};
  int tracked = tracked_pid_index(event->pid) >= 0;

  if (event->is_exit) {
    if (untrack_pid(event->pid)) {
      event_comm(event, comm, sizeof(comm));
      journal_log(BPF_HIT, comm, event->pid, "exited",
                  (int)runtime_state.tracked_count);
    }
    return 0;
  }

  int policy = event_policy(event, comm, sizeof(comm));
  if (policy > 0) {
    int result = track_pid(event->pid, policy, comm);
    if (result < 0)
      return result;
    if (!tracked)
      journal_log(BPF_HIT, comm, event->pid, "launched",
                  (int)runtime_state.tracked_count);
  } else if (tracked) {
    untrack_pid(event->pid);
    journal_log(BPF_HIT, comm, event->pid, "exec replaced tracked process",
                (int)runtime_state.tracked_count);
  }
  return 0;
}

static struct bpf *skeleton_open(void) { return bpf__open(); }
static int skeleton_load(struct bpf *skel) { return bpf__load(skel); }
static int skeleton_attach(struct bpf *skel) { return bpf__attach(skel); }
static int skeleton_events_map_fd(struct bpf *skel) {
  return !skel || !skel->maps.events ? -ENOENT : bpf_map__fd(skel->maps.events);
}
static struct ring_buffer *ring_new(int map_fd) {
  return ring_buffer__new(map_fd, handle_event, NULL, NULL);
}
static int ring_epoll_fd(const struct ring_buffer *rb) {
  return ring_buffer__epoll_fd(rb);
}
static int ring_consume_n(struct ring_buffer *rb, size_t count) {
  return ring_buffer__consume_n(rb, count);
}
static void ring_free(struct ring_buffer *rb) { ring_buffer__free(rb); }
static void skeleton_destroy(struct bpf *skel) { bpf__destroy(skel); }

static const bpfOPS production_ops = {
    .open = skeleton_open,
    .load = skeleton_load,
    .attach = skeleton_attach,
    .events_map_fd = skeleton_events_map_fd,
    .ring_new = ring_new,
    .ring_epoll_fd = ring_epoll_fd,
    .ring_consume_n = ring_consume_n,
    .ring_free = ring_free,
    .destroy = skeleton_destroy,
};
static const bpfOPS *active_ops = &production_ops;

static int normalized_error(int result) {
  if (result < 0)
    return -result;
  int error = result != 0 ? result : errno;
  return error != 0 ? error : EIO;
}

static bool init_failed(detectionREASON failure, int result,
                        detectionREASON *reason, int *error_number) {
  if (reason)
    *reason = failure;
  int error = normalized_error(result);
  if (error_number)
    *error_number = error;
  bpf_cleanup();
  return false;
}

bool bpf_init(detectionREASON *reason, int *error_number) {
  if (reason)
    *reason = DETECTION_REASON_NONE;
  if (error_number)
    *error_number = 0;
  if (runtime_state.skeleton && runtime_state.events)
    return true;

  bpf_cleanup();
  errno = 0;
  runtime_state.skeleton = active_ops->open();
  if (!runtime_state.skeleton)
    return init_failed(DETECTION_REASON_OPEN_FAILED, errno, reason,
                       error_number);

  int result = active_ops->load(runtime_state.skeleton);
  if (result < 0)
    return init_failed(DETECTION_REASON_LOAD_FAILED, result, reason,
                       error_number);

  result = active_ops->attach(runtime_state.skeleton);
  if (result < 0)
    return init_failed(DETECTION_REASON_ATTACH_FAILED, result, reason,
                       error_number);

  int map_fd = active_ops->events_map_fd(runtime_state.skeleton);
  if (map_fd < 0)
    return init_failed(DETECTION_REASON_RING_FAILED, map_fd, reason,
                       error_number);
  runtime_state.events = active_ops->ring_new(map_fd);
  if (!runtime_state.events)
    return init_failed(DETECTION_REASON_RING_FAILED, errno, reason,
                       error_number);

  runtime_state.event_fd = active_ops->ring_epoll_fd(runtime_state.events);
  if (runtime_state.event_fd < 0)
    return init_failed(DETECTION_REASON_RING_FAILED,
                       runtime_state.event_fd, reason, error_number);
  if (runtime_state.event_fd >= FD_SETSIZE)
    return init_failed(DETECTION_REASON_RING_FAILED, -EMFILE, reason,
                       error_number);
  if (active_ops == &production_ops) {
    int seeded = seed_existing_processes();
    if (seeded > 0)
      journal_log(BPF_HIT, "existing-process seed", 0, "initialized",
                  seeded);
  }
  return true;
}

int bpf_event_fd(void) { return runtime_state.event_fd; }

int bpf_consume(size_t max_events) {
  if (!runtime_state.events || runtime_state.event_fd < 0)
    return -ENODEV;
  if (max_events == 0)
    max_events = 1;
  return active_ops->ring_consume_n(runtime_state.events, max_events);
}

int bpf_policy(void) {
  int policy = 0;
  for (size_t index = 0; index < runtime_state.tracked_count; index++) {
    if (runtime_state.tracked_policies[index] > policy)
      policy = runtime_state.tracked_policies[index];
  }
  return policy;
}

bool bpf_game(void) { return bpf_policy() > 0; }

size_t bpf_tracked_processes(void) {
  return runtime_state.tracked_count;
}

void bpf_cleanup(void) {
  if (runtime_state.events) {
    active_ops->ring_free(runtime_state.events);
    runtime_state.events = NULL;
  }
  runtime_state.event_fd = -1;
  if (runtime_state.skeleton) {
    active_ops->destroy(runtime_state.skeleton);
    runtime_state.skeleton = NULL;
  }
  memset(runtime_state.tracked_pids, 0, sizeof(runtime_state.tracked_pids));
  memset(runtime_state.tracked_policies, 0,
         sizeof(runtime_state.tracked_policies));
  memset(runtime_state.tracked_comms, 0,
         sizeof(runtime_state.tracked_comms));
  runtime_state.tracked_count = 0;
#ifdef BPF_USER_TESTING
  runtime_state.event_count = 0;
#endif
}

#ifdef BPF_USER_TESTING
static bpfOPS test_ops;

void bpf_test_set_ops(const bpfTEST_OPS *ops) {
  bpf_cleanup();
  if (!ops) {
    active_ops = &production_ops;
    return;
  }
  test_ops.open = ops->open;
  test_ops.load = ops->load;
  test_ops.attach = ops->attach;
  test_ops.events_map_fd = ops->events_map_fd;
  test_ops.ring_new = ops->ring_new;
  test_ops.ring_epoll_fd = ops->ring_epoll_fd;
  test_ops.ring_consume_n = ops->ring_consume_n;
  test_ops.ring_free = ops->ring_free;
  test_ops.destroy = ops->destroy;
  active_ops = &test_ops;
}

int bpf_test_submit_event(int pid, const char *comm, unsigned char is_exit) {
  if (!comm)
    return -EINVAL;
  struct process_event event = {.pid = pid, .is_exit = is_exit};
  size_t length = strlen(comm);
  if (length >= sizeof(event.comm))
    length = sizeof(event.comm) - 1;
  memcpy(event.comm, comm, length);
  return handle_event(NULL, &event, sizeof(event));
}

size_t bpf_test_tracked_count(void) {
  return runtime_state.tracked_count;
}

size_t bpf_test_event_count(void) {
  return runtime_state.event_count;
}

int bpf_test_steam_environment(const char *environment, size_t size) {
  return steam_environment_has_game(environment, size);
}
#endif

/* end of BPF_USER.C */
