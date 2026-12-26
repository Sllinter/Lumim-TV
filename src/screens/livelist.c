/* Live TV programme guide (screens/livelist.h). What is on comes from the playlist's XMLTV guide, or, for an addon's channel,
   from its details' videos (startTime / endTime) once the board has asked for them; a channel with neither shows its
   name alone. Nothing here allocates: the programmes of the channels in view are kept in a small table, made again
   when the minute, the guide or the details change. */
#include "screens/livelist.h"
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
  int pane; /* 2 while the guide owns the focus */
  int row; /* the category the list was laid out for (a new one: its list starts in place) */
  Tween chTop, guideK;
  int show; /* the guide: the focused show of the focused channel */
  time_t start; /* when that show starts: a channel's shows are listed anew every minute, without the ones over */
  time_t at, from; /* the guide: the time the focus keeps going up and down; the start of the hours shown */
} L = { .pane = 1, .row = -1 };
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
  return L.pane == 2;
}
int livelist_visible(void) {
  return livelist_active() || L.guideK.v > .001f;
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
  L.pane = 2;
  L.at = now;
  L.from = guide_base(now);
  L.show = 0;
  const Shows *e = shows_of(it, now);
  show_set(e, show_at(e, now));
  tween_to(&L.guideK, 1, 0.22f, EASE_CSS_EASE);
}
static void guide_close(void) {
  L.pane = 1;
  tween_to(&L.guideK, 0, 0.18f, EASE_CSS_EASE);
}

/* ---- keys ---- */
static int focus_row(LiveRow *r, int *row, int *col) {
  board_live_focus(row, col);
  return cat_pos(*row) >= 0 && board_live_row(*row, r);
}

int livelist_key(int k) {
  cats_make();
  if (app_rtl() && (k == K_LEFT || k == K_RIGHT))
    k = k == K_LEFT ? K_RIGHT : K_LEFT; /* (the page is mirrored) */
  LiveRow r;
  int row, col, has = focus_row(&r, &row, &col), n = has ? r.n : 0;
  const Item *it = col < n ? &r.items[col] : NULL;
  time_t now = time(NULL);
  if (k == K_CH_UP || k == K_CH_DOWN) { /* the next or previous channel, as the player switches */
    if (!n)
      return 0;
    board_live_go(row, ((col + (k == K_CH_UP ? 1 : -1)) % n + n) % n);
    if (L.pane == 0)
      L.pane = 1;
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
void livelist_summary(const Item *it, char *meta, size_t mc, char *desc, size_t dc) {
  time_t now = time(NULL);
  const Shows *e = shows_of(it, now);
  const Show *s = on_now(e, now);
  snprintf(meta, mc, "%s  \xc2\xb7  %s", T("Live TV"), it->name);
  if (s || e->n) {
    char line[256] = "";
    if (s)
      snprintf(line, sizeof line, "%s", T1("On now: {name}", "name", s->title));
    if (e->n > !!s) {
      size_t n = strlen(line);
      snprintf(line+n, sizeof line-n, "%s%s", n ? "\n" : "", T1("Up next: {name}", "name", e->s[!!s].title));
    }
    snprintf(desc, dc, "%s", line);
  }
}
/* the guide: the hours across, the channels in view down, each show a box as long as it runs */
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
  if (L.pane && !n && !(has && r.loading)) {
    if (L.pane == 2)
      guide_close();
    L.pane = 0;
  }
  int fresh = row != L.row;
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
