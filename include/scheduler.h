/* Configurable Optimizations - CPU Scheduler
 *
 * `scheduler.h` - Header only
 */

#ifndef X3D_SCHEDULER_H
#define X3D_SCHEDULER_H

#include "libc.h"

typedef int (*schedulerREAD_FN)(void *context, const char *path, char *out,
                                size_t out_size);
typedef int (*schedulerWRITE_FN)(void *context, const char *path,
                                 const char *value);
typedef int (*schedulerDMA_OPEN_FN)(void *context, const char *path);
typedef int (*schedulerDMA_WRITE_FN)(void *context, int fd,
                                    const void *data, size_t length);
typedef int (*schedulerDMA_CLOSE_FN)(void *context, int fd);

/* Performance Profiles */
typedef enum { SCHED_BALANCED, SCHED_GAMING } sched_t;

int scheduler_set(sched_t mode);
void scheduler_reapply_saved_bore(int sched_bore, int sched_bit_shift,
                                  int sched_burst_fork, int sched_slice_us);
bool scheduler_check(void);
int scheduler_set_aspm(const char *policy);
int scheduler_get_aspm(char *out, size_t out_size);
int scheduler_dma_latency(int enable);
int scheduler_dma_latency_active(void);
void scheduler_shutdown(void);
void scheduler_io_override(schedulerREAD_FN read_fn,
                           schedulerWRITE_FN write_fn,
                           schedulerDMA_OPEN_FN dma_open,
                           schedulerDMA_WRITE_FN dma_write,
                           schedulerDMA_CLOSE_FN dma_close, void *context);
void scheduler_io_reset(void);

#endif // SCHEDULER.H