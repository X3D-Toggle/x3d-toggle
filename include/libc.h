/* Custom standalone C library layer for the X3D Toggle Project
 *
 * `libc.h` - Header only
 */

#ifndef LIBC_H
#define LIBC_H

#if defined(GUI_BUILD) || defined(SYSTEM_LIBC_BUILD)
#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <dirent.h>
#include <dlfcn.h>
#include <linux/openat2.h>
#include <limits.h>
#include <math.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <poll.h>
#include <sched.h>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/timerfd.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <syslog.h>
#include <time.h>
#include <unistd.h>
#endif

#if !defined(GUI_BUILD) && !defined(SYSTEM_LIBC_BUILD)
#ifdef __cplusplus
extern "C" {
#endif
typedef unsigned long size_t;
typedef unsigned long uintptr_t;
typedef long intptr_t;

typedef signed char int8_t;
typedef unsigned char uint8_t;
typedef short int16_t;
typedef unsigned short uint16_t;
typedef int int32_t;
typedef unsigned int uint32_t;
typedef long long int64_t;
typedef unsigned long long uint64_t;

#ifndef bool
#define bool _Bool
#define true 1
#define false 0
#endif

typedef __builtin_va_list va_list;
#define va_start(ap, last) __builtin_va_start(ap, last)
#define va_end(ap) __builtin_va_end(ap)
#define va_arg(ap, type) __builtin_va_arg(ap, type)
#define va_copy(dest, src) __builtin_va_copy(dest, src)

typedef unsigned int socklen_t;
typedef unsigned int __socklen_t;

#define offsetof(type, member) __builtin_offsetof(type, member)

typedef long long ssize_t;
typedef int pid_t;
typedef unsigned int uid_t;
typedef unsigned int gid_t;
typedef int sig_atomic_t;
typedef unsigned int mode_t;
typedef long time_t;
typedef unsigned long sigset_t;

#ifndef NULL
#define NULL ((void *)0)
#endif

#ifndef errno
extern int errno;
#endif

#define EPERM 1
#define ENOENT 2
#define ESRCH 3
#define EINTR 4
#define EIO 5
#define E2BIG 7
#define EAGAIN 11
#define EWOULDBLOCK EAGAIN
#define ENOMEM 12
#define EACCES 13
#define EPIPE 32
#define ECONNREFUSED 111
#define ETIMEDOUT 110
#define EINPROGRESS 115
#define EEXIST 17
#define ENODEV 19
#define EINVAL 22
#define EMFILE 24
#define ERANGE 34
#define ENAMETOOLONG 36
#define ENOSYS 38
#define EBADMSG 74
#define EOPNOTSUPP 95
#define ENOTSUP EOPNOTSUPP

#ifndef INT_MAX
#define INT_MAX 2147483647
#endif
#ifndef INT32_MAX
#define INT32_MAX 2147483647
#endif
#ifndef PATH_MAX
#define PATH_MAX 4096
#endif
#ifndef INT_MIN
#define INT_MIN (-INT_MAX - 1)
#endif
#ifndef LONG_MAX
#define LONG_MAX 9223372036854775807L
#endif
#ifndef LONG_MIN
#define LONG_MIN (-LONG_MAX - 1L)
#endif

#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1

#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR 2
#define O_CREAT 0100
#define O_EXCL 0200
#ifndef O_NOFOLLOW
#define O_NOFOLLOW 0400000
#endif
#if !defined(GUI_BUILD) && !defined(SYSTEM_LIBC_BUILD)
#define RESOLVE_NO_XDEV 0x01
#define RESOLVE_NO_MAGICLINKS 0x02
#define RESOLVE_NO_SYMLINKS 0x04
#define RESOLVE_BENEATH 0x08
#endif
#define O_TRUNC 01000
#define O_APPEND 02000
#define O_NONBLOCK 04000
#ifndef O_CLOEXEC
#define O_CLOEXEC 02000000
#endif
#ifndef O_PATH
#define O_PATH 010000000
#endif
#define TFD_NONBLOCK O_NONBLOCK
#define TFD_CLOEXEC O_CLOEXEC
#define F_GETFL 3
#define F_SETFL 4
#define SOL_SOCKET 1
#define SO_REUSEADDR 2
#define SO_ERROR 4
#define SO_PEERCRED 17
#define SO_RCVTIMEO 20
#define SO_SNDTIMEO 21

#define F_OK 0
#define X_OK 1
#define R_OK 4
#define W_OK 2

#define AF_UNIX 1
#define AF_INET 2
#define AF_INET6 10
#define SOCK_STREAM 1
#define SOCK_DGRAM 2
#define SOCK_NONBLOCK 04000
#define SOCK_CLOEXEC 02000000
#ifndef MSG_PEEK
#define MSG_PEEK 0x02
#endif
#ifndef MSG_DONTWAIT
#define MSG_DONTWAIT 0x40
#endif
#define MSG_NOSIGNAL 0x4000
#define SHUT_RDWR 2
#ifndef INADDR_LOOPBACK
#define INADDR_LOOPBACK 0x7f000001U
#endif

#define S_IFMT 0170000
#define S_IFDIR 0040000
#define S_IFREG 0100000
#define S_IFLNK 0120000
#define S_ISDIR(m) (((m) & S_IFMT) == S_IFDIR)
#define S_ISREG(m) (((m) & S_IFMT) == S_IFREG)
#define S_ISLNK(m) (((m) & S_IFMT) == S_IFLNK)

#define PR_SET_PDEATHSIG 1
#define PR_SET_NO_NEW_PRIVS 38

#define SCHED_OTHER 0
#define SCHED_BATCH 3
#define SCHED_IDLE 5
#define PRIO_PROCESS 0

struct sched_param {
  int sched_priority;
};

#define WNOHANG 1

#define SIGTERM 15
#define SIGINT 2
#define SIGHUP 1
#define SIGKILL 9
#define SIGPIPE 13
#define SIGSEGV 11
#define SIGABRT 6
#define SIGILL 4
#define SIGFPE 8

#define SIG_DFL ((void (*)(int))0)
#define SIG_IGN ((void (*)(int))1)
#define SIG_ERR ((void (*)(int))-1)

#define SA_RESTART 0x10000000
#define SA_RESTORER 0x04000000

#define WIFEXITED(s) (((s) & 0x7f) == 0)
#define WIFSIGNALED(s) (((s) & 0x7f) != 0 && ((s) & 0x7f) != 0x7f)
#define WEXITSTATUS(s) (((s) & 0xff00) >> 8)
#define WTERMSIG(s) ((s) & 0x7f)

#define LOG_PID 0x01
#define LOG_CONS 0x02
#define LOG_DAEMON (3 << 3)
#define LOG_ERR 3
#define LOG_WARNING 4
#define LOG_INFO 6
#define LOG_CRIT 2

struct sockaddr {
  unsigned short sa_family;
  char sa_data[14];
};

struct sockaddr_un {
  unsigned short sun_family;
  char sun_path[108];
};

struct in_addr {
  uint32_t s_addr;
};

struct sockaddr_in {
  unsigned short sin_family;
  uint16_t sin_port;
  struct in_addr sin_addr;
  unsigned char sin_zero[8];
};

struct in6_addr {
  unsigned char s6_addr[16];
};

struct sockaddr_in6 {
  unsigned short sin6_family;
  uint16_t sin6_port;
  uint32_t sin6_flowinfo;
  struct in6_addr sin6_addr;
  uint32_t sin6_scope_id;
};

struct sockaddr_storage {
  unsigned short ss_family;
  char __ss_padding[126];
};

#define IN6_IS_ADDR_LOOPBACK(a)                                                \
  ((a)->s6_addr[0] == 0 && (a)->s6_addr[1] == 0 && (a)->s6_addr[2] == 0 &&     \
   (a)->s6_addr[3] == 0 && (a)->s6_addr[4] == 0 && (a)->s6_addr[5] == 0 &&     \
   (a)->s6_addr[6] == 0 && (a)->s6_addr[7] == 0 && (a)->s6_addr[8] == 0 &&     \
   (a)->s6_addr[9] == 0 && (a)->s6_addr[10] == 0 && (a)->s6_addr[11] == 0 &&   \
   (a)->s6_addr[12] == 0 && (a)->s6_addr[13] == 0 && (a)->s6_addr[14] == 0 &&  \
   (a)->s6_addr[15] == 1)

struct timespec {
  time_t tv_sec;
  long tv_nsec;
};

struct itimerspec {
  struct timespec it_interval;
  struct timespec it_value;
};

struct stat {
  uint64_t st_dev;
  uint64_t st_ino;
  uint64_t st_nlink;
  mode_t st_mode;
  uid_t st_uid;
  gid_t st_gid;
  int32_t __pad0;
  uint64_t st_rdev;
  int64_t st_size;
  int64_t st_blksize;
  int64_t st_blocks;
  struct timespec st_atim;
  struct timespec st_mtim;
  struct timespec st_ctim;
  int64_t __unused[3];
};

struct timeval {
  time_t tv_sec;
  long tv_usec;
};

struct ucred {
  pid_t pid;
  uid_t uid;
  gid_t gid;
};

typedef unsigned long fd_mask;
typedef struct {
  fd_mask fds_bits[1024 / (8 * sizeof(fd_mask))];
} fd_set;

#ifndef FD_SETSIZE
#define FD_SETSIZE 1024
#endif

#define FD_SET(n, p)                                                           \
  ((p)->fds_bits[(n) / (8 * sizeof(fd_mask))] |=                               \
    (1UL << ((n) % (8 * sizeof(fd_mask)))))
#define FD_CLR(n, p)                                                           \
  ((p)->fds_bits[(n) / (8 * sizeof(fd_mask))] &=                               \
    ~(1UL << ((n) % (8 * sizeof(fd_mask)))))
#define FD_ISSET(n, p)                                                         \
  ((p)->fds_bits[(n) / (8 * sizeof(fd_mask))] &                                \
    (1UL << ((n) % (8 * sizeof(fd_mask)))))
#define FD_ZERO(p) memset((p), 0, sizeof(*(p)))

struct sigaction {
  void (*sa_handler)(int);
  unsigned long sa_flags;
  void (*sa_restorer)(void);
  unsigned long sa_mask;
};

#endif

#if !defined(GUI_BUILD) && !defined(SYSTEM_LIBC_BUILD)
#define POLLIN 0x001
#define POLLOUT 0x004
#define POLLERR 0x008
#define POLLHUP 0x010
#define POLLNVAL 0x020
struct pollfd {
  int fd;
  short events;
  short revents;
};
typedef unsigned long nfds_t;
int poll(struct pollfd *fds, nfds_t nfds, int timeout);
#endif

struct linux_dirent64 {
  uint64_t d_ino;
  int64_t d_off;
  unsigned short d_reclen;
  unsigned char d_type;
#ifdef __cplusplus
  char d_name[1];
#else
  char d_name[];
#endif
};

#define FILENO_STDIN 0
#define FILENO_STDOUT 1
#define FILENO_STDERR 2
#ifndef STDIN_FILENO
#define STDIN_FILENO 0
#define STDOUT_FILENO 1
#define STDERR_FILENO 2
#endif

#if !defined(GUI_BUILD) && !defined(SYSTEM_LIBC_BUILD)
int open(const char *path, int flags, ...);
int close(int fd);
int dup2(int oldfd, int newfd);
ssize_t read(int fd, void *buf, size_t n);
ssize_t write(int fd, const void *buf, size_t n);
int socket(int domain, int type, int protocol);
int connect(int fd, const struct sockaddr *addr, unsigned int addrlen);
ssize_t send(int fd, const void *buf, size_t n, int flags);
ssize_t sendto(int fd, const void *buf, size_t n, int flags,
               const struct sockaddr *addr, unsigned int addrlen);
ssize_t recv(int fd, void *buf, size_t n, int flags);
int bind(int fd, const struct sockaddr *addr, unsigned int addrlen);
int listen(int fd, int bl);
int accept(int fd, struct sockaddr *addr, unsigned int *len);
int accept4(int fd, struct sockaddr *addr, unsigned int *len, int fl);
#if !defined(GUI_BUILD) && !defined(SYSTEM_LIBC_BUILD)
struct open_how {
  uint64_t flags;
  uint64_t mode;
  uint64_t resolve;
};
int openat2(int dirfd, const char *path, const struct open_how *how,
            size_t size);
#else
#ifndef __cplusplus
int openat2(int dirfd, const char *path, const struct open_how *how,
            size_t size);
#endif
#endif
int getsockopt(int fd, int level, int option, void *value, socklen_t *length);
int setsockopt(int fd, int level, int option, const void *value,
               socklen_t length);
int getsockname(int fd, struct sockaddr *addr, socklen_t *len);
int shutdown(int fd, int how);
int fstat(int fd, struct stat *st);
int stat(const char *path, struct stat *st);
int lstat(const char *path, struct stat *st);
pid_t setsid(void);
pid_t getppid(void);
int prctl(int option, ...);
int sched_setscheduler(pid_t pid, int policy, const struct sched_param *param);
int setpriority(int which, unsigned int who, int prio);
uint16_t htons(uint16_t hostshort);
uint16_t ntohs(uint16_t netshort);
uint32_t htonl(uint32_t hostlong);
uint32_t ntohl(uint32_t netlong);
int inet_pton(int af, const char *src, void *dst);
void (*signal(int signum, void (*handler)(int)))(int);
int unlink(const char *path);
int rename(const char *old_path, const char *new_path);
int chmod(const char *path, mode_t mode);
int fchmod(int fd, mode_t mode);
int fchown(int fd, uid_t owner, gid_t group);
int mkdir(const char *path, mode_t mode);
int rmdir(const char *path);
int chdir(const char *path);
ssize_t readlink(const char *path, char *buf, size_t bufsiz);
int pipe2(int pipefd[2], int flags);
pid_t fork(void);
int execve(const char *path, char *const argv[], char *const envp[]);
int execv(const char *path, char *const argv[]);
int execvp(const char *file, char *const argv[]);
pid_t waitpid(pid_t pid, int *status, int options);
__attribute__((noreturn)) void _exit(int status);
int nanosleep(const struct timespec *req, struct timespec *rem);

int kill(pid_t pid, int sig);
int access(const char *path, int mode);
int isatty(int fd);
int fcntl(int fd, int cmd, ...);
#ifndef LOCK_SH
#define LOCK_SH 1
#define LOCK_EX 2
#define LOCK_NB 4
#define LOCK_UN 8
#endif
int flock(int fd, int operation);
#ifndef RLIMIT_MEMLOCK
#define RLIMIT_MEMLOCK 8
#define RLIMIT_NICE 13
#define RLIMIT_RTPRIO 14
#define RLIM_INFINITY (~0ULL)
#endif
struct rlimit {
  uint64_t rlim_cur;
  uint64_t rlim_max;
};
int prlimit(pid_t pid, int resource, const struct rlimit *new_limit,
            struct rlimit *old_limit);
#if !defined(GUI_BUILD) && !defined(SYSTEM_LIBC_BUILD)
int getdents64(unsigned int fd, struct linux_dirent64 *dirp,
               unsigned int count);
#endif
pid_t getpid(void);
int setpgid(pid_t pid, pid_t pgid);
uid_t getuid(void);
uid_t geteuid(void);
int timerfd_create(int clockid, int flags);
int timerfd_settime(int fd, int flags, const struct itimerspec *new_value,
                    struct itimerspec *old_value);
#ifndef CLOCK_REALTIME
#define CLOCK_REALTIME 0
#endif
#ifndef CLOCK_MONOTONIC
#define CLOCK_MONOTONIC 1
#endif
int clock_gettime(int clk_id, struct timespec *tp);
int sigaction(int signum, const struct sigaction *act,
              struct sigaction *oldact);
int sigemptyset(sigset_t *set);
int select(int n, fd_set *rf, fd_set *wf, fd_set *ef,
           struct timeval *tv);

size_t strlen(const char *s);
int strcmp(const char *s1, const char *s2);
int strncmp(const char *s1, const char *s2, size_t n);
int strcasecmp(const char *s1, const char *s2);
int strncasecmp(const char *s1, const char *s2, size_t n);
char *strcpy(char *d, const char *s);
char *strncpy(char *d, const char *s, size_t n);
char *strcat(char *d, const char *s);
char *strncat(char *d, const char *s, size_t n);
#if !defined(GUI_BUILD) && !defined(SYSTEM_LIBC_BUILD)
char *strchr(const char *s, int c);
char *strrchr(const char *s, int c);
char *strstr(const char *h, const char *n);
#endif
size_t strcspn(const char *s, const char *reject);
void *memset(void *s, int c, size_t n);
void *memcpy(void *d, const void *s, size_t n);
int memcmp(const void *s1, const void *s2, size_t n);
void *memmove(void *dest, const void *src, size_t n);
void srand(unsigned int seed);
int rand(void);
int atoi(const char *p);
double atof(const char *p);
long strtol(const char *p, char **e, int b);
unsigned long long strtoull(const char *p, char **e, int b);
int toupper(int c);
int tolower(int c);
int isspace(int c);
int isdigit(int c);
int isxdigit(int c);
int isalpha(int c);
int isalnum(int c);
size_t strlcat_local(char *dst, const char *src, size_t size);

char *getenv(const char *name);
void openlog(const char *id, int o, int f);
void syslog(int prio, const char *fmt, ...);
void closelog(void);
void *malloc(size_t size);
void *realloc(void *ptr, size_t size);
void free(void *ptr);
char *strerror(int err);
#ifdef __cplusplus
}
#endif
#endif

#ifndef IOPRIO_WHO_PROCESS
#define IOPRIO_WHO_PROCESS 1
#endif
#ifndef IOPRIO_CLASS_BE
#define IOPRIO_CLASS_BE 2
#endif
#ifndef IOPRIO_CLASS_IDLE
#define IOPRIO_CLASS_IDLE 3
#endif
#ifndef IOPRIO_PRIO_VALUE
#define IOPRIO_PRIO_VALUE(cls, data) (((cls) << 13) | (data))
#endif
int ioprio_set(int which, int who, int ioprio);

static inline int libc_sched_setaffinity(pid_t pid, size_t size,
                                         const void *mask) {
  long ret;
  __asm__ volatile("syscall"
                   : "=a"(ret)
                   : "a"(203), "D"(pid), "S"(size), "d"(mask)
                   : "rcx", "r11", "memory");
  if (ret < 0 && ret > -4096) {
    errno = -(int)ret;
    return -1;
  }
  return (int)ret;
}

static inline int libc_consttime_memcmp(const void *a, const void *b,
                                        size_t len) {
  const volatile unsigned char *pa = (const volatile unsigned char *)a;
  const volatile unsigned char *pb = (const volatile unsigned char *)b;
  unsigned char diff = 0;
  for (size_t i = 0; i < len; i++)
    diff |= (unsigned char)(pa[i] ^ pb[i]);
  return diff != 0;
}

#ifndef O_PATH
#define O_PATH 010000000
#endif

static inline long libc_syscall6(long _nr, long _a1, long _a2, long _a3,
                                 long _a4, long _a5, long _a6) {
  long _ret;
  register long _r10 __asm__("r10") = _a4;
  register long _r8 __asm__("r8") = _a5;
  register long _r9 __asm__("r9") = _a6;
  __asm__ volatile("syscall"
                   : "=a"(_ret)
                   : "a"(_nr), "D"(_a1), "S"(_a2), "d"(_a3), "r"(_r10),
                     "r"(_r8), "r"(_r9)
                   : "rcx", "r11", "memory");
  return _ret;
}

static inline int libc_getdents64(unsigned int _fd,
                                  struct linux_dirent64 *_dirp,
                                  unsigned int _count) {
  long _ret =
      libc_syscall6(217L, (long)_fd, (long)(uintptr_t)_dirp, (long)_count, 0L,
                    0L, 0L);
  if (_ret < 0 && _ret > -4096) {
    errno = -(int)_ret;
    return -1;
  }
  return (int)_ret;
}

static inline void *libc_mmap_anon(size_t _size) {
  if (_size == 0U) {
    return (void *)0;
  }
  long _ret = libc_syscall6(9L, 0L, (long)_size, 3L, 0x22L, -1L, 0L);
  if (_ret < 0 && _ret > -4096) {
    errno = -(int)_ret;
    return (void *)0;
  }
  return (void *)(uintptr_t)_ret;
}

static inline int libc_munmap_anon(void *_addr, size_t _size) {
  if (!_addr || _size == 0U) {
    return 0;
  }
  long _ret = libc_syscall6(11L, (long)(uintptr_t)_addr, (long)_size, 0L, 0L,
                            0L, 0L);
  if (_ret < 0 && _ret > -4096) {
    errno = -(int)_ret;
    return -1;
  }
  return (int)_ret;
}

struct libc_landlock_ruleset_attr {
  uint64_t handled_access_fs;
  uint64_t handled_access_net;
  uint64_t scoped;
};

struct libc_landlock_path_beneath_attr {
  uint64_t allowed_access;
  int32_t parent_fd;
} __attribute__((packed));

#define LIBC_LANDLOCK_CREATE_RULESET_VERSION (1U << 0)
#define LIBC_LANDLOCK_RULE_PATH_BENEATH 1U
#define LIBC_LANDLOCK_ACCESS_FS_EXECUTE (1ULL << 0)
#define LIBC_LANDLOCK_ACCESS_FS_WRITE_FILE (1ULL << 1)
#define LIBC_LANDLOCK_ACCESS_FS_READ_FILE (1ULL << 2)
#define LIBC_LANDLOCK_ACCESS_FS_READ_DIR (1ULL << 3)
#define LIBC_LANDLOCK_ACCESS_FS_REMOVE_DIR (1ULL << 4)
#define LIBC_LANDLOCK_ACCESS_FS_REMOVE_FILE (1ULL << 5)
#define LIBC_LANDLOCK_ACCESS_FS_MAKE_CHAR (1ULL << 6)
#define LIBC_LANDLOCK_ACCESS_FS_MAKE_DIR (1ULL << 7)
#define LIBC_LANDLOCK_ACCESS_FS_MAKE_REG (1ULL << 8)
#define LIBC_LANDLOCK_ACCESS_FS_MAKE_SOCK (1ULL << 9)
#define LIBC_LANDLOCK_ACCESS_FS_MAKE_FIFO (1ULL << 10)
#define LIBC_LANDLOCK_ACCESS_FS_MAKE_BLOCK (1ULL << 11)
#define LIBC_LANDLOCK_ACCESS_FS_MAKE_SYM (1ULL << 12)
#define LIBC_LANDLOCK_ACCESS_FS_REFER (1ULL << 13)
#define LIBC_LANDLOCK_ACCESS_FS_TRUNCATE (1ULL << 14)
#define LIBC_LANDLOCK_ACCESS_FS_IOCTL_DEV (1ULL << 15)

static inline int libc_landlock_create_ruleset(
    const struct libc_landlock_ruleset_attr *_attr, size_t _size,
    uint32_t _flags) {
  long _ret = libc_syscall6(444L, (long)(uintptr_t)_attr, (long)_size,
                            (long)_flags, 0L, 0L, 0L);
  if (_ret < 0 && _ret > -4096) {
    errno = -(int)_ret;
    return -1;
  }
  return (int)_ret;
}

static inline int libc_landlock_add_rule(int _ruleset_fd, uint32_t _rule_type,
                                         const void *_rule_attr,
                                         uint32_t _flags) {
  long _ret = libc_syscall6(445L, (long)_ruleset_fd, (long)_rule_type,
                            (long)(uintptr_t)_rule_attr, (long)_flags, 0L, 0L);
  if (_ret < 0 && _ret > -4096) {
    errno = -(int)_ret;
    return -1;
  }
  return (int)_ret;
}

static inline int libc_landlock_restrict_self(int _ruleset_fd,
                                              uint32_t _flags) {
  long _ret =
      libc_syscall6(446L, (long)_ruleset_fd, (long)_flags, 0L, 0L, 0L, 0L);
  if (_ret < 0 && _ret > -4096) {
    errno = -(int)_ret;
    return -1;
  }
  return (int)_ret;
}

#endif // LIBC_H