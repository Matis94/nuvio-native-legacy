#include "legborda.h"
#include "legbordamascara.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
  static const char *const nomes[] = { LEG_BORDA_ROTULOS };
  _Static_assert(LEG_BORDA_SUAVE == 1 && LEG_BORDA_SOMBRA == 2 &&
                 LEG_BORDA_NITIDA == 3 && LEG_BORDA_GROSSA == 4, "saved border IDs");
  _Static_assert(sizeof nomes / sizeof *nomes == LEG_BORDA_N, "one label per border");
  static const int menu[] = { LEG_BORDA_NENHUMA, LEG_BORDA_SOMBRA, LEG_BORDA_SUAVE,
                              LEG_BORDA_NITIDA, LEG_BORDA_GROSSA };
  _Static_assert(sizeof menu / sizeof *menu == LEG_BORDA_N, "one position per border");
  assert(leg_borda_ordem_menu(0, 1) == 0);
  for (int pos = 0; pos < LEG_BORDA_N; pos++) {
    assert(leg_borda_ordem_menu(pos, 0) == menu[pos]);
    assert(leg_borda_ordem_menu(menu[pos], 0) == pos);
    assert(leg_borda_ordem_menu(pos + 1, 1) == menu[pos] + 1);
    assert(leg_borda_ordem_menu(menu[pos] + 1, 1) == pos + 1);
  }
  assert(leg_borda_grossa_deslocamento(24.0f) == 2.0f);
  assert(leg_borda_grossa_deslocamento(48.0f) == 2.5f);
  assert(leg_borda_grossa_deslocamento(72.0f) == 3.75f);

  const unsigned char glifo = 255;
  unsigned char mask[7][7] = {{0}};
  leg_borda_grossa_mascara(&glifo, 1, 1, 1, &mask[0][0], 7, 1, 2.0f);
  int n = 0;
  for (int y = 0; y < 7; y++) for (int x = 0; x < 7; x++) {
    if (!mask[y][x]) continue;
    assert((x == 1 || x == 3 || x == 5) && (y == 1 || y == 3 || y == 5));
    assert(mask[y][x] == 235);
    n++;
  }
  assert(n == 8 && !mask[3][3]);

  unsigned char rgba[9][9][4] = {{{0}}};
  const unsigned char fg[] = {255, 255, 255, 255};
  leg_borda_grossa_mascara(fg + 3, 1, 1, 4, &rgba[0][0][3], 9 * 4, 4, 2.75f);
  assert(rgba[4][6][3] == 59 && rgba[4][7][3] == 176);
  assert(rgba[4][1][3] == 176 && rgba[4][2][3] == 59);
  assert(rgba[4][7][0] == 0 && rgba[4][4][3] == 0);
  puts("legenda_contorno_grosso: PASS");
  return 0;
}
