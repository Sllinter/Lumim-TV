/* "Who's watching?" (see profiles.h). At launch it sits over a Home already built for the last profile, so choosing
   that one again costs one press and nothing else; another profile comes back from this device's kept copy. */
#include "core/kids.h"
#include "screens/sheet.h"
#include "core/a11y.h"
#include "core/kidslock.h"
#include "core/stprof.h"
#include "core/recs.h"
#include "core/json.h"
#include "screens/player.h"
#include "screens/btrailer.h"
#include <stdlib.h>

#include "core/tmdb.h"
#include "core/form.h"
#include "core/touch.h"
#include <SDL2/SDL.h>
#include "screens/profiles.h"
#include "screens/login.h"
#include "screens/board.h"
#include "core/app.h"
#include "core/keys.h"
#include "core/hit.h"
#include "core/i18n.h"
#include "core/nuvio.h"
#include "core/prof.h"
#include "core/sync.h"
#include "core/stremio.h"
#include "core/store.h"
#include "ui/gfx.h"
#include "ui/img.h"
#include "ui/text.h"
#include "ui/widgets.h"
#include "ui/osk.h"
#include <strings.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "platform/plat.h"

#define MAXP 8
static struct {
  int open, was, mode, idx, pinMode, addMode, pad, busy;
  int direct, setPin, rename; /* opened straight on the add form, or on the pad that chooses the PIN (Settings) */
  char addName[24];
  Osk osk;
  double at, outAt;
  char pin[12], pinFirst[12], err[96]; /* pinFirst: the PIN being chosen, typed once and waiting to be typed again */
  void (*onPin)(int); /* the pad only proves the PIN (to remove a profile, say): this runs with the profile's index */
  /* what the pad does with a complete PIN, when it is not the profile's own to prove: done(ok, why) says how it went (a
     failure keeps the pad open for another try). NULL: the profile's PIN is checked (prof_verify_pin) */
  void (*submit)(int index, const char *pin, NvDoneCb done, void *ud);
  int kids; /* the pad is the Kids mode's parent PIN (it is also drawn and driven while the Kids browser is up) */
  NvProfile pinFor;
  float foc[MAXP];
  void (*back)(void); /* opened by the profile panel: Back out of the pad or the form returns there */
  double shakeAt; /* a wrong PIN: the message shakes */
} P;
static Screen overlay;
static void kids_applied(int id);
static void kids_session_reset(void);
static void kids_submit(int index, const char *pin, NvDoneCb done, void *ud);

int profiles_is_open(void) {
  return P.open;
}
static void close_now(void) {
  if (!P.open)
    return;
  if (P.kids == 2)
    kids_switch_end();
  P.open = 0;
  P.outAt = app_now();
  if (app_overlay == &overlay)
    app_overlay = NULL;
}
static void leave_for(int index) {
  int mode = P.mode;
  int switched = P.kids == 2 && index != prof_current() && kids_switch_permitted();
  int kept = prof_kept(index);
  if (switched)
    prof_select(index); /* consume the verified switch before the chooser closes */
  close_now();
  if (switched && prof_current() != index)
    return;
  kids_session_reset();
  if (mode == PF_SIGNIN) {
    login_profile_go(index);
    return;
  }
  if (!switched && index == prof_current())
    return; /* the one already behind */
  if (!kept && !kids_active()) {
    static char arg[32];
    snprintf(arg, sizeof arg, "load:%d", index);
    board_invalidate_all();
    app_go(SCR_LOGIN, arg, 1);
    return;
  } /* first time on this device: the loading screen while it comes down */
  if (!switched)
    prof_select(index);
  board_invalidate_all();
  if (kids_active()) {
    btr_release();
    sync_after_switch();
    return;
  }
  topNav.idx = NAV_HOME;
  extern void app_go_tab(Scr s);
  int home = SCR == SCR_HOME;
  app_go_tab(SCR_HOME); /* (Back does not go to the pages the last profile had open) */
  if (home)
    board_rebuild();
  sync_after_switch();
}
static void on_pin(int ok, const char *err, void *ud) {
  (void)ud;
  P.busy = 0;
  if (!P.open || !P.pinMode)
    return;
  if (ok) {
    void (*f)(int) = P.onPin;
    int idx = P.pinFor.index;
    if (f) {
      close_now();
      f(idx);
      return;
    }
    leave_for(idx);
    return;
  }
  P.pin[0] = P.pinFirst[0] = 0;
  snprintf(P.err, sizeof P.err, "%s", T(err ? err : "Wrong PIN"));
  P.shakeAt = app_now();
}
static int can_add(void) {
  return P.kids != 2 && prof_can_add();
}
static void back_out(void) {
  void (*b)(void) = P.back;
  P.back = NULL;
  close_now();
  if (b)
    b();
} /* Back out of the pad or the form opened by the panel: the panel again */
static int tile_count(void) {
  int n = prof_count();
  if (n > MAXP)
    n = MAXP;
  return n + can_add();
}
static void on_added(int ok, const char *err, void *ud) {
  (void)ud;
  P.busy = 0;
  if (!P.open || !P.addMode)
    return;
  if (!ok) {
    snprintf(P.err, sizeof P.err, "%s", T(err ? err : "Couldn\xe2\x80\x99t add the profile"));
    return;
  }
  P.addMode = 0;
  P.err[0] = 0;
  osk_close(&P.osk);
  NvProfile p;
  for (int i = 0; i < prof_count() && i < MAXP; i++)
    if (prof_get(i, &p) && !strcasecmp(p.name, P.addName))
      P.idx = i;
}
static void add_open(void) {
  P.addMode = 1;
  P.addName[0] = 0;
  P.err[0] = 0;
  if (osk_system()) {
    osk_system_open(P.addName, KB_NAME);
    return;
  }
  osk_open(&P.osk);
  P.osk.shift = 1;
}
static void add_submit(void) {
  size_t n = strlen(P.addName);
  while (n && P.addName[n - 1] == ' ')
    P.addName[--n] = 0;
  if (!n) {
    snprintf(P.err, sizeof P.err, "%s", T("Enter a name"));
    return;
  }
  if (P.rename) { /* the profile in use gets this name */
    if (!prof_rename(prof_current(), P.addName)) {
      snprintf(P.err, sizeof P.err, "%s", T("Another profile has that name"));
      return;
    }
    close_now();
    return;
  }
  P.busy = 1;
  prof_add(P.addName, on_added, NULL);
}
static void choose(int i) {
  if (i >= prof_count()) {
    add_open();
    return;
  }
  NvProfile p;
  if (!prof_get(i, &p))
    return;
  if (!p.pin) {
    leave_for(p.index);
    return;
  }
  P.pinFor = p;
  P.pinMode = 1;
  P.pad = 0;
  P.pin[0] = 0;
  P.err[0] = 0;
}
static void pad_press(int k) {
  if (P.busy)
    return;
  size_t n = strlen(P.pin);
  P.err[0] = 0;
  if (k == 9) {
    if (n)
      P.pin[n - 1] = 0;
    return;
  }
  if (k == 11) {
    if (P.setPin) { /* choosing the PIN of the profile in use: this device keeps it */
      if (n < 4) {
        snprintf(P.err, sizeof P.err, "%s", T("Use 4 to 8 digits"));
        P.shakeAt = app_now();
        return;
      }
      if (!P.pinFirst[0]) { /* the first time: the same PIN once more before it is kept (a wrong digit would lock it) */
        snprintf(P.pinFirst, sizeof P.pinFirst, "%s", P.pin);
        P.pin[0] = 0;
        return;
      }
      if (strcmp(P.pin, P.pinFirst)) {
        P.pin[0] = P.pinFirst[0] = 0;
        snprintf(P.err, sizeof P.err, "%s", T("The PINs don\xe2\x80\x99t match"));
        P.shakeAt = app_now();
        return;
      }
      if (P.submit) {
        P.busy = 1;
        P.submit(P.pinFor.index, P.pin, on_pin, NULL);
        return;
      }
      prof_pin_set(P.pinFor.index, P.pin);
      close_now();
      return;
    }
    if (n) {
      P.busy = 1;
      if (P.submit)
        P.submit(P.pinFor.index, P.pin, on_pin, NULL);
      else
        prof_verify_pin(P.pinFor.index, P.pin, on_pin, NULL);
    }
    return;
  }
  if (n < 8) {
    P.pin[n] = k == 10 ? '0' : (char)('1' + k);
    P.pin[n + 1] = 0;
  }
}
static int current_locked(void) {
  NvProfile p;
  for (int i = 0; i < prof_count(); i++)
    if (prof_get(i, &p) && p.index == prof_current())
      return p.pin;
  return 0;
}
int profiles_back_leaves(void) {
  return P.open && app_splash_done && !P.addMode && !P.pinMode && P.mode == PF_START && current_locked();
}
static int key(int k) {
  if (!P.open || (P.mode == PF_START && !app_splash_done))
    return 1;
  if (P.addMode) {
    if (P.busy)
      return 1;
    if (k == K_BACK && (!P.addName[0] || osk_system() || !P.osk.open)) { /* (no keys drawn: Escape cancels) */
      P.addMode = 0;
      P.err[0] = 0;
      osk_close(&P.osk);
      if (osk_system())
        nkb_close();
      if (P.direct)
        close_now();
      return 1;
    }
    if (osk_system()) {
      if (k == K_OK && nkb_on() && !SDL_IsTextInputActive() && (!P.addName[0] || P.err[0]))
        osk_system_open(P.addName, KB_NAME); /* OK reopens the field after a validation or server error. */
      else if (k == K_OK) {
        if (nkb_on())
          nkb_close();
        P.err[0] = 0;
        add_submit();
      }
      return 1;
    } /* a phone's or a TV's system keyboard: Enter (Done) adds it */
#if SB_WINDOWED
    if (k == K_OK && plat_text_input() && !app_ptr_pressing()) {
      P.err[0] = 0;
      add_submit();
      return 1;
    } /* a keyboard's Enter: done (a click types the key under it) */
#endif
    P.err[0] = 0;
    if (osk_key(&P.osk, k, P.addName, 21) == 2)
      add_submit();
    return 1;
  }
  if (P.pinMode) {
    if (k == K_BACK) {
      P.pinMode = 0;
      P.err[0] = 0;
      if (P.back)
        back_out();
      else if (P.setPin || P.onPin)
        close_now();
      return 1;
    }
    int c = P.pad % 3, r = P.pad / 3;
    if (k == K_LEFT && c > 0)
      P.pad--;
    else if (k == K_RIGHT && c < 2)
      P.pad++;
    else if (k == K_UP && r > 0)
      P.pad -= 3;
    else if (k == K_DOWN && r < 3)
      P.pad += 3;
    else if (k == K_OK)
      pad_press(P.pad);
    return 1;
  }
  int n = tile_count();
  if (k == K_LEFT && P.idx > 0)
    P.idx--;
  else if (k == K_RIGHT && P.idx < n - 1)
    P.idx++;
  else if (k == K_OK)
    choose(P.idx);
  else if (k == K_BACK) {
    if (P.mode == PF_SIGNIN) {
      close_now();
      login_back_to_form();
    } else if (P.mode == PF_START && current_locked()) {
#if !SB_MAC_UI && !SB_WINDOWED && !SB_NO_SELF_QUIT
      app_quit(); /* (tvOS: the remote's Menu goes to the system first, remote_tvos.m; a keyboard's Escape: nothing) */
#endif
    } else
      close_now();
  }
  return 1;
}
static void tick(float dt) {
  osk_tick(&P.osk, dt);
  float a = dt * 14 > 1 ? 1 : dt * 14;
  for (int i = 0; i < MAXP; i++)
    P.foc[i] += ((i == P.idx && !P.pinMode ? 1.0f : 0.0f) - P.foc[i]) * a;
}
static void h_foc(int i, int b) {
  (void)b;
  if (!P.pinMode)
    P.idx = i;
  else
    P.pad = i;
}
static void h_act(int i, int b) {
  (void)b;
  if (!P.open)
    return;
  if (P.pinMode)
    pad_press(i);
  else {
    P.idx = i;
    choose(i);
  }
}
/* the profile's picture in its circle (as Nuvio: the whole picture, cropped round); 0 while it loads or when there is
 * none */
int profile_avatar_draw(const char *av, float x, float y, float D) {
  return profile_avatar_draw_r(av, x, y, D, D / 2);
}
int profile_avatar_draw_r(const char *av, float x, float y, float D, float r) {
  GLuint t = av && *av ? img_get_shaped(av, (int)D, (int)D, r, 1) : 0;
  if (t)
    gfx_image(t, x, y, D, D, 0, WHITE_A(255), 0, 0, 1, 1);
  return t != 0;
} /* (rounded square: the bar and the profile panel, as Netflix's) */
static void disc(float x, float y, float D, unsigned color, const char *name, const char *av, float foc, int lock, int id) {
  float s = 1 + 0.12f * foc, cx = x + D / 2, cy = y + D / 2, r = D * 0.14f; /* rounded as the bar's and the menu's */
  gfx_scale_push(s, s, cx, cy);
  gfx_opacity_push(0.62f + 0.38f * foc); /* the others a step back */
  gfx_rrect(x, y, D, D, r, RGB((color >> 16) & 255, (color >> 8) & 255, color & 255));
  if (!profile_avatar_draw_r(av, x, y, D, r)) { /* no picture (yet): its colour and the initial */
    char ini[8] = { 0 };
    {
      const unsigned char *u = (const unsigned char *)name;
      int len = !*u ? 0 : (*u & 0x80) ? ((*u & 0xe0) == 0xc0 ? 2 : (*u & 0xf0) == 0xe0 ? 3 : 4) : 1;
      memcpy(ini, name, (size_t)len);
    }
    if (ini[0] >= 'a' && ini[0] <= 'z')
      ini[0] -= 32;
    float px = D * 0.46f;
    text_draw(ini, cx, cy - text_line_height(px) / 2, px, 600, WHITE_A(255), 0, 0, ALIGN_CENTER);
  }
  gfx_opacity_pop();
  gfx_scale_pop();
  int ph = form_touch();
  float ny = y + D + (ph ? 10 : 34);
  int npx = ph ? 15 : 32;
  text_draw(name, cx, ny + 8 * foc, npx, foc > 0.5f ? 600 : 500, WHITE_A(foc > 0.5f ? 255 : 160), 0, D + 40,
            ALIGN_CENTER);
  char scope[160];
  if (prof_local())
    sp_scope(id, scope, sizeof scope);
  else
    nv_scope(id, scope, sizeof scope);
  int limit = kids_profile_limit(scope);
  if (limit >= 0) {
    char label[128];
    snprintf(label, sizeof label, "%s · %d%s", T("Kids profile"), limit, lock ? " · PIN" : "");
    text_draw(label, cx, ny + text_line_height(npx) + 10, ph ? 11 : 22, 600, WHITE_A(222), 0, D+46, ALIGN_CENTER);
  } else if (lock)
    text_draw(T("PIN"), cx, ny + text_line_height(npx) + 4, ph ? 11 : 22, 600, WHITE_A(150), 1, 0, ALIGN_CENTER);
}
static void add_tile(float x, float y, float D, float foc) {
  float s = 1 + 0.12f * foc, cx = x + D / 2, cy = y + D / 2, r = D * 0.14f, l = D * 0.34f, t = D * 0.035f;
  gfx_scale_push(s, s, cx, cy);
  gfx_ring(x, y, D, D, r, 2, WHITE_A((int)(110 + 120 * foc)));
  gfx_rrect(cx - l / 2, cy - t / 2, l, t, t / 2, WHITE_A((int)(170 + 85 * foc)));
  gfx_rrect(cx - t / 2, cy - l / 2, t, l, t / 2, WHITE_A((int)(170 + 85 * foc))); /* a drawn plus, not a glyph */
  gfx_scale_pop();
  text_draw(T("Add profile"), cx, y + D + (form_touch() ? 10 : 34) + 8 * foc, form_touch() ? 15 : 32,
            foc > 0.5f ? 600 : 500, WHITE_A(foc > 0.5f ? 255 : 160), 0, D + 40, ALIGN_CENTER);
}
static void draw(void) {
  if (!P.was)
    return;
  double t = app_now();
  float op;
  if (P.open) {
    op = (float)(t - P.at) / 0.2f;
    if (op > 1)
      op = 1;
  } else {
    op = 1 - (float)(t - P.outAt) / 0.18f;
    if (op <= 0)
      return;
  }
  gfx_opacity_push(op);
  if (P.mode == PF_SIGNIN)
    login_backdrop_draw();
  else
    gfx_rect(0, 0, SB_W, SB_H,
             (P.mode == PF_START && current_locked()) || P.pinMode || P.addMode
                 ? PAGE | 0xff000000u
                 : RGBA(14, 14, 16, 230)); /* a locked profile's Home shows nothing until its PIN; (the scrim: the
                                              page's own neutral grey, no blue) */
  if (P.open)
    hit_shield(0, 0, SB_W, SB_H);
  if (P.addMode) {
    int ph = form_touch();
    float kw = ph ? SB_W - 32 : 10 * 76 + 9 * 8, fx = SB_W / 2 - kw / 2, fy = ph ? 120 : 270, fh = ph ? 52 : 92;
    char shown[32];
    snprintf(shown, sizeof shown, "%s|", P.addName);
    text_draw(P.rename ? T("Rename profile") : T("Add profile"), SB_W / 2, ph ? 50 : 130, ph ? 26 : 60, 700,
              WHITE_A(255), -0.5f, 0, ALIGN_CENTER);
    gfx_rrect(fx, fy, kw, fh, ph ? 12 : 20, WHITE_A(26));
    text_draw(shown, SB_W / 2, fy + fh / 2 - text_line_height(ph ? 18 : 38) / 2, ph ? 18 : 38, 600, WHITE_A(240), 0,
              kw - 40, ALIGN_CENTER);
    if (P.busy || P.err[0])
      text_draw(P.busy ? T("Adding\xe2\x80\xa6") : P.err, SB_W / 2, fy + fh + 14, ph ? 14 : 26, 500,
                P.busy ? WHITE_A(190) : RGB(0xff, 0x9a, 0x9a), 0, SB_W - 32, ALIGN_CENTER);
    if (!ph)
      osk_draw(&P.osk, fx, fy + fh + 66, kw);
  } else if (!P.pinMode && form_touch()) { /* a phone: three a row */
    int n = tile_count(), cols = n < 3 ? n : 3, rows = (n + 2) / 3;
    float D = 92, G = 28, RH = D + 54, W = cols * D + (cols - 1) * G, y0 = SB_H / 2 - rows * RH / 2;
    text_draw(T("Who\xe2\x80\x99s watching?"), SB_W / 2, y0 - 64, 26, 800, WHITE_A(255), -0.4f, SB_W - 32,
              ALIGN_CENTER);
    for (int i = 0; i < n; i++) {
      NvProfile p;
      int real = prof_get(i, &p);
      int r = i / 3, c = i % 3, inRow = r == rows - 1 ? n - r * 3 : cols;
      float rw = inRow * D + (inRow - 1) * G;
      float px = SB_W / 2 - rw / 2 + c * (D + G), py = y0 + r * RH;
      (void)W;
      if (real)
        disc(px, py, D, p.color, p.name, p.avatar, 0, p.pin, p.index);
      else
        add_tile(px, py, D, 0);
      if (P.open)
        hit_act(px, py, D, D + 30, h_act, i, 0);
    }
  } else if (!P.pinMode) {
    int n = tile_count();
    float D = n <= 5 ? 190 : 140, G = n <= 5 ? 64 : 40, W = n * D + (n - 1) * G, x = SB_W / 2 - W / 2,
          y = SB_H / 2 - D / 2 - 30;
    text_draw(T("Who\xe2\x80\x99s watching?"), SB_W / 2, y - 150, 56, 600, WHITE_A(255), -0.4f, 0, ALIGN_CENTER);
    for (int i = 0; i < n; i++) {
      NvProfile p;
      int real = prof_get(i, &p);
      float px = app_rtl() ? x + W - D - i * (D + G) : x + i * (D + G);
      if (real)
        disc(px, y, D, p.color, p.name, p.avatar, P.foc[i], p.pin, p.index);
      else
        add_tile(px, y, D, P.foc[i]);
      if (P.open)
        hit_add(px, y, D, D, h_foc, h_act, i, 0);
    }
  } else {
    static const char *const L[12] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "<", "0", "OK" };
    int ph = form_touch();
    float K = ph ? 0.6f : 1; /* a phone: the same pad, smaller, and no highlight (a finger presses the key itself) */
    float KW = 130 * K, KH = 92 * K, G = 14 * K, pw = 3 * KW + 2 * G, x0 = SB_W / 2 - pw / 2, y0 = SB_H / 2 - 110 * K;
    text_draw(P.setPin ? T(P.pinFirst[0] ? "Enter it again" : "Choose a PIN") : T("Enter PIN"), SB_W / 2, y0 - 240 * K, (int)(52 * K), 700, WHITE_A(255),
              -0.5f, 0, ALIGN_CENTER);
    text_draw(P.pinFor.name, SB_W / 2, y0 - 240 * K + text_line_height((int)(52 * K)) + 4, (int)(30 * K), 500,
              WHITE_A(190), 0, 800, ALIGN_CENTER);
    size_t n = strlen(P.pin);
    float DS = 26 * K, DG = 22 * K, dw = n ? n * DS + (n - 1) * DG : 0;
    for (size_t i = 0; i < n; i++)
      gfx_rrect(SB_W / 2 - dw / 2 + i * (DS + DG), y0 - 66 * K, DS, DS, DS / 2, WHITE_A(P.busy ? 110 : 240));
    if (P.err[0] || (P.busy && n)) {
      float st = (float)(app_now() - P.shakeAt), sx = st < 0.3f ? 14 * sinf(st * 63) * (1 - st / 0.3f) : 0;
      text_draw(P.err[0] ? P.err : T("Checking…"), SB_W / 2 + sx, y0 - (30 + 36) * K + (P.err[0] ? 0 : 44 * K),
                (int)(26 * K), 500, P.err[0] ? RGB(0xff, 0x9a, 0x9a) : WHITE_A(170), 0, SB_W - 32, ALIGN_CENTER);
    } /* a wrong PIN shakes once (3 swings, 0.3 s); while it is checked, the dots dim and say so */
    for (int i = 0; i < 12; i++) {
      float x = x0 + (i % 3) * (KW + G), y = y0 + (i / 3) * (KH + G);
      int foc = ph ? touch_pressed(h_foc, h_act, i, 0) : i == P.pad;
      gfx_rrect(x, y, KW, KH, 20 * K, foc ? WHITE_A(240) : WHITE_A(26));
      text_draw(L[i], x + KW / 2, y + KH / 2 - text_line_height((int)(36 * K)) / 2, (int)(36 * K), 700,
                foc ? RGB(10, 10, 16) : WHITE_A(235), 0, 0, ALIGN_CENTER);
      if (P.open)
        hit_add(x, y, KW, KH, h_foc, h_act, i, 0);
    }
  }
  gfx_opacity_pop();
}
/* a keyboard types the new profile's name (Backspace comes as "\b") */
static void text_in(const char *u) {
  if (!P.open || !u)
    return;
  if (!strcmp(u, "\b") && (!P.addMode || !P.addName[0])) {
    key(K_BACK);
    return;
  } /* Backspace with nothing to delete: Back */
  if (!P.addMode || P.busy)
    return;
  size_t n = strlen(P.addName);
  if (!strcmp(u, "\b")) {
    if (n) {
      n--;
      while (n && (P.addName[n] & 0xc0) == 0x80)
        n--;
      P.addName[n] = 0;
    }
    P.err[0] = 0;
    return;
  }
  if ((unsigned char)u[0] < ' ')
    return;
  size_t m = strlen(u);
  if (n + m >= 21)
    return;
  memcpy(P.addName + n, u, m + 1);
  P.osk.shift = 0;
  P.err[0] = 0;
}
static Screen overlay = { NULL, NULL, key, tick, draw, NULL, NULL, text_in };
void profiles_at_start(void) {
  if (kids_active())
    return;
  if (!sb_signed_in())
    return;
  if ((prof_count() > 1 && strcmp(store_get("askProfile", "true"), "false")) || current_locked())
    profiles_open(PF_START);
}
void profiles_open(int mode) {
  fprintf(stderr, "[profiles] open, mode %d\n", mode);
  P.open = 1;
  P.was = 1;
  P.back = NULL;
  P.direct = P.setPin = P.rename = 0;
  P.onPin = NULL;
  P.submit = NULL;
  P.kids = 0;
  P.pinFirst[0] = 0;
  P.mode = mode;
  P.pinMode = 0;
  P.addMode = 0;
  P.osk.open = 0;
  P.osk.a.v = 0;
  P.busy = 0;
  P.err[0] = 0;
  P.idx = 0;
  P.at = app_now();
  NvProfile p;
  for (int i = 0; i < prof_count() && i < MAXP; i++)
    if (prof_get(i, &p) && p.index == prof_current())
      P.idx = i;
  app_overlay = &overlay;
}
/* ---- the profile panel's way in (screens/profpanel.c) ---- */
void profiles_switch(int i) {
  NvProfile p;
  if (prof_get(i, &p))
    leave_for(p.index);
}
void profiles_open_pin(int i, void (*back)(void)) {
  NvProfile p;
  if (!prof_get(i, &p))
    return;
  profiles_open(PF_SWITCH);
  P.back = back;
  P.idx = i;
  P.pinFor = p;
  P.pinMode = 1;
  P.pad = 0;
  P.pin[0] = 0;
  P.err[0] = 0;
}
/* Settings, for a Stremio account: the add form straight away, or the pad that chooses the PIN of the profile in use */
void profiles_open_add(void) {
  profiles_open(PF_SWITCH);
  P.direct = 1;
  add_open();
}
void profiles_open_set_pin(void) {
  NvProfile p;
  for (int i = 0; i < prof_count(); i++)
    if (prof_get(i, &p) && p.index == prof_current()) {
      profiles_open(PF_SWITCH);
      P.setPin = 1;
      P.pinFor = p;
      P.pinMode = 1;
      P.pad = 0;
      P.pin[0] = P.pinFirst[0] = 0;
      return;
    }
}
/* the pad for the profile at list position i, to prove its PIN only: done(index) runs when it is right, Back leaves */
void profiles_ask_pin(int i, void (*done)(int index)) {
  NvProfile p;
  if (!prof_get(i, &p))
    return;
  profiles_open_pin(i, NULL);
  P.onPin = done;
}
void profiles_open_rename(void) {
  profiles_open(PF_SWITCH);
  P.direct = P.rename = 1;
  add_open();
  snprintf(P.addName, sizeof P.addName, "%s", prof_name());
  P.osk.shift = 0;
}

/* Kids uses a separate, opaque browser. No underlying regular-profile card,
   artwork, preview or search suggestion is drawn while the lock is set. */
enum { KH_HOME, KH_CATALOG, KH_RECS, KH_LIST, KH_CW, KH_SEARCH, KH_LIVE };
static const char *const kidTabs[] = {"Home", "Catalogue", "For You", "My List", "Continue Watching", "Search", "Live TV"};
#define KIDS_MAX 80
#define KIDS_PARALLEL 4 /* titles whose certificate is being asked for at once */
typedef struct {
  char id[64], type[16], name[256], vid[80];
  Rating certificate;
  unsigned ratingToken; /* the certificate is being asked for (0: not asked, or answered) */
  double ratingDeadline;
} KidTitle;
static struct {
  KidTitle rows[KIDS_MAX], playing;
  int tab, count, checked, nextToRate, inFlight, shown, index, ready, editing, letter;
  int visible[KIDS_MAX];
  int menu, age, operation;
  Tween scroll;
  FPill tabs, options;
  double chooserUntil;
  char query[32];
  char scope[160];
  int limit;
  unsigned generation, request, sourceVersion, language;
} K = { .index = -1 };
static const char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 <-";
int kids_active(void) {
  return device_kids_active();
}
static int kids_pad(void) { /* the parent PIN pad is up over the browser */
  return P.open && P.kids;
}
static void kids_reset(void) {
  K.generation++;
  K.request++;
  K.ready = K.count = K.checked = K.nextToRate = K.inFlight = K.shown = 0;
  K.index = -1;
  tween_set(&K.scroll, 0);
  memset(&K.playing, 0, sizeof K.playing);
}
static void kids_session_reset(void) {
  K.menu = K.tab = K.editing = K.letter = 0;
  K.query[0] = 0;
  fpill_snap(&K.tabs);
  fpill_snap(&K.options);
  kids_reset();
}
static void kids_applied(int id) {
  (void)id;
  btr_release();
  kids_session_reset();
  memset(P.pinFirst, 0, sizeof P.pinFirst);
  memset(P.pin, 0, sizeof P.pin);
  if (kids_switch_permitted()) {
    profiles_open(PF_SWITCH);
    P.kids = 2;
    K.chooserUntil = app_now() + 60;
  } else if (!kids_active()) {
    board_invalidate_all();
    topNav.idx = NAV_HOME;
    extern void app_go_tab(Scr s);
    app_go_tab(SCR_HOME);
    board_rebuild();
  }
}
static void kids_submit(int index, const char *pin, NvDoneCb done, void *ud) {
  int result;
  if (kids_profile_current())
    result = kids_profile_manage(K.operation, pin);
  else if (kids_active())
    result = device_kids_exit(pin); /* legacy device lock */
  else
    result = kids_profile_set(index, K.operation, pin);
  if (result == -2 || (result == 0 && device_kids_exit_wait() > 0)) {
    char m[96];
    int s = device_kids_exit_wait(), min = (s + 59) / 60;
    if (s < 60)
      snprintf(m, sizeof m, "Too many wrong PINs. Try again in %d s", s < 1 ? 1 : s);
    else
      snprintf(m, sizeof m, "Too many wrong PINs. Try again in %d min", min);
    done(0, m, ud);
    return;
  }
  done(result == 1, result == -1 ? "Could not save Kids mode. Try again" : NULL, ud);
}
void kids_request(int age) {
  K.operation = age;
  int index = prof_current(), leaving = kids_active();
  if (!index && !leaving)
    return;
  profiles_open(PF_SWITCH);
  P.pinFor = (NvProfile){ .index = index };
  snprintf(P.pinFor.name, sizeof P.pinFor.name, "%s", T("Parent PIN for this TV"));
  P.kids = 1;
  P.submit = kids_submit;
  P.onPin = kids_applied;
  P.setPin = !leaving; /* a separate parent PIN, never needed to open an unlocked child profile */
  P.pinMode = 1;
  P.pad = 0;
  P.pin[0] = P.pinFirst[0] = 0;
}
static int kids_live(const KidTitle *t) {
  return device_kids_live() && !strcmp(t->type, "tv");
}
int kids_playable(const char *type, const char *id, const char *vid) {
  if (!kids_active())
    return 1;
  KidTitle *t = &K.playing;
  return kids_video_allowed(t->type, t->id, &t->certificate, device_kids_limit(), device_kids_live(), type, id, vid);
}
static void kids_add(const char *type, const char *id, const char *name, const char *vid) {
  if (!*id || !*name || K.count >= KIDS_MAX || strlen(id) >= sizeof K.rows[0].id || strlen(vid) >= sizeof K.rows[0].vid)
    return;
  if (K.tab == KH_LIVE) {
    if (!device_kids_live() || strcmp(type, "tv"))
      return;
  } else if ((strcmp(type, "movie") && strcmp(type, "series")) || !sb_is_imdb(id))
    return;
  for (int i = 0; i < K.count; ++i)
    if (!strcmp(id, K.rows[i].id))
      return;
  KidTitle *t = &K.rows[K.count++];
  memset(t, 0, sizeof *t);
  snprintf(t->id, sizeof t->id, "%s", id);
  snprintf(t->type, sizeof t->type, "%s", type);
  snprintf(t->name, sizeof t->name, "%s", name);
  if (!strcmp(type, "series") && !*vid)
    snprintf(t->vid, sizeof t->vid, "%s:1:1", id);
  else
    snprintf(t->vid, sizeof t->vid, "%s", *vid ? vid : id);
}
static void kids_items(ItemList *l) {
  /* Reserve room for both films and series even if one source responds first. */
  int cap = K.tab == KH_HOME ? K.count + KIDS_MAX / 4 : KIDS_MAX;
  for (int i = 0; l && i < l->n && K.count < cap; ++i) {
    Item *it = &l->items[i];
    kids_add(it->type, it->id, it->name, it->videoId);
  }
}
static void kids_result(ItemList *l, int cached, void *ud) {
  (void)cached;
  if ((unsigned)(uintptr_t)ud == K.generation && kids_active())
    kids_items(l);
  if (l)
    itemlist_free(l);
}
/* the tabs that come from this device (not from an addon's catalogue) follow their source: a "For You" asked for before
   its page was ready, or a list that changed since, is built again */
static int kids_local_tab(void) {
  return K.tab == KH_RECS || K.tab == KH_LIST || K.tab == KH_CW;
}
static unsigned kids_source_version(void) {
  return K.tab == KH_RECS ? recs_version() : lib_version();
}
static int kids_catalog_current(void) {
  char scope[160];
  prof_scope(scope, sizeof scope);
  return !strcmp(K.scope, scope) && K.limit == device_kids_limit() && K.language == i18n_gen();
}
static void kids_load(void) {
  prof_scope(K.scope, sizeof K.scope);
  K.limit = device_kids_limit();
  K.language = i18n_gen();
  K.ready = 1;
  K.sourceVersion = kids_local_tab() ? kids_source_version() : 0;
  ItemList l = {0};
  if (K.tab == KH_CW) {
    lib_cw_items(&l);
    kids_items(&l);
    itemlist_clear(&l);
  } else if (K.tab == KH_LIST) {
    const cJSON *x;
    cJSON_ArrayForEach(x, lib_all())
      if (!js_bool(x, "removed", 0))
        kids_add(js_str(x, "type", ""), js_str(x, "_id", ""), js_str(x, "name", ""), "");
  } else if (K.tab == KH_RECS) {
    for (int i = 0; i < recs_rows_k(0) && K.count < KIDS_MAX; i++) {
      recs_row_items_k(0, i, &l);
      kids_items(&l);
      itemlist_clear(&l);
    }
  } else {
    CatalogDef *defs = calloc(8, sizeof *defs);
    if (!defs)
      return;
    int n = 0;
    if (K.tab == KH_SEARCH && *K.query)
      n = sb_search_defs_type(K.query, defs, 8, 0);
    else if (K.tab == KH_LIVE)
      n = sb_live_defs(defs, 8);
    else if (K.tab == KH_CATALOG)
      n = sb_all_defs(defs, 8);
    else if (K.tab == KH_HOME)
      n = sb_family_defs(defs, 8);
    for (int i = 0; i < n; ++i) {
      void *token = (void *)(uintptr_t)K.generation;
      if (K.tab == KH_SEARCH)
        sb_search_catalog(defs[i].url, defs[i].type, 20, 0, kids_result, token);
      else
        sb_catalog(&defs[i], kids_result, token);
    }
    free(defs);
  }
}
/* one title's certificate answered (or given up on): it is listed only when it passes, under the name the service that
   rated it gives (an addon's own name and pictures for it are never shown) */
static void finish_rating(int i, const Rating *rating) {
  KidTitle *t = &K.rows[i];
  if (!t->ratingToken)
    return;
  t->ratingToken = 0;
  K.inFlight--;
  K.checked++;
  if (kids_live(t)) {
    K.visible[K.shown++] = i;
    return;
  }
  if (!kids_allowed(rating, device_kids_limit()) || !*rating->title)
    return;
  t->certificate = *rating;
  snprintf(t->name, sizeof t->name, "%s", rating->title);
  K.visible[K.shown++] = i;
}
static void kids_rated(const Rating *rating, void *ud) {
  unsigned token = (unsigned)(uintptr_t)ud;
  if (!token || !kids_active())
    return;
  for (int i = 0; i < K.nextToRate; ++i)
    if (K.rows[i].ratingToken == token) {
      finish_rating(i, rating);
      return;
    }
}
void kids_tick(float dt) {
  if (kids_pad()) {
    if (P.kids == 2 && app_now() >= K.chooserUntil) {
      close_now();
      return;
    }
    tick(dt);
    return;
  }
  fpill_tick(&K.tabs, dt);
  fpill_tick(&K.options, dt);
  tween_tick(&K.scroll, dt);
  K.playing.id[0] = 0; /* back in the browser: revoke the playback grant */
  if (K.tab != KH_LIVE && !tmdb_has_key()) {
    if (K.ready)
      kids_reset();
    return;
  }
  if (K.ready && !kids_catalog_current())
    kids_session_reset();
  if (K.ready && kids_local_tab() && K.sourceVersion != kids_source_version())
    kids_reset();
  if (!K.ready)
    kids_load();
  for (int i = 0; i < K.nextToRate; ++i)
    if (K.rows[i].ratingToken && app_now() > K.rows[i].ratingDeadline)
      finish_rating(i, NULL); /* (a slow answer does not hold the others back) */
  while (K.inFlight < KIDS_PARALLEL && K.nextToRate < K.count) {
    int i = K.nextToRate++;
    KidTitle *t = &K.rows[i];
    t->ratingToken = ++K.request;
    t->ratingDeadline = app_now() + 12;
    K.inFlight++;
    if (kids_live(t))
      finish_rating(i, NULL);
    else
      rating_get_local(t->type, t->id, kids_rated, (void *)(uintptr_t)t->ratingToken);
  }
}
void kids_key(int k) {
  if (kids_pad()) {
    key(k);
    return;
  }
  int step = k == K_RIGHT ? 1 : k == K_LEFT ? -1 : 0;
  if (K.menu) {
    if (k == K_BACK)
      K.menu = 0;
    else if (k == K_DOWN && K.menu < 4)
      K.menu++;
    else if (k == K_UP && K.menu > 1)
      K.menu--;
    else if (step && K.menu == 2) {
      K.age += step;
      K.age = K.age < 0 ? 0 : K.age > 17 ? 17 : K.age;
    } else if (k == K_OK) {
      if (K.menu == 4)
        K.menu = 0;
      else {
        kids_request(K.menu == 1 ? KIDS_SWITCH : K.menu == 2 ? K.age : KIDS_REMOVE);
      }
    }
    return;
  }
  if (K.editing) {
    int n = (int)strlen(letters);
    K.letter = (K.letter + n + step) % n;
    if (k == K_BACK || k == K_DOWN) {
      K.editing = 0;
      kids_reset();
    } else if (k == K_OK) {
      size_t len = strlen(K.query);
      char c = letters[K.letter];
      if (c == '<') {
        if (len)
          K.query[len - 1] = 0;
      } else if (len + 1 < sizeof K.query) {
        K.query[len] = c;
        K.query[len + 1] = 0;
      }
    }
  } else if (k == K_BACK) {
    if (!kids_profile_current())
      kids_request(KIDS_REMOVE);
    else {
      K.menu = 1;
      K.age = device_kids_limit();
      fpill_snap(&K.options);
    }
  } else if (step && K.index < 0) {
    int n = device_kids_live() ? 7 : 6;
    K.tab = (K.tab + n + step) % n;
    kids_reset();
  } else if (step) {
    int to = K.index + step;
    if (to >= 0 && to < K.shown)
      K.index = to;
  } else if (k == K_UP && K.index >= 0)
    K.index = K.index < 6 ? -1 : K.index - 6;
  else if (k == K_DOWN && K.shown) {
    if (K.index < 0)
      K.index = 0;
    else if ((K.index/6 + 1)*6 < K.shown)
      K.index = K.index + 6 < K.shown ? K.index + 6 : K.shown - 1;
  } else if (k == K_OK && K.index < 0 && K.tab == KH_SEARCH)
    K.editing = 1;
  else if (k == K_OK && K.index < 0 && K.shown)
    K.index = 0;
  else if (k == K_OK && K.index >= 0 && K.index < K.shown && kids_catalog_current() && (K.tab == KH_LIVE || tmdb_has_key())) {
    K.playing = K.rows[K.visible[K.index]];
    if (!kids_playable(K.playing.type, K.playing.id, K.playing.vid)) {
      K.playing.id[0] = 0;
      return;
    }
    player_choose_restricted(K.playing.type, K.playing.id, K.playing.vid, K.playing.name);
  }
}
static void kids_menu_draw(void) {
  const char *rows[] = {"Switch profile", "Maximum age for this profile", "Remove Kids restriction", "Back"};
  float x = (SB_W - 900)/2;
  text_draw(T("Parent controls"), x, 180, 52, 700, WHITE_A(255), 0, 900, ALIGN_LEFT);
  text_draw(prof_name(), x, 258, 32, 500, WHITE_A(188), 0, 900, ALIGN_LEFT);
  fpill_to(&K.options, x, 340 + (K.menu-1)*104, 900, 88, app_motion_reduced() ? 0 : GLIDE_DUR);
  fpill_draw(&K.options, 18, 1);
  for (int i = 0; i < 4; i++) {
    float y = 340 + i*104;
    int focus = i+1 == K.menu;
    uint32_t ink = focus ? ACC_FG : WHITE_A(236);
    if (!focus)
      gfx_rrect(x, y, 900, 88, 18, WHITE_A(18));
    text_draw(T(rows[i]), x+32, y+44-text_line_height(30)/2, 30, 600, ink, 0, 650, ALIGN_LEFT);
    if (i == 1) {
      char age[32];
      snprintf(age, sizeof age, "‹   %d   ›", K.age);
      text_draw(age, x+866, y+44-text_line_height(30)/2, 30, 600, ink, 0, 186, ALIGN_RIGHT);
    }
    if (focus)
      a11y_focus(T(rows[i]));
  }
  text_draw_wrapped(T("Use left or right to change the age. Confirm changes with the parent PIN."),
                    x, 784, 900, 2, 26, 450, WHITE_A(180), 0, ALIGN_LEFT, 38);
}
static void kids_tabs_draw(void) {
  int count = device_kids_live() ? 7 : 6;
  float xs[7], widths[7], x = 64;
  for (int i = 0; i < count; i++) {
    xs[i] = x;
    widths[i] = fminf(text_width(T(kidTabs[i]), 27, 600, 0)+56, (SB_W-218)/count+35);
    x += widths[i]+16;
  }
  float offset = fminf(0, SB_W-64-xs[K.tab]-widths[K.tab]);
  gfx_offset_push(offset, 0);
  fpill_to(&K.tabs, xs[K.tab], 139, widths[K.tab], 66, app_motion_reduced() ? 0 : GLIDE_DUR);
  gfx_opacity_push(K.index < 0 ? 1 : .34f);
  fpill_draw(&K.tabs, -1, 1);
  gfx_opacity_pop();
  for (int i = 0; i < count; i++) {
    uint32_t ink = i == K.tab && K.index < 0 ? ACC_FG : WHITE_A(232);
    text_draw(T(kidTabs[i]), xs[i]+widths[i]/2, 172-text_line_height(27)/2, 27, 600, ink, 0,
              widths[i]-26, ALIGN_CENTER);
  }
  gfx_offset_pop();
  if (K.index < 0)
    a11y_focus(T(kidTabs[K.tab]));
}
static void kids_grid(void) {
  float w = (SB_W-128-5*28)/6, h = w*1.36f, stride = h+112;
  int row = K.index < 0 ? 0 : K.index/6;
  tween_to(&K.scroll, row*stride, app_motion_reduced() ? 0 : .22f, EASE_ROW);
  gfx_clip_push(0, 230, SB_W, SB_H-230);
  for (int i = 0; i < K.shown; i++) {
    KidTitle *t = &K.rows[K.visible[i]];
    float x = 64+(i%6)*(w+28), y = 268+(i/6)*stride-K.scroll.v;
    if (y > SB_H+12 || y+stride < 230)
      continue;
    int focus = K.index == i;
    unsigned long long id = lift_key(&K, i);
    lift_begin(id, focus, 0, x, y, w, h, 18);
    GLuint tex = 0;
    if (t->certificate.poster[0]) {
      char url[212];
      snprintf(url, sizeof url, "https://image.tmdb.org/t/p/w342%s", t->certificate.poster);
      tex = img_get_shaped(url, (int)w, (int)h, 18, 1);
    }
    if (tex)
      gfx_image(tex, x, y, w, h, 0, WHITE_A(255), 0, 0, 1, 1);
    else {
      gfx_rrect_v(x, y, w, h, 18, RGB(51,56,86), RGB(28,28,36));
      text_draw_wrapped(t->name, x+16, y+h*.33f, w-32, 3, 30, 650, WHITE_A(235), 0, ALIGN_LEFT, 40);
    }
    if (*t->certificate.rating) {
      gfx_rrect(x+14, y+14, 84, 44, 10, BLACK_A(205));
      text_draw(t->certificate.rating, x+56, y+36-text_line_height(23)/2, 23, 650, WHITE_A(250), 0, 76, ALIGN_CENTER);
    }
    lift_ring(id, x, y, w, h, 18);
    lift_end(id, x, y, w, h, 18);
    text_draw(t->name, x, y+h+21, 27, 600, WHITE_A(focus ? 255 : 220), 0, w, ALIGN_LEFT);
    text_draw(T(!strcmp(t->type,"series") ? "Series" : kids_live(t) ? "Live TV" : "Movie"),
              x, y+h+58, 23, 450, WHITE_A(155), 0, w, ALIGN_LEFT);
    if (focus)
      a11y_focus(t->name);
  }
  gfx_clip_pop();
}
void kids_draw(void) {
  gfx_rect(0, 0, SB_W, SB_H, RGB(17,17,20));
  if (kids_pad()) {
    draw();
    return;
  }
  if (K.menu) {
    kids_menu_draw();
    return;
  }
  char line[256], age[16];
  snprintf(age, sizeof age, "%d", device_kids_limit());
  snprintf(line, sizeof line, "%s   ·   %s   ·   %s", prof_name(), T("Kids profile"),
           T1("Up to age {age}", "age", age));
  text_draw(line, 72, 48, 35, 650, WHITE_A(245), 0, SB_W-680, ALIGN_LEFT);
  text_draw(T("Back: parent controls"), SB_W-72, 58, 25, 500, WHITE_A(184), 0, 540, ALIGN_RIGHT);
  kids_tabs_draw();
  if (K.editing) {
    snprintf(line, sizeof line, "%s   ‹   %c   ›", K.query, letters[K.letter]);
    text_draw(line, 80, 295, 42, 600, WHITE_A(255), 0, SB_W-160, ALIGN_LEFT);
    text_draw(T("OK to type, Down to search"), 80, 370, 28, 500, WHITE_A(196), 0, SB_W-160, ALIGN_LEFT);
    return;
  }
  if (!tmdb_has_key() && K.tab != KH_LIVE) {
    text_draw(T("A parent needs to set a TMDB key to check ratings."), SB_W/2, 460, 32, 500,
              WHITE_A(210), 0, SB_W-160, ALIGN_CENTER);
    return;
  }
  if (!K.shown)
    text_draw(T(K.tab == KH_SEARCH && !*K.query ? "Press OK to search" :
                K.checked < K.count ? "Checking ratings…" : "No eligible titles yet"),
              SB_W/2, 460, 32, 500, WHITE_A(190), 0, SB_W-160, ALIGN_CENTER);
  else if (kids_catalog_current())
    kids_grid();
}
