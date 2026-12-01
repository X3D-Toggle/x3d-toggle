/* GTK4 Frontend Core IPC Transport & Global Capability Layer
 * `gtk_ipc.h`
 * Pure UNIX domain socket transport to x3d-daemon, global capability flags
 * (X3D_CAP_*), reactive GObject state, and desktop process launchers.
 * Strictly zero GTK widget dependencies.
 */

#ifndef GTK_IPC_H
#define GTK_IPC_H

#include "../../build/config.h"
#include "../../include/aod.h"
#include "../../include/libc.h"
#include "error.h"
#include <gio/gdesktopappinfo.h>
#include <gio/gio.h>
#include <glib-object.h>

#ifdef __CPPCHECK__
#define G_DECLARE_FINAL_TYPE(ModuleObjName, module_obj_name, MODULE, OBJ_NAME, \
                             ParentName)                                       \
  typedef struct _##ModuleObjName ModuleObjName;                               \
  typedef struct {                                                             \
    ParentName##Class parent_class;                                            \
  } ModuleObjName##Class;                                                      \
  GType module_obj_name##_get_type(void);
#define G_DEFINE_TYPE(TN, t_n, T_P)                                            \
  static void t_n##_init(TN *self);                                            \
  static void t_n##_class_init(TN##Class *klass);                              \
  static gpointer t_n##_parent_class = NULL;                                   \
  GType t_n##_get_type(void) {                                                 \
    (void)t_n##_init;                                                          \
    (void)t_n##_class_init;                                                    \
    return (GType)0;                                                           \
  }
#endif

/* Global Capability Aliases mapped directly to daemon-probed CAP_* bits */
#define CAP_DYNAMIC_EPP   CAP_DYNAMIC_EPP
#define CAP_FLOOR_FREQ    CAP_FLOOR_FREQ
#define CAP_PREFCORE_RANK CAP_PREFCORE_RANK
#define CAP_TCP_CONG      CAP_TCP_CONG
#define CAP_PCIE_ASPM     CAP_PCIE_ASPM
#define CAP_CPU_DMA_LAT   CAP_CPU_DMA_LAT

#define TYPE_GTK_IPC (ipc_get_type())
G_DECLARE_FINAL_TYPE(gtkIPC, gtk_ipc, X3D, GTK_IPC, GObject)

typedef struct {
  guint theme_idx; /* 0=Obsidian, 1=Imperial, 2=LACT, 3=Light, 4=Dark, 5=System */
  guint color_idx; /* 0=Theme Default, 1..5=Accent overrides */
  guint font_idx;  /* 0=Theme Default, 1..4=Font overrides */
  int font_size_pt;
  guint update_interval_ms; /* 250..5000 ms (default 500) */
}ThemePrefs;

gtkIPC *ipc_new(void);

/* GObject Reactive Property Accessors */
uint64_t ipc_get_caps(const gtkIPC *self);
void ipc_set_caps(gtkIPC *self, uint64_t caps);
gboolean ipc_get_force_unsupported(const gtkIPC *self);
void ipc_set_force_unsupported(gtkIPC *self, gboolean force);
gboolean ipc_get_adv_enabled(const gtkIPC *self);
void ipc_set_adv_enabled(gtkIPC *self, gboolean enabled);
gboolean ipc_get_dev_enabled(const gtkIPC *self);
void ipc_set_dev_enabled(gtkIPC *self, gboolean enabled);
gboolean ipc_get_aod_supported(const gtkIPC *self);
void ipc_set_aod_supported(gtkIPC *self, gboolean supported);
gboolean ipc_get_aod_reboot_pending(const gtkIPC *self);
void ipc_set_aod_reboot_pending(gtkIPC *self, gboolean pending);
guint ipc_get_update_interval_ms(const gtkIPC *self);
void ipc_set_update_interval_ms(gtkIPC *self, guint ms);
gboolean ipc_has_cap(const gtkIPC *self, uint64_t cap_mask);

/* Core UNIX Socket IPC Transport & Framing */
int ipc_send(const char *cmd, char *resp, size_t resp_len);
gboolean ipc_cmd_ok(const char *cmd);
gboolean ipc_kv_get(const char *haystack, const char *key, char sep,
                        char *out, size_t out_sz);
const char *ipc_config_get(const char *key);
gboolean ipc_config_set(const char *key, const char *value);
gboolean ipc_advanced_get(const char *sysctl_key, char *out, size_t out_sz);
gboolean ipc_advanced_set(const char *sysctl_key, const char *value);
void ipc_read_aod_live(AodLiveStats *out);

/* Shared Topology IPC Helper (used by CPU, Thread Settings & Popups) */
int ipc_read_topology_masks(char *cache_out, size_t cache_sz,
                                char *freq_out, size_t freq_sz,
                                int *ccd1_start, int *total_cores);
int ipc_read_topology(char *mask_out, size_t mask_sz, int *ccd1_start,
                          int *total_cores);

/* Desktop-Session Process & Tool Launchers */
void ipc_spawn(char **args, char **env);
void ipc_spawn_terminal(const char *cmd_str);
gboolean ipc_is_tool_available(const char *bin_name,
                                   const char *desktop_id);
void ipc_launch_desktop_tool(const char *bin_name, const char *arg1,
                                 const char *desktop_id);

/* User Preferences (~/.config/x3d-toggle/gtk.conf) */
void ipc_load_theme_prefs(ThemePrefs *prefs);
gboolean ipc_save_theme_prefs(const ThemePrefs *prefs);

#endif /* GTK_IPC_H */
