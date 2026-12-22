/* Runtime Lifecycle and Failsafe Header for the X3D Toggle Project
 * `runtime.h` - Header only
 */

#ifndef RUNTIME_H
#define RUNTIME_H

void runtime_restore(int signum);
void runtime_failsafe(int sig);

int runtime_entry(int argc, char *argv[]);

#endif // RUNTIME_H
