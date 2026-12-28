#ifndef NV_ARQUIVO_WRAP_H
#define NV_ARQUIVO_WRAP_H

#include <string.h>
#include "text.h"

static inline int arquivo_largura(TxtEstilo estilo, const char *text, size_t n) {
  char line[2048];
  if (n >= sizeof line) n = sizeof line - 1;
  memcpy(line, text, n);
  line[n] = 0;
  return txt_largura(estilo, line);
}

// Prefer release-name punctuation, then a UTF-8 boundary. Keep each byte
// in the output, including the separator and the last part of the filename.
static inline size_t arquivo_prefixo(TxtEstilo estilo, const char *text, float width) {
  size_t total = strlen(text);
  if (total < 2048 && arquivo_largura(estilo, text, total) <= width) return total;
  size_t lo = 0, hi = total < 2048 ? total : 2048;
  while (lo + 1 < hi) {
    size_t mid = lo + (hi - lo) / 2, boundary = mid;
    while (boundary && ((unsigned char)text[boundary] & 0xC0) == 0x80) boundary--;
    if (arquivo_largura(estilo, text, boundary) <= width) lo = mid;
    else hi = mid;
  }
  while (lo && ((unsigned char)text[lo] & 0xC0) == 0x80) lo--;
  if (text[lo] == ' ') return lo;
  for (size_t j = lo; j > lo / 2; --j)
    if (strchr(" ._-/|", text[j - 1])) return j;
  return lo;
}

static inline float arquivo_bloco(TxtEstilo estilo, const char *name, int r, int g, int b,
                                   float x, float y, float width, float leading, float alpha) {
  float height = 0;
  for (const char *p = name; *p;) {
    size_t n = arquivo_prefixo(estilo, p, width);
    if (!n) {
      n = 1;
      while (((unsigned char)p[n] & 0xC0) == 0x80) n++;
    }
    if (alpha > 0) {
      char line[2048];
      memcpy(line, p, n);
      line[n] = 0;
      txt_desenhar_alpha(txt_linha(estilo, line, r, g, b, 255), x, y + height, alpha);
    }
    height += leading;
    p += n;
  }
  return height;
}

#endif
