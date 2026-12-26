/* Live TV programme guide (screens/livelist.h). What is on comes from the playlist's XMLTV guide, or, for an addon's channel,
   from its details' videos (startTime / endTime) once the board has asked for them; a channel with neither shows its
   name alone. Nothing here allocates: the programmes of the channels in view are kept in a small table, made again
   when the minute, the guide or the details change. */
#include "screens/livelist.h"
#include "screens/title_actions.h"
#include "core/a11y.h"
#include "screens/board.h"
#include "screens/player.h"
#include "core/app.h"
#include "core/clockfmt.h"
#include "core/hit.h"
#include "core/i18n.h"
#include "core/iptv.h"
#include "core/iptv_lists.h"
#include "core/json.h"
#include "core/keys.h"
#include "core/reltime.h"
#include "core/stremio.h"
#include "ui/gfx.h"
#include "ui/img.h"
#include "ui/icon.h"
#include "ui/sound.h"
#include "ui/text.h"
#include "ui/widgets.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
#ifndef SB_WINDOWED
#define SB_WINDOWED 0 /* target.h: 1 on a desktop window */
#endif

#define TOP 136.0f /* under the tab bar */
#define FOOT 48.0f
#define CAT_X 48.0f
#define G_CH_W 404.0f
#define G_HEAD 136.0f
#define G_SPAN (150 * 60) /* two and a half hours across */
#define G_STEP (30 * 60)
#define NCAT 64 /* (the board's rows) */

/* ---- what is on ---- */
#define NSHOW 10
#define NCACHE 40
typedef struct {
  time_t start, stop;
  char title[88];
} Show;
typedef struct {
  char id[64];
  unsigned stamp, use;
  int n;
  Show s[NSHOW];
} Shows;
static Shows cache[NCACHE];
static unsigned useClock;
static unsigned stamp_of(const Item *it, time_t now) {
  unsigned m = (unsigned)(now / 60) * 2654435761u;
  return iptv_is_id(it->id) ? m ^ iptv_generation() : m ^ (sb_meta_version() * 40503u + 1);
}
static void put_show(Shows *e, const char *title, time_t start, time_t stop) {
  int at = e->n;
  while (at > 0 && e->s[at - 1].start > start)
    at--;
  if (at >= NSHOW)
    return;
  if (e->n == NSHOW)
    e->n--; /* (the latest goes) */
  memmove(&e->s[at + 1], &e->s[at], (size_t)(e->n - at) * sizeof *e->s);
  e->s[at].start = start;
  e->s[at].stop = stop;
  snprintf(e->s[at].title, sizeof e->s[at].title, "%s", title);
  e->n++;
}
static void fill_shows(Shows *e, const Item *it, time_t now) {
  e->n = 0;
  if (iptv_is_id(it->id)) {
    IptvShow g[NSHOW];
    int n = iptv_channel_shows(it->id, now, g, NSHOW);
    for (int i = 0; i < n; i++)
      put_show(e, g[i].title, g[i].start, g[i].stop);
    return;
  }
  const cJSON *v, *m = sb_meta_cached(it->type, it->id);
  cJSON_ArrayForEach(v, js_arr(m, "videos")) {
    const char *t = js_str(v, "title", js_str(v, "name", ""));
    time_t a, b;
    if (*t && sb_parse_release(js_str(v, "startTime", ""), &a) && sb_parse_release(js_str(v, "endTime", ""), &b) &&
        b > a && b > now)
      put_show(e, t, a, b);
  }
}
static const Shows *shows_of(const Item *it, time_t now) {
  Shows *e = NULL, *old = &cache[0];
  for (int i = 0; i < NCACHE && !e; i++)
    if (!strcmp(cache[i].id, it->id))
      e = &cache[i];
    else if (cache[i].use < old->use)
      old = &cache[i];
  unsigned st = stamp_of(it, now);
  if (!e) {
    e = old;
    snprintf(e->id, sizeof e->id, "%s", it->id);
    e->stamp = ~st;
  }
  e->use = ++useClock;
  if (e->stamp != st) {
    e->stamp = st;
    fill_shows(e, it, now);
  }
  return e;
}
static void hhmm(time_t t, char *out, size_t cap) {
  struct tm tm;
  if (!localtime_r(&t, &tm))
    snprintf(out, cap, "--:--");
  else
    clock_hm(out, cap, tm.tm_hour, tm.tm_min);
}

/* ---- the state ---- */
static struct {
  int pane; /* 0 categories, 1 Home rows, 2 guide, 3 channel details */
  int filter, chip, action, previous, dirty;
  Tween detail, chips, reveal;
  TitleAction actions[2];
  FPill button, category;
  Nudge nudge;
  int lastCol;
  char source[192];
  unsigned sourceGen;
  int row; /* the category the list was laid out for (a new one: its list starts in place) */
  Tween chTop, guideK;
  int show; /* the guide: the focused show of the focused channel */
  time_t start; /* when that show starts: a channel's shows are listed anew every minute, without the ones over */
  time_t at, from; /* the guide: the time the focus keeps going up and down; the start of the hours shown */
} L = { .pane = 1, .row = -1, .filter = -1 };
static float chH = 116; /* a category's and a channel's row: their lines of text, taller at a larger size */
static float line_h(int px, float least) {
  float h = text_line_height(px);
  return h > least ? h : least;
}
#define CH_LINE2 (10 + line_h(29, 38)) /* what is on, under the channel's name */
#define CH_LINE3 (CH_LINE2 + line_h(24, 32)) /* and what comes next */
static int cats[NCAT], ncat, mirrored; /* mirrored: right to left, while the page draws (app_rtl answers 0 then) */
static void cats_make(void) {
  LiveRow r;
  chH = CH_LINE3 + line_h(21, 28) + 8;
  ncat = 0;
  for (int i = 0, n = board_live_rows(); i < n && ncat < NCAT; i++)
    if (board_live_row(i, &r))
      cats[ncat++] = i;
}
static int cat_pos(int row) {
  for (int i = 0; i < ncat; i++)
    if (cats[i] == row)
      return i;
  return -1;
}
static float list_top(void) {
  return L.pane == 2 ? TOP + G_HEAD : TOP;
}
static int rows_fit(float top, float h) {
  int n = (int)((SB_H - FOOT - top) / h);
  return n < 1 ? 1 : n;
}
/* the first row in view for the focus: it stays a row away from either edge (none from a pointer: what is pointed at
   does not slide away) */
static float scroll_for(float top, int focus, int n, int fit) {
  int m = app_ptr_hold() ? 0 : 1;
  if (m * 2 >= fit)
    m = 0;
  if (focus < top + m)
    top = (float)(focus - m);
  if (focus > top + fit - 1 - m)
    top = (float)(focus - fit + 1 + m);
  if (top > n - fit)
    top = (float)(n - fit);
  return top < 0 ? 0 : top;
}
static void glide(Tween *t, float to, int now) {
  if (now)
    tween_set(t, to);
  else if (t->to != to)
    tween_to(t, to, 0.18f, EASE_ROW);
}
/* a "tv" item plays itself; a "channel" does once its details are here and list no videos of its own (as is_series in
   detail.c) */
static int plays_itself(const Item *it) {
  if (!strcmp(it->type, "tv"))
    return 1;
  const cJSON *v, *m = sb_is_channel(it) ? sb_meta_cached(it->type, it->id) : NULL;
  if (!m)
    return 0;
  const char *dv = js_str(js_obj(m, "behaviorHints"), "defaultVideoId", NULL);
  if (dv)
    return sb_live_play(it->type, it->id, dv);
  cJSON_ArrayForEach(v, js_arr(m, "videos")) {
    const char *id = js_str(v, "id", "");
    if (*id && strcmp(id, it->id))
      return 0;
  }
  return 1;
}
void livelist_open(const Item *it) {
  if (!it || !it->id[0])
    return;
  if (plays_itself(it))
    player_choose_best(it->type, it->id, it->id); /* its best source, as Channel + / - does */
  else
    app_open_item(it);
}
int livelist_active(void) {
  return L.pane != 1;
}
int livelist_visible(void) {
  return L.pane >= 2 || L.guideK.v > .001f || L.detail.v > .001f;
}

/* ---- the guide's focus ---- */
static time_t guide_base(time_t now) {
  return now - now % G_STEP;
}
static int show_at(const Shows *e, time_t t) {
  for (int i = 0; i < e->n; i++)
    if (e->s[i].stop > t)
      return i;
  return e->n ? e->n - 1 : 0;
}
static void show_set(const Shows *e, int i) {
  L.show = i;
  L.start = i < e->n ? e->s[i].start : 0;
}
static void guide_follow(const Shows *e, time_t now) {
  if (!e->n)
    return;
  const Show *s = &e->s[L.show < e->n ? L.show : e->n - 1];
  time_t base = guide_base(now);
  if (s->start >= L.from + G_SPAN - G_STEP)
    L.from = s->start - s->start % G_STEP - G_STEP;
  else if (s->start < L.from)
    L.from = s->start - s->start % G_STEP;
  if (L.from < base)
    L.from = base;
}
void livelist_guide(const Item *it) {
  time_t now = time(NULL);
  if (!it)
    return;
  cats_make();
  L.previous = L.pane;
  L.pane = 2;
  L.at = now;
  L.from = guide_base(now);
  L.show = 0;
  const Shows *e = shows_of(it, now);
  show_set(e, show_at(e, now));
  tween_to(&L.guideK, 1, 0.22f, EASE_CSS_EASE);
}
static void guide_close(void) {
  L.pane = L.previous == 3 ? 3 : 1;
  tween_to(&L.guideK, 0, 0.18f, EASE_CSS_EASE);
}

/* ---- keys ---- */
static int focus_row(LiveRow *r, int *row, int *col) {
  board_live_focus(row, col);
  return cat_pos(*row) >= 0 && board_live_row(*row, r);
}

void livelist_reset(void) {
  memset(&L, 0, sizeof L);
  L.filter = L.row = -1;
  L.pane = 1;
  tween_set(&L.reveal, 1);
}
int livelist_included(int row) {
  return L.filter < 0 || row == L.filter;
}
int livelist_categories(void) {
  cats_make();
  L.chip = cat_pos(L.filter) + 1;
  L.pane = 0;
  return 1;
}
int livelist_details(void) {
  L.pane = 3;
  L.action = 0;
  memset(L.actions, 0, sizeof L.actions);
  memset(&L.nudge, 0, sizeof L.nudge);
  L.button = (FPill){0};
  qt_set(&L.actions[1].x, ACTION_SIZE + ACTION_GAP);
  tween_to(&L.detail, 1, .22f, EASE_WEB);
  return 1;
}
static void select_category(int row, int unused) {
  (void)unused;
  if (!ncat)
    return;
  topnav_leave();
  L.pane = 1;
  L.filter = row;
  board_live_go(row < 0 ? cats[0] : row, -1);
}
static void detail_back(int a, int b) {
  (void)a;
  (void)b;
  L.pane = 1;
  tween_to(&L.detail, 0, .16f, EASE_WEB);
  if (L.dirty) {
    L.dirty = 0;
    app_refresh_boards();
  }
}
static void detail_action(int action, int unused) {
  (void)unused;
  LiveRow r;
  int row, col;
  if (!focus_row(&r, &row, &col) || col < 0 || col >= r.n)
    return;
  const Item *it = &r.items[col];
  if (action < 2) {
    L.action = action;
    if (!app_motion_reduced())
      fpill_press(&L.button);
  }
  if (action == 0)
    livelist_open(it);
  else if (action == 1) {
    Item copy = *it;
    sound_play(SND_TOGGLE);
    L.dirty = 1;
    lib_toggle(&copy);
  } else
    livelist_guide(it);
}
static int page_key(int k, const Item *it) {
  if (L.pane == 0) {
    if (k == K_UP || k == K_BACK) {
      L.pane = 1;
      if (k == K_UP)
        topnav_focus();
    } else if (k == K_DOWN || k == K_OK)
      select_category(L.chip && L.chip <= ncat ? cats[L.chip - 1] : -1, 0);
    else if (k == K_RIGHT && L.chip < ncat)
      L.chip++;
    else if (k == K_LEFT && L.chip > 0)
      L.chip--;
    return 1;
  }
  if (k == K_OK)
    detail_action(L.action, 0);
  else if (k == K_PLAY || k == K_PLAYPAUSE)
    livelist_open(it);
  else if (k == K_BACK || k == K_UP || (k == K_LEFT && !L.action))
    detail_back(0, 0);
  else if (k == K_BLUE || k == K_DOWN)
    livelist_guide(it);
  else if (k == K_LEFT || k == K_RIGHT) {
    if (L.action == (k == K_RIGHT) && !app_motion_reduced())
      nudge_start(&L.nudge, k);
    L.action = k == K_RIGHT;
  }
  return 1;
}

int livelist_key(int k) {
  cats_make();
  if (app_rtl() && (k == K_LEFT || k == K_RIGHT))
    k = k == K_LEFT ? K_RIGHT : K_LEFT; /* (the page is mirrored) */
  LiveRow r;
  int row, col, has = focus_row(&r, &row, &col), n = has ? r.n : 0;
  const Item *it = col < n ? &r.items[col] : NULL;
  time_t now = time(NULL);
  if (L.pane == 0 || L.pane == 3)
    return page_key(k, it);
  if (k == K_CH_UP || k == K_CH_DOWN) { /* the next or previous channel, as the player switches */
    if (!n)
      return 0;
    board_live_go(row, ((col + (k == K_CH_UP ? 1 : -1)) % n + n) % n);
    return 1;
  }
  if (k == K_PLAY || k == K_PLAYPAUSE) {
    livelist_open(it);
    return 1;
  }
  /* the guide */
  if (k == K_BACK || k == K_BLUE) {
    guide_close();
    return 1;
  }
  if (k == K_OK) {
    livelist_open(it);
    return 1;
  }
  if (k == K_UP || k == K_DOWN) {
    int to = col + (k == K_UP ? -1 : 1);
    if (to < 0) {
      if (!app_key_held())
        topnav_focus();
      return 1;
    }
    if (to >= n)
      return 1;
    board_live_go(row, to);
    const Shows *t = shows_of(&r.items[to], now);
    show_set(t, show_at(t, L.at > now ? L.at : now));
    sound_focus();
    return 1;
  }
  const Shows *e = it ? shows_of(it, now) : NULL;
  if (k == K_LEFT) {
    if (e && L.show > 0 && L.show < e->n && e->s[L.show - 1].stop > now)
      show_set(e, L.show - 1);
    else {
      guide_close();
      sound_focus();
      return 1;
    }
  } else if (k == K_RIGHT) {
    if (!e || L.show + 1 >= e->n)
      return 1;
    show_set(e, L.show + 1);
  } else
    return 1;
  L.at = e->s[L.show].start > now ? e->s[L.show].start : now;
  guide_follow(e, now);
  sound_focus();
  return 1;
}

/* ---- the pointer ---- */
static void show_focus(int col, int show) {
  int row, c;
  board_live_focus(&row, &c);
  topnav_leave();
  board_live_go(row, col);
  L.show = show;
  LiveRow r;
  if (board_live_row(row, &r) && col < r.n) {
    time_t now = time(NULL);
    const Shows *e = shows_of(&r.items[col], now);
    show_set(e, show);
    if (show < e->n)
      L.at = e->s[show].start > now ? e->s[show].start : now;
  }
}
static void watch_click(int a, int b) {
  (void)a;
  (void)b;
  LiveRow r;
  int row, col;
  if (focus_row(&r, &row, &col) && col < r.n)
    livelist_open(&r.items[col]);
}
static void back_click(int a, int b) {
  (void)a;
  (void)b;
  guide_close();
}

/* ---- drawing ---- */
static void logo_draw(const Item *it, float x, float y, float w, float h, float rad) {
  const char *u = it->logo[0] ? it->logo : it->poster;
  float asp = 0;
  GLuint t = *u ? img_get(u, (int)w, (int)h, &asp) : 0;
  if (!t || asp <= 0) {
    ph_surface(x, y, w, h, rad);
    if (!*u || img_failed(u))
      text_draw(it->name, x + w / 2, y + (h - text_line_height(20)) / 2, 20, 700, WHITE_A(190), 0, w - 12,
                ALIGN_CENTER); /* (no logo: its name on the plate) */
    return;
  }
  float k = gfx_tex_fade(t), m = (w < h ? w : h) * 0.11f, aw = w - 2 * m, ah = h - 2 * m, dw = aw, dh = aw / asp;
  if (dh > ah) {
    dh = ah;
    dw = ah * asp;
  }
  if (k < 1)
    ph_surface(x, y, w, h, rad);
  gfx_rrect(x, y, w, h, rad, RGBA(94, 99, 114, (int)(255 * k)));
  gfx_image(t, x + (w - dw) / 2, y + (h - dh) / 2, dw, dh, 0, WHITE_A((int)(255 * k)), 0, 0, 1, 1);
}
static const Show *on_now(const Shows *e, time_t now) {
  return e->n && e->s[0].start <= now ? &e->s[0] : NULL;
}
/* a key and what it does at the details' foot; a computer's window has a button to click instead */
static float hint(float x, float y, int key, const char *label, HitFn act) {
#if SB_WINDOWED
  (void)key;
  float w = text_width(label, 22, 600, 0) + 40, h = 44;
  gfx_rrect(x, y - h / 2, w, h, h / 2, WHITE_A(app_ptr_over(x, y - h / 2, w, h) ? 60 : 30));
  text_draw(label, x + w / 2, y - text_line_height(22) / 2.0f, 22, 600, WHITE_A(220), 0, w, ALIGN_CENTER);
  if (act)
    hit_act(x, y - h / 2, w, h, act, 0, 0);
  return w;
#else
  (void)act;
  return key_hint(x, y, key, label, WHITE_A(200), 0);
#endif
}
static void title_parts(const char *t, char *name, size_t ncap, const char **from) {
  const char *dot = strstr(t, " \xc2\xb7 ");
  size_t n = dot ? (size_t)(dot - t) : strlen(t);
  snprintf(name, ncap, "%.*s", (int)n, t);
  *from = dot ? dot + 4 : "";
}
static void progress_bar(float x, float y, float w, float h, const Show *s, time_t now, uint32_t track, uint32_t fill) {
  float k = (float)(now - s->start) / (float)(s->stop - s->start);
  k = k < 0 ? 0 : k > 1 ? 1 : k;
  gfx_rrect(x, y, w, h, h / 2, track);
  if (k > 0)
    gfx_rrect(x, y, w * k < h ? h : w * k, h, h / 2, fill);
}
static uint32_t tint(const Item *it) {
  Palette p;
  const char *url = *it->logo ? it->logo : it->poster;
  if (img_palette(url, 400, 240, 1, &p) == 1) {
    Swatch sw = p.vibrant.ok ? p.vibrant : p.light;
    if (sw.ok && sw.s > .15f)
      return hsl2rgb(sw.h, .58f, .31f);
  }
  return RGB(84,84,94);
}
static void art(const Item *it, float x, float y, float w, float h, int left, float opacity) {
  const char *url = it->logo[0] ? it->logo : it->poster;
  float ratio = 0;
  GLuint tex = *url ? img_get(url, 400, 240, &ratio) : 0;
  if (!tex || ratio <= 0) {
    if (!left && w < 300 && h > 112 && (!*url || img_failed(url)))
      text_draw(it->name, x+w/2, y+h/2-16, 26, 800, WHITE_A((int)(180*opacity)), 0, w, ALIGN_CENTER);
    return;
  }
  float dw = w, dh = w/ratio;
  if (dh > h)
    dw = h*ratio, dh = h;
  gfx_image(tex, left ? x : x+(w-dw)/2, y+(h-dh)/2, dw, dh, 0,
            WHITE_A((int)(255*opacity*gfx_tex_fade(tex))), 0, 0, 1, 1);
}
static void plate(const Item *it, float x, float y, float size) {
  gfx_rrect_v(x, y, size, size, 14, RGB(39,39,44), RGB(17,17,20));
  gfx_glow_round(x-size*.48f, y-size*.58f, size*1.96f, size*1.74f,
                 col_alpha(tint(it), .82f), x, y, size, size, 14);
}
void livelist_tile(const Item *it, float x, float y) {
  time_t now = time(NULL);
  const Show *s = on_now(shows_of(it, now), now);
  plate(it, x, y, LIVE_TILE);
  gfx_rect(x, y+150, 236, 65, BLACK_A(42));
  gfx_rrect_v(x, y+201, 236, 35, 14, BLACK_A(0), BLACK_A(48));
  art(it, x+26, y+16, 184, 118, 0, 1);
  if (lib_has(it->id))
    icon_draw("g_star", x+207, y+10, 17, WHITE_A(170));
  text_draw(it->name, x+12, y+(s ? 155 : 166), 21, 700, WHITE_A(250), 0, 212, ALIGN_LEFT);
  if (s) {
    text_draw(s->title, x+12, y+182, 18, 450, WHITE_A(204), 0, 212, ALIGN_LEFT);
    progress_bar(x+12, y+215, 212, 4, s, now, WHITE_A(40), WHITE_A(226));
  }
}
static void categories(void) {
  float y = LIVE_TOP-33;
  text_draw(T("Categories"), 48, y-text_line_height(23)/2, 23, 600, WHITE_A(234), 0, 280, ALIGN_LEFT);
  float left = 70+text_width(T("Categories"), 23, 600, 0);
  float x = left, end = SB_W-48;
  int focused = L.pane == 0 && !topNav.active;
  if (L.chip > ncat)
    L.chip = ncat;
  int selected = focused ? L.chip : cat_pos(L.filter)+1;
  int instant = app_motion_reduced();
  float xs[NCAT+1], ws[NCAT+1];
  char names[NCAT+1][128];
  for (int i = 0; i <= ncat; i++) {
    LiveRow r;
    const char *from;
    const char *title = i && board_live_row(cats[i-1], &r) ? T(r.title) : T("All");
    title_parts(title, names[i], sizeof names[i], &from);
    xs[i] = x;
    ws[i] = fminf(text_width(names[i], 21, 550, 0)+48, 320);
    x += ws[i]+12;
  }
  float to = L.chips.to;
  if (xs[selected]-to < left)
    to = xs[selected]-left;
  if (xs[selected]+ws[selected]-to > end)
    to = xs[selected]+ws[selected]-end;
  tween_to(&L.chips, to, instant ? 0 : .18f, EASE_ROW);
  if (focused) {
    fpill_to(&L.category, xs[selected], y-22, ws[selected], 44, instant ? 0 : GLIDE_DUR);
    a11y_focus(names[selected]);
  } else
    fpill_hide(&L.category);
  /* Like the seasons on a title page, the highlight travels in row coordinates. */
  gfx_clip_push(left-10, y-32, end-left+20, 64);
  gfx_offset_push(-L.chips.v, 0);
  for (int i = 0; i <= ncat; i++) {
    if (xs[i]+ws[i] <= left+L.chips.v || xs[i] >= end+L.chips.v)
      continue;
    int row = i ? cats[i-1] : -1;
    uint32_t base = row == L.filter ? (focused ? acc_a(.38f) : WHITE_A(240)) : WHITE_A(23);
    gfx_rrect(xs[i], y-22, ws[i], 44, 22, base);
    hit_act(xs[i], y-22, ws[i], 44, select_category, row, 0);
  }
  fpill_draw(&L.category, -1, .96f);
  fpill_halo(&L.category, -1, .96f, acc_a(.34f));
  for (int i = 0; i <= ncat; i++) {
    if (xs[i]+ws[i] <= left+L.chips.v || xs[i] >= end+L.chips.v)
      continue;
    uint32_t ink = i != selected ? WHITE_A(240) : focused ? ACC_FG : BLACK_A(228);
    text_draw(names[i], xs[i]+ws[i]/2, y-text_line_height(21)/2, 21, 550, ink, 0, ws[i]-24, ALIGN_CENTER);
  }
  gfx_offset_pop();
  gfx_clip_pop();
}
static void schedule(const Shows *e, const Show *s, time_t now) {
  char a[20], b[20], line[128];
  hhmm(now, a, sizeof a);
  snprintf(line, sizeof line, "%s · %s", T("Today"), a);
  text_draw(T("Programme guide"), 48, 630, 32, 700, WHITE_A(250), 0, 960, ALIGN_LEFT);
  text_draw(line, SB_W-48, 637, 22, 450, WHITE_A(176), 0, 680, ALIGN_RIGHT);
  if (!e->n)
    text_draw(T("No guide for this channel"), 48, 720, 26, 500, WHITE_A(170), 0, 1200, ALIGN_LEFT);
  float w = (SB_W-152)/3;
  for (int i = 0; i < e->n && i < 3; i++) {
    const Show *p = &e->s[i];
    float x = 48+i*(w+28);
    int on = p == s, next = i == !!s;
    hhmm(p->start, a, sizeof a);
    hhmm(p->stop, b, sizeof b);
    snprintf(line, sizeof line, "%s – %s", a, b);
    const char *tag = on ? T("On now") : next ? T("Up next") : T("Later");
    float tw = text_width(tag, 19, 600, 0)+28;
    gfx_rrect_v(x, 696, w, 300, 14, RGB(35,35,39), RGB(26,26,29));
    if (on)
      gfx_ring(x, 696, w, 300, 14, 1.5f, WHITE_A(45));
    gfx_rrect(x+26, 722, tw, 36, 18, on ? RGB(222,57,75) : WHITE_A(22));
    text_draw(tag, x+26+tw/2, 740-text_line_height(19)/2, 19, 600, WHITE_A(240), 0, tw, ALIGN_CENTER);
    text_draw(line, x+40+tw, 740-text_line_height(21)/2, 21, 550, WHITE_A(202), 0, w-60-tw, ALIGN_LEFT);
    text_draw_wrapped(p->title, x+26, 772, w-52, 2, 32, 700, WHITE_A(248), 0, ALIGN_LEFT, 41);
    float caption = text_width(p->title, 32, 700, 0) > w-52 ? 862 : 824;
    text_draw(on ? T("Currently airing on this channel.") : next ? T("Next scheduled programme.") : T("Upcoming on this channel."),
              x+26, caption, 23, 450, WHITE_A(185), 0, w-52, ALIGN_LEFT);
    if (on)
      progress_bar(x+26, 965, w-52, 6, p, now, WHITE_A(42), WHITE_A(230));
    else
      text_draw(T1("Starts at {time}", "time", a), x+26, 941, 21, 450, WHITE_A(172), 0, w-52, ALIGN_LEFT);
    hit_act(x, 696, w, 300, detail_action, 2, 0);
  }
}
static const char *action_label(int i, int saved) {
  return !i ? T("Watch live") : saved ? T("Remove from favourites") : T("Add to favourites");
}
static void action_focus(int i, int unused) {
  (void)unused;
  if (L.pane == 3) {
    topnav_leave();
    L.action = i;
  }
}
static void channel_actions_tick(const Item *it, float dt) {
  int saved = lib_has(it->id), instant = app_motion_reduced();
  double now = app_now();
  float x = 0;
  fpill_tick(&L.button, dt);
  nudge_tick(&L.nudge, dt);
  for (int i = 0; i < 2; i++) {
    float width = text_width(action_label(i, saved), 26, 600, 0);
    x = action_tick(&L.actions[i], &L.button, x, width, L.action == i, now, dt, instant);
  }
}
static void channel_actions(const Item *it) {
  int saved = lib_has(it->id);
  float nx = nudge_x(&L.nudge);
  gfx_offset_push(48, 488);
  gfx_offset_push(nx, 0);
  fpill_draw(&L.button, -1, .96f);
  gfx_offset_pop();
  for (int i = 0; i < 2; i++) {
    const TitleAction *b = &L.actions[i];
    const char *label = action_label(i, saved);
    float w = b->f ? action_width(text_width(label, 26, 600, 0)) : ACTION_SIZE;
    if (L.pane == 3)
      hit_add(b->x.v, 0, w, ACTION_SIZE, action_focus, detail_action, i, 0);
    uint32_t base = !i ? acc_a(.55f) : saved ? acc_a(.40f) : WHITE_A(46);
    action_draw(b, b->x.v + (b->f ? nx : 0), 0, 0, base, i ? "g_star" : "play", label, 1);
  }
  if (L.pane == 3 && !topNav.active)
    a11y_focus(action_label(L.action, saved));
  gfx_offset_pop();
}
static void details(const Item *it, const Shows *e, const Show *s) {
  icon_draw("k_left", 46, 116, 24, WHITE_A(220));
  text_draw(T("Back"), 84, 112, 22, 500, WHITE_A(220), 0, 420, ALIGN_LEFT);
  hit_act(40, 104, 300, 50, detail_back, 0, 0);
  float px = SB_W-378;
  gfx_shadow(px, 150, 330, 330, 16, 42, BLACK_A(100));
  plate(it, px, 136, 330);
  art(it, px+46, 201, 238, 200, 0, 1);
  const char *desc = !iptv_is_id(it->id) ? it->description : "";
  if (!*desc && !iptv_is_id(it->id))
    desc = js_str(sb_meta_cached(it->type, it->id), "description", "");
  if (!*desc && s)
    desc = T1("On now: {name}", "name", s->title);
  text_draw(desc, 48, 425, 28, 450, WHITE_A(225), 0, px-100, ALIGN_LEFT);
  channel_actions(it);
  schedule(e, s, time(NULL));
}
static void channel_page(const LiveRow *r, int col, time_t now) {
  const Item *it = &r->items[col];
  const Shows *e = shows_of(it, now);
  const Show *s = on_now(e, now);
  int detail = L.detail.v > .001f || L.pane == 3;
  char line[420], a[20], b[20];
  gfx_alpha_tex(gfx_radial_tex(), SB_W-1460, -520, 2100, detail ? 1610 : 1060, WHITE_A(detail ? 40 : 26));
  gfx_opacity_push(detail ? L.detail.v : L.reveal.v);
  gfx_offset_push(0, detail ? 26*(1-L.detail.v) : 0);
  art(it, SB_W-(detail ? 925 : 670), detail ? 216 : 142, detail ? 740 : 424, detail ? 364 : 224, 0, detail ? .08f : .42f);
  art(it, 48, detail ? 164 : 110, detail ? 236 : 220, detail ? 112 : 56, 0, 1);
  text_draw(it->name, 48, detail ? 286 : 171, detail ? 56 : 36, 750, WHITE_A(252), -.5f, 1050, ALIGN_LEFT);
  float y = detail ? 368 : 219;
  gfx_circle(55, y+15, 6, RGB(245,65,81));
  const char *category = T(r->title);
  if (*L.source && detail)
    category = L.source;
  snprintf(line, sizeof line, "%s  ·  %s", T("Live TV"), category);
  text_draw(line, 72, y, detail ? 26 : 22, 500, WHITE_A(219), 0, 1080, ALIGN_LEFT);
  if (detail)
    details(it, e, s);
  else {
    float nextX = 48;
    if (s) {
      text_draw(T("On now"), 48, 259, 22, 450, WHITE_A(200), 0, 260, ALIGN_LEFT);
      text_draw(s->title, 64+text_width(T("On now"),22,450,0), 255, 26, 700, WHITE_A(245), 0, 990, ALIGN_LEFT);
      hhmm(s->start, a, sizeof a);
      hhmm(s->stop, b, sizeof b);
      snprintf(line, sizeof line, "%s – %s", a, b);
      text_draw(line, 48, 293, 21, 450, WHITE_A(174), 0, 206, ALIGN_LEFT);
      nextX = 222+text_width(line,21,450,0);
      progress_bar(nextX-166, 308, 148, 4, s, now, WHITE_A(44), WHITE_A(240));
    } else if (!e->n)
      text_draw(T("No guide for this channel"), 48, 259, 23, 450, WHITE_A(185), 0, 990, ALIGN_LEFT);
    if (e->n > !!s) {
      const Show *next = &e->s[!!s];
      hhmm(next->start, a, sizeof a);
      snprintf(line, sizeof line, "%s · %s", T1("Up next: {name}", "name", next->title), a);
      text_draw(line, nextX, 293, 21, 450, WHITE_A(185), 0, 790, ALIGN_LEFT);
    }
  }
  gfx_offset_pop();
  gfx_opacity_pop();
  if (!detail)
    categories();
}

static void guide_draw(int row, int col, const LiveRow *r, float a, time_t now) {
  if (col >= r->n)
    return;
  float gx = CAT_X + G_CH_W, gw = SB_W - 48 - gx, rowsTop = TOP + G_HEAD, px = gw / (float)G_SPAN;
  float bottom = SB_H - FOOT;
  int fit = rows_fit(rowsTop, chH);
  float top = L.chTop.v;
  gfx_opacity_push(a);
  /* the header: the focused show, its times and its channel */
  const Item *fi = &r->items[col];
  const Shows *fe = shows_of(fi, now);
  const Show *fs = fe->n ? &fe->s[L.show < fe->n ? L.show : fe->n - 1] : NULL;
  char t0[8], t1[8], line[200];
  if (fs) {
    text_draw(fs->title, CAT_X, TOP - 4, 36, 700, WHITE_A(250), -0.3f, SB_W - 96 - 520, ALIGN_LEFT);
    hhmm(fs->start, t0, sizeof t0);
    hhmm(fs->stop, t1, sizeof t1);
    snprintf(line, sizeof line, "%s \xe2\x80\x93 %s  \xc2\xb7  %s", t0, t1, fi->name);
  } else {
    text_draw(fi->name, CAT_X, TOP - 4, 36, 700, WHITE_A(250), -0.3f, SB_W - 96 - 520, ALIGN_LEFT);
    snprintf(line, sizeof line, "%s", T("No guide for this channel"));
  }
  text_draw(line, CAT_X, TOP - 4 + line_h(36, 50), 23, 500, WHITE_A(160), 0, SB_W - 96 - 520, ALIGN_LEFT);
  float hx = SB_W - 48 - 480, hy = TOP + 24;
  hx += hint(hx, hy, K_OK, T("Watch"), watch_click) + 32;
  hint(hx, hy, K_BACK, T("Channels"), back_click);
  /* the times over the hours, a line down from each */
  float ry = rowsTop - 40;
  for (time_t t = L.from; t <= L.from + G_SPAN - G_STEP; t += G_STEP) {
    float x = gx + (float)(t - L.from) * px;
    hhmm(t, t0, sizeof t0);
    text_draw(t0, x + 10, ry, 21, 600, WHITE_A(150), 0, 0, ALIGN_LEFT);
    gfx_rect(x, ry, 1.5f, bottom - ry, WHITE_A(22));
  }
  if (now >= L.from && now < L.from + G_SPAN) { /* now: under the shows */
    float x = gx + (float)(now - L.from) * px;
    gfx_rect(x - 1.5f, ry + 30, 3, bottom - ry - 30, acc_a(1));
    gfx_circle(x, ry + 30, 6, acc_a(1));
  }
  gfx_clip_push(CAT_X - 8, rowsTop - 4, SB_W - 96 + 16, bottom - rowsTop + 8);
  for (int i = (int)top; i < r->n && i <= (int)top + fit; i++) {
    if (i < 0)
      continue;
    const Item *it = &r->items[i];
    float y = rowsTop + (i - top) * chH, h = chH - 10;
    if (i == col)
      gfx_rrect(CAT_X, y, G_CH_W - 16, h, 16, WHITE_A(26));
    logo_draw(it, CAT_X + 10, y + (h - 63) / 2, 112, 63, 8);
    text_draw(it->name, CAT_X + 136, y + (h - text_line_height(25)) / 2, 25, 600, WHITE_A(i == col ? 250 : 200), 0,
              G_CH_W - 16 - 150, ALIGN_LEFT);
    const Shows *e = shows_of(it, now);
    if (!e->n)
      text_draw(T("No guide for this channel"), gx + 16, y + (h - text_line_height(22)) / 2, 22, 500, WHITE_A(90), 0,
                gw - 32, ALIGN_LEFT);
    gfx_clip_push(gx, y, gw, h);
    for (int k = 0; k < e->n; k++) {
      const Show *s = &e->s[k];
      if (s->stop <= L.from || s->start >= L.from + G_SPAN)
        continue;
      float x0 = gx + (float)(s->start > L.from ? s->start - L.from : 0) * px,
            x1 = gx + (float)(s->stop < L.from + G_SPAN ? s->stop - L.from : G_SPAN) * px, cw = x1 - x0 - 4;
      if (cw < 4)
        continue;
      int on = i == col && k == (L.show < e->n ? L.show : e->n - 1), live = s->start <= now;
      gfx_rrect(x0 + 2, y, cw, h, 12, on ? WHITE_A(240) : live ? WHITE_A(38) : WHITE_A(18));
      if (cw > 56) {
        text_draw(s->title, x0 + 16, y + 16, 24, 600, on ? BLACK_A(235) : WHITE_A(225), 0, cw - 28, ALIGN_LEFT);
        hhmm(s->start, t0, sizeof t0);
        text_draw(t0, x0 + 16, y + 56, 20, 500, on ? BLACK_A(150) : WHITE_A(130), 0, cw - 28, ALIGN_LEFT);
      }
      hit_add(x0 + 2, y, cw, h, show_focus, NULL, i, k);
    }
    gfx_clip_pop();
  }
  gfx_clip_pop();
  (void)row;
  gfx_opacity_pop();
}
void livelist_draw(void) {
  cats_make();
  time_t now = time(NULL);
  if (!ncat) {
    if (board_live_nothing())
      text_draw(T("No live channels"), SB_W / 2, SB_H / 2, 36, 700, WHITE_A(230), 0, SB_W - 96, ALIGN_CENTER);
    return;
  }
  LiveRow r;
  int row, col;
  if (!focus_row(&r, &row, &col))
    return;
  int rtl = mirrored = app_rtl();
  if (rtl) {
    app_rtl_hold(1);
    gfx_mirror_push(SB_W / 2); /* right to left: the whole page turned, the words and logos as they are */
  }
  if (L.guideK.v < .999f && col >= 0 && col < r.n)
    channel_page(&r, col, now);
  float g = L.guideK.v;
  if (g > 0.001f) {
    gfx_rect(0, 0, SB_W, SB_H, PAGE);
    gfx_offset_push(60 * (1 - g), 0);
    guide_draw(row, col, &r, g, now);
    gfx_offset_pop();
  }
  if (rtl) {
    gfx_mirror_pop();
    app_rtl_hold(0);
    mirrored = 0;
  }
}
void livelist_tick(float dt) {
  cats_make();
  LiveRow r;
  int row, col;
  board_live_focus(&row, &col);
  if (L.filter >= 0 && cat_pos(L.filter) < 0)
    L.filter = -1;
  if (ncat && cat_pos(row) < 0) { /* its category came back empty: the next one that has channels */
    int to = cats[ncat - 1];
    for (int i = 0; i < ncat; i++)
      if (cats[i] > row) {
        to = cats[i];
        break;
      }
    board_live_go(to, -1);
    board_live_focus(&row, &col);
  }
  int has = focus_row(&r, &row, &col), n = has ? r.n : 0;
  if (!n && !(has && r.loading)) {
    tween_set(&L.detail, 0);
    if (L.pane == 2)
      guide_close();
    L.pane = 1;
  }
  int fresh = row != L.row;
  if (fresh || col != L.lastCol) {
    tween_set(&L.reveal, app_motion_reduced() ? 1 : .45f);
    tween_to(&L.reveal, 1, .18f, EASE_CSS_EASE);
  }
  if (fresh || col != L.lastCol || L.sourceGen != iptv_generation()) {
    L.source[0] = 0;
    if (col >= 0 && col < n)
      iptv_channel_source(r.items[col].id, L.source, sizeof L.source);
    L.sourceGen = iptv_generation();
  }
  L.lastCol = col;
  tween_tick(&L.reveal, dt);
  tween_tick(&L.detail, dt);
  tween_tick(&L.chips, dt);
  fpill_tick(&L.category, dt);
  if (L.pane == 3 && col >= 0 && col < n)
    channel_actions_tick(&r.items[col], dt);
  L.row = row;
  int nfit = rows_fit(list_top(), chH);
  glide(&L.chTop, scroll_for(fresh ? 0 : L.chTop.to, col, n, nfit), fresh);
  tween_tick(&L.chTop, dt);
  tween_tick(&L.guideK, dt);
  if (L.pane == 2 && n && col < n) { /* the hours move on with the clock, the focus stays on its show */
    time_t now = time(NULL), base = guide_base(now);
    if (L.from < base)
      L.from = base;
    if (L.at < now)
      L.at = now;
    const Shows *e = shows_of(&r.items[col], now);
    if (L.show >= e->n || e->s[L.show].start != L.start) { /* the list moved up, or another channel (Channel +) */
      int i = 0;
      while (i < e->n && e->s[i].start != L.start)
        i++;
      show_set(e, i < e->n ? i : show_at(e, L.at));
      guide_follow(e, now);
    }
  }
}
