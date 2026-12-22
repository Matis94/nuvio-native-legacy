#ifndef NV_LEGBORDA_H
#define NV_LEGBORDA_H

/* Stable subtitle border IDs used by saved settings. */
enum { LEG_BORDA_NENHUMA, LEG_BORDA_SUAVE, LEG_BORDA_SOMBRA,
       LEG_BORDA_NITIDA, LEG_BORDA_GROSSA, LEG_BORDA_NUVIO, LEG_BORDA_N };

// Visible extension beyond the glyph in 1080p layout units.
#define LEG_BORDA_NUVIO_RAIO 1.5f

#define LEG_BORDA_ROTULOS \
  "Nenhuma", "Contorno (suave)", "Sombra", "Contorno (nítido)", "Contorno (grosso)", "Contorno (Nuvio)"

#endif
