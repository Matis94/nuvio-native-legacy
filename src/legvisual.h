#ifndef NV_LEGVISUAL_H
#define NV_LEGVISUAL_H

/* Stable slots for the optional subtitle appearance fields. Zero in an
 * optional numeric slot means the previous/default value. */
enum {
  LEG_VIS_LARGURA, LEG_VIS_SOMBRA, LEG_VIS_SOMBRA_OP, LEG_VIS_SOMBRA_TAM,
  LEG_VIS_FUNDO_COR, LEG_VIS_FUNDO_OP, LEG_VIS_FUNDO_RAIO, LEG_VIS_N
};
enum { LEG_SOMBRA_OFF, LEG_SOMBRA_ON, LEG_SOMBRA_ANTIGA };
#define LEG_FUNDO_CORES 5

static inline unsigned leg_fundo_rgb(int cor) {
  static const unsigned cores[LEG_FUNDO_CORES] = {
    0x000000u, 0x3a3a3au, 0xffffffu, 0xffd700u, 0x1e3a8au
  };
  return cores[cor >= 0 && cor < LEG_FUNDO_CORES ? cor : 0];
}

static inline int leg_visual_valido(int campo, int v) {
  static const int max[LEG_VIS_N] = { 5, LEG_SOMBRA_ANTIGA, 101, 8, LEG_FUNDO_CORES - 1, 101, 25 };
  return campo >= 0 && campo < LEG_VIS_N && v >= 0 && v <= max[campo];
}

static inline int leg_visual_valor(const int visual[LEG_VIS_N], int fundo, int campo) {
  int v = visual[campo];
  switch (campo) {
    case LEG_VIS_LARGURA: return v ? v : 2;
    case LEG_VIS_SOMBRA: return v != LEG_SOMBRA_OFF;
    case LEG_VIS_SOMBRA_OP: return v ? v - 1 : visual[LEG_VIS_SOMBRA] == LEG_SOMBRA_ANTIGA ? 82 : 75;
    case LEG_VIS_SOMBRA_TAM: return v ? v : visual[LEG_VIS_SOMBRA] == LEG_SOMBRA_ANTIGA ? 4 : 2;
    case LEG_VIS_FUNDO_OP: return v ? v - 1 : fundo * 25;
    case LEG_VIS_FUNDO_RAIO: return v ? v - 1 : 0;
    default: return v;
  }
}

static inline void leg_visual_definir(int visual[LEG_VIS_N], int campo, int v) {
  if (campo == LEG_VIS_SOMBRA_OP || campo == LEG_VIS_SOMBRA_TAM) {
    if (visual[LEG_VIS_SOMBRA] == LEG_SOMBRA_ANTIGA) visual[LEG_VIS_SOMBRA] = LEG_SOMBRA_ON;
  }
  if (campo == LEG_VIS_SOMBRA_OP || campo == LEG_VIS_FUNDO_OP || campo == LEG_VIS_FUNDO_RAIO) v++;
  if (leg_visual_valido(campo, v)) visual[campo] = v;
}

static inline int leg_borda_indice(int borda) { return borda == 3 ? 2 : borda == 1; }
static inline int leg_borda_do_indice(int v) { return v == 2 ? 3 : v == 1; }

#endif
