#include "frame.h"

#include "controller.h"
#include "linker.h"
#include "widgets.h"

#include <stdlib.h>
#include <string.h>

struct frameSTATE {
  guiIPC *ipc;
  cardREGISTRY *cards;
  StubState *stubs;
  gtkVIEW *view;
  char current_page[64];
  char pending_page[64];
  uiTIMER *poll_timer;
  unsigned interval_ms;
  bool suppress_navigation;
  bool force_closing;
  bool refreshing;
  bool guard_open;
};

typedef struct {
  frameSTATE *frame;
  bool closing;
  char target[64];
} frameGUARD;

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
    (void)ui_toast_show(view_toast(frame->view), message, 4000);
}

void frame_sync_sidebar_gating(frameSTATE *frame) {
  if (!frame || !frame->view || !frame->ipc)
    return;
  bool advanced = ipc_get_adv_enabled(frame->ipc);
  bool developer = ipc_get_dev_enabled(frame->ipc);
  view_set_sidebar_row_visible(frame->view, "advanced", advanced);
  view_set_sidebar_row_visible(frame->view, "developer",
                               advanced && developer);
  if (!advanced && frame->current_page[0] &&
      (strcmp(frame->current_page, "advanced") == 0 ||
       strcmp(frame->current_page, "developer") == 0)) {
    frame_request_navigate(frame, "daemon_settings", true);
  } else if (advanced && !developer &&
             strcmp(frame->current_page, "developer") == 0) {
    frame_request_navigate(frame, "advanced", true);
  }
}

void frame_sync_global_cta(frameSTATE *frame) {
  if (!frame || !frame->view)
    return;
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

static void on_guard_choice(uiDIALOG_CHOICE choice, void *userdata) {
  frameGUARD *guard = userdata;
  if (!guard || !guard->frame)
    return;
  frameSTATE *frame = guard->frame;
  if (choice == UI_DIALOG_SAVE) {
    if (!apply_current(frame)) {
      frame->guard_open = false;
      frame->pending_page[0] = '\0';
      return;
    }
    if (guard->closing) {
      frame->force_closing = true;
      frame->guard_open = false;
      ui_shell_close(frame->view);
    } else {
      finish_navigation(frame, guard->target);
    }
  } else if (choice == UI_DIALOG_DISCARD) {
    cancel_current(frame);
    if (guard->closing) {
      frame->force_closing = true;
      frame->guard_open = false;
      ui_shell_close(frame->view);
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

static bool open_guard(frameSTATE *frame, bool closing, const char *target) {
  if (!frame || frame->guard_open)
    return true;
  frameGUARD *guard = calloc(1, sizeof(*guard));
  if (!guard)
    return true;
  guard->frame = frame;
  guard->closing = closing;
  copy_text(guard->target, sizeof(guard->target), target);
  copy_text(frame->pending_page, sizeof(frame->pending_page), target);
  frame->guard_open = true;
  uiDIALOG_ACTION actions[] = {
      {"cancel", "Cancel", UI_DIALOG_CANCEL, false, false},
      {"discard", "Discard", UI_DIALOG_DISCARD, false, true},
      {"save", "Save", UI_DIALOG_SAVE, true, false},
  };
  if (!ui_dialog_choice(
          view_window(frame->view), "Unapplied Staged Changes",
          closing
              ? "Save staged changes before closing, discard them, or cancel."
              : "Save staged changes before navigating, discard them, or "
                "cancel navigation.",
          actions, sizeof(actions) / sizeof(actions[0]), UI_DIALOG_SAVE,
          UI_DIALOG_CANCEL, on_guard_choice, guard, destroy_guard)) {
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
  (void)open_guard(frame, false, target_page);
}

bool frame_handle_close(frameSTATE *frame) {
  if (!frame)
    return false;
  if (frame->force_closing)
    return false;
  const pgMODULE *module = linker_find_page(frame->current_page);
  bool dirty = module && module->has_dirty && module->has_dirty();
  return dirty ? open_guard(frame, true, frame->current_page) : false;
}

bool frame_handle_shell_action(frameSTATE *frame, uiSHELL_ACTION action) {
  if (!frame)
    return false;
  switch (action) {
  case UI_SHELL_ACTION_APPLY:
    (void)apply_current(frame);
    return true;
  case UI_SHELL_ACTION_CANCEL:
    cancel_current(frame);
    return true;
  case UI_SHELL_ACTION_DEFAULT:
    default_current(frame);
    return true;
  case UI_SHELL_ACTION_QUIT:
    ui_shell_close(frame->view);
    return true;
  case UI_SHELL_ACTION_BACK:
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
  if (!frame->refreshing) {
    frame->refreshing = true;
    (void)ipc_refresh(frame->ipc);
    linker_refresh_active(frame->current_page);
    frame_sync_sidebar_gating(frame);
    frame_sync_global_cta(frame);
    frame->refreshing = false;
  }
  return true;
}

void frame_poll_now(frameSTATE *frame) {
  if (frame)
    (void)poll_callback(frame);
}

static void schedule_poll(frameSTATE *frame) {
  if (!frame || !frame->ipc)
    return;
  unsigned interval = ipc_get_update_interval_ms(frame->ipc);
  if (frame->poll_timer && interval == frame->interval_ms)
    return;
  if (frame->poll_timer)
    ui_timer_remove(frame->poll_timer);
  frame->interval_ms = interval;
  frame->poll_timer =
      ui_timer_add(interval, true, poll_callback, frame, NULL);
  linker_notify_interval_changed(interval);
}

static void on_model_changed(const guiIPC *ipc, void *userdata) {
  frameSTATE *frame = userdata;
  (void)ipc;
  if (!frame)
    return;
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

static void on_dirty(uiWIDGET *widget, void *userdata) {
  (void)widget;
  frame_sync_global_cta(userdata);
}

frameSTATE *frame_new(guiIPC *ipc, cardREGISTRY *cards, StubState *stubs,
                      gtkVIEW *view) {
  if (!ipc || !cards || !stubs || !view)
    return NULL;
  frameSTATE *frame = calloc(1, sizeof(*frame));
  if (!frame)
    return NULL;
  frame->ipc = ipc;
  frame->cards = cards;
  frame->stubs = stubs;
  frame->view = view;
  pgCTX context = {
      .ipc = ipc,
      .cards = cards,
      .stubs = stubs,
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
  linker_init(&context);
  linker_mount_all();
  controller_bind(frame);
  ipc_set_change_callback(ipc, on_model_changed, frame);
  frame_sync_sidebar_gating(frame);
  perform_switch(frame, "dashboard", true);
  frame_poll_now(frame);
  schedule_poll(frame);
  return frame;
}

void frame_free(frameSTATE *frame) {
  if (!frame)
    return;
  ipc_set_change_callback(frame->ipc, NULL, NULL);
  if (frame->poll_timer)
    ui_timer_remove(frame->poll_timer);
  linker_deactivate_all();
  widgets_shutdown();
  free(frame);
}
