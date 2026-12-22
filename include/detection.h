#ifndef DETECTION_H
#define DETECTION_H

#include "libc.h"

typedef enum {
  DETECTION_EBPF = 0,
  DETECTION_POLLING
} detectionENGINE;

typedef enum {
  DETECTION_REASON_NONE = 0,
  DETECTION_REASON_USER_DISABLED,
  DETECTION_REASON_OPEN_FAILED,
  DETECTION_REASON_LOAD_FAILED,
  DETECTION_REASON_ATTACH_FAILED,
  DETECTION_REASON_RING_FAILED,
  DETECTION_REASON_POLL_FAILED
} detectionREASON;

const char *detection_engine_name(detectionENGINE engine);
const char *detection_reason_name(detectionREASON reason);
int detection_init(int prefer_ebpf);
int detection_reconcile(int prefer_ebpf, int explicit_retry);
int detection_event_fd(void);
int detection_consume(size_t max_events);
int detection_policy(void);
size_t detection_tracked(void);
detectionENGINE detection_engine(void);
detectionREASON detection_reason(void);
int detection_error(void);
void detection_cleanup(void);

#endif
