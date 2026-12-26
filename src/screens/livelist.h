/* Live TV programme guide and hero metadata for desktop and TV. */
#ifndef SB_LIVELIST_H
#define SB_LIVELIST_H
#include "core/stremio.h"
#define LIVE_TILE 236.0f
#define LIVE_TOP (SB_H >= 1170 ? 468.0f : 428.0f)
#define LIVE_ROW (SB_H >= 1170 ? 328.0f : 316.0f)
void livelist_reset(void);
int livelist_categories(void);
int livelist_details(void);
int livelist_included(int row);
void livelist_tile(const Item *it, float x, float y);
void livelist_draw(void);
int livelist_key(int k);
void livelist_tick(float dt);
void livelist_open(const Item *it); /* Play on a channel: it plays at once (one that is a list of videos: its page) */
int livelist_active(void);
int livelist_visible(void);
void livelist_guide(const Item *it);
#endif
