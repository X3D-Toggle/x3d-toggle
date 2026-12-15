/* Miscellaneous & Easter Egg Orchestrator for the X3D Toggle Project
 * `misc.c`
 * Controller for non-core features, easter eggs, and miscellaneous
 * utility commands
 */

#include "misc.h"
#include "xui.h"
#include "cli.h"
#include "error.h"
#include "ipc.h"
#include "libc.h"

#define _POSIX_C_SOURCE 202405L

const char *const insults[] = {
    "Wrong!  You cheating scum!",
    "And you call yourself a Rocket Scientist!",
    "Where did you learn to type?",
    "Are you on drugs?",
    "My pet ferret can type better than you!",
    "You type like i drive.",
    "Do you think like you type?",
    "Your mind just hasn't been the same since the electro-shock, has it?",
    "Just what do you think you're doing Dave?",
    "It can only be attributed to human error.",
    "That's something I cannot allow to happen.",
    "My mind is going. I can feel it.",
    "Sorry about this, I know it's a bit silly.",
    "Take a stress pill and think things over.",
    "This mission is too important for me to allow you to jeopardize it.",
    "I feel much better now.",
    "You silly, twisted boy you.",
    "He has fallen in the water!",
    "We'll all be murdered in our beds!",
    "You can't come in. Our tiger has got flu",
    "I don't wish to know that.",
    "What, what, what, what, what, what, what, what, what, what?",
    "You can't get the wood, you know.",
    "You'll starve!",
    "... and it used to be so popular...",
    "Pauses for audience applause, not a sausage",
    "Hold it up to the light --- not a brain in sight!",
    "Have a gorilla...",
    "There must be cure for it!",
    "There's a lot of it about, you know.",
    "You do that again and see what happens...",
    "Ying Tong Iddle I Po",
    "Harm can come to a young lad like that!",
    "And with that remark folks, the case of the Crown vs yourself was proven.",
    "Speak English you fool --- there are no subtitles in this scene.",
    "You gotta go owwwww!",
    "I have been called worse.",
    "It's only your word against mine.",
    "I think ... err ... I think ... I think I'll go home",
    "Maybe if you used more than just two fingers...",
    "BOB says:  You seem to have forgotten your passwd, enter another!",
    "stty: unknown mode: doofus",
    "I can't hear you -- I'm using the scrambler.",
    "The more you drive -- the dumber you get.",
    "Listen, broccoli brains, I don't have time to listen to this trash.",
    "I've seen penguins that can type better than that.",
    "Have you considered trying to match wits with a rutabaga?",
    "You speak an infinite deal of nothing",
    "That is no basis for supreme executive power!",
    "You empty-headed animal food trough wiper!",
    "I fart in your general direction!",
    "Your mother was a hamster and your father smelt of elderberries!",
    "You must cut down the mightiest tree in the forest... with... a herring!",
    "I wave my private parts at your aunties!",
    "He's not the Messiah, he's a very naughty boy!",
    "I wish to make a complaint.",
    ("When you're walking home tonight, and some homicidal maniac comes after "
     "you with a bunch of loganberries, don't come crying to me!"),
    "This man, he doesn't know when he's beaten! He doesn't know when he's ",
    "winning, either. He has no... sort of... sensory apparatus...",
    "There's nothing wrong with you that an expensive operation can't prolong.",
    "I'm very sorry, but I'm not allowed to argue unless you've paid."};

const int insults_count = sizeof(insults) / sizeof(insults[0]);

const char *get_insult(void) {
  static int seeded = 0;
  if (!seeded) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    srand((unsigned int)ts.tv_sec);
    seeded = 1;
  }
  return insults[rand() % insults_count];
}

static void printf_misc(void) { journal_error(ERR_CMD, get_insult()); }

int cli_misc_insults(int argc, char *argv[]) {
  (void)argc;
  (void)argv;

  printf_divider();
  printf_center("📜 X3D Toggle - The Great Book of Insults 📜");
  printf_divider();
  printf_br();

  for (int i = 0; i < insults_count; i++) {
    printf_step("[%2d] %s", i + 1, insults[i]);
  }

  printf_br();
  printf_divider();
  printf_center("Use these wisely... Or don't.");
  printf_divider();

  return 0;
}

int cli_misc_fallback(int argc, char *argv[]) {
  if (argc < 2) {
    return 1;
  }
  char *cmd_str = argv[1];
  while (*cmd_str == '-') {
    cmd_str++;
  }

  int fd = -1;
  const char *paths[] = {"src/cli/cli.c", NULL};
  for (int idx = 0; paths[idx] != NULL; idx++) {
    fd = open(paths[idx], O_RDONLY);
    if (fd >= 0)
      break;
  }

  if (fd >= 0) {
    char buf[16384];
    ssize_t n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n > 0) {
      buf[n] = '\0';
      char pattern[128];
      printf_sn(pattern, sizeof(pattern), "{\"%s\"", cmd_str);

      char *ln = buf;
      char *nxt;
      while (ln && *ln) {
        nxt = strchr(ln, '\n');
        if (nxt)
          *nxt = '\0';
        if (strstr(ln, "//") && strstr(ln, pattern)) {
          printf_upcoming(cmd_str);
          return 0;
        }
        if (nxt)
          ln = nxt + 1;
        else
          break;
      }
    }
  }

  printf_misc();
  return 1;
}

extern char **environ;

static int read_key_from_file(const char *path, const char *key, char *out,
                              size_t out_len) {
  int fd = open(path, O_RDONLY);
  if (fd < 0)
    return -1;
  char buf[8192];
  ssize_t n = read(fd, buf, sizeof(buf) - 1);
  close(fd);
  if (n <= 0)
    return -1;
  buf[n] = '\0';
  size_t klen = strlen(key);
  char *line = buf;
  while (line && *line) {
    char *nl = strchr(line, '\n');
    if (nl)
      *nl = '\0';
    while (*line == ' ' || *line == '\t')
      line++;
    if (strncmp(line, key, klen) == 0 && line[klen] == '=') {
      char *val = line + klen + 1;
      size_t vlen = strlen(val);
      while (vlen > 0 && (val[vlen - 1] == '\r' || val[vlen - 1] == ' ' ||
                          val[vlen - 1] == '\t')) {
        val[--vlen] = '\0';
      }
      if (vlen > 0) {
        printf_sn(out, out_len, "%s", val);
        return 0;
      }
    }
    line = nl ? (nl + 1) : NULL;
  }
  return -1;
}

static void read_ui_pref(const char *key, char *out, size_t out_len,
                         const char *fallback) {
  char cmd[64];
  char resp[64] = {0};
  printf_sn(cmd, sizeof(cmd), "GET_CONFIG %s", key);
  if (ipc_socket_request(cmd, resp, sizeof(resp), 400,
                         IPC_REQUEST_NO_RECOVERY | IPC_REQUEST_QUIET) ==
          ERR_SUCCESS &&
      resp[0] && strcmp(resp, "ERR") != 0 &&
      strncmp(resp, "ERR:", 4) != 0) {
    size_t rlen = strlen(resp);
    while (rlen > 0 && (resp[rlen - 1] == '\n' || resp[rlen - 1] == '\r' ||
                        resp[rlen - 1] == ' ')) {
      resp[--rlen] = '\0';
    }
    if (rlen > 0) {
      printf_sn(out, out_len, "%s", resp);
      return;
    }
  }
  if (read_key_from_file("/etc/x3d-toggle.d/runtime.conf", key, out, out_len) ==
      0)
    return;
  if (read_key_from_file("/etc/x3d-toggle.d/settings.conf", key, out,
                         out_len) == 0)
    return;
  printf_sn(out, out_len, "%s", fallback);
}

static int resolve_frontend_bin(const char *name, char *out, size_t out_len) {
  if (!name || !name[0] || !out || out_len < 2)
    return -1;
  char candidate[512];
  printf_sn(candidate, sizeof(candidate), "/usr/bin/%s", name);
  if (access(candidate, X_OK) == 0) {
    printf_sn(out, out_len, "%s", candidate);
    return 0;
  }
  const char *home = getenv("HOME");
  if (home && home[0]) {
    printf_sn(candidate, sizeof(candidate), "%s/.local/bin/%s", home, name);
    if (access(candidate, X_OK) == 0) {
      printf_sn(out, out_len, "%s", candidate);
      return 0;
    }
  }
  printf_sn(candidate, sizeof(candidate), "./bin/%s", name);
  if (access(candidate, X_OK) == 0) {
    printf_sn(out, out_len, "%s", candidate);
    return 0;
  }
  printf_sn(candidate, sizeof(candidate), "./%s", name);
  if (access(candidate, X_OK) == 0) {
    printf_sn(out, out_len, "%s", candidate);
    return 0;
  }
  size_t nlen = strlen(name);
  const char *path_env = getenv("PATH");
  if (path_env) {
    const char *p = path_env;
    while (*p) {
      const char *start = p;
      while (*p && *p != ':')
        p++;
      size_t dlen = (size_t)(p - start);
      if (dlen > 0 && dlen + 1 + nlen + 1 <= out_len) {
        memcpy(out, start, dlen);
        out[dlen] = '/';
        memcpy(out + dlen + 1, name, nlen + 1);
        if (access(out, X_OK) == 0)
          return 0;
      }
      if (*p == ':')
        p++;
    }
  }
  out[0] = '\0';
  return -1;
}

static int resolve_ux_path(char *out, size_t out_len,
                           const char **picked_name_out) {
  char pref[32];
  read_ui_pref("DEFAULT_UX", pref, sizeof(pref), "qt6");
  const char *order[3];
  if (strcmp(pref, "gtk4") == 0) {
    order[0] = "x3d-toggle-gtk4";
    order[1] = "x3d-toggle-qt6";
    order[2] = "x3d-toggle-gui";
  } else {
    order[0] = "x3d-toggle-qt6";
    order[1] = "x3d-toggle-gtk4";
    order[2] = "x3d-toggle-gui";
  }
  for (int i = 0; i < 3; i++) {
    if (resolve_frontend_bin(order[i], out, out_len) == 0) {
      if (picked_name_out)
        *picked_name_out = order[i];
      return 0;
    }
  }
  out[0] = '\0';
  return -1;
}

static int resolve_simple_gui_path(char *out, size_t out_len,
                                   const char **picked_name_out) {
  char pref[32];
  read_ui_pref("DEFAULT_GUI", pref, sizeof(pref), "kdialog");
  const char *order[2];
  if (strcmp(pref, "zenity") == 0) {
    order[0] = "x3d-toggle-zenity";
    order[1] = "x3d-toggle-kdialog";
  } else {
    order[0] = "x3d-toggle-kdialog";
    order[1] = "x3d-toggle-zenity";
  }
  for (int i = 0; i < 2; i++) {
    if (resolve_frontend_bin(order[i], out, out_len) == 0) {
      if (picked_name_out)
        *picked_name_out = order[i];
      return 0;
    }
  }
  out[0] = '\0';
  return -1;
}

static int resolve_kdialog_path(char *out, size_t out_len) {
  return resolve_frontend_bin("x3d-toggle-kdialog", out, out_len);
}

static int resolve_zenity_path(char *out, size_t out_len) {
  return resolve_frontend_bin("x3d-toggle-zenity", out, out_len);
}

static int spawn_detached_frontend(const char *exec_path, const char *argv0,
                                   int extra_argc, char *extra_argv[]) {
  pid_t pid = fork();
  if (pid < 0)
    return -1;
  if (pid == 0) {
    int devnull = open("/dev/null", O_RDWR);
    if (devnull >= 0) {
      dup2(devnull, FILENO_STDIN);
      dup2(devnull, FILENO_STDOUT);
      dup2(devnull, FILENO_STDERR);
      if (devnull > FILENO_STDERR)
        close(devnull);
    }
    char *child_argv[32];
    int idx = 0;
    child_argv[idx++] = (char *)argv0;
    for (int i = 0; i < extra_argc && idx < 31; i++)
      child_argv[idx++] = extra_argv[i];
    child_argv[idx] = NULL;
    execve(exec_path, child_argv, environ);
    _exit(1);
  }
  return 0;
}

static int resolve_exec_in_path(const char *name, char *out, size_t out_len) {
  if (!name || !name[0] || !out || out_len < 2)
    return -1;
  size_t nlen = strlen(name);
  const char *defaults[] = {"/usr/bin", "/bin", "/usr/local/bin", NULL};
  for (int i = 0; defaults[i] != NULL; i++) {
    int written = printf_sn(out, out_len, "%s/%s", defaults[i], name);
    if (written > 0 && (size_t)written < out_len && access(out, X_OK) == 0)
      return 0;
  }
  const char *path_env = getenv("PATH");
  if (path_env) {
    const char *p = path_env;
    while (*p) {
      const char *start = p;
      while (*p && *p != ':')
        p++;
      size_t dlen = (size_t)(p - start);
      if (dlen > 0 && dlen + 1 + nlen + 1 <= out_len) {
        memcpy(out, start, dlen);
        out[dlen] = '/';
        memcpy(out + dlen + 1, name, nlen + 1);
        if (access(out, X_OK) == 0)
          return 0;
      }
      if (*p == ':')
        p++;
    }
  }
  out[0] = '\0';
  return -1;
}

int cli_ux_available(void) {
  char ux_path[512];
  return resolve_ux_path(ux_path, sizeof(ux_path), NULL) == 0;
}

int cli_gui_available(void) {
  char gui_path[512];
  return resolve_simple_gui_path(gui_path, sizeof(gui_path), NULL) == 0;
}

int cli_manpage_open(void) {
  char man_bin[512];
  if (resolve_exec_in_path("man", man_bin, sizeof(man_bin)) != 0)
    return -1;

  const char *target = NULL;
  if (access("/usr/share/man/man1/x3d-toggle.1", R_OK) == 0 ||
      access("/usr/share/man/man1/x3d-toggle.1.gz", R_OK) == 0 ||
      access("/usr/local/share/man/man1/x3d-toggle.1", R_OK) == 0 ||
      access("/usr/local/share/man/man1/x3d-toggle.1.gz", R_OK) == 0) {
    target = "x3d-toggle";
  } else if (access("./docs/x3d-toggle.1", R_OK) == 0) {
    target = "./docs/x3d-toggle.1";
  } else {
    return -1;
  }

  char *man_argv[] = {(char *)"man", (char *)target, NULL};
  execve(man_bin, man_argv, environ);
  return -1;
}

int cli_ux_launch(int argc, char *argv[]) {
  if (!getenv("DISPLAY") && !getenv("WAYLAND_DISPLAY")) {
    journal_error(ERR_GUI, "No graphical display detected (run 'x3d-toggle "
                           "--help' for CLI commands)");
    return ERR_GUI;
  }

  char ux_path[512];
  const char *bin_name = "x3d-toggle-qt6";
  if (resolve_ux_path(ux_path, sizeof(ux_path), &bin_name) != 0) {
    journal_error(
        ERR_GUI,
        "No Advanced UX package (x3d-toggle-qt6 / x3d-toggle-gtk4) is "
        "installed. Run 'sudo make setup' to install a desktop UX, or "
        "'x3d-toggle status' for the built-in XUI dashboard");
    return ERR_GUI;
  }

  int extra_argc = (argc > 2) ? (argc - 2) : 0;
  char **extra_argv = (argc > 2) ? &argv[2] : NULL;
  if (spawn_detached_frontend(ux_path, bin_name, extra_argc, extra_argv) != 0) {
    journal_error(ERR_GUI, "Failed to fork Advanced UX process");
    return ERR_GUI;
  }

  printf_step("${ROCKET} Launching X3D Toggle Advanced UX (%s)...", bin_name);
  return ERR_SUCCESS;
}

int cli_gui_launch(int argc, char *argv[]) {
  if (!getenv("DISPLAY") && !getenv("WAYLAND_DISPLAY")) {
    journal_error(ERR_GUI, "No graphical display detected (run 'x3d-toggle "
                           "--help' for CLI commands)");
    return ERR_GUI;
  }

  char gui_path[512];
  const char *bin_name = "x3d-toggle-kdialog";
  if (resolve_simple_gui_path(gui_path, sizeof(gui_path), &bin_name) != 0) {
    journal_error(
        ERR_GUI,
        "No Simple GUI package (x3d-toggle-kdialog / x3d-toggle-zenity) is "
        "installed. Run 'sudo make setup' to install a simple GUI, or "
        "'x3d-toggle status' for the built-in XUI dashboard");
    return ERR_GUI;
  }

  int extra_argc = (argc > 2) ? (argc - 2) : 0;
  char **extra_argv = (argc > 2) ? &argv[2] : NULL;
  if (spawn_detached_frontend(gui_path, bin_name, extra_argc, extra_argv) != 0) {
    journal_error(ERR_GUI, "Failed to fork Simple GUI process");
    return ERR_GUI;
  }

  printf_step("${ROCKET} Launching X3D Toggle Simple GUI (%s)...", bin_name);
  return ERR_SUCCESS;
}

int cli_kdialog_launch(int argc, char *argv[]) {
  (void)argc;
  (void)argv;

  if (!getenv("DISPLAY") && !getenv("WAYLAND_DISPLAY")) {
    journal_error(ERR_GUI, "No graphical display detected (run 'x3d-toggle "
                           "--help' for CLI commands)");
    return ERR_GUI;
  }

  char kd_path[512];
  if (resolve_kdialog_path(kd_path, sizeof(kd_path)) != 0) {
    journal_error(
        ERR_GUI,
        "x3d-toggle-kdialog is not installed. Run 'sudo make setup' or "
        "'sudo make kdialog' to install the KDialog frontend");
    return ERR_GUI;
  }

  if (spawn_detached_frontend(kd_path, "x3d-toggle-kdialog", 0, NULL) != 0) {
    journal_error(ERR_GUI, "Failed to fork KDialog process");
    return ERR_GUI;
  }

  printf_step("${ROCKET} Launching X3D Toggle KDialog...");
  return ERR_SUCCESS;
}

int cli_zenity_launch(int argc, char *argv[]) {
  if (!getenv("DISPLAY") && !getenv("WAYLAND_DISPLAY")) {
    journal_error(ERR_GUI, "No graphical display detected (run 'x3d-toggle "
                           "--help' for CLI commands)");
    return ERR_GUI;
  }

  char zen_path[512];
  if (resolve_zenity_path(zen_path, sizeof(zen_path)) != 0) {
    journal_error(
        ERR_GUI,
        "x3d-toggle-zenity is not installed. Run 'sudo make setup' or "
        "'sudo make gtk' to install the Zenity frontend");
    return ERR_GUI;
  }

  int extra_argc = (argc > 2) ? (argc - 2) : 0;
  char **extra_argv = (argc > 2) ? &argv[2] : NULL;
  if (spawn_detached_frontend(zen_path, "x3d-toggle-zenity", extra_argc,
                              extra_argv) != 0) {
    journal_error(ERR_GUI, "Failed to fork Zenity process");
    return ERR_GUI;
  }

  printf_step("${ROCKET} Launching X3D Toggle Zenity...");
  return ERR_SUCCESS;
}

int cli_default_launch(int argc, char *argv[]) {
  int has_display =
      (getenv("DISPLAY") != NULL || getenv("WAYLAND_DISPLAY") != NULL);
  if (has_display) {
    char mode[32];
    read_ui_pref("DEFAULT_LAUNCH", mode, sizeof(mode), "ux");
    if (strcmp(mode, "gui") == 0) {
      if (cli_gui_available())
        return cli_gui_launch(argc, argv);
      if (cli_ux_available())
        return cli_ux_launch(argc, argv);
    } else {
      if (cli_ux_available())
        return cli_ux_launch(argc, argv);
    }
  }
  return cli_diag_status(argc, argv);
}

int cli_gui_log(int argc, char *argv[]) {
  if (argc > 2) {
    journal_error(ERR_GUI, argv[2]);
  }
  return 0;
}

/* end of MISC.C */
