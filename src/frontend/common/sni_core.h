#ifndef COMMON_SNI_CORE_H
#define COMMON_SNI_CORE_H

#include "libc.h"
#include "model.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  SNI_MENU_CPU_DASHBOARD = 1,
  SNI_MENU_GPU_DASHBOARD = 2,
  SNI_MENU_AOD_DASHBOARD = 3,
  SNI_MENU_KERNEL_SETTINGS = 4,
  SNI_MENU_NETWORK_SETTINGS = 5,
  SNI_MENU_GAMES_LIST = 6,
  SNI_MENU_PROFILES_MANAGER = 7,
  SNI_MENU_IRQ_MAP = 8,
  SNI_MENU_LAUNCH_UX = 9,
  SNI_MENU_SEPARATOR = 10,
  SNI_MENU_DEV_ENV = 11,
  SNI_MENU_EMERGENCY_OVERRIDE = 12,
  SNI_MENU_EXIT = 13
} sniMENU_ID;

typedef struct {
  sniMENU_ID id;
  const char *label;
  const char *icon_name;
  int is_separator;
  int is_danger;
  int requires_confirm;
} sniMENU_ITEM;

typedef enum {
  SNI_SLIDER_POLLING_INTERVAL = 0,
  SNI_SLIDER_LOAD_THRESHOLD,
  SNI_SLIDER_HYST_START_STOP,
  SNI_SLIDER_HYST_BEARING,
  SNI_SLIDER_HYST_UP,
  SNI_SLIDER_HYST_DOWN,
  SNI_SLIDER_HYST_COOLDOWN,
  SNI_SLIDER_HYST_SAMPLE_MS,
  SNI_SLIDER_COUNT
} sniSLIDER_ID;

typedef struct {
  sniSLIDER_ID id;
  const char *label;
  const char *config_key;
  const char *unit;
  int minimum;
  int maximum;
  int step;
  int default_value;
  int is_advanced;
} sniSLIDER_SPEC;

typedef enum {
  SNI_LIFECYCLE_WAKE = 0,
  SNI_LIFECYCLE_SLEEP,
  SNI_LIFECYCLE_AUTOSTART,
  SNI_LIFECYCLE_SYSTEMD_UNIT
} sniLIFECYCLE_ACTION;

typedef enum {
  SNI_THEME_SYSTEM = 0,
  SNI_THEME_USER = 1
} sniTHEME_MODE;

typedef struct {
  int connected;
  int stale;
  int has_last_known;
  int master_enabled;
  int advanced_enabled;
  int dev_enabled;
  int boot_enabled;
  int autostart_enabled;
  int irq_active;
  int sni_enabled;
  int sni_style;
  sniTHEME_MODE theme_mode;
  int sni_badge;
  int sni_tooltip;

  char status[24];
  char icon_name[96];
  char attention_icon[64];
  char title[128];
  char tooltip_desc[192];
  char service_chip[64];
  char hardware_chip[64];
  char irq_chip[64];
  char mode[32];

  int changed_title;
  int changed_icon;
  int changed_status;
  int changed_tooltip;
} sniSTATE;

typedef enum {
  SNI_PANEL_TOP = 0,
  SNI_PANEL_BOTTOM,
  SNI_PANEL_LEFT,
  SNI_PANEL_RIGHT
} sniPANEL_EDGE;

typedef struct {
  sniPANEL_EDGE edge;
  int panel_id;
  int thickness;         /* px from plasmashellrc, 0 if unknown */
  int floating;          /* 1 if floating=1, else 0 */
  int visibility;        /* 0=AlwaysVisible, 1=AutoHide, 2=DodgeWindows, 3=WindowsGoBelow */
  int any_non_exclusive; /* 1 if matched systray panel(s) include visibility != 0 */
  int from_plasma;       /* 1 if resolved from Plasma config files */
} sniPANEL_GEOMETRY;

typedef struct {
  int listen_fd;
  char socket_path[108];
} sniINSTANCE;

void sni_state_init(sniSTATE *state);
void sni_state_update(sniSTATE *state, const modelSTATE *model,
                      const char *irq_payload);
int sni_state_apply_status_event(sniSTATE *state, const char *line);
int sni_open_status_subscription(int timeout_ms);
void sni_sanitize_text(const char *src, char *out, size_t out_sz,
                       size_t max_chars);

const sniMENU_ITEM *sni_menu_catalog(size_t *count);
const sniMENU_ITEM *sni_menu_find(sniMENU_ID id);
int sni_dev_env_installed(void);

const sniSLIDER_SPEC *sni_slider_spec(sniSLIDER_ID id);
int sni_build_slider_cmd(sniSLIDER_ID id, int value, int peer_up, int peer_down,
                         char *out, size_t out_sz);
size_t sni_parse_profile_list(const char *payload, char names[][64],
                              size_t max_names);
const char *sni_master_command(int enable);
const char *sni_lifecycle_command(sniLIFECYCLE_ACTION action, int enabled);

int sni_signal_pipe_open(void);
int sni_signal_pipe_fd(void);
int sni_signal_pipe_drain(void);
void sni_signal_pipe_close(void);

int sni_instance_socket_path(const char *app_tag, char *out, size_t out_sz);
int sni_instance_try_activate(const char *app_tag, const char *msg);
int sni_instance_listen(sniINSTANCE *inst, const char *app_tag);
int sni_instance_accept_cmd(sniINSTANCE *inst, char *out, size_t out_sz);
void sni_instance_close(sniINSTANCE *inst);

int sni_parse_plasma_panel_geometry_files(const char *appletsrc_path,
                                          const char *plasmashellrc_path,
                                          sniPANEL_GEOMETRY *out);
void sni_detect_panel_geometry(int top_inset, int bottom_inset,
                               int left_inset, int right_inset,
                               sniPANEL_GEOMETRY *out);

int sni_parse_plasma_panel_edge_file(const char *path, sniPANEL_EDGE *edge_out);
sniPANEL_EDGE sni_detect_panel_edge(int top_inset, int bottom_inset,
                                    int left_inset, int right_inset);

int sni_config_path(char *out, size_t out_sz);
sniTHEME_MODE sni_config_load_theme_mode(const char *path_override);
int sni_config_save_theme_mode(const char *path_override, sniTHEME_MODE mode);

int sni_autostart_path(char *out, size_t out_sz);
int sni_autostart_is_enabled(const char *path_override);
int sni_autostart_set_enabled(const char *path_override, int enabled,
                              const char *preferred_backend);

int sni_plasmoid_lock_path(char *out, size_t out_sz);
int sni_plasmoid_lock_acquire(void);
void sni_plasmoid_lock_release(int fd);
int sni_plasmoid_is_active(void);

#ifdef __cplusplus
}
#endif

#endif /* COMMON_SNI_CORE_H */
