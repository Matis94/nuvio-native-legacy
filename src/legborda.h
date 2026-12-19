#ifndef NV_LEGBORDA_H
#define NV_LEGBORDA_H

/* Stable subtitle border IDs used by saved settings. */
enum { LEG_BORDA_NENHUMA, LEG_BORDA_SUAVE, LEG_BORDA_SOMBRA,
       LEG_BORDA_NITIDA, LEG_BORDA_GROSSA, LEG_BORDA_NUVIO, LEG_BORDA_N };

// Visible extension beyond the glyph in 1080p layout units. Media3 uses
// a 2 dp centered stroke, measured at 160 dpi in the Android TV reference.
#define LEG_BORDA_NUVIO_RAIO 1.0f

#define LEG_BORDA_ROTULOS \
  "Nenhuma", "Contorno (suave)", "Sombra", "Contorno (nítido)", "Contorno (grosso)", "Contorno (Nuvio)"

#endif
