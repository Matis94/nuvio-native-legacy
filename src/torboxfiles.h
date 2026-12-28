#ifndef NV_TORBOXFILES_H
#define NV_TORBOXFILES_H

#include <string.h>

enum TorBoxFileKind { TORBOX_FILE_NONE, TORBOX_FILE_STORE, TORBOX_FILE_TORRENTIO };

/* Item IDs of personal TorBox catalogs. Action and individual video IDs
 * are deliberately excluded. */
static inline enum TorBoxFileKind torbox_file_kind(const char *tipo, const char *id) {
  static const struct { const char *prefix; enum TorBoxFileKind kind; } known[] = {
    { "st:store:tb:", TORBOX_FILE_STORE },
    { "st:store:st-tb:", TORBOX_FILE_STORE },
    { "st:store:st:tb:", TORBOX_FILE_STORE },
    { "st:store:tb-webdl:", TORBOX_FILE_STORE },
    { "st:store:st-tb-webdl:", TORBOX_FILE_STORE },
    { "torbox:torrents-", TORBOX_FILE_TORRENTIO },
    { "torbox:usenet-", TORBOX_FILE_TORRENTIO },
    { "torbox:webdl-", TORBOX_FILE_TORRENTIO }
  };
  if (!tipo || strcmp(tipo, "other") || !id) return TORBOX_FILE_NONE;
  for (size_t i = 0; i < sizeof known / sizeof known[0]; i++) {
    const size_t n = strlen(known[i].prefix);
    if (strncmp(id, known[i].prefix, n)) continue;
    const size_t digits = strspn(id + n, "0123456789");
    return digits > 0 && digits <= 19 && !id[n + digits] ? known[i].kind : TORBOX_FILE_NONE;
  }
  return TORBOX_FILE_NONE;
}

static inline int torbox_file_catalog(const char *tipo, const char *id) {
  if (!tipo || strcmp(tipo, "other") || !id) return 0;
  const char *qualifier = strrchr(id, '.');
  if (qualifier) id = qualifier + 1;   /* AIOStreams instance qualifier. */
  return !strcmp(id, "st:store:tb") || !strcmp(id, "st:store:st-tb") ||
         !strcmp(id, "st:store:st:tb") ||
         !strcmp(id, "st:store:tb-webdl") || !strcmp(id, "st:store:st-tb-webdl") ||
         !strcmp(id, "torrentio-torbox-torrents") ||
         !strcmp(id, "torrentio-torbox-usenet") || !strcmp(id, "torrentio-torbox-webdl");
}

#endif
