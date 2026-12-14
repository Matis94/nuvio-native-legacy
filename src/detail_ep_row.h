#ifndef NV_DETAIL_EP_ROW_H
#define NV_DETAIL_EP_ROW_H
#include "episodeview.h"
#include "anim.h"
#include <math.h>
#include <string.h>

// The catalog owns the episode data. This index contains only positions in
// its current list, never copies of metadata, images or playback identities.
typedef struct {
  int item, tab, season, filtered, mapped, tv, anime, count;
  unsigned revision, items, serial;
  uint16_t absolute[CAT_EP_MAX];
} DetailEpRow;

static inline int detail_ep_row_current(const DetailEpRow *r, int item, int tab,
                                         unsigned revision, unsigned items, int tv, int anime) {
  return r->item == item && r->tab == tab && r->revision == revision &&
         r->items == items && r->tv == tv && r->anime == anime;
}

// Rebuild once per content revision or change of presentation season. Item
// revisions can change without episode data changing (e.g. watch progress).
// Do not rescan on those writes unless the selected season itself changed.
static inline int detail_ep_row_build(DetailEpRow *r, int item, int tab, int season,
                                       int filtered, int mapped, unsigned revision,
                                       unsigned items, int tv, int anime) {
  int changed = r->item != item || r->season != season ||
                r->filtered != filtered || r->mapped != mapped;
  int rebuild = changed || r->revision != revision || r->tv != tv || r->anime != anime;
  r->item = item; r->tab = tab; r->season = season; r->filtered = filtered;
  r->mapped = mapped; r->revision = revision; r->items = items; r->tv = tv; r->anime = anime;
  if (!rebuild) return 0;
  r->count = 0; r->serial++;
  int n = cat_n_episodios(item);
  if (n > CAT_EP_MAX) n = CAT_EP_MAX;
  for (int i = 0; i < n; i++) {
    if (filtered) {
      const CatEp *e = cat_episodio(item, i);
      if (!e || epview_t(e) != season) continue;
    }
    r->absolute[r->count++] = (uint16_t)i;
  }
  return changed;
}

// Focus updates are limited to the current card and cards still fading out.
// Storage for long seasons is small, and settled offscreen cards cost nothing.
typedef struct {
  float value[CAT_EP_MAX];
  uint16_t active[CAT_EP_MAX];
  int count;
} DetailEpFocus;

static inline void detail_ep_focus_reset(DetailEpFocus *f) {
  memset(f, 0, sizeof *f);
}

static inline void detail_ep_focus_tick(DetailEpFocus *f, int target, int n,
                                         float dt, float in, float out) {
  if (n > CAT_EP_MAX) n = CAT_EP_MAX;
  if (target < 0 || target >= n) target = -1;
  int found = 0;
  for (int i = 0; i < f->count;) {
    int c = f->active[i], selected = c == target;
    if (selected) found = 1;
    float v = c < n ? anim_mola(f->value[c], selected ? 1.0f : 0.0f,
                                dt, selected ? in : out) : 0.0f;
    if (!selected && v < .001f) {
      f->value[c] = 0.0f;
      f->active[i] = f->active[--f->count];
    } else {
      f->value[c] = v;
      i++;
    }
  }
  if (target >= 0 && !found) {
    f->value[target] = anim_mola(f->value[target], 1.0f, dt, in);
    f->active[f->count++] = (uint16_t)target;
  }
}

typedef struct { int first, end; } DetailEpWindow;
static inline int detail_ep_bound(float x, int n) {
  return x <= 0 ? 0 : x >= n ? n : (int)x;
}

// Calculate the viewport interval directly; a conservative extra column
// handles floating-point boundaries. The renderer still clips exact bounds.
// Complexity depends on screen width, not on the number of episodes.
static inline DetailEpWindow detail_ep_window(int n, float origin, float scroll,
                                               float step, float width, float viewport,
                                               float margin) {
  if (n <= 0 || step <= 0 || !isfinite(scroll) || !isfinite(step))
    return (DetailEpWindow){0, 0};
  int first = detail_ep_bound(floorf((scroll - origin - width - margin) / step), n);
  int end = detail_ep_bound(ceilf((scroll - origin + viewport + margin) / step) + 1, n);
  if (end < first) end = first;
  return (DetailEpWindow){first, end};
}

typedef struct {
  int item, agendaT, agendaE, known, total, watched, future;
  unsigned rowSerial, watchedRevision;
} DetailEpSummary;

static inline int detail_ep_summary_current(const DetailEpSummary *s, const DetailEpRow *r,
                                             unsigned watched, int agT, int agE, int known) {
  return s->item == r->item && s->rowSerial == r->serial && s->watchedRevision == watched &&
         s->agendaT == agT && s->agendaE == agE && s->known == known;
}
static inline void detail_ep_summary_begin(DetailEpSummary *s, const DetailEpRow *r,
                                            unsigned watched, int agT, int agE, int known) {
  *s = (DetailEpSummary){.item=r->item, .rowSerial=r->serial, .watchedRevision=watched,
                         .agendaT=agT, .agendaE=agE, .known=known};
}
#endif
