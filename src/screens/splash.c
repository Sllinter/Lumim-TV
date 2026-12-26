#include "screens/splash.h"
#include "screens/board.h"
#include "core/app.h"
#include "core/form.h"
#include "ui/gfx.h"
#include "ui/img.h"
#include "ui/text.h"
#include "platform/plat.h"
#include "screens/login.h"
#include "screens/welcome.h"
#include "screens/phone.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* Fade the firefly and wordmark into Home once it is ready. */
static int on, waitHome, gone, frames, calm;
static double t0, cap, signedAt, firstDraw, lastDraw, worstGap, worstAt, animStart;
static Timer1 out;
static float frozen = -1, frozenX = -1;
#define MIN_UP 0.9 /* the entrance fits inside this, so the app starts no later than it did */
#define BG PAGE
#define EXIT 0.55f
#define WORD_PX 168
void splash_start(int waitForHome, double signedInAt) {
  int justSignedIn = signedInAt > 0;
  signedAt = signedInAt;
  on = 1;
  gone = 0;
  calm = 0;
  frames = 0;
  animStart = 0;
  firstDraw = lastDraw = worstGap = worstAt = 0;
  waitHome = waitForHome;
  t0 = justSignedIn ? app_now() - 2 : app_now();
  cap = justSignedIn ? 9.0 : 2.5; /* the restart after signing in: already up, no second entrance */
  {
    const char *f = getenv("SB_SPLASH_T");
    frozen = f ? (float)atof(f) : -1;
    f = getenv("SB_SPLASH_X");
    frozenX = f ? (float)atof(f) : -1;
  } /* development: held at this moment, for pictures of it */
}
static void splash_end(void) {
  if (gone)
    return;
  gone = 1;
  timer_start(&out, signedAt > 0 ? 0.36f : EXIT);
  app_splash_done = 1;
  fprintf(
      stderr,
      "[start] ready in %.0f ms, first frame at %.0f ms, %d frames, worst gap %.0f ms at %.0f ms of the animation\n",
      (app_now() - t0) * 1000, (animStart - t0) * 1000, frames, worstGap * 1000, worstAt * 1000);
  if (waitHome)
    app_reveal_start();
  if (signedAt > 0)
    welcome_open_now(); /* right after signing in: the guide comes straight from the loading (Home revealed under it) */
}
int splash_up(void) {
  return on;
}
int splash_covers(void) {
  return on && !gone && frozenX < 0 && form_touch();
}
int splash_signed_in(void) {
  return on && signedAt > 0;
}
/* Home complete behind the start screen. The TV's Home shows a billboard and its first rows; a phone's is a hero and
   rows of its own, drawn by phone_home.c, which the TV's measure never sees: it would wait out the whole of `cap`. A
   phone's Home is complete when its page drew pictures and none was still to come, in four frames running (its rows
   come in stages, and the page is made again between them) */
static int home_in(void) {
  return form_touch() ? calm >= 4 : board_home_ready();
}
void splash_tick(float dt) {
  if (!on || frozen >= 0)
    return;
  if (gone) {
    if (timer_tick(&out, dt) >= 1 && !out.on)
      on = 0;
    return;
  }
  double el = app_now() - t0;
  if (form_touch())
    calm = SCR == SCR_HOME && phone_pictures_in() ? calm + 1 : 0;
  if (signedAt <= 0 && el < cap && (!animStart || app_now() - animStart < MIN_UP))
    return; /* the animation plays out, counted from the frame it first appeared on */
  if (el < MIN_UP || (waitHome && el < cap && (!home_in() || (signedAt > 0 && !welcome_ready()))))
    return; /* (signed in: the guide's pictures in too) */
  splash_end();
}



float splash_wordmark_draw(float x, float y, int px, uint32_t c) {
  char path[1200];
  snprintf(path, sizeof path, "file://%s/icon.png", plat_asset_dir());
  GLuint mark = img_get(path, 256, 256, NULL);
  if (mark)
    gfx_image(mark, x, y - px * .14f, px, px, px * .22f, c, 0, 0, 1, 1);
  text_draw("Lumim TV", x + px * 1.16f, y + px * .36f - text_line_height(px)/2, px, 700, c, 0, 0, ALIGN_LEFT);
  return splash_wordmark_width(px);
}
float splash_wordmark_width(int px) {
  return px * 1.16f + text_width("Lumim TV", px, 700, 0);
}

/* the size of the word: the TV's, and on a phone or a tablet the largest that leaves a margin of an eighth of the
   canvas on each side (the TV's size is wider than a phone held upright). The width is measured, not guessed: a font's
   widths do not scale exactly with its size */
static int word_px(void) {
  if (!form_touch())
    return WORD_PX;
  static float forW = -1;
  static int px;
  if (forW == SB_W)
    return px;
  forW = SB_W;
  float room = SB_W * 0.75f;
  px = WORD_PX;
  while (px > 24 && splash_wordmark_width(px) > room)
    px -= px > 60 ? 4 : 1;
  return px;
}

void splash_draw(void) {
  if (!on)
    return;
  {
    double n = app_now();
    if (!gone)
      frames++;
    if (!firstDraw)
      firstDraw = n;
    if (!animStart && frames >= 2 && (n - lastDraw < 0.04 || n - firstDraw > 0.45)) {
      animStart = n;
    } /* the clock waits for smooth frames (Home is built on this thread over the first few, 150-400 ms on
         the TV): otherwise the opening would be lost in that */
    if (lastDraw > 0 && !gone && animStart && animStart != n && n - lastDraw > worstGap) {
      worstGap = n - lastDraw;
      worstAt = lastDraw - animStart;
    }
    lastDraw = n;
  } /* (for the [start] line: the animation's own frames) */
  float x = frozenX >= 0 ? frozenX : gone ? timer_x(&out) : 0; /* 0..1 of the way out */
  if (signedAt > 0) {
    gfx_opacity_push(1 - ease_apply(EASE_CSS_EASE, x));
    gfx_rect(0, 0, SB_W, SB_H, PAGE);
    login_backdrop_draw();
    login_loading_draw(signedAt, 1);
    gfx_opacity_pop();
    return;
  } /* right after signing in: the same loading carries on, no mark */
  float t = frozen >= 0 ? frozen : animStart > 0 ? (float)(app_now() - animStart) : 0;
  int px = word_px();
  float k = ease_apply(EASE_OUT, t / .55f);
  gfx_opacity_push(1 - ease_apply(EASE_CSS_EASE, x));
  gfx_rect(0, 0, SB_W, SB_H, BG);
  float left = (SB_W - splash_wordmark_width(px)) / 2;
  gfx_alpha_tex(gfx_radial_tex(), left - px, SB_H/2 - px*1.5f, px*3, px*3, RGBA(193,255,80,(int)(52*k)));
  gfx_opacity_push(k);
  splash_wordmark_draw(left, SB_H/2 - px*.36f + 22*(1-k), px, WHITE_A(255));
  gfx_opacity_pop();
  gfx_opacity_pop();
}
