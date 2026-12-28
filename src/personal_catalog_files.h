#ifndef NV_PERSONAL_CATALOG_FILES_H
#define NV_PERSONAL_CATALOG_FILES_H

#include <string.h>
#include <strings.h>
#include <ctype.h>

enum TorBoxFileKind { TORBOX_FILE_NONE, TORBOX_FILE_STORE, TORBOX_FILE_TORRENTIO };
enum TorBoxMedia { TORBOX_MEDIA_FILE, TORBOX_MEDIA_MOVIE, TORBOX_MEDIA_SERIES };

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

static inline int torbox_torrents_catalog(const char *tipo, const char *id) {
  if (!torbox_file_catalog(tipo, id)) return 0;
  const char *suffix = strrchr(id, '.');
  id = suffix ? suffix + 1 : id;
  return !strcmp(id, "torrentio-torbox-torrents");
}

static inline const char *torbox_file_transport(const char *id) {
  if (strstr(id, "webdl")) return "WebDL";
  if (!strncmp(id, "torbox:usenet-", sizeof "torbox:usenet-" - 1)) return "Usenet";
  return "Torrent";
}

static inline const char *torbox_file_format(const char *name) {
  const char *ext = strrchr(name, '.');
  if (!ext) return "";
  if (!strcasecmp(ext, ".mkv")) return "MKV";
  if (!strcasecmp(ext, ".mp4")) return "MP4";
  if (!strcasecmp(ext, ".webm")) return "WebM";
  if (!strcasecmp(ext, ".m4v")) return "M4V";
  return "";
}

// Match normalized words while retaining UTF-8 bytes for comparison and search.
static inline void torbox_title_key(const char *text, char *out, size_t size) {
  size_t len = 0;
  int gap = 0;
  for (const unsigned char *p = (const unsigned char *)text; *p; ++p) {
    if (*p < 128 && !isalnum(*p)) { gap = len != 0; continue; }
    if (len + (size_t)gap + 1 >= size) { out[0] = 0; return; }
    if (gap) out[len++] = ' ';
    out[len++] = (char)(*p < 128 ? tolower(*p) : *p);
    gap = 0;
  }
  out[len] = 0;
}

typedef struct {
  char title[160];
  int year;
  enum TorBoxMedia media;
} TorBoxRelease;

static inline TorBoxRelease torbox_release(const char *filename) {
  TorBoxRelease release = {0};
  char words[768];
  const char *base = strrchr(filename, '/');
  torbox_title_key(base ? base + 1 : filename, words, sizeof words);
  char *marker = NULL;
  int tecnica = 0;
  for (char *p = words; *p;) {
    size_t n = strcspn(p, " ");
    if ((n == 6 && !memcmp(p, "sample", 6)) || (n == 7 && !memcmp(p, "trailer", 7)))
      return (TorBoxRelease){0};
    size_t season = n > 1 && p[0] == 's' ? strspn(p + 1, "0123456789") : 0;
    if (!tecnica && release.media != TORBOX_MEDIA_SERIES && p != words && season > 0 && season <= 2 &&
        (n == 1 + season || (n > 2 + season && p[1 + season] == 'e' &&
                            isdigit((unsigned char)p[2 + season])))) {
      release.media = TORBOX_MEDIA_SERIES;
      marker = marker ? marker : p;
    }
    if (!tecnica && release.media != TORBOX_MEDIA_SERIES && p != words && n == 4 && strspn(p, "0123456789") == 4) {
      int year = (p[0] - '0') * 1000 + (p[1] - '0') * 100 + (p[2] - '0') * 10 + p[3] - '0';
      if (year >= 1890 && year < 2100) {
        marker = p;
        release.year = year;
        release.media = TORBOX_MEDIA_MOVIE;
      }
    }
    if ((n >= 4 && p[n - 1] == 'p' && strspn(p, "0123456789") == n - 1) ||
        (n == 5 && !memcmp(p, "remux", 5)) || (n == 5 && !memcmp(p, "webdl", 5))) tecnica = 1;
    p += n + (p[n] == ' ');
  }
  if (!marker || (size_t)(marker - words) > sizeof release.title) return (TorBoxRelease){0};
  memcpy(release.title, words, (size_t)(marker - words - 1));
  return release;
}

#endif
