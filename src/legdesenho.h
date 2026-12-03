#ifndef NV_LEGDESENHO_H
#define NV_LEGDESENHO_H

#include "ajustes.h"
#include "gfx.h"
#include "text.h"
#include "video.h"

typedef struct { TxtLinha cor, borda, sombra; } LegLinhaVisual;

static inline int leg_campo(const VideoLegendaEstilo *e, int campo) {
  return leg_visual_valor(e->visual, e->fundo, campo);
}
static inline int leg_borda_efeito(const VideoLegendaEstilo *e) {
  return txt_borda_enfase_largura(e->borda, leg_campo(e, LEG_VIS_LARGURA));
}
static inline int leg_sombra_efeito(const VideoLegendaEstilo *e) {
  return e->visual[LEG_VIS_SOMBRA] == LEG_SOMBRA_ON
    ? TXT_ENF_SOMBRA | (leg_campo(e, LEG_VIS_SOMBRA_TAM) << TXT_ENF_LARGURA_SHIFT) : 0;
}

static inline LegLinhaVisual leg_linha_visual(const VideoLegendaEstilo *e, TxtEstilo est,
                                              const char *texto, int r, int g, int b,
                                              float maxW, TxtFamilia fonte, int enf) {
  LegLinhaVisual l = {0};
  l.cor = txt_linha_corta_enfase(est, texto, r, g, b, 255, maxW, fonte, enf);
  if (e->borda) {
    video_legenda_componentes(ajustes_leg_borda_cor(e->corBorda, e->borda), &r, &g, &b);
    l.borda = txt_linha_corta_enfase(est, texto, r, g, b, 255, maxW, fonte, enf | leg_borda_efeito(e));
  }
  if (leg_campo(e, LEG_VIS_SOMBRA)) {
    unsigned cor = e->visual[LEG_VIS_SOMBRA] == LEG_SOMBRA_ANTIGA
      ? ajustes_leg_borda_cor(e->corBorda, 2) : 0u;
    video_legenda_componentes(cor, &r, &g, &b);
    l.sombra = txt_linha_corta_enfase(est, texto, r, g, b, 255, maxW, fonte, enf | leg_sombra_efeito(e));
  }
  return l;
}

static inline float leg_margem(const VideoLegendaEstilo *e) {
  float borda = txt_efeito_margem(leg_borda_efeito(e));
  float sombra = leg_campo(e, LEG_VIS_SOMBRA)
    ? txt_efeito_margem(leg_sombra_efeito(e)) + leg_campo(e, LEG_VIS_SOMBRA_TAM) : 0.0f;
  return borda > sombra ? borda : sombra;
}

static inline void leg_linha_desenhar(const VideoLegendaEstilo *e, LegLinhaVisual l,
                                     float x, float y, float alpha) {
  if (l.sombra.tex) {
    float d = (float)leg_campo(e, LEG_VIS_SOMBRA_TAM) - txt_efeito_margem(leg_sombra_efeito(e));
    txt_desenhar_alpha(l.sombra, x + d, y + d, alpha * leg_campo(e, LEG_VIS_SOMBRA_OP) / 100.0f);
  }
  txt_desenhar_borda(l.borda, x, y, e->borda, txt_efeito_margem(leg_borda_efeito(e)), alpha);
  txt_desenhar_alpha(l.cor, x, y, alpha);
}

static inline void leg_fundo_desenhar(const VideoLegendaEstilo *e, GfxRect caixa,
                                     float alpha, float entrada) {
  float a = e->visual[LEG_VIS_FUNDO_OP]
    ? leg_campo(e, LEG_VIS_FUNDO_OP) * .01f * entrada : e->fundo * .16f * alpha;
  if (a <= 0.0f || caixa.h <= 0.0f) return;
  int r, g, b;
  video_legenda_componentes(leg_fundo_rgb(e->visual[LEG_VIS_FUNDO_COR]), &r, &g, &b);
  float raio = e->visual[LEG_VIS_FUNDO_RAIO] ? leg_campo(e, LEG_VIS_FUNDO_RAIO) / caixa.h : .16f;
  gfx_cor(caixa, raio, r / 255.0f, g / 255.0f, b / 255.0f, a);
}

#endif
