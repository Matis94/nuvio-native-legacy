#ifndef NV_LEGBORDA_H
#define NV_LEGBORDA_H

/* Stable subtitle border IDs used by saved settings. */
enum { LEG_BORDA_NENHUMA, LEG_BORDA_SUAVE, LEG_BORDA_SOMBRA,
       LEG_BORDA_NITIDA, LEG_BORDA_GROSSA, LEG_BORDA_N };

/* Convert between saved IDs and menu positions in either direction.
 * The secondary subtitle reserves position zero for the inherited style. */
static inline int leg_borda_ordem_menu(int valor, int inicio) {
  if (valor == inicio + LEG_BORDA_SUAVE) return inicio + LEG_BORDA_SOMBRA;
  if (valor == inicio + LEG_BORDA_SOMBRA) return inicio + LEG_BORDA_SUAVE;
  return valor;
}

#define LEG_BORDA_ROTULOS \
  "Nenhuma", "Contorno (suave)", "Sombra", "Contorno (nítido)", "Contorno (grosso)"

#endif
