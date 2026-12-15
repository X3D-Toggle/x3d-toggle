#include "buttons.h"

#include "error.h"
#include "ipc.h"
#include "xui.h"

extern char **environ;

static const buttonSPEC k_buttons[] = {
    {"reset", "Reset", BUTTON_IPC_ACTION, "RESTORE_DEFAULTS", NULL, NULL,
     NULL, 1, 1},
    {"lact", "LACT", BUTTON_EXTERNAL, NULL, NULL, NULL, "lact", 0, 1},
    {"corectrl", "CoreCtrl", BUTTON_EXTERNAL, NULL, NULL, NULL, "corectrl",
     0, 1},
    {"advanced", "Advanced Options", BUTTON_IPC_TOGGLE, NULL,
     "SET_CONFIG ADVANCED_CONFIG_ENABLE 1",
     "SET_CONFIG ADVANCED_CONFIG_ENABLE 0", NULL, 0, 1},
    {"developer", "Developer Mode", BUTTON_IPC_TOGGLE, NULL,
     "SET_CONFIG DEV_ENABLE 1", "SET_CONFIG DEV_ENABLE 0", NULL, 0, 1},
    {"force-unsupported", "Force Show Unsupported Options",
     BUTTON_IPC_TOGGLE, NULL,
     "SET_CONFIG FORCE_UNSUPPORTED_DISPLAY 1",
     "SET_CONFIG FORCE_UNSUPPORTED_DISPLAY 0", NULL, 0, 1},
    {"debug", "Real-Time Observer", BUTTON_EXTERNAL, NULL, NULL, NULL,
     "x3d-debug", 0, DEV_BUILD_ENABLED},
    {"service-boot", "Systemd Unit Boot Persistence",
     BUTTON_IPC_TOGGLE, NULL, "UNIT_BOOT_ENABLE 1",
     "UNIT_BOOT_ENABLE 0", NULL, 0, 1},
    {"emergency-override", "Emergency Override", BUTTON_IPC_ACTION,
     "EMERGENCY OVERRIDE", NULL, NULL, NULL, 1, 1},
};

const buttonSPEC *button_catalog(size_t *count) {
  if (count)
    *count = sizeof(k_buttons) / sizeof(k_buttons[0]);
  return k_buttons;
}

const buttonSPEC *button_find(const char *id) {
  if (!id || !id[0])
    return NULL;
  for (size_t i = 0; i < sizeof(k_buttons) / sizeof(k_buttons[0]); i++) {
    if (strcmp(k_buttons[i].id, id) == 0)
      return &k_buttons[i];
  }
  return NULL;
}

int button_launcher_supported(const char *launcher_id) {
  return launcher_id &&
         (strcmp(launcher_id, "lact") == 0 ||
          strcmp(launcher_id, "corectrl") == 0 ||
          (DEV_BUILD_ENABLED && strcmp(launcher_id, "x3d-debug") == 0));
}

static int desktop_entry_exists(const char *desktop_id) {
  if (!desktop_id || !desktop_id[0])
    return 0;
  char path[256];
  printf_sn(path, sizeof(path),
            "/var/lib/flatpak/exports/share/applications/%s", desktop_id);
  if (access(path, F_OK) == 0)
    return 1;
  const char *home = getenv("HOME");
  if (home && home[0]) {
    printf_sn(path, sizeof(path),
              "%s/.local/share/flatpak/exports/share/applications/%s", home,
              desktop_id);
    if (access(path, F_OK) == 0)
      return 1;
  }
  return 0;
}

int button_launcher_installed(const char *launcher_id) {
  if (!launcher_id || !launcher_id[0])
    return 0;
  if (strcmp(launcher_id, "lact") == 0) {
    return access("/usr/bin/lact", X_OK) == 0 ||
           desktop_entry_exists("io.github.ilya_zlobintsev.LACT.desktop");
  }
  if (strcmp(launcher_id, "corectrl") == 0) {
    return access("/usr/bin/corectrl", X_OK) == 0 ||
           desktop_entry_exists("org.corectrl.CoreCtrl.desktop");
  }
  if (strcmp(launcher_id, "x3d-debug") == 0) {
#if DEV_BUILD_ENABLED
    return access("/usr/lib/x3d-toggle/extras/dev/dev-toolsets/debug.sh",
                  X_OK) == 0;
#else
    return 0;
#endif
  }
  return 0;
}

static int button_wait_reaper(pid_t pid) {
  if (pid <= 0)
    return ERR_IO;
  return ipc_wait_process(pid, 1000);
}

static int button_spawn_fixed(char *const argv[]) {
  if (!argv || !argv[0] || argv[0][0] != '/')
    return ERR_INVALID_ARGS;
  if (access(argv[0], X_OK) != 0)
    return ERR_UNSUPPORTED;

  pid_t first = fork();
  if (first < 0)
    return ERR_IO;
  if (first == 0) {
    pid_t second = fork();
    if (second == 0) {
      execve(argv[0], argv, environ);
      _exit(127);
    }
    _exit(second < 0 ? 1 : 0);
  }
  return button_wait_reaper(first);
}

int button_launch(const char *launcher_id) {
  if (!launcher_id || !launcher_id[0])
    return ERR_INVALID_ARGS;

  if (strcmp(launcher_id, "lact") == 0) {
    char *args[] = {(char *)"/usr/bin/lact", (char *)"gui", NULL};
    return button_spawn_fixed(args);
  }
  if (strcmp(launcher_id, "corectrl") == 0) {
    char *args[] = {(char *)"/usr/bin/corectrl", NULL};
    return button_spawn_fixed(args);
  }
  if (strcmp(launcher_id, "x3d-debug") == 0) {
#if DEV_BUILD_ENABLED
    if (access("/usr/lib/x3d-toggle/extras/dev/dev-toolsets/debug.sh",
               X_OK) != 0)
      return ERR_UNSUPPORTED;
    char *unit_args[] = {(char *)"/usr/bin/systemctl", (char *)"start",
                         (char *)"x3d-toggle-debug.service", NULL};
    if (ipc_run_process(unit_args[0], unit_args, IPC_SERVICE_TIMEOUT_MS, 1) !=
        ERR_SUCCESS)
      return ERR_POLKIT;
    char *args[] = {(char *)"/usr/bin/x3d-toggle", (char *)"debug",
                    (char *)"--gui-term", NULL};
    return button_spawn_fixed(args);
#else
    return ERR_UNSUPPORTED;
#endif
  }
  return ERR_UNSUPPORTED;
}

int button_execute(const buttonSPEC *button, modelSTATE *model,
                       int enabled, int confirmed) {
  if (!button)
    return ERR_INVALID_ARGS;
  if (button->confirm_required && !confirmed)
    return ERR_PERMISSION;
  if (!button->backend_ready || button->kind == BUTTON_UNSUPPORTED)
    return ERR_UNSUPPORTED;
  if (button->kind == BUTTON_EXTERNAL)
    return button_launch(button->launcher_id);

  const char *command = button->command;
  if (button->kind == BUTTON_IPC_TOGGLE)
    command = enabled ? button->command_on : button->command_off;
  if (!command || !command[0])
    return ERR_SYNTAX;
  char response[256] = {0};
  return model_send(model, command, response, sizeof(response));
}