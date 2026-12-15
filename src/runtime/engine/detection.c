#include "detection.h"
#include "bpf/bpf-user.h"
#include "error.h"
#include "libc.h"
#include "xui.h"

extern int libbpf_strerror(int err, char *buf, size_t size);

int detect_game_policy(void);

typedef struct {
  detectionENGINE engine;
  detectionREASON reason;
  int preferred;
  int initialized;
  int error_number;
} detectionSTATE;

static detectionSTATE state = {
    .engine = DETECTION_POLLING,
    .reason = DETECTION_REASON_USER_DISABLED,
};

const char *detection_engine_name(detectionENGINE engine) {
  return engine == DETECTION_EBPF ? "EBPF" : "POLLING";
}

const char *detection_reason_name(detectionREASON reason) {
  static const char *const names[] = {
      [DETECTION_REASON_NONE] = "NONE",
      [DETECTION_REASON_USER_DISABLED] = "USER_DISABLED",
      [DETECTION_REASON_OPEN_FAILED] = "OPEN_FAILED",
      [DETECTION_REASON_LOAD_FAILED] = "LOAD_FAILED",
      [DETECTION_REASON_ATTACH_FAILED] = "ATTACH_FAILED",
      [DETECTION_REASON_RING_FAILED] = "RING_FAILED",
      [DETECTION_REASON_POLL_FAILED] = "POLL_FAILED",
  };
  if ((unsigned int)reason >= sizeof(names) / sizeof(names[0]) ||
      !names[reason])
    return "POLL_FAILED";
  return names[reason];
}

static void log_fallback(detectionREASON reason, int error_number) {
  char libbpf_message[128] = "unspecified error";
  if (error_number > 0 &&
      libbpf_strerror(error_number, libbpf_message,
                      sizeof(libbpf_message)) != 0) {
    (void)printf_sn(libbpf_message, sizeof(libbpf_message), "errno %d",
                    error_number);
  }
  char detail[256];
  (void)printf_sn(detail, sizeof(detail),
                  "eBPF %s (%s, errno %d); using polling only",
                  detection_reason_name(reason), libbpf_message,
                  error_number);
  journal_warn(ERR_LOAD, detail);
}

static int activate_ebpf(void) {
  detectionREASON reason = DETECTION_REASON_NONE;
  int error_number = 0;
  if (bpf_init(&reason, &error_number)) {
    state.engine = DETECTION_EBPF;
    state.reason = DETECTION_REASON_NONE;
    state.error_number = 0;
    return ERR_SUCCESS;
  }

  bpf_cleanup();
  state.engine = DETECTION_POLLING;
  state.reason = reason;
  state.error_number = error_number;
  log_fallback(reason, error_number);
  return ERR_LOAD;
}

static int positive_error(int result) {
  return result < 0 ? -result : result;
}

int detection_init(int prefer_ebpf) {
  if (state.initialized)
    return detection_reconcile(prefer_ebpf, 0);
  state.initialized = 1;
  state.preferred = prefer_ebpf ? 1 : 0;
  if (!state.preferred) {
    state.engine = DETECTION_POLLING;
    state.reason = DETECTION_REASON_USER_DISABLED;
    state.error_number = 0;
    return ERR_SUCCESS;
  }
  return activate_ebpf();
}

int detection_reconcile(int prefer_ebpf, int explicit_retry) {
  int preferred = prefer_ebpf ? 1 : 0;
  int preference_changed = preferred != state.preferred;
  state.preferred = preferred;

  if (!preferred) {
    bpf_cleanup();
    state.engine = DETECTION_POLLING;
    state.reason = DETECTION_REASON_USER_DISABLED;
    state.error_number = 0;
    return ERR_SUCCESS;
  }
  if (state.engine == DETECTION_EBPF)
    return ERR_SUCCESS;
  if (state.initialized && !preference_changed && !explicit_retry)
    return ERR_SUCCESS;
  return activate_ebpf();
}

int detection_event_fd(void) {
  return state.engine == DETECTION_EBPF ? bpf_event_fd() : -1;
}

int detection_consume(size_t max_events) {
  if (state.engine != DETECTION_EBPF)
    return 0;

  int result = bpf_consume(max_events);
  if (result >= 0 || result == -EINTR || result == -EAGAIN)
    return result > 0 ? result : 0;

  state.error_number = positive_error(result);
  state.reason = DETECTION_REASON_POLL_FAILED;
  bpf_cleanup();
  state.engine = DETECTION_POLLING;
  log_fallback(state.reason, state.error_number);
  return 1;
}

int detection_policy(void) {
  if (state.engine == DETECTION_EBPF)
    return bpf_policy();
  return detect_game_policy();
}

size_t detection_tracked(void) {
  return state.engine == DETECTION_EBPF ? bpf_tracked_processes() : 0;
}

detectionENGINE detection_engine(void) { return state.engine; }
detectionREASON detection_reason(void) { return state.reason; }
int detection_error(void) { return state.error_number; }

void detection_cleanup(void) {
  bpf_cleanup();
  state.engine = DETECTION_POLLING;
  state.initialized = 0;
  state.error_number = 0;
  state.reason = state.preferred
                     ? DETECTION_REASON_POLL_FAILED
                     : DETECTION_REASON_USER_DISABLED;
}
