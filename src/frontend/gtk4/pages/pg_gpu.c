#include "pg_gpu.h"

#include "../core/popups.h"
#include "../core/widgets.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static gpuINFO g_gpu;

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

static bool read_line(const char *path, char *out, size_t out_size) {
  FILE *file = fopen(path, "r");
  if (!file)
    return false;
  bool ok = fgets(out, (int)out_size, file) != NULL;
  fclose(file);
  if (!ok)
    return false;
  size_t length = strlen(out);
  while (length > 0 && (out[length - 1] == '\n' || out[length - 1] == '\r'))
    out[--length] = '\0';
  return true;
}

static void gpu_discover(void) {
  if (g_gpu.hwmon_path[0])
    return;
  DIR *drm = opendir("/sys/class/drm");
  if (!drm)
    return;
  struct dirent *entry = NULL;
  while ((entry = readdir(drm)) != NULL) {
    if (strncmp(entry->d_name, "card", 4) != 0 ||
        strchr(entry->d_name + 4, '-'))
      continue;
    char vendor_path[PATH_MAX];
    int length = snprintf(vendor_path, sizeof(vendor_path),
                          "/sys/class/drm/%s/device/vendor", entry->d_name);
    if (length <= 0 || (size_t)length >= sizeof(vendor_path))
      continue;
    char vendor[32] = {0};
    if (!read_line(vendor_path, vendor, sizeof(vendor)))
      continue;
    char device_root[PATH_MAX];
    snprintf(device_root, sizeof(device_root), "/sys/class/drm/%s/device",
             entry->d_name);
    char hwmon_root[PATH_MAX];
    length = snprintf(hwmon_root, sizeof(hwmon_root), "%s/hwmon", device_root);
    if (length <= 0 || (size_t)length >= sizeof(hwmon_root))
      continue;
    DIR *hwmons = opendir(hwmon_root);
    if (!hwmons)
      continue;
    struct dirent *hwmon = NULL;
    while ((hwmon = readdir(hwmons)) != NULL) {
      if (strncmp(hwmon->d_name, "hwmon", 5) == 0) {
        snprintf(g_gpu.hwmon_path, sizeof(g_gpu.hwmon_path), "%s/%s",
                 hwmon_root, hwmon->d_name);
        break;
      }
    }
    closedir(hwmons);
    if (!g_gpu.hwmon_path[0])
      continue;
    snprintf(g_gpu.label, sizeof(g_gpu.label), "%s (%s)", entry->d_name,
             vendor);
    char slot_path[PATH_MAX];
    snprintf(slot_path, sizeof(slot_path), "/sys/class/drm/%s/device/uevent",
             entry->d_name);
    FILE *uevent = fopen(slot_path, "r");
    if (uevent) {
      char line[256];
      while (fgets(line, sizeof(line), uevent)) {
        if (strncmp(line, "PCI_SLOT_NAME=", 14) == 0) {
          copy_text(g_gpu.pci_slot, sizeof(g_gpu.pci_slot),
                    line + 14);
          size_t slot_length = strlen(g_gpu.pci_slot);
          if (slot_length && g_gpu.pci_slot[slot_length - 1] == '\n')
            g_gpu.pci_slot[slot_length - 1] = '\0';
          break;
        }
      }
      fclose(uevent);
    }
    break;
  }
  closedir(drm);
}

static long read_metric(const char *device_path, const char *file) {
  char path[PATH_MAX];
  int length =
      snprintf(path, sizeof(path), "%s/%s", device_path, file);
  if (length <= 0 || (size_t)length >= sizeof(path))
    return 0;
  char text[64];
  if (!read_line(path, text, sizeof(text)))
    return 0;
  return strtol(text, NULL, 10);
}

static long read_hwmon_metric(const char *file) {
  char path[PATH_MAX];
  int length =
      snprintf(path, sizeof(path), "%s/%s", g_gpu.hwmon_path, file);
  if (length <= 0 || (size_t)length >= sizeof(path))
    return 0;
  char text[64];
  return read_line(path, text, sizeof(text)) ? strtol(text, NULL, 10) : 0;
}

static void sample_gpu(const gpuINFO *gpu, gpuTELEMETRY *out) {
  if (!out)
    return;
  memset(out, 0, sizeof(*out));
  const gpuINFO *selected = gpu && gpu->hwmon_path[0] ? gpu : &g_gpu;
  gpu_discover();
  if (!selected || !selected->hwmon_path[0]) {
    copy_text(out->load, sizeof(out->load), "N/A");
    copy_text(out->clocks, sizeof(out->clocks), "N/A");
    copy_text(out->memory, sizeof(out->memory), "N/A");
    copy_text(out->power, sizeof(out->power), "N/A");
    copy_text(out->temperatures, sizeof(out->temperatures), "N/A");
    copy_text(out->fan, sizeof(out->fan), "N/A");
    return;
  }

  char device_root[PATH_MAX];
  snprintf(device_root, sizeof(device_root), "%s/../..",
           selected->hwmon_path);
  char load[64] = {0};
  char busy_path[PATH_MAX];
  snprintf(busy_path, sizeof(busy_path), "%s/gpu_busy_percent", device_root);
  if (read_line(busy_path, load, sizeof(load)))
    copy_text(out->load, sizeof(out->load), load);

  long clock = read_hwmon_metric("freq1_input");
  long power = read_hwmon_metric("power1_average");
  long temp = read_hwmon_metric("temp1_input");
  long fan = read_hwmon_metric("fan1_input");
  if (clock > 0)
    snprintf(out->clocks, sizeof(out->clocks), "%ld MHz", clock / 1000000);
  if (power > 0) {
    out->power_w = (double)power / 1000000.0;
    snprintf(out->power, sizeof(out->power), "%.1f W", out->power_w);
  }
  if (temp > 0) {
    out->temperature_c = (double)temp / 1000.0;
    snprintf(out->temperatures, sizeof(out->temperatures), "%.1f C",
             out->temperature_c);
  }
  if (fan > 0)
    snprintf(out->fan, sizeof(out->fan), "%ld RPM", fan);
  long memory_used = read_metric(device_root, "mem_info_vram_used");
  long memory_total = read_metric(device_root, "mem_info_vram_total");
  if (memory_total > 0)
    snprintf(out->memory, sizeof(out->memory), "%.1f / %.1f GiB",
             (double)memory_used / (1024.0 * 1024.0 * 1024.0),
             (double)memory_total / (1024.0 * 1024.0 * 1024.0));
  if (!out->load[0])
    copy_text(out->load, sizeof(out->load), "N/A");
  if (!out->clocks[0])
    copy_text(out->clocks, sizeof(out->clocks), "N/A");
  if (!out->memory[0])
    copy_text(out->memory, sizeof(out->memory), "N/A");
  if (!out->power[0])
    copy_text(out->power, sizeof(out->power), "N/A");
  if (!out->temperatures[0])
    copy_text(out->temperatures, sizeof(out->temperatures), "N/A");
  if (!out->fan[0])
    copy_text(out->fan, sizeof(out->fan), "N/A");
}

static uiWIDGET *build(const pgCTX *ctx) {
  gpu_discover();
  popups_register_samplers(NULL, sample_gpu);
  return widgets_build_page(ctx, CARD_PAGE_GPU, "gpu", "GPU");
}

static void refresh(const pgCTX *ctx) {
  (void)ctx;
  widgets_refresh_page(CARD_PAGE_GPU);
  gpuTELEMETRY telemetry;
  sample_gpu(NULL, &telemetry);
  (void)widgets_set_item_text(CARD_PAGE_GPU, "gpu-dashboard", "gpu-load",
                              telemetry.load);
  (void)widgets_set_item_text(CARD_PAGE_GPU, "gpu-dashboard", "gpu-clocks",
                              telemetry.clocks);
  (void)widgets_set_item_text(CARD_PAGE_GPU, "gpu-dashboard", "gpu-power",
                              telemetry.power);
  (void)widgets_set_item_text(CARD_PAGE_GPU, "gpu-dashboard",
                              "gpu-temperature", telemetry.temperatures);
}

static bool has_dirty(void) {
  return widgets_page_has_dirty(CARD_PAGE_GPU);
}

static bool has_staged(void) {
  return widgets_page_has_staged(CARD_PAGE_GPU);
}

static bool apply_all(void) { return widgets_page_apply_all(CARD_PAGE_GPU); }
static void cancel_all(void) { widgets_page_cancel_all(CARD_PAGE_GPU); }
static void default_all(void) { widgets_page_default_all(CARD_PAGE_GPU); }

const pgMODULE *pg_gpu_get_module(void) {
  static const pgMODULE module = {
      .id = "gpu",
      .title = "GPU",
      .divider_after = true,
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
