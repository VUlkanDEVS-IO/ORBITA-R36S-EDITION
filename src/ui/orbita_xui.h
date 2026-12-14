#ifndef ORBITA_XUI_PORT_H
#define ORBITA_XUI_PORT_H
#include <SDL.h>
#include <stdint.h>
typedef struct orbita_audio_output orbita_audio_output;
int orbita_xui_init(SDL_Renderer *renderer);
void orbita_xui_set_audio_output(orbita_audio_output *audio);
void orbita_xui_shutdown(void);
void orbita_xui_draw(unsigned now_ms);
void orbita_xui_button(SDL_GameControllerButton button);
void orbita_xui_key(SDL_Keycode key);
void orbita_xui_text(const char *utf8);
void orbita_xui_set_stream_callbacks(void (*play)(void *,const char *), void (*stop)(void *), void *user);
void orbita_xui_video_frame(const uint8_t *y,const uint8_t *u,const uint8_t *v);
void orbita_xui_video_stop(void);
void orbita_xui_stream_status(const char *message,int phase);
#endif
