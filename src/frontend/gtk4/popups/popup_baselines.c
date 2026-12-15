#include "popup_baselines.h"

#include "error.h"
#include "libc.h"

typedef struct {
  gtkWINDOW *window;
  guiIPC *ipc;
  gtkWIDGET *sp_up;
  gtkWIDGET *sp_dn;
  gtkWIDGET *sp_cd;
  gtkWIDGET *sp_sw;
  gtkWIDGET *status;
  gtkWIDGET *done_btn;
  size_t pending;
  bool failed;
  bool closed;
} hysteresisPOPUP;

static void close_window(gtkWIDGET *button, void *userdata) {
  (void)button;
  window_close(userdata);
}

static void on_hyst_result(const clientJOB_RESULT *result, void *userdata) {
  hysteresisPOPUP *popup = userdata;
  if (!popup)
    return;
  if (!result || result->error != ERR_SUCCESS)
    popup->failed = true;
  if (popup->pending > 0)
    popup->pending--;
  if (popup->pending != 0)
    return;
  if (!popup->failed && popup->ipc)
    (void)client_queue_refresh(popup->ipc, NULL, NULL);
  if (!popup->closed) {
    if (popup->failed) {
      control_label_set_text(popup->status,
                             "Failed to apply some hysteresis baselines.");
      widget_set_sensitive(popup->done_btn, true);
    } else {
      popup->closed = true;
      window_close(popup->window);
      free(popup);
    }
  } else {
    free(popup);
  }
}

static void on_hyst_done(gtkWIDGET *button, void *userdata) {
  (void)button;
  hysteresisPOPUP *popup = userdata;
  if (!popup || popup->pending)
    return;
  int up = widget_get_int(popup->sp_up);
  int dn = widget_get_int(popup->sp_dn);
  int cd = widget_get_int(popup->sp_cd);
  int sw = widget_get_int(popup->sp_sw);
  if (up <= dn) {
    control_label_set_text(popup->status,
                           "Up-Threshold must be greater than Down-Threshold.");
    return;
  }
  if (!popup->ipc) {
    popup->closed = true;
    window_close(popup->window);
    free(popup);
    return;
  }

  static const char *const keys[4] = {"HYST_UP_THRESH", "HYST_DOWN_THRESH",
                                      "HYST_COOLDOWN_S", "HYST_SAMPLE_MS"};
  const int vals[4] = {up, dn, cd, sw};
  popup->failed = false;
  widget_set_sensitive(popup->done_btn, false);
  for (int i = 0; i < 4; i++) {
    char cmd[96];
    snprintf(cmd, sizeof(cmd), "SET_CONFIG %s %d", keys[i], vals[i]);
    if (!client_queue_command(popup->ipc, 200 + i, cmd, on_hyst_result,
                              popup)) {
      popup->failed = true;
      break;
    }
    popup->pending++;
  }
  if (popup->pending == 0) {
    popup->closed = true;
    window_close(popup->window);
    free(popup);
  }
}

void popup_baselines_show_hysteresis(gtkWINDOW *parent, guiIPC *ipc) {
  gtkWIDGET *body = NULL;
  gtkWINDOW *win = popups_create_shell(
      parent, "Load / Polling Hysteresis Baselines", 480, 380, true, &body);
  if (!win || !body)
    return;

  const modelSTATE *model = client_model_const(ipc);
  hysteresisPOPUP *popup = calloc(1, sizeof(*popup));
  if (!popup)
    return;
  popup->window = win;
  popup->ipc = ipc;

  gtkWIDGET *card = card_current_new("HYSTERESIS BASELINES", false);
  gtkWIDGET *cbody = card_current_body(card);

  popup->sp_up = control_number_new(
      15, 95, 5, (model && model->policy.valid) ? model->policy.hyst_up_threshold
                                                : 65);
  popup->sp_dn = control_number_new(
      5, 85, 5,
      (model && model->policy.valid) ? model->policy.hyst_down_threshold : 35);
  popup->sp_cd = control_number_new(
      1, 60, 1,
      (model && model->policy.valid) ? model->policy.hyst_cooldown_s : 5);
  popup->sp_sw = control_number_new(
      50, 2000, 50,
      (model && model->policy.valid) ? model->policy.hyst_sample_ms : 250);

  widget_append(cbody,
                control_form_row_new("Up-Threshold (%)",
                                     "Load ceiling to enter throughput mode",
                                     popup->sp_up));
  widget_append(cbody,
                control_form_row_new("Down-Threshold (%)",
                                     "Load floor to relax back to baseline",
                                     popup->sp_dn));
  widget_append(
      cbody, control_form_row_new("Cooldown Timer (s)",
                                  "Minimum dwell time between mode transitions",
                                  popup->sp_cd));
  widget_append(cbody, control_form_row_new("Sample Window (ms)",
                                            "CPU stat integration window",
                                            popup->sp_sw));
  widget_append(body, card);

  popup->status = control_label_new("");
  widget_set_css_class(popup->status, "x3d-gpu-subtitle");
  widget_append(body, popup->status);

  popup->done_btn = control_button_new("Done");
  widget_set_css_class(popup->done_btn, "x3d-primary");
  widget_set_align(popup->done_btn, CONTROL_ALIGN_END, CONTROL_ALIGN_CENTER);
  widget_connect_clicked(popup->done_btn, on_hyst_done, popup);
  widget_append(body, popup->done_btn);

  window_present(win);
}

void popup_baselines_show_aod_restart(gtkWINDOW *parent) {
  gtkWIDGET *body = NULL;
  gtkWINDOW *win = window_new_with_header_widget(
      parent, "AOD Firmware Settings", 380, 185, true, NULL, &body);
  if (!win || !body)
    return;
  window_set_resizable(win, false);
  widget_set_margins(body, 22, 22, 18, 18);
  widget_set_align(body, CONTROL_ALIGN_FILL, CONTROL_ALIGN_CENTER);

  gtkWIDGET *msg =
      control_label_new("Please Restart to Apply Firmware Settings");
  widget_set_css_class(msg, "x3d-accent");
  widget_set_align(msg, CONTROL_ALIGN_CENTER, CONTROL_ALIGN_CENTER);
  widget_append(body, msg);

  gtkWIDGET *sub = control_label_new(
      "AMD Overclocking (AOD) setup values have been staged and take effect "
      "after a system restart.");
  widget_set_css_class(sub, "x3d-gpu-subtitle");
  widget_set_align(sub, CONTROL_ALIGN_CENTER, CONTROL_ALIGN_CENTER);
  widget_append(body, sub);

  gtkWIDGET *ok_btn = control_button_new("OK");
  widget_set_css_class(ok_btn, "x3d-primary");
  widget_set_align(ok_btn, CONTROL_ALIGN_CENTER, CONTROL_ALIGN_CENTER);
  widget_set_margins(ok_btn, 0, 0, 4, 0);
  widget_connect_clicked(ok_btn, close_window, win);
  widget_append(body, ok_btn);
  window_set_default_action(win, ok_btn);

  window_present(win);
}
