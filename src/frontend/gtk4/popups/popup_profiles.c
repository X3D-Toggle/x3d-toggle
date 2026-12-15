#include "popup_profiles.h"

#include "error.h"
#include "libc.h"

#define PROFILE_LIST_MAX 64

typedef struct {
  gtkWINDOW *window;
  guiIPC *ipc;
  gtkWIDGET *ent_name;
  gtkWIDGET *dd_saved;
  gtkWIDGET *status;
  gtkWIDGET *btns[5];
  char saved_names[PROFILE_LIST_MAX][64];
  size_t saved_count;
  size_t pending;
  bool closed;
} profilePOPUP;

typedef struct {
  profilePOPUP *popup;
  const char *verb;
} profileACTION;

static bool valid_name(const char *value) {
  if (!value || !(('A' <= value[0] && value[0] <= 'Z') ||
                  ('a' <= value[0] && value[0] <= 'z') ||
                  ('0' <= value[0] && value[0] <= '9')))
    return false;
  size_t length = strlen(value);
  if (length >= 64)
    return false;
  for (size_t i = 1; i < length; i++) {
    unsigned char ch = (unsigned char)value[i];
    if (!(('A' <= ch && ch <= 'Z') || ('a' <= ch && ch <= 'z') ||
          ('0' <= ch && ch <= '9') || ch == '.' || ch == '_' || ch == '-'))
      return false;
  }
  return true;
}

static void set_buttons(profilePOPUP *popup, bool enabled) {
  for (size_t i = 0; i < 5; i++)
    widget_set_sensitive(popup->btns[i], enabled);
}

static void on_profile_result(const clientJOB_RESULT *result, void *userdata) {
  profilePOPUP *popup = userdata;
  if (!popup)
    return;
  if (popup->pending > 0)
    popup->pending--;
  if (popup->closed) {
    if (popup->pending == 0)
      free(popup);
    return;
  }

  if (result && result->error == ERR_SUCCESS) {
    if (result->operation_id == 220) {
      popup->saved_count = 0;
      const char *labels[PROFILE_LIST_MAX];
      if (result->response[0] && strcmp(result->response, "EMPTY") != 0 &&
          strcmp(result->response, "ERR") != 0) {
        char copy[IPC_RESPONSE_MAX];
        size_t len = strlen(result->response);
        if (len >= sizeof(copy))
          len = sizeof(copy) - 1;
        memcpy(copy, result->response, len);
        copy[len] = '\0';
        char *line = copy;
        while (line && *line && popup->saved_count < PROFILE_LIST_MAX) {
          char *nl = strchr(line, '\n');
          if (nl)
            *nl = '\0';
          if (line[0]) {
            snprintf(popup->saved_names[popup->saved_count],
                     sizeof(popup->saved_names[0]), "%s", line);
            labels[popup->saved_count] = popup->saved_names[popup->saved_count];
            popup->saved_count++;
          }
          line = nl ? nl + 1 : NULL;
        }
      }
      if (popup->saved_count > 0) {
        control_dropdown_set_items(popup->dd_saved, labels, popup->saved_count);
      } else {
        static const char *const k_empty[] = {"(No saved profiles)"};
        control_dropdown_set_items(popup->dd_saved, k_empty, 1);
      }
    } else {
      control_label_set_text(popup->status, "Profile operation completed.");
      (void)client_queue_refresh(popup->ipc, NULL, NULL);
      if (client_queue_command(popup->ipc, 220, "PROFILE list",
                               on_profile_result, popup))
        popup->pending++;
    }
  } else {
    control_label_set_text(popup->status,
                           "Profile operation failed; state was retained.");
  }

  if (popup->pending == 0)
    set_buttons(popup, true);
}

static void on_profile_btn(gtkWIDGET *btn, void *userdata) {
  (void)btn;
  profileACTION *act = userdata;
  if (!act || !act->popup || act->popup->pending)
    return;
  profilePOPUP *popup = act->popup;

  char name[96] = {0};
  (void)widget_get_text(popup->ent_name, name, sizeof(name));
  if (!name[0]) {
    unsigned sel = widget_get_selected(popup->dd_saved);
    if (sel < popup->saved_count)
      snprintf(name, sizeof(name), "%s", popup->saved_names[sel]);
  }
  if (!valid_name(name)) {
    control_label_set_text(
        popup->status,
        "Enter or select a valid profile name (letters, digits, ., _, -).");
    return;
  }

  char cmd[192];
  snprintf(cmd, sizeof(cmd), "PROFILE %s %s", act->verb, name);
  set_buttons(popup, false);
  if (!client_queue_command(popup->ipc, 222, cmd, on_profile_result, popup)) {
    control_label_set_text(popup->status, "Operation could not be queued.");
    set_buttons(popup, true);
    return;
  }
  popup->pending++;
}

static void on_profile_close(gtkWIDGET *btn, void *userdata) {
  (void)btn;
  profilePOPUP *popup = userdata;
  if (!popup)
    return;
  popup->closed = true;
  window_close(popup->window);
  if (popup->pending == 0)
    free(popup);
}

typedef struct {
  profilePOPUP popup;
  profileACTION actions[5];
} profileBUNDLE;

void popup_profiles_show_mgmt(gtkWINDOW *parent, guiIPC *ipc) {
  gtkWIDGET *body = NULL;
  gtkWINDOW *win = popups_create_shell(parent, "Profile Management", 520, 420,
                                       true, &body);
  if (!win || !body)
    return;

  profileBUNDLE *bundle = calloc(1, sizeof(*bundle));
  if (!bundle)
    return;
  profilePOPUP *popup = &bundle->popup;
  popup->window = win;
  popup->ipc = ipc;

  gtkWIDGET *card = card_current_new("NAMED PROFILES & BACKUP", false);
  gtkWIDGET *cbody = card_current_body(card);

  popup->ent_name = control_entry_new("e.g. hardcore-gaming");
  widget_append(cbody, control_form_row_new("Profile Name",
                                            "Target name for Save or Overwrite",
                                            popup->ent_name));

  static const char *const k_loading[] = {"Loading..."};
  popup->dd_saved = control_dropdown_new(k_loading, 1);
  widget_append(
      cbody, control_form_row_new("Saved Profiles",
                                  "Select saved snapshot to Restore or Delete",
                                  popup->dd_saved));

  static const struct {
    const char *verb;
    const char *label;
  } k_acts[5] = {
      {"backup", "Backup"},
      {"save", "Save Configuration to Named Profile"},
      {"load", "Restore Configuration from Saved Profile"},
      {"delete", "Delete"},
      {"overwrite", "Overwrite"},
  };

  for (int i = 0; i < 5; i++) {
    popup->btns[i] = control_popup_button_new(k_acts[i].label);
    bundle->actions[i].popup = popup;
    bundle->actions[i].verb = k_acts[i].verb;
    widget_connect_clicked(popup->btns[i], on_profile_btn, &bundle->actions[i]);
  }
  gtkWIDGET *grid = control_grid_new();
  control_grid_pack_centered(grid, popup->btns, 5);
  widget_set_margins(grid, 0, 0, 8, 0);
  widget_append(cbody, grid);

  popup->status = control_label_new("");
  widget_set_css_class(popup->status, "x3d-gpu-subtitle");
  widget_append(cbody, popup->status);

  widget_append(body, card);

  gtkWIDGET *close_btn = control_button_new("Close");
  widget_set_css_class(close_btn, "x3d-primary");
  widget_set_align(close_btn, CONTROL_ALIGN_END, CONTROL_ALIGN_CENTER);
  widget_connect_clicked(close_btn, on_profile_close, popup);
  widget_append(body, close_btn);

  set_buttons(popup, false);
  if (client_queue_command(ipc, 220, "PROFILE list", on_profile_result, popup))
    popup->pending++;
  else
    set_buttons(popup, true);

  window_present(win);
}

/* ── Games List Viewer PopUp ──────────────────────────────────── */

#define GAMES_LIST_MAX 512

typedef struct {
  gtkWINDOW *window;
  guiIPC *ipc;
  gtkWIDGET *dd_filter;
  gtkWIDGET *ent_search;
  gtkWIDGET *lbl_summary;
  gtkWIDGET *tv_list;
  gtkWIDGET *btn_refresh;
  char sys_games[GAMES_LIST_MAX][128];
  size_t sys_count;
  char usr_games[GAMES_LIST_MAX][128];
  size_t usr_count;
  size_t pending;
  bool closed;
} gamesLIST_POPUP;

static bool contains_icase(const char *haystack, const char *needle) {
  if (!needle || !needle[0])
    return true;
  if (!haystack)
    return false;
  size_t nlen = strlen(needle);
  for (const char *p = haystack; *p; p++) {
    size_t i = 0;
    while (i < nlen && p[i] &&
           tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i]))
      i++;
    if (i == nlen)
      return true;
  }
  return false;
}

static void games_list_render(gamesLIST_POPUP *popup) {
  if (!popup || !popup->tv_list)
    return;
  unsigned filter = widget_get_selected(popup->dd_filter);
  char query[128] = {0};
  (void)widget_get_text(popup->ent_search, query, sizeof(query));

  char *buf = calloc(1, 65536);
  if (!buf)
    return;
  size_t pos = 0;
  size_t shown_usr = 0;
  size_t shown_sys = 0;

  if (filter == 0 || filter == 1) {
    int w = snprintf(buf + pos, 65536 - pos,
                     "=== USER TRIGGERS ([GAMES_USR]) ===\n");
    if (w > 0 && pos + (size_t)w < 65536)
      pos += (size_t)w;
    for (size_t i = 0; i < popup->usr_count; i++) {
      if (!contains_icase(popup->usr_games[i], query))
        continue;
      w = snprintf(buf + pos, 65536 - pos, "  • %s\n", popup->usr_games[i]);
      if (w > 0 && pos + (size_t)w < 65536)
        pos += (size_t)w;
      shown_usr++;
    }
    if (shown_usr == 0) {
      w = snprintf(buf + pos, 65536 - pos, "  (none)\n");
      if (w > 0 && pos + (size_t)w < 65536)
        pos += (size_t)w;
    }
    if (filter == 0 && pos + 2 < 65536) {
      buf[pos++] = '\n';
      buf[pos] = '\0';
    }
  }

  if (filter == 0 || filter == 2) {
    int w = snprintf(buf + pos, 65536 - pos,
                     "=== SYSTEM CURATED TRIGGERS ([GAMES_SYS]) ===\n");
    if (w > 0 && pos + (size_t)w < 65536)
      pos += (size_t)w;
    for (size_t i = 0; i < popup->sys_count; i++) {
      if (!contains_icase(popup->sys_games[i], query))
        continue;
      w = snprintf(buf + pos, 65536 - pos, "  • %s\n", popup->sys_games[i]);
      if (w > 0 && pos + (size_t)w < 65536)
        pos += (size_t)w;
      shown_sys++;
    }
    if (shown_sys == 0) {
      w = snprintf(buf + pos, 65536 - pos, "  (none)\n");
      if (w > 0 && pos + (size_t)w < 65536)
        pos += (size_t)w;
    }
  }

  char summary[192];
  snprintf(summary, sizeof(summary),
           "System Curated: %zu  •  User Triggers: %zu  •  Showing: %zu",
           popup->sys_count, popup->usr_count, shown_usr + shown_sys);
  control_label_set_text(popup->lbl_summary, summary);
  widget_set_text(popup->tv_list, buf);
  free(buf);
}

static void on_games_list_ipc(const clientJOB_RESULT *result, void *userdata) {
  gamesLIST_POPUP *popup = userdata;
  if (!popup)
    return;
  if (popup->pending > 0)
    popup->pending--;
  if (popup->closed) {
    if (popup->pending == 0)
      free(popup);
    return;
  }

  popup->sys_count = 0;
  popup->usr_count = 0;
  if (result && result->error == ERR_SUCCESS && result->response[0] &&
      strcmp(result->response, "EMPTY") != 0 &&
      strcmp(result->response, "ERR") != 0) {
    char copy[IPC_RESPONSE_MAX];
    size_t len = strlen(result->response);
    if (len >= sizeof(copy))
      len = sizeof(copy) - 1;
    memcpy(copy, result->response, len);
    copy[len] = '\0';
    char *line = copy;
    while (line && *line) {
      char *nl = strchr(line, '\n');
      if (nl)
        *nl = '\0';
      while (*line == ' ' || *line == '\t')
        line++;
      if (line[0] == 'S' && line[1] == ':' && line[2] != '\0' &&
          popup->sys_count < GAMES_LIST_MAX) {
        snprintf(popup->sys_games[popup->sys_count++],
                 sizeof(popup->sys_games[0]), "%s", line + 2);
      } else if (line[0] == 'U' && line[1] == ':' && line[2] != '\0' &&
                 popup->usr_count < GAMES_LIST_MAX) {
        snprintf(popup->usr_games[popup->usr_count++],
                 sizeof(popup->usr_games[0]), "%s", line + 2);
      }
      line = nl ? nl + 1 : NULL;
    }
  }

  widget_set_sensitive(popup->btn_refresh, true);
  games_list_render(popup);
}

static void games_list_reload(gamesLIST_POPUP *popup) {
  if (!popup || !popup->ipc || popup->pending)
    return;
  widget_set_sensitive(popup->btn_refresh, false);
  control_label_set_text(popup->lbl_summary, "Loading games list...");
  if (client_queue_command(popup->ipc, 225, "GAMES_LIST", on_games_list_ipc,
                           popup))
    popup->pending++;
  else {
    widget_set_sensitive(popup->btn_refresh, true);
    control_label_set_text(popup->lbl_summary,
                           "Unable to query runtime games list.");
  }
}

static void on_games_filter_changed(gtkWIDGET *w, void *userdata) {
  (void)w;
  games_list_render(userdata);
}

static void on_games_refresh_clicked(gtkWIDGET *btn, void *userdata) {
  (void)btn;
  games_list_reload(userdata);
}

static void on_games_close_clicked(gtkWIDGET *btn, void *userdata) {
  (void)btn;
  gamesLIST_POPUP *popup = userdata;
  if (popup)
    window_close(popup->window);
}

static void on_games_destroy(void *userdata) {
  gamesLIST_POPUP *popup = userdata;
  if (!popup)
    return;
  popup->closed = true;
  if (popup->pending == 0)
    free(popup);
}

void popup_profiles_show_games_list(gtkWINDOW *parent, guiIPC *ipc) {
  static const char *const k_filters[] = {
      "All Games (System + User)",
      "User Triggers ([GAMES_USR])",
      "System Curated ([GAMES_SYS])",
  };
  gtkWIDGET *dd =
      control_dropdown_new(k_filters, sizeof(k_filters) / sizeof(k_filters[0]));
  gtkWIDGET *body = NULL;
  gtkWINDOW *win = window_new_with_header_widget(
      parent, "X3D Toggle — Games List", 620, 520, false, dd, &body);
  if (!win || !body)
    return;

  gamesLIST_POPUP *popup = calloc(1, sizeof(*popup));
  if (!popup)
    return;
  popup->window = win;
  popup->ipc = ipc;
  popup->dd_filter = dd;

  popup->ent_search = control_entry_new("Filter games...");
  widget_set_expand(popup->ent_search, true, false);
  widget_append(body, popup->ent_search);

  popup->lbl_summary = control_label_new("Loading games list...");
  widget_set_css_class(popup->lbl_summary, "x3d-gpu-subtitle");
  widget_set_align(popup->lbl_summary, CONTROL_ALIGN_START,
                   CONTROL_ALIGN_CENTER);
  widget_append(body, popup->lbl_summary);

  popup->tv_list = control_text_view_new("Loading games list...", false);
  widget_set_css_class(popup->tv_list, "x3d-value");
  gtkWIDGET *scroll = control_scrolled_new(popup->tv_list);
  widget_set_css_class(scroll, "x3d-extras-frame");
  widget_set_expand(scroll, true, true);
  widget_append(body, scroll);

  gtkWIDGET *actions = control_box_new(false, 10);
  widget_set_align(actions, CONTROL_ALIGN_END, CONTROL_ALIGN_CENTER);
  popup->btn_refresh = control_button_new("Refresh");
  gtkWIDGET *btn_close = control_button_new("Close");
  widget_set_css_class(btn_close, "x3d-primary");
  widget_connect_clicked(popup->btn_refresh, on_games_refresh_clicked, popup);
  widget_connect_clicked(btn_close, on_games_close_clicked, popup);
  widget_append(actions, popup->btn_refresh);
  widget_append(actions, btn_close);
  widget_append(body, actions);

  widget_connect_changed(dd, on_games_filter_changed, popup);
  widget_connect_changed(popup->ent_search, on_games_filter_changed, popup);
  window_connect_destroy(win, on_games_destroy, popup);

  games_list_reload(popup);
  window_present(win);
}
