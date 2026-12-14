#define _POSIX_C_SOURCE 200809L
#include <SDL.h>
#include <curl/curl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "auth/msa_auth.h"
#include "audio_output.h"
#include "v4l2_h264.h"
#include "catalog/catalog.h"
#include "orbita_core.h"
#include "r36s_hw.h"
#include "runtime_log.h"
#include "ui/orbita_xui.h"

#define MAX_CONTROLLERS 8

static SDL_GameController *controllers[MAX_CONTROLLERS];
static int controller_count;

static void open_controller(int device_index) {
    if (!SDL_IsGameController(device_index)) return;
    for (int i=0;i<MAX_CONTROLLERS;i++) {
        if (!controllers[i]) {
            SDL_GameController *gc=SDL_GameControllerOpen(device_index);
            if (gc) {
                controllers[i]=gc;
                controller_count++;
                orbita_log("INPUT","controller connected name=%s index=%d",
                           SDL_GameControllerName(gc)?SDL_GameControllerName(gc):"unknown",
                           device_index);
            }
            return;
        }
    }
}
static void close_controller(SDL_JoystickID instance_id) {
    for (int i=0;i<MAX_CONTROLLERS;i++) {
        if (controllers[i] &&
            SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(controllers[i]))==instance_id) {
            orbita_log("INPUT","controller disconnected instance=%d",(int)instance_id);
            SDL_GameControllerClose(controllers[i]);
            controllers[i]=NULL;
            if (controller_count>0)controller_count--;
            return;
        }
    }
}
static void handle_event(const SDL_Event *e,int *running) {
    if (!e || !running) return;
    switch(e->type) {
        case SDL_QUIT:
            *running=0;
            break;
        case SDL_KEYDOWN:
            if (e->key.repeat) break;
            if (e->key.keysym.sym==SDLK_q) *running=0;
            else orbita_xui_key(e->key.keysym.sym);
            break;
        case SDL_CONTROLLERBUTTONDOWN: {
            const char *name=SDL_GameControllerGetStringForButton(
                (SDL_GameControllerButton)e->cbutton.button);
            orbita_log("INPUT","logical button=%s index=%u device=%d",
                       name?name:"UNKNOWN",(unsigned)e->cbutton.button,e->cbutton.which);
            orbita_xui_button((SDL_GameControllerButton)e->cbutton.button);
            break;
        }
        case SDL_CONTROLLERAXISMOTION:
            orbita_log("INPUT","logical axis=%u value=%d device=%d",
                       (unsigned)e->caxis.axis,(int)e->caxis.value,e->caxis.which);
            break;
        case SDL_JOYBUTTONDOWN:
            orbita_log("INPUT_RAW","joystick button=%u device=%d",
                       (unsigned)e->jbutton.button,e->jbutton.which);
            break;
        case SDL_JOYHATMOTION:
            orbita_log("INPUT_RAW","joystick hat=%u value=%u device=%d",
                       (unsigned)e->jhat.hat,(unsigned)e->jhat.value,e->jhat.which);
            break;
        case SDL_CONTROLLERDEVICEADDED:
            open_controller(e->cdevice.which);
            break;
        case SDL_CONTROLLERDEVICEREMOVED:
            close_controller(e->cdevice.which);
            break;
        default:
            break;
    }
}

int main(int argc,char **argv) {
    (void)argc;(void)argv;
    orbita_log_init();
    if(curl_global_init(CURL_GLOBAL_DEFAULT)!=CURLE_OK)
        orbita_log("FATAL","libcurl global initialization failed");
    SDL_LogSetAllPriority(SDL_LOG_PRIORITY_INFO);
    orbita_log("BOOT","ORBITA R36S Build 0.10 - Linux ARM64 platform probe");

    orbita_r36s_hw_info hw;
    orbita_r36s_hw_probe(&hw);
    orbita_log("HW","machine=%s arm64=%d rk3326=%d mali_g31=%d mem_total=%lu KiB",
               hw.machine,hw.arm64,hw.rk3326,hw.mali_g31,hw.mem_total_kb);
    orbita_log("HW","DRM_render_node=%d Panfrost_driver=%d V4L2_decoder_candidate=%d node=%s",
               hw.drm_render_node,hw.panfrost_driver,hw.v4l2_decoder_candidate,
               hw.video_device[0]?hw.video_device:"not detected");
    orbita_v4l2_h264_info v4l2;
    int v4l2_result=orbita_v4l2_h264_probe(&v4l2);
    orbita_log("VIDEO","V4L2 H264 probe=%d device=%s mode=%d detail=%s",
               v4l2_result,v4l2.device[0]?v4l2.device:"none",(int)v4l2.mode,v4l2.detail);

    if (SDL_Init(SDL_INIT_VIDEO|SDL_INIT_GAMECONTROLLER|SDL_INIT_EVENTS)!=0) {
        orbita_log("FATAL","SDL_Init failed: %s",SDL_GetError());
        orbita_log_close();
        return 2;
    }
    SDL_GameControllerEventState(SDL_ENABLE);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY,"1");

    SDL_Window *window=SDL_CreateWindow("ORBITA R36S - BUILD 0.8",
        SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,640,480,SDL_WINDOW_FULLSCREEN);
    if (!window) {
        orbita_log("WARN","fullscreen window failed: %s",SDL_GetError());
        window=SDL_CreateWindow("ORBITA R36S - BUILD 0.8",
            SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,640,480,0);
    }
    if (!window) {
        orbita_log("FATAL","window creation failed: %s",SDL_GetError());
        SDL_Quit();orbita_log_close();return 3;
    }

    SDL_Renderer *renderer=SDL_CreateRenderer(window,-1,
        SDL_RENDERER_ACCELERATED|SDL_RENDERER_PRESENTVSYNC);
    if (!renderer) {
        orbita_log("WARN","accelerated+vsync renderer failed: %s",SDL_GetError());
        renderer=SDL_CreateRenderer(window,-1,SDL_RENDERER_ACCELERATED);
    }
    if (!renderer) {
        orbita_log("WARN","accelerated renderer failed: %s",SDL_GetError());
        renderer=SDL_CreateRenderer(window,-1,SDL_RENDERER_SOFTWARE);
    }
    if (!renderer) {
        orbita_log("FATAL","all SDL renderers failed: %s",SDL_GetError());
        SDL_DestroyWindow(window);SDL_Quit();orbita_log_close();return 4;
    }
    orbita_log_sdl_renderer(window,renderer);

    for (int i=0;i<SDL_NumJoysticks();i++) open_controller(i);
    orbita_log("INPUT","controllers connected=%d",controller_count);

    int core=orbita_core_probe();
    orbita_log("CORE","portable runtime probe=%s",core==0?"PASS":"FAIL");
    int cached=oc_init();
    orbita_log("CATALOG","local catalog entries=%d",cached);
    if (oc_refresh_async()!=0)
        orbita_log("CATALOG","background refresh was not started");

    if (orbita_xui_init(renderer)!=0) {
        orbita_log("FATAL","could not initialize original XUI: %s",SDL_GetError());
        oc_shutdown();msa_auth_shutdown();
        for(int i=0;i<MAX_CONTROLLERS;i++)if(controllers[i])SDL_GameControllerClose(controllers[i]);
        SDL_DestroyRenderer(renderer);SDL_DestroyWindow(window);SDL_Quit();orbita_log_close();
        return 5;
    }

    int audio_subsystem_ok = SDL_InitSubSystem(SDL_INIT_AUDIO) == 0;
    orbita_audio_output *audio = audio_subsystem_ok ? orbita_audio_open() : NULL;
    if(audio) orbita_log("AUDIO","SDL 48kHz stereo + Opus decoder ready");
    else orbita_log("AUDIO","SDL/Opus output unavailable: %s; UI continues",SDL_GetError());

    /* A autenticação começa no boot. O XUI mostra o QR real assim que o
       endpoint de device-code da Microsoft devolver verification_uri/code. */
    if(msa_auth_start()!=0)
        orbita_log("AUTH","could not start Microsoft sign-in worker");

    int running=1;
    while(running) {
        SDL_Event event;
        if(SDL_WaitEventTimeout(&event,16)) {
            handle_event(&event,&running);
            while(running && SDL_PollEvent(&event)) handle_event(&event,&running);
        }
        oc_poll();
        orbita_xui_draw(SDL_GetTicks());
    }

    orbita_log("SHUTDOWN","begin clean shutdown");
    orbita_xui_shutdown();
    orbita_audio_close(audio);
    msa_auth_shutdown();
    oc_shutdown();
    for(int i=0;i<MAX_CONTROLLERS;i++) {
        if(controllers[i])SDL_GameControllerClose(controllers[i]);
        controllers[i]=NULL;
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    curl_global_cleanup();
    orbita_log("SHUTDOWN","clean exit");
    orbita_log_close();
    return 0;
}
