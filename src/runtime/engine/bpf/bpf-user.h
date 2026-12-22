/* bpf-user header file for X3D Toggle
 * `bpf-user.h`
 */

#ifndef BPF_USER_H
#define BPF_USER_H

#include "detection.h"

#include <stdbool.h>
#include <stddef.h>

struct bpf;
struct bpf_map;
struct ring_buffer;

bool bpf_init(detectionREASON *reason, int *error_number);
int bpf_event_fd(void);
int bpf_consume(size_t max_events);
bool bpf_game(void);
int bpf_policy(void);
size_t bpf_tracked_processes(void);
void bpf_cleanup(void);

#ifdef BPF_USER_TESTING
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
} bpfTEST_OPS;

void bpf_test_set_ops(const bpfTEST_OPS *ops);
int bpf_test_submit_event(int pid, const char *comm, unsigned char is_exit);
size_t bpf_test_tracked_count(void);
size_t bpf_test_event_count(void);
int bpf_test_steam_environment(const char *environment, size_t size);
#endif

#endif // BPF_USER_H
