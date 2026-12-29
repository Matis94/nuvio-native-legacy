#ifndef NV_CATALOG_FILE_CARD_H
#define NV_CATALOG_FILE_CARD_H

#include <math.h>
#include "catalogo.h"
#include "gfx.h"
#include "text.h"
#include "catalog_files.h"

static inline const char *torbox_card_filename(const CatItem *item) {
  return item->arquivoTorBox.nome[0] ? item->arquivoTorBox.nome : item->titulo;
}

static inline int torbox_card_arquivo_simples(const CatItem *item) {
  return item && torbox_file_kind(item->tipo, item->imdb) &&
         item->arquivoTorBox.midia == TORBOX_MEDIA_FILE;
}

static inline int torbox_card_sem_arte(const CatItem *item) {
  return item && torbox_file_kind(item->tipo, item->imdb) &&
         !item->poster[0] && !item->backdrop[0];
}

static inline void torbox_card_cover(GfxRect rect, float raio, const CatItem *item, float alpha) {
  const char *format = torbox_file_format(torbox_card_filename(item));
  int mp4 = !strcmp(format, "MP4");
  if (!torbox_card_arquivo_simples(item))
    gfx_cor(rect, raio, 0, 0, 0, alpha);
  float h = fminf(rect.h * .34f, rect.w * .58f), w = h * .88f;
  GfxRect file = {rect.x + (rect.w - w) * .5f, rect.y + (rect.h - h) * .5f, w, h};
  gfx_cor(file, .15f, mp4 ? .20f : .13f, mp4 ? .25f : .31f, mp4 ? .41f : .35f, alpha);
  gfx_anel(file, .15f, 2.0f, .58f, .76f, .86f, alpha * .85f);
  if (!format[0]) {
    float d = w * .46f;
    gfx_icone((GfxRect){file.x + (w - d) * .5f, file.y + (h - d) * .5f, d, d},
              "aj_film", .91f, .96f, .99f, alpha);
    return;
  }
  TxtLinha mark = txt_linha_corta(TXT_MINI, format, 233, 245, 252, 255, w - 6.0f);
  txt_desenhar_alpha(mark, file.x + (w - mark.w) * .5f, file.y + (h - mark.h) * .5f, alpha);
}

#endif
