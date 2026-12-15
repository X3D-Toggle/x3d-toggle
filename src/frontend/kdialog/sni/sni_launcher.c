#include "sni_launcher.h"

#include "libc.h"

#ifndef PACKAGE_VERSION_STR
#define PACKAGE_VERSION_STR "2.2.0"
#endif

extern char **environ;

static const char k_qt6_bin[] = "/usr/bin/x3d-toggle-qt6";
static const char k_gtk4_bin[] = "/usr/bin/x3d-toggle-gtk4";

const char *sni_select_ux_binary(const char *preferred_ux, int has_qt6,
                                 int has_gtk4) {
  if (preferred_ux && strcmp(preferred_ux, "gtk4") == 0) {
    if (has_gtk4)
      return k_gtk4_bin;
    if (has_qt6)
      return k_qt6_bin;
    return NULL;
  }
  if (has_qt6)
    return k_qt6_bin;
  if (has_gtk4)
    return k_gtk4_bin;
  return NULL;
}

#ifndef SNI_LAUNCHER_NO_MAIN
static void write_str(int fd, const char *s) {
  if (!s)
    return;
  size_t len = strlen(s);
  size_t off = 0;
  while (off < len) {
    ssize_t n = write(fd, s + off, len - off);
    if (n <= 0)
      break;
    off += (size_t)n;
  }
}

static int resolve_sibling(const char *argv0, const char *name, char *out,
                           size_t out_sz) {
  if (!argv0 || !name || !out || out_sz == 0)
    return 0;
  const char *slash = strrchr(argv0, '/');
  if (!slash)
    return 0;
  size_t dir_len = (size_t)(slash - argv0);
  size_t name_len = strlen(name);
  if (dir_len + 1 + name_len + 1 > out_sz)
    return 0;
  memcpy(out, argv0, dir_len);
  out[dir_len] = '/';
  memcpy(out + dir_len + 1, name, name_len + 1);
  return access(out, X_OK) == 0;
}

int main(int argc, char **argv) {
  if (argc == 2 && strcmp(argv[1], "--version") == 0) {
    write_str(STDOUT_FILENO, PACKAGE_VERSION_STR "\n");
    return 0;
  }
  if (argc == 2 &&
      (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0)) {
    write_str(STDOUT_FILENO, "Usage: x3d-sni [--help|--version]\n");
    return 0;
  }
  if (argc != 1) {
    write_str(STDERR_FILENO, "x3d-sni accepts no action arguments.\n");
    return 2;
  }

  const char *pref = getenv("X3D_DEFAULT_UX");
  if (!pref || !pref[0])
    pref = getenv("DEFAULT_UX");

  char sibling_qt6[512] = {0};
  char sibling_gtk4[512] = {0};
  int has_sib_qt6 =
      resolve_sibling(argv[0], "x3d-toggle-qt6", sibling_qt6,
                      sizeof(sibling_qt6));
  int has_sib_gtk4 =
      resolve_sibling(argv[0], "x3d-toggle-gtk4", sibling_gtk4,
                      sizeof(sibling_gtk4));

  const char *target = NULL;
  if (has_sib_qt6 || has_sib_gtk4) {
    const char *pick = sni_select_ux_binary(pref, has_sib_qt6, has_sib_gtk4);
    if (pick == k_qt6_bin)
      target = sibling_qt6;
    else if (pick == k_gtk4_bin)
      target = sibling_gtk4;
  } else {
    target = sni_select_ux_binary(pref, access(k_qt6_bin, X_OK) == 0,
                                  access(k_gtk4_bin, X_OK) == 0);
  }

  if (!target) {
    write_str(STDERR_FILENO,
              "x3d-sni: neither x3d-toggle-qt6 nor x3d-toggle-gtk4 is "
              "installed.\n");
    return 1;
  }

  char *exec_argv[] = {(char *)target, (char *)"--tray", NULL};
  execve(target, exec_argv, environ);
  write_str(STDERR_FILENO, "x3d-sni: failed to launch tray frontend.\n");
  return 127;
}
#endif
