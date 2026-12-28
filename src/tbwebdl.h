#ifndef NV_TBWEBDL_H
#define NV_TBWEBDL_H

#include <string.h>

/* StremThru Store's TorBox WebDL catalog IDs, with or without its own proxy. */
static inline int tbwebdl_item(const char *tipo, const char *id) {
  const char direct[] = "st:store:tb-webdl:";
  const char proxied[] = "st:store:st-tb-webdl:";
  if (!tipo || strcmp(tipo, "other") || !id) return 0;
  if (!strncmp(id, direct, sizeof direct - 1)) id += sizeof direct - 1;
  else if (!strncmp(id, proxied, sizeof proxied - 1)) id += sizeof proxied - 1;
  else return 0;
  size_t digits = strspn(id, "0123456789");
  return digits > 0 && digits <= 19 && !id[digits];
}

#endif
