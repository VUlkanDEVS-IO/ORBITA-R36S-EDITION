#include "orbita_ui_sdl.h"
#include <SDL.h>
#include <stdio.h>

int main(void) {
    if (SDL_Init(SDL_INIT_VIDEO) != 0) return 1;
    SDL_Window *window = SDL_CreateWindow("ui-smoke", 0, 0, 640, 480, SDL_WINDOW_HIDDEN);
    if (!window) { SDL_Quit(); return 0; }
    SDL_Renderer *renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
    if (!renderer) { SDL_DestroyWindow(window); SDL_Quit(); return 0; }
    orbita_ui_sdl_t *ui = orbita_ui_sdl_create(renderer, 640, 480);
    if (!ui) { SDL_DestroyRenderer(renderer); SDL_DestroyWindow(window); SDL_Quit(); return 2; }
    const orbita_ui_game_t games[] = {
        {"9N0000001", "Sample game one", 0, 0},
        {"9N0000002", "Sample game two", 0, 1},
        {"9N0000003", "Sample game three", 0, 2}
    };
    orbita_ui_sdl_set_games(ui, games, 3);
    int animating = 0;
    (void)orbita_ui_sdl_render(ui, SDL_GetTicks(), &animating);
    orbita_ui_sdl_destroy(ui);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    puts("ORBITA original XUI SDL backend smoke: OK");
    return 0;
}
