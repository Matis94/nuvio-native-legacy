#include <SDL2/SDL.h>
#include <assert.h>
#include <stdio.h>
#include "layout.h"
static int shortcut,visible,writes,traces,save_ok=1;
int ajustes_playback_hud(void) { return visible; }
void video_fel_trace_scene(void) { traces++; }
int ajustes_playback_hud_green(void) { return shortcut; }
int ajustes_playback_hud_alternar(void) {
  writes++;if(!save_ok)return 0;visible=!visible;return 1;
}
#include "playback-hud-controls.c"
int main(void) {
  SDL_Event e={0};e.type=SDL_KEYDOWN;e.key.keysym.scancode=NV_SCANCODE_GREEN;
  assert(!playbackHudTecla(&e) && !visible && !writes);
  shortcut=1;assert(playbackHudTecla(&e) && visible && writes==1 && traces==1);
  assert(playbackHudTecla(&e) && !visible && writes==2 && traces==1);
  e.key.repeat=1;assert(!playbackHudTecla(&e) && writes==2);
  e.key.repeat=0;e.type=SDL_KEYUP;assert(!playbackHudTecla(&e));
  e.type=SDL_KEYDOWN;e.key.keysym.scancode=0;e.key.keysym.sym=SDLK_F2;
  assert(playbackHudTecla(&e) && visible);
  shortcut=0;assert(!playbackHudTecla(&e) && visible);
  shortcut=1;save_ok=0;assert(playbackHudTecla(&e) && visible);
  puts("PASS Playback HUD controls: shortcut off by default, optional green/F2, no repeat, independent visibility, save failure");
}
