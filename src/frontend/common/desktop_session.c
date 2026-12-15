#include "desktop_session.h"

#include "error.h"
#include "libc.h"
#include "xui.h"

#define DESKTOP_TOOL_TIMEOUT_MS 4000

static void sleep_ms(long ms) {
  struct timespec req;
  req.tv_sec = ms / 1000L;
  req.tv_nsec = (ms % 1000L) * 1000000L;
  (void)nanosleep(&req, NULL);
}

extern char **environ;

static const char k_package_tool[] = "/usr/bin/kpackagetool6";
static const char k_system_package[] =
    "/usr/share/plasma/plasmoids/org.x3dtoggle.plasmoid";
static const char k_package_source[] =
    "/usr/share/x3d-toggle/plasma/plasmoids/org.x3dtoggle.plasmoid";
static const char k_package_id[] = "org.x3dtoggle.plasmoid";
static const char k_legacy_package_id[] = "org.x3d_toggle.plasmoid";

static int monotonic_ms(long long *out) {
  struct timespec now;
  if (!out || clock_gettime(CLOCK_MONOTONIC, &now) != 0)
    return -1;
  *out = now.tv_sec * 1000LL + now.tv_nsec / 1000000LL;
  return 0;
}

static int run_fixed_process(const char *path, char *const argv[],
                             int timeout_ms) {
  pid_t pid = fork();
  if (pid < 0)
    return ERR_IO;
  if (pid == 0) {
    (void)setsid();
    int sink = open("/dev/null", O_RDWR);
    if (sink >= 0) {
      (void)dup2(sink, FILENO_STDIN);
      (void)dup2(sink, FILENO_STDOUT);
      (void)dup2(sink, FILENO_STDERR);
      if (sink > FILENO_STDERR)
        close(sink);
    }
    execve(path, argv, environ);
    _exit(127);
  }
  (void)setpgid(pid, pid);
  long long started = 0;
  if (monotonic_ms(&started) != 0) {
    (void)kill(-pid, SIGKILL);
    (void)waitpid(pid, NULL, 0);
    return ERR_IO;
  }
  for (;;) {
    int status = 0;
    pid_t result = waitpid(pid, &status, WNOHANG);
    if (result == pid)
      return WIFEXITED(status) && WEXITSTATUS(status) == 0
                 ? ERR_SUCCESS
                 : ERR_IO;
    long long now = 0;
    if (result < 0 || monotonic_ms(&now) != 0 ||
        now - started >= timeout_ms)
      break;
    sleep_ms(20);
  }
  if (kill(-pid, SIGTERM) != 0)
    (void)kill(pid, SIGTERM);
  long long terminated = 0;
  (void)monotonic_ms(&terminated);
  for (;;) {
    int status = 0;
    if (waitpid(pid, &status, WNOHANG) == pid)
      break;
    long long now = 0;
    if (monotonic_ms(&now) != 0 || now - terminated >= 250) {
      if (kill(-pid, SIGKILL) != 0)
        (void)kill(pid, SIGKILL);
      (void)waitpid(pid, &status, 0);
      break;
    }
    sleep_ms(20);
  }
  return ERR_TIMEOUT;
}

static int user_package_present(const char *pkg_id) {
  const char *home = getenv("HOME");
  if (!home || !home[0] || !pkg_id || !pkg_id[0])
    return -1;
  char path[1024];
  int length = printf_sn(path, sizeof(path),
                         "%s/.local/share/plasma/plasmoids/%s", home, pkg_id);
  if (length <= 0 || (size_t)length >= sizeof(path))
    return -1;
  return lstat(path, &(struct stat){0}) == 0 ? 1 : 0;
}

static void cleanup_legacy_plasmoid(void) {
  if (user_package_present(k_legacy_package_id) != 1)
    return;
  if (access(k_package_tool, X_OK) != 0)
    return;
  char *argv[] = {(char *)k_package_tool, (char *)"--type",
                  (char *)"Plasma/Applet", (char *)"--remove",
                  (char *)k_legacy_package_id, NULL};
  (void)run_fixed_process(k_package_tool, argv, DESKTOP_TOOL_TIMEOUT_MS);
}

static int apply_plasmoid(int enabled) {
  cleanup_legacy_plasmoid();
  int system_present = (access(k_system_package, R_OK) == 0);
  int user_present = user_package_present(k_package_id);
  if (user_present < 0)
    return ERR_MISSING;
  if (enabled && (system_present || user_present))
    return ERR_SUCCESS;
  if (!enabled && !user_present)
    return ERR_SUCCESS;
  if (access(k_package_tool, X_OK) != 0)
    return ERR_UNSUPPORTED;
  if (enabled && !user_present) {
    if (access(k_package_source, R_OK) != 0)
      return ERR_MISSING;
    char *argv[] = {(char *)k_package_tool, (char *)"--type",
                    (char *)"Plasma/Applet", (char *)"--install",
                    (char *)k_package_source, NULL};
    return run_fixed_process(k_package_tool, argv,
                             DESKTOP_TOOL_TIMEOUT_MS);
  }
  if (!enabled && user_present) {
    char *argv[] = {(char *)k_package_tool, (char *)"--type",
                    (char *)"Plasma/Applet", (char *)"--remove",
                    (char *)k_package_id, NULL};
    return run_fixed_process(k_package_tool, argv,
                             DESKTOP_TOOL_TIMEOUT_MS);
  }
  return ERR_SUCCESS;
}

void desktop_session_init(desktopSESSION *session) {
  if (session)
    memset(session, 0, sizeof(*session));
}

int desktop_session_apply(desktopSESSION *session,
                          const desktopSTATE *policy) {
  if (!session || !policy || !policy->valid)
    return ERR_INVALID_ARGS;
  int result = ERR_SUCCESS;
  session->sni_enabled = policy->sni != 0;

  if (!session->initialized ||
      session->plasmoid_enabled != (policy->plasmoid != 0)) {
    result = apply_plasmoid(policy->plasmoid != 0);
    if (result != ERR_SUCCESS)
      return result;
  }
  session->initialized = 1;
  session->plasmoid_enabled = policy->plasmoid != 0;
  return ERR_SUCCESS;
}

void desktop_session_shutdown(desktopSESSION *session) {
  if (session)
    memset(session, 0, sizeof(*session));
}
