/* Live TV as a list (screens/livelist.h). What is on comes from the playlist's XMLTV guide, or, for an addon's channel,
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
#define CAT_W 372.0f
#define CH_X (CAT_X + CAT_W + 24)
#define CH_W 788.0f
#define LOGO_W 144.0f
#define LOGO_H 81.0f
#define INFO_X (CH_X + CH_W + 32)
#define HINT_H 64.0f /* the keys' hints at the foot of the details */
/* the guide: the channels' column, then the hours; a header with the focused show and the times over them */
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
  int action, first[NCAT], returnPane;
  int pane; /* 0 the categories, 1 the channels, 2 the guide */
  int row; /* the category the list was laid out for (a new one: its list starts in place) */
  Tween catTop, chTop, catHl, guideK;
  int show; /* the guide: the focused show of the focused channel */
  time_t start; /* when that show starts: a channel's shows are listed anew every minute, without the ones over */
  time_t at, from; /* the guide: the time the focus keeps going up and down; the start of the hours shown */
} L = { .pane = 1, .row = -1 };
static float catH = 80, chH = 116; /* a category's and a channel's row: their lines of text, taller at a larger size */
static float line_h(int px, float least) {
  float h = text_line_height(px);
  return h > least ? h : least;
}
#define CH_LINE2 (10 + line_h(29, 38)) /* what is on, under the channel's name */
#define CH_LINE3 (CH_LINE2 + line_h(24, 32)) /* and what comes next */
static int cats[NCAT], ncat, mirrored; /* mirrored: right to left, while the page draws (app_rtl answers 0 then) */
static void cats_make(void) {
  LiveRow r;
  catH = 8 + line_h(27, 34) + line_h(20, 26) + 12;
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
int livelist_on_category(void) {
  return L.pane == 0;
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
static void guide_open(const Item *it) {
  time_t now = time(NULL);
  L.returnPane = L.pane;
  L.pane = 2;
  L.at = now;
  L.from = guide_base(now);
  L.show = 0;
  if (it)
    show_set(shows_of(it, now), show_at(shows_of(it, now), now));
  tween_to(&L.guideK, 1, 0.22f, EASE_CSS_EASE);
}
static void guide_close(void) {
  L.pane = L.returnPane == 3 ? 3 : 1;
  tween_to(&L.guideK, 0, 0.18f, EASE_CSS_EASE);
}

/* ---- keys ---- */
static int focus_row(LiveRow *r, int *row, int *col) {
  board_live_focus(row, col);
  return cat_pos(*row) >= 0 && board_live_row(*row, r);
}
static void detail_action(int i, int unused);
int livelist_key(int k) {
  cats_make();
  if (app_rtl() && (k == K_LEFT || k == K_RIGHT))
    k = k == K_LEFT ? K_RIGHT : K_LEFT; /* (the page is mirrored) */
  LiveRow r;
  int row, col, has = focus_row(&r, &row, &col), n = has ? r.n : 0, ci = cat_pos(row);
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
  if (L.pane == 3) {
    if (k == K_BACK || k == K_UP)
      L.pane = 1;
    else if (k == K_LEFT && L.action > 0)
      L.action--;
    else if (k == K_RIGHT && L.action < 2)
      L.action++;
    else if (k == K_DOWN && it)
      guide_open(it);
    else if (k == K_OK)
      detail_action(L.action, 0);
    return 1;
  }
  if (L.pane == 0) {
    if (k == K_UP && !app_key_held())
      topnav_focus();
    else if (k == K_BACK)
      return 0;
    else if (k == K_LEFT && ci > 0)
      board_live_go(cats[ci - 1], -1);
    else if (k == K_RIGHT && ci + 1 < ncat)
      board_live_go(cats[ci + 1], -1);
    else if ((k == K_DOWN || k == K_OK) && n)
      L.pane = 1;
    sound_focus();
    return 1;
  }
  if (L.pane == 1) {
    if (k == K_UP && ci > 0)
      board_live_go(cats[ci - 1], -1);
    else if (k == K_DOWN && ci + 1 < ncat)
      board_live_go(cats[ci + 1], -1);
    else if (k == K_LEFT && col > 0)
      board_live_go(row, col - 1);
    else if (k == K_RIGHT && col + 1 < n)
      board_live_go(row, col + 1);
    else if (k == K_UP || k == K_BACK || (k == K_LEFT && !col))
      L.pane = 0;
    else if (k == K_OK && it) {
      L.action = 0;
      L.pane = 3;
    } else if (k == K_BLUE && it)
      guide_open(it);
    else
      return 1;
    sound_focus();
    return 1;
  }
  /* the guide */
  if (k == K_BACK) {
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
static void cat_click(int row, int unused) {
  (void)unused;
  topnav_leave();
  if (L.pane == 2)
    guide_close();
  L.pane = 1;
  board_live_go(row, -1);
}
static void ch_focus(int row, int col) {
  topnav_leave();
  if (L.pane == 2)
    guide_close();
  L.pane = 1;
  board_live_go(row, col);
}
static void tile_click(int row, int col) {
  ch_focus(row, col);
  L.action = 0;
  L.pane = 3;
}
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
static void guide_click(int a, int b) {
  (void)a;
  (void)b;
  int row, col;
  board_live_focus(&row, &col);
  LiveRow r;
  if (board_live_row(row, &r) && col < r.n)
    guide_open(&r.items[col]);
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
/* a category's title "Sports · My playlist": its name, then where it comes from, smaller */
static void title_parts(const char *t, char *name, size_t ncap, const char **from) {
  const char *dot = strstr(t, " \xc2\xb7 ");
  size_t n = dot ? (size_t)(dot - t) : strlen(t);
  snprintf(name, ncap, "%.*s", (int)n, t);
  *from = dot ? dot + 4 : "";
}
/* a channel's logo whole on a light plate, as its tile shows it (the tile's own plate keeps a band for its name) */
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
  gfx_rrect(x, y, w, h, rad, RGBA(244, 244, 246, (int)(255 * k)));
  gfx_image(t, x + (w - dw) / 2, y + (h - dh) / 2, dw, dh, 0, WHITE_A((int)(255 * k)), 0, 0, 1, 1);
}
static void progress_bar(float x, float y, float w, float h, const Show *s, time_t now, uint32_t track, uint32_t fill) {
  float k = (float)(now - s->start) / (float)(s->stop - s->start);
  k = k < 0 ? 0 : k > 1 ? 1 : k;
  gfx_rrect(x, y, w, h, h / 2, track);
  if (k > 0)
    gfx_rrect(x, y, w * k < h ? h : w * k, h, h / 2, fill);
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
static uint32_t tint(const Item *it) {
  static const uint32_t colors[] = {RGB(67,95,138), RGB(117,72,110), RGB(56,119,126),
    RGB(132,81,64), RGB(88,81,140), RGB(52,105,84), RGB(107,74,85)};
  unsigned h = 0;
  for (const unsigned char *p = (const unsigned char *)it->id; *p; p++)
    h = h * 31 + *p;
  return colors[h % 7];
}
static void art(const Item *it, float x, float y, float w, float h, int left, float opacity) {
  const char *url = it->logo[0] ? it->logo : it->poster;
  float ratio = 0;
  GLuint tex = *url ? img_get(url, w > 300 ? 640 : 240, w > 300 ? 320 : 160, &ratio) : 0;
  if (!tex || ratio <= 0) {
    if (!left)
      text_draw(it->name, x+w/2, y+h/2-16, 26, 800, WHITE_A((int)(180*opacity)), 0, w, ALIGN_CENTER);
    return;
  }
  float dw = w, dh = w/ratio;
  if (dh > h)
    dw = h*ratio, dh = h;
  gfx_image(tex, left ? x : x+(w-dw)/2, y+(h-dh)/2, dw, dh, 0,
            WHITE_A((int)(255*opacity*gfx_tex_fade(tex))), 0, 0, 1, 1);
}
static void detail_action(int i, int unused) {
  LiveRow r;
  int row, col;
  if (!focus_row(&r, &row, &col) || col >= r.n)
    return;
  L.action = i;
  if (!i)
    watch_click(0, 0);
  else if (i == 1) {
    Item it = r.items[col];
    sound_play(SND_TOGGLE);
    L.pane = 1;
    lib_toggle(&it);
    app_refresh_boards();
  } else
    guide_click(0, 0);
}
static void detail_back(int a, int b) {
  L.pane = 1;
}
static void detail_draw(const Item *it, const Shows *e, const Show *s, time_t now) {
  int saved = lib_has(it->id);
  const char *labels[] = {T("Watch"), saved ? T("Remove from Library") : T("Add to Library"), T("Programme guide")};
  const char *icons[] = {"play", saved ? "check" : "plus", "k_right"};
  icon_draw("k_left", 44, 122, 28, WHITE_A(220));
  text_draw(T("Channels"), 84, 120, 23, 600, WHITE_A(220), 0, 420, ALIGN_LEFT);
  hit_act(40, 108, 360, 54, detail_back, 0, 0);
  const char *desc = !iptv_is_id(it->id) && it->description[0] ? it->description :
      s ? T1("On now: {name}", "name", s->title) : T("No guide for this channel");
  text_draw_wrapped(desc, 48, 430, 1080, 2, 27, 450, WHITE_A(216), 0, ALIGN_LEFT, 39);
  float x = 48;
  for (int i = 0; i < 3; i++) {
    float w = text_width(labels[i], 25, 600, 0)+92;
    if (w > 520) w = 520;
    int lit = L.action == i;
    uint32_t ink = lit ? BLACK_A(235) : WHITE_A(245);
    gfx_rrect(x, 534, w, 70, 35, WHITE_A(lit ? 250 : app_ptr_over(x,534,w,70) ? 62 : 29));
    icon_draw(icons[i], x+24, 555, 28, ink);
    text_draw(labels[i], x+64, 569-text_line_height(25)/2, 25, 600, ink, 0, w-84, ALIGN_LEFT);
    hit_act(x, 534, w, 70, detail_action, i, 0);
    x += w+16;
  }
  text_draw(T("Programme guide"), 48, 672, 31, 700, WHITE_A(250), 0, 950, ALIGN_LEFT);
  if (!e->n)
    text_draw(T("No guide for this channel"), 48, 742, 25, 500, WHITE_A(164), 0, 1000, ALIGN_LEFT);
  for (int i = 0; i < e->n && i < 3; i++) {
    const Show *p = &e->s[i];
    char a[16], b[16], line[56];
    hhmm(p->start,a,sizeof a);
    hhmm(p->stop,b,sizeof b);
    snprintf(line,sizeof line,"%s – %s",a,b);
    float sx = 48 + i*617;
    gfx_rrect_v(sx, 740, 593, 208, 18, p == s ? tint(it) : RGB(51,51,58), RGB(35,35,40));
    text_draw(line,sx+24,766,23,500,WHITE_A(200),0,540,ALIGN_LEFT);
    text_draw_wrapped(p->title,sx+24,812,540,2,28,650,WHITE_A(250),0,ALIGN_LEFT,38);
    if (p == s) progress_bar(sx+24,916,545,5,s,now,WHITE_A(50),WHITE_A(235));
    hit_act(sx,740,593,208,guide_click,0,0);
  }
}
static void hero_draw(const LiveRow *r, int col, time_t now) {
  if (col >= r->n) {
    ph_box(48,180,520,46,12);
    return;
  }
  const Item *it = &r->items[col];
  const Shows *e = shows_of(it, now);
  const Show *s = on_now(e, now);
  int detail = L.pane == 3;
  char line[420], a[16], b[16];
  gfx_alpha_tex(gfx_radial_tex(), SB_W-1350, -365, 1770, 1220, col_alpha(tint(it),.85f));
  art(it, SB_W-840, detail ? 142 : 106, 700, detail ? 430 : 290, 0, detail ? .38f : .72f);
  art(it,48,detail ? 177 : 112,detail ? 340 : 220,detail ? 116 : 70,1,1);
  text_draw(it->name,48,detail ? 302 : 190,detail ? 54 : 38,750,WHITE_A(252),-.5f,1040,ALIGN_LEFT);
  float y = detail ? 380 : 244;
  gfx_circle(55,y+15,6,RGB(245,65,81));
  snprintf(line,sizeof line,"%s   ·   %s",T("Live TV"),T(r->title));
  text_draw(line,74,y,22,550,WHITE_A(209),0,1020,ALIGN_LEFT);
  if (detail) {
    detail_draw(it,e,s,now);
    return;
  }
  text_draw(s ? T1("On now: {name}","name",s->title) : T("No guide for this channel"),
            48,288,26,600,WHITE_A(240),0,1020,ALIGN_LEFT);
  if (s) {
    hhmm(s->start,a,sizeof a);
    hhmm(s->stop,b,sizeof b);
    snprintf(line,sizeof line,"%s – %s",a,b);
    text_draw(line,48,334,21,500,WHITE_A(178),0,192,ALIGN_LEFT);
    progress_bar(250,346,150,5,s,now,WHITE_A(40),WHITE_A(230));
  }
  if (e->n > !!s)
    text_draw(T1("Up next: {name}","name",e->s[!!s].title),s ? 420 : 48,334,21,500,WHITE_A(186),0,660,ALIGN_LEFT);
  hit_act(48,112,980,260,watch_click,0,0);
}
static void tile_draw(const Item *it, float x, float y, int selected, time_t now) {
  const Shows *e = shows_of(it, now);
  const Show *s = on_now(e, now);
  if (selected) gfx_scale_push(1.042f,1.042f,x+118,y+118);
  gfx_rrect_v(x,y,236,236,14,tint(it),RGB(28,28,33));
  art(it,x+18,y+11,200,128,0,1);
  if (lib_has(it->id))
    icon_draw("star",x+202,y+10,22,WHITE_A(234));
  text_draw(it->name,x+14,y+(s ? 150 : 166),21,700,WHITE_A(253),0,208,ALIGN_LEFT);
  if (s) {
    text_draw(s->title,x+14,y+181,17,450,WHITE_A(197),0,208,ALIGN_LEFT);
    progress_bar(x+14,y+218,208,4,s,now,WHITE_A(45),WHITE_A(236));
  }
  if (selected) {
    gfx_ring_out(x,y,236,236,14,4,WHITE_A(250));
    gfx_scale_pop();
  }
}
static void shelves_draw(int row, int col, const LiveRow *r, float alpha, time_t now) {
  gfx_opacity_push(alpha);
  hero_draw(r,col,now);
  if (L.pane != 3) {
    int ci = cat_pos(row);
    float x = 48;
    int first = ci > 2 ? ci-2 : 0;
    for (int i = first; i < ncat && x < SB_W-260; i++) {
      LiveRow rr;
      if (!board_live_row(cats[i],&rr)) continue;
      char name[128];
      const char *from;
      title_parts(T(rr.title),name,sizeof name,&from);
      float w = text_width(name,21,550,0)+48;
      if (w > 315) w = 315;
      if (x+w > SB_W-130-text_width(T("Programme guide"),22,600,0)) break;
      gfx_rrect(x,400,w,48,24,WHITE_A(i == ci ? 240 : 24));
      if (i == ci && !L.pane) gfx_ring_out(x,400,w,48,24,4,WHITE_A(180));
      text_draw(name,x+w/2,424-text_line_height(21)/2,21,550,i == ci ? BLACK_A(235) : WHITE_A(234),0,w-30,ALIGN_CENTER);
      hit_act(x,400,w,48,cat_click,cats[i],0);
      x += w+12;
    }
    if (r->n) hint(SB_W-64-text_width(T("Programme guide"),22,600,0)-40,424,K_BLUE,T("Programme guide"),guide_click);
    for (int i = ci; i < ncat && i < ci+2; i++) {
      LiveRow rr;
      if (!board_live_row(cats[i],&rr)) continue;
      float y = 474 + (i-ci)*302;
      text_draw(T(rr.title),48,y,29,700,WHITE_A(248),0,SB_W-96,ALIGN_LEFT);
      int focus = board_live_col(cats[i]);
      int start = L.first[i];
      if (focus < start) start = focus;
      if (focus > start+6) start = focus-6;
      L.first[i] = start;
      if (!rr.n && rr.loading)
        for (int j=0;j<7;j++) ph_box(48+j*260,y+50,236,236,14);
      for (int j=start;j<rr.n && j<start+7;j++) {
        float tx = 48+(j-start)*260;

        tile_draw(&rr.items[j],tx,y+50,L.pane == 1 && i == ci && j == col,now);
        hit_add(tx,y+50,236,236,i == ci ? ch_focus : NULL,tile_click,cats[i],j);
      }
      if (start > 0) {
        icon_draw("k_left", 6, y+151, 36, WHITE_A(232));
        hit_act(0,y+50,45,236,ch_focus,cats[i],start-1);
      }
      if (start+7 < rr.n) {
        icon_draw("k_right", SB_W-58, y+151, 36, WHITE_A(232));
        hit_act(SB_W-70,y+50,70,236,ch_focus,cats[i],start+7);
      }
    }
  }
  gfx_opacity_pop();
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
  if (g < 0.999f) {
    gfx_offset_push(-60 * g, 0);
    shelves_draw(row,col,&r,1-g,now);
    gfx_offset_pop();
  }
  if (g > 0.001f) {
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
  int fresh = row != L.row, ci = cat_pos(row);
  L.row = row;
  int cfit = rows_fit(TOP, catH), nfit = rows_fit(list_top(), chH);
  if (ci >= 0) {
    glide(&L.catTop, scroll_for(L.catTop.to, ci, ncat, cfit), 0);
    glide(&L.catHl, (float)ci, 0);
  }
  glide(&L.chTop, scroll_for(fresh ? 0 : L.chTop.to, col, n, nfit), fresh);
  tween_tick(&L.catTop, dt);
  tween_tick(&L.catHl, dt);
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
