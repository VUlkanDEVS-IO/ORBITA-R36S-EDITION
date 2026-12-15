#ifndef ORBITA_CATALOG_H
#define ORBITA_CATALOG_H
#include <stddef.h>
typedef struct {
 char product[24];
 char name[128];
 char description[512];
 char cover_url[512];
 char hero_url[512];
 char screenshot_url[3][512];
 int is_new;
 int is_popular;
 int is_cloud;
 int is_console;
 int favorite;
 int recent;
 int recent_rank;
} oc_game_t;
int oc_init(void);
unsigned oc_catalog_generation(void);
int oc_refresh_async(void);
void oc_poll(void);
int oc_busy(void);
int oc_count(void);
int oc_get(int index, oc_game_t *out);
int oc_count_new(void);
int oc_get_new(int index, oc_game_t *out);
int oc_count_popular(void);
int oc_get_popular(int index, oc_game_t *out);
int oc_search_count(const char *query);
int oc_search_get(const char *query, int index, oc_game_t *out);
int oc_count_favorites(void);
int oc_get_favorite(int index, oc_game_t *out);
int oc_count_recent(void);
int oc_get_recent(int index, oc_game_t *out);
int oc_toggle_favorite(const char *product);
int oc_touch_recent(const char *product);
int oc_cover_read(const char *product, unsigned char **data, size_t *size);
int oc_hero_read(const char *product, unsigned char **data, size_t *size);
int oc_screenshot_read(const char *product, int index, unsigned char **data, size_t *size);
const char *oc_message(void);
void oc_shutdown(void);
#endif
