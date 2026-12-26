/* Expanding action buttons on movie, series and channel details. */
#ifndef SB_TITLE_ACTIONS_H
#define SB_TITLE_ACTIONS_H
#include "screens/sheet.h"
#include "ui/icon.h"
#include "ui/text.h"

#define ACTION_SIZE 76.0f
#define ACTION_GAP 16.0f

typedef struct {
  int kind;
  QT x;
  Tween la, fb;
  double fAt;
  int f;
} TitleAction;

static inline float action_width(float labelWidth) {
  return ACTION_SIZE + labelWidth + 26;
}

/* Lay out from the target coordinates, so a reversal starts from the current
   position without waiting for the previous glide to finish. */
static inline float action_tick(TitleAction *b, FPill *pill, float x, float labelWidth, int focused,
                                double now, float dt, int instant) {
  if (focused != b->f) {
    b->f = focused;
    b->fAt = now;
  }
  float w = focused ? action_width(labelWidth) : ACTION_SIZE;
  if (focused)
    fpill_to(pill, x, 0, w, ACTION_SIZE, instant ? 0 : GLIDE_DUR);
  if (instant) {
    qt_set(&b->x, x);
    tween_set(&b->la, focused);
    tween_set(&b->fb, focused);
    if (focused)
      tween_set(&pill->a, 1);
  } else {
    qt_to(&b->x, x, .3f);
    qt_tick(&b->x, dt);
    if (focused && now - b->fAt >= .06)
      tween_to(&b->la, 1, .18f, EASE_IN_OUT);
    else if (!focused)
      tween_to(&b->la, 0, .18f, EASE_IN_OUT);
    tween_to(&b->fb, focused, .2f, EASE_IN_OUT);
    tween_tick(&b->la, dt);
    tween_tick(&b->fb, dt);
  }
  return x + w + ACTION_GAP;
}

static inline void action_draw(const TitleAction *b, float x, float y, int rtl, uint32_t base,
                               const char *icon, const char *label, float labelAlpha) {
  if (b->fb.v < .999f)
    gfx_circle(x + ACTION_SIZE / 2, y + ACTION_SIZE / 2, ACTION_SIZE / 2, col_alpha(base, 1 - b->fb.v));
  uint32_t fg = b->f ? ACC_FG : WHITE_A(255);
  icon_draw(icon, x + 21, y + 21, 34, fg);
  if (b->la.v > .001f) {
    gfx_opacity_push(b->la.v * labelAlpha);
    text_draw(label, rtl ? x + ACTION_SIZE - 66 : x + 66, (ACTION_SIZE - text_line_height(26)) / 2 + y,
              26, 600, fg, 0, 0, rtl ? ALIGN_RIGHT : ALIGN_LEFT);
    gfx_opacity_pop();
  }
}
#endif
