#ifndef ORBITA_XUI_PORT_H
#define ORBITA_XUI_PORT_H
#include <SDL.h>
int orbita_xui_init(SDL_Renderer *renderer);
void orbita_xui_shutdown(void);
void orbita_xui_draw(unsigned now_ms);
void orbita_xui_button(SDL_GameControllerButton button);
void orbita_xui_key(SDL_Keycode key);
#endif
