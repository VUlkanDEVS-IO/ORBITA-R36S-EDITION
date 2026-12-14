#ifndef ORBITA_RUNTIME_LOG_H
#define ORBITA_RUNTIME_LOG_H
#include <SDL.h>
void orbita_log_init(void);
void orbita_log_close(void);
void orbita_log(const char *level, const char *fmt, ...);
void orbita_log_sdl_renderer(SDL_Window *window, SDL_Renderer *renderer);
#endif
