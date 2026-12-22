#include "telemetry_visual.h"

#include "libc.h"
#include "xui.h"

static const char *const k_mode_names[TELEMETRY_VISUAL_MODE_COUNT] = {
    "Text",      "Graph",   "Pie",
    "Chart",     "Breakdown", "Polygon",
    "Concentric Ring"};

const char *telemetry_visual_mode_name(unsigned mode_idx) {
  if (mode_idx >= TELEMETRY_VISUAL_MODE_COUNT)
    return k_mode_names[0];
  return k_mode_names[mode_idx];
}

static void tv_set_metric(visualDATA *out, size_t idx,
                          const char *name, const char *unit, double val,
                          double max_val) {
  if (!out || idx >= TELEMETRY_VISUAL_MAX_METRICS)
    return;
  printf_sn(out->metrics[idx].name, sizeof(out->metrics[idx].name), "%s",
            name ? name : "");
  printf_sn(out->metrics[idx].unit, sizeof(out->metrics[idx].unit), "%s",
            unit ? unit : "");
  out->metrics[idx].value = val > 0.0 ? val : 0.0;
  out->metrics[idx].maximum = max_val > 0.0 ? max_val : 100.0;
}

static void tv_set_row(visualDATA *out, size_t idx, const char *key,
                       const char *value) {
  if (!out || idx >= TELEMETRY_VISUAL_MAX_ROWS)
    return;
  printf_sn(out->row_keys[idx], sizeof(out->row_keys[idx]), "%s",
            key ? key : "");
  printf_sn(out->row_values[idx], sizeof(out->row_values[idx]), "%s",
            value && value[0] ? value : "N/A");
}

bool telemetry_visual_build_cpu(const modelSTATE *model, unsigned scope_idx,
                                visualDATA *out) {
  if (!out)
    return false;
  memset(out, 0, sizeof(*out));

  cpuTELEMETRY t;
  cpu_telemetry_sample(model, &t);

  double max_clk = t.max_clock_mhz > 0.0 ? t.max_clock_mhz : 5700.0;
  double pwr_lim = t.power_limit_w > 0.0 ? t.power_limit_w : 170.0;
  const char *cpu_name = t.model_name[0] ? t.model_name : "AMD Ryzen Processor";

  if (scope_idx == 1) {
    printf_sn(out->subtitle, sizeof(out->subtitle), "%s", cpu_name);
    if (t.dual_ccd) {
      double c0_temp = t.has_temp_ccd0 ? t.temp_ccd0_c : t.temp_tctl_c;
      double c1_temp = t.has_temp_ccd1 ? t.temp_ccd1_c : t.temp_tctl_c;
      out->metric_count = 6;
      tv_set_metric(out, 0, "CCD0 Load", "%", t.ccd0_load_pct, 100.0);
      tv_set_metric(out, 1, "CCD1 Load", "%", t.ccd1_load_pct, 100.0);
      tv_set_metric(out, 2, "CCD0 Clock", "MHz", t.ccd0_avg_mhz, max_clk);
      tv_set_metric(out, 3, "CCD1 Clock", "MHz", t.ccd1_avg_mhz, max_clk);
      tv_set_metric(out, 4, "CCD0 Temp", "°C", c0_temp, 95.0);
      tv_set_metric(out, 5, "CCD1 Temp", "°C", c1_temp, 95.0);

      char c0_row[128], c1_row[128], die_temps[128];
      printf_sn(c0_row, sizeof(c0_row),
                "%.1f%% Load  •  %.0f MHz Avg / %.0f MHz Peak",
                t.ccd0_load_pct, t.ccd0_avg_mhz, t.ccd0_peak_mhz);
      printf_sn(c1_row, sizeof(c1_row),
                "%.1f%% Load  •  %.0f MHz Avg / %.0f MHz Peak",
                t.ccd1_load_pct, t.ccd1_avg_mhz, t.ccd1_peak_mhz);
      printf_sn(die_temps, sizeof(die_temps),
                "CCD0 %.1f °C  •  CCD1 %.1f °C  (Tctl %.1f °C)", c0_temp,
                c1_temp, t.temp_tctl_c);
      out->row_count = 6;
      out->key_column_width = 12;
      tv_set_row(out, 0, "Scope", "Per Die (CCD0 vs CCD1)");
      tv_set_row(out, 1, "CCD0", c0_row);
      tv_set_row(out, 2, "CCD1", c1_row);
      tv_set_row(out, 3, "Die Temps", die_temps);
      tv_set_row(out, 4, "Power", t.power);
      tv_set_row(out, 5, "Profile", t.profile);
    } else {
      double c0_temp = t.has_temp_ccd0 ? t.temp_ccd0_c : t.temp_tctl_c;
      out->metric_count = 4;
      tv_set_metric(out, 0, "CCD0 Load", "%", t.ccd0_load_pct, 100.0);
      tv_set_metric(out, 1, "CCD0 Clock", "MHz", t.ccd0_avg_mhz, max_clk);
      tv_set_metric(out, 2, "CCD0 Temp", "°C", c0_temp, 95.0);
      tv_set_metric(out, 3, "PPT Power", "W", t.power_w, pwr_lim);

      char c0_row[128];
      printf_sn(c0_row, sizeof(c0_row),
                "%.1f%% Load  •  %.0f MHz Avg / %.0f MHz Peak",
                t.ccd0_load_pct, t.ccd0_avg_mhz, t.ccd0_peak_mhz);
      out->row_count = 5;
      out->key_column_width = 12;
      tv_set_row(out, 0, "Scope", "Per Die (Single-CCD)");
      tv_set_row(out, 1, "CCD0", c0_row);
      tv_set_row(out, 2, "Temps", t.temperatures);
      tv_set_row(out, 3, "Power", t.power);
      tv_set_row(out, 4, "Profile", t.profile);
    }
    return true;
  }

  if (scope_idx >= 2) {
    int core = (int)(scope_idx - 2);
    if (core >= t.core_count)
      core = t.core_count > 0 ? t.core_count - 1 : 0;
    int die_idx = cpu_telemetry_core_die(model, core);
    double core_load = t.core_load_pct[core];
    double core_clk = t.core_clock_mhz[core];
    double core_max =
        t.core_max_mhz[core] > 0.0 ? t.core_max_mhz[core] : max_clk;
    double die_load =
        (die_idx == 1 && t.dual_ccd) ? t.ccd1_load_pct : t.ccd0_load_pct;
    double die_temp =
        (die_idx == 1 && t.dual_ccd)
            ? (t.has_temp_ccd1 ? t.temp_ccd1_c : t.temp_tctl_c)
            : (t.has_temp_ccd0 ? t.temp_ccd0_c : t.temp_tctl_c);

    char load_lbl[32], clk_lbl[32];
    printf_sn(load_lbl, sizeof(load_lbl), "Core #%d", core);
    printf_sn(clk_lbl, sizeof(clk_lbl), "C%d Clock", core);
    out->metric_count = 5;
    tv_set_metric(out, 0, load_lbl, "%", core_load, 100.0);
    tv_set_metric(out, 1, clk_lbl, "MHz", core_clk, core_max);
    tv_set_metric(out, 2, die_idx == 1 ? "CCD1 Load" : "CCD0 Load", "%",
                  die_load, 100.0);
    tv_set_metric(out, 3, die_idx == 1 ? "CCD1 Temp" : "CCD0 Temp", "°C",
                  die_temp, 95.0);
    tv_set_metric(out, 4, "PPT Power", "W", t.power_w, pwr_lim);

    printf_sn(out->subtitle, sizeof(out->subtitle), "%s", cpu_name);

    char scope_s[64], load_s[64], clk_s[96], die_s[128];
    printf_sn(scope_s, sizeof(scope_s), "Core #%d (CCD%d)", core, die_idx);
    printf_sn(load_s, sizeof(load_s), "%.1f%%", core_load);
    printf_sn(clk_s, sizeof(clk_s), "%.0f MHz  (Max %.0f MHz)", core_clk,
              core_max);
    printf_sn(die_s, sizeof(die_s), "CCD%d: %.1f%% Load  •  %.1f °C", die_idx,
              die_load, die_temp);
    out->row_count = 7;
    out->key_column_width = 12;
    tv_set_row(out, 0, "Scope", scope_s);
    tv_set_row(out, 1, "Core Load", load_s);
    tv_set_row(out, 2, "Core Clock", clk_s);
    tv_set_row(out, 3, "Die Status", die_s);
    tv_set_row(out, 4, "Pkg Temps", t.temperatures);
    tv_set_row(out, 5, "Power", t.power);
    tv_set_row(out, 6, "Profile", t.profile);
    return true;
  }

  out->metric_count = 6;
  tv_set_metric(out, 0, "Total Load", "%", t.load_percent, 100.0);
  tv_set_metric(out, 1, "CCD0 Load", "%", t.ccd0_load_pct, 100.0);
  tv_set_metric(out, 2, "CCD1 Load", "%", t.ccd1_load_pct, 100.0);
  tv_set_metric(out, 3, "Peak Clock", "MHz", t.peak_clock_mhz, max_clk);
  tv_set_metric(out, 4, "Tctl Temp", "°C", t.temp_tctl_c, 95.0);
  tv_set_metric(out, 5, "PPT Power", "W", t.power_w, pwr_lim);
  printf_sn(out->subtitle, sizeof(out->subtitle), "%s", cpu_name);
  out->row_count = 6;
  out->key_column_width = 12;
  tv_set_row(out, 0, "Topology", t.topology);
  tv_set_row(out, 1, "CPU Load", t.load);
  tv_set_row(out, 2, "Clocks", t.clocks);
  tv_set_row(out, 3, "Temps", t.temperatures);
  tv_set_row(out, 4, "Power", t.power);
  tv_set_row(out, 5, "Profile", t.profile);
  return true;
}

bool telemetry_visual_build_gpu(const gpuDEVICE *gpu,
                                visualDATA *out) {
  if (!out)
    return false;
  memset(out, 0, sizeof(*out));

  gpuSAMPLE t;
  gpu_telemetry_sample(gpu, &t);

  out->metric_count = 6;
  tv_set_metric(out, 0, "GPU Load", "%", t.load_percent, 100.0);
  tv_set_metric(out, 1, "Core Clock", "MHz", t.sclk_mhz, 3200.0);
  tv_set_metric(out, 2, "VRAM Used", "GiB", t.vram_used_gib,
                t.vram_total_gib > 0.0 ? t.vram_total_gib : 24.0);
  tv_set_metric(out, 3, "Power (PPT)", "W", t.power_w,
                t.power_cap_w > 0.0 ? t.power_cap_w : 350.0);
  tv_set_metric(out, 4, "Hotspot", "°C",
                t.temp_hotspot_c > 0.0 ? t.temp_hotspot_c : t.temperature_c,
                110.0);
  tv_set_metric(out, 5, "Fan PWM", "%", t.fan_pct, 100.0);
  printf_sn(out->subtitle, sizeof(out->subtitle), "%s",
            gpu && gpu->label[0] ? gpu->label : "AMD GPU");
  out->row_count = 6;
  out->key_column_width = 14;
  tv_set_row(out, 0, "GPU Load", t.load);
  tv_set_row(out, 1, "Clocks", t.clocks);
  tv_set_row(out, 2, "VRAM Usage", t.memory);
  tv_set_row(out, 3, "Power (PPT)", t.power);
  tv_set_row(out, 4, "Temperatures", t.temperatures);
  tv_set_row(out, 5, "Fan Speed", t.fan);
  return true;
}

bool telemetry_visual_build_aod(const modelSTATE *model,
                                visualDATA *out) {
  if (!out)
    return false;
  memset(out, 0, sizeof(*out));

  AodLiveStats a;
  memset(&a, 0, sizeof(a));
  if (model)
    a = model->aod_live;
  bool wmi_on = (a.wmi_online || (model && model->aod_supported));

  out->metric_count = 5;
  tv_set_metric(out, 0, "PPT Power", "W", a.has_ppt ? a.ppt_val_w : 0.0,
                a.ppt_lim_w > 0.0 ? a.ppt_lim_w : 230.0);
  tv_set_metric(out, 1, "TDC Current", "A", a.has_tdc ? a.tdc_val_a : 0.0,
                a.tdc_lim_a > 0.0 ? a.tdc_lim_a : 160.0);
  tv_set_metric(out, 2, "EDC Current", "A", a.has_edc ? a.edc_val_a : 0.0,
                a.edc_lim_a > 0.0 ? a.edc_lim_a : 225.0);
  tv_set_metric(out, 3, "DRAM Speed", "MT/s",
                a.has_mem ? (double)(a.mem_mhz * 2) : 0.0, 8000.0);
  tv_set_metric(out, 4, "AOD WMI", "%", wmi_on ? 100.0 : 0.0, 100.0);

  char ppt_s[48] = "N/A", tdc_s[48] = "N/A", edc_s[48] = "N/A",
       mem_s[32] = "N/A";
  if (a.has_ppt && a.ppt_lim_w > 0.0)
    printf_sn(ppt_s, sizeof(ppt_s), "%.1f W / %.0f W", a.ppt_val_w, a.ppt_lim_w);
  else if (a.has_ppt)
    printf_sn(ppt_s, sizeof(ppt_s), "%.1f W", a.ppt_val_w);
  else if (model && model->ppt[0])
    printf_sn(ppt_s, sizeof(ppt_s), "%s", model->ppt);

  if (a.has_tdc && a.tdc_lim_a > 0.0)
    printf_sn(tdc_s, sizeof(tdc_s), "%.1f A / %.0f A", a.tdc_val_a, a.tdc_lim_a);
  else if (a.has_tdc)
    printf_sn(tdc_s, sizeof(tdc_s), "%.1f A", a.tdc_val_a);
  else if (model && model->tdc[0])
    printf_sn(tdc_s, sizeof(tdc_s), "%s", model->tdc);

  if (a.has_edc && a.edc_lim_a > 0.0)
    printf_sn(edc_s, sizeof(edc_s), "%.1f A / %.0f A", a.edc_val_a, a.edc_lim_a);
  else if (a.has_edc)
    printf_sn(edc_s, sizeof(edc_s), "%.1f A", a.edc_val_a);
  else if (model && model->edc[0])
    printf_sn(edc_s, sizeof(edc_s), "%s", model->edc);

  if (a.has_mem)
    printf_sn(mem_s, sizeof(mem_s), "%d MT/s", a.mem_mhz * 2);
  else if (model && model->mem[0])
    printf_sn(mem_s, sizeof(mem_s), "%s", model->mem);

  printf_sn(out->subtitle, sizeof(out->subtitle), "%s",
            wmi_on ? "AMD Overclocking (AOD) WMI — ONLINE"
                   : "SMU / RAPL Live Fallback — AOD WMI OFFLINE");
  out->row_count = 6;
  out->key_column_width = 15;
  tv_set_row(out, 0, "PPT", ppt_s);
  tv_set_row(out, 1, "TDC", tdc_s);
  tv_set_row(out, 2, "EDC", edc_s);
  tv_set_row(out, 3, "DRAM Speed", mem_s);
  tv_set_row(out, 4, "CPU Throttled", a.cpu_throttled ? "Yes" : "No");
  tv_set_row(out, 5, "AOD Status", wmi_on ? "ONLINE" : "OFFLINE");
  return true;
}
