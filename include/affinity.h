/* CPU Affinity Partitioning for the X3D Toggle Project
 * `affinity.h` - CCD partition modes and affinity control
 */

#ifndef AFFINITY_H
#define AFFINITY_H

#include "libc.h"

#define PART_DUAL 0
#define PART_CACHE 1
#define PART_FREQ 2

int affinity_set(pid_t pid, size_t size, const void *mask);
int affinity_init(void);
int affinity_get_topology(char *cache, char *freq, size_t size);
int affinity_set_masks(const char *cache, const char *freq);
int affinity_default(pid_t pid);
int affinity_swap(pid_t pid);
int affinity_auto(pid_t pid);
int affinity_dual(pid_t pid);
int affinity_partition(pid_t pid, int partition);

#endif
