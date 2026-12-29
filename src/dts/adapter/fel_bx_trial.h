#ifndef NV_FEL_BX_TRIAL_H
#define NV_FEL_BX_TRIAL_H

extern "C" {
#include "js.h"
}
#include <cstdio>
#include <cstring>

namespace fel_bx_trial {
inline bool matches(const char *device, const char *os) {
  char model[64], release[32], firmware[32];
  if (!js_texto_raiz(device, "product_id", model, sizeof model))
    js_texto_raiz(device, "device_name", model, sizeof model);
  return std::strcmp(model, "OLED55BX6LB") == 0 &&
    js_texto_raiz(os, "webos_release", release, sizeof release) &&
    std::strcmp(release, "5.6.2") == 0 &&
    js_texto_raiz(os, "webos_manufacturing_version", firmware, sizeof firmware) &&
    std::strcmp(firmware, "04.64.00") == 0;
}

inline bool read_info(const char *path, char (&json)[4096]) {
  FILE *file = std::fopen(path, "rb");
  if (!file) return false;
  const size_t size = std::fread(json, 1, sizeof json - 1, file);
  const bool complete = size > 0 && std::feof(file) && !std::ferror(file);
  std::fclose(file);
  json[size] = '\0';
  return complete;
}

inline bool on_target() {
  char device[4096], os[4096];
  return read_info("/var/run/nyx/device_info.json", device) &&
    read_info("/var/run/nyx/os_info.json", os) && matches(device, os);
}
}

#endif
