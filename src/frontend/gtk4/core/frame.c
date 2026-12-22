#include "frame.h"

#include "controller.h"
#include "detached.h"
#include "error.h"
#include "libc.h"
#include "linker.h"
#include "pg_ycruncher.h"
#include "popups.h"
#include "sni_core.h"
#include "sni_gdbus.h"
#include "sni_popover_gtk.h"
#include "sni_windows_gtk.h"
#include "widgets.h"

struct frameSTATE {
  guiIPC *ipc;
  cardREGISTRY *cards;
  gtkVIEW *view;
  gtkAPP *app;
  pgCTX ctx;
  char current_page[64];
  char pending_page[64];
  timerSTATE *poll_timer;
  timerSTATE *pump_timer;
  unsigned interval_ms;
  bool suppress_navigation;
  bool force_closing;
  bool explicit_exit;
  bool guard_open;
  bool deferred_after_apply;
  bool deferred_closing;
  bool deferred_hiding;
  unsigned desktop_signature;
  bool desktop_signature_set;
  bool model_changed;

  /* SNI & tray persistence state */
  bool start_in_tray;
  bool sni_active;
  bool app_held;
  sniSTATE sni_state;
  sniGDBUS *sni_gdbus;
  sniPOPOVER_GTK *sni_popover;
  sniWINDOWS_GTK *sni_windows;
  int sni_sub_fd;
  fdWATCH *sni_sub_watch;
  timerSTATE *sni_sub_reconnect;
  char sni_sub_buf[IPC_RESPONSE_MAX];
  size_t sni_sub_len;
};

typedef struct {
  frameSTATE *frame;
  bool closing;
  bool hiding;
  char target[64];
} frameGUARD;

static void reconcile_sni(frameSTATE *frame);

gtkVIEW *frame_get_view(const frameSTATE *frame) {
  return frame ? frame->view : NULL;
}

const char *frame_get_current_page(const frameSTATE *frame) {
  return frame ? frame->current_page : NULL;
}

static void copy_text(char *out, size_t out_size, const char *text) {
  if (!out || out_size == 0)
    return;
  if (!text) {
    out[0] = '\0';
    return;
  }
  size_t length = strlen(text);
  if (length >= out_size)
    length = out_size - 1;
  memcpy(out, text, length);
  out[length] = '\0';
}

static void toast(frameSTATE *frame, const char *message) {
  if (frame && message)
    (void)toast_show(view_toast(frame->view), message, 4000);
}

static unsigned desktop_signature(const desktopSTATE *desktop) {
  if (!desktop || !desktop->valid)
    return 0;
  return ((unsigned)(desktop->pinned != 0) << 0) |
         ((unsigned)(desktop->plasmoid != 0) << 1) |
         ((unsigned)(desktop->sni != 0) << 2) |
         ((unsigned)(desktop->sni_style & 3) << 3) |
         ((unsigned)(desktop->sni_badge != 0) << 5) |
         ((unsigned)(desktop->sni_tooltip != 0) << 6) |
         ((unsigned)(desktop->sni_theme_mode != 0) << 7);
}

static void on_desktop_result(const clientJOB_RESULT *result, void *userdata) {
  frameSTATE *frame = userdata;
  if (result && result->error != ERR_SUCCESS)
    toast(frame, result->error == ERR_UNSUPPORTED
                     ? "Plasma session integration is unavailable"
                     : "Desktop integration could not be applied");
}

static void on_sni_activate(int x, int y, void *userdata) {
  (void)x;
  (void)y;
  frame_sni_toggle_popover((frameSTATE *)userdata);
}

static void on_sni_menu_item(sniMENU_ID id, void *userdata) {
  frameSTATE *frame = userdata;
  if (!frame)
    return;
  if (id == SNI_MENU_LAUNCH_UX) {
    frame_raise_main_window(frame);
    return;
  }
  if (id == SNI_MENU_EXIT) {
    frame_request_explicit_exit(frame);
    return;
  }
  if (frame->sni_windows)
    sni_windows_gtk_open(frame->sni_windows, id);
}

static void on_popover_launch_ux(void *userdata) {
  frame_raise_main_window((frameSTATE *)userdata);
}

static void on_popover_open_docs(void *userdata) {
  frameSTATE *frame = userdata;
  if (frame)
    popups_show_doc_viewer(NULL);
}

static void on_popover_open_sni_style(void *userdata) {
  frameSTATE *frame = userdata;
  if (frame)
    popups_show_sni_style(NULL, frame->ipc);
}

static void on_popover_open_dry_run(void *userdata) {
  frameSTATE *frame = userdata;
  if (frame)
    popups_show_dry_run(NULL, frame->ipc);
}

static void ensure_sni_components(frameSTATE *frame) {
  if (!frame)
    return;
  if (!frame->sni_gdbus) {
    sniGDBUS_CALLBACKS cbs = {
        .on_activate = on_sni_activate,
        .on_menu_item = on_sni_menu_item,
        .userdata = frame,
    };
    frame->sni_gdbus = sni_gdbus_new(&cbs);
  }
  if (!frame->sni_popover) {
    sniPOPOVER_CALLBACKS pcbs = {
        .on_launch_ux = on_popover_launch_ux,
        .on_open_docs = on_popover_open_docs,
        .on_open_sni_style = on_popover_open_sni_style,
        .on_open_dry_run = on_popover_open_dry_run,
        .userdata = frame,
    };
    frame->sni_popover = sni_popover_gtk_new(frame->ipc, &pcbs);
  }
  if (!frame->sni_windows)
    frame->sni_windows = sni_windows_gtk_new(&frame->ctx);
}

static void start_sni_subscription(frameSTATE *frame);

static void stop_sni_subscription(frameSTATE *frame) {
  if (!frame)
    return;
  if (frame->sni_sub_reconnect) {
    timer_remove(frame->sni_sub_reconnect);
    frame->sni_sub_reconnect = NULL;
  }
  if (frame->sni_sub_watch) {
    fd_watch_remove(frame->sni_sub_watch);
    frame->sni_sub_watch = NULL;
  }
  if (frame->sni_sub_fd >= 0) {
    close(frame->sni_sub_fd);
    frame->sni_sub_fd = -1;
  }
  frame->sni_sub_len = 0;
}

static bool on_sni_sub_reconnect(void *userdata) {
  frameSTATE *frame = userdata;
  if (!frame)
    return false;
  frame->sni_sub_reconnect = NULL;
  start_sni_subscription(frame);
  return false;
}

static bool on_sni_sub_readable(int fd, void *userdata) {
  frameSTATE *frame = userdata;
  if (!frame || fd < 0 || fd != frame->sni_sub_fd)
    return false;

  char chunk[1024];
  bool disconnected = false;
  for (;;) {
    ssize_t n = recv(fd, chunk, sizeof(chunk), MSG_DONTWAIT);
    if (n > 0) {
      if (frame->sni_sub_len + (size_t)n >= sizeof(frame->sni_sub_buf))
        frame->sni_sub_len = 0;
      memcpy(frame->sni_sub_buf + frame->sni_sub_len, chunk, (size_t)n);
      frame->sni_sub_len += (size_t)n;
      frame->sni_sub_buf[frame->sni_sub_len] = '\0';
      continue;
    }
    if (n == 0) {
      disconnected = true;
      break;
    }
    if (errno == EINTR)
      continue;
    if (errno == EAGAIN || errno == EWOULDBLOCK)
      break;
    disconnected = true;
    break;
  }

  char *nl = NULL;
  while ((nl = memchr(frame->sni_sub_buf, '\n', frame->sni_sub_len)) != NULL) {
    size_t line_len = (size_t)(nl - frame->sni_sub_buf);
    *nl = '\0';
    if (sni_state_apply_status_event(&frame->sni_state, frame->sni_sub_buf) &&
        frame->sni_gdbus &&
        (frame->sni_state.changed_title || frame->sni_state.changed_icon ||
         frame->sni_state.changed_status || frame->sni_state.changed_tooltip)) {
      sni_gdbus_update(frame->sni_gdbus, &frame->sni_state);
    }
    size_t consumed = line_len + 1;
    size_t remain = frame->sni_sub_len - consumed;
    if (remain > 0)
      memmove(frame->sni_sub_buf, frame->sni_sub_buf + consumed, remain);
    frame->sni_sub_len = remain;
    frame->sni_sub_buf[frame->sni_sub_len] = '\0';
  }

  if (disconnected) {
    if (frame->sni_sub_fd >= 0) {
      close(frame->sni_sub_fd);
      frame->sni_sub_fd = -1;
    }
    frame->sni_sub_watch = NULL;
    frame->sni_sub_len = 0;
    sni_state_update(&frame->sni_state, NULL, NULL);
    if (frame->sni_gdbus)
      sni_gdbus_update(frame->sni_gdbus, &frame->sni_state);
    if (frame->sni_active && !frame->sni_sub_reconnect) {
      frame->sni_sub_reconnect =
          timer_add(3000, false, on_sni_sub_reconnect, frame, NULL);
    }
    return false;
  }
  return true;
}

static void start_sni_subscription(frameSTATE *frame) {
  if (!frame || !frame->sni_active || frame->sni_sub_fd >= 0)
    return;
  if (!client_uses_live_socket(frame->ipc))
    return;

  int fd = sni_open_status_subscription(IPC_CONNECT_TIMEOUT_MS);
  if (fd < 0) {
    if (!frame->sni_sub_reconnect) {
      frame->sni_sub_reconnect =
          timer_add(3000, false, on_sni_sub_reconnect, frame, NULL);
    }
    return;
  }
  frame->sni_sub_fd = fd;
  frame->sni_sub_len = 0;
  frame->sni_sub_watch = fd_watch_add(fd, on_sni_sub_readable, frame, NULL);
}

static void reconcile_sni(frameSTATE *frame) {
  if (!frame || !frame->ipc)
    return;
  const modelSTATE *model = client_model_const(frame->ipc);
  bool want = (sni_plasmoid_is_active() == 0) &&
              (frame->start_in_tray ||
               (model && model->desktop.valid && model->desktop.sni != 0));
  sni_state_update(&frame->sni_state, model, NULL);

  if (want && !frame->sni_active) {
    frame->sni_active = true;
    ensure_sni_components(frame);
    if (frame->sni_gdbus)
      (void)sni_gdbus_start(frame->sni_gdbus);
    start_sni_subscription(frame);
    if (frame->app && !frame->app_held) {
      app_hold(frame->app);
      frame->app_held = true;
    }
  } else if (!want && frame->sni_active) {
    frame->sni_active = false;
    stop_sni_subscription(frame);
    if (frame->sni_popover)
      sni_popover_gtk_hide(frame->sni_popover);
    if (frame->sni_windows)
      sni_windows_gtk_close_all(frame->sni_windows);
    if (frame->sni_gdbus)
      sni_gdbus_stop(frame->sni_gdbus);
    if (frame->app && frame->app_held) {
      app_release(frame->app);
      frame->app_held = false;
    }
  }

  if (frame->sni_active) {
    if (frame->sni_gdbus)
      sni_gdbus_update(frame->sni_gdbus, &frame->sni_state);
    if (frame->sni_popover)
      sni_popover_gtk_sync(frame->sni_popover, model, NULL);
  }
}

static void reconcile_desktop(frameSTATE *frame) {
  if (!frame || !frame->ipc)
    return;
  reconcile_sni(frame);
  const desktopSTATE *policy = &client_model_const(frame->ipc)->desktop;
  if (!policy->valid)
    return;
  const unsigned signature = desktop_signature(policy);
  if (!frame->desktop_signature_set ||
      signature != frame->desktop_signature) {
    frame->desktop_signature = signature;
    frame->desktop_signature_set = true;
    if (!client_queue_desktop(frame->ipc, on_desktop_result, frame))
      toast(frame, "Desktop integration is waiting for the active request");
  }
  if (detached_enabled() != (policy->pinned != 0) &&
      !detached_set_enabled(frame->view, frame->ipc,
                            policy->pinned != 0))
    toast(frame, "Pinned desktop state could not be applied");
}

void frame_sync_sidebar_gating(frameSTATE *frame) {
  if (!frame || !frame->view || !frame->ipc)
    return;
  bool advanced = client_get_adv_enabled(frame->ipc);
  bool developer = client_get_dev_enabled(frame->ipc);
  bool yc_avail = yc_build_verified() && developer && yc_state_is_enabled();
  widgets_sync_caps(frame->ipc);
  const modelSTATE *model = client_model_const(frame->ipc);
  if (model && model->vcache[0])
    linker_broadcast_hw_mode(model->vcache);
  view_set_sidebar_row_visible(frame->view, "advanced", advanced);
  view_set_sidebar_row_visible(frame->view, "threads", advanced);
  view_set_sidebar_row_visible(frame->view, "developer", developer);
  view_set_sidebar_row_visible(frame->view, "ycruncher", yc_avail);
  if (!advanced && frame->current_page[0] &&
      (strcmp(frame->current_page, "advanced") == 0 ||
       strcmp(frame->current_page, "threads") == 0)) {
    frame_request_navigate(frame, "service_settings", true);
  } else if (!developer && frame->current_page[0] &&
             strcmp(frame->current_page, "developer") == 0) {
    frame_request_navigate(frame, "extras", true);
  } else if (!yc_avail && frame->current_page[0] &&
             strcmp(frame->current_page, "ycruncher") == 0) {
    frame_request_navigate(frame, "extras", true);
  }
}

void frame_sync_global_cta(frameSTATE *frame) {
  if (!frame || !frame->view)
    return;
  bool hide_cta = frame->current_page[0] &&
                  strcmp(frame->current_page, "ycruncher") == 0;
  view_set_global_actions_visible(frame->view, !hide_cta);
  const pgMODULE *module = linker_find_page(frame->current_page);
  bool dirty = module && module->has_dirty && module->has_dirty();
  bool staged = module && module->has_staged && module->has_staged();
  view_set_global_actions(frame->view, dirty, dirty, staged);
}

static bool apply_current(frameSTATE *frame) {
  if (!frame)
    return false;
  const pgMODULE *module = linker_find_page(frame->current_page);
  bool ok = !module || !module->apply_all || module->apply_all();
  if (!ok)
    toast(frame, "Save failed; staged edits were preserved");
  frame_sync_global_cta(frame);
  return ok;
}

static void cancel_current(frameSTATE *frame) {
  const pgMODULE *module =
      frame ? linker_find_page(frame->current_page) : NULL;
  if (module && module->cancel_all)
    module->cancel_all();
  frame_sync_global_cta(frame);
}

static void default_current(frameSTATE *frame) {
  const pgMODULE *module =
      frame ? linker_find_page(frame->current_page) : NULL;
  if (module && module->default_all)
    module->default_all();
  frame_sync_global_cta(frame);
}

static void perform_switch(frameSTATE *frame, const char *target,
                           bool sync_sidebar) {
  if (!frame || !target || !target[0] || frame->guard_open ||
      !linker_find_page(target))
    return;
  char previous[64];
  copy_text(previous, sizeof(previous), frame->current_page);
  view_show_page(frame->view, target);
  copy_text(frame->current_page, sizeof(frame->current_page), target);
  if (previous[0] &&
      (strcmp(target, "service_settings") == 0 ||
       strcmp(target, "advanced") == 0 || strcmp(target, "developer") == 0 ||
       strcmp(target, "threads") == 0 || strcmp(target, "profiles") == 0))
    (void)client_queue_refresh(frame->ipc, NULL, NULL);
  linker_activate_page(previous, target);
  if (sync_sidebar)
    view_select_sidebar_row(frame->view, target);
  view_hide_sidebar(frame->view);
  frame_sync_global_cta(frame);
}

static void finish_navigation(frameSTATE *frame, const char *target) {
  if (!frame || !target || !target[0])
    return;
  char destination[64];
  copy_text(destination, sizeof(destination), target);
  frame->guard_open = false;
  perform_switch(frame, destination, true);
}

static void destroy_guard(void *userdata) { free(userdata); }

static void on_guard_choice(dialogCHOICE choice, void *userdata) {
  frameGUARD *guard = userdata;
  if (!guard || !guard->frame)
    return;
  frameSTATE *frame = guard->frame;
  if (choice == DIALOG_SAVE) {
    if (!apply_current(frame)) {
      frame->guard_open = false;
      frame->pending_page[0] = '\0';
      return;
    }
    if (client_busy(frame->ipc)) {
      frame->deferred_after_apply = true;
      frame->deferred_closing = guard->closing;
      frame->deferred_hiding = guard->hiding;
      frame->guard_open = true;
      return;
    }
    if (guard->hiding) {
      frame->guard_open = false;
      shell_hide(frame->view);
    } else if (guard->closing) {
      frame->force_closing = true;
      frame->guard_open = false;
      shell_close(frame->view);
    } else {
      finish_navigation(frame, guard->target);
    }
  } else if (choice == DIALOG_DISCARD) {
    cancel_current(frame);
    if (guard->hiding) {
      frame->guard_open = false;
      shell_hide(frame->view);
    } else if (guard->closing) {
      frame->force_closing = true;
      frame->guard_open = false;
      shell_close(frame->view);
    } else {
      finish_navigation(frame, guard->target);
    }
  } else {
    frame->guard_open = false;
    frame->pending_page[0] = '\0';
    if (frame->current_page[0])
      view_select_sidebar_row(frame->view, frame->current_page);
  }
}

static bool open_guard(frameSTATE *frame, bool closing, bool hiding,
                       const char *target) {
  if (!frame || frame->guard_open)
    return true;
  frameGUARD *guard = calloc(1, sizeof(*guard));
  if (!guard)
    return true;
  guard->frame = frame;
  guard->closing = closing;
  guard->hiding = hiding;
  copy_text(guard->target, sizeof(guard->target), target);
  copy_text(frame->pending_page, sizeof(frame->pending_page), target);
  frame->guard_open = true;
  dialogACTION actions[] = {
      {"cancel", "Cancel", DIALOG_CANCEL, false, false},
      {"discard", "Discard", DIALOG_DISCARD, false, true},
      {"save", "Save", DIALOG_SAVE, true, false},
  };
  if (!dialog_choice(
          view_window(frame->view), "Unapplied Staged Changes",
          (closing || hiding)
              ? "Save staged changes before closing, discard them, or cancel."
              : "Save staged changes before navigating, discard them, or "
                "cancel navigation.",
          actions, sizeof(actions) / sizeof(actions[0]), DIALOG_SAVE,
          DIALOG_CANCEL, on_guard_choice, guard, destroy_guard)) {
    destroy_guard(guard);
    frame->guard_open = false;
    return true;
  }
  return true;
}

void frame_request_navigate(frameSTATE *frame, const char *target_page,
                            bool sync_sidebar) {
  (void)sync_sidebar;
  if (!frame || !target_page || !target_page[0] ||
      strcmp(frame->current_page, target_page) == 0)
    return;
  const pgMODULE *module = linker_find_page(frame->current_page);
  bool dirty = module && module->has_dirty && module->has_dirty();
  if (!dirty) {
    perform_switch(frame, target_page, true);
    return;
  }
  view_select_sidebar_row(frame->view, frame->current_page);
  (void)open_guard(frame, false, false, target_page);
}

bool frame_handle_close(frameSTATE *frame) {
  if (!frame)
    return false;
  if (frame->force_closing || frame->explicit_exit)
    return false;
  if (client_busy(frame->ipc)) {
    toast(frame, "Wait for the active IPC request before closing");
    return true;
  }
  const pgMODULE *module = linker_find_page(frame->current_page);
  bool dirty = module && module->has_dirty && module->has_dirty();
  if (frame->sni_active) {
    if (dirty)
      return open_guard(frame, false, true, frame->current_page);
    shell_hide(frame->view);
    return true;
  }
  return dirty ? open_guard(frame, true, false, frame->current_page) : false;
}

bool frame_handle_shell_action(frameSTATE *frame, shellACTION action) {
  if (!frame)
    return false;
  switch (action) {
  case SHELL_ACTION_APPLY:
    (void)apply_current(frame);
    return true;
  case SHELL_ACTION_CANCEL:
    cancel_current(frame);
    return true;
  case SHELL_ACTION_DEFAULT:
    default_current(frame);
    return true;
  case SHELL_ACTION_QUIT:
    shell_close(frame->view);
    return true;
  case SHELL_ACTION_BACK:
    if (strcmp(frame->current_page, "dashboard") != 0) {
      frame_request_navigate(frame, "dashboard", true);
      return true;
    }
    return false;
  }
  return false;
}

static bool poll_callback(void *userdata) {
  frameSTATE *frame = userdata;
  if (!frame)
    return false;
  if (frame->sni_active && !shell_is_visible(frame->view))
    return true;
  if (!client_busy(frame->ipc))
    (void)client_queue_poll(frame->ipc, NULL, NULL);
  return true;
}

void frame_poll_now(frameSTATE *frame) {
  if (frame && !client_busy(frame->ipc))
    (void)client_queue_refresh(frame->ipc, NULL, NULL);
}

static bool pump_callback(void *userdata) {
  frameSTATE *frame = userdata;
  if (!frame)
    return true;
  (void)client_pump(frame->ipc);
  if (frame->model_changed) {
    frame->model_changed = false;
    linker_refresh_active(frame->current_page);
    frame_sync_sidebar_gating(frame);
    frame_sync_global_cta(frame);
    reconcile_desktop(frame);
  }
  if (frame->deferred_after_apply && !client_busy(frame->ipc)) {
    const pgMODULE *module = linker_find_page(frame->current_page);
    const bool dirty = module && module->has_dirty && module->has_dirty();
    frame->deferred_after_apply = false;
    frame->guard_open = false;
    if (dirty) {
      frame->pending_page[0] = '\0';
      toast(frame, "Save failed; staged edits were preserved");
    } else if (frame->deferred_hiding) {
      frame->deferred_hiding = false;
      shell_hide(frame->view);
    } else if (frame->deferred_closing) {
      frame->force_closing = true;
      shell_close(frame->view);
    } else {
      char target[64];
      copy_text(target, sizeof(target), frame->pending_page);
      frame->pending_page[0] = '\0';
      finish_navigation(frame, target);
    }
  }
  return true;
}

static void schedule_poll(frameSTATE *frame) {
  if (!frame || !frame->ipc)
    return;
  unsigned interval = client_get_update_interval_ms(frame->ipc);
  if (frame->poll_timer && interval == frame->interval_ms)
    return;
  if (frame->poll_timer)
    timer_remove(frame->poll_timer);
  frame->interval_ms = interval;
  frame->poll_timer =
      timer_add(interval, true, poll_callback, frame, NULL);
  linker_notify_interval_changed(interval);
}

static void on_model_changed(const guiIPC *ipc, void *userdata) {
  frameSTATE *frame = userdata;
  (void)ipc;
  if (!frame)
    return;
  frame->model_changed = true;
  frame_sync_sidebar_gating(frame);
  frame_sync_global_cta(frame);
  schedule_poll(frame);
}

static void request_navigate(void *userdata, const char *target,
                             bool sync_sidebar) {
  frame_request_navigate(userdata, target, sync_sidebar);
}

static void perform_switch_callback(void *userdata, const char *target,
                                    bool sync_sidebar) {
  frameSTATE *frame = userdata;
  perform_switch(frame, target, sync_sidebar);
}

static void sync_sidebar(void *userdata) {
  frame_sync_sidebar_gating(userdata);
}

static void sync_cta(void *userdata) { frame_sync_global_cta(userdata); }

static void poll_now(void *userdata) { frame_poll_now(userdata); }

static void on_dirty(gtkWIDGET *widget, void *userdata) {
  (void)widget;
  frame_sync_global_cta(userdata);
}

void frame_set_sni_tray_mode(frameSTATE *frame, gtkAPP *app,
                             bool start_in_tray) {
  if (!frame)
    return;
  frame->app = app;
  frame->start_in_tray = start_in_tray;
  reconcile_sni(frame);
}

bool frame_sni_is_active(const frameSTATE *frame) {
  return frame && frame->sni_active;
}

bool frame_sni_is_app_held(const frameSTATE *frame) {
  return frame && frame->app_held;
}

void frame_sni_toggle_popover(frameSTATE *frame) {
  if (!frame)
    return;
  ensure_sni_components(frame);
  if (frame->sni_popover)
    sni_popover_gtk_toggle(frame->sni_popover);
}

void frame_raise_main_window(frameSTATE *frame) {
  if (!frame || !frame->view)
    return;
  shell_present(frame->view);
  frame_poll_now(frame);
}

void frame_request_explicit_exit(frameSTATE *frame) {
  if (!frame)
    return;
  frame->explicit_exit = true;
  frame->force_closing = true;
  frame->sni_active = false;
  stop_sni_subscription(frame);
  if (frame->sni_popover)
    sni_popover_gtk_hide(frame->sni_popover);
  if (frame->sni_windows)
    sni_windows_gtk_close_all(frame->sni_windows);
  if (frame->sni_gdbus)
    sni_gdbus_stop(frame->sni_gdbus);
  if (frame->app && frame->app_held) {
    app_release(frame->app);
    frame->app_held = false;
  }
  if (frame->app)
    app_quit(frame->app);
  else if (frame->view)
    shell_close(frame->view);
}

sniGDBUS *frame_sni_gdbus(frameSTATE *frame) {
  if (!frame)
    return NULL;
  ensure_sni_components(frame);
  return frame->sni_gdbus;
}

sniPOPOVER_GTK *frame_sni_popover(frameSTATE *frame) {
  if (!frame)
    return NULL;
  ensure_sni_components(frame);
  return frame->sni_popover;
}

sniWINDOWS_GTK *frame_sni_windows(frameSTATE *frame) {
  if (!frame)
    return NULL;
  ensure_sni_components(frame);
  return frame->sni_windows;
}

frameSTATE *frame_new(guiIPC *ipc, cardREGISTRY *cards, gtkVIEW *view) {
  if (!ipc || !cards || !view)
    return NULL;
  frameSTATE *frame = calloc(1, sizeof(*frame));
  if (!frame)
    return NULL;
  frame->ipc = ipc;
  frame->cards = cards;
  frame->view = view;
  frame->sni_sub_fd = -1;
  sni_state_init(&frame->sni_state);
  pgCTX context = {
      .ipc = ipc,
      .cards = cards,
      .view = view,
      .frame = frame,
      .parent = view_window(view),
      .toast = view_toast(view),
      .request_navigate = request_navigate,
      .perform_switch = perform_switch_callback,
      .sync_sidebar_gating = sync_sidebar,
      .sync_global_cta = sync_cta,
      .poll_dashboard_now = poll_now,
      .broadcast_hw_mode = linker_broadcast_hw_mode,
      .notify_dirty = on_dirty,
      .notify_dirty_data = frame,
  };
  frame->ctx = context;
  linker_init(&context);
  linker_mount_all();
  controller_bind(frame);
  client_set_change_callback(ipc, on_model_changed, frame);
  frame_sync_sidebar_gating(frame);
  perform_switch(frame, "dashboard", true);
  frame_poll_now(frame);
  schedule_poll(frame);
  frame->pump_timer = timer_add(25, true, pump_callback, frame, NULL);
  return frame;
}

void frame_free(frameSTATE *frame) {
  if (!frame)
    return;
  client_set_change_callback(frame->ipc, NULL, NULL);
  if (frame->poll_timer)
    timer_remove(frame->poll_timer);
  if (frame->pump_timer)
    timer_remove(frame->pump_timer);
  stop_sni_subscription(frame);
  if (frame->sni_windows) {
    sni_windows_gtk_free(frame->sni_windows);
    frame->sni_windows = NULL;
  }
  if (frame->sni_popover) {
    sni_popover_gtk_free(frame->sni_popover);
    frame->sni_popover = NULL;
  }
  if (frame->sni_gdbus) {
    sni_gdbus_free(frame->sni_gdbus);
    frame->sni_gdbus = NULL;
  }
  if (frame->app && frame->app_held) {
    app_release(frame->app);
    frame->app_held = false;
  }
  linker_deactivate_all();
  widgets_shutdown();
  free(frame);
}
