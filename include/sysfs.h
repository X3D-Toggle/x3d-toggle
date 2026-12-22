/* Sysctl, Priority, and Delay Helpers for the X3D Toggle Project
 * `sysfs.h` - Kernel tunables and scheduling priority
 */

#ifndef SYSFS_H
#define SYSFS_H

#include "libc.h"

int sysctl_read(const char *path, char *buf, size_t size);
int sysctl_write(const char *path, const char *val);
void priority(int enable);
void udelay(unsigned int usec);

#endif
