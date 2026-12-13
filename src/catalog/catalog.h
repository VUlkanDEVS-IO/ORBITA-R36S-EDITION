#ifndef ORBITA_CATALOG_H
#define ORBITA_CATALOG_H
#include <stddef.h>
typedef struct {
 char product[24];
 char name[128];
 char cover_url[512];
 int favorite;
 int recent;
 int recent_rank;
} oc_game_t;
int oc_init(void);
int oc_refresh_async(void);
void oc_poll(void);
int oc_busy(void);
int oc_count(void);
int oc_get(int index, oc_game_t *out);\nint oc_search_count(const char *query);\nint oc_search_get(const char *query, int index, oc_game_t *out);
int oc_count_favorites(void);
int oc_get_favorite(int index, oc_game_t *out);
int oc_count_recent(void);
int oc_get_recent(int index, oc_game_t *out);
int oc_toggle_favorite(const char *product);
int oc_touch_recent(const char *product);
int oc_cover_read(const char *product, unsigned char **data, size_t *size);
const char *oc_message(void);
void oc_shutdown(void);
#endif
