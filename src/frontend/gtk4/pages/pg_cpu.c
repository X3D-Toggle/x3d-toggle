#include "pg_cpu.h"

#include "../core/popups.h"
#include "../core/widgets.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static void copy_text(char *out, size_t out_size, const char *text) {
  if (!out || out_size == 0)
    return;
  const char *source = text ? text : "N/A";
  size_t length = strlen(source);
  if (length >= out_size)
    length = out_size - 1;
  memcpy(out, source, length);
  out[length] = '\0';
}

static int read_number_file(const char *path, long *value) {
  FILE *file = fopen(path, "r");
  if (!file)
    return 0;
  char text[64] = {0};
  bool ok = fgets(text, sizeof(text), file) != NULL;
  fclose(file);
  if (!ok)
    return 0;
  char *end = NULL;
  long parsed = strtol(text, &end, 10);
  if (end == text)
    return 0;
  *value = parsed;
  return 1;
}

static double read_cpu_temperature(void) {
  DIR *root = opendir("/sys/class/hwmon");
  if (!root)
    return 0.0;
  double best = 0.0;
  struct dirent *entry = NULL;
  while ((entry = readdir(root)) != NULL) {
    if (strncmp(entry->d_name, "hwmon", 5) != 0)
      continue;
    char name_path[PATH_MAX];
    int name_length =
        snprintf(name_path, sizeof(name_path), "/sys/class/hwmon/%s/name",
                 entry->d_name);
    char name[64] = {0};
    if (name_length <= 0 || (size_t)name_length >= sizeof(name_path))
      continue;
    FILE *name_file = fopen(name_path, "r");
    if (!name_file)
      continue;
    bool relevant =
        fgets(name, sizeof(name), name_file) != NULL &&
        (strstr(name, "coretemp") || strstr(name, "k10temp") ||
         strstr(name, "zenpower"));
    fclose(name_file);
    if (!relevant)
      continue;
    for (int sensor = 1; sensor <= 8; sensor++) {
      char path[PATH_MAX];
      int length =
          snprintf(path, sizeof(path),
                   "/sys/class/hwmon/%s/temp%d_input", entry->d_name,
                   sensor);
      if (length <= 0 || (size_t)length >= sizeof(path))
        continue;
      long value = 0;
      if (read_number_file(path, &value) && value > 0 && value < 300000) {
        double celsius = (double)value / 1000.0;
        if (celsius > best)
          best = celsius;
      }
    }
  }
  closedir(root);
  return best;
}

static void sample_cpu(guiIPC *ipc, cpuTELEMETRY *out) {
  if (!out)
    return;
  memset(out, 0, sizeof(*out));
  FILE *load = fopen("/proc/loadavg", "r");
  if (load) {
    double one_minute = 0.0;
    if (fscanf(load, "%lf", &one_minute) == 1) {
      out->load_percent = one_minute;
      snprintf(out->load, sizeof(out->load), "%.2f load", one_minute);
    }
    fclose(load);
  }

  FILE *cpuinfo = fopen("/proc/cpuinfo", "r");
  if (cpuinfo) {
    char line[512];
    double average = 0.0;
    double peak = 0.0;
    size_t clocks = 0;
    while (fgets(line, sizeof(line), cpuinfo)) {
      if (strncmp(line, "processor", 9) == 0)
        out->core_count++;
      const char *mhz = strstr(line, "cpu MHz");
      if (!mhz)
        continue;
      const char *colon = strchr(mhz, ':');
      if (!colon)
        continue;
      double value = atof(colon + 1);
      if (value > 0.0) {
        average += value;
        clocks++;
        if (value > peak)
          peak = value;
      }
    }
    fclose(cpuinfo);
    if (clocks > 0) {
      out->average_clock_mhz = average / (double)clocks;
      out->peak_clock_mhz = peak;
      snprintf(out->clocks, sizeof(out->clocks), "%.0f / %.0f MHz",
               out->average_clock_mhz, out->peak_clock_mhz);
    }
  }

  out->temp_tctl_c = read_cpu_temperature();
  if (out->temp_tctl_c > 0.0)
    snprintf(out->temperatures, sizeof(out->temperatures), "%.1f C",
             out->temp_tctl_c);
  const modelSTATE *model = ipc_model_const(ipc);
  if (model) {
    copy_text(out->power, sizeof(out->power), model->ppt);
    copy_text(out->profile, sizeof(out->profile), model->driver);
    if (out->core_count == 0)
      out->core_count = model->total_cores;
    double ppt = atof(model->ppt);
    if (ppt > 0.0)
      out->power_w = ppt;
  }
  if (!out->load[0])
    copy_text(out->load, sizeof(out->load), "N/A");
  if (!out->clocks[0])
    copy_text(out->clocks, sizeof(out->clocks), "N/A");
  if (!out->temperatures[0])
    copy_text(out->temperatures, sizeof(out->temperatures), "N/A");
  if (!out->power[0])
    copy_text(out->power, sizeof(out->power), "N/A");
}

static uiWIDGET *build(const pgCTX *ctx) {
  popups_register_samplers(sample_cpu, NULL);
  return widgets_build_page(ctx, CARD_PAGE_CPU, "cpu", "CPU");
}

static void refresh(const pgCTX *ctx) {
  cpuTELEMETRY telemetry;
  widgets_refresh_page(CARD_PAGE_CPU);
  sample_cpu(ctx ? ctx->ipc : NULL, &telemetry);
  (void)widgets_set_item_text(CARD_PAGE_CPU, "cpu-dashboard", "cpu-load",
                              telemetry.load);
  (void)widgets_set_item_text(CARD_PAGE_CPU, "cpu-dashboard", "cpu-clocks",
                              telemetry.clocks);
  (void)widgets_set_item_text(
      CARD_PAGE_CPU, "cpu-dashboard", "cpu-temperatures",
      telemetry.temperatures);
  (void)widgets_set_item_text(CARD_PAGE_CPU, "cpu-dashboard", "active-profile",
                              telemetry.profile);
}

static bool has_dirty(void) {
  return widgets_page_has_dirty(CARD_PAGE_CPU);
}

static bool has_staged(void) {
  return widgets_page_has_staged(CARD_PAGE_CPU);
}

static bool apply_all(void) { return widgets_page_apply_all(CARD_PAGE_CPU); }
static void cancel_all(void) { widgets_page_cancel_all(CARD_PAGE_CPU); }
static void default_all(void) { widgets_page_default_all(CARD_PAGE_CPU); }

const pgMODULE *pg_cpu_get_module(void) {
  static const pgMODULE module = {
      .id = "cpu",
      .title = "CPU",
      .build = build,
      .refresh = refresh,
      .activate = refresh,
      .has_dirty = has_dirty,
      .has_staged = has_staged,
      .apply_all = apply_all,
      .cancel_all = cancel_all,
      .default_all = default_all,
  };
  return &module;
}
