/* Live TV shelves, channel details and programme guide for desktop and TV. */
#ifndef SB_LIVELIST_H
#define SB_LIVELIST_H
#include "core/stremio.h"
void livelist_draw(void);
int livelist_key(int k);
void livelist_tick(float dt);
void livelist_open(const Item *it); /* OK on a channel: it plays at once (one that is a list of videos: its page) */
int livelist_on_category(void); /* the highlight is on a category, not on a channel */
#endif
