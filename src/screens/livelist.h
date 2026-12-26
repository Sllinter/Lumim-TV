/* Live TV programme guide and hero metadata for desktop and TV. */
#ifndef SB_LIVELIST_H
#define SB_LIVELIST_H
#include "core/stremio.h"
void livelist_draw(void);
int livelist_key(int k);
void livelist_tick(float dt);
void livelist_open(const Item *it); /* Play on a channel: it plays at once (one that is a list of videos: its page) */
int livelist_active(void);
int livelist_visible(void);
void livelist_guide(const Item *it);
void livelist_summary(const Item *it, char *meta, size_t mc, char *desc, size_t dc);
#endif
