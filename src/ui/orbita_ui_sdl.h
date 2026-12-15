#ifndef ORBITA_ARKOS_UI_SDL_H
#define ORBITA_ARKOS_UI_SDL_H

#include <SDL.h>
#include "xui.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct orbita_ui_sdl orbita_ui_sdl_t;

typedef struct {
    const char *id;       /* Store ProductId: image/cache lookup key */
    const char *name;
    unsigned flags;
    int game_index;
} orbita_ui_game_t;

typedef struct {
    const char *title;
    const orbita_ui_game_t *games;
    int count;
} orbita_ui_row_t;

typedef const xui_image_t *(*orbita_ui_image_provider_fn)(void *user,
                                                          const char *product_id,
                                                          int kind);

enum { ORBITA_UI_COVER = 0, ORBITA_UI_HERO = 1 };

orbita_ui_sdl_t *orbita_ui_sdl_create(SDL_Renderer *renderer, int output_width, int output_height);
void orbita_ui_sdl_set_games(orbita_ui_sdl_t *ui, const orbita_ui_game_t *games, int count);
void orbita_ui_sdl_set_rows(orbita_ui_sdl_t *ui, const orbita_ui_row_t *rows, int row_count);
void orbita_ui_sdl_set_image_provider(orbita_ui_sdl_t *ui,
                                      orbita_ui_image_provider_fn provider, void *user);
void orbita_ui_sdl_set_image_generation(orbita_ui_sdl_t *ui, unsigned generation);
void orbita_ui_sdl_set_focus(orbita_ui_sdl_t *ui, int row, int column);
void orbita_ui_sdl_get_focus(const orbita_ui_sdl_t *ui, int *row, int *column);
int orbita_ui_sdl_get_visible(const orbita_ui_sdl_t *ui,
                              const char **products, int max_products);
void orbita_ui_sdl_set_network(orbita_ui_sdl_t *ui, int kind);
int orbita_ui_sdl_render(orbita_ui_sdl_t *ui, uint32_t now_ms, int *animating);
int orbita_ui_sdl_render_status(orbita_ui_sdl_t *ui, const xui_status_t *status,
                                uint32_t now_ms, int *animating);
void orbita_ui_sdl_destroy(orbita_ui_sdl_t *ui);

#ifdef __cplusplus
}
#endif
#endif
