#ifndef ORBITA_ARKOS_UI_SDL_H
#define ORBITA_ARKOS_UI_SDL_H

#include <SDL.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct orbita_ui_sdl orbita_ui_sdl_t;

typedef struct {
    const char *id;
    const char *name;
    unsigned flags;
    int game_index;
} orbita_ui_game_t;

orbita_ui_sdl_t *orbita_ui_sdl_create(SDL_Renderer *renderer, int output_width, int output_height);
void orbita_ui_sdl_set_games(orbita_ui_sdl_t *ui, const orbita_ui_game_t *games, int count);
/* Copies RGB24 cover pixels into a bounded UI cache owned by the renderer. */
int orbita_ui_sdl_set_cover_rgb(orbita_ui_sdl_t *ui, const char *id,
                                const uint8_t *rgb, int width, int height, int stride);
void orbita_ui_sdl_clear_covers(orbita_ui_sdl_t *ui);
void orbita_ui_sdl_set_focus(orbita_ui_sdl_t *ui, int row, int column);
void orbita_ui_sdl_get_focus(const orbita_ui_sdl_t *ui, int *row, int *column);
void orbita_ui_sdl_set_network(orbita_ui_sdl_t *ui, int kind);
int orbita_ui_sdl_render(orbita_ui_sdl_t *ui, uint32_t now_ms, int *animating);
void orbita_ui_sdl_destroy(orbita_ui_sdl_t *ui);

#ifdef __cplusplus
}
#endif
#endif
