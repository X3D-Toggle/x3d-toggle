/* Runtime Lifecycle and Failsafe Header for the X3D Toggle Project
 * `runtime.h` - Header only
 */

#ifndef RUNTIME_H
#define RUNTIME_H

void daemon_restore(int signum);
void daemon_failsafe(int sig);

int daemon(int argc, char *argv[]);

#endif // RUNTIME_H
