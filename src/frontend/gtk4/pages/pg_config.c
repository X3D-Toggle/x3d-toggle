#include "pg_config.h"

#include "../core/popups.h"
#include "../core/widgets.h"
#include "buttons.h"
#include "config.h"
#include "libc.h"
#include "pg_common.h"

static const char *const k_buf_labels[] = {"Stock", "Balanced", "Throughput",
                                           "Custom (read-only)"};
static const char *const k_buf_values[] = {"stock", "balanced", "throughput",
                                           "custom"};
static const char *const k_cong_values[] = {"cubic", "bbr",   "bbr2",
                                            "reno",  "vegas", "westwood"};
static const char *const k_ssh_labels[] = {"Local", "Remote",
                                           "SSH Tunnel Only"};
static const char *const k_ssh_values[] = {"local", "remote", "enabled"};
static const char *const k_aspm_values[] = {"default", "performance",
                                            "powersave", "powersupersave"};
static const char *const k_thp_values[] = {"always", "madvise", "never"};

static struct {
  pgCTX ctx;
  gtkWIDGET *root;

  /* 7A. AOD Controls */
  gtkWIDGET *stg_aod;
  gtkWIDGET *lbl_aod_reboot_badge;
  gtkWIDGET *lbl_aod_baseline_hint;
  gtkWIDGET *row_aod_ppt;
  sliderSTATE *sc_aod_ppt;
  gtkWIDGET *row_aod_tdc;
  sliderSTATE *sc_aod_tdc;
  gtkWIDGET *row_aod_edc;
  sliderSTATE *sc_aod_edc;
  gtkWIDGET *row_aod_mem;
  sliderSTATE *sc_aod_mem;
  gtkWIDGET *row_aod_smt;
  gtkWIDGET *tb_aod_smt;

  /* 7B. Hysteresis */
  gtkWIDGET *stg_hysteresis;
  gtkWIDGET *sp_hyst_start_stop;
  sliderSTATE *sc_hyst_bearing;

  /* 7C. Network */
  gtkWIDGET *stg_network;
  gtkWIDGET *ent_net_qdisc;
  gtkWIDGET *dd_net_cong;
  gtkWIDGET *dd_net_buf_preset;
  gtkWIDGET *sp_net_fastopen;
  gtkWIDGET *tb_net_slow_idle;
  gtkWIDGET *tb_net_ecn;
  gtkWIDGET *tb_net_5g_keepalive;
  gtkWIDGET *tb_net_coalesce;
  gtkWIDGET *sp_net_rp_filter;
  gtkWIDGET *tb_net_source_route;
  gtkWIDGET *tb_srv_enabled;
  gtkWIDGET *ent_srv_addr;
  gtkWIDGET *ent_srv_port;
  gtkWIDGET *dd_srv_ssh;

  bool net_sync_valid;
  char net_sync_qdisc[64];
  unsigned net_sync_cong;
  unsigned net_sync_preset;
  int net_sync_fastopen;
  bool net_sync_slow_idle;
  bool net_sync_ecn;
  bool net_sync_keepalive;
  bool net_sync_coalesce;
  int net_sync_rp_filter;
  bool net_sync_source_route;
  bool net_sync_srv_enabled;
  char net_sync_srv_addr[128];
  char net_sync_srv_port[32];
  unsigned net_sync_srv_ssh;

  /* 7D. Kernel */
  gtkWIDGET *stg_kernel;
  gtkWIDGET *lbl_scx_banner;
  gtkWIDGET *row_bpo;
  gtkWIDGET *row_cfs_slice;
  gtkWIDGET *tb_sched_bore;
  gtkWIDGET *sp_sched_bit_shift;
  gtkWIDGET *tb_sched_burst_fork;
  gtkWIDGET *sp_sched_slice_us;
  gtkWIDGET *ent_vm_max_map;
  gtkWIDGET *tb_split_lock;
  gtkWIDGET *tb_nmi_watchdog;
  gtkWIDGET *dd_pcie_aspm;
  gtkWIDGET *tb_cpu_dma_lat;
  gtkWIDGET *dd_thp_mode;
  gtkWIDGET *btn_scx_launcher;
  bool scx_probed;
  char scx_bin_path[512];
  char scx_btn_label[64];
} g_cfg;

static bool scx_probe_binary(const char *name, char *out, size_t out_size) {
  if (!name || !name[0] || !out || out_size < 2)
    return false;
  const char *path_env = getenv("PATH");
  if (!path_env || !path_env[0])
    path_env = "/usr/local/bin:/usr/bin:/bin";
  const char *cursor = path_env;
  while (cursor && *cursor) {
    const char *sep = strchr(cursor, ':');
    size_t dir_len = sep ? (size_t)(sep - cursor) : strlen(cursor);
    if (dir_len > 0 && dir_len + 1 + strlen(name) + 1 < out_size) {
      memcpy(out, cursor, dir_len);
      if (out[dir_len - 1] != '/')
        out[dir_len++] = '/';
      snprintf(out + dir_len, out_size - dir_len, "%s", name);
      struct stat st;
      if (stat(out, &st) == 0 && S_ISREG(st.st_mode) && access(out, X_OK) == 0)
        return true;
    }
    if (!sep)
      break;
    cursor = sep + 1;
  }
  out[0] = '\0';
  return false;
}

static void scx_discover_manager(void) {
  g_cfg.scx_probed = true;
  g_cfg.scx_bin_path[0] = '\0';
  g_cfg.scx_btn_label[0] = '\0';
  if (scx_probe_binary("scx-manager", g_cfg.scx_bin_path,
                       sizeof(g_cfg.scx_bin_path))) {
    snprintf(g_cfg.scx_btn_label, sizeof(g_cfg.scx_btn_label), "SCX Manager");
  } else if (scx_probe_binary("cachyos-kernel-manager", g_cfg.scx_bin_path,
                              sizeof(g_cfg.scx_bin_path))) {
    snprintf(g_cfg.scx_btn_label, sizeof(g_cfg.scx_btn_label),
             "Kernel & SCX Manager");
  }
}

static bool scx_spawn_detached(const char *exe_path) {
  if (!exe_path || !exe_path[0])
    return false;
  pid_t pid = fork();
  if (pid < 0)
    return false;
  if (pid == 0) {
    if (setsid() < 0)
      _exit(127);
    pid_t grand = fork();
    if (grand < 0)
      _exit(127);
    if (grand > 0)
      _exit(0);
    int devnull = open("/dev/null", O_RDWR);
    if (devnull >= 0) {
      (void)dup2(devnull, STDIN_FILENO);
      (void)dup2(devnull, STDOUT_FILENO);
      (void)dup2(devnull, STDERR_FILENO);
      if (devnull > STDERR_FILENO)
        close(devnull);
    }
    char *argv[2] = {(char *)exe_path, NULL};
    execv(exe_path, argv);
    _exit(127);
  }
  int status = 0;
  (void)waitpid(pid, &status, 0);
  return true;
}

static void on_scx_launcher_clicked(gtkWIDGET *widget, void *userdata) {
  (void)widget;
  (void)userdata;
  if (!g_cfg.scx_bin_path[0]) {
    scx_discover_manager();
  }
  if (!g_cfg.scx_bin_path[0]) {
    pg_notify(&g_cfg.ctx, "No external SCX manager found in PATH");
    return;
  }
  if (!scx_spawn_detached(g_cfg.scx_bin_path)) {
    pg_notify(&g_cfg.ctx, "Failed to launch external SCX manager");
  }
}

static void sync_sched_ext_controls(void) {
  if (!g_cfg.stg_kernel)
    return;
  const modelSTATE *model = client_model_const(g_cfg.ctx.ipc);
  bool force_unsupported = client_get_force_unsupported(g_cfg.ctx.ipc);
  bool scx_supported = model && model->connected && model->sched_ext_supported;
  bool scx_active = model && model->connected && model->sched_ext_active;
  bool scx_partial = scx_active && model->sched_ext_partial;
  bool scx_bypass = scx_active && !scx_partial;
  const char *ops = (model && model->sched_ext_ops[0]) ? model->sched_ext_ops
                                                       : "active";

  if (g_cfg.lbl_scx_banner) {
    if (scx_bypass) {
      char banner[256];
      snprintf(banner, sizeof(banner),
               "⚠ Active sched_ext scheduler detected (%s) — BORE fair-class "
               "tunables are bypassed while loaded.",
               ops);
      control_label_set_text(g_cfg.lbl_scx_banner, banner);
      widget_remove_css_class(g_cfg.lbl_scx_banner, "x3d-info-badge");
      widget_set_css_class(g_cfg.lbl_scx_banner, "x3d-warning-badge");
      widget_set_visible(g_cfg.lbl_scx_banner, true);
    } else if (scx_partial) {
      char banner[256];
      snprintf(banner, sizeof(banner),
               "ℹ Partial sched_ext scheduler active (%s) — BORE fair-class "
               "tunables remain active.",
               ops);
      control_label_set_text(g_cfg.lbl_scx_banner, banner);
      widget_remove_css_class(g_cfg.lbl_scx_banner, "x3d-warning-badge");
      widget_set_css_class(g_cfg.lbl_scx_banner, "x3d-info-badge");
      widget_set_visible(g_cfg.lbl_scx_banner, true);
    } else {
      widget_set_visible(g_cfg.lbl_scx_banner, false);
    }
  }

  bool bore_sensitive = !scx_bypass || force_unsupported;
  if (g_cfg.row_bpo)
    widget_set_sensitive(g_cfg.row_bpo, bore_sensitive);
  if (g_cfg.row_cfs_slice)
    widget_set_sensitive(g_cfg.row_cfs_slice, bore_sensitive);
  if (g_cfg.tb_sched_bore)
    widget_set_sensitive(g_cfg.tb_sched_bore, bore_sensitive);
  if (g_cfg.tb_sched_burst_fork)
    widget_set_sensitive(g_cfg.tb_sched_burst_fork, bore_sensitive);

  if (!g_cfg.scx_probed || !g_cfg.scx_bin_path[0])
    scx_discover_manager();

  bool has_bin = g_cfg.scx_bin_path[0] != '\0';
  if (g_cfg.btn_scx_launcher) {
    if ((scx_supported || force_unsupported) && has_bin) {
      widget_set_text(g_cfg.btn_scx_launcher, g_cfg.scx_btn_label);
      widget_set_sensitive(g_cfg.btn_scx_launcher, true);
      widget_set_tooltip(g_cfg.btn_scx_launcher, g_cfg.scx_bin_path);
      widget_set_visible(g_cfg.btn_scx_launcher, true);
      staged_set_action_bar_visible(g_cfg.stg_kernel, true);
    } else if (force_unsupported && !has_bin) {
      widget_set_text(g_cfg.btn_scx_launcher, "SCX Manager");
      widget_set_sensitive(g_cfg.btn_scx_launcher, false);
      widget_set_tooltip(g_cfg.btn_scx_launcher,
                         "No external SCX manager found in PATH");
      widget_set_visible(g_cfg.btn_scx_launcher, true);
      staged_set_action_bar_visible(g_cfg.stg_kernel, true);
    } else {
      widget_set_visible(g_cfg.btn_scx_launcher, false);
      staged_set_action_bar_visible(g_cfg.stg_kernel, false);
    }
  }
}

static void sync_aod_from_model(bool force) {
  if (!g_cfg.stg_aod)
    return;
  const modelSTATE *model = client_model_const(g_cfg.ctx.ipc);
  widget_set_visible(g_cfg.lbl_aod_reboot_badge,
                     client_get_aod_reboot_pending(g_cfg.ctx.ipc));
  if (!force && staged_get_dirty(g_cfg.stg_aod))
    return;

  const AodState *a = model ? &model->aod_info : NULL;
  staged_set_syncing(g_cfg.stg_aod, true);
  if (a && a->supported) {
    if (a->ppt_max_w > a->ppt_min_w)
      control_slider_set_bounds(g_cfg.sc_aod_ppt, a->ppt_min_w, a->ppt_max_w,
                                a->ppt_step_w > 0 ? a->ppt_step_w : 1);
    if (a->tdc_max_a > a->tdc_min_a)
      control_slider_set_bounds(g_cfg.sc_aod_tdc, a->tdc_min_a, a->tdc_max_a,
                                a->tdc_step_a > 0 ? a->tdc_step_a : 1);
    if (a->edc_max_a > a->edc_min_a)
      control_slider_set_bounds(g_cfg.sc_aod_edc, a->edc_min_a, a->edc_max_a,
                                a->edc_step_a > 0 ? a->edc_step_a : 1);
    if (a->mem_max_mhz > a->mem_min_mhz)
      control_slider_set_bounds(g_cfg.sc_aod_mem, a->mem_min_mhz,
                                a->mem_max_mhz,
                                a->mem_step_mhz > 0 ? a->mem_step_mhz : 50);

    int ppt = a->ppt_bios_w > 0 ? a->ppt_bios_w
                                : (a->ppt_stock_w > 0 ? a->ppt_stock_w : 162);
    int tdc = a->tdc_bios_a > 0 ? a->tdc_bios_a
                                : (a->tdc_stock_a > 0 ? a->tdc_stock_a : 120);
    int edc = a->edc_bios_a > 0 ? a->edc_bios_a
                                : (a->edc_stock_a > 0 ? a->edc_stock_a : 180);
    int mem = a->mem_cur_mhz > 0
                  ? a->mem_cur_mhz
                  : (a->mem_stock_mhz > 0 ? a->mem_stock_mhz : 2600);
    control_slider_set_value(g_cfg.sc_aod_ppt, (double)ppt);
    control_slider_set_value(g_cfg.sc_aod_tdc, (double)tdc);
    control_slider_set_value(g_cfg.sc_aod_edc, (double)edc);
    control_slider_set_value(g_cfg.sc_aod_mem, (double)mem);
    widget_set_active(g_cfg.tb_aod_smt, a->smt_cur != 0);
  }
  staged_set_syncing(g_cfg.stg_aod, false);
}

static void sync_hyst_from_model(bool force) {
  if (!g_cfg.stg_hysteresis || (!force && staged_get_dirty(g_cfg.stg_hysteresis)))
    return;
  const modelSTATE *model = client_model_const(g_cfg.ctx.ipc);
  staged_set_syncing(g_cfg.stg_hysteresis, true);
  widget_set_int(g_cfg.sp_hyst_start_stop,
                 (model && model->policy.valid) ? model->policy.hyst_start_stop
                                                : 3);
  control_slider_set_value(
      g_cfg.sc_hyst_bearing,
      (model && model->policy.valid) ? model->policy.hyst_bearing : 50.0);
  staged_set_syncing(g_cfg.stg_hysteresis, false);
}

static void on_advanced_snapshot(const clientPAGE_SNAPSHOT *snapshot,
                                 void *userdata) {
  bool force = userdata != NULL;
  if (!snapshot || !g_cfg.ctx.cards)
    return;
  const modelSTATE *model = client_model_const(g_cfg.ctx.ipc);

  if (force || !staged_get_dirty(g_cfg.stg_network)) {
    const char *qdisc = widgets_snapshot_text(snapshot, g_cfg.ctx.cards,
                                              "network-settings", "qdisc");
    const char *cong = widgets_snapshot_text(
        snapshot, g_cfg.ctx.cards, "network-settings", "tcp-congestion");
    const char *preset = widgets_snapshot_text(
        snapshot, g_cfg.ctx.cards, "network-settings", "buffer-preset");
    const char *tfo = widgets_snapshot_text(snapshot, g_cfg.ctx.cards,
                                            "network-settings", "fastopen");
    const char *ssi = widgets_snapshot_text(
        snapshot, g_cfg.ctx.cards, "network-settings", "slow-start-idle");
    const char *ecn = widgets_snapshot_text(snapshot, g_cfg.ctx.cards,
                                            "network-settings", "tcp-ecn");
    const char *ka = widgets_snapshot_text(snapshot, g_cfg.ctx.cards,
                                           "network-settings", "5g-keepalive");
    const char *coal = widgets_snapshot_text(
        snapshot, g_cfg.ctx.cards, "network-settings", "nic-coalescing");
    const char *rpf = widgets_snapshot_text(snapshot, g_cfg.ctx.cards,
                                            "network-settings", "rp-filter");
    const char *src = widgets_snapshot_text(
        snapshot, g_cfg.ctx.cards, "network-settings", "source-route");
    const char *srv_en = widgets_snapshot_text(
        snapshot, g_cfg.ctx.cards, "network-settings", "server-enabled");
    const char *addr = widgets_snapshot_text(
        snapshot, g_cfg.ctx.cards, "network-settings", "server-address");
    const char *port = widgets_snapshot_text(snapshot, g_cfg.ctx.cards,
                                             "network-settings", "server-port");
    const char *ssh = widgets_snapshot_text(snapshot, g_cfg.ctx.cards,
                                            "network-settings", "ssh-mode");

    if ((!qdisc || !qdisc[0]) && model && model->policy.valid)
      qdisc = model->policy.net_qdisc;
    if ((!cong || !cong[0]) && model && model->policy.valid)
      cong = model->policy.net_congestion;
    if ((!preset || !preset[0]) && model && model->policy.valid)
      preset = model->policy.net_preset;

    const char *qdisc_val = (qdisc && qdisc[0]) ? qdisc : "fq_codel";
    unsigned cong_idx =
        pg_index_of(k_cong_values, PG_COUNT(k_cong_values), cong);
    unsigned preset_idx =
        pg_index_of(k_buf_values, PG_COUNT(k_buf_values), preset);
    int fastopen_val = (tfo && tfo[0]) ? atoi(tfo) : 3;
    bool slow_idle_val = widgets_text_is_true(ssi);
    bool ecn_val = widgets_text_is_true(ecn);
    bool keepalive_val = widgets_text_is_true(ka);
    bool coalesce_val = widgets_text_is_true(coal);
    int rp_filter_val = (rpf && rpf[0]) ? atoi(rpf) : 1;
    bool source_route_val = widgets_text_is_true(src);
    bool srv_enabled_val = widgets_text_is_true(srv_en);
    const char *addr_val = (addr && addr[0]) ? addr : "127.0.0.1";
    const char *port_val = (port && port[0]) ? port : "9370";
    unsigned ssh_idx = pg_index_of(k_ssh_values, PG_COUNT(k_ssh_values), ssh);

    staged_set_syncing(g_cfg.stg_network, true);
    widget_set_text(g_cfg.ent_net_qdisc, qdisc_val);
    widget_set_selected(g_cfg.dd_net_cong, cong_idx);
    widget_set_selected(g_cfg.dd_net_buf_preset, preset_idx);
    widget_set_int(g_cfg.sp_net_fastopen, fastopen_val);
    widget_set_active(g_cfg.tb_net_slow_idle, slow_idle_val);
    widget_set_active(g_cfg.tb_net_ecn, ecn_val);
    widget_set_active(g_cfg.tb_net_5g_keepalive, keepalive_val);
    widget_set_active(g_cfg.tb_net_coalesce, coalesce_val);
    widget_set_int(g_cfg.sp_net_rp_filter, rp_filter_val);
    widget_set_active(g_cfg.tb_net_source_route, source_route_val);
    widget_set_active(g_cfg.tb_srv_enabled, srv_enabled_val);
    widget_set_text(g_cfg.ent_srv_addr, addr_val);
    widget_set_text(g_cfg.ent_srv_port, port_val);
    widget_set_selected(g_cfg.dd_srv_ssh, ssh_idx);
    staged_set_syncing(g_cfg.stg_network, false);

    g_cfg.net_sync_valid = true;
    snprintf(g_cfg.net_sync_qdisc, sizeof(g_cfg.net_sync_qdisc), "%s",
             qdisc_val);
    g_cfg.net_sync_cong = cong_idx;
    g_cfg.net_sync_preset = preset_idx;
    g_cfg.net_sync_fastopen = fastopen_val;
    g_cfg.net_sync_slow_idle = slow_idle_val;
    g_cfg.net_sync_ecn = ecn_val;
    g_cfg.net_sync_keepalive = keepalive_val;
    g_cfg.net_sync_coalesce = coalesce_val;
    g_cfg.net_sync_rp_filter = rp_filter_val;
    g_cfg.net_sync_source_route = source_route_val;
    g_cfg.net_sync_srv_enabled = srv_enabled_val;
    snprintf(g_cfg.net_sync_srv_addr, sizeof(g_cfg.net_sync_srv_addr), "%s",
             addr_val);
    snprintf(g_cfg.net_sync_srv_port, sizeof(g_cfg.net_sync_srv_port), "%s",
             port_val);
    g_cfg.net_sync_srv_ssh = ssh_idx;
  }

  if (force || !staged_get_dirty(g_cfg.stg_kernel)) {
    const char *bore = widgets_snapshot_text(snapshot, g_cfg.ctx.cards,
                                             "kernel-settings", "sched-bore");
    const char *bpo = widgets_snapshot_text(
        snapshot, g_cfg.ctx.cards, "kernel-settings", "burst-penalty-offset");
    const char *bf = widgets_snapshot_text(
        snapshot, g_cfg.ctx.cards, "kernel-settings", "burst-inheritance");
    const char *cfs = widgets_snapshot_text(snapshot, g_cfg.ctx.cards,
                                            "kernel-settings", "cfs-slice");
    const char *vmm = widgets_snapshot_text(snapshot, g_cfg.ctx.cards,
                                            "kernel-settings", "vm-max-map");
    const char *sl = widgets_snapshot_text(snapshot, g_cfg.ctx.cards,
                                           "kernel-settings", "split-lock");
    const char *nw = widgets_snapshot_text(snapshot, g_cfg.ctx.cards,
                                           "kernel-settings", "nmi-watchdog");
    const char *aspm = widgets_snapshot_text(snapshot, g_cfg.ctx.cards,
                                             "kernel-settings", "pcie-aspm");
    const char *dma = widgets_snapshot_text(
        snapshot, g_cfg.ctx.cards, "kernel-settings", "cpu-dma-latency");
    const char *thp = widgets_snapshot_text(snapshot, g_cfg.ctx.cards,
                                            "kernel-settings", "thp");

    if ((!aspm || !aspm[0]) && model && model->policy.valid)
      aspm = model->policy.pcie_aspm;

    staged_set_syncing(g_cfg.stg_kernel, true);
    widget_set_active(g_cfg.tb_sched_bore, widgets_text_is_true(bore));
    widget_set_int(g_cfg.sp_sched_bit_shift, (bpo && bpo[0]) ? atoi(bpo) : 24);
    widget_set_active(g_cfg.tb_sched_burst_fork, widgets_text_is_true(bf));
    widget_set_int(g_cfg.sp_sched_slice_us, (cfs && cfs[0]) ? atoi(cfs) : 5000);
    widget_set_text(g_cfg.ent_vm_max_map,
                    (vmm && vmm[0]) ? vmm : "1048576");
    widget_set_active(g_cfg.tb_split_lock, widgets_text_is_true(sl));
    widget_set_active(g_cfg.tb_nmi_watchdog, widgets_text_is_true(nw));
    widget_set_selected(
        g_cfg.dd_pcie_aspm,
        pg_index_of(k_aspm_values, PG_COUNT(k_aspm_values), aspm));
    widget_set_active(g_cfg.tb_cpu_dma_lat, widgets_text_is_true(dma));
    widget_set_selected(
        g_cfg.dd_thp_mode,
        pg_index_of(k_thp_values, PG_COUNT(k_thp_values), thp));
    staged_set_syncing(g_cfg.stg_kernel, false);
  }
  sync_sched_ext_controls();
}

static void on_aod_default(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  const modelSTATE *model = client_model_const(g_cfg.ctx.ipc);
  const AodState *a = model ? &model->aod_info : NULL;
  control_slider_set_value(g_cfg.sc_aod_ppt,
                           (a && a->ppt_stock_w > 0) ? a->ppt_stock_w : 162);
  control_slider_set_value(g_cfg.sc_aod_tdc,
                           (a && a->tdc_stock_a > 0) ? a->tdc_stock_a : 120);
  control_slider_set_value(g_cfg.sc_aod_edc,
                           (a && a->edc_stock_a > 0) ? a->edc_stock_a : 180);
  control_slider_set_value(g_cfg.sc_aod_mem,
                           (a && a->mem_stock_mhz > 0) ? a->mem_stock_mhz
                                                       : 2600);
  widget_set_active(g_cfg.tb_aod_smt, true);
}

static void on_aod_cancel(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  sync_aod_from_model(true);
}

static void on_aod_applied(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  client_set_aod_reboot_pending(g_cfg.ctx.ipc, true);
  widget_set_visible(g_cfg.lbl_aod_reboot_badge, true);
  popups_show_aod_restart(g_cfg.ctx.parent);
}

static bool on_aod_apply(gtkWIDGET *w, void *d) {
  (void)d;
  char cmd_aod[128], cmd_smt[64];
  snprintf(cmd_aod, sizeof(cmd_aod), "AOD_APPLY %d %d %d %d",
           control_slider_get_int(g_cfg.sc_aod_ppt),
           control_slider_get_int(g_cfg.sc_aod_tdc),
           control_slider_get_int(g_cfg.sc_aod_edc),
           control_slider_get_int(g_cfg.sc_aod_mem));
  const char *cmds[2];
  size_t n = 0;
  cmds[n++] = cmd_aod;
  if (client_has_cap(g_cfg.ctx.ipc, CAP_AOD_SMT)) {
    snprintf(cmd_smt, sizeof(cmd_smt), "AOD_SET_SMT %d",
             widget_get_active(g_cfg.tb_aod_smt) ? 1 : 0);
    cmds[n++] = cmd_smt;
  }
  return widgets_queue_staged_commands(&g_cfg.ctx, w, cmds, n, on_aod_applied,
                                       NULL);
}

static void on_hyst_default(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  widget_set_int(g_cfg.sp_hyst_start_stop, 3);
  control_slider_set_value(g_cfg.sc_hyst_bearing, 50.0);
}

static void on_hyst_cancel(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  sync_hyst_from_model(true);
}

static bool on_hyst_apply(gtkWIDGET *w, void *d) {
  (void)d;
  char c_ss[64], c_bear[64];
  snprintf(c_ss, sizeof(c_ss), "SET_CONFIG HYST_START_STOP %d",
           widget_get_int(g_cfg.sp_hyst_start_stop));
  snprintf(c_bear, sizeof(c_bear), "SET_CONFIG HYST_BEARING %d",
           control_slider_get_int(g_cfg.sc_hyst_bearing));
  const char *cmds[] = {c_ss, c_bear};
  return widgets_queue_staged_commands(&g_cfg.ctx, w, cmds, PG_COUNT(cmds),
                                       NULL, NULL);
}

static void on_hyst_baselines_clicked(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  popups_show_hyst_baselines(g_cfg.ctx.parent, g_cfg.ctx.ipc);
}

static void on_net_default(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  widget_set_text(g_cfg.ent_net_qdisc, "fq_codel");
  widget_set_selected(g_cfg.dd_net_cong, 0);
  widget_set_selected(g_cfg.dd_net_buf_preset, 0);
  widget_set_int(g_cfg.sp_net_fastopen, 3);
  widget_set_active(g_cfg.tb_net_slow_idle, false);
  widget_set_active(g_cfg.tb_net_ecn, false);
  widget_set_active(g_cfg.tb_net_5g_keepalive, false);
  widget_set_active(g_cfg.tb_net_coalesce, false);
  widget_set_int(g_cfg.sp_net_rp_filter, 1);
  widget_set_active(g_cfg.tb_net_source_route, false);
  widget_set_active(g_cfg.tb_srv_enabled, false);
  widget_set_text(g_cfg.ent_srv_addr, "127.0.0.1");
  widget_set_text(g_cfg.ent_srv_port, "9370");
  widget_set_selected(g_cfg.dd_srv_ssh, 0);
}

static void on_net_cancel(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  (void)widgets_request_snapshot(&g_cfg.ctx, CARD_PAGE_ADVANCED,
                                 on_advanced_snapshot, (void *)1);
}

static void on_net_apply_done(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  (void)widgets_request_snapshot(&g_cfg.ctx, CARD_PAGE_ADVANCED,
                                 on_advanced_snapshot, (void *)1);
}

static bool on_net_apply(gtkWIDGET *w, void *d) {
  (void)d;
  widgetOP ops[14];
  size_t n = 0;
  char text[128] = {0};
  bool all = !g_cfg.net_sync_valid;

  /* Apply buffer preset first when changed so individual overrides below
   * are not overwritten by preset defaults. */
  unsigned pi = widget_get_selected(g_cfg.dd_net_buf_preset);
  if (pi < 3 && (all || pi != g_cfg.net_sync_preset)) {
    widgets_op_item(&ops[n++], "network-settings", "buffer-preset",
                    k_buf_values[pi]);
  }
  if (client_has_cap(g_cfg.ctx.ipc, CAP_QDISC) &&
      widget_get_text(g_cfg.ent_net_qdisc, text, sizeof(text)) && text[0] &&
      (all || strcmp(text, g_cfg.net_sync_qdisc) != 0))
    widgets_op_item(&ops[n++], "network-settings", "qdisc", text);
  if (client_has_cap(g_cfg.ctx.ipc, CAP_TCP_CONG)) {
    unsigned ci = widget_get_selected(g_cfg.dd_net_cong);
    if (all || ci != g_cfg.net_sync_cong)
      widgets_op_item(&ops[n++], "network-settings", "tcp-congestion",
                      ci < PG_COUNT(k_cong_values) ? k_cong_values[ci]
                                                   : "cubic");
  }
  if (client_has_cap(g_cfg.ctx.ipc, CAP_FASTOPEN)) {
    int fastopen = widget_get_int(g_cfg.sp_net_fastopen);
    if (all || fastopen != g_cfg.net_sync_fastopen) {
      snprintf(text, sizeof(text), "%d", fastopen);
      widgets_op_item(&ops[n++], "network-settings", "fastopen", text);
    }
  }
  bool slow_idle = widget_get_active(g_cfg.tb_net_slow_idle);
  if (all || slow_idle != g_cfg.net_sync_slow_idle)
    widgets_op_item(&ops[n++], "network-settings", "slow-start-idle",
                    slow_idle ? "1" : "0");
  bool ecn = widget_get_active(g_cfg.tb_net_ecn);
  if (all || ecn != g_cfg.net_sync_ecn)
    widgets_op_item(&ops[n++], "network-settings", "tcp-ecn",
                    ecn ? "2" : "0");
  bool keepalive = widget_get_active(g_cfg.tb_net_5g_keepalive);
  if (all || keepalive != g_cfg.net_sync_keepalive)
    widgets_op_item(&ops[n++], "network-settings", "5g-keepalive",
                    keepalive ? "1" : "0");
  bool coalesce = widget_get_active(g_cfg.tb_net_coalesce);
  if (all || coalesce != g_cfg.net_sync_coalesce)
    widgets_op_item(&ops[n++], "network-settings", "nic-coalescing",
                    coalesce ? "1" : "0");
  int rp_filter = widget_get_int(g_cfg.sp_net_rp_filter);
  if (all || rp_filter != g_cfg.net_sync_rp_filter) {
    snprintf(text, sizeof(text), "%d", rp_filter);
    widgets_op_item(&ops[n++], "network-settings", "rp-filter", text);
  }
  bool source_route = widget_get_active(g_cfg.tb_net_source_route);
  if (all || source_route != g_cfg.net_sync_source_route)
    widgets_op_item(&ops[n++], "network-settings", "source-route",
                    source_route ? "1" : "0");
  bool srv_enabled = widget_get_active(g_cfg.tb_srv_enabled);
  if (all || srv_enabled != g_cfg.net_sync_srv_enabled)
    widgets_op_item(&ops[n++], "network-settings", "server-enabled",
                    srv_enabled ? "1" : "0");
  if (widget_get_text(g_cfg.ent_srv_addr, text, sizeof(text)) && text[0] &&
      (all || strcmp(text, g_cfg.net_sync_srv_addr) != 0))
    widgets_op_item(&ops[n++], "network-settings", "server-address", text);
  if (widget_get_text(g_cfg.ent_srv_port, text, sizeof(text)) && text[0] &&
      (all || strcmp(text, g_cfg.net_sync_srv_port) != 0))
    widgets_op_item(&ops[n++], "network-settings", "server-port", text);
  unsigned si = widget_get_selected(g_cfg.dd_srv_ssh);
  if (all || si != g_cfg.net_sync_srv_ssh)
    widgets_op_item(&ops[n++], "network-settings", "ssh-mode",
                    si < PG_COUNT(k_ssh_values) ? k_ssh_values[si] : "local");

  if (n == 0) {
    staged_set_dirty(w, false);
    if (g_cfg.ctx.notify_dirty)
      g_cfg.ctx.notify_dirty(w, g_cfg.ctx.notify_dirty_data);
    pg_notify(&g_cfg.ctx, "No changes to apply");
    return true;
  }

  return widgets_queue_staged_ops(&g_cfg.ctx, w, ops, n, on_net_apply_done,
                                  NULL);
}

static void on_kern_default(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  const modelSTATE *model = client_model_const(g_cfg.ctx.ipc);
  bool scx_bypass = model && model->connected && model->sched_ext_active &&
                    !model->sched_ext_partial;
  bool bore_editable =
      !scx_bypass || client_get_force_unsupported(g_cfg.ctx.ipc);
  if (bore_editable) {
    widget_set_active(g_cfg.tb_sched_bore, true);
    widget_set_int(g_cfg.sp_sched_bit_shift, 24);
    widget_set_active(g_cfg.tb_sched_burst_fork, true);
    widget_set_int(g_cfg.sp_sched_slice_us, 5000);
  }
  widget_set_text(g_cfg.ent_vm_max_map, "1048576");
  widget_set_active(g_cfg.tb_split_lock, false);
  widget_set_active(g_cfg.tb_nmi_watchdog, false);
  widget_set_selected(g_cfg.dd_pcie_aspm, 0);
  widget_set_active(g_cfg.tb_cpu_dma_lat, false);
  widget_set_selected(g_cfg.dd_thp_mode, 1);
}

static void on_kern_cancel(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  (void)widgets_request_snapshot(&g_cfg.ctx, CARD_PAGE_ADVANCED,
                                 on_advanced_snapshot, (void *)1);
}

static bool on_kern_apply(gtkWIDGET *w, void *d) {
  (void)d;
  widgetOP ops[10];
  size_t n = 0;
  char text[64] = {0};

  const modelSTATE *model = client_model_const(g_cfg.ctx.ipc);
  bool scx_bypass = model && model->connected && model->sched_ext_active &&
                    !model->sched_ext_partial;
  bool bore_editable =
      !scx_bypass || client_get_force_unsupported(g_cfg.ctx.ipc);

  if (bore_editable && client_has_cap(g_cfg.ctx.ipc, CAP_BORE)) {
    widgets_op_item(&ops[n++], "kernel-settings", "sched-bore",
                    widget_get_active(g_cfg.tb_sched_bore) ? "1" : "0");
    snprintf(text, sizeof(text), "%d",
             widget_get_int(g_cfg.sp_sched_bit_shift));
    widgets_op_item(&ops[n++], "kernel-settings", "burst-penalty-offset", text);
    widgets_op_item(&ops[n++], "kernel-settings", "burst-inheritance",
                    widget_get_active(g_cfg.tb_sched_burst_fork) ? "2" : "0");
    snprintf(text, sizeof(text), "%d", widget_get_int(g_cfg.sp_sched_slice_us));
    widgets_op_item(&ops[n++], "kernel-settings", "cfs-slice", text);
  }
  if (widget_get_text(g_cfg.ent_vm_max_map, text, sizeof(text)) && text[0])
    widgets_op_item(&ops[n++], "kernel-settings", "vm-max-map", text);
  if (client_has_cap(g_cfg.ctx.ipc, CAP_SPLIT_LOCK))
    widgets_op_item(&ops[n++], "kernel-settings", "split-lock",
                    widget_get_active(g_cfg.tb_split_lock) ? "1" : "0");
  if (client_has_cap(g_cfg.ctx.ipc, CAP_NMI_WATCHDOG))
    widgets_op_item(&ops[n++], "kernel-settings", "nmi-watchdog",
                    widget_get_active(g_cfg.tb_nmi_watchdog) ? "1" : "0");
  if (client_has_cap(g_cfg.ctx.ipc, CAP_PCIE_ASPM)) {
    unsigned ai = widget_get_selected(g_cfg.dd_pcie_aspm);
    widgets_op_item(&ops[n++], "kernel-settings", "pcie-aspm",
                    ai < PG_COUNT(k_aspm_values) ? k_aspm_values[ai]
                                                 : "default");
  }
  if (client_has_cap(g_cfg.ctx.ipc, CAP_CPU_DMA_LAT))
    widgets_op_item(&ops[n++], "kernel-settings", "cpu-dma-latency",
                    widget_get_active(g_cfg.tb_cpu_dma_lat) ? "1" : "0");
  if (client_has_cap(g_cfg.ctx.ipc, CAP_THP)) {
    unsigned ti = widget_get_selected(g_cfg.dd_thp_mode);
    widgets_op_item(&ops[n++], "kernel-settings", "thp",
                    ti < PG_COUNT(k_thp_values) ? k_thp_values[ti] : "madvise");
  }

  return widgets_queue_staged_ops(&g_cfg.ctx, w, ops, n, NULL, NULL);
}

static gtkWIDGET *build(const pgCTX *ctx) {
  g_cfg.ctx = *ctx;
  gtkWIDGET *page =
      view_add_page(ctx->view, "advanced", "Advanced Configuration");
  if (!page)
    return NULL;
  g_cfg.root = page;

  gtkWIDGET *card_grid =
      control_card_grid_new(client_get_card_columns(ctx->ipc));
  widget_append(page, card_grid);

  /* 7A. AOD Controls */
  gtkWIDGET *stg_aod = staged_new("AOD CONTROLS (AMD-WMI-AOD)", false);
  g_cfg.stg_aod = stg_aod;
  widgets_bind_cap(stg_aod, CAP_AOD);

  g_cfg.lbl_aod_reboot_badge = control_label_new("REBOOT PENDING");
  widget_set_css_class(g_cfg.lbl_aod_reboot_badge, "x3d-reboot-badge");
  widget_set_visible(g_cfg.lbl_aod_reboot_badge, false);
  staged_add_header_suffix(stg_aod, g_cfg.lbl_aod_reboot_badge);

  gtkWIDGET *abody = staged_body(stg_aod);
  g_cfg.lbl_aod_baseline_hint = pg_subtitle_label(
      "Firmware AOD setup writes take effect after system restart.");
  widget_append(abody, g_cfg.lbl_aod_baseline_hint);

  g_cfg.sc_aod_ppt = control_slider_new(45, 300, 1, 162, "W");
  g_cfg.sc_aod_tdc = control_slider_new(40, 260, 1, 120, "A");
  g_cfg.sc_aod_edc = control_slider_new(60, 320, 1, 180, "A");
  g_cfg.sc_aod_mem = control_slider_new(1600, 4400, 50, 2600, "MHz");

  g_cfg.row_aod_ppt = control_form_row_new(
      "PPT", "Package Power Tracking ceiling",
      control_slider_widget(g_cfg.sc_aod_ppt));
  g_cfg.row_aod_tdc = control_form_row_new(
      "TDC", "Sustained Thermal Design Current ceiling",
      control_slider_widget(g_cfg.sc_aod_tdc));
  g_cfg.row_aod_edc = control_form_row_new(
      "EDC", "Peak Electrical Design Current ceiling",
      control_slider_widget(g_cfg.sc_aod_edc));
  g_cfg.row_aod_mem = control_form_row_new(
      "Mem Clock", "DRAM target clock frequency",
      control_slider_widget(g_cfg.sc_aod_mem));

  widget_append(abody, g_cfg.row_aod_ppt);
  widget_append(abody, g_cfg.row_aod_tdc);
  widget_append(abody, g_cfg.row_aod_edc);
  widget_append(abody, g_cfg.row_aod_mem);

  g_cfg.tb_aod_smt = control_toggle_new("IRQ / Firmware SMT");
  g_cfg.row_aod_smt = control_form_row_new(
      "IRQ / Firmware SMT",
      "Platform firmware Simultaneous Multithreading (requires reboot)",
      g_cfg.tb_aod_smt);
  widgets_bind_cap(g_cfg.row_aod_smt, CAP_AOD_SMT);
  widget_append(abody, g_cfg.row_aod_smt);

  staged_watch_control(stg_aod, control_slider_widget(g_cfg.sc_aod_ppt));
  staged_watch_control(stg_aod, control_slider_widget(g_cfg.sc_aod_tdc));
  staged_watch_control(stg_aod, control_slider_widget(g_cfg.sc_aod_edc));
  staged_watch_control(stg_aod, control_slider_widget(g_cfg.sc_aod_mem));
  staged_watch_control(stg_aod, g_cfg.tb_aod_smt);
  control_card_grid_append(card_grid, stg_aod);

  staged_connect_default(stg_aod, on_aod_default, NULL);
  staged_connect_cancel(stg_aod, on_aod_cancel, NULL);
  staged_connect_apply(stg_aod, on_aod_apply, NULL);

  /* 7B. Hysteresis */
  gtkWIDGET *stg_hyst = staged_new("LOAD / POLLING HYSTERESIS LOGIC", false);
  g_cfg.stg_hysteresis = stg_hyst;
  gtkWIDGET *hbody = staged_body(stg_hyst);

  g_cfg.sp_hyst_start_stop = control_number_new(1, 30, 1, 3);
  g_cfg.sc_hyst_bearing = control_slider_new(0, 100, 1, 50, "%");
  gtkWIDGET *btn_hyst_base = control_popup_button_new("Baselines");

  widget_append(hbody, control_form_row_new(
                           "Start/Stop",
                           "Consecutive sample count before switching",
                           g_cfg.sp_hyst_start_stop));
  widget_append(
      hbody,
      control_form_row_new("Bearing",
                           "Directional bias between latency and throughput",
                           control_slider_widget(g_cfg.sc_hyst_bearing)));
  gtkWIDGET *hitems[] = {btn_hyst_base};
  staged_set_action_bar(stg_hyst, hitems, PG_COUNT(hitems));
  staged_watch_control(stg_hyst, g_cfg.sp_hyst_start_stop);
  staged_watch_control(stg_hyst, control_slider_widget(g_cfg.sc_hyst_bearing));
  control_card_grid_append(card_grid, stg_hyst);

  staged_connect_default(stg_hyst, on_hyst_default, NULL);
  staged_connect_cancel(stg_hyst, on_hyst_cancel, NULL);
  staged_connect_apply(stg_hyst, on_hyst_apply, NULL);
  widget_connect_clicked(btn_hyst_base, on_hyst_baselines_clicked, NULL);

  /* 7C. Network Settings */
  gtkWIDGET *stg_net = staged_new("NETWORK SETTINGS", false);
  g_cfg.stg_network = stg_net;
  gtkWIDGET *nbody = staged_body(stg_net);

  widget_append(nbody, control_subsection_label_new("Performance & Throughput"));

  g_cfg.ent_net_qdisc = control_entry_new("fq_codel");
  gtkWIDGET *row_qdisc = control_form_row_new(
      "Default QDisc", "Packet scheduler (fq_codel, cake)", g_cfg.ent_net_qdisc);
  widgets_bind_cap(row_qdisc, CAP_QDISC);
  widget_append(nbody, row_qdisc);

  g_cfg.dd_net_cong =
      control_dropdown_new(k_cong_values, PG_COUNT(k_cong_values));
  gtkWIDGET *row_cong = control_form_row_new(
      "TCP Congestion Control",
      "Probed from /proc/sys/net/ipv4/tcp_available_congestion_control",
      g_cfg.dd_net_cong);
  widgets_bind_cap(row_cong, CAP_TCP_CONG);
  widget_append(nbody, row_cong);

  g_cfg.dd_net_buf_preset =
      control_dropdown_new(k_buf_labels, PG_COUNT(k_buf_labels));
  widget_append(
      nbody, control_form_row_new("Throughput Buffer Preset",
                                  "Matched rmem/wmem & netdev/syn backlog tuple",
                                  g_cfg.dd_net_buf_preset));

  g_cfg.sp_net_fastopen = control_number_new(0, 3, 1, 3);
  gtkWIDGET *row_tfo = control_form_row_new(
      "TCP Fast Open", "Connection initiation mode (0–3)",
      g_cfg.sp_net_fastopen);
  widgets_bind_cap(row_tfo, CAP_FASTOPEN);
  widget_append(nbody, row_tfo);

  g_cfg.tb_net_slow_idle = control_toggle_new("TCP Slow Start After Idle");
  g_cfg.tb_net_ecn = control_toggle_new("TCP ECN");
  g_cfg.tb_net_5g_keepalive = control_toggle_new("5G / CGNAT Keepalive");
  g_cfg.tb_net_coalesce = control_toggle_new("NIC Coalescing Hints");

  gtkWIDGET *perf_grid = control_grid_new();
  gtkWIDGET *perf_toggles[] = {g_cfg.tb_net_slow_idle, g_cfg.tb_net_ecn,
                               g_cfg.tb_net_5g_keepalive,
                               g_cfg.tb_net_coalesce};
  control_grid_pack_centered(perf_grid, perf_toggles, PG_COUNT(perf_toggles));
  widget_append(nbody, perf_grid);

  widget_append(nbody, control_subsection_label_new("Security & Filtering"));
  g_cfg.sp_net_rp_filter = control_number_new(0, 2, 1, 1);
  widget_append(nbody, control_form_row_new("Reverse Path Filter",
                                            "0 = Off, 1 = Strict, 2 = Loose",
                                            g_cfg.sp_net_rp_filter));

  g_cfg.tb_net_source_route = control_toggle_new("Accept Source Route");
  gtkWIDGET *sec_grid = control_grid_new();
  gtkWIDGET *sec_items[] = {g_cfg.tb_net_source_route};
  control_grid_pack_centered(sec_grid, sec_items, PG_COUNT(sec_items));
  widget_append(nbody, sec_grid);

  widget_append(nbody, control_subsection_label_new("Remote Management"));
  g_cfg.tb_srv_enabled = control_toggle_new("HTTPS Web Server");
  gtkWIDGET *srv_grid = control_grid_new();
  gtkWIDGET *srv_items[] = {g_cfg.tb_srv_enabled};
  control_grid_pack_centered(srv_grid, srv_items, PG_COUNT(srv_items));
  widget_append(nbody, srv_grid);
  g_cfg.ent_srv_addr = control_entry_new("127.0.0.1");
  g_cfg.ent_srv_port = control_entry_new("9370");
  g_cfg.dd_srv_ssh =
      control_dropdown_new(k_ssh_labels, PG_COUNT(k_ssh_labels));
  widget_append(nbody, control_form_row_new("Server IP Address",
                                            "Target runtime bind/remote IP",
                                            g_cfg.ent_srv_addr));
  widget_append(nbody, control_form_row_new("Server Port",
                                            "Target runtime port (9370)",
                                            g_cfg.ent_srv_port));
  widget_append(nbody, control_form_row_new("SSH Mode",
                                            "Transport security mode",
                                            g_cfg.dd_srv_ssh));

  gtkWIDGET *net_watched[] = {
      g_cfg.ent_net_qdisc,      g_cfg.dd_net_cong,
      g_cfg.dd_net_buf_preset,  g_cfg.sp_net_fastopen,
      g_cfg.tb_net_slow_idle,   g_cfg.tb_net_ecn,
      g_cfg.tb_net_5g_keepalive, g_cfg.tb_net_coalesce,
      g_cfg.sp_net_rp_filter,   g_cfg.tb_net_source_route,
      g_cfg.tb_srv_enabled,     g_cfg.ent_srv_addr,
      g_cfg.ent_srv_port,       g_cfg.dd_srv_ssh};
  for (size_t i = 0; i < PG_COUNT(net_watched); i++)
    staged_watch_control(stg_net, net_watched[i]);
  control_card_grid_append(card_grid, stg_net);

  staged_connect_default(stg_net, on_net_default, NULL);
  staged_connect_cancel(stg_net, on_net_cancel, NULL);
  staged_connect_apply(stg_net, on_net_apply, NULL);

  /* 7D. Kernel Settings */
  gtkWIDGET *stg_kern = staged_new("KERNEL SETTINGS", false);
  g_cfg.stg_kernel = stg_kern;
  gtkWIDGET *kbody = staged_body(stg_kern);

  g_cfg.lbl_scx_banner = control_label_new("");
  widget_set_css_class(g_cfg.lbl_scx_banner, "x3d-warning-badge");
  widget_set_visible(g_cfg.lbl_scx_banner, false);
  widget_append(kbody, g_cfg.lbl_scx_banner);

  g_cfg.sp_sched_bit_shift = control_number_new(0, 64, 1, 24);
  g_cfg.sp_sched_slice_us = control_number_new(100, 10000, 100, 5000);
  g_cfg.ent_vm_max_map = control_entry_new("1048576");
  g_cfg.dd_pcie_aspm =
      control_dropdown_new(k_aspm_values, PG_COUNT(k_aspm_values));
  g_cfg.dd_thp_mode =
      control_dropdown_new(k_thp_values, PG_COUNT(k_thp_values));

  gtkWIDGET *row_bpo = control_form_row_new(
      "Burst Penalty Offset", "BORE interactivity protection offset (0–64)",
      g_cfg.sp_sched_bit_shift);
  g_cfg.row_bpo = row_bpo;
  widgets_bind_cap(row_bpo, CAP_BORE);
  widget_append(kbody, row_bpo);

  gtkWIDGET *row_cfs_slice = control_form_row_new(
      "CFS Bandwidth Slice (BORE Scheduler Tunables)",
      "Scheduling slice in microseconds (us)", g_cfg.sp_sched_slice_us);
  g_cfg.row_cfs_slice = row_cfs_slice;
  widget_append(kbody, row_cfs_slice);
  widget_append(kbody, control_form_row_new(
                           "VM Max Map Count",
                           "Max memory map areas (Wine / Proton)",
                           g_cfg.ent_vm_max_map));

  gtkWIDGET *row_aspm = control_form_row_new(
      "PCIe ASPM Policy", "Active State Power Management policy",
      g_cfg.dd_pcie_aspm);
  widgets_bind_cap(row_aspm, CAP_PCIE_ASPM);
  widget_append(kbody, row_aspm);

  gtkWIDGET *row_thp = control_form_row_new(
      "Transparent Huge Pages", "Kernel THP allocation policy",
      g_cfg.dd_thp_mode);
  widgets_bind_cap(row_thp, CAP_THP);
  widget_append(kbody, row_thp);

  g_cfg.tb_sched_bore = control_toggle_new("Sched BORE");
  g_cfg.tb_sched_burst_fork = control_toggle_new("Burst Inheritance");
  g_cfg.tb_split_lock = control_toggle_new("Split-Lock Mitigation");
  g_cfg.tb_nmi_watchdog = control_toggle_new("NMI Watchdog");
  g_cfg.tb_cpu_dma_lat =
      control_toggle_new("CPU DMA Latency / Deep C-State Guard");

  widgets_bind_cap(g_cfg.tb_sched_bore, CAP_BORE);
  widgets_bind_cap(g_cfg.tb_sched_burst_fork, CAP_BORE);
  widgets_bind_cap(g_cfg.tb_split_lock, CAP_SPLIT_LOCK);
  widgets_bind_cap(g_cfg.tb_nmi_watchdog, CAP_NMI_WATCHDOG);
  widgets_bind_cap(g_cfg.tb_cpu_dma_lat, CAP_CPU_DMA_LAT);

  gtkWIDGET *ktoggles[] = {g_cfg.tb_sched_bore, g_cfg.tb_sched_burst_fork,
                           g_cfg.tb_split_lock, g_cfg.tb_nmi_watchdog,
                           g_cfg.tb_cpu_dma_lat};
  staged_set_grid_items(stg_kern, ktoggles, PG_COUNT(ktoggles));

  g_cfg.btn_scx_launcher = control_popup_button_new("SCX Manager");
  widget_connect_clicked(g_cfg.btn_scx_launcher, on_scx_launcher_clicked, NULL);
  gtkWIDGET *kactions[] = {g_cfg.btn_scx_launcher};
  staged_set_action_bar(stg_kern, kactions, PG_COUNT(kactions));
  staged_set_action_bar_visible(stg_kern, false);

  gtkWIDGET *kwatched[] = {g_cfg.sp_sched_bit_shift,  g_cfg.sp_sched_slice_us,
                           g_cfg.ent_vm_max_map,      g_cfg.dd_pcie_aspm,
                           g_cfg.dd_thp_mode,         g_cfg.tb_sched_bore,
                           g_cfg.tb_sched_burst_fork, g_cfg.tb_split_lock,
                           g_cfg.tb_nmi_watchdog,     g_cfg.tb_cpu_dma_lat};
  for (size_t i = 0; i < PG_COUNT(kwatched); i++)
    staged_watch_control(stg_kern, kwatched[i]);
  control_card_grid_append(card_grid, stg_kern);

  staged_connect_default(stg_kern, on_kern_default, NULL);
  staged_connect_cancel(stg_kern, on_kern_cancel, NULL);
  staged_connect_apply(stg_kern, on_kern_apply, NULL);

  widgets_register_page_root(CARD_PAGE_ADVANCED, page);
  widgets_register_card_grid(CARD_PAGE_ADVANCED, card_grid);
  widgets_append_dropin_cards(ctx, CARD_PAGE_ADVANCED, card_grid);
  widget_tree_connect_dirty(page, ctx->notify_dirty, ctx->notify_dirty_data);
  widgets_sync_caps(ctx->ipc);
  sync_sched_ext_controls();
  return page;
}

static void refresh(const pgCTX *ctx) {
  if (ctx)
    g_cfg.ctx = *ctx;
  sync_aod_from_model(false);
  sync_hyst_from_model(false);
  sync_sched_ext_controls();
}

static void activate(const pgCTX *ctx) {
  refresh(ctx);
  (void)widgets_request_snapshot(&g_cfg.ctx, CARD_PAGE_ADVANCED,
                                 on_advanced_snapshot, NULL);
  widgets_refresh_dropin_cards(CARD_PAGE_ADVANCED);
}

static bool has_dirty(void) {
  return widgets_page_has_dirty(CARD_PAGE_ADVANCED);
}
static bool has_staged(void) {
  return widgets_page_has_staged(CARD_PAGE_ADVANCED);
}
static bool apply_all(void) {
  return widgets_page_apply_all(CARD_PAGE_ADVANCED);
}
static void cancel_all(void) { widgets_page_cancel_all(CARD_PAGE_ADVANCED); }
static void default_all(void) { widgets_page_default_all(CARD_PAGE_ADVANCED); }

const pgMODULE *pg_config_get_module(void) {
  static const pgMODULE module = {
      .id = "advanced",
      .title = "Advanced Configuration",
      .is_subnav = true,
      .initially_hidden = true,
      .build = build,
      .refresh = refresh,
      .activate = activate,
      .has_dirty = has_dirty,
      .has_staged = has_staged,
      .apply_all = apply_all,
      .cancel_all = cancel_all,
      .default_all = default_all,
  };
  return &module;
}
